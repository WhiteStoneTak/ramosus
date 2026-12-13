#include "chrome/browser/ui/views/ramosus/ramosus_import.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/containers/span.h"
#include "base/files/file.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/memory/weak_ptr.h"
#include "base/path_service.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/importer/external_process_importer_host.h"
#include "chrome/browser/importer/importer_list.h"
#include "chrome/browser/importer/importer_progress_observer.h"
#include "chrome/browser/importer/profile_writer.h"
#include "chrome/browser/platform_util.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_avatar_icon_util.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_window.h"
#include "chrome/browser/ui/browser_tabrestore.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/ramosus/ramosus_favicons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_folder_session.h"
#include "chrome/browser/ui/views/ramosus/ramosus_folders.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_import_parser.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/serialized_user_agent_override.h"
#include "components/user_data_importer/common/imported_bookmark_entry.h"
#include "ui/base/base_window.h"
#include "url/gurl.h"

namespace mori {
namespace {

using importer::Imported;
using importer::ImportedSpace;
using importer::ImportedTab;
using importer::ParseMozillaSession;

// ---- Firefox and Zen ----------------------------------------------------

// Mozilla's "mozLz40\0" container: magic, the decoded size (u32 LE) and
// one LZ4 block.
std::optional<std::string> DecompressMozLz4(const std::string& bytes) {
  constexpr std::string_view kMagic("mozLz40\0", 8);
  if (bytes.size() < 12 || std::string_view(bytes).substr(0, 8) != kMagic) {
    return std::nullopt;
  }
  const auto in = base::as_byte_span(bytes);
  const size_t size = static_cast<size_t>(in[8]) | (in[9] << 8) |
                      (in[10] << 16) | (static_cast<size_t>(in[11]) << 24);
  // A damaged header must not ask for gigabytes.
  if (size > (512u << 20) || size > bytes.size() * 255) {
    return std::nullopt;
  }
  std::string out;
  out.reserve(size);
  size_t i = 12;
  auto read_length = [&](size_t length) -> std::optional<size_t> {
    if (length != 15) {
      return length;
    }
    uint8_t b = 0;
    do {
      if (i >= in.size()) {
        return std::nullopt;
      }
      b = in[i++];
      length += b;
    } while (b == 255);
    return length;
  };
  while (i < in.size()) {
    const uint8_t token = in[i++];
    std::optional<size_t> literals = read_length(token >> 4);
    if (!literals || i + *literals > in.size() ||
        out.size() + *literals > size) {
      return std::nullopt;
    }
    out.append(bytes, i, *literals);
    i += *literals;
    if (i >= in.size()) {
      break;  // The last sequence has literals only.
    }
    if (i + 2 > in.size()) {
      return std::nullopt;
    }
    const size_t offset = in[i] | (in[i + 1] << 8);
    i += 2;
    std::optional<size_t> match = read_length(token & 15);
    if (!match || offset == 0 || offset > out.size() ||
        out.size() + *match + 4 > size) {
      return std::nullopt;
    }
    // Byte by byte: the match may overlap what it copies.
    const size_t from = out.size() - offset;
    for (size_t k = 0; k < *match + 4; ++k) {
      out.push_back(out[from + k]);
    }
  }
  if (out.size() != size) {
    return std::nullopt;
  }
  return out;
}

// The profile in use from a profiles.ini: the install's default, else the
// one marked Default=1, else the first.
std::optional<base::FilePath> ProfileFromIni(const base::FilePath& root) {
  std::string ini;
  if (!base::ReadFileToString(root.AppendASCII("profiles.ini"), &ini)) {
    return std::nullopt;
  }
  std::map<std::string, std::map<std::string, std::string>> sections;
  std::string section;
  for (std::string_view line : base::SplitStringPiece(
           ini, "\n", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    if (line.starts_with('[') && line.ends_with(']')) {
      section = std::string(line.substr(1, line.size() - 2));
    } else if (size_t eq = line.find('='); eq != std::string_view::npos) {
      sections[section][std::string(line.substr(0, eq))] =
          std::string(line.substr(eq + 1));
    }
  }
  auto resolve = [&](const std::map<std::string, std::string>& profile) {
    auto path = profile.find("Path");
    if (path == profile.end()) {
      return base::FilePath();
    }
    auto relative = profile.find("IsRelative");
    return relative != profile.end() && relative->second == "0"
               ? base::FilePath::FromUTF8Unsafe(path->second)
               : root.Append(base::FilePath::FromUTF8Unsafe(path->second));
  };
  for (const auto& [name, values] : sections) {
    if (name.starts_with("Install")) {
      if (auto it = values.find("Default"); it != values.end()) {
        return root.Append(base::FilePath::FromUTF8Unsafe(it->second));
      }
    }
  }
  std::optional<base::FilePath> first;
  for (const auto& [name, values] : sections) {
    if (!name.starts_with("Profile")) {
      continue;
    }
    if (auto it = values.find("Default");
        it != values.end() && it->second == "1") {
      return resolve(values);
    }
    if (!first) {
      first = resolve(values);
    }
  }
  return first;
}

std::optional<base::FilePath> FindMozillaProfile(ImportSource source) {
#if BUILDFLAG(IS_WIN)
  base::FilePath roaming;
  base::PathService::Get(base::DIR_ROAMING_APP_DATA, &roaming);
  const base::FilePath root =
      source == ImportSource::kZen
          ? roaming.AppendASCII("zen")
          : roaming.AppendASCII("Mozilla").AppendASCII("Firefox");
  return ProfileFromIni(root);
#else
  base::FilePath home;
  base::PathService::Get(base::DIR_HOME, &home);
#if BUILDFLAG(IS_MAC)
  const std::vector<const char*> roots =
      source == ImportSource::kZen
          ? std::vector<const char*>{"Library/Application Support/zen"}
          : std::vector<const char*>{"Library/Application Support/Firefox"};
#else
  const std::vector<const char*> roots =
      source == ImportSource::kZen
          ? std::vector<const char*>{".config/zen", ".zen",
                                     ".var/app/app.zen_browser.zen/.zen"}
          : std::vector<const char*>{
                ".config/mozilla/firefox", ".mozilla/firefox",
                ".var/app/org.mozilla.firefox/.mozilla/firefox",
                "snap/firefox/common/.mozilla/firefox"};
#endif
  for (const char* root : roots) {
    if (std::optional<base::FilePath> profile =
            ProfileFromIni(home.AppendASCII(root))) {
      return profile;
    }
  }
  return std::nullopt;
#endif
}

Imported ReadMozilla(ImportSource source) {
  std::optional<base::FilePath> profile = FindMozillaProfile(source);
  if (!profile) {
    return {};
  }
  for (const char* name :
       {"zen-sessions.jsonlz4", "sessionstore-backups/recovery.jsonlz4",
        "sessionstore.jsonlz4", "sessionstore-backups/previous.jsonlz4"}) {
    std::string bytes;
    if (!base::ReadFileToString(profile->AppendASCII(name), &bytes)) {
      continue;
    }
    std::optional<std::string> json = DecompressMozLz4(bytes);
    std::optional<base::Value> value =
        json ? base::JSONReader::Read(*json, base::JSON_PARSE_RFC)
             : std::nullopt;
    if (value) {
      return ParseMozillaSession(*value);
    }
  }
  return {};
}

// ---- Arc ------------------------------------------------------------------

// Reads a file, saying why not when it cannot be read: missing, or present but
// refused (on macOS, another app's data needs the user's permission).
enum class ReadResult { kOk, kMissing, kBlocked };

ReadResult ReadWithReason(const base::FilePath& path, std::string* out) {
  if (base::ReadFileToString(path, out)) {
    return ReadResult::kOk;
  }
  base::File probe(path, base::File::FLAG_OPEN | base::File::FLAG_READ);
  if (probe.IsValid()) {
    return ReadResult::kBlocked;  // opens, yet reading failed
  }
  return probe.error_details() == base::File::FILE_ERROR_ACCESS_DENIED
             ? ReadResult::kBlocked
             : ReadResult::kMissing;
}

base::FilePath ArcFolder() {
  base::FilePath home;
  base::PathService::Get(base::DIR_HOME, &home);
#if BUILDFLAG(IS_MAC)
  return home.AppendASCII("Library/Application Support/Arc");
#else
  return home;
#endif
}

// Arc's own sidebar file, then the dated copies it keeps beside it (newest
// first), then, off macOS, a copy the user put in their home or Downloads.
std::vector<base::FilePath> ArcCandidates() {
  std::vector<base::FilePath> out;
  const base::FilePath folder = ArcFolder();
  out.push_back(folder.AppendASCII("StorableSidebar.json"));
  std::vector<std::pair<base::Time, base::FilePath>> dated;
  base::FileEnumerator files(folder, /*recursive=*/false,
                             base::FileEnumerator::FILES,
                             FILE_PATH_LITERAL("StorableSidebar.*.json"));
  for (base::FilePath f = files.Next(); !f.empty(); f = files.Next()) {
    dated.emplace_back(files.GetInfo().GetLastModifiedTime(), f);
  }
  std::sort(dated.begin(), dated.end(),
            [](const auto& x, const auto& y) { return x.first > y.first; });
  for (auto& [time, f] : dated) {
    out.push_back(std::move(f));
  }
#if !BUILDFLAG(IS_MAC)
  base::FilePath home;
  base::PathService::Get(base::DIR_HOME, &home);
  out.push_back(home.AppendASCII("Downloads/StorableSidebar.json"));
#endif
  return out;
}

Imported ReadArc() {
  // A test aid: read exactly this export instead of looking for Arc's own data
  // (so tests never touch a real profile). Also lets a user import a copy.
  base::FilePath given =
      base::CommandLine::ForCurrentProcess()->GetSwitchValuePath(
          "ramosus-import-arc-file");
  std::vector<base::FilePath> candidates;
  if (!given.empty()) {
    candidates.push_back(given);
  } else {
#if BUILDFLAG(IS_WIN)
    // Arc for Windows is a packaged app:
    // Packages\TheBrowserCompany.Arc_<id>\LocalCache\Local\Arc.
    base::FilePath local;
    if (base::PathService::Get(base::DIR_LOCAL_APP_DATA, &local)) {
      base::FileEnumerator packages(
          local.AppendASCII("Packages"), /*recursive=*/false,
          base::FileEnumerator::DIRECTORIES,
          FILE_PATH_LITERAL("TheBrowserCompany.Arc*"));
      for (base::FilePath package = packages.Next(); !package.empty();
           package = packages.Next()) {
        candidates.push_back(package.AppendASCII("LocalCache")
                                 .AppendASCII("Local")
                                 .AppendASCII("Arc")
                                 .AppendASCII("StorableSidebar.json"));
      }
    }
#endif
    for (base::FilePath& f : ArcCandidates()) {
      candidates.push_back(std::move(f));
    }
  }
  importer::Problem problem = importer::Problem::kNotFound;
  for (const base::FilePath& path : candidates) {
    std::string text;
    const ReadResult read = ReadWithReason(path, &text);
    if (read == ReadResult::kBlocked) {
      problem = importer::Problem::kBlocked;
      continue;
    }
    if (read == ReadResult::kMissing) {
      continue;
    }
    std::optional<base::Value> json =
        base::JSONReader::Read(text, base::JSON_PARSE_RFC);
    Imported imported = json ? importer::ParseArcSidebar(*json) : Imported();
    if (imported.found) {
      return imported;
    }
    // Readable but not understood; a dated copy may still be.
    if (problem != importer::Problem::kBlocked) {
      problem = importer::Problem::kUnrecognized;
    }
  }
  Imported none;
  none.problem = problem;
  return none;
}

// ---- Chrome bookmarks ---------------------------------------------------

base::FilePath ChromeRoot() {
  base::FilePath home;
#if BUILDFLAG(IS_WIN)
  if (!base::PathService::Get(base::DIR_LOCAL_APP_DATA, &home)) {
    return {};
  }
  return home.AppendASCII("Google/Chrome/User Data");
#else
  if (!base::PathService::Get(base::DIR_HOME, &home)) {
    return {};
  }
#if BUILDFLAG(IS_MAC)
  return home.AppendASCII("Library/Application Support/Google/Chrome");
#else
  return home.AppendASCII(".config/google-chrome");
#endif
#endif
}

base::FilePath ChromeBookmarksFile(std::string* profile_name) {
  const base::FilePath explicit_file =
      base::CommandLine::ForCurrentProcess()->GetSwitchValuePath(
          "ramosus-import-chrome-file");
  if (!explicit_file.empty()) {
    *profile_name = "Chrome";
    return explicit_file;
  }
  const base::FilePath root = ChromeRoot();
  if (root.empty()) {
    return {};
  }
  std::string profile = "Default";
  std::string local_state_text;
  if (base::ReadFileToString(root.AppendASCII("Local State"),
                             &local_state_text)) {
    if (auto local_state =
            base::JSONReader::Read(local_state_text, base::JSON_PARSE_RFC)) {
      if (const std::string* last_used =
              local_state->GetDict().FindStringByDottedPath(
                  "profile.last_used");
          last_used && !last_used->empty()) {
        profile = *last_used;
      }
      if (const base::DictValue* cache =
              local_state->GetDict().FindDictByDottedPath(
                  "profile.info_cache")) {
        if (const base::DictValue* info = cache->FindDict(profile)) {
          if (const std::string* name = info->FindString("name");
              name && !name->empty()) {
            *profile_name = *name;
          }
        }
      }
    }
  }
  if (profile_name->empty()) {
    *profile_name = profile;
  }
  return root.AppendASCII(profile).AppendASCII("Bookmarks");
}

importer::ImportedBookmarks ReadChrome() {
  importer::ImportedBookmarks out;
  std::string profile_name;
  const base::FilePath path = ChromeBookmarksFile(&profile_name);
  if (path.empty()) {
    out.problem = importer::Problem::kNotFound;
    return out;
  }
  std::string text;
  const ReadResult read = ReadWithReason(path, &text);
  if (read != ReadResult::kOk) {
    out.problem = read == ReadResult::kBlocked ? importer::Problem::kBlocked
                                               : importer::Problem::kNotFound;
    return out;
  }
  auto json = base::JSONReader::Read(text, base::JSON_PARSE_RFC);
  if (!json) {
    out.problem = importer::Problem::kUnrecognized;
    return out;
  }
  out = importer::ParseChromeBookmarks(*json);
  if (!out.found) {
    out.problem = importer::Problem::kUnrecognized;
    return out;
  }
  out.profile_name = std::move(profile_name);
  return out;
}

// ---- Into the window ----------------------------------------------------

// An unloaded tab, as session restore makes them: it loads when shown.
void AddUnloadedTab(BrowserWindowInterface* browser,
                    const ImportedTab& tab,
                    int index,
                    std::optional<tab_groups::TabGroupId> group,
                    bool pin,
                    const std::map<std::string, std::string>& extra_data = {}) {
  sessions::SerializedNavigationEntry entry;
  entry.set_index(0);
  entry.set_virtual_url(GURL(tab.url));
  entry.set_title(base::UTF8ToUTF16(tab.title));
  entry.set_transition_type(ui::PAGE_TRANSITION_AUTO_BOOKMARK);
  entry.set_timestamp(base::Time::Now());
  const sessions::SerializedNavigationEntry entries[] = {entry};
  content::WebContents* contents = chrome::AddRestoredTab(
      browser, entries, index, 0, std::string(), group,
      /*select=*/false, pin, base::TimeTicks(), base::Time(), nullptr,
      sessions::SerializedUserAgentOverride(), extra_data,
      /*from_session_restore=*/false, std::nullopt);
  if (contents) {
    FetchIconForUnloadedTab(contents);
    if (!extra_data.empty()) {
      PersistTabFolder(contents);
    }
  }
}

// Adds the source's favorites and Spaces once the user has seen the preview.
// Returns the number of new items, or -1 when the target is not ready. Multi-
// profile import suppresses per-profile toasts and presents one final result.
int CommitToBrowser(BrowserWindowInterface* browser,
                    ImportSource source,
                    Imported imported,
                    bool show_result) {
  if (!browser) {
    return -1;
  }
  const char16_t* name = source == ImportSource::kZen       ? u"Zen"
                         : source == ImportSource::kFirefox ? u"Firefox"
                                                            : u"Arc";
  TabStripModel* model = browser->GetTabStripModel();
  // Favorites, without doubles.
  std::set<std::string> have;
  for (int i = 0; i < model->IndexOfFirstNonPinnedTab(); ++i) {
    have.insert(model->GetWebContentsAt(i)->GetVisibleURL().spec());
  }
  int added = 0;
  for (const ImportedTab& favorite : imported.favorites) {
    if (have.insert(GURL(favorite.url).spec()).second) {
      AddUnloadedTab(browser, favorite, model->IndexOfFirstNonPinnedTab(),
                     std::nullopt, /*pin=*/true);
      ++added;
    }
  }
  // Each workspace or window becomes a Space of its own.
  int unnamed = 0;
  std::vector<std::string> imported_names;  // In the source's order.
  for (const ImportedSpace& space : imported.spaces) {
    std::map<std::string, std::string> folder_ids;
    std::vector<spaces::SavedTab> tabs;
    for (const ImportedTab& tab : space.tabs) {
      spaces::SavedTab saved;
      saved.url = tab.url;
      saved.title = tab.title;
      if (tab.folder) {
        std::vector<FolderSessionNode> path;
        auto append = [&](const importer::ImportedFolder& source) {
          auto [it, fresh] = folder_ids.try_emplace(source.id);
          if (fresh) {
            it->second = base::Uuid::GenerateRandomV4().AsLowercaseString();
          }
          path.push_back({it->second, source.name, {}, source.open});
        };
        for (const auto& ancestor : tab.folder->ancestors) {
          append(ancestor);
        }
        append(*tab.folder);
        saved.folder = EncodeFolderSession(path);
      }
      tabs.push_back(std::move(saved));
    }
    const std::string space_name =
        space.name.empty() ? "Imported " + base::NumberToString(++unnamed)
                           : space.name;
    imported_names.push_back(space_name);
    const int count = AddTabsToNamedSpace(browser, space_name, std::move(tabs));
    if (count < 0) {
      if (show_result) {
        ShowToast(browser, u"Spaces are still loading; try the import again");
      }
      return -1;
    }
    added += count;
  }
  // The bar shows them as the source did (a Space that already existed,
  // like Home, would otherwise keep its place, and new ones go last).
  OrderSpacesFirst(browser, imported_names);
  if (show_result) {
    ShowToast(
        browser,
        added == 0
            ? std::u16string(u"Everything from ") + name + u" was already here"
            : u"Imported " + base::NumberToString16(added) +
                  (added == 1 ? u" item" : u" items") + u" from " + name);
  }
  return added;
}

void Commit(base::WeakPtr<BrowserWindowInterface> weak_browser,
            ImportSource source,
            Imported imported) {
  CommitToBrowser(weak_browser.get(), source, std::move(imported),
                  /*show_result=*/true);
}

std::set<std::string> ExistingRamosusProfileNames() {
  std::set<std::string> names;
  for (const ProfileAttributesEntry* entry :
       g_browser_process->profile_manager()
           ->GetProfileAttributesStorage()
           .GetAllProfilesAttributes()) {
    names.insert(base::UTF16ToUTF8(entry->GetName()));
  }
  return names;
}

std::u16string ArcProfileSummary(const importer::ImportedProfile& profile) {
  size_t tabs = 0;
  std::set<std::string> folders;
  for (const ImportedSpace& space : profile.spaces) {
    tabs += space.tabs.size();
    for (const ImportedTab& tab : space.tabs) {
      if (tab.folder) {
        folders.insert(space.name + "/" + tab.folder->id);
      }
    }
  }
  return base::NumberToString16(profile.spaces.size()) +
         (profile.spaces.size() == 1 ? u" Space, " : u" Spaces, ") +
         base::NumberToString16(tabs) + (tabs == 1 ? u" tab, " : u" tabs, ") +
         base::NumberToString16(folders.size()) +
         (folders.size() == 1 ? u" folder and " : u" folders and ") +
         base::NumberToString16(profile.favorites.size()) +
         (profile.favorites.size() == 1 ? u" top saved tab"
                                        : u" top saved tabs");
}

// Owns itself until every selected profile has either imported or failed.
// Sequential creation avoids races for Chromium's next multi-profile directory
// and keeps each window handoff understandable. Closing the original window
// does not discard work already requested; completed target profiles persist.
class ArcMultiProfileImport {
 public:
  static void Start(base::WeakPtr<BrowserWindowInterface> origin,
                    std::vector<importer::ArcProfileImport> plans) {
    if (plans.empty()) {
      return;
    }
    (new ArcMultiProfileImport(std::move(origin), std::move(plans)))->RunNext();
  }

  ArcMultiProfileImport(const ArcMultiProfileImport&) = delete;
  ArcMultiProfileImport& operator=(const ArcMultiProfileImport&) = delete;

 private:
  ArcMultiProfileImport(base::WeakPtr<BrowserWindowInterface> origin,
                        std::vector<importer::ArcProfileImport> plans)
      : origin_(std::move(origin)), plans_(std::move(plans)) {}

  ~ArcMultiProfileImport() = default;

  BrowserWindowInterface* ProgressBrowser() {
    return origin_ ? origin_.get() : last_imported_.get();
  }

  void RunNext() {
    if (next_ == plans_.size() ||
        (g_browser_process && g_browser_process->IsShuttingDown())) {
      Finish();
      return;
    }
    const std::u16string destination =
        base::UTF8ToUTF16(plans_[next_].destination_name);
    if (BrowserWindowInterface* browser = ProgressBrowser()) {
      ShowToast(browser, u"Creating Ramosus profile " +
                             base::NumberToString16(next_ + 1) + u" of " +
                             base::NumberToString16(plans_.size()) + u": “" +
                             destination + u"”…");
    }
    ProfileManager::CreateMultiProfileAsync(
        destination, profiles::GetPlaceholderAvatarIndex(),
        /*is_hidden=*/false,
        base::BindOnce(&ArcMultiProfileImport::OnProfileCreated,
                       weak_factory_.GetWeakPtr()));
  }

  void OnProfileCreated(Profile* profile) {
    if (!profile) {
      CompleteCurrent(/*imported=*/false);
      return;
    }
    profiles::OpenBrowserWindowForProfile(
        base::BindOnce(&ArcMultiProfileImport::OnBrowserOpened,
                       weak_factory_.GetWeakPtr()),
        /*always_create=*/false, /*is_new_profile=*/false,
        /*open_command_line_urls=*/false, profile);
  }

  void OnBrowserOpened(BrowserWindowInterface* browser) {
    if (!browser) {
      CompleteCurrent(/*imported=*/false);
      return;
    }
    target_closed_subscription_ =
        browser->RegisterBrowserDidClose(base::BindRepeating(
            [](base::WeakPtr<ArcMultiProfileImport> import,
               BrowserWindowInterface*) {
              if (import) {
                import->OnTargetClosed(import->next_);
              }
            },
            weak_factory_.GetWeakPtr()));
    if (SpacesReady(browser->GetProfile())) {
      ImportCurrent(browser->GetWeakPtr());
      return;
    }
    ShowToast(browser, u"Preparing “" +
                           base::UTF8ToUTF16(plans_[next_].destination_name) +
                           u"” for its Arc Spaces…");
    spaces_subscription_ = AddSpacesChangedCallback(
        browser->GetProfile(),
        base::BindRepeating(&ArcMultiProfileImport::OnSpacesChanged,
                            weak_factory_.GetWeakPtr(), browser->GetWeakPtr()));
  }

  void OnSpacesChanged(base::WeakPtr<BrowserWindowInterface> browser) {
    if (!browser) {
      CompleteCurrent(/*imported=*/false);
      return;
    }
    if (!SpacesReady(browser->GetProfile())) {
      return;
    }
    spaces_subscription_ = {};
    ImportCurrent(std::move(browser));
  }

  void OnTargetClosed(size_t index) {
    if (index != next_ || target_closed_) {
      return;
    }
    target_closed_ = true;
    spaces_subscription_ = {};
    // Do not run the next profile creation from inside the close notification.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&ArcMultiProfileImport::CompleteClosedTarget,
                                  weak_factory_.GetWeakPtr(), index));
  }

  void CompleteClosedTarget(size_t index) {
    if (index == next_ && target_closed_) {
      CompleteCurrent(/*imported=*/false);
    }
  }

  void ImportCurrent(base::WeakPtr<BrowserWindowInterface> browser) {
    if (!browser || target_closed_) {
      CompleteCurrent(/*imported=*/false);
      return;
    }
    ShowToast(browser.get(),
              u"Importing Arc profile " + base::NumberToString16(next_ + 1) +
                  u" of " + base::NumberToString16(plans_.size()) + u" into “" +
                  base::UTF8ToUTF16(plans_[next_].destination_name) + u"”…");
    Imported imported;
    imported.found = true;
    imported.favorites = std::move(plans_[next_].source.favorites);
    imported.spaces = std::move(plans_[next_].source.spaces);
    const bool success =
        CommitToBrowser(browser.get(), ImportSource::kArc, std::move(imported),
                        /*show_result=*/false) >= 0;
    if (success) {
      last_imported_ = browser;
      // Arc-style profiles (kRamosusIdentities): the imported profile's
      // window is ordered out once its Spaces are in, so its Spaces join the
      // bar of the window the import started from instead of leaving one
      // window per profile on screen. It stays in the session and its
      // profile stays loaded; a chip in the bar brings it back.
      if (origin_ && TuckAwayIdentityWindow(browser.get(), origin_.get())) {
        tucked_away_ = true;
      }
    }
    CompleteCurrent(success);
  }

  void CompleteCurrent(bool imported) {
    spaces_subscription_ = {};
    target_closed_subscription_ = {};
    target_closed_ = false;
    if (imported) {
      ++imported_count_;
    } else if (next_ < plans_.size()) {
      failed_profiles_.push_back(
          base::UTF8ToUTF16(plans_[next_].destination_name));
    }
    ++next_;
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&ArcMultiProfileImport::RunNext,
                                  weak_factory_.GetWeakPtr()));
  }

  void Finish() {
    if (g_browser_process && g_browser_process->IsShuttingDown()) {
      delete this;
      return;
    }
    // With the imported windows tucked away the result belongs in the window
    // the user stayed in, whose bar now shows the imported Spaces.
    const bool in_origin = tucked_away_ && origin_;
    BrowserWindowInterface* browser =
        in_origin ? origin_.get()
                  : (last_imported_ ? last_imported_.get() : origin_.get());
    if (browser && browser->GetWindow()) {
      browser->GetWindow()->Activate();
    }
    if (browser) {
      const bool partial = !failed_profiles_.empty();
      const std::u16string title =
          partial ? (imported_count_ == 0 ? u"Arc import couldn’t finish"
                                          : u"Arc import finished with issues")
                  : u"Arc profiles imported";
      std::u16string message =
          partial
              ? (imported_count_ == 0
                     ? std::u16string(u"No Arc profiles were imported. ")
                     : u"Imported " + base::NumberToString16(imported_count_) +
                           u" of " + base::NumberToString16(plans_.size()) +
                           u" selected Arc profiles. ")
              : u"Imported " + base::NumberToString16(imported_count_) +
                    (imported_count_ == 1 ? u" Arc profile"
                                          : u" Arc profiles") +
                    u". ";
      if (partial) {
        message +=
            u"Couldn’t import: " + base::JoinString(failed_profiles_, u", ") +
            u". Completed profiles and their windows were kept; run the Arc "
            u"import again to retry. ";
      }
      message +=
          in_origin
              ? u"Their Spaces are in this window’s bar, marked with the "
                u"profile’s name; each profile keeps its own sign-ins, "
                u"history, passwords and extensions. Arc itself was not "
                u"changed."
              : u"Each imported profile has independent Spaces, top saved "
                u"tabs, bookmarks, settings and extensions. Arc itself was "
                u"not changed.";
      ShowMessageDialog(browser, title, message, u"Done");
    }
    delete this;
  }

  base::WeakPtr<BrowserWindowInterface> origin_;
  base::WeakPtr<BrowserWindowInterface> last_imported_;
  std::vector<importer::ArcProfileImport> plans_;
  size_t next_ = 0;
  size_t imported_count_ = 0;
  std::vector<std::u16string> failed_profiles_;
  bool target_closed_ = false;
  bool tucked_away_ = false;
  base::CallbackListSubscription spaces_subscription_;
  base::CallbackListSubscription target_closed_subscription_;
  base::WeakPtrFactory<ArcMultiProfileImport> weak_factory_{this};
};

void PreviewArcProfileImports(base::WeakPtr<BrowserWindowInterface> browser,
                              std::vector<importer::ArcProfileImport> plans) {
  if (!browser || plans.empty()) {
    return;
  }
  std::u16string message;
  for (const auto& plan : plans) {
    if (!message.empty()) {
      message += u"\n\n";
    }
    message += u"Arc: " + base::UTF8ToUTF16(plan.source.name) +
               u" → Ramosus: " + base::UTF8ToUTF16(plan.destination_name) +
               u"\n" + ArcProfileSummary(plan.source);
  }
  message +=
      IdentitiesEnabled()
          ? u"\n\nAs in Arc, each selected Arc profile becomes a Ramosus "
            u"profile (its own sign-ins, history, passwords and extensions), "
            u"and its Spaces join this window’s bar. Arc itself is not "
            u"changed."
          : u"\n\nEach selected Arc profile becomes a separate Ramosus "
            u"profile with its own window. Its Spaces and top saved tabs are "
            u"imported only into that profile; Ramosus bookmarks, settings "
            u"and extensions stay independent. Arc itself is not changed.";
  ShowConfirmDialog(browser.get(), u"Import Arc profiles?", message,
                    plans.size() == 1 ? u"Import profile" : u"Import profiles",
                    base::BindOnce(
                        [](base::WeakPtr<BrowserWindowInterface> origin,
                           std::vector<importer::ArcProfileImport> selected) {
                          if (origin) {
                            ArcMultiProfileImport::Start(std::move(origin),
                                                         std::move(selected));
                          }
                        },
                        browser, std::move(plans)));
}

void Apply(base::WeakPtr<BrowserWindowInterface> weak_browser,
           ImportSource source,
           Imported imported) {
  BrowserWindowInterface* browser = weak_browser.get();
  if (!browser) {
    return;
  }
  const char16_t* name = source == ImportSource::kZen       ? u"Zen"
                         : source == ImportSource::kFirefox ? u"Firefox"
                                                            : u"Arc";
  if (!imported.found) {
    if (imported.problem == importer::Problem::kBlocked) {
      // macOS keeps one app's data from another until the user allows it.
      ShowConfirmDialog(
          browser, std::u16string(u"Ramosus can't read ") + name + u"'s data",
          std::u16string(u"macOS is blocking access to ") + name +
              u"'s folder. Allow Ramosus under System Settings > Privacy & "
              u"Security > Full Disk Access, restart Ramosus, then try again.",
          u"Open System Settings", base::BindOnce([]() {
            platform_util::OpenExternal(
                GURL("x-apple.systempreferences:com.apple.preference.security?"
                     "Privacy_AllFiles"));
          }));
      return;
    }
    if (imported.problem == importer::Problem::kUnrecognized) {
      ShowToast(browser, std::u16string(name) +
                             u"'s data is in a format Ramosus doesn't "
                             u"recognise yet");
      return;
    }
#if BUILDFLAG(IS_MAC) || BUILDFLAG(IS_WIN)
    ShowToast(browser, std::u16string(u"No ") + name + u" data found");
#else
    ShowToast(browser, source == ImportSource::kArc
                           ? u"Put a copy of Arc's StorableSidebar.json in "
                             u"your home or Downloads folder"
                           : std::u16string(u"No ") + name + u" profile found");
#endif
    return;
  }
  // Arc's top saved tabs belong to a profile, just like its Spaces. A single
  // or legacy unscoped export retains the current-profile import. With several
  // Arc identities, each selection becomes its own Ramosus browser profile;
  // flattening them would leak saved tabs and merge same-named Spaces.
  if (source == ImportSource::kArc && !imported.profiles.empty()) {
    if (imported.profiles.size() == 1) {
      importer::ImportedProfile profile = std::move(imported.profiles[0]);
      imported.favorites = std::move(profile.favorites);
      imported.spaces = std::move(profile.spaces);
      imported.profiles.clear();
    } else {
      std::vector<std::u16string> choices;
      for (const auto& profile : imported.profiles) {
        choices.push_back(base::UTF8ToUTF16(profile.name) + u" — " +
                          ArcProfileSummary(profile));
      }
      ShowMultiSelectionDialog(
          browser, u"Choose Arc profiles",
          IdentitiesEnabled()
              ? u"Select one or more Arc profiles. Each becomes a Ramosus "
                u"profile with its own sign-ins and history, and its Spaces "
                u"join this window's bar."
              : u"Select one or more Arc profiles. Every selected profile "
                u"becomes a separate Ramosus profile, keeping its Spaces and "
                u"top saved tabs isolated from every other profile.",
          choices, u"Continue",
          base::BindOnce(
              [](base::WeakPtr<BrowserWindowInterface> weak_browser,
                 Imported value, std::vector<size_t> selected) {
                if (!weak_browser) {
                  return;
                }
                PreviewArcProfileImports(weak_browser,
                                         importer::PlanArcProfileImports(
                                             std::move(value), selected,
                                             ExistingRamosusProfileNames()));
              },
              weak_browser, std::move(imported)));
      return;
    }
  }

  // Preview: what is about to happen, before anything does. Nothing in the
  // source is ever written; imported tabs only join Ramosus.
  size_t tab_count = 0;
  std::set<std::string> folder_ids;
  for (const ImportedSpace& space : imported.spaces) {
    tab_count += space.tabs.size();
    for (const ImportedTab& tab : space.tabs) {
      if (tab.folder) {
        folder_ids.insert(space.name + "/" + tab.folder->id);
      }
    }
  }
  std::u16string message =
      base::NumberToString16(imported.spaces.size()) +
      (imported.spaces.size() == 1 ? u" Space, " : u" Spaces, ") +
      base::NumberToString16(tab_count) +
      (tab_count == 1 ? u" tab, " : u" tabs, ") +
      base::NumberToString16(folder_ids.size()) +
      (folder_ids.size() == 1 ? u" folder and " : u" folders and ") +
      base::NumberToString16(imported.favorites.size()) +
      (imported.favorites.size() == 1 ? u" favorite" : u" favorites") +
      u" from " + name +
      u". Each Space joins Ramosus as its own Space (one with the same name "
      u"is added to, without duplicates). " +
      std::u16string(name) + u" itself is not changed.";
  if (tab_count == 0 && imported.favorites.empty()) {
    ShowToast(browser, std::u16string(u"Nothing to import from ") + name);
    return;
  }
  ShowConfirmDialog(
      browser, u"Import from " + std::u16string(name) + u"?", message,
      u"Import",
      base::BindOnce(&Commit, weak_browser, source, std::move(imported)));
}

void CommitChrome(base::WeakPtr<BrowserWindowInterface> weak_browser,
                  importer::ImportedBookmarks imported) {
  BrowserWindowInterface* browser = weak_browser.get();
  if (!browser) {
    return;
  }
  bookmarks::BookmarkModel* model =
      BookmarkModelFactory::GetForBrowserContext(browser->GetProfile());
  if (!model || !model->loaded()) {
    ShowToast(browser, u"Bookmarks are still loading; try the import again");
    return;
  }

  std::vector<user_data_importer::ImportedBookmarkEntry> entries;
  std::set<std::string> new_addresses;
  size_t new_urls = 0;
  for (const auto& source : imported.entries) {
    user_data_importer::ImportedBookmarkEntry entry;
    entry.is_folder = source.is_folder;
    entry.in_toolbar = source.in_toolbar;
    entry.title = base::UTF8ToUTF16(source.title);
    entry.url = GURL(source.url);
    for (const auto& component : source.path) {
      entry.path.push_back(base::UTF8ToUTF16(component));
    }
    if (source.creation_time_us > 0) {
      entry.creation_time = base::Time::FromDeltaSinceWindowsEpoch(
          base::Microseconds(source.creation_time_us));
    }
    if (!entry.is_folder) {
      if (model->IsBookmarked(entry.url) ||
          !new_addresses.insert(entry.url.spec()).second) {
        continue;
      }
      ++new_urls;
    }
    entries.push_back(std::move(entry));
  }
  if (entries.empty()) {
    ShowToast(browser, u"Everything from Chrome was already here");
    return;
  }
  auto writer = base::MakeRefCounted<ProfileWriter>(browser->GetProfile());
  writer->AddBookmarks(entries, u"Imported from Chrome");
  ShowToast(browser, new_urls == 0
                         ? std::u16string(u"Imported folders from Chrome")
                         : u"Imported " + base::NumberToString16(new_urls) +
                               (new_urls == 1 ? u" bookmark" : u" bookmarks") +
                               u" from Chrome");
}

void ApplyChrome(base::WeakPtr<BrowserWindowInterface> weak_browser,
                 importer::ImportedBookmarks imported) {
  BrowserWindowInterface* browser = weak_browser.get();
  if (!browser) {
    return;
  }
  if (!imported.found) {
    if (imported.problem == importer::Problem::kBlocked) {
      ShowConfirmDialog(
          browser, u"Ramosus can't read Chrome's data",
          u"macOS is blocking access to Chrome's folder. Allow Ramosus under "
          u"System Settings > Privacy & Security > Full Disk Access, restart "
          u"Ramosus, then try again.",
          u"Open System Settings", base::BindOnce([]() {
            platform_util::OpenExternal(
                GURL("x-apple.systempreferences:com.apple.preference.security?"
                     "Privacy_AllFiles"));
          }));
    } else if (imported.problem == importer::Problem::kUnrecognized) {
      ShowToast(browser,
                u"Chrome's bookmarks are in a format Ramosus doesn't "
                u"recognise yet");
    } else {
      ShowToast(browser,
                u"No Chrome bookmarks found in the most recent profile");
    }
    return;
  }
  size_t bookmarks = 0;
  size_t folders = 0;
  for (const auto& entry : imported.entries) {
    entry.is_folder ? ++folders : ++bookmarks;
  }
  if (bookmarks == 0 && folders == 0) {
    ShowToast(browser, u"Nothing to import from Chrome");
    return;
  }
  const std::u16string profile = imported.profile_name.empty()
                                     ? u"most recent"
                                     : base::UTF8ToUTF16(imported.profile_name);
  ShowConfirmDialog(
      browser, u"Import from Chrome?",
      base::NumberToString16(bookmarks) +
          (bookmarks == 1 ? u" bookmark and " : u" bookmarks and ") +
          base::NumberToString16(folders) +
          (folders == 1 ? u" folder" : u" folders") + u" from the “" + profile +
          u"” profile. Existing bookmarks are kept and duplicate addresses "
          u"are skipped. Chrome itself is not changed.",
      u"Import",
      base::BindOnce(&CommitChrome, weak_browser, std::move(imported)));
}

#if BUILDFLAG(IS_MAC)
class NativeImportObserver : public ::importer::ImporterProgressObserver {
 public:
  NativeImportObserver(base::WeakPtr<BrowserWindowInterface> browser,
                       std::u16string source)
      : browser_(std::move(browser)), source_(std::move(source)) {}

  void ImportStarted() override {}
  void ImportItemStarted(user_data_importer::ImportItem item) override {}
  void ImportItemEnded(user_data_importer::ImportItem item) override {}
  void ImportEnded() override {
    if (browser_) {
      ShowToast(browser_.get(), source_ + u" import finished");
    }
    delete this;
  }

 private:
  base::WeakPtr<BrowserWindowInterface> browser_;
  std::u16string source_;
};

void ImportSafari(base::WeakPtr<BrowserWindowInterface> weak_browser) {
  auto list = std::make_unique<ImporterList>();
  ImporterList* raw = list.get();
  raw->DetectSourceProfiles(
      g_browser_process->GetApplicationLocale(),
      /*include_interactive_profiles=*/false,
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> browser,
             std::unique_ptr<ImporterList> importer_list) {
            if (!browser) {
              return;
            }
            for (size_t i = 0; i < importer_list->count(); ++i) {
              const auto& source = importer_list->GetSourceProfileAt(i);
              if (source.importer_type != user_data_importer::TYPE_SAFARI) {
                continue;
              }
              if (!source.services_supported) {
                ShowToast(browser.get(), u"Nothing to import from Safari");
                return;
              }
              ShowConfirmDialog(
                  browser.get(), u"Import from Safari?",
                  u"Import Safari's available bookmarks with Chromium's "
                  u"native importer. Safari itself is not changed.",
                  u"Import",
                  base::BindOnce(
                      [](base::WeakPtr<BrowserWindowInterface> weak,
                         user_data_importer::SourceProfile profile) {
                        BrowserWindowInterface* browser = weak.get();
                        if (!browser || !browser->GetWindow()) {
                          return;
                        }
                        auto* host = new ExternalProcessImporterHost();
                        host->set_observer(
                            new NativeImportObserver(weak, u"Safari"));
                        host->set_parent_window(
                            browser->GetWindow()->GetNativeWindow());
                        host->StartImportSettings(
                            profile, browser->GetProfile(),
                            profile.services_supported,
                            new ProfileWriter(browser->GetProfile()));
                      },
                      browser, source));
              return;
            }
            ShowToast(browser.get(), u"No readable Safari data found");
          },
          weak_browser, std::move(list)));
}
#endif

}  // namespace

#if !BUILDFLAG(IS_MAC)
base::FilePath ImportApplicationPath(ImportSource source) {
  return {};
}

gfx::ImageSkia ImportSourceIcon(ImportSource source) {
  return {};
}
#endif

void ProbeImportSources(base::OnceCallback<void(SourceStatuses)> done) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce([]() {
        SourceStatuses out;
        // Probe the same source as ReadArc. An explicit export must not depend
        // on whether a real Arc profile happens to exist on this computer.
        const base::FilePath given =
            base::CommandLine::ForCurrentProcess()->GetSwitchValuePath(
                "ramosus-import-arc-file");
        const std::vector<base::FilePath> candidates =
            given.empty() ? ArcCandidates()
                          : std::vector<base::FilePath>{given};
        out.arc = SourceStatus::kNotFound;
        for (const base::FilePath& path : candidates) {
          base::File file(path, base::File::FLAG_OPEN | base::File::FLAG_READ);
          if (file.IsValid()) {
            out.arc = SourceStatus::kAvailable;
            break;
          }
          if (file.error_details() == base::File::FILE_ERROR_ACCESS_DENIED) {
            out.arc = SourceStatus::kBlocked;
          }
        }
        out.zen = FindMozillaProfile(ImportSource::kZen)
                      ? SourceStatus::kAvailable
                      : SourceStatus::kNotFound;
        out.firefox = FindMozillaProfile(ImportSource::kFirefox)
                          ? SourceStatus::kAvailable
                          : SourceStatus::kNotFound;
#if BUILDFLAG(IS_MAC)
        // A leftover profile is not an installed browser. LaunchServices is
        // authoritative; an explicit export remains usable on any machine.
        if (given.empty() &&
            ImportApplicationPath(ImportSource::kArc).empty()) {
          out.arc = SourceStatus::kNotFound;
        }
        if (ImportApplicationPath(ImportSource::kZen).empty()) {
          out.zen = SourceStatus::kNotFound;
        }
        if (ImportApplicationPath(ImportSource::kFirefox).empty()) {
          out.firefox = SourceStatus::kNotFound;
        }
        out.safari = ImportApplicationPath(ImportSource::kSafari).empty()
                         ? SourceStatus::kNotFound
                         : SourceStatus::kAvailable;
#endif
        const base::FilePath chrome_given =
            base::CommandLine::ForCurrentProcess()->GetSwitchValuePath(
                "ramosus-import-chrome-file");
        std::string chrome_profile;
        const base::FilePath chrome_file = ChromeBookmarksFile(&chrome_profile);
        const bool chrome_installed =
            !chrome_given.empty() ||
            !ImportApplicationPath(ImportSource::kChrome).empty();
        if (chrome_installed) {
          // Installation and readable data are separate: an installed browser
          // stays visible even when its most recent profile has no bookmarks.
          out.chrome = SourceStatus::kAvailable;
          base::File file(chrome_file,
                          base::File::FLAG_OPEN | base::File::FLAG_READ);
          if (!file.IsValid() &&
              file.error_details() == base::File::FILE_ERROR_ACCESS_DENIED) {
            out.chrome = SourceStatus::kBlocked;
          }
        }
        return out;
      }),
      std::move(done));
}

void ImportTabs(BrowserWindowInterface* browser, ImportSource source) {
  if (source == ImportSource::kChrome) {
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
        base::BindOnce(&ReadChrome),
        base::BindOnce(&ApplyChrome, browser->GetWeakPtr()));
    return;
  }
  if (source == ImportSource::kSafari) {
#if BUILDFLAG(IS_MAC)
    ImportSafari(browser->GetWeakPtr());
#else
    ShowToast(browser, u"Safari import is available on macOS");
#endif
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(
          [](ImportSource source) {
            return source == ImportSource::kArc ? ReadArc()
                                                : ReadMozilla(source);
          },
          source),
      base::BindOnce(&Apply, browser->GetWeakPtr(), source));
}

}  // namespace mori

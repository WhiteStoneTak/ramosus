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
#include "base/feature_list.h"
#include "base/files/file.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/memory/raw_ptr.h"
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
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_import_sheet.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "chrome/browser/ui/views/ramosus/ramosus_little.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "chrome/browser/ui/views/ramosus/ramosus_themes.h"
#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/serialized_user_agent_override.h"
#include "components/user_data_importer/common/imported_bookmark_entry.h"
#include "ui/base/base_window.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/color_utils.h"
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

// Every profile a profiles.ini lists (its Name, its folder, and whether it
// is the one in use), for importing several at once.
struct MozillaProfileRef {
  std::string name;
  base::FilePath path;
};
std::vector<MozillaProfileRef> ProfilesFromIni(const base::FilePath& root) {
  std::vector<MozillaProfileRef> out;
  std::string ini;
  if (!base::ReadFileToString(root.AppendASCII("profiles.ini"), &ini)) {
    return out;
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
  for (const auto& [name, values] : sections) {
    if (!name.starts_with("Profile")) {
      continue;
    }
    auto path = values.find("Path");
    if (path == values.end() || path->second.empty()) {
      continue;
    }
    auto relative = values.find("IsRelative");
    MozillaProfileRef ref;
    ref.path = relative != values.end() && relative->second == "0"
                   ? base::FilePath::FromUTF8Unsafe(path->second)
                   : root.Append(base::FilePath::FromUTF8Unsafe(path->second));
    auto label = values.find("Name");
    ref.name = label != values.end() && !label->second.empty()
                   ? label->second
                   : ref.path.BaseName().AsUTF8Unsafe();
    out.push_back(std::move(ref));
  }
  return out;
}

// The profiles.ini folders a source can have (the same list FindMozillaProfile
// walks).
std::vector<base::FilePath> MozillaRoots(ImportSource source) {
  std::vector<base::FilePath> out;
#if BUILDFLAG(IS_WIN)
  base::FilePath roaming;
  base::PathService::Get(base::DIR_ROAMING_APP_DATA, &roaming);
  out.push_back(source == ImportSource::kZen
                    ? roaming.AppendASCII("zen")
                    : roaming.AppendASCII("Mozilla").AppendASCII("Firefox"));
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
    out.push_back(home.AppendASCII(root));
  }
#endif
  return out;
}

Imported ReadMozillaProfile(const base::FilePath& profile);

// Zen and Firefox (one window, 2026-12-15): when more than one profile has
// something to bring over, each becomes a profile of the import sheet (all
// into this Ramosus profile); otherwise the profile in use, as before.
Imported ReadMozilla(ImportSource source) {
  std::optional<base::FilePath> in_use = FindMozillaProfile(source);
  std::vector<importer::ImportedProfile> profiles;
  std::set<base::FilePath> seen;
  for (const base::FilePath& root : MozillaRoots(source)) {
    for (MozillaProfileRef& ref : ProfilesFromIni(root)) {
      if (!seen.insert(ref.path).second) {
        continue;
      }
      Imported one = ReadMozillaProfile(ref.path);
      size_t tabs = one.favorites.size();
      for (const ImportedSpace& space : one.spaces) {
        tabs += space.tabs.size();
      }
      if (!one.found || tabs == 0) {
        continue;
      }
      importer::ImportedProfile profile;
      profile.id = ref.path.BaseName().AsUTF8Unsafe();
      profile.name = std::move(ref.name);
      profile.is_default = in_use && *in_use == ref.path;
      profile.favorites = std::move(one.favorites);
      profile.spaces = std::move(one.spaces);
      profiles.push_back(std::move(profile));
    }
  }
  if (profiles.size() > 1) {
    // The profile in use first, as Arc's Default.
    std::ranges::stable_partition(
        profiles, [](const importer::ImportedProfile& profile) {
          return profile.is_default;
        });
    Imported out;
    out.found = true;
    out.profiles = std::move(profiles);
    return out;
  }
  return in_use ? ReadMozillaProfile(*in_use) : Imported();
}

Imported ReadMozillaProfile(const base::FilePath& profile) {
  for (const char* name :
       {"zen-sessions.jsonlz4", "sessionstore-backups/recovery.jsonlz4",
        "sessionstore.jsonlz4", "sessionstore-backups/previous.jsonlz4"}) {
    std::string bytes;
    if (!base::ReadFileToString(profile.AppendASCII(name), &bytes)) {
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
  // The names Arc shows for its profiles ("Work", not "Profile 1"), from
  // its Chromium Local State. Only read, like the sidebar; optional.
  std::map<std::string, std::string> profile_names;
  {
    base::FilePath local_state =
        base::CommandLine::ForCurrentProcess()->GetSwitchValuePath(
            "ramosus-import-arc-local-state");
    if (local_state.empty() && given.empty()) {
      local_state = ArcFolder().AppendASCII("User Data").AppendASCII("Local State");
    }
    std::string text;
    if (!local_state.empty() &&
        ReadWithReason(local_state, &text) == ReadResult::kOk) {
      if (std::optional<base::Value> json =
              base::JSONReader::Read(text, base::JSON_PARSE_RFC)) {
        profile_names = importer::ParseArcProfileNames(*json);
      }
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
    Imported imported =
        json ? importer::ParseArcSidebar(*json, profile_names) : Imported();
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

// Reads one Chrome Bookmarks file.
importer::ImportedBookmarks ReadChromeBookmarks(const base::FilePath& path,
                                                std::string profile_name) {
  importer::ImportedBookmarks out;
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

// One window (2026-12-15): every Chrome profile with bookmarks, the one used
// last first, then the others in Local State's order. With none, one entry
// that says why (blocked before unrecognised before not found).
std::vector<importer::ImportedBookmarks> ReadChromeProfiles() {
  const base::FilePath explicit_file =
      base::CommandLine::ForCurrentProcess()->GetSwitchValuePath(
          "ramosus-import-chrome-file");
  if (!explicit_file.empty()) {
    return {ReadChromeBookmarks(explicit_file, "Chrome")};
  }
  const base::FilePath root = ChromeRoot();
  std::vector<std::pair<std::string, std::string>> profiles;  // dir, name
  std::string local_state_text;
  if (!root.empty() && base::ReadFileToString(root.AppendASCII("Local State"),
                                              &local_state_text)) {
    if (auto local_state =
            base::JSONReader::Read(local_state_text, base::JSON_PARSE_RFC)) {
      std::string last_used;
      if (const std::string* last = local_state->GetDict().FindStringByDottedPath(
              "profile.last_used")) {
        last_used = *last;
      }
      if (const base::DictValue* cache =
              local_state->GetDict().FindDictByDottedPath(
                  "profile.info_cache")) {
        for (const auto [dir, info] : *cache) {
          const std::string* name =
              info.is_dict() ? info.GetDict().FindString("name") : nullptr;
          profiles.emplace_back(dir, name && !name->empty() ? *name : dir);
        }
      }
      std::ranges::stable_partition(profiles, [&](const auto& profile) {
        return profile.first == last_used;
      });
    }
  }
  if (profiles.empty() && !root.empty()) {
    profiles.emplace_back("Default", "Chrome");
  }
  std::vector<importer::ImportedBookmarks> found;
  importer::ImportedBookmarks why;
  why.problem = importer::Problem::kNotFound;
  auto rank = [](importer::Problem problem) {
    return problem == importer::Problem::kBlocked        ? 2
           : problem == importer::Problem::kUnrecognized ? 1
                                                         : 0;
  };
  for (const auto& [dir, name] : profiles) {
    importer::ImportedBookmarks one = ReadChromeBookmarks(
        root.AppendASCII(dir).AppendASCII("Bookmarks"), name);
    if (one.found && !one.entries.empty()) {
      found.push_back(std::move(one));
    } else if (!one.found && rank(one.problem) > rank(why.problem)) {
      why.problem = one.problem;
    }
  }
  if (found.empty()) {
    return {why};
  }
  return found;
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

// The Ramosus light (kThemeGradients) nearest in hue to a source Space's
// colours; -1 for none or a grey one (it keeps the window's theme).
int NearestLight(const std::vector<uint32_t>& colors) {
  if (colors.empty()) {
    return -1;
  }
  const SkColor color = SkColorSetRGB((colors[0] >> 16) & 0xFF,
                                      (colors[0] >> 8) & 0xFF, colors[0] & 0xFF);
  color_utils::HSL hsl;
  color_utils::SkColorToHSL(color, &hsl);
  if (hsl.s < 0.15 || hsl.l < 0.08 || hsl.l > 0.94) {
    return -1;
  }
  int best = -1;
  double best_distance = 2;
  for (size_t i = 0; i < kThemeGradients.size(); ++i) {
    color_utils::HSL light;
    color_utils::SkColorToHSL(kThemeGradients[i].first, &light);
    double d = std::abs(light.h - hsl.h);
    d = std::min(d, 1 - d);
    if (d < best_distance) {
      best_distance = d;
      best = static_cast<int>(i);
    }
  }
  return best;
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
  // Each workspace or window becomes a Space of its own. A Space this import
  // creates takes the source's icon and colour (Arc); one that was already
  // here keeps the user's.
  std::set<std::u16string> existed;
  for (const SpaceInfo& info : ListSpaces(browser)) {
    existed.insert(info.name);
  }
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
    if (!existed.contains(base::UTF8ToUTF16(space_name)) &&
        (!space.icon.empty() || !space.colors.empty())) {
      for (const SpaceInfo& info : ListSpaces(browser)) {
        if (info.name != base::UTF8ToUTF16(space_name)) {
          continue;
        }
        if (!space.icon.empty() &&
            (IsLucideIcon(space.icon) || !base::IsStringASCII(space.icon))) {
          SetSpaceIcon(browser, info.id, space.icon);
        }
        if (const int light = NearestLight(space.colors); light >= 0) {
          SetSpaceLight(browser, info.id, light);
        }
        break;
      }
    }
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

const char16_t* SourceName(ImportSource source) {
  return source == ImportSource::kZen       ? u"Zen"
         : source == ImportSource::kFirefox ? u"Firefox"
         : source == ImportSource::kChrome  ? u"Chrome"
         : source == ImportSource::kSafari  ? u"Safari"
                                            : u"Arc";
}

// The Ramosus profiles an Arc import may reuse, and the one it runs in.
std::vector<importer::ExistingProfile> ExistingProfiles() {
  std::vector<importer::ExistingProfile> out;
  for (const ProfileAttributesEntry* entry :
       g_browser_process->profile_manager()
           ->GetProfileAttributesStorage()
           .GetAllProfilesAttributes()) {
    if (entry->IsOmitted()) {
      continue;
    }
    out.push_back({entry->GetPath().BaseName().AsUTF8Unsafe(),
                   base::UTF16ToUTF8(entry->GetName())});
  }
  return out;
}

importer::ExistingProfile CurrentProfile(BrowserWindowInterface* browser) {
  Profile* profile = browser ? browser->GetProfile() : nullptr;
  if (!profile || !profile->IsRegularProfile()) {
    return {};
  }
  const base::FilePath path = profile->GetOriginalProfile()->GetPath();
  importer::ExistingProfile current{path.BaseName().AsUTF8Unsafe(), ""};
  if (ProfileAttributesEntry* entry = g_browser_process->profile_manager()
                                          ->GetProfileAttributesStorage()
                                          .GetProfileAttributesWithPath(path)) {
    current.name = base::UTF16ToUTF8(entry->GetName());
  }
  return current;
}

std::vector<importer::ArcProfileImport> PlanFor(
    BrowserWindowInterface* origin,
    importer::Imported imported,
    const std::vector<size_t>& selected) {
  std::map<std::string, std::string> remembered;
  if (origin && origin->GetProfile()->IsRegularProfile()) {
    for (const importer::ImportedProfile& profile : imported.profiles) {
      if (std::optional<std::string> dir =
              ArcImportTarget(origin->GetProfile(), profile.id)) {
        remembered[profile.id] = *dir;
      }
    }
  }
  // One window: everything into this profile (kRamosusSpacesFromOtherProfiles
  // off, the default). With it on, a Ramosus profile per Arc profile.
  if (!base::FeatureList::IsEnabled(kRamosusSpacesFromOtherProfiles)) {
    return importer::PlanArcImportIntoOneProfile(std::move(imported), selected,
                                                 CurrentProfile(origin));
  }
  return importer::PlanArcProfileImports(std::move(imported), selected,
                                         ExistingProfiles(),
                                         CurrentProfile(origin), remembered);
}

ImportSheetCard CardFor(std::u16string title,
                        const std::vector<ImportedSpace>& spaces,
                        size_t favorites) {
  ImportSheetCard card;
  card.title = std::move(title);
  card.favorites = favorites;
  std::set<std::string> folders;
  for (const ImportedSpace& space : spaces) {
    card.tabs += space.tabs.size();
    for (const ImportedTab& tab : space.tabs) {
      if (tab.folder) {
        folders.insert(space.name + "/" + tab.folder->id);
      }
    }
    card.spaces.push_back(
        {base::UTF8ToUTF16(space.name.empty() ? std::string("Imported")
                                              : space.name),
         space.icon, space.colors});
  }
  card.folders = folders.size();
  return card;
}

ImportSheetCard::Destination SheetDestination(importer::ArcDestination d) {
  switch (d) {
    case importer::ArcDestination::kCurrent:
      return ImportSheetCard::Destination::kCurrent;
    case importer::ArcDestination::kExisting:
      return ImportSheetCard::Destination::kExisting;
    case importer::ArcDestination::kNew:
      return ImportSheetCard::Destination::kNew;
  }
  return ImportSheetCard::Destination::kNew;
}

// The names CommitToBrowser gives the source's Spaces.
std::vector<std::string> SpaceNames(const std::vector<ImportedSpace>& spaces) {
  std::vector<std::string> names;
  int unnamed = 0;
  for (const ImportedSpace& space : spaces) {
    names.push_back(space.name.empty()
                        ? "Imported " + base::NumberToString(++unnamed)
                        : space.name);
  }
  return names;
}

std::u16string AddedText(int added, size_t spaces) {
  if (added <= 0) {
    return u"Already here — nothing new to add";
  }
  return base::NumberToString16(added) + (added == 1 ? u" item" : u" items") +
         u" added across " + base::NumberToString16(spaces) +
         (spaces == 1 ? u" Space" : u" Spaces");
}

// Imports each selected Arc profile in turn, reporting to the import sheet.
// Arc's Default profile goes into the window's own profile; the others into
// the Ramosus profile an earlier import made for them, or a new one. Owns
// itself until done. Sequential creation avoids races for Chromium's next
// profile directory. With Identities on, each other profile's window is
// ordered out as soon as it opens, so the import never leaves a window per
// profile on screen (its Spaces join this window's bar).
class ArcMultiProfileImport {
 public:
  static void Start(base::WeakPtr<BrowserWindowInterface> origin,
                    std::vector<importer::ArcProfileImport> plans,
                    std::vector<size_t> card_indices,
                    base::WeakPtr<ImportSheetController> sheet,
                    ImportSource source = ImportSource::kArc) {
    if (plans.empty()) {
      return;
    }
    (new ArcMultiProfileImport(std::move(origin), std::move(plans),
                               std::move(card_indices), std::move(sheet),
                               source))
        ->RunNext();
  }

  ArcMultiProfileImport(const ArcMultiProfileImport&) = delete;
  ArcMultiProfileImport& operator=(const ArcMultiProfileImport&) = delete;

 private:
  ArcMultiProfileImport(base::WeakPtr<BrowserWindowInterface> origin,
                        std::vector<importer::ArcProfileImport> plans,
                        std::vector<size_t> card_indices,
                        base::WeakPtr<ImportSheetController> sheet,
                        ImportSource source)
      : source_(source),
        origin_(std::move(origin)),
        origin_profile_(origin_ ? origin_->GetProfile() : nullptr),
        plans_(std::move(plans)),
        card_indices_(std::move(card_indices)),
        sheet_(std::move(sheet)) {}

  ~ArcMultiProfileImport() = default;

  void Report(ImportCardState state, const std::u16string& detail) {
    if (sheet_ && next_ < card_indices_.size()) {
      sheet_->SetCardState(card_indices_[next_], state, detail);
    }
  }

  const std::u16string Destination() const {
    return base::UTF8ToUTF16(plans_[next_].destination_name);
  }

  void RunNext() {
    if (next_ == plans_.size() ||
        (g_browser_process && g_browser_process->IsShuttingDown())) {
      Finish();
      return;
    }
    const importer::ArcProfileImport& plan = plans_[next_];
    switch (plan.destination) {
      case importer::ArcDestination::kCurrent:
        if (!origin_) {
          CompleteCurrent(false, u"The window was closed");
          return;
        }
        Report(ImportCardState::kWorking,
               u"Adding " + base::NumberToString16(plan.source.spaces.size()) +
                   (plan.source.spaces.size() == 1 ? u" Space" : u" Spaces") +
                   u" to this profile…");
        // Let the sheet draw the state before the (synchronous) commit.
        base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(&ArcMultiProfileImport::ImportCurrent,
                                      weak_factory_.GetWeakPtr(), origin_));
        return;
      case importer::ArcDestination::kExisting: {
        Report(ImportCardState::kWorking, u"Opening “" + Destination() + u"”…");
        const base::FilePath path =
            g_browser_process->profile_manager()->user_data_dir().AppendASCII(
                plan.destination_dir);
        if (!g_browser_process->profile_manager()->LoadProfileByPath(
                path, /*incognito=*/false,
                base::BindOnce(&ArcMultiProfileImport::OnProfileCreated,
                               weak_factory_.GetWeakPtr()))) {
          CompleteCurrent(false, u"Couldn’t open “" + Destination() + u"”");
        }
        return;
      }
      case importer::ArcDestination::kNew:
        Report(ImportCardState::kWorking,
               u"Creating the profile “" + Destination() + u"”…");
        ProfileManager::CreateMultiProfileAsync(
            Destination(), profiles::GetPlaceholderAvatarIndex(),
            /*is_hidden=*/false,
            base::BindOnce(&ArcMultiProfileImport::OnProfileCreated,
                           weak_factory_.GetWeakPtr()));
        return;
    }
  }

  void OnProfileCreated(Profile* profile) {
    if (!profile) {
      CompleteCurrent(false, u"Couldn’t create the profile");
      return;
    }
    target_dir_ = profile->GetPath().BaseName().AsUTF8Unsafe();
    profiles::OpenBrowserWindowForProfile(
        base::BindOnce(&ArcMultiProfileImport::OnBrowserOpened,
                       weak_factory_.GetWeakPtr()),
        /*always_create=*/false, /*is_new_profile=*/false,
        /*open_command_line_urls=*/false, profile);
  }

  void OnBrowserOpened(BrowserWindowInterface* browser) {
    if (!browser) {
      CompleteCurrent(false, u"Couldn’t open a window for it");
      return;
    }
    // Out of sight at once (Identities): its Spaces are filled in while the
    // user stays in the window the import started from.
    if (origin_ && TuckAwayIdentityWindow(browser, origin_.get())) {
      tucked_away_ = true;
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
    Report(ImportCardState::kWorking,
           u"Adding " +
               base::NumberToString16(plans_[next_].source.spaces.size()) +
               (plans_[next_].source.spaces.size() == 1 ? u" Space" : u" Spaces") +
               u" to “" + Destination() + u"”…");
    if (SpacesReady(browser->GetProfile())) {
      ImportCurrent(browser->GetWeakPtr());
      return;
    }
    spaces_subscription_ = AddSpacesChangedCallback(
        browser->GetProfile(),
        base::BindRepeating(&ArcMultiProfileImport::OnSpacesChanged,
                            weak_factory_.GetWeakPtr(), browser->GetWeakPtr()));
  }

  void OnSpacesChanged(base::WeakPtr<BrowserWindowInterface> browser) {
    if (!browser) {
      CompleteCurrent(false, u"Its window was closed");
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
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&ArcMultiProfileImport::CompleteClosedTarget,
                                  weak_factory_.GetWeakPtr(), index));
  }

  void CompleteClosedTarget(size_t index) {
    if (index == next_ && target_closed_) {
      CompleteCurrent(false, u"Its window was closed");
    }
  }

  void ImportCurrent(base::WeakPtr<BrowserWindowInterface> browser) {
    if (!browser || target_closed_) {
      CompleteCurrent(false, u"Its window was closed");
      return;
    }
    importer::ArcProfileImport& plan = plans_[next_];
    const size_t space_count = plan.source.spaces.size();
    const std::vector<std::string> names = SpaceNames(plan.source.spaces);
    const std::vector<std::string> before = SpaceIds(browser.get());
    Imported imported;
    imported.found = true;
    imported.favorites = std::move(plan.source.favorites);
    imported.spaces = std::move(plan.source.spaces);
    const int added =
        CommitToBrowser(browser.get(), source_, std::move(imported),
                        /*show_result=*/false);
    if (added < 0) {
      CompleteCurrent(false, u"Its Spaces were still loading");
      return;
    }
    // A profile made just now, or one that had only its starter Space,
    // shows only what came over, not the empty Home every profile starts
    // with (owner report: two empty Homes after an import).
    if (space_count > 0 &&
        (plan.destination == importer::ArcDestination::kNew ||
         before.size() == 1)) {
      RemoveStarterSpaces(browser.get(), before, names);
    }
    // Next time this Arc profile goes to the same place.
    if (source_ == ImportSource::kArc && origin_profile_ &&
        plan.destination != importer::ArcDestination::kCurrent &&
        !target_dir_.empty()) {
      SetArcImportTarget(origin_profile_, plan.source.id, target_dir_);
    }
    if (plan.destination != importer::ArcDestination::kCurrent && origin_ &&
        !tucked_away_ && TuckAwayIdentityWindow(browser.get(), origin_.get())) {
      tucked_away_ = true;
    }
    if (plan.destination != importer::ArcDestination::kCurrent) {
      last_imported_ = browser;
    }
    CompleteCurrent(true, AddedText(added, space_count));
  }

  void CompleteCurrent(bool imported, const std::u16string& detail) {
    spaces_subscription_ = {};
    target_closed_subscription_ = {};
    target_closed_ = false;
    target_dir_.clear();
    Report(imported ? ImportCardState::kDone : ImportCardState::kFailed, detail);
    if (imported) {
      ++imported_count_;
    } else if (next_ < plans_.size()) {
      failed_profiles_.push_back(base::UTF8ToUTF16(plans_[next_].source.name));
    }
    ++next_;
    // A beat between profiles, so each card's change can be seen.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&ArcMultiProfileImport::RunNext,
                       weak_factory_.GetWeakPtr()),
        gfx::Animation::PrefersReducedMotion() ? base::TimeDelta()
                                               : base::Milliseconds(220));
  }

  void Finish() {
    if (g_browser_process && g_browser_process->IsShuttingDown()) {
      delete this;
      return;
    }
    const bool stay = origin_ && (tucked_away_ || !last_imported_);
    BrowserWindowInterface* browser =
        stay ? origin_.get()
             : (last_imported_ ? last_imported_.get() : origin_.get());
    if (browser && browser->GetWindow()) {
      browser->GetWindow()->Activate();
    }
    const bool partial = !failed_profiles_.empty();
    const std::u16string name = SourceName(source_);
    const std::u16string title =
        !partial ? name + u" imported"
                 : (imported_count_ == 0 ? name + u" couldn’t be imported"
                                         : name + u" imported, with problems");
    std::u16string message;
    if (partial) {
      message = u"Not imported: " + base::JoinString(failed_profiles_, u", ") +
                u". Run the import again to retry; what came over stays. ";
    }
    const bool one_window = std::ranges::all_of(
        plans_, [](const importer::ArcProfileImport& plan) {
          return plan.destination == importer::ArcDestination::kCurrent;
        });
    if (one_window) {
      // Everything went into this profile (one window, the default).
      message += u"Every Space is in this window’s bar, in " + name +
                 u"’s order. Sign-ins stay in " + name +
                 u": sign in again where you need to. " + name +
                 u" wasn’t changed.";
    } else {
      message +=
          stay ? u"Its Spaces are in this window’s bar, in " + name +
                     u"’s order. Each profile keeps its own sign-ins, history "
                     u"and passwords. " + name + u" wasn’t changed."
               : u"Each profile has its own Spaces, sign-ins, history and "
                 u"passwords. " + name + u" wasn’t changed.";
    }
    if (sheet_) {
      sheet_->ShowFinished(title, message, imported_count_ > 0,
                           stay && imported_count_ > 0 && origin_ &&
                               SpaceSearchAvailable(origin_.get()));
    } else if (browser) {
      ShowMessageDialog(browser, title, message, u"Done");
    }
    delete this;
  }

  const ImportSource source_;
  base::WeakPtr<BrowserWindowInterface> origin_;
  raw_ptr<Profile> origin_profile_ = nullptr;
  base::WeakPtr<BrowserWindowInterface> last_imported_;
  std::vector<importer::ArcProfileImport> plans_;
  std::vector<size_t> card_indices_;
  base::WeakPtr<ImportSheetController> sheet_;
  size_t next_ = 0;
  size_t imported_count_ = 0;
  std::vector<std::u16string> failed_profiles_;
  std::string target_dir_;
  bool target_closed_ = false;
  bool tucked_away_ = false;
  base::CallbackListSubscription spaces_subscription_;
  base::CallbackListSubscription target_closed_subscription_;
  base::WeakPtrFactory<ArcMultiProfileImport> weak_factory_{this};
};

// The sheet for a source's profiles (Arc's, or several Firefox or Zen
// profiles): one card each, every one chosen.
void ShowProfilesSheet(base::WeakPtr<BrowserWindowInterface> weak_browser,
                       ImportSource source,
                       Imported imported) {
  BrowserWindowInterface* browser = weak_browser.get();
  if (!browser) {
    return;
  }
  std::vector<size_t> all(imported.profiles.size());
  for (size_t i = 0; i < all.size(); ++i) {
    all[i] = i;
  }
  const std::u16string name = SourceName(source);
  ImportSheetSpec spec;
  spec.source_name = name;
  spec.source_icon = ImportSourceIcon(source);
  spec.title = u"Import from " + name;
  const bool many = imported.profiles.size() > 1;
  const bool own_profiles =
      source == ImportSource::kArc &&
      base::FeatureList::IsEnabled(kRamosusSpacesFromOtherProfiles);
  spec.subtitle =
      many && own_profiles
          ? u"Each Arc profile comes over with its Spaces, folders and pinned "
            u"tabs, into a Ramosus profile of its own. Arc is only read."
      : many
          ? u"Every " + name + u" profile’s " +
                (source == ImportSource::kFirefox ? u"windows" : u"Spaces") +
                u" come into this window as Spaces, with their folders and "
                u"pinned tabs. A name two profiles share gets the profile’s "
                u"name. Sign-ins stay in " + name + u". " + name +
                u" is only read."
          : u"Spaces come over with their folders, pinned tabs, icons and "
            u"colours; one with the same name is added to. " + name +
                u" is only read.";
  spec.start_label = u"Import";
  for (const importer::ArcProfileImport& plan :
       source == ImportSource::kArc
           ? PlanFor(browser, imported, all)
           : importer::PlanArcImportIntoOneProfile(imported, all,
                                                   CurrentProfile(browser))) {
    ImportSheetCard card = CardFor(base::UTF8ToUTF16(plan.source.name),
                                   plan.source.spaces,
                                   plan.source.favorites.size());
    card.destination = SheetDestination(plan.destination);
    card.destination_name = base::UTF8ToUTF16(plan.destination_name);
    spec.cards.push_back(std::move(card));
  }
  ShowImportSheet(
      browser, std::move(spec),
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> origin, ImportSource source,
             Imported value, std::vector<size_t> selected,
             base::WeakPtr<ImportSheetController> sheet) {
            if (!origin) {
              return;
            }
            std::vector<importer::ArcProfileImport> plans =
                source == ImportSource::kArc
                    ? PlanFor(origin.get(), std::move(value), selected)
                    : importer::PlanArcImportIntoOneProfile(
                          std::move(value), selected,
                          CurrentProfile(origin.get()));
            ArcMultiProfileImport::Start(origin, std::move(plans), selected,
                                         std::move(sheet), source);
          },
          weak_browser, source, std::move(imported)));
}

// Zen, Firefox and an Arc export without profiles: one card, into this
// window's profile.
void ShowSingleImportSheet(base::WeakPtr<BrowserWindowInterface> weak_browser,
                           ImportSource source,
                           Imported imported) {
  BrowserWindowInterface* browser = weak_browser.get();
  if (!browser) {
    return;
  }
  const std::u16string name = SourceName(source);
  ImportSheetSpec spec;
  spec.source_name = name;
  spec.source_icon = ImportSourceIcon(source);
  spec.title = u"Import from " + name;
  spec.subtitle = u"Each " +
                  std::u16string(source == ImportSource::kFirefox
                                     ? u"window"
                                     : (source == ImportSource::kZen
                                            ? u"workspace"
                                            : u"Space")) +
                  u" becomes a Space with its folders and pinned tabs. Spaces "
                  u"with the same name are added to, never doubled. " +
                  name + u" is only read.";
  spec.start_label = u"Import";
  ImportSheetCard card =
      CardFor(name, imported.spaces, imported.favorites.size());
  card.destination = ImportSheetCard::Destination::kCurrent;
  card.destination_name = base::UTF8ToUTF16(CurrentProfile(browser).name);
  spec.cards.push_back(std::move(card));
  ShowImportSheet(
      browser, std::move(spec),
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> origin, ImportSource source,
             Imported value, std::vector<size_t>,
             base::WeakPtr<ImportSheetController> sheet) {
            if (!origin) {
              return;
            }
            const size_t spaces = value.spaces.size();
            const std::vector<std::string> names = SpaceNames(value.spaces);
            const std::vector<std::string> before = SpaceIds(origin.get());
            if (sheet) {
              sheet->SetCardState(0, ImportCardState::kWorking,
                                  u"Adding " + base::NumberToString16(spaces) +
                                      (spaces == 1 ? u" Space…" : u" Spaces…"));
            }
            const int added =
                CommitToBrowser(origin.get(), source, std::move(value),
                                /*show_result=*/false);
            if (added >= 0 && spaces > 0 && before.size() == 1) {
              RemoveStarterSpaces(origin.get(), before, names);
            }
            if (!sheet) {
              return;
            }
            const std::u16string name = SourceName(source);
            if (added < 0) {
              sheet->SetCardState(0, ImportCardState::kFailed,
                                  u"Spaces were still loading");
              sheet->ShowFinished(name + u" couldn’t be imported",
                                  u"Ramosus was still loading its Spaces. "
                                  u"Try the import again in a moment.",
                                  false, false);
              return;
            }
            sheet->SetCardState(0, ImportCardState::kDone,
                                AddedText(added, spaces));
            sheet->ShowFinished(
                name + u" imported",
                u"Its Spaces are in the bar with their folders and pinned "
                u"tabs. " +
                    name + u" wasn’t changed.",
                true, SpaceSearchAvailable(origin.get()));
          },
          weak_browser, source, std::move(imported)));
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
  // Arc's top saved tabs belong to a profile, just like its Spaces. Every
  // Arc profile is one card of the import sheet: the Default one goes into
  // this window's profile, the others into their own Ramosus profiles.
  // Several Firefox or Zen profiles: a card each, like Arc's (into this
  // profile, one window).
  if (!imported.profiles.empty()) {
    size_t tabs = 0;
    size_t favorites = 0;
    for (const auto& profile : imported.profiles) {
      favorites += profile.favorites.size();
      for (const auto& space : profile.spaces) {
        tabs += space.tabs.size();
      }
    }
    if (tabs == 0 && favorites == 0) {
      ShowToast(browser, std::u16string(u"Nothing to import from ") + name);
      return;
    }
    ShowProfilesSheet(weak_browser, source, std::move(imported));
    return;
  }
  size_t tab_count = 0;
  for (const ImportedSpace& space : imported.spaces) {
    tab_count += space.tabs.size();
  }
  if (tab_count == 0 && imported.favorites.empty()) {
    ShowToast(browser, std::u16string(u"Nothing to import from ") + name);
    return;
  }
  ShowSingleImportSheet(weak_browser, source, std::move(imported));
}

// Adds Chrome's bookmarks (duplicate addresses skipped). With
// `new_bookmarks`, reports how many new addresses came over instead of
// showing a toast (-1: the bookmarks were still loading).
void CommitChrome(base::WeakPtr<BrowserWindowInterface> weak_browser,
                  importer::ImportedBookmarks imported,
                  int* new_bookmarks = nullptr) {
  BrowserWindowInterface* browser = weak_browser.get();
  if (!browser) {
    return;
  }
  bookmarks::BookmarkModel* model =
      BookmarkModelFactory::GetForBrowserContext(browser->GetProfile());
  if (!model || !model->loaded()) {
    if (new_bookmarks) {
      *new_bookmarks = -1;
      return;
    }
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
    if (new_bookmarks) {
      *new_bookmarks = 0;
      return;
    }
    ShowToast(browser, u"Everything from Chrome was already here");
    return;
  }
  auto writer = base::MakeRefCounted<ProfileWriter>(browser->GetProfile());
  writer->AddBookmarks(entries, u"Imported from Chrome");
  if (new_bookmarks) {
    *new_bookmarks = new_urls;
    return;
  }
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
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak,
             importer::ImportedBookmarks value) {
            CommitChrome(std::move(weak), std::move(value));
          },
          weak_browser, std::move(imported)));
}

// Chrome (one window, 2026-12-15): the import sheet, a card per Chrome
// profile with bookmarks, all into this profile (MergeChromeProfiles).
void ApplyChromeProfiles(base::WeakPtr<BrowserWindowInterface> weak_browser,
                         std::vector<importer::ImportedBookmarks> profiles) {
  BrowserWindowInterface* browser = weak_browser.get();
  if (!browser) {
    return;
  }
  if (profiles.empty() || !profiles.front().found) {
    ApplyChrome(weak_browser, profiles.empty() ? importer::ImportedBookmarks()
                                               : std::move(profiles.front()));
    return;
  }
  ImportSheetSpec spec;
  spec.source_name = u"Chrome";
  spec.source_icon = ImportSourceIcon(ImportSource::kChrome);
  spec.title = u"Import from Chrome";
  spec.subtitle =
      profiles.size() > 1
          ? u"Bookmarks from every Chrome profile come into this window. The "
            u"first keeps its bookmarks bar; each other one gets a folder "
            u"with its name. Addresses already here are skipped. Chrome is "
            u"only read."
          : u"Bookmarks and their folders come over; addresses already here "
            u"are skipped. Chrome is only read.";
  spec.start_label = u"Import";
  const std::u16string here = base::UTF8ToUTF16(CurrentProfile(browser).name);
  for (const importer::ImportedBookmarks& profile : profiles) {
    ImportSheetCard card;
    card.title = base::UTF8ToUTF16(profile.profile_name.empty()
                                       ? std::string("Chrome")
                                       : profile.profile_name);
    for (const auto& entry : profile.entries) {
      entry.is_folder ? ++card.folders : ++card.bookmarks;
    }
    card.destination = ImportSheetCard::Destination::kCurrent;
    card.destination_name = here;
    spec.cards.push_back(std::move(card));
  }
  ShowImportSheet(
      browser, std::move(spec),
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> origin,
             std::vector<importer::ImportedBookmarks> profiles,
             std::vector<size_t> selected,
             base::WeakPtr<ImportSheetController> sheet) {
            if (!origin) {
              return;
            }
            for (size_t index : selected) {
              if (sheet) {
                sheet->SetCardState(index, ImportCardState::kWorking,
                                    u"Adding bookmarks…");
              }
            }
            int added = 0;
            CommitChrome(origin,
                         importer::MergeChromeProfiles(profiles, selected),
                         &added);
            if (!sheet) {
              return;
            }
            for (size_t index : selected) {
              sheet->SetCardState(
                  index,
                  added < 0 ? ImportCardState::kFailed : ImportCardState::kDone,
                  added < 0 ? u"Bookmarks were still loading" : u"Added");
            }
            if (added < 0) {
              sheet->ShowFinished(u"Chrome couldn’t be imported",
                                  u"Bookmarks were still loading. Try the "
                                  u"import again in a moment.",
                                  false, false);
              return;
            }
            sheet->ShowFinished(
                u"Chrome imported",
                added == 0
                    ? u"Everything from Chrome was already here. Chrome "
                      u"wasn’t changed."
                    : base::NumberToString16(added) +
                          (added == 1 ? u" new bookmark" : u" new bookmarks") +
                          u" are in your bookmarks. Sign-ins stay in Chrome. "
                          u"Chrome wasn’t changed.",
                true, false);
          },
          weak_browser, std::move(profiles)));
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

gfx::ImageSkia RamosusAppIcon() {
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
        base::BindOnce(&ReadChromeProfiles),
        base::BindOnce(&ApplyChromeProfiles, browser->GetWeakPtr()));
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

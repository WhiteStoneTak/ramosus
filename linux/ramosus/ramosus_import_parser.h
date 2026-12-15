// Browser-neutral, read-only session parsing, shared with parser regressions.
#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_IMPORT_PARSER_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_IMPORT_PARSER_H_

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/json/json_writer.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "chrome/browser/ui/views/ramosus/ramosus_folder_tree.h"
#include "url/gurl.h"

namespace mori::importer {

struct ImportedFolder {
  // Source identity, scoped to a workspace; names are not identities.
  std::string id;
  std::string name;
  bool open = true;
  std::vector<ImportedFolder> ancestors = {};
};

struct ImportedTab {
  std::string url;
  std::string title;
  std::optional<ImportedFolder> folder;
};

// A Zen workspace, Firefox window or Arc space. Folder subtrees come first,
// followed by ordinary tabs. Favorites are imported separately.
struct ImportedSpace {
  std::string name;
  std::vector<ImportedTab> tabs;
  // Arc only: its emoji, or a Lucide name for one of Arc's own icons ("" if
  // none), and up to two theme colours as 0xRRGGBB (its solid colour or the
  // first stops of its gradient).
  std::string icon = {};
  std::vector<uint32_t> colors = {};
};

// Why nothing was found, when nothing was: the app is not there, macOS
// blocked reading its folder, or its file is not one we understand.
enum class Problem { kNone, kNotFound, kBlocked, kUnrecognized };

// Arc keeps Spaces and the saved tabs above them scoped to an Arc profile.
// Other importers use Imported::favorites/spaces directly.
struct ImportedProfile {
  std::string id;
  std::string name;
  bool is_default = false;
  std::vector<ImportedTab> favorites;
  std::vector<ImportedSpace> spaces;
};

struct Imported {
  bool found = false;
  Problem problem = Problem::kNone;
  std::vector<ImportedTab> favorites;
  std::vector<ImportedSpace> spaces;
  std::vector<ImportedProfile> profiles;
};

// Where one selected Arc profile goes:
//  kCurrent   the profile of the window the import runs in (Arc's Default
//             profile: like Arc, the main profile is the one already open);
//  kExisting  a Ramosus profile made for it by an earlier import (remembered,
//             or with its name), so importing again adds to it;
//  kNew       a new Ramosus profile named as in Arc.
// Owner report: every import made new profiles, Default included, so a
// re-import doubled them.
enum class ArcDestination { kCurrent, kExisting, kNew };

struct ArcProfileImport {
  ImportedProfile source;
  ArcDestination destination = ArcDestination::kNew;
  // The Ramosus profile's display name (kNew: the name it is created with).
  std::string destination_name;
  // kCurrent / kExisting: the profile folder's base name ("Profile 3").
  std::string destination_dir;
};

// A Ramosus profile the plan may reuse.
struct ExistingProfile {
  std::string dir;
  std::string name;
};

inline std::vector<ArcProfileImport> PlanArcProfileImports(
    Imported imported,
    const std::vector<size_t>& selected,
    const std::vector<ExistingProfile>& existing = {},
    const ExistingProfile& current = {},
    const std::map<std::string, std::string>& remembered = {}) {
  std::vector<ArcProfileImport> out;
  std::set<size_t> planned;
  std::set<std::string> used_dirs;
  std::set<std::string> used_names;
  for (const ExistingProfile& profile : existing) {
    used_names.insert(profile.name);
  }
  auto existing_dir = [&](std::string_view dir) -> const ExistingProfile* {
    for (const ExistingProfile& profile : existing) {
      if (profile.dir == dir) {
        return &profile;
      }
    }
    return nullptr;
  };
  for (size_t index : selected) {
    if (index >= imported.profiles.size() || !planned.insert(index).second) {
      continue;
    }
    ArcProfileImport plan;
    plan.source = std::move(imported.profiles[index]);
    const std::string name =
        plan.source.name.empty() ? std::string("Arc") : plan.source.name;
    const bool can_use_current =
        !current.dir.empty() && !used_dirs.contains(current.dir);
    if (plan.source.is_default && can_use_current) {
      plan.destination = ArcDestination::kCurrent;
      plan.destination_dir = current.dir;
      plan.destination_name = current.name;
      used_dirs.insert(current.dir);
      out.push_back(std::move(plan));
      continue;
    }
    // Remembered from an earlier import, if that profile is still there.
    const ExistingProfile* reuse = nullptr;
    if (auto it = remembered.find(plan.source.id); it != remembered.end()) {
      reuse = existing_dir(it->second);
    }
    // Else a profile with its name, or the name earlier versions gave it.
    if (!reuse) {
      for (const ExistingProfile& profile : existing) {
        if (profile.name == name || profile.name == "Arc — " + name) {
          reuse = &profile;
          break;
        }
      }
    }
    if (reuse && !used_dirs.contains(reuse->dir)) {
      plan.destination = reuse->dir == current.dir ? ArcDestination::kCurrent
                                                   : ArcDestination::kExisting;
      plan.destination_dir = reuse->dir;
      plan.destination_name = reuse->name;
      used_dirs.insert(reuse->dir);
      out.push_back(std::move(plan));
      continue;
    }
    std::string destination = name;
    for (size_t suffix = 2; !used_names.insert(destination).second; ++suffix) {
      destination = name + " " + base::NumberToString(suffix);
    }
    plan.destination = ArcDestination::kNew;
    plan.destination_name = std::move(destination);
    out.push_back(std::move(plan));
  }
  return out;
}

// One window (owner, 2026-12-15, "one profile"): every selected Arc profile
// goes into the current Ramosus profile, so switching between their Spaces
// never changes windows. One plan per selected profile, in the order chosen
// (the sheet reports each). A Space whose name another selected profile also
// uses is named "<name> (<Arc profile>)" (Arc's Default profile keeps the
// plain name), so the two stay two Spaces instead of being added together;
// the names do not depend on the order, so importing again adds to the same
// Spaces. Cookies and logins are not imported at all, so nothing of one Arc
// profile's sign-ins reaches another's Spaces through this.
inline std::vector<ArcProfileImport> PlanArcImportIntoOneProfile(
    Imported imported,
    const std::vector<size_t>& selected,
    const ExistingProfile& current) {
  std::vector<size_t> chosen;
  std::set<size_t> seen;
  for (size_t index : selected) {
    if (index < imported.profiles.size() && seen.insert(index).second) {
      chosen.push_back(index);
    }
  }
  std::map<std::string, size_t> owners;  // Space name -> profiles using it.
  for (size_t index : chosen) {
    std::set<std::string> names;
    for (const ImportedSpace& space : imported.profiles[index].spaces) {
      names.insert(space.name);
    }
    for (const std::string& name : names) {
      ++owners[name];
    }
  }
  std::vector<ArcProfileImport> out;
  for (size_t index : chosen) {
    ArcProfileImport plan;
    plan.source = std::move(imported.profiles[index]);
    const std::string profile_name =
        plan.source.name.empty() ? std::string("Arc") : plan.source.name;
    if (!plan.source.is_default) {
      for (ImportedSpace& space : plan.source.spaces) {
        if (owners[space.name] > 1) {
          space.name += " (" + profile_name + ")";
        }
      }
    }
    plan.destination = ArcDestination::kCurrent;
    plan.destination_dir = current.dir;
    plan.destination_name = current.name;
    out.push_back(std::move(plan));
  }
  return out;
}

// Chromium does not ship a Chrome-to-Chromium importer. Its stable Bookmarks
// JSON is nevertheless suitable for a read-only native import, with the same
// path representation used by ProfileWriter::AddBookmarks after conversion.
struct ImportedBookmark {
  bool is_folder = false;
  bool in_toolbar = false;
  std::string title;
  std::string url;
  std::vector<std::string> path;
  int64_t creation_time_us = 0;
};

struct ImportedBookmarks {
  bool found = false;
  Problem problem = Problem::kNone;
  std::string profile_name;
  std::vector<ImportedBookmark> entries;
};

// One window (2026-12-15): several Chrome profiles' bookmarks into one
// Ramosus profile. With one chosen, its bookmarks come over as they are.
// With more, the first chosen (the profile in use, listed first) keeps its
// bookmarks bar; every other one goes into a folder named after it, so two
// profiles' bars and folders never mix. Unknown or repeated indices are
// dropped.
inline ImportedBookmarks MergeChromeProfiles(
    const std::vector<ImportedBookmarks>& profiles,
    const std::vector<size_t>& selected) {
  ImportedBookmarks out;
  std::vector<size_t> chosen;
  std::set<size_t> seen;
  for (size_t index : selected) {
    if (index < profiles.size() && profiles[index].found &&
        seen.insert(index).second) {
      chosen.push_back(index);
    }
  }
  for (size_t i = 0; i < chosen.size(); ++i) {
    const ImportedBookmarks& profile = profiles[chosen[i]];
    out.found = true;
    if (out.profile_name.empty()) {
      out.profile_name = profile.profile_name;
    }
    for (ImportedBookmark entry : profile.entries) {
      if (i > 0) {
        const std::string folder =
            profile.profile_name.empty() ? std::string("Chrome")
                                         : profile.profile_name;
        entry.path.insert(entry.path.begin(), folder);
        entry.in_toolbar = false;
      }
      out.entries.push_back(std::move(entry));
    }
  }
  return out;
}

// Pages worth bringing over (not about:, chrome:, file: pages...).
inline bool Importable(const std::string& url) {
  const GURL gurl(url);
  return gurl.is_valid() && gurl.SchemeIsHTTPOrHTTPS();
}

inline const std::string* Str(const base::DictValue& dict,
                              std::string_view key) {
  return dict.FindString(key);
}

inline bool Flag(const base::DictValue& dict, std::string_view key) {
  return dict.FindBool(key).value_or(false);
}

// The page a session tab shows (`index` is 1-based into `entries`); for
// pinned tabs Zen remembers the page they were pinned at, which is where
// they reset to.
inline std::optional<ImportedTab> SessionTab(const base::DictValue& tab) {
  const base::DictValue* entry = nullptr;
  if (const base::DictValue* pinned =
          tab.FindDictByDottedPath("_zenPinnedInitialState.entry");
      pinned && Str(*pinned, "url")) {
    entry = pinned;
  }
  if (!entry) {
    const base::ListValue* entries = tab.FindList("entries");
    if (!entries || entries->empty()) {
      return std::nullopt;
    }
    const int index = tab.FindInt("index").value_or(entries->size());
    const size_t at =
        std::clamp<size_t>(index > 0 ? index - 1 : 0, 0, entries->size() - 1);
    entry = (*entries)[at].GetIfDict();
  }
  const std::string* url = entry ? Str(*entry, "url") : nullptr;
  if (!url || !Importable(*url)) {
    return std::nullopt;
  }
  std::string title;
  if (const std::string* label = Str(tab, "zenStaticLabel");
      label && !base::TrimWhitespaceASCII(*label, base::TRIM_ALL).empty()) {
    title = *label;
  } else if (const std::string* entry_title = Str(*entry, "title")) {
    title = *entry_title;
  }
  return ImportedTab{*url, title, std::nullopt};
}

inline ImportedFolder ZenFolder(
    const std::string& id,
    const std::map<std::string, const base::DictValue*>& folder_data) {
  std::vector<ImportedFolder> path;
  std::set<std::string> seen;
  std::string current = id;
  while (!current.empty() && seen.insert(current).second && seen.size() <= 32) {
    auto it = folder_data.find(current);
    if (it == folder_data.end()) {
      path.push_back({current, "Folder", true});
      break;
    }
    const auto& data = *it->second;
    const std::string* name = Str(data, "name");
    path.push_back({current, name && !name->empty() ? *name : "Folder",
                    !Flag(data, "collapsed")});
    const std::string* parent = Str(data, "parentId");
    current = parent ? *parent : std::string();
  }
  if (path.empty()) {
    return {id, "Folder", true};
  }
  ImportedFolder folder = path.front();
  folder.ancestors.assign(path.rbegin(), path.rend() - 1);
  return folder;
}

inline void OrderFolderTabs(std::vector<ImportedTab>& tabs) {
  std::vector<std::vector<std::string>> paths;
  for (const auto& tab : tabs) {
    std::vector<std::string> path;
    if (tab.folder) {
      for (const auto& ancestor : tab.folder->ancestors) {
        path.push_back(ancestor.id);
      }
      path.push_back(tab.folder->id);
    }
    paths.push_back(std::move(path));
  }
  std::vector<ImportedTab> ordered;
  for (const auto& row : FolderTreeRows(paths)) {
    if (row.tab) {
      ordered.push_back(std::move(tabs[*row.tab]));
    }
  }
  tabs = std::move(ordered);
}

inline Imported ParseMozillaSession(const base::Value& json) {
  Imported out;
  out.found = true;
  std::vector<const base::DictValue*> windows;
  if (const base::ListValue* list =
          json.is_dict() ? json.GetDict().FindList("windows") : nullptr) {
    for (const base::Value& window : *list) {
      if (const base::DictValue* dict = window.GetIfDict()) {
        windows.push_back(dict);
      }
    }
  } else if (json.is_dict()) {
    windows.push_back(&json.GetDict());  // Zen's zen-sessions.
  }
  auto tabs_of = [](const base::DictValue& window) {
    std::vector<const base::DictValue*> tabs;
    if (const base::ListValue* list = window.FindList("tabs")) {
      for (const base::Value& tab : *list) {
        if (const base::DictValue* dict = tab.GetIfDict()) {
          tabs.push_back(dict);
        }
      }
    }
    return tabs;
  };
  bool zen = false;
  for (const base::DictValue* window : windows) {
    if (window->Find("spaces")) {
      zen = true;
    }
    for (const base::DictValue* tab : tabs_of(*window)) {
      if (Str(*tab, "zenWorkspace")) {
        zen = true;
      }
    }
  }

  if (!zen) {
    // Firefox: a space per window; pinned tabs first, then the rest.
    int number = 0;
    for (const base::DictValue* window : windows) {
      ImportedSpace space;
      space.name = "Window " + base::NumberToString(++number);
      std::vector<ImportedTab> rest;
      for (const base::DictValue* tab : tabs_of(*window)) {
        if (Flag(*tab, "hidden")) {
          continue;
        }
        if (std::optional<ImportedTab> imported = SessionTab(*tab)) {
          (Flag(*tab, "pinned") ? space.tabs : rest).push_back(*imported);
        }
      }
      space.tabs.insert(space.tabs.end(), rest.begin(), rest.end());
      out.spaces.push_back(std::move(space));
    }
    return out;
  }

  // Zen: essentials become favorites; each workspace a space.
  std::vector<std::string> order;
  std::map<std::string, ImportedSpace> spaces;
  std::map<std::string, std::map<std::string, std::vector<ImportedTab>>>
      folders;
  std::map<std::string, const base::DictValue*> folder_data;
  for (const base::DictValue* window : windows) {
    if (const base::ListValue* list = window->FindList("spaces")) {
      for (const base::Value& item : *list) {
        const base::DictValue* dict = item.GetIfDict();
        const std::string* uuid = dict ? Str(*dict, "uuid") : nullptr;
        if (uuid && !spaces.contains(*uuid)) {
          order.push_back(*uuid);
          const std::string* name = Str(*dict, "name");
          spaces[*uuid].name = name ? *name : std::string();
        }
      }
    }
  }
  // Zen stores folder metadata separately from the member tabs. Keep IDs,
  // including when two folders have the same display name.
  for (const base::DictValue* window : windows) {
    for (const char* key : {"folders", "groups"}) {
      if (const base::ListValue* list = window->FindList(key)) {
        for (const base::Value& value : *list) {
          if (const base::DictValue* dict = value.GetIfDict()) {
            if (const std::string* id = Str(*dict, "id")) {
              folder_data.try_emplace(*id, dict);
            }
          }
        }
      }
    }
  }
  std::set<std::string> favorite_urls;
  for (const base::DictValue* window : windows) {
    for (const base::DictValue* tab : tabs_of(*window)) {
      if (Flag(*tab, "zenIsEmpty") || Flag(*tab, "zenIsGlance")) {
        continue;
      }
      std::optional<ImportedTab> imported = SessionTab(*tab);
      if (!imported) {
        continue;
      }
      if (Flag(*tab, "zenEssential")) {
        if (favorite_urls.insert(imported->url).second) {
          out.favorites.push_back(*imported);
        }
        continue;
      }
      // Tabs of a workspace the file doesn't list go to the first one.
      std::string workspace;
      if (const std::string* id = Str(*tab, "zenWorkspace");
          id && spaces.contains(*id)) {
        workspace = *id;
      } else if (!order.empty()) {
        workspace = order.front();
      }
      if (!spaces.contains(workspace)) {
        order.push_back(workspace);
        spaces[workspace];
      }
      if (const std::string* group = Str(*tab, "groupId")) {
        imported->folder = ZenFolder(*group, folder_data);
        folders[workspace][*group].push_back(*imported);
      }
      spaces[workspace].tabs.push_back(*imported);
    }
  }
  // A native folder needs a tab to carry its session data. As with New
  // Folder, give imported empty folders a blank tab so they survive restart.
  for (const auto& [id, data] : folder_data) {
    const std::string* owner = Str(*data, "workspaceId");
    const std::string workspace =
        owner && spaces.contains(*owner)
            ? *owner
            : (order.empty() ? std::string() : order.front());
    if (!spaces.contains(workspace)) {
      order.push_back(workspace);
      spaces[workspace];
    }
    if (!folders[workspace].contains(id)) {
      // A folder may only be described in one window, with its tabs in
      // another. Don't manufacture a second folder in the default workspace.
      const bool used = std::ranges::any_of(folders, [&](const auto& entry) {
        if (entry.second.contains(id)) {
          return true;
        }
        for (const auto& [child, tabs] : entry.second) {
          if (!tabs.empty() && tabs.front().folder &&
              std::ranges::any_of(
                  tabs.front().folder->ancestors,
                  [&](const auto& ancestor) { return ancestor.id == id; })) {
            return true;
          }
        }
        return false;
      });
      if (!used) {
        ImportedTab empty{"chrome://newtab/", "New Tab",
                          ZenFolder(id, folder_data)};
        folders[workspace][id].push_back(empty);
        spaces[workspace].tabs.push_back(std::move(empty));
      }
    }
  }
  for (const std::string& id : order) {
    ImportedSpace space = std::move(spaces[id]);
    OrderFolderTabs(space.tabs);
    out.spaces.push_back(std::move(space));
  }
  return out;
}

inline ImportedBookmarks ParseChromeBookmarks(const base::Value& json) {
  const base::DictValue* roots =
      json.is_dict() ? json.GetDict().FindDict("roots") : nullptr;
  if (!roots) {
    return {};
  }
  ImportedBookmarks out;
  out.found = true;
  auto walk = [&](auto& self, const base::DictValue& folder,
                  std::vector<std::string> path, bool in_toolbar,
                  bool is_root) -> void {
    const std::string* title = Str(folder, "name");
    const std::string name = title && !title->empty() ? *title : "Folder";
    // ProfileWriter expects the root name as path[0]. For toolbar bookmarks
    // imported directly into the bar it skips that component, not the first
    // user-created nested folder.
    path.push_back(name);
    const base::ListValue* children = folder.FindList("children");
    if (!is_root && (!children || children->empty())) {
      ImportedBookmark empty;
      empty.is_folder = true;
      empty.in_toolbar = in_toolbar;
      empty.title = name;
      // A folder entry's path names its ancestors, not the folder itself.
      empty.path.assign(path.begin(), path.end() - 1);
      out.entries.push_back(std::move(empty));
      return;
    }
    if (!children) {
      return;
    }
    for (const base::Value& value : *children) {
      const base::DictValue* child = value.GetIfDict();
      if (!child) {
        continue;
      }
      const std::string* type = Str(*child, "type");
      if (type && *type == "folder") {
        self(self, *child, path, in_toolbar, false);
        continue;
      }
      const std::string* address = Str(*child, "url");
      const GURL url(address ? *address : std::string());
      if (!address || !url.is_valid() || url.SchemeIs("javascript") ||
          url.SchemeIs("data")) {
        continue;
      }
      ImportedBookmark bookmark;
      bookmark.in_toolbar = in_toolbar;
      bookmark.title = Str(*child, "name") ? *Str(*child, "name") : *address;
      bookmark.url = *address;
      bookmark.path = path;
      if (const std::string* created = Str(*child, "date_added")) {
        base::StringToInt64(*created, &bookmark.creation_time_us);
      }
      out.entries.push_back(std::move(bookmark));
    }
  };
  for (const auto& [key, toolbar] :
       std::array<std::pair<std::string_view, bool>, 3>{
           std::pair{"bookmark_bar", true},
           {"other", false},
           {"synced", false}}) {
    if (const base::DictValue* root = roots->FindDict(key)) {
      walk(walk, *root, {}, toolbar, true);
    }
  }
  return out;
}

inline std::optional<ImportedTab> ArcTab(const base::DictValue& item) {
  const base::DictValue* tab = item.FindDictByDottedPath("data.tab");
  const std::string* url = tab ? Str(*tab, "savedURL") : nullptr;
  if (!url || !Importable(*url)) {
    return std::nullopt;
  }
  std::string title;
  if (const std::string* own = Str(item, "title");
      own && !base::TrimWhitespaceASCII(*own, base::TRIM_ALL).empty()) {
    title = *own;
  } else if (const std::string* saved = Str(*tab, "savedTitle")) {
    title = *saved;
  }
  return ImportedTab{*url, title, std::nullopt};
}

// Arc's user-visible profile names, from its Chromium "Local State"
// (profile.info_cache.<folder>.name), by profile folder ("Default",
// "Profile 1"). Empty when the file is missing or not understood.
inline std::map<std::string, std::string> ParseArcProfileNames(
    const base::Value& local_state) {
  std::map<std::string, std::string> names;
  const base::DictValue* cache =
      local_state.is_dict()
          ? local_state.GetDict().FindDictByDottedPath("profile.info_cache")
          : nullptr;
  if (!cache) {
    return names;
  }
  for (const auto [folder, entry] : *cache) {
    const std::string* name =
        entry.is_dict() ? entry.GetDict().FindString("name") : nullptr;
    if (name && !base::TrimWhitespaceASCII(*name, base::TRIM_ALL).empty()) {
      names[folder] = *name;
    }
  }
  return names;
}

// One Arc profile reference -> the profile it means on this Mac. A custom
// reference is {"custom":{"_0":{"directoryBasename":...,"machineID":...}}}.
// Arc profiles live on one Mac (its folder); Spaces synced from another Mac
// carry that Mac's machineID with the same folder name, and must land in the
// same profile, so the folder alone is the identity (owner report: one Arc
// profile became several Ramosus profiles). `names` gives the name Arc shows.
inline ImportedProfile ArcProfile(
    const base::DictValue* profile,
    const std::map<std::string, std::string>& names = {}) {
  ImportedProfile out;
  const base::DictValue* custom =
      profile ? profile->FindDictByDottedPath("custom._0") : nullptr;
  const std::string* directory =
      custom ? Str(*custom, "directoryBasename") : nullptr;
  if (!profile || profile->Find("default") || !custom ||
      (directory && *directory == "Default")) {
    out.id = "default";
    auto it = names.find("Default");
    out.name = it != names.end() ? it->second : "Default";
    out.is_default = true;
    return out;
  }
  if (directory && !directory->empty()) {
    out.id = "dir:" + *directory;
    auto it = names.find(*directory);
    out.name = it != names.end() ? it->second : *directory;
  } else {
    // No folder: keep the whole reference as its identity.
    base::JSONWriter::Write(*profile, &out.id);
    out.name = "Arc profile";
  }
  return out;
}

// Arc's own Space icons that have a counterpart in Ramosus's Lucide set
// (ramosus_lucide_icons.inc). Others are left out (the Space keeps Ramosus's
// default icon).
inline std::string ArcIconToLucide(std::string_view arc) {
  static constexpr std::pair<std::string_view, std::string_view> kMap[] = {
      {"planet", "globe"},      {"flash", "zap"},
      {"bolt", "zap"},          {"star", "star"},
      {"heart", "heart"},       {"book", "book-open"},
      {"briefcase", "briefcase"}, {"house", "house"},
      {"home", "house"},        {"music", "music"},
      {"code", "code"},         {"globe", "globe"},
      {"leaf", "leaf"},         {"flame", "flame"},
      {"moon", "moon"},         {"sun", "sun"},
      {"gamecontroller", "gamepad-2"},
      {"camera", "camera"},
      {"pencil", "pencil"},     {"graduationcap", "graduation-cap"},
      {"airplane", "plane"},
      {"coffee", "coffee"},     {"gift", "gift"},
      {"lightbulb", "lightbulb"}, {"rocket", "rocket"},
      {"film", "film"},
  };
  for (const auto& [from, to] : kMap) {
    if (from == arc) {
      return std::string(to);
    }
  }
  return {};
}

inline std::string Utf8FromCodePoint(int64_t cp) {
  std::string out;
  if (cp <= 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
    return out;
  }
  if (cp < 0x80) {
    out += static_cast<char>(cp);
  } else if (cp < 0x800) {
    out += static_cast<char>(0xC0 | (cp >> 6));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    out += static_cast<char>(0xE0 | (cp >> 12));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (cp >> 18));
    out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  }
  return out;
}

// customInfo.iconType: emoji_v2 (a string), emoji (a code point), or icon
// (one of Arc's names).
inline std::string ArcSpaceIcon(const base::DictValue& space) {
  const base::DictValue* type = space.FindDictByDottedPath("customInfo.iconType");
  if (!type) {
    return {};
  }
  if (const std::string* emoji = type->FindString("emoji_v2");
      emoji && !emoji->empty() && emoji->size() <= 32) {
    return *emoji;
  }
  if (std::optional<double> cp = type->FindDouble("emoji")) {
    if (std::string emoji = Utf8FromCodePoint(static_cast<int64_t>(*cp));
        !emoji.empty()) {
      return emoji;
    }
  }
  if (const std::string* icon = type->FindString("icon")) {
    return ArcIconToLucide(*icon);
  }
  return {};
}

// {"red":0-1,"green":..,"blue":..} (extended sRGB, clamped) -> 0xRRGGBB.
inline std::optional<uint32_t> ArcColor(const base::Value* value) {
  const base::DictValue* color = value ? value->GetIfDict() : nullptr;
  if (!color) {
    return std::nullopt;
  }
  uint32_t rgb = 0;
  for (std::string_view channel : {"red", "green", "blue"}) {
    std::optional<double> v = color->FindDouble(channel);
    if (!v) {
      return std::nullopt;
    }
    const double clamped = std::clamp(*v, 0.0, 1.0);
    rgb = (rgb << 8) | static_cast<uint32_t>(clamped * 255.0 + 0.5);
  }
  return rgb;
}

// customInfo.windowTheme: the solid background colour, else the first two
// gradient stops, else the palette's mid tone.
inline std::vector<uint32_t> ArcSpaceColors(const base::DictValue& space) {
  std::vector<uint32_t> out;
  const base::DictValue* theme =
      space.FindDictByDottedPath("customInfo.windowTheme");
  if (!theme) {
    return out;
  }
  const base::DictValue* style =
      theme->FindDictByDottedPath("background.single._0.style.color._0");
  if (style) {
    if (auto c = ArcColor(style->FindByDottedPath(
            "blendedSingleColor._0.color"))) {
      out.push_back(*c);
      return out;
    }
    if (const base::ListValue* stops =
            style->FindListByDottedPath("blendedGradient._0.baseColors")) {
      for (const base::Value& stop : *stops) {
        if (auto c = ArcColor(&stop); c && out.size() < 2) {
          out.push_back(*c);
        }
      }
      if (!out.empty()) {
        return out;
      }
    }
  }
  if (auto c = ArcColor(theme->FindByDottedPath("primaryColorPalette.midTone"))) {
    out.push_back(*c);
  }
  return out;
}

// The order Arc shows its Spaces in, when the file keeps one.
inline std::vector<std::string> ArcOrderedSpaceIds(const base::Value& json) {
  std::vector<std::string> out;
  if (!json.is_dict()) {
    return out;
  }
  const base::ListValue* list = json.GetDict().FindListByDottedPath(
      "firebaseSyncState.syncData.orderedSpaceIDs.value");
  if (!list) {
    list = json.GetDict().FindListByDottedPath(
        "sidebarSyncState.container.value.orderedSpaceIDs");
  }
  if (list) {
    for (const base::Value& id : *list) {
      if (id.is_string()) {
        out.push_back(id.GetString());
      }
    }
  }
  return out;
}

// The main window's sidebar payload: the one after the {"global":{}} marker
// in Arc's flattened [marker, payload, ...] list. Little Arc and standalone
// windows have payloads with "items" of their own, so "the last one with
// items" could be the wrong window. Older files without the marker: the first
// payload with both items and spaces, else the last with items.
inline const base::DictValue* ArcMainContainer(
    const base::ListValue& containers) {
  for (size_t i = 0; i + 1 < containers.size(); ++i) {
    const base::DictValue* marker = containers[i].GetIfDict();
    const base::DictValue* payload = containers[i + 1].GetIfDict();
    if (marker && marker->FindDict("global") && payload &&
        payload->FindList("items")) {
      return payload;
    }
  }
  const base::DictValue* last_with_items = nullptr;
  for (const base::Value& item : containers) {
    const base::DictValue* dict = item.GetIfDict();
    if (!dict || !dict->FindList("items")) {
      continue;
    }
    if (dict->FindList("spaces")) {
      return dict;
    }
    last_with_items = dict;
  }
  return last_with_items;
}

inline Imported ParseArcSidebar(
    const base::Value& json,
    const std::map<std::string, std::string>& profile_names = {}) {
  const base::ListValue* containers =
      json.is_dict() ? json.GetDict().FindListByDottedPath("sidebar.containers")
                     : nullptr;
  if (!containers) {
    return {};
  }
  const base::DictValue* container = ArcMainContainer(*containers);
  if (!container) {
    return {};
  }
  Imported out;
  out.found = true;
  // Arc's lists are flattened [id, object, id, object, ...].
  std::map<std::string, const base::DictValue*> items;
  for (const base::Value& item : *container->FindList("items")) {
    if (const base::DictValue* dict = item.GetIfDict()) {
      if (const std::string* id = Str(*dict, "id")) {
        items[*id] = dict;
      }
    }
  }
  auto ids = [](const base::ListValue* list) {
    std::vector<std::string> out;
    if (list) {
      for (const base::Value& v : *list) {
        if (v.is_string()) {
          out.push_back(v.GetString());
        }
      }
    }
    return out;
  };
  auto children = [&](const std::string& id) {
    std::vector<const base::DictValue*> out;
    auto it = items.find(id);
    if (it != items.end()) {
      for (const std::string& child :
           ids(it->second->FindList("childrenIds"))) {
        if (auto c = items.find(child); c != items.end()) {
          out.push_back(c->second);
        }
      }
    }
    return out;
  };
  auto profile_index = [&](const base::DictValue* profile) {
    ImportedProfile description = ArcProfile(profile, profile_names);
    auto it =
        std::ranges::find(out.profiles, description.id, &ImportedProfile::id);
    if (it == out.profiles.end()) {
      out.profiles.push_back(std::move(description));
      return out.profiles.size() - 1;
    }
    return static_cast<size_t>(it - out.profiles.begin());
  };

  // Keep the original folder chain on each tab, including empty leaves.
  std::set<std::string> visited;
  auto collect = [&](auto& self, const base::DictValue& item,
                     std::vector<ImportedTab>& tabs,
                     std::optional<ImportedFolder> folder, int depth) -> void {
    const std::string* id = Str(item, "id");
    if (!id || depth > 32 || !visited.insert(*id).second) {
      return;
    }
    if (item.FindDictByDottedPath("data.list")) {
      const std::string* title = Str(item, "title");
      std::string name = title && !title->empty() ? *title : "Folder";
      ImportedFolder nested{*id, name, true};
      if (folder) {
        nested.ancestors = folder->ancestors;
        auto parent = *folder;
        parent.ancestors.clear();
        nested.ancestors.push_back(std::move(parent));
      }
      folder = std::move(nested);
    }
    const size_t first = tabs.size();
    for (const base::DictValue* child : children(*id)) {
      if (std::optional<ImportedTab> tab = ArcTab(*child)) {
        const std::string* child_id = Str(*child, "id");
        if (child_id && visited.insert(*child_id).second) {
          tab->folder = folder;
          tabs.push_back(*tab);
        }
      } else {
        self(self, *child, tabs, folder, depth + 1);
      }
    }
    if (folder && folder->id == *id &&
        std::none_of(tabs.begin() + first, tabs.end(),
                     [&](const ImportedTab& tab) {
                       return tab.folder &&
                              (tab.folder->id == *id ||
                               std::ranges::any_of(tab.folder->ancestors,
                                                   [&](const auto& ancestor) {
                                                     return ancestor.id == *id;
                                                   }));
                     })) {
      tabs.insert(tabs.begin() + first,
                  ImportedTab{"chrome://newtab/", "New Tab", folder});
    }
  };

  if (const base::ListValue* spaces = container->FindList("spaces")) {
    // In the order Arc shows them (orderedSpaceIDs), else the file's order;
    // Spaces the order does not list keep their place after the listed ones.
    std::vector<const base::DictValue*> space_dicts;
    for (const base::Value& value : *spaces) {
      if (const base::DictValue* space = value.GetIfDict()) {
        space_dicts.push_back(space);
      }
    }
    const std::vector<std::string> order = ArcOrderedSpaceIds(json);
    auto rank = [&](const base::DictValue* space) {
      const std::string* id = Str(*space, "id");
      auto it = id ? std::ranges::find(order, *id) : order.end();
      return static_cast<size_t>(it - order.begin());
    };
    std::stable_sort(space_dicts.begin(), space_dicts.end(),
                     [&](const base::DictValue* a, const base::DictValue* b) {
                       return rank(a) < rank(b);
                     });
    for (const base::DictValue* space : space_dicts) {
      const size_t profile = profile_index(space->FindDict("profile"));
      visited.clear();
      ImportedSpace imported;
      if (const std::string* title = Str(*space, "title")) {
        imported.name = *title;
      }
      imported.icon = ArcSpaceIcon(*space);
      imported.colors = ArcSpaceColors(*space);
      const std::vector<std::string> container_ids =
          ids(space->FindList("containerIDs"));
      auto after = [&](std::string_view label) -> std::optional<std::string> {
        for (size_t i = 0; i + 1 < container_ids.size(); ++i) {
          if (container_ids[i] == label) {
            return container_ids[i + 1];
          }
        }
        return std::nullopt;
      };
      for (std::string_view part : {"pinned", "unpinned"}) {
        if (std::optional<std::string> id = after(part)) {
          if (auto it = items.find(*id); it != items.end()) {
            collect(collect, *it->second, imported.tabs, std::nullopt, 0);
          }
        }
      }
      OrderFolderTabs(imported.tabs);
      out.profiles[profile].spaces.push_back(std::move(imported));
    }
  }

  // Unlike Spaces, top saved tabs are not global. Each entry is a flattened
  // [profile, container ID] pair. Older exports contain unscoped string IDs;
  // assign those to the default profile for backwards compatibility.
  auto add_favorites = [&](size_t profile, const std::string& root) {
    for (const base::DictValue* child : children(root)) {
      if (std::optional<ImportedTab> tab = ArcTab(*child)) {
        out.profiles[profile].favorites.push_back(*tab);
      }
    }
  };
  const base::DictValue* pending_profile = nullptr;
  if (const base::ListValue* top = container->FindList("topAppsContainerIDs")) {
    for (const base::Value& value : *top) {
      if (const base::DictValue* profile = value.GetIfDict()) {
        pending_profile = profile;
        continue;
      }
      if (!value.is_string()) {
        continue;
      }
      const size_t profile = profile_index(pending_profile);
      add_favorites(profile, value.GetString());
      pending_profile = nullptr;
    }
  }
  // A profile without Spaces is not one Arc shows (a leftover reference,
  // e.g. only in the favorites list): importing it made a Ramosus profile
  // holding nothing but an empty Home.
  std::erase_if(out.profiles,
                [](const ImportedProfile& p) { return p.spaces.empty(); });
  // Arc's main profile first, then the others as Arc lists them.
  std::stable_partition(out.profiles.begin(), out.profiles.end(),
                        [](const ImportedProfile& p) { return p.is_default; });
  return out;
}

}  // namespace mori::importer

#endif

// Spaces (Arc's workspaces), the data and rules without any browser UI so they
// can be unit tested on their own (tests/ramosus_spaces_test.cc).
//
// A Space is a named set of ordinary tabs and folders. The window shows one
// Space at a time: the tabs of the active Space are live in the window, the
// other Spaces keep a snapshot (address, title, folder chain, custom name) that
// is restored, unloaded, when the Space is shown. Favorites (pinned tabs) belong
// to every Space.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SPACES_CORE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SPACES_CORE_H_

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/strings/string_util.h"
#include "base/values.h"
#include "url/gurl.h"

namespace mori::spaces {

inline constexpr int kFormatVersion = 1;
inline constexpr size_t kMaxNameLength = 40;
inline constexpr size_t kMaxSpaces = 32;
inline constexpr size_t kMaxTabsPerSpace = 5000;

struct SavedTab {
  std::string url;
  std::string title;
  // EncodeFolderSession() text of the tab's folder chain; empty for none.
  std::string folder;
  // The user's own name for the tab (Rename Tab); empty for none.
  std::string custom_name;
  // The workspace page the tab was bound to (NEXT_GEN_SPEC 3.2); empty
  // before the workspace or while it is off. Older builds ignore it.
  std::string page_id;

  bool operator==(const SavedTab&) const = default;
};

struct Space {
  std::string id;
  std::string name;
  // A Lucide icon name or a short emoji; empty shows a default Lucide icon.
  std::string icon;
  std::vector<SavedTab> tabs;
  // Index into `tabs` of the tab to select when the Space is shown, or -1.
  int selected = -1;
  // The Space's light: an index into the eight theme gradients, or -1 for
  // the window's theme.
  int light = -1;
  // Developer Mode (PROFILES_SPEC 4): Ramosus Studio runs on every http(s)
  // tab while a window shows this Space. Written only when true ("developer"),
  // so files from before it read as false and older builds ignore it. Kept on
  // this device: Workspace Sync does not carry it.
  bool developer = false;

  bool operator==(const Space&) const = default;
};

// Number of theme gradients a Space's light can take (ramosus_themes.h).
inline constexpr int kLightCount = 8;

// Lucide icons offered for Spaces (the Edit Space grid), in grid order.
inline constexpr std::string_view kSpaceIcons[] = {
    "house",    "briefcase",     "code",       "palette",       "book-open",
    "graduation-cap", "lightbulb", "flask-conical", "atom",     "chart-line",
    "inbox",    "calendar",      "newspaper",  "wallet",        "shopping-bag",
    "users",    "baby",          "dog",        "heart",         "music",
    "film",     "camera",        "gamepad-2",  "coffee",        "pizza",
    "plane",    "map",           "compass",    "mountain",      "trees",
    "leaf",     "waves",         "sun",        "moon",          "star",
    "flame",    "rocket",        "gift",       "dumbbell",      "bike"};


struct Store {
  std::vector<Space> spaces;
  std::string active;

  bool operator==(const Store&) const = default;
};

// The first icon of kSpaceIcons no Space uses (from `start`), so a new
// Space is distinct at a glance.
inline std::string NextIcon(const Store& store, size_t start = 1) {
  std::set<std::string_view> used;
  for (const Space& space : store.spaces) {
    used.insert(space.icon);
  }
  const size_t count = std::size(kSpaceIcons);
  for (size_t i = 0; i < count; ++i) {
    const std::string_view icon = kSpaceIcons[(start + i) % count];
    if (!used.contains(icon)) {
      return std::string(icon);
    }
  }
  return std::string(kSpaceIcons[(start + store.spaces.size()) % count]);
}

// The least used light, so a new Space's light differs from the others'.
inline int NextLight(const Store& store) {
  int counts[kLightCount] = {};
  for (const Space& space : store.spaces) {
    if (space.light >= 0 && space.light < kLightCount) {
      ++counts[space.light];
    }
  }
  // The least used light, in order, starting after Violet (the default film
  // is already violet).
  int best = 1;
  for (int i = 1; i <= kLightCount; ++i) {
    const int light = i % kLightCount;
    if (counts[light] < counts[best]) {
      best = light;
    }
  }
  return best;
}

// A name the user typed, made safe: trimmed, control characters removed,
// truncated to kMaxNameLength code points. Empty if nothing is left.
inline std::string CleanName(std::string_view raw) {
  std::string out;
  out.reserve(raw.size());
  for (char c : raw) {
    if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f) {
      out.push_back(c);
    }
  }
  std::string trimmed;
  base::TrimWhitespaceASCII(out, base::TRIM_ALL, &trimmed);
  // Truncate on a UTF-8 boundary.
  size_t count = 0;
  size_t end = 0;
  while (end < trimmed.size() && count < kMaxNameLength) {
    unsigned char lead = static_cast<unsigned char>(trimmed[end]);
    size_t len = lead < 0x80 ? 1 : lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
    if (end + len > trimmed.size()) {
      break;
    }
    end += len;
    ++count;
  }
  trimmed.resize(end);
  base::TrimWhitespaceASCII(trimmed, base::TRIM_ALL, &trimmed);
  return trimmed;
}

inline const Space* Find(const Store& store, std::string_view id) {
  for (const Space& space : store.spaces) {
    if (space.id == id) {
      return &space;
    }
  }
  return nullptr;
}

inline Space* Find(Store& store, std::string_view id) {
  return const_cast<Space*>(Find(const_cast<const Store&>(store), id));
}

// "Space 2", "Space 3"...: the first name of that form no Space has.
inline std::string UniqueName(const Store& store) {
  std::set<std::string> taken;
  for (const Space& space : store.spaces) {
    taken.insert(space.name);
  }
  for (size_t n = store.spaces.size() + 1;; ++n) {
    std::string name = "Space " + std::to_string(n);
    if (!taken.contains(name)) {
      return name;
    }
  }
}

// A Store with one Space, as a profile that never used Spaces has.
inline Store DefaultStore(std::string id) {
  Store store;
  store.spaces.push_back(Space{std::move(id), "Home", "house", {}, -1, -1});
  store.active = store.spaces[0].id;
  return store;
}

// Adds a Space named `name` (cleaned; "Space N" if that leaves nothing).
// Returns its id, or nothing at kMaxSpaces.
inline std::optional<std::string> Create(Store& store,
                                         std::string id,
                                         std::string_view name) {
  if (store.spaces.size() >= kMaxSpaces || id.empty() || Find(store, id)) {
    return std::nullopt;
  }
  std::string clean = CleanName(name);
  if (clean.empty()) {
    clean = UniqueName(store);
  }
  store.spaces.push_back(Space{id, std::move(clean), NextIcon(store), {}, -1,
                               NextLight(store)});
  return id;
}

// False for an unknown Space or a name with nothing in it.
// Developer Mode on or off for Space `id`. False for an unknown Space or
// when nothing changes.
inline bool SetDeveloper(Store& store, std::string_view id, bool developer) {
  Space* space = Find(store, id);
  if (!space || space->developer == developer) {
    return false;
  }
  space->developer = developer;
  return true;
}

// Whether Space `id` is in Developer Mode (false for an unknown Space).
inline bool IsDeveloper(const Store& store, std::string_view id) {
  const Space* space = Find(store, id);
  return space && space->developer;
}

inline bool Rename(Store& store, std::string_view id, std::string_view name) {
  Space* space = Find(store, id);
  std::string clean = CleanName(name);
  if (!space || clean.empty()) {
    return false;
  }
  space->name = std::move(clean);
  return true;
}

// Removes a Space. The last one cannot go. When the active Space goes, the
// neighbour before it (or after, for the first) becomes active; the id of the
// new active Space is returned through `new_active` when that happened.
// The removed Space is returned so a caller can offer to undo.
inline std::optional<Space> Remove(Store& store,
                                   std::string_view id,
                                   std::string* new_active = nullptr) {
  if (store.spaces.size() <= 1) {
    return std::nullopt;
  }
  auto it = std::ranges::find(store.spaces, id, &Space::id);
  if (it == store.spaces.end()) {
    return std::nullopt;
  }
  const size_t index = static_cast<size_t>(it - store.spaces.begin());
  Space removed = std::move(*it);
  store.spaces.erase(it);
  if (store.active == id) {
    store.active = store.spaces[index > 0 ? index - 1 : 0].id;
    if (new_active) {
      *new_active = store.active;
    }
  }
  return removed;
}

// Puts a removed Space back, at `index` (clamped). False if its id is taken
// or the limit is reached.
inline bool Restore(Store& store, Space space, size_t index) {
  if (store.spaces.size() >= kMaxSpaces || Find(store, space.id)) {
    return false;
  }
  index = std::min(index, store.spaces.size());
  store.spaces.insert(store.spaces.begin() + static_cast<ptrdiff_t>(index),
                      std::move(space));
  return true;
}

// One window (owner, 2026-12-15): another profile's Spaces copied into this
// store, after its own. Each copy keeps its name, icon, light, tabs and
// selected tab, and gets a new id from `new_ids` (one per Space in `from`, in
// order). A Space whose id is in `copied_before` was copied by an earlier run
// and is skipped (the caller remembers ids; each copied id is added to
// `copied`), so running it again adds nothing. A name this store already uses
// becomes "<name> (<profile>)"; when that is taken too, it is skipped.
// Developer Mode is not carried (it is a choice about that profile's Space).
// Stops at kMaxSpaces. Returns how many were added.
inline size_t CopySpacesFrom(Store& store,
                             const std::vector<Space>& from,
                             std::string_view profile_name,
                             const std::vector<std::string>& new_ids,
                             const std::set<std::string>& copied_before = {},
                             std::vector<std::string>* copied = nullptr) {
  auto taken = [&store](std::string_view name) {
    return std::ranges::any_of(
        store.spaces, [&](const Space& space) { return space.name == name; });
  };
  size_t added = 0;
  for (size_t i = 0; i < from.size() && i < new_ids.size(); ++i) {
    if (store.spaces.size() >= kMaxSpaces) {
      break;
    }
    const Space& source = from[i];
    if (new_ids[i].empty() || Find(store, new_ids[i]) ||
        copied_before.contains(source.id)) {
      continue;
    }
    std::string name = CleanName(source.name);
    if (name.empty()) {
      continue;
    }
    if (taken(name)) {
      name = CleanName(name + " (" + std::string(profile_name) + ")");
      if (taken(name)) {
        continue;
      }
    }
    Space copy = source;
    copy.id = new_ids[i];
    copy.name = std::move(name);
    copy.developer = false;
    if (copy.selected >= static_cast<int>(copy.tabs.size())) {
      copy.selected = copy.tabs.empty() ? -1 : 0;
    }
    store.spaces.push_back(std::move(copy));
    if (copied) {
      copied->push_back(source.id);
    }
    ++added;
  }
  return added;
}

// Moves Space `id` so it sits just before `before_id` (to the end when
// `before_id` is empty or unknown). False if `id` is unknown or nothing moves.
inline bool Move(Store& store, std::string_view id, std::string_view before_id) {
  auto from = std::ranges::find_if(
      store.spaces, [&](const Space& space) { return space.id == id; });
  if (from == store.spaces.end() || id == before_id) {
    return false;
  }
  const std::vector<std::string> before = [&] {
    std::vector<std::string> ids;
    for (const Space& space : store.spaces) {
      ids.push_back(space.id);
    }
    return ids;
  }();
  Space moving = std::move(*from);
  store.spaces.erase(from);
  auto to = std::ranges::find_if(store.spaces, [&](const Space& space) {
    return !before_id.empty() && space.id == before_id;
  });
  store.spaces.insert(to, std::move(moving));
  for (size_t i = 0; i < before.size(); ++i) {
    if (store.spaces[i].id != before[i]) {
      return true;
    }
  }
  return false;
}

// Puts the Spaces named in `ids` first, in that order; the others keep
// their order after them (an import's Spaces in the source browser's order).
inline void OrderFirst(Store& store, const std::vector<std::string>& ids) {
  std::vector<Space> ordered;
  for (const std::string& id : ids) {
    auto it = std::ranges::find_if(
        store.spaces, [&](const Space& space) { return space.id == id; });
    if (it != store.spaces.end()) {
      ordered.push_back(std::move(*it));
      store.spaces.erase(it);
    }
  }
  for (Space& space : store.spaces) {
    ordered.push_back(std::move(space));
  }
  store.spaces = std::move(ordered);
}

// The Space `delta` places from the active one, wrapping around (for the
// next/previous Space shortcuts). Empty when there is only one.
// The Space `delta` steps from `current` (wrapping).
inline std::optional<std::string> NeighbourOf(const Store& store,
                                              std::string_view current,
                                              int delta) {
  const int count = static_cast<int>(store.spaces.size());
  if (count < 2) {
    return std::nullopt;
  }
  int index = 0;
  for (int i = 0; i < count; ++i) {
    if (store.spaces[static_cast<size_t>(i)].id == current) {
      index = i;
    }
  }
  index = ((index + delta) % count + count) % count;
  return store.spaces[static_cast<size_t>(index)].id;
}

inline std::optional<std::string> Neighbour(const Store& store, int delta) {
  return NeighbourOf(store, store.active, delta);
}

// ---- One Space per window (NEXT_GEN_SPEC 3.6, D-17) --------------------------

// The first Space, in sidebar order, that no other window shows and that is
// not `except`.
inline std::optional<std::string> FirstUnshown(
    const Store& store,
    const std::set<std::string>& shown_elsewhere,
    std::string_view except = {}) {
  for (const Space& space : store.spaces) {
    if (!shown_elsewhere.contains(space.id) && space.id != except) {
      return space.id;
    }
  }
  return std::nullopt;
}

struct WindowSpaceChoice {
  // The Space to show; empty: make a new one.
  std::string id;
  // Load the Space's saved tabs (the window holds only a new-tab page);
  // otherwise the window's tabs are the Space's from now on.
  bool load_tabs = false;
  bool operator==(const WindowSpaceChoice&) const = default;
};

// Which Space a window that has none yet shows:
// - the one session restore remembered for it, if no other window shows it;
// - the profile's last shown Space, for the first window;
// - a window with only a new-tab page (Cmd+N): the first Space no other
//   window shows, with its tabs;
// - a window that already has tabs (a tab pulled out, Move to New Window):
//   a new Space, so no Space's saved tabs are replaced by them;
// - every Space shown already: a new Space.
inline WindowSpaceChoice ChooseWindowSpace(
    const Store& store,
    const std::set<std::string>& shown_elsewhere,
    std::string_view remembered,
    bool only_new_tab_page) {
  if (!remembered.empty() && Find(store, remembered) &&
      !shown_elsewhere.contains(std::string(remembered))) {
    return {std::string(remembered), false};
  }
  if (shown_elsewhere.empty()) {
    if (Find(store, store.active)) {
      return {store.active, false};
    }
    if (!store.spaces.empty()) {
      return {store.spaces.front().id, false};
    }
    return {};
  }
  if (only_new_tab_page) {
    if (std::optional<std::string> id = FirstUnshown(store, shown_elsewhere)) {
      return {*id, true};
    }
  }
  return {};
}

inline base::DictValue ToValue(const Store& store) {
  base::ListValue spaces;
  for (const Space& space : store.spaces) {
    base::ListValue tabs;
    for (const SavedTab& tab : space.tabs) {
      base::DictValue entry;
      entry.Set("url", tab.url);
      entry.Set("title", tab.title);
      if (!tab.folder.empty()) {
        entry.Set("folder", tab.folder);
      }
      if (!tab.custom_name.empty()) {
        entry.Set("name", tab.custom_name);
      }
      if (!tab.page_id.empty()) {
        entry.Set("page", tab.page_id);
      }
      tabs.Append(std::move(entry));
    }
    base::DictValue dict;
    dict.Set("id", space.id);
    dict.Set("name", space.name);
    if (!space.icon.empty()) {
      dict.Set("icon", space.icon);
    }
    if (space.light >= 0) {
      dict.Set("light", space.light);
    }
    if (space.developer) {
      dict.Set("developer", true);
    }
    dict.Set("selected", space.selected);
    dict.Set("tabs", std::move(tabs));
    spaces.Append(std::move(dict));
  }
  base::DictValue root;
  root.Set("version", kFormatVersion);
  root.Set("active", store.active);
  root.Set("spaces", std::move(spaces));
  return root;
}

// Reads a store, tolerating damage: bad Spaces and tabs are dropped, ids made
// unique, an unknown active Space replaced by the first. Nothing if the value
// is not a store or holds no usable Space (the caller starts a fresh one).
inline std::optional<Store> FromValue(const base::Value& value) {
  const base::DictValue* root = value.GetIfDict();
  if (!root) {
    return std::nullopt;
  }
  const std::optional<int> version = root->FindInt("version");
  if (!version || *version < 1 || *version > kFormatVersion) {
    return std::nullopt;
  }
  const base::ListValue* spaces = root->FindList("spaces");
  if (!spaces) {
    return std::nullopt;
  }
  Store store;
  std::set<std::string> ids;
  for (const base::Value& item : *spaces) {
    const base::DictValue* dict = item.GetIfDict();
    const std::string* id = dict ? dict->FindString("id") : nullptr;
    const std::string* name = dict ? dict->FindString("name") : nullptr;
    if (!id || id->empty() || !name || store.spaces.size() >= kMaxSpaces ||
        !ids.insert(*id).second) {
      continue;
    }
    Space space;
    space.id = *id;
    space.name = CleanName(*name);
    if (space.name.empty()) {
      space.name = "Space " + std::to_string(store.spaces.size() + 1);
    }
    if (const std::string* icon = dict->FindString("icon")) {
      space.icon = icon->substr(0, 32);
    }
    if (const std::optional<int> light = dict->FindInt("light");
        light && *light >= 0 && *light < kLightCount) {
      space.light = *light;
    }
    // Only a real true turns it on (a damaged or foreign value is off).
    space.developer = dict->FindBool("developer").value_or(false);
    if (const base::ListValue* tabs = dict->FindList("tabs")) {
      for (const base::Value& tab_value : *tabs) {
        const base::DictValue* tab = tab_value.GetIfDict();
        const std::string* url = tab ? tab->FindString("url") : nullptr;
        if (!url || space.tabs.size() >= kMaxTabsPerSpace ||
            !GURL(*url).is_valid()) {
          continue;
        }
        SavedTab saved;
        saved.url = *url;
        if (const std::string* title = tab->FindString("title")) {
          saved.title = *title;
        }
        if (const std::string* folder = tab->FindString("folder")) {
          saved.folder = *folder;
        }
        if (const std::string* custom = tab->FindString("name")) {
          saved.custom_name = *custom;
        }
        if (const std::string* page = tab->FindString("page")) {
          saved.page_id = *page;
        }
        space.tabs.push_back(std::move(saved));
      }
    }
    const int selected = dict->FindInt("selected").value_or(-1);
    space.selected =
        selected >= 0 && selected < static_cast<int>(space.tabs.size())
            ? selected
            : -1;
    store.spaces.push_back(std::move(space));
  }
  if (store.spaces.empty()) {
    return std::nullopt;
  }
  const std::string* active = root->FindString("active");
  store.active = active && Find(store, *active) ? *active : store.spaces[0].id;
  return store;
}

}  // namespace mori::spaces

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SPACES_CORE_H_

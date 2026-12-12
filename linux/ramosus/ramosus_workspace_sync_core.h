// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Workspace Sync (docs/ramosus/NEXT_GEN_SPEC.md 10.1): the workspace as
// Mori Sync items, and remote changes merged back without disturbing what
// is open on this device. Pure functions of the model, unit tested in
// tests/ramosus_workspace_sync_test.cc; ramosus_workspace_sync.cc wires them to
// the sync engine.
//
// The engine pushes whatever an item's value becomes, so Items() must give
// back exactly what was applied (or the device's own newer truth).

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_SYNC_CORE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_SYNC_CORE_H_

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/strings/string_number_conversions.h"
#include "base/values.h"
#include "chrome/browser/ui/views/ramosus/ramosus_evidence_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_sync_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace_core.h"
#include "url/gurl.h"

namespace mori::workspace::wsync {

inline constexpr char kSpaces[] = "ws_spaces";
inline constexpr char kActivities[] = "ws_activities";
inline constexpr char kPaths[] = "ws_paths";
inline constexpr char kPages[] = "ws_pages";
inline constexpr char kScenes[] = "ws_scenes";
inline constexpr char kEvidence[] = "ws_evidence";

using Items = std::map<std::string, base::Value>;
using Changes = std::map<std::string, std::optional<base::Value>>;

// ---- Projection: the model as items ----------------------------------------

// For each id, the id of the sibling before it ("" first), from `pos`.
template <typename T, typename Key, typename Pos>
std::map<std::string, std::string> PrevOf(const std::vector<const T*>& members,
                                          Key key,
                                          Pos pos) {
  std::map<std::string, std::vector<const T*>> groups;
  for (const T* member : members) {
    groups[key(*member)].push_back(member);
  }
  std::map<std::string, std::string> prev;
  for (auto& [group, list] : groups) {
    std::ranges::sort(list, [&](const T* a, const T* b) {
      return pos(*a) != pos(*b) ? pos(*a) < pos(*b) : a->id < b->id;
    });
    for (size_t i = 0; i < list.size(); ++i) {
      prev[list[i]->id] = i == 0 ? std::string() : list[i - 1]->id;
    }
  }
  return prev;
}

inline Items SpaceItems(const Model& model) {
  std::vector<const Space*> spaces;
  for (const auto& [id, space] : model.spaces) {
    spaces.push_back(&space);
  }
  const auto prev = PrevOf<Space>(
      spaces, [](const Space&) { return std::string(); },
      [](const Space& s) { return s.pos; });
  Items items;
  for (const Space* space : spaces) {
    items.emplace(space->id, base::Value(base::DictValue()
                                             .Set("name", space->name)
                                             .Set("icon", space->icon)
                                             .Set("light", space->light)
                                             .Set("prev", prev.at(space->id))));
  }
  return items;
}

inline Items ActivityItems(const Model& model) {
  std::vector<const Activity*> list;
  for (const auto& [id, activity] : model.activities) {
    list.push_back(&activity);
  }
  const auto prev = PrevOf<Activity>(
      list, [](const Activity& a) { return a.space_id; },
      [](const Activity& a) { return a.pos; });
  Items items;
  for (const Activity* a : list) {
    items.emplace(a->id, base::Value(base::DictValue()
                                         .Set("space", a->space_id)
                                         .Set("title", a->title)
                                         .Set("icon", a->icon)
                                         .Set("status", a->done ? 1 : 0)
                                         .Set("note", a->note)
                                         .Set("current_path", a->current_path_id)
                                         .Set("prev", prev.at(a->id))));
  }
  return items;
}

inline Items PathItems(const Model& model) {
  std::vector<const Path*> list;
  for (const auto& [id, path] : model.paths) {
    list.push_back(&path);
  }
  const auto prev = PrevOf<Path>(
      list, [](const Path& p) { return p.activity_id; },
      [](const Path& p) { return p.pos; });
  Items items;
  for (const Path* p : list) {
    items.emplace(p->id, base::Value(base::DictValue()
                                         .Set("activity", p->activity_id)
                                         .Set("parent", p->parent_id)
                                         .Set("title", p->title)
                                         .Set("status", p->closed ? 1 : 0)
                                         .Set("prev", prev.at(p->id))));
  }
  return items;
}

// Only Activity and Later pages sync (Today and the Archive are this
// device's), and never file: pages.
inline bool PageSyncs(const Page& page) {
  return (page.container == Container::kActivity ||
          page.container == Container::kLater) &&
         !GURL(page.url).SchemeIsFile();
}

inline std::string GroupOfPage(const Page& page) {
  const auto key = internal::GroupKeyOf(page);
  return std::get<0>(key) + "|" + base::NumberToString(std::get<1>(key)) +
         "|" + std::get<2>(key) + "|" + std::get<3>(key);
}

inline Items PageItems(const Model& model) {
  std::vector<const Page*> list;
  for (const auto& [id, page] : model.pages) {
    if (PageSyncs(page)) {
      list.push_back(&page);
    }
  }
  const auto prev = PrevOf<Page>(
      list, [](const Page& p) { return GroupOfPage(p); },
      [](const Page& p) { return p.pos; });
  Items items;
  for (const Page* p : list) {
    items.emplace(
        p->id,
        base::Value(base::DictValue()
                        .Set("space", p->space_id)
                        .Set("container", p->container == Container::kLater
                                              ? "later"
                                              : "activity")
                        .Set("activity", p->activity_id)
                        .Set("path", p->path_id)
                        .Set("kept", p->kept)
                        .Set("prev", prev.at(p->id))
                        .Set("url", p->url)
                        .Set("title", p->title)
                        .Set("name", p->custom_name)));
  }
  return items;
}

inline std::string SceneId(const SceneKey& key) {
  return key.first + "/" + key.second;
}

inline Items SceneItems(const Model& model) {
  Items items;
  for (const auto& [key, scene] : model.scenes) {
    items.emplace(SceneId(key),
                  base::Value(base::DictValue()
                                  .Set("layout", static_cast<int>(scene.layout))
                                  .Set("ratio", scene.ratio)
                                  .Set("start", scene.start_page_id)
                                  .Set("end", scene.end_page_id)
                                  .Set("focused", scene.focused)));
  }
  return items;
}

inline Items EvidenceItems(const std::vector<Evidence>& evidence) {
  std::vector<const Evidence*> list;
  for (const Evidence& e : evidence) {
    list.push_back(&e);
  }
  const auto prev = PrevOf<Evidence>(
      list, [](const Evidence& e) { return e.activity_id + "|" + e.path_id; },
      [](const Evidence& e) { return e.pos; });
  Items items;
  for (const Evidence* e : list) {
    items.emplace(e->id, base::Value(base::DictValue()
                                         .Set("activity", e->activity_id)
                                         .Set("path", e->path_id)
                                         .Set("url", e->url)
                                         .Set("title", e->title)
                                         .Set("quote", e->quote)
                                         .Set("selector", e->selector)
                                         .Set("conditions", e->conditions)
                                         .Set("note", e->note)
                                         .Set("captured",
                                              base::NumberToString(e->captured))
                                         .Set("prev", prev.at(e->id))));
  }
  return items;
}

// ---- Merge: remote changes into the model ----------------------------------

// What is going on on this device, which remote changes must respect.
struct Local {
  std::set<std::string> live_pages;       // Pages that are tabs here.
  std::set<std::string> open_activities;  // Activities open in a window.
};

struct MergeResult {
  // Applied with Apply() as one step (it checks the whole model).
  std::optional<RestoreRecords> records;
  // Rule 3: pages that are tabs here and were deleted elsewhere; they stay
  // as tabs, back in Today.
  std::vector<std::string> unbound_pages;
  // Rule 5: open Activities deleted elsewhere (checkpoint first).
  std::vector<std::string> deleted_open_activities;
  // New pages with no saved navigation yet (the caller saves one entry).
  std::vector<std::string> needs_navigation;
};

namespace internal_merge {

inline const std::string* Str(const base::DictValue& d, const char* key) {
  return d.FindString(key);
}

inline std::string StrOr(const base::DictValue& d, const char* key) {
  const std::string* s = d.FindString(key);
  return s ? *s : std::string();
}

// Positions for a group from the members' "prev" links (sync::OrderSiblings),
// so every device ends with the same order.
inline void Reorder(std::map<std::string, int>& pos_of,
                    const std::vector<std::pair<std::string, std::string>>&
                        id_and_prev) {
  const std::vector<std::string> order = sync::OrderSiblings(id_and_prev);
  for (size_t i = 0; i < order.size(); ++i) {
    pos_of[order[i]] = static_cast<int>(i);
  }
}

}  // namespace internal_merge

// Merges remote `changes` (by collection) into `model`. Live tabs are never
// closed, moved or navigated: a live page keeps its own place and URL (it
// wins, and goes back out as the newer value); deleting a live page
// elsewhere sends it back to Today here. Returns the records to apply.
inline MergeResult Merge(const Model& model,
                         const std::map<std::string, Changes>& changes,
                         const Local& local) {
  using internal_merge::StrOr;
  MergeResult result;
  Model work = model;
  std::set<std::string> touched_pages, touched_activities, touched_paths;
  std::set<SceneKey> touched_scenes;
  // prev links received, by kind, for reordering.
  std::map<std::string, std::string> page_prev, activity_prev, path_prev;

  auto collection = [&](const char* name) -> const Changes* {
    auto it = changes.find(name);
    return it == changes.end() ? nullptr : &it->second;
  };

  // Activities.
  if (const Changes* list = collection(kActivities)) {
    for (const auto& [id, value] : *list) {
      if (!value) {
        if (work.activities.contains(id)) {
          if (local.open_activities.contains(id)) {
            result.deleted_open_activities.push_back(id);
          }
          work.activities.erase(id);
          touched_activities.insert(id);
        }
        continue;
      }
      const base::DictValue* d = value->GetIfDict();
      if (!d) {
        continue;
      }
      Activity& a = work.activities[id];
      a.id = id;
      a.space_id = StrOr(*d, "space");
      a.title = StrOr(*d, "title");
      a.icon = StrOr(*d, "icon");
      a.done = d->FindInt("status").value_or(0) == 1;
      a.note = StrOr(*d, "note");
      a.current_path_id = StrOr(*d, "current_path");
      activity_prev[id] = StrOr(*d, "prev");
      touched_activities.insert(id);
    }
  }
  // Paths.
  if (const Changes* list = collection(kPaths)) {
    for (const auto& [id, value] : *list) {
      if (!value) {
        if (work.paths.erase(id)) {
          touched_paths.insert(id);
        }
        continue;
      }
      const base::DictValue* d = value->GetIfDict();
      if (!d) {
        continue;
      }
      Path& p = work.paths[id];
      p.id = id;
      p.activity_id = StrOr(*d, "activity");
      p.parent_id = StrOr(*d, "parent");
      p.title = StrOr(*d, "title");
      p.closed = d->FindInt("status").value_or(0) == 1;
      path_prev[id] = StrOr(*d, "prev");
      touched_paths.insert(id);
    }
  }
  // Pages.
  if (const Changes* list = collection(kPages)) {
    for (const auto& [id, value] : *list) {
      auto existing = work.pages.find(id);
      const bool live = local.live_pages.contains(id);
      if (!value) {
        if (existing == work.pages.end() || !PageSyncs(existing->second)) {
          continue;
        }
        if (live) {
          // Rule 3: the tab stays, as a Today page.
          Page& page = existing->second;
          page.container = Container::kRecent;
          page.activity_id.clear();
          page.path_id.clear();
          page.kept = false;
          page.pos = -1;  // Renumbered below, at the top of Today.
          result.unbound_pages.push_back(id);
        } else {
          work.pages.erase(existing);
        }
        touched_pages.insert(id);
        continue;
      }
      if (live) {
        continue;  // Rules 1 and 4: the tab here is right.
      }
      const base::DictValue* d = value->GetIfDict();
      if (!d) {
        continue;
      }
      const std::string url = StrOr(*d, "url");
      if (GURL(url).SchemeIsFile() || !GURL(url).is_valid()) {
        continue;
      }
      const bool is_new = existing == work.pages.end();
      Page& page = work.pages[id];
      page.id = id;
      page.space_id = StrOr(*d, "space");
      page.container = StrOr(*d, "container") == "later" ? Container::kLater
                                                          : Container::kActivity;
      page.activity_id =
          page.container == Container::kActivity ? StrOr(*d, "activity") : "";
      page.path_id =
          page.container == Container::kActivity ? StrOr(*d, "path") : "";
      page.kept = page.container == Container::kActivity &&
                  d->FindBool("kept").value_or(false);
      page.url = url;
      page.title = StrOr(*d, "title");
      page.custom_name = StrOr(*d, "name");
      page.was_live = false;
      page.archived.reset();
      if (is_new || page.nav_hash.empty()) {
        result.needs_navigation.push_back(id);
      }
      page_prev[id] = StrOr(*d, "prev");
      touched_pages.insert(id);
    }
  }
  // Scenes.
  if (const Changes* list = collection(kScenes)) {
    for (const auto& [id, value] : *list) {
      const size_t slash = id.find('/');
      if (slash == std::string::npos) {
        continue;
      }
      const SceneKey key(id.substr(0, slash), id.substr(slash + 1));
      if (!value) {
        if (work.scenes.erase(key)) {
          touched_scenes.insert(key);
        }
        continue;
      }
      const base::DictValue* d = value->GetIfDict();
      if (!d) {
        continue;
      }
      Scene scene;
      const int layout = d->FindInt("layout").value_or(0);
      scene.layout = layout == 1   ? Layout::kSideBySide
                     : layout == 2 ? Layout::kStacked
                                   : Layout::kSingle;
      scene.ratio = d->FindDouble("ratio").value_or(0.5);
      scene.start_page_id = StrOr(*d, "start");
      scene.end_page_id = StrOr(*d, "end");
      scene.focused = d->FindInt("focused").value_or(0);
      work.scenes[key] = scene;
      touched_scenes.insert(key);
    }
  }

  // Pages left behind by a deleted Activity or path: live ones go to Today
  // (rule 5), saved ones go with it.
  for (auto it = work.pages.begin(); it != work.pages.end();) {
    Page& page = it->second;
    const bool orphan =
        page.container == Container::kActivity &&
        (!work.activities.contains(page.activity_id) ||
         !work.paths.contains(page.path_id));
    if (!orphan) {
      ++it;
      continue;
    }
    touched_pages.insert(it->first);
    if (local.live_pages.contains(it->first)) {
      page.container = Container::kRecent;
      page.activity_id.clear();
      page.path_id.clear();
      page.kept = false;
      page.pos = -1;
      result.unbound_pages.push_back(it->first);
      ++it;
    } else {
      it = work.pages.erase(it);
    }
  }
  for (auto it = work.paths.begin(); it != work.paths.end();) {
    if (!work.activities.contains(it->second.activity_id)) {
      touched_paths.insert(it->first);
      it = work.paths.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = work.scenes.begin(); it != work.scenes.end();) {
    if (!work.paths.contains(it->first.second)) {
      touched_scenes.insert(it->first);
      it = work.scenes.erase(it);
    } else {
      ++it;
    }
  }

  // Positions. Each touched group is rebuilt from prev links: received ones
  // for remote records, the current order for the others. Today pages that
  // came back from elsewhere (pos -1) go first.
  {
    std::map<std::string, std::vector<std::pair<std::string, std::string>>>
        groups;
    std::set<std::string> group_names;
    for (const std::string& id : touched_pages) {
      if (auto it = work.pages.find(id); it != work.pages.end()) {
        group_names.insert(GroupOfPage(it->second));
      }
    }
    for (const std::string& id : touched_pages) {
      if (auto it = model.pages.find(id); it != model.pages.end()) {
        group_names.insert(GroupOfPage(it->second));
      }
    }
    std::map<std::string, std::vector<Page*>> members;
    for (auto& [id, page] : work.pages) {
      const std::string group = GroupOfPage(page);
      if (group_names.contains(group)) {
        members[group].push_back(&page);
      }
    }
    for (auto& [group, list] : members) {
      std::ranges::sort(list, [](const Page* a, const Page* b) {
        return a->pos != b->pos ? a->pos < b->pos : a->id < b->id;
      });
      std::vector<std::pair<std::string, std::string>> links;
      std::string before;
      for (Page* page : list) {
        auto received = page_prev.find(page->id);
        links.emplace_back(page->id, received != page_prev.end()
                                         ? received->second
                                         : before);
        before = page->id;
      }
      std::map<std::string, int> pos_of;
      internal_merge::Reorder(pos_of, links);
      for (Page* page : list) {
        page->pos = pos_of[page->id];
      }
    }
  }
  {
    std::map<std::string, std::vector<Activity*>> by_space;
    for (auto& [id, a] : work.activities) {
      by_space[a.space_id].push_back(&a);
    }
    for (auto& [space, list] : by_space) {
      std::ranges::sort(list, [](const Activity* a, const Activity* b) {
        return a->pos != b->pos ? a->pos < b->pos : a->id < b->id;
      });
      std::vector<std::pair<std::string, std::string>> links;
      std::string before;
      for (Activity* a : list) {
        auto received = activity_prev.find(a->id);
        links.emplace_back(a->id, received != activity_prev.end()
                                      ? received->second
                                      : before);
        before = a->id;
      }
      std::map<std::string, int> pos_of;
      internal_merge::Reorder(pos_of, links);
      for (Activity* a : list) {
        if (a->pos != pos_of[a->id]) {
          a->pos = pos_of[a->id];
          touched_activities.insert(a->id);
        }
      }
    }
  }
  {
    std::map<std::string, std::vector<Path*>> by_activity;
    for (auto& [id, p] : work.paths) {
      by_activity[p.activity_id].push_back(&p);
    }
    for (auto& [activity, list] : by_activity) {
      std::ranges::sort(list, [](const Path* a, const Path* b) {
        return a->pos != b->pos ? a->pos < b->pos : a->id < b->id;
      });
      std::vector<std::pair<std::string, std::string>> links;
      std::string before;
      for (Path* p : list) {
        auto received = path_prev.find(p->id);
        links.emplace_back(p->id,
                           received != path_prev.end() ? received->second
                                                       : before);
        before = p->id;
      }
      std::map<std::string, int> pos_of;
      internal_merge::Reorder(pos_of, links);
      for (Path* p : list) {
        if (p->pos != pos_of[p->id]) {
          p->pos = pos_of[p->id];
          touched_paths.insert(p->id);
        }
      }
    }
  }

  // The difference, as one RestoreRecords. Every page of a renumbered group
  // is included (its pos may have moved).
  RestoreRecords records;
  bool any = false;
  for (const auto& [id, page] : work.pages) {
    auto before = model.pages.find(id);
    if (before == model.pages.end() || !(before->second == page)) {
      records.pages.push_back(page);
      any = true;
    }
  }
  for (const auto& [id, page] : model.pages) {
    if (!work.pages.contains(id)) {
      records.remove_pages.push_back(id);
      any = true;
    }
  }
  for (const auto& [id, a] : work.activities) {
    auto before = model.activities.find(id);
    if (before == model.activities.end() || !(before->second == a)) {
      records.activities.push_back(a);
      any = true;
    }
  }
  for (const auto& [id, a] : model.activities) {
    if (!work.activities.contains(id)) {
      records.remove_activities.push_back(id);
      any = true;
    }
  }
  for (const auto& [id, p] : work.paths) {
    auto before = model.paths.find(id);
    if (before == model.paths.end() || !(before->second == p)) {
      records.paths.push_back(p);
      any = true;
    }
  }
  for (const auto& [id, p] : model.paths) {
    if (!work.paths.contains(id)) {
      records.remove_paths.push_back(id);
      any = true;
    }
  }
  for (const auto& [key, scene] : work.scenes) {
    auto before = model.scenes.find(key);
    if (before == model.scenes.end() || !(before->second == scene)) {
      records.scenes.emplace_back(key, scene);
      any = true;
    }
  }
  for (const auto& [key, scene] : model.scenes) {
    if (!work.scenes.contains(key)) {
      records.remove_scenes.push_back(key);
      any = true;
    }
  }
  if (any) {
    result.records = std::move(records);
  }
  return result;
}

// Gives every new page in the result a navigation hash (Later and Archive
// pages need one; the caller saves a one-entry list for the URL).
template <typename MakeHash>
void FillNavigation(MergeResult& result, MakeHash make_hash) {
  if (!result.records) {
    return;
  }
  const std::set<std::string> needs(result.needs_navigation.begin(),
                                    result.needs_navigation.end());
  for (Page& page : result.records->pages) {
    if (needs.contains(page.id) && page.nav_hash.empty()) {
      page.nav_hash = make_hash(page);
    }
  }
}

// ---- First sync: one "Home" ------------------------------------------------

// On a device's first sync, a remote Space with the same name as a local
// Space that has never synced is the same Space: the local one takes the
// remote id (else every device would add its own "Home"). Returns local id
// → remote id.
inline std::map<std::string, std::string> SpacesToAdopt(
    const std::vector<std::pair<std::string, std::string>>& local_id_name,
    const Changes& remote_spaces,
    const std::set<std::string>& ever_synced) {
  std::map<std::string, std::string> adopt;
  std::set<std::string> taken;
  for (const auto& [remote_id, value] : remote_spaces) {
    const base::DictValue* d = value ? value->GetIfDict() : nullptr;
    const std::string* name = d ? d->FindString("name") : nullptr;
    if (!name) {
      continue;
    }
    for (const auto& [local_id, local_name] : local_id_name) {
      if (local_name == *name && local_id != remote_id &&
          !ever_synced.contains(local_id) && !taken.contains(local_id) &&
          !remote_spaces.contains(local_id)) {
        adopt[local_id] = remote_id;
        taken.insert(local_id);
        break;
      }
    }
  }
  return adopt;
}

// The records that move everything from Space `from` to Space `to` (the
// Space record itself, its Activities and pages).
inline RestoreRecords RenameSpace(const Model& model,
                                  const std::string& from,
                                  const std::string& to) {
  RestoreRecords records;
  if (auto it = model.spaces.find(from); it != model.spaces.end()) {
    Space space = it->second;
    space.id = to;
    records.spaces.push_back(space);
    records.remove_spaces.push_back(from);
  }
  for (const auto& [id, a] : model.activities) {
    if (a.space_id == from) {
      Activity moved = a;
      moved.space_id = to;
      records.activities.push_back(moved);
    }
  }
  for (const auto& [id, p] : model.pages) {
    if (p.space_id == from) {
      Page moved = p;
      moved.space_id = to;
      records.pages.push_back(moved);
    }
  }
  return records;
}

}  // namespace mori::workspace::wsync

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_SYNC_CORE_H_

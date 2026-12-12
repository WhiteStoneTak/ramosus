// Workspace model (Activities, Pages, Scenes, Rewind), the data and rules
// without any browser UI so they can be unit tested on their own
// (tests/ramosus_workspace_test.cc). Spec: docs/ramosus/NEXT_GEN_SPEC.md,
// sections 3, 4, 5.2, 8 and 13.3.
//
// Every structural change goes through Apply(). Apply checks the Op first and
// refuses a bad one without touching the model; a good one is applied and its
// inverse (a RestoreRecords Op holding the exact earlier records) is returned.
// Times are int64 microseconds (base::Time::ToDeltaSinceWindowsEpoch).

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_CORE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_CORE_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include "base/json/json_writer.h"
#include "base/strings/string_util.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces_core.h"

namespace mori::workspace {

enum class Container : int {
  kFavorite = 1,
  kPinned,
  kActivity,
  kRecent,
  kLater,
  kArchive
};
enum class Layout : int { kSingle = 0, kSideBySide, kStacked };

inline constexpr size_t kMaxNoteBytes = 4096;
inline constexpr int kMaxOpenPaths = 8;  // Per Activity (9.1).

inline bool IsValidContainer(Container container) {
  const int value = static_cast<int>(container);
  return value >= static_cast<int>(Container::kFavorite) &&
         value <= static_cast<int>(Container::kArchive);
}

struct Page {
  std::string id, space_id;
  Container container = Container::kRecent;
  std::string activity_id, path_id;  // Only when container == kActivity.
  bool kept = false;
  std::string folder;  // Pinned (EncodeFolderSession text); kept while archived.
  int pos = 0;
  std::string url, title, custom_name, nav_hash, opener_id;
  bool was_live = false;
  std::optional<Container> prior_container;
  std::string prior_activity_id;
  int64_t created = 0, updated = 0, last_active = 0;
  std::optional<int64_t> archived;
  // Schema v2 (NEXT_GEN_SPEC 6.8 AU-06): on how many separate local days
  // the page was used, and the last such day (days since the epoch).
  int use_days = 0;
  int64_t last_use_day = 0;

  bool operator==(const Page&) const = default;
};

struct Path {
  std::string id, activity_id, parent_id, title, forked_from_page_id;
  bool closed = false;
  int pos = 0;

  bool operator==(const Path&) const = default;
};

struct Scene {
  Layout layout = Layout::kSingle;
  double ratio = 0.5;
  std::string start_page_id, end_page_id;
  int focused = 0;

  bool operator==(const Scene&) const = default;
};

struct Activity {
  std::string id, space_id, title, icon, current_path_id, note;
  bool done = false, collapsed = false;
  int pos = 0;
  int64_t created = 0, updated = 0;
  std::optional<int64_t> last_open, last_pause, done_at;

  bool operator==(const Activity&) const = default;
};

struct Space {
  std::string id, name, icon;
  int light = -1;
  int pos = 0;
  std::vector<std::string> open_activities;
  std::string selected_page_id;

  bool operator==(const Space&) const = default;
};

using SceneKey = std::pair<std::string, std::string>;  // (activity, path)

// A Recipe (10.3): an Activity's structure kept to start new ones from.
// `body` is the .ramosus-recipe JSON (ramosus_share_core.h).
struct Recipe {
  std::string id, name, icon, body;
  int64_t created = 0, updated = 0;

  bool operator==(const Recipe&) const = default;
};

struct Model {
  std::map<std::string, Space> spaces;
  std::map<std::string, Activity> activities;
  std::map<std::string, Path> paths;
  std::map<std::string, Page> pages;
  std::map<SceneKey, Scene> scenes;

  bool operator==(const Model&) const = default;
};

// Where a page lives (the target of MovePage / RestorePage and the result of
// AssignContainer). An empty space_id means "the page's own Space" (for an
// Activity: the Activity's Space; for kFavorite: none).
struct Placement {
  Container container = Container::kRecent;
  std::string space_id, activity_id, path_id;
  bool kept = false;
  std::string folder;

  bool operator==(const Placement&) const = default;
};

// ---- Ops (4.4) -------------------------------------------------------------

struct CreateActivity {
  std::string id, space, title, icon;
  int pos = -1;  // Index among the Space's Activities; <0 or too big = last.
  std::string path_id;  // The Main path's id; empty = "<id>.main".
};
struct UpdateActivity {
  std::string id;
  std::optional<std::string> title, icon, note;
  std::optional<int> status;  // 0 active, 1 done.
  std::optional<bool> collapsed;
};
struct DeleteActivity {
  std::string id;
};
struct MovePage {
  std::string page;
  Container container = Container::kRecent;
  std::string activity, path;  // Activity only; empty path = current path.
  bool kept = false;
  std::string folder;  // Pinned only; empty keeps the page's folder.
  int pos = -1;        // Index in the target group; <0 or too big = last.
  // Empty = the page's own Space (Activity: the Activity's Space).
  std::string space;
};
struct SavePage {
  std::string page, nav_hash;
  bool was_live = true;
};
struct ArchivePages {
  std::vector<std::string> pages;
};
struct RestorePage {
  std::string page;
  Container container = Container::kRecent;
  std::string activity, path;
  int pos = -1;
  bool kept = false;
  std::string folder;
  std::string space;
};
struct PurgePages {
  std::vector<std::string> pages;
};
struct SetScene {
  std::string activity, path;
  Scene scene;
};
// Paths (NEXT_GEN_SPEC 9.1): another way through an Activity's work.
struct CreatePath {
  std::string id, activity, parent, title, forked_from_page;
};
// The Activity works on `path` from now on.
struct SwitchPath {
  std::string activity, path;
};
// Closes a path that is not the Main one: its pages go to the Archive
// (keeping their Activity as prior_activity_id), and the Activity goes back
// to the nearest open parent if it was on this path.
struct ClosePath {
  std::string path;
};
// The inverse of every other Op: put exact records back / remove records.
struct RestoreRecords {
  std::vector<Page> pages;
  std::vector<std::string> remove_pages;
  std::vector<Activity> activities;
  std::vector<std::string> remove_activities;
  std::vector<Path> paths;
  std::vector<std::string> remove_paths;
  std::vector<Space> spaces;
  std::vector<std::string> remove_spaces;
  std::vector<std::pair<SceneKey, Scene>> scenes;
  std::vector<SceneKey> remove_scenes;
};

using Op = std::variant<CreateActivity,
                        UpdateActivity,
                        DeleteActivity,
                        MovePage,
                        SavePage,
                        ArchivePages,
                        RestorePage,
                        PurgePages,
                        SetScene,
                        CreatePath,
                        SwitchPath,
                        ClosePath,
                        RestoreRecords>;

struct ChangeSet {
  std::set<std::string> pages, activities, paths, spaces;

  bool empty() const {
    return pages.empty() && activities.empty() && paths.empty() &&
           spaces.empty();
  }
};
struct ApplyResult {
  bool ok = false;
  std::string error;
  std::vector<Op> inverse;
  ChangeSet changes;
  bool destructive = false;
};

// ---- Integrity (4.2) -------------------------------------------------------

namespace internal {

using GroupKey = std::tuple<std::string, int, std::string, std::string>;

inline GroupKey GroupKeyOf(const Page& page) {
  return {page.space_id, static_cast<int>(page.container), page.activity_id,
          page.path_id};
}

inline bool IsBlank(std::string_view text) {
  return base::TrimWhitespaceASCII(text, base::TRIM_ALL).empty();
}

}  // namespace internal

// The integrity rules of 4.2. Empty == valid. Rule 4 (one tab per page) is a
// runtime invariant and is not checked here. Messages start with "rule<N>:"
// for the numbered rules and "ref:" for broken references.
inline std::vector<std::string> Validate(const Model& model) {
  std::vector<std::string> errors;
  std::map<internal::GroupKey, std::vector<std::pair<int, std::string>>> groups;
  for (const auto& [id, page] : model.pages) {
    if (id != page.id || id.empty()) {
      errors.push_back("ref: page key '" + id + "' differs from its id");
    }
    if (!IsValidContainer(page.container)) {
      errors.push_back("ref: page " + id + " has an unknown container");
      continue;
    }
    const bool in_activity = page.container == Container::kActivity;
    // Rule 1.
    if (in_activity) {
      if (page.activity_id.empty() || page.path_id.empty()) {
        errors.push_back("rule1: page " + id +
                         " is in an Activity but has no activity_id/path_id");
      }
    } else if (!page.activity_id.empty() || !page.path_id.empty()) {
      errors.push_back("rule1: page " + id +
                       " is outside an Activity but has activity_id/path_id");
    }
    // Rule 2 (the part the model can know: Later and Archive hold no tab).
    if ((page.container == Container::kLater ||
         page.container == Container::kArchive) &&
        page.nav_hash.empty()) {
      errors.push_back("rule2: page " + id + " is in Later/Archive without nav_hash");
    }
    if (page.kept && !in_activity) {
      errors.push_back("ref: page " + id + " is kept outside an Activity");
    }
    // References.
    if (page.space_id.empty()) {
      if (page.container != Container::kFavorite &&
          page.container != Container::kArchive) {
        errors.push_back("ref: page " + id + " has no space_id");
      }
    } else if (!model.spaces.contains(page.space_id)) {
      errors.push_back("ref: page " + id + " names a missing Space");
    }
    if (in_activity && !page.activity_id.empty() && !page.path_id.empty()) {
      auto activity = model.activities.find(page.activity_id);
      auto path = model.paths.find(page.path_id);
      if (activity == model.activities.end()) {
        errors.push_back("ref: page " + id + " names a missing Activity");
      } else if (activity->second.space_id != page.space_id) {
        errors.push_back("ref: page " + id + " is in another Space than its Activity");
      }
      if (path == model.paths.end() ||
          path->second.activity_id != page.activity_id) {
        errors.push_back("ref: page " + id + " names a missing path of its Activity");
      }
    }
    groups[internal::GroupKeyOf(page)].emplace_back(page.pos, id);
  }
  // Rule 3.
  for (auto& [key, members] : groups) {
    std::sort(members.begin(), members.end());
    for (size_t i = 0; i < members.size(); ++i) {
      if (members[i].first != static_cast<int>(i)) {
        errors.push_back("rule3: pos of page " + members[i].second +
                         " is not contiguous from 0");
        break;
      }
    }
  }
  // Rule 5 and the Activity references.
  std::map<std::string, int> mains;
  for (const auto& [id, path] : model.paths) {
    if (!model.activities.contains(path.activity_id)) {
      errors.push_back("ref: path " + id + " names a missing Activity");
      continue;
    }
    if (path.parent_id.empty()) {
      ++mains[path.activity_id];
    } else {
      auto parent = model.paths.find(path.parent_id);
      if (parent == model.paths.end() ||
          parent->second.activity_id != path.activity_id) {
        errors.push_back("ref: path " + id + " has a bad parent");
      }
    }
  }
  for (const auto& [id, activity] : model.activities) {
    if (mains[id] != 1) {
      errors.push_back("rule5: Activity " + id +
                       " must have exactly one path without parent_id");
    }
    if (!model.spaces.contains(activity.space_id)) {
      errors.push_back("ref: Activity " + id + " names a missing Space");
    }
    auto current = model.paths.find(activity.current_path_id);
    if (current == model.paths.end() || current->second.activity_id != id) {
      errors.push_back("ref: Activity " + id + " has a bad current_path_id");
    }
  }
  for (const auto& [key, scene] : model.scenes) {
    auto path = model.paths.find(key.second);
    if (path == model.paths.end() || path->second.activity_id != key.first) {
      errors.push_back("ref: scene (" + key.first + ", " + key.second +
                       ") names a missing path");
    }
  }
  return errors;
}

// ---- Apply (4.4) -----------------------------------------------------------

namespace internal {

// Records the first state of every record an Op touches, so the inverse and
// the ChangeSet can be computed and a failed Restore can be rolled back.
struct Journal {
  std::map<std::string, std::optional<Page>> pages;
  std::map<std::string, std::optional<Activity>> activities;
  std::map<std::string, std::optional<Path>> paths;
  std::map<std::string, std::optional<Space>> spaces;
  std::map<SceneKey, std::optional<Scene>> scenes;
};

template <typename K, typename V>
void Remember(const std::map<K, V>& records,
              std::map<K, std::optional<V>>& journal,
              const K& key) {
  if (journal.contains(key)) {
    return;
  }
  auto it = records.find(key);
  journal.emplace(key, it == records.end() ? std::optional<V>()
                                           : std::optional<V>(it->second));
}

template <typename K, typename V>
V& Edit(std::map<K, V>& records, std::map<K, std::optional<V>>& journal,
        const K& key) {
  Remember(records, journal, key);
  return records[key];
}

template <typename K, typename V>
void Erase(std::map<K, V>& records, std::map<K, std::optional<V>>& journal,
           const K& key) {
  Remember(records, journal, key);
  records.erase(key);
}

template <typename K, typename V>
void Rollback(std::map<K, V>& records,
              const std::map<K, std::optional<V>>& journal) {
  for (const auto& [key, original] : journal) {
    if (original) {
      records[key] = *original;
    } else {
      records.erase(key);
    }
  }
}

// What changed in `records` since `journal`: the inverse's restore/remove
// lists and the keys that differ.
template <typename K, typename V, typename Changed>
void Collect(const std::map<K, V>& records,
             const std::map<K, std::optional<V>>& journal,
             std::vector<V>& restore, std::vector<K>& remove,
             const Changed& changed) {
  for (const auto& [key, original] : journal) {
    auto it = records.find(key);
    const bool exists = it != records.end();
    if (exists && original && *original == it->second) {
      continue;
    }
    if (!exists && !original) {
      continue;
    }
    changed(key);
    if (original) {
      restore.push_back(*original);
    } else {
      remove.push_back(key);
    }
  }
}

class Applier {
 public:
  Applier(Model& model, int64_t now) : model_(model), now_(now) {}

  ApplyResult Run(const Op& op) {
    const bool ok =
        std::visit([this](const auto& typed) { return Do(typed); }, op);
    ApplyResult result;
    if (!ok) {
      result.error = error_;
      return result;
    }
    result.ok = true;
    result.destructive = destructive_;
    RestoreRecords inverse;
    Collect(model_.pages, journal_.pages, inverse.pages, inverse.remove_pages,
            [&](const std::string& id) { result.changes.pages.insert(id); });
    Collect(model_.activities, journal_.activities, inverse.activities,
            inverse.remove_activities,
            [&](const std::string& id) { result.changes.activities.insert(id); });
    Collect(model_.paths, journal_.paths, inverse.paths, inverse.remove_paths,
            [&](const std::string& id) { result.changes.paths.insert(id); });
    Collect(model_.spaces, journal_.spaces, inverse.spaces,
            inverse.remove_spaces,
            [&](const std::string& id) { result.changes.spaces.insert(id); });
    for (const auto& [key, original] : journal_.scenes) {
      auto it = model_.scenes.find(key);
      const bool exists = it != model_.scenes.end();
      if ((exists && original && *original == it->second) ||
          (!exists && !original)) {
        continue;
      }
      result.changes.activities.insert(key.first);
      result.changes.paths.insert(key.second);
      if (original) {
        inverse.scenes.emplace_back(key, *original);
      } else {
        inverse.remove_scenes.push_back(key);
      }
    }
    if (!result.changes.empty()) {
      result.inverse.push_back(std::move(inverse));
    }
    return result;
  }

 private:
  struct Resolved {
    Container container;
    std::string space_id, activity_id, path_id, folder;
    bool kept = false;
  };

  bool Fail(std::string message) {
    error_ = std::move(message);
    return false;
  }

  Page& EditPage(const std::string& id) {
    return Edit(model_.pages, journal_.pages, id);
  }

  std::vector<std::string> Members(const GroupKey& key,
                                   const std::set<std::string>& exclude) const {
    std::vector<std::pair<int, std::string>> found;
    for (const auto& [id, page] : model_.pages) {
      if (GroupKeyOf(page) == key && !exclude.contains(id)) {
        found.emplace_back(page.pos, id);
      }
    }
    std::sort(found.begin(), found.end());
    std::vector<std::string> ids;
    ids.reserve(found.size());
    for (auto& entry : found) {
      ids.push_back(std::move(entry.second));
    }
    return ids;
  }

  void SetPos(const std::string& id, int pos) {
    if (model_.pages.at(id).pos != pos) {
      EditPage(id).pos = pos;
    }
  }

  void Renumber(const GroupKey& key) {
    const std::vector<std::string> ids = Members(key, {});
    for (size_t i = 0; i < ids.size(); ++i) {
      SetPos(ids[i], static_cast<int>(i));
    }
  }

  // Puts `ids` (already carrying the group's fields) into the group at `pos`.
  void Place(const std::vector<std::string>& ids, const GroupKey& key, int pos) {
    const std::set<std::string> moving(ids.begin(), ids.end());
    std::vector<std::string> order = Members(key, moving);
    const size_t at = pos < 0 ? order.size()
                              : std::min(static_cast<size_t>(pos), order.size());
    order.insert(order.begin() + at, ids.begin(), ids.end());
    for (size_t i = 0; i < order.size(); ++i) {
      SetPos(order[i], static_cast<int>(i));
    }
  }

  void PlaceActivity(const std::string& space_id, const std::string& moving,
                     int pos) {
    std::vector<std::pair<int, std::string>> found;
    for (const auto& [id, activity] : model_.activities) {
      if (activity.space_id == space_id && id != moving) {
        found.emplace_back(activity.pos, id);
      }
    }
    std::sort(found.begin(), found.end());
    std::vector<std::string> order;
    for (auto& entry : found) {
      order.push_back(std::move(entry.second));
    }
    if (!moving.empty()) {
      const size_t at = pos < 0 ? order.size()
                                : std::min(static_cast<size_t>(pos), order.size());
      order.insert(order.begin() + at, moving);
    }
    for (size_t i = 0; i < order.size(); ++i) {
      if (model_.activities.at(order[i]).pos != static_cast<int>(i)) {
        Edit(model_.activities, journal_.activities, order[i]).pos =
            static_cast<int>(i);
      }
    }
  }

  // Checks a target for MovePage / RestorePage and fills in the defaults.
  bool Resolve(const Page& page, const Placement& to, Resolved* out) {
    if (!IsValidContainer(to.container)) {
      return Fail("unknown container");
    }
    if (to.container == Container::kArchive) {
      return Fail("use ArchivePages to archive");
    }
    out->container = to.container;
    if (to.container == Container::kActivity) {
      auto activity = model_.activities.find(to.activity_id);
      if (activity == model_.activities.end()) {
        return Fail("no such Activity: " + to.activity_id);
      }
      if (!to.space_id.empty() && to.space_id != activity->second.space_id) {
        return Fail("space_id differs from the Activity's Space");
      }
      out->activity_id = to.activity_id;
      out->path_id = to.path_id.empty() ? activity->second.current_path_id
                                        : to.path_id;
      auto path = model_.paths.find(out->path_id);
      if (path == model_.paths.end() ||
          path->second.activity_id != to.activity_id) {
        return Fail("no such path in the Activity: " + out->path_id);
      }
      if (path->second.closed) {
        return Fail("the path is closed: " + out->path_id);
      }
      out->space_id = activity->second.space_id;
      out->kept = to.kept;
      return true;
    }
    if (!to.activity_id.empty() || !to.path_id.empty()) {
      return Fail("activity_id/path_id given for a container outside Activities");
    }
    if (to.kept) {
      return Fail("kept is only for pages in an Activity");
    }
    if (to.container == Container::kFavorite) {
      if (!to.space_id.empty()) {
        return Fail("Favorites belong to no Space");
      }
    } else {
      out->space_id = to.space_id.empty() ? page.space_id : to.space_id;
      if (out->space_id.empty()) {
        return Fail("space_id is needed");
      }
      if (!model_.spaces.contains(out->space_id)) {
        return Fail("no such Space: " + out->space_id);
      }
    }
    if (to.container == Container::kLater && page.nav_hash.empty()) {
      return Fail("page " + page.id + " has no nav_hash (SavePage first)");
    }
    if (to.container == Container::kPinned) {
      out->folder = to.folder.empty() ? page.folder : to.folder;
    }
    return true;
  }

  // Shared by MovePage and RestorePage.
  bool PlacePages(const std::vector<std::string>& ids,
                  const Placement& to,
                  int pos,
                  bool restoring) {
    if (ids.empty()) {
      return Fail("no pages");
    }
    std::set<std::string> seen;
    std::vector<Resolved> targets;
    for (const std::string& id : ids) {
      auto it = model_.pages.find(id);
      if (it == model_.pages.end()) {
        return Fail("no such page: " + id);
      }
      if (!seen.insert(id).second) {
        return Fail("page listed twice: " + id);
      }
      const Container from = it->second.container;
      if (restoring ? (from != Container::kArchive && from != Container::kLater)
                    : from == Container::kArchive) {
        return Fail(restoring ? "page is not in Archive or Later: " + id
                              : "page is archived (use RestorePage): " + id);
      }
      Resolved resolved;
      if (!Resolve(it->second, to, &resolved)) {
        return false;
      }
      targets.push_back(std::move(resolved));
    }
    std::set<GroupKey> sources;
    std::vector<std::pair<GroupKey, std::vector<std::string>>> destinations;
    for (size_t i = 0; i < ids.size(); ++i) {
      Page& page = EditPage(ids[i]);
      sources.insert(GroupKeyOf(page));
      const Resolved& target = targets[i];
      page.container = target.container;
      page.space_id = target.space_id;
      page.activity_id = target.activity_id;
      page.path_id = target.path_id;
      page.kept = target.kept;
      page.folder = target.folder;
      page.updated = now_;
      if (restoring) {
        page.archived.reset();
        page.prior_container.reset();
        page.prior_activity_id.clear();
      }
      const GroupKey key = GroupKeyOf(page);
      auto dest = std::find_if(destinations.begin(), destinations.end(),
                               [&](const auto& d) { return d.first == key; });
      if (dest == destinations.end()) {
        destinations.push_back({key, {}});
        dest = destinations.end() - 1;
      }
      dest->second.push_back(ids[i]);
    }
    for (const auto& [key, group_ids] : destinations) {
      Place(group_ids, key, pos);
    }
    for (const GroupKey& key : sources) {
      Renumber(key);
    }
    return true;
  }

  // Moves a page into the archive (fields only; the caller places it).
  void ArchiveFields(const std::string& id) {
    Page& page = EditPage(id);
    page.prior_container = page.container;
    page.prior_activity_id = page.activity_id;
    page.container = Container::kArchive;
    page.activity_id.clear();
    page.path_id.clear();
    page.kept = false;
    page.archived = now_;
    page.updated = now_;
  }

  bool Do(const CreatePath& op) {
    auto activity = model_.activities.find(op.activity);
    if (activity == model_.activities.end()) {
      return Fail("no such Activity: " + op.activity);
    }
    auto parent = model_.paths.find(op.parent);
    if (parent == model_.paths.end() ||
        parent->second.activity_id != op.activity || parent->second.closed) {
      return Fail("bad parent path: " + op.parent);
    }
    if (op.id.empty() || model_.paths.contains(op.id)) {
      return Fail("bad or duplicate path id: " + op.id);
    }
    if (IsBlank(op.title)) {
      return Fail("empty title");
    }
    int open = 0;
    int count = 0;
    for (const auto& [id, path] : model_.paths) {
      if (path.activity_id == op.activity) {
        ++count;
        open += !path.closed;
      }
    }
    if (open >= kMaxOpenPaths) {
      return Fail("too many open paths");
    }
    Path& path = Edit(model_.paths, journal_.paths, op.id);
    path.id = op.id;
    path.activity_id = op.activity;
    path.parent_id = op.parent;
    path.title = std::string(base::TrimWhitespaceASCII(op.title, base::TRIM_ALL));
    path.forked_from_page_id = op.forked_from_page;
    path.pos = count;
    return true;
  }

  bool Do(const SwitchPath& op) {
    auto activity = model_.activities.find(op.activity);
    auto path = model_.paths.find(op.path);
    if (activity == model_.activities.end() || path == model_.paths.end() ||
        path->second.activity_id != op.activity || path->second.closed) {
      return Fail("bad path to switch to: " + op.path);
    }
    if (activity->second.current_path_id == op.path) {
      return true;
    }
    Activity& edited = Edit(model_.activities, journal_.activities, op.activity);
    edited.current_path_id = op.path;
    edited.updated = now_;
    return true;
  }

  bool Do(const ClosePath& op) {
    auto it = model_.paths.find(op.path);
    if (it == model_.paths.end() || it->second.closed) {
      return Fail("no open path: " + op.path);
    }
    if (it->second.parent_id.empty()) {
      return Fail("the Main path cannot be closed");
    }
    const std::string activity_id = it->second.activity_id;
    std::vector<std::string> members;
    for (const auto& [id, page] : model_.pages) {
      if (page.container == Container::kActivity && page.path_id == op.path) {
        if (page.nav_hash.empty()) {
          return Fail("page " + id + " has no nav_hash (SavePage first)");
        }
        members.push_back(id);
      }
    }
    destructive_ = true;
    std::set<GroupKey> archives;
    for (const std::string& id : members) {
      ArchiveFields(id);
      Page& page = EditPage(id);
      page.pos = static_cast<int>(Members(GroupKeyOf(page), {id}).size());
      archives.insert(GroupKeyOf(page));
    }
    for (const GroupKey& key : archives) {
      Renumber(key);
    }
    Path& path = Edit(model_.paths, journal_.paths, op.path);
    path.closed = true;
    // Back to the nearest open ancestor (Main at the latest).
    Activity& activity = Edit(model_.activities, journal_.activities, activity_id);
    if (activity.current_path_id == op.path) {
      std::string next = path.parent_id;
      while (true) {
        auto parent = model_.paths.find(next);
        if (parent == model_.paths.end() || !parent->second.closed ||
            parent->second.parent_id.empty()) {
          break;
        }
        next = parent->second.parent_id;
      }
      activity.current_path_id = next;
    }
    activity.updated = now_;
    return true;
  }

  bool Do(const CreateActivity& op) {
    if (op.id.empty() || model_.activities.contains(op.id)) {
      return Fail("bad or duplicate Activity id: " + op.id);
    }
    if (!model_.spaces.contains(op.space)) {
      return Fail("no such Space: " + op.space);
    }
    if (IsBlank(op.title)) {
      return Fail("empty title");
    }
    const std::string path_id = op.path_id.empty() ? op.id + ".main" : op.path_id;
    if (model_.paths.contains(path_id)) {
      return Fail("duplicate path id: " + path_id);
    }
    Activity& activity = Edit(model_.activities, journal_.activities, op.id);
    activity.id = op.id;
    activity.space_id = op.space;
    activity.title = std::string(
        base::TrimWhitespaceASCII(op.title, base::TRIM_ALL));
    activity.icon = op.icon;
    activity.current_path_id = path_id;
    activity.created = activity.updated = now_;
    Path& main = Edit(model_.paths, journal_.paths, path_id);
    main.id = path_id;
    main.activity_id = op.id;
    main.title = "Main";
    main.pos = 0;
    PlaceActivity(op.space, op.id, op.pos);
    return true;
  }

  bool Do(const UpdateActivity& op) {
    auto it = model_.activities.find(op.id);
    if (it == model_.activities.end()) {
      return Fail("no such Activity: " + op.id);
    }
    if (op.title && IsBlank(*op.title)) {
      return Fail("empty title");
    }
    if (op.status && *op.status != 0 && *op.status != 1) {
      return Fail("status must be 0 or 1");
    }
    if (op.note && op.note->size() > kMaxNoteBytes) {
      return Fail("note is longer than 4 KiB");
    }
    Activity& activity = Edit(model_.activities, journal_.activities, op.id);
    if (op.title) {
      activity.title = std::string(
          base::TrimWhitespaceASCII(*op.title, base::TRIM_ALL));
    }
    if (op.icon) {
      activity.icon = *op.icon;
    }
    if (op.note) {
      activity.note = *op.note;
    }
    if (op.collapsed) {
      activity.collapsed = *op.collapsed;
    }
    if (op.status) {
      const bool done = *op.status != 0;
      if (done && !activity.done) {
        activity.done_at = now_;
      } else if (!done) {
        activity.done_at.reset();
      }
      activity.done = done;
    }
    activity.updated = now_;
    return true;
  }

  bool Do(const DeleteActivity& op) {
    auto it = model_.activities.find(op.id);
    if (it == model_.activities.end()) {
      return Fail("no such Activity: " + op.id);
    }
    std::vector<std::pair<std::pair<std::string, int>, std::string>> owned;
    for (const auto& [id, page] : model_.pages) {
      if (page.container == Container::kActivity && page.activity_id == op.id) {
        if (page.nav_hash.empty()) {
          return Fail("page " + id + " has no nav_hash (SavePage first)");
        }
        owned.push_back({{page.path_id, page.pos}, id});
      }
    }
    std::sort(owned.begin(), owned.end());
    destructive_ = true;
    const std::string space_id = it->second.space_id;
    std::set<GroupKey> archives;
    for (const auto& entry : owned) {
      const std::string& id = entry.second;
      ArchiveFields(id);
      Page& page = EditPage(id);
      page.pos = static_cast<int>(
          Members({page.space_id, static_cast<int>(Container::kArchive), "", ""},
                  {id})
              .size());
      archives.insert(GroupKeyOf(page));
    }
    for (const GroupKey& key : archives) {
      Renumber(key);
    }
    for (auto scene = model_.scenes.begin(); scene != model_.scenes.end();) {
      if (scene->first.first == op.id) {
        const SceneKey key = scene->first;
        ++scene;
        Erase(model_.scenes, journal_.scenes, key);
      } else {
        ++scene;
      }
    }
    std::vector<std::string> path_ids;
    for (const auto& [id, path] : model_.paths) {
      if (path.activity_id == op.id) {
        path_ids.push_back(id);
      }
    }
    for (const std::string& id : path_ids) {
      Erase(model_.paths, journal_.paths, id);
    }
    Erase(model_.activities, journal_.activities, op.id);
    Space& space = Edit(model_.spaces, journal_.spaces, space_id);
    std::erase(space.open_activities, op.id);
    PlaceActivity(space_id, "", -1);
    return true;
  }

  bool Do(const MovePage& op) {
    return PlacePages({op.page},
                      {op.container, op.space, op.activity, op.path, op.kept,
                       op.folder},
                      op.pos, /*restoring=*/false);
  }

  bool Do(const RestorePage& op) {
    return PlacePages({op.page},
                      {op.container, op.space, op.activity, op.path, op.kept,
                       op.folder},
                      op.pos, /*restoring=*/true);
  }

  bool Do(const SavePage& op) {
    if (!model_.pages.contains(op.page)) {
      return Fail("no such page: " + op.page);
    }
    if (op.nav_hash.empty()) {
      return Fail("empty nav_hash");
    }
    Page& page = EditPage(op.page);
    page.nav_hash = op.nav_hash;
    page.was_live = op.was_live;
    page.updated = now_;
    return true;
  }

  bool Do(const ArchivePages& op) {
    if (op.pages.empty()) {
      return Fail("no pages");
    }
    std::set<std::string> seen;
    for (const std::string& id : op.pages) {
      auto it = model_.pages.find(id);
      if (it == model_.pages.end()) {
        return Fail("no such page: " + id);
      }
      if (!seen.insert(id).second) {
        return Fail("page listed twice: " + id);
      }
      if (it->second.container == Container::kArchive) {
        return Fail("page is already archived: " + id);
      }
      if (it->second.nav_hash.empty()) {
        return Fail("page " + id + " has no nav_hash (SavePage first)");
      }
    }
    destructive_ = op.pages.size() >= 3;
    std::set<GroupKey> sources, archives;
    for (const std::string& id : op.pages) {
      sources.insert(GroupKeyOf(model_.pages.at(id)));
      ArchiveFields(id);
      Page& page = EditPage(id);
      page.pos = static_cast<int>(
          Members(GroupKeyOf(page), {id}).size());
      archives.insert(GroupKeyOf(page));
    }
    for (const GroupKey& key : sources) {
      Renumber(key);
    }
    for (const GroupKey& key : archives) {
      Renumber(key);
    }
    return true;
  }

  bool Do(const PurgePages& op) {
    if (op.pages.empty()) {
      return Fail("no pages");
    }
    std::set<std::string> seen;
    for (const std::string& id : op.pages) {
      auto it = model_.pages.find(id);
      if (it == model_.pages.end()) {
        return Fail("no such page: " + id);
      }
      if (!seen.insert(id).second) {
        return Fail("page listed twice: " + id);
      }
      if (it->second.container != Container::kArchive) {
        return Fail("only archived pages can be purged: " + id);
      }
    }
    destructive_ = true;
    std::set<GroupKey> sources;
    for (const std::string& id : op.pages) {
      sources.insert(GroupKeyOf(model_.pages.at(id)));
      Erase(model_.pages, journal_.pages, id);
    }
    for (const GroupKey& key : sources) {
      Renumber(key);
    }
    return true;
  }

  bool Do(const SetScene& op) {
    auto path = model_.paths.find(op.path);
    if (!model_.activities.contains(op.activity) ||
        path == model_.paths.end() ||
        path->second.activity_id != op.activity) {
      return Fail("no such path in the Activity");
    }
    const Scene& scene = op.scene;
    if (scene.layout < Layout::kSingle || scene.layout > Layout::kStacked) {
      return Fail("unknown layout");
    }
    if (!(scene.ratio > 0.0 && scene.ratio < 1.0)) {
      return Fail("ratio must be between 0 and 1");
    }
    if (scene.focused != 0 && scene.focused != 1) {
      return Fail("focused must be 0 or 1");
    }
    for (const std::string* id : {&scene.start_page_id, &scene.end_page_id}) {
      if (!id->empty() && !model_.pages.contains(*id)) {
        return Fail("no such page in the scene: " + *id);
      }
    }
    if (scene.layout != Layout::kSingle &&
        (scene.start_page_id.empty() || scene.end_page_id.empty() ||
         scene.start_page_id == scene.end_page_id)) {
      return Fail("a split scene needs two different pages");
    }
    Edit(model_.scenes, journal_.scenes, {op.activity, op.path}) = scene;
    return true;
  }

  bool Do(const RestoreRecords& op) {
    for (const std::string& id : op.remove_pages) {
      Erase(model_.pages, journal_.pages, id);
    }
    for (const std::string& id : op.remove_activities) {
      Erase(model_.activities, journal_.activities, id);
    }
    for (const std::string& id : op.remove_paths) {
      Erase(model_.paths, journal_.paths, id);
    }
    for (const std::string& id : op.remove_spaces) {
      Erase(model_.spaces, journal_.spaces, id);
    }
    for (const SceneKey& key : op.remove_scenes) {
      Erase(model_.scenes, journal_.scenes, key);
    }
    for (const Page& page : op.pages) {
      Edit(model_.pages, journal_.pages, page.id) = page;
    }
    for (const Activity& activity : op.activities) {
      Edit(model_.activities, journal_.activities, activity.id) = activity;
    }
    for (const Path& path : op.paths) {
      Edit(model_.paths, journal_.paths, path.id) = path;
    }
    for (const Space& space : op.spaces) {
      Edit(model_.spaces, journal_.spaces, space.id) = space;
    }
    for (const auto& [key, scene] : op.scenes) {
      Edit(model_.scenes, journal_.scenes, key) = scene;
    }
    // The records come from the caller, so make sure they fit together.
    const std::vector<std::string> errors = Validate(model_);
    if (!errors.empty()) {
      Rollback(model_.pages, journal_.pages);
      Rollback(model_.activities, journal_.activities);
      Rollback(model_.paths, journal_.paths);
      Rollback(model_.spaces, journal_.spaces);
      Rollback(model_.scenes, journal_.scenes);
      return Fail("restore would break the model: " + errors.front());
    }
    return true;
  }

  Model& model_;
  const int64_t now_;
  Journal journal_;
  std::string error_;
  bool destructive_ = false;
};

}  // namespace internal

// Checks `op`, applies it, and returns its inverse. A bad op leaves the model
// untouched (ok == false, error set). Records an Op touches get updated = now.
inline ApplyResult Apply(Model& model, const Op& op, int64_t now) {
  return internal::Applier(model, now).Run(op);
}

// Every non-empty nav_hash of the pages in a Space (sorted, unique): what a
// checkpoint of the Space must keep alive (checkpoint_ref).
inline std::vector<std::string> NavHashesOf(const Model& model,
                                            std::string_view space_id) {
  std::set<std::string> hashes;
  for (const auto& [id, page] : model.pages) {
    if (page.space_id == space_id && !page.nav_hash.empty()) {
      hashes.insert(page.nav_hash);
    }
  }
  return {hashes.begin(), hashes.end()};
}

// ---- Page lifecycle (3.4) --------------------------------------------------

enum class PageState { kVisible, kLive, kSuspended, kSaved, kArchived };

struct TabInfo {
  bool has_tab = false;
  bool visible = false;
  // WasDiscarded() || NeedsReload()
  bool discarded_or_needs_reload = false;
};

inline PageState StateOf(const Page& page, const TabInfo& tab) {
  if (page.container == Container::kArchive) {
    return PageState::kArchived;
  }
  if (!tab.has_tab) {
    return PageState::kSaved;
  }
  if (tab.visible) {
    return PageState::kVisible;
  }
  return tab.discarded_or_needs_reload ? PageState::kSuspended
                                       : PageState::kLive;
}

enum class CloseAction {
  kSuspend,      // The tab stays, resting (Favorites, Pinned, Kept).
  kArchive,      // The tab closes and the page goes to Archive.
  kKeepOpen,     // Unsaved input: do not rest it, select a neighbour.
};

// What Cmd+W does to a page's tab. `has_unsaved_input` is Chromium's
// kFormInteractions / kUserEdits reason from CanDiscard (3.4, NG-ACT-03).
inline CloseAction CloseActionFor(const Page& page,
                                  bool has_unsaved_input = false) {
  const bool persistent =
      page.container == Container::kFavorite ||
      page.container == Container::kPinned ||
      (page.container == Container::kActivity && page.kept);
  if (!persistent) {
    return CloseAction::kArchive;
  }
  return has_unsaved_input ? CloseAction::kKeepOpen : CloseAction::kSuspend;
}

// ---- New tab placement (3.5) -----------------------------------------------

struct AssignInput {
  std::string current_space_id;
  // 1: restored / undone / resumed tab carrying a page tag.
  bool has_page_tag = false;
  Placement tagged;
  // 2: opened from an Activity's "+" (or a command naming the Activity);
  //    explicit_path_id is the Activity's current path.
  std::string explicit_activity_id, explicit_path_id;
  // 3, 4: the opener's, or the duplicated tab's, page.
  std::optional<Placement> opener;
  // 5: Peek promoted to a tab / split; the page the Peek was opened from.
  bool is_peek_promotion = false;
  std::optional<Placement> peek_source;
  // 6: Cmd+T, the New Tab button, a link from another app.
  bool is_user_new_tab = false;
  // 7: import; import_has_folder when the item had a folder chain.
  bool is_import = false;
  bool import_has_folder = false;
  // 8: drag and drop target.
  std::optional<Placement> drop_target;
};

inline Placement AssignContainer(const AssignInput& in) {
  auto recent = [&] {
    Placement placement;
    placement.container = Container::kRecent;
    placement.space_id = in.current_space_id;
    return placement;
  };
  auto loose_in_activity = [](const Placement& source) {
    Placement placement;
    placement.container = Container::kActivity;
    placement.space_id = source.space_id;
    placement.activity_id = source.activity_id;
    placement.path_id = source.path_id;
    placement.kept = false;
    return placement;
  };
  if (in.has_page_tag) {  // 1
    return in.tagged;
  }
  if (!in.explicit_activity_id.empty()) {  // 2
    Placement placement;
    placement.container = Container::kActivity;
    placement.space_id = in.current_space_id;
    placement.activity_id = in.explicit_activity_id;
    placement.path_id = in.explicit_path_id;
    return placement;
  }
  if (in.opener) {  // 3, 4
    switch (in.opener->container) {
      case Container::kActivity:
        return loose_in_activity(*in.opener);
      case Container::kFavorite:
      case Container::kPinned:
      case Container::kRecent:
        return recent();
      default:
        break;  // A tab never opens from Later / Archive: fall through.
    }
  }
  if (in.is_peek_promotion && in.peek_source) {  // 5
    return in.peek_source->container == Container::kActivity
               ? loose_in_activity(*in.peek_source)
               : recent();
  }
  if (in.is_user_new_tab) {  // 6
    return recent();
  }
  if (in.is_import) {  // 7
    Placement placement = recent();
    if (in.import_has_folder) {
      placement.container = Container::kPinned;
    }
    return placement;
  }
  if (in.drop_target) {  // 8
    Placement placement = *in.drop_target;
    if (placement.space_id.empty() &&
        placement.container != Container::kFavorite) {
      placement.space_id = in.current_space_id;
    }
    return placement;
  }
  return recent();
}

// ---- Move-to-Front (5.2) ---------------------------------------------------

struct RecentPolicy {
  int stable_head = 3;
  // Settings -> Tabs -> "Sort Today by": Newest first never moves a row.
  bool newest_first = false;
};

// Whether a used page at `index_in_section` (0 = first) moves to the front.
inline bool ShouldMoveToFront(int index_in_section,
                              const RecentPolicy& policy) {
  if (policy.newest_first || index_in_section < 0) {
    return false;
  }
  return index_in_section >= policy.stable_head;
}

struct SidebarState {
  bool pointer_inside = false;
  bool dragging = false;
  bool keyboard_focus = false;
  bool panel_open = false;  // Library / Later / Rewind.

  bool busy() const {
    return pointer_inside || dragging || keyboard_focus || panel_open;
  }
};

enum class MoveDecision { kStay, kMoveNow, kDefer };

// A row under the pointer (or anything while the sidebar is busy) never moves
// now; the touch is queued instead.
inline MoveDecision DecideMove(int index_in_section,
                               const RecentPolicy& policy,
                               const SidebarState& sidebar) {
  if (!ShouldMoveToFront(index_in_section, policy)) {
    return MoveDecision::kStay;
  }
  return sidebar.busy() ? MoveDecision::kDefer : MoveDecision::kMoveNow;
}

// Queued touches (oldest first) with repeats collapsed to the last touch of
// each page, still oldest first. The caller re-checks ShouldMoveToFront with
// the page's index at apply time.
inline std::vector<std::string> DedupePending(
    const std::vector<std::string>& pending) {
  std::vector<std::string> out;
  std::set<std::string> seen;
  for (auto it = pending.rbegin(); it != pending.rend(); ++it) {
    if (seen.insert(*it).second) {
      out.push_back(*it);
    }
  }
  std::reverse(out.begin(), out.end());
  return out;
}

// ---- Checkpoints (8) -------------------------------------------------------

struct CheckpointMeta {
  std::string id;
  int64_t at = 0;
  int reason = 0;
  bool keep = false;
};
struct RetentionPolicy {
  base::TimeDelta all_for = base::Hours(24);
  base::TimeDelta hourly_for = base::Days(7);
  base::TimeDelta daily_for = base::Days(30);
};

// The ids to delete: everything younger than all_for stays; up to hourly_for
// one (the newest) per hour; up to daily_for one (the newest) per day; older
// ones go. keep == true is never dropped and does not count for a bucket.
inline std::vector<std::string> CheckpointsToDrop(
    std::vector<CheckpointMeta> metas,
    int64_t now,
    const RetentionPolicy& policy) {
  auto floor_div = [](int64_t value, int64_t unit) {
    int64_t q = value / unit;
    if (value % unit != 0 && (value < 0) != (unit < 0)) {
      --q;
    }
    return q;
  };
  const int64_t hour = base::Hours(1).InMicroseconds();
  const int64_t day = base::Days(1).InMicroseconds();
  std::vector<bool> drop(metas.size(), false);
  // (zone, bucket) -> index of the newest checkpoint so far.
  std::map<std::pair<int, int64_t>, size_t> best;
  for (size_t i = 0; i < metas.size(); ++i) {
    const CheckpointMeta& meta = metas[i];
    if (meta.keep) {
      continue;
    }
    const int64_t age = now - meta.at;
    if (age <= policy.all_for.InMicroseconds()) {
      continue;
    }
    std::pair<int, int64_t> bucket;
    if (age <= policy.hourly_for.InMicroseconds()) {
      bucket = {1, floor_div(meta.at, hour)};
    } else if (age <= policy.daily_for.InMicroseconds()) {
      bucket = {2, floor_div(meta.at, day)};
    } else {
      drop[i] = true;
      continue;
    }
    auto [it, inserted] = best.emplace(bucket, i);
    if (inserted) {
      continue;
    }
    size_t& winner = it->second;
    if (metas[i].at >= metas[winner].at) {
      drop[winner] = true;
      winner = i;
    } else {
      drop[i] = true;
    }
  }
  std::vector<std::string> ids;
  for (size_t i = 0; i < metas.size(); ++i) {
    if (drop[i]) {
      ids.push_back(metas[i].id);
    }
  }
  return ids;
}

// Containers a checkpoint records: Favorites are Chromium's per-window pinned
// tabs (8.2) and the Archive has its own retention, so neither is included.
inline bool IsCheckpointed(Container container) {
  return container == Container::kPinned || container == Container::kActivity ||
         container == Container::kRecent || container == Container::kLater;
}

using NoteHasher = std::function<std::string(const std::string&)>;

// The checkpoint body (8.2) as deterministic JSON (keys sorted, lists in a
// fixed order). Empty if the Space does not exist. Notes are stored as
// "note_hash" when `hash_note` is given (the caller owns SHA-256 and the blob
// store); without it a non-empty note is written inline as "note".
inline std::string CheckpointBody(const Model& model,
                                  std::string_view space_id,
                                  const NoteHasher& hash_note = nullptr) {
  auto space_it = model.spaces.find(std::string(space_id));
  if (space_it == model.spaces.end()) {
    return std::string();
  }
  const Space& space = space_it->second;
  base::DictValue root;
  root.Set("v", 1);
  base::DictValue space_value;
  space_value.Set("id", space.id);
  space_value.Set("name", space.name);
  space_value.Set("icon", space.icon);
  space_value.Set("light", space.light);
  root.Set("space", std::move(space_value));

  std::vector<const Page*> pages;
  for (const auto& [id, page] : model.pages) {
    if (page.space_id == space.id && IsCheckpointed(page.container)) {
      pages.push_back(&page);
    }
  }
  std::sort(pages.begin(), pages.end(), [](const Page* a, const Page* b) {
    return std::make_tuple(static_cast<int>(a->container), a->activity_id,
                           a->path_id, a->pos, a->id) <
           std::make_tuple(static_cast<int>(b->container), b->activity_id,
                           b->path_id, b->pos, b->id);
  });
  base::ListValue page_list;
  for (const Page* page : pages) {
    base::DictValue entry;
    entry.Set("id", page->id);
    entry.Set("container", static_cast<int>(page->container));
    entry.Set("activity", page->activity_id);
    entry.Set("path", page->path_id);
    entry.Set("kept", page->kept);
    entry.Set("folder", page->folder);
    entry.Set("pos", page->pos);
    entry.Set("url", page->url);
    entry.Set("title", page->title);
    entry.Set("name", page->custom_name);
    entry.Set("nav", page->nav_hash);
    entry.Set("live", page->was_live);
    page_list.Append(std::move(entry));
  }
  root.Set("pages", std::move(page_list));

  std::vector<const Activity*> activities;
  for (const auto& [id, activity] : model.activities) {
    if (activity.space_id == space.id) {
      activities.push_back(&activity);
    }
  }
  std::sort(activities.begin(), activities.end(),
            [](const Activity* a, const Activity* b) {
              return std::make_pair(a->pos, a->id) <
                     std::make_pair(b->pos, b->id);
            });
  base::ListValue activity_list;
  for (const Activity* activity : activities) {
    base::DictValue entry;
    entry.Set("id", activity->id);
    entry.Set("title", activity->title);
    entry.Set("icon", activity->icon);
    entry.Set("status", activity->done ? 1 : 0);
    entry.Set("current_path", activity->current_path_id);
    if (activity->note.empty()) {
      entry.Set("note_hash", "");
    } else if (hash_note) {
      entry.Set("note_hash", hash_note(activity->note));
    } else {
      entry.Set("note_hash", "");
      entry.Set("note", activity->note);
    }
    std::vector<const Path*> paths;
    for (const auto& [id, path] : model.paths) {
      if (path.activity_id == activity->id) {
        paths.push_back(&path);
      }
    }
    std::sort(paths.begin(), paths.end(), [](const Path* a, const Path* b) {
      return std::make_pair(a->pos, a->id) < std::make_pair(b->pos, b->id);
    });
    base::ListValue path_list;
    for (const Path* path : paths) {
      base::DictValue path_value;
      path_value.Set("id", path->id);
      path_value.Set("parent", path->parent_id.empty()
                                   ? base::Value()
                                   : base::Value(path->parent_id));
      path_value.Set("title", path->title);
      path_value.Set("status", path->closed ? 1 : 0);
      path_list.Append(std::move(path_value));
    }
    entry.Set("paths", std::move(path_list));
    base::ListValue scene_list;
    for (const auto& [key, scene] : model.scenes) {  // Sorted by (activity, path).
      if (key.first != activity->id) {
        continue;
      }
      base::DictValue scene_value;
      scene_value.Set("path", key.second);
      scene_value.Set("layout", static_cast<int>(scene.layout));
      scene_value.Set("ratio", scene.ratio);
      scene_value.Set("start", scene.start_page_id);
      scene_value.Set("end", scene.end_page_id);
      scene_value.Set("focused", scene.focused);
      scene_list.Append(std::move(scene_value));
    }
    entry.Set("scenes", std::move(scene_list));
    activity_list.Append(std::move(entry));
  }
  root.Set("activities", std::move(activity_list));

  base::ListValue open;
  for (const std::string& id : space.open_activities) {
    open.Append(id);
  }
  root.Set("open_activities", std::move(open));
  root.Set("selected_page", space.selected_page_id);
  return base::WriteJson(root).value_or(std::string());
}

struct CheckpointDiff {
  // Page ids, sorted. gone: in the checkpoint, not in the Space now (Rewind
  // would bring them back). added: in the Space now, not in the checkpoint
  // (Rewind would put them away). moved: in both, in a different place
  // (container, Activity, path, kept or folder; a change of pos alone is not
  // a move).
  std::vector<std::string> gone, added, moved;
};

inline CheckpointDiff Diff(const base::DictValue& then,
                           const Model& now,
                           std::string_view space_id) {
  using Where = std::tuple<int, std::string, std::string, bool, std::string>;
  std::map<std::string, Where> before, after;
  if (const base::ListValue* list = then.FindList("pages")) {
    for (const base::Value& item : *list) {
      const base::DictValue* dict = item.GetIfDict();
      if (!dict) {
        continue;
      }
      const std::string* id = dict->FindString("id");
      const std::string* activity = dict->FindString("activity");
      const std::string* path = dict->FindString("path");
      const std::string* folder = dict->FindString("folder");
      if (!id || !activity || !path || !folder) {
        continue;
      }
      before[*id] = {dict->FindInt("container").value_or(0), *activity, *path,
                     dict->FindBool("kept").value_or(false), *folder};
    }
  }
  for (const auto& [id, page] : now.pages) {
    if (page.space_id == space_id && IsCheckpointed(page.container)) {
      after[id] = {static_cast<int>(page.container), page.activity_id,
                   page.path_id, page.kept, page.folder};
    }
  }
  CheckpointDiff diff;
  for (const auto& [id, where] : before) {
    auto it = after.find(id);
    if (it == after.end()) {
      diff.gone.push_back(id);
    } else if (it->second != where) {
      diff.moved.push_back(id);
    }
  }
  for (const auto& [id, where] : after) {
    if (!before.contains(id)) {
      diff.added.push_back(id);
    }
  }
  return diff;
}

// ---- Migration from Ramosus Spaces.json v1 (4.6) -----------------------------

struct SavedNavigation {
  std::string url, title;
};
struct MigratedPage {
  Page page;
  // The single navigation entry to store as a blob; the caller sets
  // page.nav_hash from it.
  SavedNavigation navigation;
};

// A hidden Space's saved tab becomes a page: a folder chain -> Pinned, none
// -> Recent. nav_hash is left for the caller (it owns the blob store).
inline MigratedPage PageFromSavedTab(const spaces::SavedTab& tab,
                                     std::string_view space_id,
                                     std::string_view page_id,
                                     int pos,
                                     int64_t now) {
  MigratedPage out;
  Page& page = out.page;
  page.id = std::string(page_id);
  page.space_id = std::string(space_id);
  page.container = tab.folder.empty() ? Container::kRecent : Container::kPinned;
  page.folder = tab.folder;
  page.pos = pos;
  page.url = tab.url;
  page.title = tab.title;
  page.custom_name = tab.custom_name;
  page.created = page.updated = page.last_active = now;
  out.navigation = {tab.url, tab.title};
  return out;
}

struct Migration {
  Model model;
  std::map<std::string, SavedNavigation> navigations;  // By page id.
};

// All Spaces become Space records in order; the tabs of every Space except the
// active one become pages (the active Space's live tabs are bound at startup).
inline Migration MigrateSpaces(const spaces::Store& store,
                               int64_t now,
                               const std::function<std::string()>& new_page_id) {
  Migration out;
  int index = 0;
  for (const spaces::Space& old_space : store.spaces) {
    Space space;
    space.id = old_space.id;
    space.name = old_space.name;
    space.icon = old_space.icon;
    space.light = old_space.light;
    space.pos = index++;
    std::map<Container, int> next_pos;
    const bool hidden = old_space.id != store.active;
    if (hidden) {
      for (size_t i = 0; i < old_space.tabs.size(); ++i) {
        const spaces::SavedTab& tab = old_space.tabs[i];
        const Container container =
            tab.folder.empty() ? Container::kRecent : Container::kPinned;
        MigratedPage migrated = PageFromSavedTab(
            tab, old_space.id, new_page_id(), next_pos[container]++, now);
        if (old_space.selected == static_cast<int>(i)) {
          space.selected_page_id = migrated.page.id;
        }
        out.navigations[migrated.page.id] = migrated.navigation;
        out.model.pages[migrated.page.id] = std::move(migrated.page);
      }
    }
    out.model.spaces[space.id] = std::move(space);
  }
  return out;
}

// ---- Paths (9.1) ---------------------------------------------------------

// The Activity's Main path (the one without a parent).
inline std::string MainPathOf(const Model& model, const std::string& activity) {
  for (const auto& [id, path] : model.paths) {
    if (path.activity_id == activity && path.parent_id.empty()) {
      return id;
    }
  }
  return std::string();
}

// Open paths of an Activity, Main first, then in the order they were made.
inline std::vector<Path> OpenPathsOf(const Model& model,
                                     const std::string& activity) {
  std::vector<Path> open;
  for (const auto& [id, path] : model.paths) {
    if (path.activity_id == activity && !path.closed) {
      open.push_back(path);
    }
  }
  std::ranges::sort(open, [](const Path& a, const Path& b) {
    if (a.parent_id.empty() != b.parent_id.empty()) {
      return a.parent_id.empty();
    }
    return a.pos < b.pos;
  });
  return open;
}

// A copy of `page` (new id, same navigation) as the last page of `path`,
// as a record for RestoreRecords. Explore starts a path with one; Keep in
// Main brings one back.
inline Page CopyIntoPath(const Model& model,
                         const Page& page,
                         const std::string& new_id,
                         const std::string& path_id,
                         bool kept,
                         int64_t now) {
  Page copy = page;
  copy.id = new_id;
  copy.container = Container::kActivity;
  copy.path_id = path_id;
  copy.kept = kept;
  copy.opener_id = page.id;
  copy.was_live = false;
  copy.prior_container.reset();
  copy.prior_activity_id.clear();
  copy.archived.reset();
  copy.use_days = 0;
  copy.last_use_day = 0;
  copy.created = copy.updated = copy.last_active = now;
  int pos = 0;
  for (const auto& [id, other] : model.pages) {
    pos += other.container == Container::kActivity &&
           other.activity_id == page.activity_id && other.path_id == path_id;
  }
  copy.pos = pos;
  return copy;
}

// Keep in Main (9.1): the page copied into Main as Kept, unless Main already
// has a page at that URL (then nullopt).
inline std::optional<Page> KeepInMainCopy(const Model& model,
                                          const std::string& page_id,
                                          const std::string& new_id,
                                          int64_t now) {
  auto it = model.pages.find(page_id);
  if (it == model.pages.end() || it->second.container != Container::kActivity) {
    return std::nullopt;
  }
  const std::string main = MainPathOf(model, it->second.activity_id);
  if (main.empty() || it->second.path_id == main) {
    return std::nullopt;
  }
  for (const auto& [id, other] : model.pages) {
    if (other.container == Container::kActivity && other.path_id == main &&
        other.url == it->second.url) {
      return std::nullopt;
    }
  }
  return CopyIntoPath(model, it->second, new_id, main, /*kept=*/true, now);
}

}  // namespace mori::workspace

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_CORE_H_

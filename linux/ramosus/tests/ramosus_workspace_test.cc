#include "chrome/browser/ui/views/ramosus/ramosus_workspace_core.h"

#include <iostream>
#include <string>

#include "base/check.h"
#include "base/strings/string_number_conversions.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"

namespace {
using namespace mori::workspace;

constexpr int64_t kNow = 1000000;

bool HasError(const std::vector<std::string>& errors, std::string_view tag) {
  for (const std::string& e : errors) {
    if (e.find(tag) != std::string::npos) {
      return true;
    }
  }
  return false;
}

Model BaseModel() {
  Model model;
  for (std::string id : {"s1", "s2"}) {
    Space space;
    space.id = id;
    space.name = id;
    model.spaces[id] = space;
  }
  return model;
}

ApplyResult MustApply(Model& model, const Op& op, int64_t now = kNow) {
  ApplyResult result = Apply(model, op, now);
  CHECK(result.ok) << result.error;
  CHECK(Validate(model).empty()) << Validate(model).front();
  return result;
}

// Applies `op` and checks that the inverse restores the model exactly (and
// that the inverse's inverse brings the change back).
ApplyResult RoundTrip(Model& model, const Op& op, int64_t now = kNow) {
  const Model before = model;
  ApplyResult result = MustApply(model, op, now);
  const Model after = model;
  CHECK(!result.inverse.empty());
  ApplyResult undo = MustApply(model, result.inverse[0], now + 1);
  CHECK(model == before);
  MustApply(model, undo.inverse[0], now + 2);
  CHECK(model == after);
  model = after;
  return result;
}

void ExpectRejected(Model& model, const Op& op) {
  const Model before = model;
  ApplyResult result = Apply(model, op, kNow);
  CHECK(!result.ok);
  CHECK(!result.error.empty());
  CHECK(result.inverse.empty());
  CHECK(result.changes.empty());
  CHECK(!result.destructive);
  CHECK(model == before);
}

// Adds a page directly at the end of its group (position and fields as given).
Page& AddPage(Model& model, std::string id, Container container,
              std::string space = "s1", std::string activity = "",
              std::string path = "") {
  Page page;
  page.id = id;
  page.space_id = container == Container::kFavorite ? "" : space;
  page.container = container;
  page.activity_id = activity;
  page.path_id = path;
  page.url = "https://" + id + ".test/";
  page.title = id;
  if (container == Container::kLater || container == Container::kArchive) {
    page.nav_hash = "h-" + id;
  }
  int pos = 0;
  for (const auto& [other_id, other] : model.pages) {
    if (other.space_id == page.space_id && other.container == container &&
        other.activity_id == activity && other.path_id == path) {
      ++pos;
    }
  }
  page.pos = pos;
  return model.pages[id] = page;
}

Model WithActivity() {
  Model model = BaseModel();
  CreateActivity create;
  create.id = "a1";
  create.space = "s1";
  create.title = "Research";
  MustApply(model, create);
  return model;
}

std::vector<std::string> Order(const Model& model, Container container,
                               std::string space = "s1",
                               std::string activity = "",
                               std::string path = "") {
  std::vector<std::pair<int, std::string>> found;
  for (const auto& [id, page] : model.pages) {
    if (page.space_id == space && page.container == container &&
        page.activity_id == activity && page.path_id == path) {
      found.emplace_back(page.pos, id);
    }
  }
  std::sort(found.begin(), found.end());
  std::vector<std::string> out;
  for (auto& f : found) {
    out.push_back(f.second);
  }
  return out;
}

using Ids = std::vector<std::string>;

template <typename A, typename B>
bool Same(const A& a, const B& b) {
  return a == b;
}
#define CHECK_VEQ(a, b) CHECK(Same(a, b))

void CreateActivityOp() {
  Model model = BaseModel();
  CreateActivity create;
  create.id = "a1";
  create.space = "s1";
  create.title = "  Research ";
  create.icon = "layers";
  ApplyResult result = RoundTrip(model, create);
  CHECK(!result.destructive);
  CHECK(result.changes.activities.contains("a1"));
  CHECK(result.changes.paths.contains("a1.main"));
  CHECK_EQ(model.activities["a1"].title, "Research");
  CHECK_EQ(model.activities["a1"].current_path_id, "a1.main");
  const Path& main = model.paths["a1.main"];
  CHECK_EQ(main.title, "Main");
  CHECK(main.parent_id.empty());
  CHECK_EQ(main.activity_id, "a1");

  // Position among the Space's Activities, kept contiguous.
  create.id = "a2";
  create.pos = 0;
  RoundTrip(model, create);
  CHECK_EQ(model.activities["a2"].pos, 0);
  CHECK_EQ(model.activities["a1"].pos, 1);

  // Failures.
  CreateActivity bad = create;
  bad.id = "a1";
  ExpectRejected(model, bad);  // Duplicate.
  bad = create;
  bad.id = "";
  ExpectRejected(model, bad);
  bad = create;
  bad.id = "x";
  bad.space = "nope";
  ExpectRejected(model, bad);
  bad = create;
  bad.id = "x";
  bad.title = "   ";
  ExpectRejected(model, bad);
  bad = create;
  bad.id = "x";
  bad.path_id = "a1.main";
  ExpectRejected(model, bad);
}

void UpdateActivityOp() {
  Model model = WithActivity();
  UpdateActivity update;
  update.id = "a1";
  update.title = "Mac";
  update.icon = "laptop";
  update.note = "remember";
  update.collapsed = true;
  update.status = 1;
  ApplyResult result = RoundTrip(model, update, 5000);
  const Activity& a = model.activities["a1"];
  CHECK_EQ(a.title, "Mac");
  CHECK_EQ(a.icon, "laptop");
  CHECK_EQ(a.note, "remember");
  CHECK(a.collapsed);
  CHECK(a.done);
  CHECK_EQ(*a.done_at, 5000);
  CHECK_EQ(a.updated, 5000);
  CHECK(result.changes.activities.contains("a1"));
  UpdateActivity reopen;
  reopen.id = "a1";
  reopen.status = 0;
  RoundTrip(model, reopen);
  CHECK(!model.activities["a1"].done);
  CHECK(!model.activities["a1"].done_at);

  UpdateActivity bad;
  bad.id = "nope";
  ExpectRejected(model, bad);
  bad.id = "a1";
  bad.title = " ";
  ExpectRejected(model, bad);
  bad.title.reset();
  bad.note = std::string(kMaxNoteBytes + 1, 'x');
  ExpectRejected(model, bad);
  bad.note.reset();
  bad.status = 2;
  ExpectRejected(model, bad);
}

void DeleteActivityOp() {
  Model model = WithActivity();
  AddPage(model, "p1", Container::kActivity, "s1", "a1", "a1.main").nav_hash = "h1";
  AddPage(model, "p2", Container::kActivity, "s1", "a1", "a1.main").nav_hash = "h2";
  AddPage(model, "p3", Container::kRecent);
  model.spaces["s1"].open_activities = {"a1"};
  Scene scene;
  scene.layout = Layout::kSideBySide;
  scene.start_page_id = "p1";
  scene.end_page_id = "p2";
  SetScene set{"a1", "a1.main", scene};
  MustApply(model, set);
  CHECK(Validate(model).empty());

  ApplyResult result = RoundTrip(model, DeleteActivity{"a1"});
  CHECK(result.destructive);
  CHECK(result.changes.paths.contains("a1.main"));
  CHECK(result.changes.activities.contains("a1"));
  CHECK(result.changes.pages.contains("p1"));
  CHECK(!result.changes.pages.contains("p3"));
  CHECK(!model.activities.contains("a1"));
  CHECK(model.paths.empty());
  CHECK(model.scenes.empty());
  CHECK(model.spaces["s1"].open_activities.empty());
  const Page& p1 = model.pages["p1"];
  CHECK(p1.container == Container::kArchive);
  CHECK(*p1.prior_container == Container::kActivity);
  CHECK_EQ(p1.prior_activity_id, "a1");
  CHECK(p1.activity_id.empty() && p1.path_id.empty());
  CHECK(p1.archived.has_value());
  CHECK_VEQ(Order(model, Container::kArchive), (Ids{"p1", "p2"}));

  ExpectRejected(model, DeleteActivity{"a1"});
  // A page that was never saved cannot be archived.
  Model unsaved = WithActivity();
  AddPage(unsaved, "q", Container::kActivity, "s1", "a1", "a1.main");
  ExpectRejected(unsaved, DeleteActivity{"a1"});
}

void MovePageOp() {
  Model model = WithActivity();
  for (std::string id : {"r1", "r2", "r3", "r4"}) {
    AddPage(model, id, Container::kRecent);
  }
  AddPage(model, "l1", Container::kLater);
  // Within a group: to the front; positions stay contiguous.
  MovePage move;
  move.page = "r4";
  move.container = Container::kRecent;
  move.pos = 0;
  RoundTrip(model, move);
  CHECK_VEQ(Order(model, Container::kRecent), (Ids{"r4", "r1", "r2", "r3"}));
  // Into an Activity (default path), as Kept, at the end.
  move = {};
  move.page = "r1";
  move.container = Container::kActivity;
  move.activity = "a1";
  move.kept = true;
  ApplyResult result = RoundTrip(model, move);
  CHECK(!result.destructive);
  const Page& moved = model.pages["r1"];
  CHECK_EQ(moved.path_id, "a1.main");
  CHECK(moved.kept);
  CHECK_EQ(moved.space_id, "s1");
  CHECK_VEQ(Order(model, Container::kRecent), (Ids{"r4", "r2", "r3"}));
  // To another Space's Pinned with a folder.
  move = {};
  move.page = "r2";
  move.container = Container::kPinned;
  move.space = "s2";
  move.folder = "f";
  RoundTrip(model, move);
  CHECK_EQ(model.pages["r2"].space_id, "s2");
  CHECK_EQ(model.pages["r2"].folder, "f");
  // To Later (has nav_hash after SavePage) and to Favorites.
  MustApply(model, SavePage{"r3", "h3"});
  move = {};
  move.page = "r3";
  move.container = Container::kLater;
  RoundTrip(model, move);
  move = {};
  move.page = "r4";
  move.container = Container::kFavorite;
  RoundTrip(model, move);
  CHECK(model.pages["r4"].space_id.empty());

  // Failures.
  MovePage bad;
  bad.page = "nope";
  ExpectRejected(model, bad);
  bad = {};
  bad.page = "l1";
  bad.container = Container::kActivity;
  bad.activity = "nope";
  ExpectRejected(model, bad);
  bad.activity = "a1";
  bad.path = "nope";
  ExpectRejected(model, bad);
  bad = {};
  bad.page = "l1";
  bad.container = Container::kArchive;
  ExpectRejected(model, bad);
  bad = {};
  bad.page = "l1";
  bad.container = Container::kRecent;
  bad.activity = "a1";  // Activity given outside an Activity.
  ExpectRejected(model, bad);
  bad = {};
  bad.page = "l1";
  bad.container = Container::kRecent;
  bad.kept = true;
  ExpectRejected(model, bad);
}

void MovePageNeedsHashForLater() {
  Model model = BaseModel();
  AddPage(model, "r1", Container::kRecent);
  MovePage move;
  move.page = "r1";
  move.container = Container::kLater;
  ExpectRejected(model, move);  // No nav_hash.
  move.container = Container::kRecent;
  move.space = "nope";
  ExpectRejected(model, move);
}

void SaveArchiveRestorePurge() {
  Model model = WithActivity();
  AddPage(model, "r1", Container::kRecent);
  AddPage(model, "r2", Container::kRecent);
  AddPage(model, "r3", Container::kRecent);
  AddPage(model, "k1", Container::kActivity, "s1", "a1", "a1.main").kept = true;

  // SavePage: tab -> Saved.
  ApplyResult saved = RoundTrip(model, SavePage{"k1", "hk", true});
  CHECK(!saved.destructive);
  CHECK_EQ(model.pages["k1"].nav_hash, "hk");
  CHECK(model.pages["k1"].was_live);
  ExpectRejected(model, SavePage{"k1", ""});
  ExpectRejected(model, SavePage{"nope", "x"});

  // Archive needs hashes.
  ExpectRejected(model, ArchivePages{{"r1"}});
  ExpectRejected(model, ArchivePages{{}});
  for (std::string id : {"r1", "r2", "r3"}) {
    MustApply(model, SavePage{id, "h" + id});
  }
  ExpectRejected(model, ArchivePages{{"r1", "r1"}});
  ExpectRejected(model, ArchivePages{{"r1", "nope"}});

  ApplyResult one = RoundTrip(model, ArchivePages{{"r1"}});
  CHECK(!one.destructive);
  const Page& archived = model.pages["r1"];
  CHECK(archived.container == Container::kArchive);
  CHECK(*archived.prior_container == Container::kRecent);
  CHECK_EQ(*archived.archived, kNow);
  CHECK_VEQ(Order(model, Container::kRecent), (Ids{"r2", "r3"}));
  ExpectRejected(model, ArchivePages{{"r1"}});  // Already archived.

  // Three or more pages: destructive. Archive keeps its order.
  Model scratch = model;
  ApplyResult three = RoundTrip(scratch, ArchivePages{{"r3", "r2", "k1"}});
  CHECK(three.destructive);

  // Restore from the archive to a place, with a position.
  MustApply(model, ArchivePages{{"r3"}});
  MustApply(model, ArchivePages{{"r2"}});
  CHECK_VEQ(Order(model, Container::kArchive), (Ids{"r1", "r3", "r2"}));
  RestorePage restore;
  restore.page = "r2";
  restore.container = Container::kRecent;
  restore.pos = 0;
  ApplyResult restored = RoundTrip(model, restore);
  CHECK(!restored.destructive);
  CHECK(model.pages["r2"].container == Container::kRecent);
  CHECK(!model.pages["r2"].archived);
  CHECK(!model.pages["r2"].prior_container);
  CHECK_VEQ(Order(model, Container::kArchive), (Ids{"r1", "r3"}));
  // Back into the Activity as Loose.
  restore = {};
  restore.page = "r3";
  restore.container = Container::kActivity;
  restore.activity = "a1";
  RoundTrip(model, restore);
  CHECK(!model.pages["r3"].kept);
  // Restore of a page that is not archived/later is refused.
  restore.page = "r2";
  ExpectRejected(model, restore);
  restore.page = "r1";
  restore.container = Container::kArchive;
  ExpectRejected(model, restore);

  // Purge: only the archive, always destructive.
  ExpectRejected(model, PurgePages{{"r2"}});
  ExpectRejected(model, PurgePages{{}});
  ExpectRejected(model, PurgePages{{"r1", "r1"}});
  ApplyResult purge = RoundTrip(model, PurgePages{{"r1"}});
  CHECK(purge.destructive);
  CHECK(!model.pages.contains("r1"));
  CHECK(purge.changes.pages.contains("r1"));
}

void FavoriteArchiveNeedsSpaceOnRestore() {
  Model model = BaseModel();
  AddPage(model, "f1", Container::kFavorite).nav_hash = "hf";
  MustApply(model, ArchivePages{{"f1"}});
  RestorePage restore;
  restore.page = "f1";
  restore.container = Container::kRecent;
  ExpectRejected(model, restore);  // No Space known.
  restore.space = "s2";
  RoundTrip(model, restore);
  CHECK_EQ(model.pages["f1"].space_id, "s2");
}

void FolderSurvivesArchive() {
  Model model = BaseModel();
  AddPage(model, "n1", Container::kPinned).folder = "docs";
  MustApply(model, SavePage{"n1", "hn"});
  MustApply(model, ArchivePages{{"n1"}});
  RestorePage restore;
  restore.page = "n1";
  restore.container = Container::kPinned;
  MustApply(model, restore);
  CHECK_EQ(model.pages["n1"].folder, "docs");
}

void SetSceneOp() {
  Model model = WithActivity();
  AddPage(model, "p1", Container::kActivity, "s1", "a1", "a1.main");
  AddPage(model, "p2", Container::kActivity, "s1", "a1", "a1.main");
  Scene scene;
  scene.layout = Layout::kSideBySide;
  scene.ratio = 0.4;
  scene.start_page_id = "p1";
  scene.end_page_id = "p2";
  scene.focused = 1;
  ApplyResult result = RoundTrip(model, SetScene{"a1", "a1.main", scene});
  CHECK(result.changes.activities.contains("a1"));
  CHECK(!result.destructive);
  CHECK(model.scenes.at({"a1", "a1.main"}) == scene);
  // Replacing it is also reversible.
  Scene single;
  RoundTrip(model, SetScene{"a1", "a1.main", single});

  ExpectRejected(model, SetScene{"nope", "a1.main", scene});
  ExpectRejected(model, SetScene{"a1", "nope", scene});
  Scene bad = scene;
  bad.ratio = 1.0;
  ExpectRejected(model, SetScene{"a1", "a1.main", bad});
  bad = scene;
  bad.ratio = 0;
  ExpectRejected(model, SetScene{"a1", "a1.main", bad});
  bad = scene;
  bad.focused = 2;
  ExpectRejected(model, SetScene{"a1", "a1.main", bad});
  bad = scene;
  bad.end_page_id = "p1";  // Same page twice.
  ExpectRejected(model, SetScene{"a1", "a1.main", bad});
  bad = scene;
  bad.end_page_id = "nope";
  ExpectRejected(model, SetScene{"a1", "a1.main", bad});
}

void RestoreRecordsIsChecked() {
  Model model = WithActivity();
  RestoreRecords bad;
  Path orphan;
  orphan.id = "x";
  orphan.activity_id = "ghost";
  bad.paths.push_back(orphan);
  ExpectRejected(model, bad);  // Would break the model: rolled back.
}

void IntegrityRulesReject() {
  // Rule 1.
  Model model = WithActivity();
  AddPage(model, "p", Container::kRecent);
  CHECK(Validate(model).empty());
  model.pages["p"].activity_id = "a1";
  CHECK(HasError(Validate(model), "rule1"));
  model.pages["p"].activity_id.clear();
  model.pages["p"].container = Container::kActivity;
  CHECK(HasError(Validate(model), "rule1"));
  model.pages["p"].activity_id = "a1";
  model.pages["p"].path_id = "a1.main";
  CHECK(Validate(model).empty());
  model.pages["p"].path_id = "";
  CHECK(HasError(Validate(model), "rule1"));

  // Rule 2: Later and Archive need a nav_hash.
  model = BaseModel();
  AddPage(model, "l", Container::kLater);
  CHECK(Validate(model).empty());
  model.pages["l"].nav_hash.clear();
  CHECK(HasError(Validate(model), "rule2"));
  model.pages["l"].container = Container::kArchive;
  CHECK(HasError(Validate(model), "rule2"));

  // Rule 3: pos contiguous from 0 per group.
  model = BaseModel();
  AddPage(model, "a", Container::kRecent);
  AddPage(model, "b", Container::kRecent);
  AddPage(model, "c", Container::kPinned);  // Another group, pos 0.
  CHECK(Validate(model).empty());
  model.pages["b"].pos = 2;  // Gap.
  CHECK(HasError(Validate(model), "rule3"));
  model.pages["b"].pos = 0;  // Duplicate.
  CHECK(HasError(Validate(model), "rule3"));
  model.pages["b"].pos = 1;
  model.pages["a"].pos = 1;
  model.pages["b"].pos = 2;
  CHECK(HasError(Validate(model), "rule3"));  // Starts at 1.

  // Rule 5: exactly one Main (no parent).
  model = WithActivity();
  CHECK(Validate(model).empty());
  model.paths["a1.main"].parent_id = "other";
  CHECK(HasError(Validate(model), "rule5"));
  model.paths["a1.main"].parent_id.clear();
  Path second;
  second.id = "second";
  second.activity_id = "a1";
  second.title = "Another";
  model.paths["second"] = second;
  CHECK(HasError(Validate(model), "rule5"));  // Two Mains.
  model.paths["second"].parent_id = "a1.main";
  CHECK(Validate(model).empty());
  model.paths.erase("a1.main");
  CHECK(HasError(Validate(model), "rule5"));

  // References.
  model = WithActivity();
  AddPage(model, "p", Container::kRecent, "ghost");
  CHECK(HasError(Validate(model), "ref"));
  model = WithActivity();
  AddPage(model, "p", Container::kActivity, "s1", "a1", "nope");
  CHECK(HasError(Validate(model), "ref"));
}

void Lifecycle() {
  Page page;
  page.container = Container::kRecent;
  CHECK(StateOf(page, {true, true, false}) == PageState::kVisible);
  CHECK(StateOf(page, {true, false, false}) == PageState::kLive);
  CHECK(StateOf(page, {true, false, true}) == PageState::kSuspended);
  CHECK(StateOf(page, {false, false, false}) == PageState::kSaved);
  page.container = Container::kLater;
  CHECK(StateOf(page, {false, false, false}) == PageState::kSaved);
  page.container = Container::kArchive;
  CHECK(StateOf(page, {false, false, false}) == PageState::kArchived);

  // Cmd+W.
  Page recent;
  recent.container = Container::kRecent;
  CHECK(CloseActionFor(recent) == CloseAction::kArchive);
  Page loose;
  loose.container = Container::kActivity;
  CHECK(CloseActionFor(loose) == CloseAction::kArchive);
  Page kept = loose;
  kept.kept = true;
  CHECK(CloseActionFor(kept) == CloseAction::kSuspend);
  CHECK(CloseActionFor(kept, true) == CloseAction::kKeepOpen);
  Page fav;
  fav.container = Container::kFavorite;
  CHECK(CloseActionFor(fav) == CloseAction::kSuspend);
  Page pinned;
  pinned.container = Container::kPinned;
  CHECK(CloseActionFor(pinned, true) == CloseAction::kKeepOpen);

  // Transitions through the model: new tab -> Recent -> pause (Saved) ->
  // Later -> Archive -> restore -> purge.
  Model model = WithActivity();
  AddPage(model, "t", Container::kActivity, "s1", "a1", "a1.main");
  MustApply(model, SavePage{"t", "ht", true});  // Pause: Saved, was_live.
  CHECK(model.pages["t"].was_live);
  CHECK(StateOf(model.pages["t"], {false, false, false}) == PageState::kSaved);
  MovePage later;
  later.page = "t";
  later.container = Container::kLater;
  MustApply(model, later);
  CHECK(model.pages["t"].container == Container::kLater);
  CHECK(model.pages["t"].activity_id.empty());
  MustApply(model, ArchivePages{{"t"}});
  CHECK(StateOf(model.pages["t"], {}) == PageState::kArchived);
  CHECK(*model.pages["t"].prior_container == Container::kLater);
  RestorePage back;
  back.page = "t";
  back.container = Container::kActivity;
  back.activity = "a1";
  MustApply(model, back);
  CHECK(model.pages["t"].container == Container::kActivity);
  MustApply(model, ArchivePages{{"t"}});
  MustApply(model, PurgePages{{"t"}});
  CHECK(model.pages.empty());
}

Placement At(Container c, std::string activity = "", std::string path = "",
             std::string space = "s1") {
  Placement p;
  p.container = c;
  p.space_id = space;
  p.activity_id = activity;
  p.path_id = path;
  return p;
}

void AssignmentRules() {
  AssignInput in;
  in.current_space_id = "s1";
  // 6 / default.
  in.is_user_new_tab = true;
  CHECK(AssignContainer(in) == At(Container::kRecent));

  // 1: a tagged page keeps its container, over everything else.
  AssignInput tagged = in;
  tagged.has_page_tag = true;
  tagged.tagged = At(Container::kPinned, "", "", "s2");
  tagged.explicit_activity_id = "a1";
  tagged.opener = At(Container::kRecent);
  CHECK(AssignContainer(tagged) == tagged.tagged);

  // 2: the Activity's "+".
  AssignInput plus = in;
  plus.explicit_activity_id = "a1";
  plus.explicit_path_id = "a1.main";
  plus.opener = At(Container::kRecent);
  Placement got = AssignContainer(plus);
  CHECK(got.container == Container::kActivity);
  CHECK_EQ(got.activity_id, "a1");
  CHECK_EQ(got.path_id, "a1.main");
  CHECK(!got.kept);

  // 3: opener / duplicate source inside an Activity: same Activity, Loose.
  AssignInput link = in;
  link.is_user_new_tab = false;
  link.opener = At(Container::kActivity, "a2", "a2.main");
  link.opener->kept = true;
  got = AssignContainer(link);
  CHECK(got.container == Container::kActivity);
  CHECK_EQ(got.activity_id, "a2");
  CHECK_EQ(got.path_id, "a2.main");
  CHECK(!got.kept);

  // 4: Anchors and Recent openers -> Recent.
  for (Container c : {Container::kFavorite, Container::kPinned,
                      Container::kRecent}) {
    AssignInput from = in;
    from.opener = At(c);
    CHECK(AssignContainer(from) == At(Container::kRecent));
  }

  // 5: Peek promotion follows the source page.
  AssignInput peek = in;
  peek.is_user_new_tab = false;
  peek.is_peek_promotion = true;
  peek.peek_source = At(Container::kActivity, "a3", "a3.main");
  got = AssignContainer(peek);
  CHECK(got.container == Container::kActivity && got.activity_id == "a3");
  CHECK(!got.kept);
  peek.peek_source = At(Container::kPinned);
  CHECK(AssignContainer(peek) == At(Container::kRecent));
  peek.peek_source = At(Container::kRecent);
  CHECK(AssignContainer(peek) == At(Container::kRecent));

  // 7: import.
  AssignInput import = in;
  import.is_user_new_tab = false;
  import.is_import = true;
  CHECK(AssignContainer(import) == At(Container::kRecent));
  import.import_has_folder = true;
  CHECK(AssignContainer(import).container == Container::kPinned);

  // 8: drop target.
  AssignInput drop;
  drop.current_space_id = "s1";
  drop.drop_target = At(Container::kActivity, "a1", "a1.main");
  got = AssignContainer(drop);
  CHECK(got.container == Container::kActivity && got.path_id == "a1.main");
  drop.drop_target = At(Container::kLater, "", "", "");
  CHECK(AssignContainer(drop) == At(Container::kLater));  // Space filled in.

  // Order: 6 beats 7 beats 8 (the first rule that applies wins).
  AssignInput mixed = drop;
  mixed.is_import = true;
  CHECK(AssignContainer(mixed) == At(Container::kRecent));

  // Nothing applies: Recent.
  AssignInput none;
  none.current_space_id = "s2";
  CHECK(AssignContainer(none) == At(Container::kRecent, "", "", "s2"));
}

void MoveToFront() {
  RecentPolicy policy;
  CHECK_EQ(policy.stable_head, 3);
  CHECK(!ShouldMoveToFront(0, policy));
  CHECK(!ShouldMoveToFront(1, policy));
  CHECK(!ShouldMoveToFront(2, policy));
  CHECK(ShouldMoveToFront(3, policy));
  CHECK(ShouldMoveToFront(40, policy));
  CHECK(!ShouldMoveToFront(-1, policy));
  RecentPolicy wide{5, false};
  CHECK(!ShouldMoveToFront(4, wide));
  CHECK(ShouldMoveToFront(5, wide));
  RecentPolicy newest{3, true};
  CHECK(!ShouldMoveToFront(3, newest));
  CHECK(!ShouldMoveToFront(99, newest));

  SidebarState calm;
  SidebarState hover;
  hover.pointer_inside = true;
  CHECK(DecideMove(2, policy, calm) == MoveDecision::kStay);
  CHECK(DecideMove(3, policy, calm) == MoveDecision::kMoveNow);
  // The pointer is in the sidebar: nothing moves, the touch is queued.
  CHECK(DecideMove(3, policy, hover) == MoveDecision::kDefer);
  for (int i = 0; i < 4; ++i) {
    SidebarState busy;
    busy.dragging = i == 0;
    busy.keyboard_focus = i == 1;
    busy.panel_open = i == 2;
    busy.pointer_inside = i == 3;
    CHECK(DecideMove(10, policy, busy) == MoveDecision::kDefer);
  }
  CHECK(DecideMove(10, newest, calm) == MoveDecision::kStay);
  CHECK(DecideMove(10, newest, hover) == MoveDecision::kStay);

  // A, B, A queued: apply B then A so A ends in front.
  CHECK_VEQ(DedupePending({"A", "B", "A"}), (Ids{"B", "A"}));
  CHECK_VEQ(DedupePending({}), Ids{});
}

CheckpointMeta Meta(std::string id, int64_t at, bool keep = false) {
  return {id, at, 6, keep};
}

void Retention() {
  const int64_t hour = base::Hours(1).InMicroseconds();
  const int64_t day = base::Days(1).InMicroseconds();
  const int64_t now = 400 * day;  // On a day (and hour) boundary.
  RetentionPolicy policy;
  std::vector<CheckpointMeta> metas = {
      Meta("recent1", now - 10 * 60 * 1000000LL),
      Meta("recent2", now - 23 * hour),
      // Two within one hour, 30 hours old: the newer stays.
      Meta("h-old", now - 30 * hour),
      Meta("h-new", now - 30 * hour + 10 * 60 * 1000000LL),
      // A different hour of the same day: stays.
      Meta("h-other", now - 33 * hour),
      // Two within one day, 10 days old: the newer stays.
      Meta("d-old", now - 10 * day),
      Meta("d-new", now - 10 * day + 5 * hour),
      // Too old, but kept by the user.
      Meta("ancient-keep", now - 100 * day, true),
      Meta("ancient", now - 100 * day),
      Meta("edge-30d", now - 30 * day),
      Meta("just-over-30d", now - 30 * day - 1),
      // keep does not shelter its bucket mates.
      Meta("k-in-bucket", now - 20 * day + 1, true),
      Meta("k-mate", now - 20 * day + 2),
      Meta("k-mate-older", now - 20 * day),
  };
  const std::vector<std::string> drop = CheckpointsToDrop(metas, now, policy);
  CHECK_VEQ(drop, (Ids{"h-old", "d-old", "ancient", "just-over-30d",
                      "k-mate-older"}));
  // Nothing else is touched when everything is fresh.
  CHECK(CheckpointsToDrop({Meta("a", now), Meta("b", now - 1)}, now, policy)
            .empty());
  // A shorter policy.
  RetentionPolicy short_policy;
  short_policy.all_for = base::Hours(1);
  short_policy.hourly_for = base::Hours(2);
  short_policy.daily_for = base::Hours(3);
  CHECK_VEQ(CheckpointsToDrop({Meta("x", now - 2 * hour - 1)}, now,
                             short_policy),
           Ids{});
  CHECK_VEQ(CheckpointsToDrop({Meta("x", now - 3 * hour - 1)}, now,
                             short_policy),
           (Ids{"x"}));
}

Model CheckpointModel() {
  Model model = WithActivity();
  AddPage(model, "r1", Container::kRecent).was_live = true;
  AddPage(model, "r2", Container::kRecent);
  AddPage(model, "k1", Container::kActivity, "s1", "a1", "a1.main").kept = true;
  AddPage(model, "n1", Container::kPinned).folder = "docs";
  AddPage(model, "f1", Container::kFavorite);
  AddPage(model, "o1", Container::kRecent, "s2");
  model.spaces["s1"].open_activities = {"a1"};
  model.spaces["s1"].selected_page_id = "r1";
  model.spaces["s1"].light = 3;
  model.spaces["s1"].icon = "briefcase";
  model.activities["a1"].note = "note";
  Scene scene;
  scene.layout = Layout::kSideBySide;
  scene.start_page_id = "k1";
  scene.end_page_id = "r1";
  MustApply(model, SetScene{"a1", "a1.main", scene});
  return model;
}

void CheckpointBodyAndDiff() {
  Model model = CheckpointModel();
  CHECK_EQ(CheckpointBody(model, "nope"), "");
  const std::string body = CheckpointBody(model, "s1");
  CHECK_EQ(body, CheckpointBody(model, "s1"));  // Deterministic.
  auto parsed = base::JSONReader::Read(body, base::JSON_PARSE_RFC);
  CHECK(parsed && parsed->is_dict());
  const base::DictValue& root = parsed->GetDict();
  CHECK_EQ(*root.FindInt("v"), 1);
  CHECK_EQ(*root.FindDict("space")->FindString("name"), "s1");
  CHECK_EQ(*root.FindDict("space")->FindInt("light"), 3);
  // Favorites and other Spaces are not in the body.
  const base::ListValue* pages = root.FindList("pages");
  CHECK_EQ(pages->size(), 4u);
  std::vector<std::string> ids;
  for (const base::Value& page : *pages) {
    ids.push_back(*page.GetDict().FindString("id"));
  }
  CHECK_VEQ(ids, (Ids{"n1", "k1", "r1", "r2"}));  // pinned, activity, recent.
  const base::DictValue& k1 = (*pages)[1].GetDict();
  CHECK(*k1.FindBool("kept"));
  CHECK_EQ(*k1.FindString("path"), "a1.main");
  const base::DictValue& activity = (*root.FindList("activities"))[0].GetDict();
  CHECK_EQ(*activity.FindString("title"), "Research");
  CHECK_EQ(*activity.FindString("note"), "note");  // No hasher: inline.
  CHECK_EQ(activity.FindList("paths")->size(), 1u);
  CHECK(activity.FindList("paths")->front().GetDict().Find("parent")->is_none());
  CHECK_EQ(activity.FindList("scenes")->size(), 1u);
  CHECK_EQ(root.FindList("open_activities")->size(), 1u);
  CHECK_EQ(*root.FindString("selected_page"), "r1");
  // With a hasher the note is replaced by its hash.
  const std::string hashed = CheckpointBody(
      model, "s1", [](const std::string& note) { return "H(" + note + ")"; });
  CHECK(hashed.find("H(note)") != std::string::npos);
  CHECK(hashed.find("\"note\"") == std::string::npos);

  // Diff against the same state: nothing.
  CheckpointDiff same = Diff(root, model, "s1");
  CHECK(same.gone.empty() && same.added.empty() && same.moved.empty());

  // Clear r1 and r2 (they are archived), add a page, move n1 and reorder k1.
  MustApply(model, SavePage{"r1", "h1"});
  MustApply(model, SavePage{"r2", "h2"});
  MustApply(model, ArchivePages{{"r1", "r2"}});
  AddPage(model, "new", Container::kRecent);
  MovePage move;
  move.page = "n1";
  move.container = Container::kRecent;
  MustApply(model, move);
  MovePage reorder;
  reorder.page = "k1";
  reorder.container = Container::kActivity;
  reorder.activity = "a1";
  reorder.kept = true;
  reorder.pos = 0;
  MustApply(model, reorder);  // Same place: not a move.
  AddPage(model, "o2", Container::kRecent, "s2");  // Other Space.
  CheckpointDiff diff = Diff(root, model, "s1");
  CHECK_VEQ(diff.gone, (Ids{"r1", "r2"}));
  CHECK_VEQ(diff.added, (Ids{"new"}));
  CHECK_VEQ(diff.moved, (Ids{"n1"}));
  // A purged page is gone too.
  MustApply(model, PurgePages{{"r1"}});
  CHECK_VEQ(Diff(root, model, "s1").gone, (Ids{"r1", "r2"}));

  // Kept toggled is a move; a garbled "then" is ignored.
  Model model2 = CheckpointModel();
  model2.pages["k1"].kept = false;
  CHECK_VEQ(Diff(root, model2, "s1").moved, (Ids{"k1"}));
  CHECK(Diff(base::DictValue(), model2, "s1").gone.empty());

  // NavHashesOf: every non-empty hash of the Space, unique and sorted.
  model2.pages["r1"].nav_hash = "b";
  model2.pages["r2"].nav_hash = "a";
  model2.pages["k1"].nav_hash = "b";
  model2.pages["o1"].nav_hash = "other";
  CHECK_VEQ(NavHashesOf(model2, "s1"), (Ids{"a", "b"}));
  CHECK(NavHashesOf(model2, "nope").empty());
}

void Migration_() {
  mori::spaces::SavedTab pinned{"https://a.test/", "A", "folder-chain", "Mine"};
  mori::spaces::SavedTab plain{"https://b.test/", "B", "", ""};
  MigratedPage a = PageFromSavedTab(pinned, "s", "pa", 4, 77);
  CHECK(a.page.container == Container::kPinned);
  CHECK_EQ(a.page.folder, "folder-chain");
  CHECK_EQ(a.page.custom_name, "Mine");
  CHECK_EQ(a.page.url, "https://a.test/");
  CHECK_EQ(a.page.title, "A");
  CHECK_EQ(a.page.space_id, "s");
  CHECK_EQ(a.page.pos, 4);
  CHECK_EQ(a.page.last_active, 77);
  CHECK_EQ(a.navigation.url, "https://a.test/");
  CHECK_EQ(a.navigation.title, "A");
  CHECK(a.page.nav_hash.empty());
  MigratedPage b = PageFromSavedTab(plain, "s", "pb", 0, 77);
  CHECK(b.page.container == Container::kRecent);
  CHECK(b.page.folder.empty());

  mori::spaces::Store store;
  store.active = "home";
  mori::spaces::Space home;
  home.id = "home";
  home.name = "Home";
  home.tabs = {plain};  // The active Space's tabs are live: not migrated.
  mori::spaces::Space work;
  work.id = "work";
  work.name = "Work";
  work.icon = "briefcase";
  work.light = 2;
  work.tabs = {plain, pinned, plain};
  work.selected = 1;
  store.spaces = {home, work};
  int counter = 0;
  Migration m = MigrateSpaces(store, 99, [&] {
    return "p" + std::to_string(++counter);
  });
  CHECK_EQ(m.model.spaces.size(), 2u);
  CHECK_EQ(m.model.spaces["home"].pos, 0);
  CHECK_EQ(m.model.spaces["work"].pos, 1);
  CHECK_EQ(m.model.spaces["work"].icon, "briefcase");
  CHECK_EQ(m.model.spaces["work"].light, 2);
  CHECK_EQ(m.model.pages.size(), 3u);
  CHECK_EQ(m.navigations.size(), 3u);
  CHECK_VEQ(Order(m.model, Container::kRecent, "work"), (Ids{"p1", "p3"}));
  CHECK_VEQ(Order(m.model, Container::kPinned, "work"), (Ids{"p2"}));
  CHECK_EQ(m.model.spaces["work"].selected_page_id, "p2");
  CHECK(m.model.pages["p2"].container == Container::kPinned);
  CHECK_EQ(m.navigations["p2"].title, "A");
  CHECK(Validate(m.model).empty());
}

void ApplyReportsChangesOnly() {
  Model model = BaseModel();
  AddPage(model, "a", Container::kRecent);
  AddPage(model, "b", Container::kRecent);
  AddPage(model, "c", Container::kRecent);
  MustApply(model, SavePage{"a", "ha"});
  ApplyResult result = MustApply(model, ArchivePages{{"a"}});
  // b and c were renumbered: they are part of the change, a too.
  CHECK(result.changes.pages.contains("a"));
  CHECK(result.changes.pages.contains("b"));
  CHECK(result.changes.pages.contains("c"));
  // A move to the place it already has changes nothing but `updated`.
  MovePage stay;
  stay.page = "b";
  stay.container = Container::kRecent;
  stay.pos = 0;
  result = MustApply(model, stay, kNow + 5);
  CHECK(result.changes.pages.contains("b"));
  CHECK(!result.changes.pages.contains("c"));
}
void PathOps() {
  Model model = BaseModel();
  CreateActivity create;
  create.id = "a";
  create.space = "s1";
  create.title = "Mac";
  MustApply(model, create);
  Page site;
  site.id = "site";
  site.space_id = "s1";
  site.container = Container::kActivity;
  site.activity_id = "a";
  site.path_id = "a.main";
  site.url = "https://apple.test/mac";
  site.title = "Mac";
  site.nav_hash = "n1";
  RestoreRecords add;
  add.pages.push_back(site);
  MustApply(model, add);

  // Explore Another Path: a child of Main, starting with a Kept copy.
  CreatePath path;
  path.id = "a.p1";
  path.activity = "a";
  path.parent = "a.main";
  path.title = " Mac mini ";
  path.forked_from_page = "site";
  ApplyResult made = RoundTrip(model, path);
  CHECK(!made.destructive);
  CHECK_EQ(model.paths["a.p1"].title, "Mac mini");
  CHECK_EQ(model.paths["a.p1"].parent_id, "a.main");
  RestoreRecords copy;
  copy.pages.push_back(
      CopyIntoPath(model, model.pages["site"], "site2", "a.p1", true, kNow));
  MustApply(model, copy);
  CHECK(model.pages["site2"].kept);
  CHECK_EQ(model.pages["site2"].pos, 0);
  CHECK_EQ(model.pages["site"].path_id, "a.main");  // Main is untouched.
  SwitchPath to;
  to.activity = "a";
  to.path = "a.p1";
  RoundTrip(model, to);
  CHECK_EQ(model.activities["a"].current_path_id, "a.p1");
  CHECK(OpenPathsOf(model, "a").front().id == "a.main");

  // A page found on the path, kept in Main as a Kept copy; not twice.
  Page found = model.pages["site2"];
  found.id = "mini";
  found.url = "https://apple.test/mac-mini";
  found.kept = false;
  found.pos = 1;
  RestoreRecords add2;
  add2.pages.push_back(found);
  MustApply(model, add2);
  std::optional<Page> kept = KeepInMainCopy(model, "mini", "mini2", kNow);
  CHECK(kept && kept->path_id == "a.main" && kept->kept && kept->pos == 1);
  RestoreRecords keep;
  keep.pages.push_back(*kept);
  MustApply(model, keep);
  CHECK(!KeepInMainCopy(model, "mini", "mini3", kNow));  // Already in Main.
  CHECK(!KeepInMainCopy(model, "site", "x", kNow));      // Main itself.

  // Close the path: its pages go to the Archive, the Activity back to Main.
  ClosePath close;
  close.path = "a.p1";
  ApplyResult closed = MustApply(model, close);
  CHECK(closed.destructive);
  CHECK(model.paths["a.p1"].closed);
  CHECK_EQ(model.activities["a"].current_path_id, "a.main");
  CHECK(model.pages["mini"].container == Container::kArchive);
  CHECK_EQ(model.pages["mini"].prior_activity_id, "a");
  CHECK(model.pages["mini2"].container == Container::kActivity);
  // Undo brings the path and its pages back.
  for (const Op& inverse : closed.inverse) {
    MustApply(model, inverse);
  }
  CHECK(!model.paths["a.p1"].closed);
  CHECK(model.pages["mini"].container == Container::kActivity);
  CHECK_EQ(model.activities["a"].current_path_id, "a.p1");

  // Refused: Main, a closed path, a page without saved navigation, the
  // ninth open path.
  ClosePath main;
  main.path = "a.main";
  CHECK(!Apply(model, main, kNow).ok);
  model.pages["mini"].nav_hash.clear();
  CHECK(!Apply(model, close, kNow).ok);
  model.pages["mini"].nav_hash = "n2";
  for (int i = 2; i <= 7; ++i) {
    path.id = "a.p" + base::NumberToString(i);
    MustApply(model, path);
  }
  path.id = "a.p8";
  CHECK(!Apply(model, path, kNow).ok);  // Main + 7 open = 8.
  SwitchPath closed_one;
  closed_one.activity = "a";
  closed_one.path = "nope";
  CHECK(!Apply(model, closed_one, kNow).ok);
}
}  // namespace

int main() {
  CreateActivityOp();
  UpdateActivityOp();
  DeleteActivityOp();
  MovePageOp();
  MovePageNeedsHashForLater();
  SaveArchiveRestorePurge();
  FavoriteArchiveNeedsSpaceOnRestore();
  FolderSurvivesArchive();
  SetSceneOp();
  RestoreRecordsIsChecked();
  IntegrityRulesReject();
  Lifecycle();
  AssignmentRules();
  MoveToFront();
  Retention();
  CheckpointBodyAndDiff();
  Migration_();
  ApplyReportsChangesOnly();
  PathOps();
  std::cout << "Workspace regressions passed\n";
}

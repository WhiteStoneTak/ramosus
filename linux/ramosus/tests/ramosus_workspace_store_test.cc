// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Store tests for the workspace database (docs/ramosus/NEXT_GEN_SPEC.md
// 17.2). Plain CHECKs, like the other Mori tests.

#include <cstdio>
#include <string>

#include "base/at_exit.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/logging.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace_store.h"
#include "sql/database.h"
#include "sql/meta_table.h"

namespace mori::workspace {
namespace {

Page MakePage(const std::string& id, Container container, int pos) {
  Page page;
  page.id = id;
  page.space_id = "s1";
  page.container = container;
  page.pos = pos;
  page.url = "https://example.test/" + id;
  page.title = "Page " + id;
  page.created = 10;
  page.updated = 11;
  page.last_active = 12;
  if (container == Container::kLater || container == Container::kArchive) {
    page.nav_hash = Sha256Hex("nav-" + id);
  }
  if (container == Container::kArchive) {
    page.archived = 100;
    page.prior_container = Container::kRecent;
  }
  return page;
}

void TestRoundTrip() {
  WorkspaceStore store;
  CHECK(store.OpenInMemory());
  WriteBatch batch;
  Space space;
  space.id = "s1";
  space.name = "Work";
  space.icon = "briefcase";
  space.light = 3;
  space.open_activities = {"a1"};
  space.selected_page_id = "p1";
  batch.spaces.push_back(space);
  Activity activity;
  activity.id = "a1";
  activity.space_id = "s1";
  activity.title = "Mac purchase";
  activity.current_path_id = "m1";
  activity.created = 1;
  activity.updated = 2;
  activity.last_pause = 7;
  batch.activities.push_back(activity);
  Path main;
  main.id = "m1";
  main.activity_id = "a1";
  main.title = "Main";
  batch.paths.push_back(main);
  Page in_activity = MakePage("p1", Container::kActivity, 0);
  in_activity.activity_id = "a1";
  in_activity.path_id = "m1";
  in_activity.kept = true;
  batch.pages.push_back(in_activity);
  batch.pages.push_back(MakePage("p2", Container::kLater, 0));
  batch.pages.push_back(MakePage("p3", Container::kArchive, 0));
  Scene scene;
  scene.layout = Layout::kSideBySide;
  scene.ratio = 0.4;
  scene.start_page_id = "p1";
  scene.focused = 1;
  batch.scenes.push_back({{"a1", "m1"}, scene});
  batch.blobs.push_back({Sha256Hex("nav-p2"), "nav-p2"});
  batch.meta["migrated_spaces_json_v1"] = "1";
  CHECK(store.Write(batch));

  std::optional<Model> model = store.Load();
  CHECK(model);
  CHECK_EQ(model->spaces.size(), 1u);
  CHECK_EQ(model->spaces["s1"].name, "Work");
  CHECK_EQ(model->spaces["s1"].light, 3);
  CHECK_EQ(model->spaces["s1"].open_activities.size(), 1u);
  CHECK_EQ(model->spaces["s1"].selected_page_id, "p1");
  CHECK_EQ(model->activities["a1"].title, "Mac purchase");
  CHECK(model->activities["a1"].last_pause.has_value());
  CHECK(!model->activities["a1"].last_open.has_value());
  CHECK_EQ(model->paths["m1"].title, "Main");
  CHECK(model->paths["m1"].parent_id.empty());
  CHECK_EQ(model->pages.size(), 3u);
  CHECK(model->pages["p1"].container == Container::kActivity);
  CHECK(model->pages["p1"].kept);
  CHECK_EQ(model->pages["p1"].activity_id, "a1");
  CHECK(model->pages["p3"].archived.has_value());
  CHECK(model->pages["p3"].prior_container == Container::kRecent);
  const Scene& loaded = model->scenes[{"a1", "m1"}];
  CHECK(loaded.layout == Layout::kSideBySide);
  CHECK(loaded.ratio > 0.39 && loaded.ratio < 0.41);
  CHECK_EQ(loaded.focused, 1);
  CHECK_EQ(store.GetBlob(Sha256Hex("nav-p2")).value_or(""), "nav-p2");
  CHECK(!store.GetBlob("nope"));
  CHECK_EQ(store.GetMeta("migrated_spaces_json_v1").value_or(""), "1");

  // Updates replace; deletes remove.
  WriteBatch second;
  Page moved = model->pages["p2"];
  moved.title = "Renamed";
  second.pages.push_back(moved);
  second.deleted_pages.insert("p3");
  second.deleted_scenes.insert({"a1", "m1"});
  CHECK(store.Write(second));
  model = store.Load();
  CHECK_EQ(model->pages.size(), 2u);
  CHECK_EQ(model->pages["p2"].title, "Renamed");
  CHECK(model->scenes.empty());
}

void TestBlobDedupAndGarbage() {
  WorkspaceStore store;
  CHECK(store.OpenInMemory());
  WriteBatch batch;
  Page later = MakePage("p1", Container::kLater, 0);
  later.nav_hash = Sha256Hex("kept");
  batch.pages.push_back(later);
  batch.blobs.push_back({Sha256Hex("kept"), "kept"});
  batch.blobs.push_back({Sha256Hex("kept"), "kept"});
  batch.blobs.push_back({Sha256Hex("orphan"), "orphan"});
  Page old = MakePage("p2", Container::kArchive, 0);
  old.archived = 5;
  old.nav_hash = Sha256Hex("old");
  batch.pages.push_back(old);
  batch.blobs.push_back({Sha256Hex("old"), "old"});
  WriteBatch::NewCheckpoint checkpoint;
  checkpoint.meta.id = "c1";
  checkpoint.meta.at = 50;
  checkpoint.space_id = "s1";
  checkpoint.label = "Cleared 2 tabs";
  checkpoint.body = "{}";
  checkpoint.refs = {Sha256Hex("ref")};
  batch.checkpoints.push_back(checkpoint);
  batch.blobs.push_back({Sha256Hex("ref"), "ref"});
  CHECK(store.Write(batch));
  CHECK_EQ(store.CountRowsForTesting("blob"), 5);  // kept, orphan, old, ref, body

  CHECK_EQ(store.ListCheckpoints("s1").size(), 1u);
  CHECK_EQ(store.ListCheckpoints("s1")[0].label, "Cleared 2 tabs");
  // Archive older than 10 goes; the orphan blob goes; the rest stays.
  const int removed = store.CollectGarbage(10, {});
  CHECK_EQ(removed, 3);  // page p2, blobs "orphan" and "old"
  CHECK_EQ(store.CountRowsForTesting("page"), 1);
  CHECK(store.GetBlob(Sha256Hex("kept")));
  CHECK(store.GetBlob(Sha256Hex("ref")));
  CHECK(!store.GetBlob(Sha256Hex("orphan")));
  // Dropping the checkpoint frees its body and refs.
  store.CollectGarbage(0, {"c1"});
  CHECK(!store.GetBlob(Sha256Hex("ref")));
  CHECK_EQ(store.CountRowsForTesting("blob"), 1);
  CHECK(store.ListCheckpoints("s1").empty());
}

void TestFailedBatchLeavesNothing() {
  WorkspaceStore store;
  CHECK(store.OpenInMemory());
  // The page table is gone, so the batch fails after the space row.
  CHECK(store.ExecuteForTesting("DROP TABLE page"));
  WriteBatch batch;
  Space space;
  space.id = "s1";
  space.name = "Work";
  batch.spaces.push_back(space);
  batch.pages.push_back(MakePage("p1", Container::kRecent, 0));
  CHECK(!store.Write(batch));
  CHECK_EQ(store.CountRowsForTesting("space"), 0);
}

void TestFileRecovery() {
  base::ScopedTempDir dir;
  CHECK(dir.CreateUniqueTempDir());
  const base::FilePath path = dir.GetPath().AppendASCII("Ramosus Workspace.db");
  {
    WorkspaceStore store;
    CHECK(store.Open(path) == WorkspaceStore::OpenResult::kOk);
    WriteBatch batch;
    batch.pages.push_back(MakePage("p1", Container::kRecent, 0));
    CHECK(store.Write(batch));
  }
  {
    WorkspaceStore store;
    CHECK(store.Open(path) == WorkspaceStore::OpenResult::kOk);
    CHECK_EQ(store.Load()->pages.size(), 1u);
    CHECK(store.Backup(dir.GetPath().AppendASCII("backup.db")));
    CHECK(base::PathExists(dir.GetPath().AppendASCII("backup.db")));
  }
  {
    WorkspaceStore restored;
    CHECK(restored.Open(dir.GetPath().AppendASCII("backup.db")) ==
          WorkspaceStore::OpenResult::kOk);
    CHECK_EQ(restored.Load()->pages.size(), 1u);
  }
  // Garbage bytes: kept under another name, a fresh database is started.
  CHECK(base::WriteFile(path, std::string(4096, 'x')));
  base::DeleteFile(base::FilePath(path.value() + "-wal"));
  base::DeleteFile(base::FilePath(path.value() + "-shm"));
  {
    WorkspaceStore store;
    CHECK(store.Open(path) == WorkspaceStore::OpenResult::kRecovered);
    CHECK(store.Load()->pages.empty());
  }
  int corrupt = 0;
  base::FileEnumerator files(dir.GetPath(), false, base::FileEnumerator::FILES);
  for (base::FilePath f = files.Next(); !f.empty(); f = files.Next()) {
    if (f.BaseName().value().find("corrupt-") != std::string::npos &&
        f.BaseName().value().find("-wal") == std::string::npos &&
        f.BaseName().value().find("-shm") == std::string::npos) {
      ++corrupt;
    }
  }
  CHECK_EQ(corrupt, 1);
}

// A file from a newer Ramosus (a rollback): its contents left as they were, no
// corrupt- copy, and the store still works in memory (STORE-DOWNGRADE-1).
void TestNewerVersionLeftAlone() {
  base::ScopedTempDir dir;
  CHECK(dir.CreateUniqueTempDir());
  const base::FilePath path = dir.GetPath().AppendASCII("Ramosus Workspace.db");
  {
    sql::Database db(sql::DatabaseOptions(),
                     sql::Database::Tag("RamosusWorkspace"));
    CHECK(db.Open(path));
    sql::MetaTable meta;
    CHECK(meta.Init(&db, WorkspaceStore::kVersion + 7,
                    WorkspaceStore::kVersion + 7));
    CHECK(db.Execute("CREATE TABLE future (x INTEGER)"));
  }
  {
    WorkspaceStore store;
    CHECK(store.Open(path) == WorkspaceStore::OpenResult::kNewerVersion);
    CHECK(store.is_open());
    CHECK(store.Load()->pages.empty());
    WriteBatch batch;
    batch.pages.push_back(MakePage("p1", Container::kRecent, 0));
    CHECK(store.Write(batch));
    CHECK_EQ(store.Load()->pages.size(), 1u);
  }
  {
    // Its contents are as the newer build left them.
    sql::Database db(sql::DatabaseOptions(),
                     sql::Database::Tag("RamosusWorkspace"));
    CHECK(db.Open(path));
    CHECK(db.DoesTableExist("future"));
    CHECK(!db.DoesTableExist("page"));
    sql::MetaTable meta;
    CHECK(meta.Init(&db, 1, 1));
    CHECK_EQ(meta.GetVersionNumber(), WorkspaceStore::kVersion + 7);
  }
  base::FileEnumerator files(dir.GetPath(), false, base::FileEnumerator::FILES);
  for (base::FilePath f = files.Next(); !f.empty(); f = files.Next()) {
    CHECK(f.BaseName().value().find("corrupt-") == std::string::npos);
  }
}

// Schema v1 -> v2 (NEXT_GEN_SPEC 6.8 AU-06): a v1 file keeps its pages and
// gains the day count.
void TestMigrationFromV1() {
  base::ScopedTempDir dir;
  CHECK(dir.CreateUniqueTempDir());
  const base::FilePath path = dir.GetPath().AppendASCII("Ramosus Workspace.db");
  {
    sql::Database db(sql::DatabaseOptions(),
                     sql::Database::Tag("RamosusWorkspace"));
    CHECK(db.Open(path));
    sql::MetaTable meta;
    CHECK(meta.Init(&db, 1, 1));
    CHECK(db.Execute(
        "CREATE TABLE page (id TEXT PRIMARY KEY, space_id TEXT NOT NULL, "
        "container INTEGER NOT NULL, activity_id TEXT, path_id TEXT, "
        "kept INTEGER NOT NULL DEFAULT 0, folder TEXT NOT NULL DEFAULT '', "
        "pos INTEGER NOT NULL, url TEXT NOT NULL, "
        "title TEXT NOT NULL DEFAULT '', custom_name TEXT NOT NULL DEFAULT '', "
        "nav_hash TEXT, was_live INTEGER NOT NULL DEFAULT 0, opener_id TEXT, "
        "prior_container INTEGER, prior_activity_id TEXT, "
        "created INTEGER NOT NULL, updated INTEGER NOT NULL, "
        "last_active INTEGER NOT NULL, archived INTEGER)"));
    CHECK(db.Execute(
        "INSERT INTO page (id, space_id, container, pos, url, created, "
        "updated, last_active) VALUES ('old', 's1', 4, 0, "
        "'https://example.test/old', 1, 2, 3)"));
  }
  {
    WorkspaceStore store;
    CHECK(store.Open(path) == WorkspaceStore::OpenResult::kOk);
    std::optional<Model> model = store.Load();
    CHECK(model);
    CHECK_EQ(model->pages.size(), 1u);
    CHECK_EQ(model->pages.at("old").use_days, 0);
    CHECK(store.GetMeta("version") == "2");
    Page page = model->pages.at("old");
    page.use_days = 3;
    page.last_use_day = 20000;
    WriteBatch batch;
    batch.pages.push_back(page);
    CHECK(store.Write(batch));
  }
  {
    WorkspaceStore store;
    CHECK(store.Open(path) == WorkspaceStore::OpenResult::kOk);
    const Page& page = store.Load()->pages.at("old");
    CHECK_EQ(page.use_days, 3);
    CHECK_EQ(page.last_use_day, 20000);
  }
}

void TestEvidence() {
  WorkspaceStore store;
  CHECK(store.OpenInMemory());
  Evidence e;
  e.id = "e1";
  e.activity_id = "a";
  e.path_id = "a.main";
  e.url = "https://ex.com/";
  e.title = "Ex";
  e.quote = "A quote";
  e.selector = "A%20quote";
  e.conditions = "GPU";
  e.captured = 42;
  Evidence f = e;
  f.id = "e2";
  f.pos = 1;
  f.page_id = "p1";
  WriteBatch batch;
  batch.evidence = {f, e};
  CHECK(store.Write(batch));
  std::optional<std::vector<Evidence>> rows = store.LoadEvidence();
  CHECK(rows);
  CHECK_EQ(rows->size(), 2u);
  CHECK((*rows)[0] == e);  // In pos order.
  CHECK((*rows)[1] == f);
  WriteBatch remove;
  remove.deleted_evidence = {"e1"};
  CHECK(!remove.empty());
  CHECK(store.Write(remove));
  CHECK_EQ(store.LoadEvidence()->size(), 1u);
}

void TestTrails() {
  WorkspaceStore store;
  CHECK(store.OpenInMemory());
  WriteBatch batch;
  batch.trail_edges = {{"https://a/", "https://b/", 2.5, 3, 77},
                       {"https://a/", "https://c/", 1.0, 1, 78}};
  CHECK(store.Write(batch));
  std::optional<std::vector<TrailEdge>> edges = store.LoadTrails();
  CHECK(edges && edges->size() == 2u);
  WriteBatch drop;
  drop.deleted_trail_edges = {{"https://a/", "https://b/"}};
  CHECK(store.Write(drop));
  CHECK_EQ(store.LoadTrails()->size(), 1u);
  CHECK(store.LoadTrails()->front() ==
        (TrailEdge{"https://a/", "https://c/", 1.0, 1, 78}));
  WriteBatch clear;
  clear.clear_trails = true;
  CHECK(!clear.empty());
  CHECK(store.Write(clear));
  CHECK(store.LoadTrails()->empty());
}

void TestRecipes() {
  WorkspaceStore store;
  CHECK(store.OpenInMemory());
  WriteBatch batch;
  batch.recipes = {{"r1", "Morning", "sun", "{}", 1, 2},
                   {"r2", "Review", "", "{\"ramosus_recipe\":1}", 3, 4}};
  CHECK(store.Write(batch));
  std::optional<std::vector<Recipe>> recipes = store.LoadRecipes();
  CHECK(recipes && recipes->size() == 2u);
  CHECK_EQ((*recipes)[0].id, "r2");  // Newest first.
  CHECK((*recipes)[1] == (Recipe{"r1", "Morning", "sun", "{}", 1, 2}));
  WriteBatch drop;
  drop.deleted_recipes = {"r1"};
  CHECK(store.Write(drop));
  CHECK_EQ(store.LoadRecipes()->size(), 1u);
}

void TestEvents() {
  WorkspaceStore store;
  CHECK(store.OpenInMemory());
  WriteBatch batch;
  batch.events = {{10, ready::kPause, "a", "s"}, {20, ready::kResume, "a", "s"},
                  {30, ready::kPause, "b", "s"}};
  CHECK(store.Write(batch));
  CHECK_EQ(store.LoadEvents(0)->size(), 3u);
  CHECK_EQ(store.LoadEvents(15)->size(), 2u);
  CHECK(store.LoadEvents(0)->front() ==
        (ready::Event{10, ready::kPause, "a", "s"}));
  WriteBatch prune;
  prune.drop_events_before = 25;
  CHECK(store.Write(prune));
  CHECK_EQ(store.LoadEvents(0)->size(), 1u);
  WriteBatch clear;
  clear.clear_events = true;
  CHECK(store.Write(clear));
  CHECK(store.LoadEvents(0)->empty());
}

}  // namespace
}  // namespace mori::workspace

int main() {
  base::AtExitManager at_exit;
  logging::SetMinLogLevel(logging::LOGGING_ERROR);
  mori::workspace::TestRoundTrip();
  mori::workspace::TestBlobDedupAndGarbage();
  mori::workspace::TestFailedBatchLeavesNothing();
  mori::workspace::TestFileRecovery();
  mori::workspace::TestMigrationFromV1();
  mori::workspace::TestNewerVersionLeftAlone();
  mori::workspace::TestEvidence();
  mori::workspace::TestTrails();
  mori::workspace::TestRecipes();
  mori::workspace::TestEvents();
  std::printf("ramosus_workspace_store_tests: all passed\n");
  return 0;
}

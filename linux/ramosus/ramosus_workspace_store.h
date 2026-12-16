// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_STORE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_STORE_H_

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "chrome/browser/ui/views/ramosus/ramosus_evidence_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_ready_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_trails_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace_core.h"

namespace sql {
class Database;
class MetaTable;
class Statement;
}  // namespace sql

namespace mori::workspace {

// Lowercase hex SHA-256: the key of content-addressed blobs.
std::string Sha256Hex(std::string_view data);

// One transaction's worth of changes (NEXT_GEN_SPEC 4.5): rows to upsert,
// ids to delete, blobs and checkpoints. Built on the UI thread from
// ApplyResult::changes and the model, written on the store's sequence.
struct WriteBatch {
  std::vector<Space> spaces;
  std::vector<Activity> activities;
  std::vector<Path> paths;
  std::vector<Page> pages;
  std::vector<std::pair<std::pair<std::string, std::string>, Scene>> scenes;
  std::set<std::string> deleted_spaces, deleted_activities, deleted_paths,
      deleted_pages;
  std::set<std::pair<std::string, std::string>> deleted_scenes;
  // Content-addressed: (sha256 hex, bytes). Existing hashes are skipped.
  std::vector<std::pair<std::string, std::string>> blobs;
  struct NewCheckpoint {
    CheckpointMeta meta;
    std::string space_id;
    std::string label;
    std::string body;  // JSON (CheckpointBody); stored as a blob.
    std::vector<std::string> refs;  // navigation blob hashes it needs
  };
  std::vector<NewCheckpoint> checkpoints;
  std::vector<std::string> deleted_checkpoints;
  std::map<std::string, std::string> meta;  // meta table key/values
  // Evidence (9.2): rows to upsert and ids to delete.
  std::vector<Evidence> evidence;
  std::set<std::string> deleted_evidence;
  // Trails (9.3): edges to upsert or delete; `clear_trails` empties the
  // table first ("Forget Learned Routes", all history deleted).
  // Ready's events (11.2): appended; `drop_events_before` (if set) prunes,
  // `clear_events` empties first.
  std::vector<ready::Event> events;
  int64_t drop_events_before = 0;
  bool clear_events = false;
  std::vector<Recipe> recipes;
  std::set<std::string> deleted_recipes;
  std::vector<TrailEdge> trail_edges;
  std::set<TrailKey> deleted_trail_edges;
  bool clear_trails = false;

  bool empty() const;
};

struct CheckpointRow {
  CheckpointMeta meta;
  std::string space_id;
  std::string label;
  std::string body_hash;
};

// The workspace database, `<profile>/Ramosus Workspace.db` (schema v1,
// NEXT_GEN_SPEC 4.2). Synchronous and single-sequence: the service wraps it
// in a base::SequenceBound on a MayBlock sequence.
class WorkspaceStore {
 public:
  // v2 added page.use_days and page.last_use_day (6.8 AU-06). A v1 build
  // still reads and writes v2 files (the columns default to 0).
  static constexpr int kVersion = 2;
  static constexpr int kCompatibleVersion = 1;
  static constexpr char kFileName[] = "Ramosus Workspace.db";

  // kNewerVersion: the file was written by a newer Ramosus (a rollback). It is
  // left exactly as it is and the store runs in memory for this session, so
  // going forward again finds the user's data where it was.
  enum class OpenResult { kOk, kRecovered, kFailed, kNewerVersion };

  WorkspaceStore();
  WorkspaceStore(const WorkspaceStore&) = delete;
  WorkspaceStore& operator=(const WorkspaceStore&) = delete;
  ~WorkspaceStore();

  // Opens (creating) the database. A file that cannot be read is kept as
  // `<name>.corrupt-<time>` and a fresh one is started (kRecovered).
  OpenResult Open(const base::FilePath& path);
  bool OpenInMemory();
  bool is_open() const;

  // Every row except blob bodies.
  std::optional<Model> Load();
  // Evidence rows (9.2), in (activity, path, pos) order.
  std::optional<std::vector<Evidence>> LoadEvidence();
  // Trail edges (9.3).
  std::optional<std::vector<TrailEdge>> LoadTrails();
  // Recipes (10.3), newest first.
  std::optional<std::vector<Recipe>> LoadRecipes();
  // Events since `since` (oldest first).
  std::optional<std::vector<ready::Event>> LoadEvents(int64_t since);
  std::optional<std::string> GetMeta(const std::string& key);

  // All of `batch` or nothing.
  bool Write(const WriteBatch& batch);

  std::optional<std::string> GetBlob(const std::string& hash);
  std::vector<CheckpointRow> ListCheckpoints(const std::string& space_id);
  // "Keep This Point": never thinned.
  bool SetCheckpointKeep(const std::string& id, bool keep);

  // Daily cleanup: archived pages older than `archive_cutoff` (unless 0),
  // the given checkpoints, then blobs nothing references. Returns rows
  // removed.
  int CollectGarbage(int64_t archive_cutoff,
                     const std::vector<std::string>& drop_checkpoints);

  // Writes a consistent copy (VACUUM INTO) to `path`, replacing it.
  bool Backup(const base::FilePath& path);

  // For tests: the number of rows in `table`.
  int CountRowsForTesting(const std::string& table);
  bool ExecuteForTesting(const std::string& sql);

 private:
  bool InitSchema();
  void OnError(int error, sql::Statement* statement);

  std::unique_ptr<sql::Database> db_;
  std::unique_ptr<sql::MetaTable> meta_;
  bool catastrophic_ = false;
  bool newer_version_ = false;
};

}  // namespace mori::workspace

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_STORE_H_

// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_workspace_store.h"

#include <string_view>

#include "base/files/file_util.h"
#include "base/strings/cstring_view.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/strings/strcat.h"
#include "base/strings/string_split.h"
#include "base/strings/string_number_conversions.h"
#include "base/time/time.h"
#include "base/values.h"
#include "crypto/hash.h"
#include "sql/database.h"
#include "sql/error_delegate_util.h"
#include "sql/meta_table.h"
#include "sql/statement.h"
#include "sql/transaction.h"

namespace mori::workspace {

namespace {

constexpr char kSchema[] = R"sql(
CREATE TABLE IF NOT EXISTS space (
  id TEXT PRIMARY KEY, name TEXT NOT NULL, icon TEXT NOT NULL DEFAULT '',
  light INTEGER NOT NULL DEFAULT -1, pos INTEGER NOT NULL,
  open_activities TEXT NOT NULL DEFAULT '[]', selected_page_id TEXT,
  created INTEGER NOT NULL, updated INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS activity (
  id TEXT PRIMARY KEY, space_id TEXT NOT NULL, title TEXT NOT NULL,
  icon TEXT NOT NULL DEFAULT '', status INTEGER NOT NULL DEFAULT 0,
  current_path_id TEXT NOT NULL, note TEXT NOT NULL DEFAULT '',
  collapsed INTEGER NOT NULL DEFAULT 0, pos INTEGER NOT NULL,
  created INTEGER NOT NULL, updated INTEGER NOT NULL,
  last_open INTEGER, last_pause INTEGER, done_at INTEGER);
CREATE TABLE IF NOT EXISTS path (
  id TEXT PRIMARY KEY, activity_id TEXT NOT NULL, parent_id TEXT,
  title TEXT NOT NULL, status INTEGER NOT NULL DEFAULT 0,
  forked_from_page_id TEXT, pos INTEGER NOT NULL,
  created INTEGER NOT NULL, updated INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS page (
  id TEXT PRIMARY KEY, space_id TEXT NOT NULL, container INTEGER NOT NULL,
  activity_id TEXT, path_id TEXT, kept INTEGER NOT NULL DEFAULT 0,
  folder TEXT NOT NULL DEFAULT '', pos INTEGER NOT NULL, url TEXT NOT NULL,
  title TEXT NOT NULL DEFAULT '', custom_name TEXT NOT NULL DEFAULT '',
  nav_hash TEXT, was_live INTEGER NOT NULL DEFAULT 0, opener_id TEXT,
  prior_container INTEGER, prior_activity_id TEXT,
  created INTEGER NOT NULL, updated INTEGER NOT NULL,
  last_active INTEGER NOT NULL, archived INTEGER,
  use_days INTEGER NOT NULL DEFAULT 0,
  last_use_day INTEGER NOT NULL DEFAULT 0);
CREATE INDEX IF NOT EXISTS page_place
  ON page(space_id, container, activity_id, path_id, pos);
CREATE INDEX IF NOT EXISTS page_archived ON page(archived)
  WHERE archived IS NOT NULL;
CREATE TABLE IF NOT EXISTS scene (
  activity_id TEXT NOT NULL, path_id TEXT NOT NULL, layout INTEGER NOT NULL,
  ratio REAL NOT NULL DEFAULT 0.5, start_page_id TEXT, end_page_id TEXT,
  focused INTEGER NOT NULL DEFAULT 0, updated INTEGER NOT NULL,
  PRIMARY KEY (activity_id, path_id));
CREATE TABLE IF NOT EXISTS blob (
  hash TEXT PRIMARY KEY, data BLOB NOT NULL, size INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS checkpoint (
  id TEXT PRIMARY KEY, space_id TEXT NOT NULL, at INTEGER NOT NULL,
  reason INTEGER NOT NULL, label TEXT NOT NULL, body_hash TEXT NOT NULL,
  keep INTEGER NOT NULL DEFAULT 0);
CREATE INDEX IF NOT EXISTS checkpoint_at ON checkpoint(space_id, at);
CREATE TABLE IF NOT EXISTS evidence (
  id TEXT PRIMARY KEY, activity_id TEXT NOT NULL, path_id TEXT NOT NULL,
  page_id TEXT, url TEXT NOT NULL, title TEXT NOT NULL DEFAULT '',
  quote TEXT NOT NULL, selector TEXT NOT NULL DEFAULT '',
  conditions TEXT NOT NULL DEFAULT '', note TEXT NOT NULL DEFAULT '',
  captured INTEGER NOT NULL, pos INTEGER NOT NULL);
CREATE INDEX IF NOT EXISTS evidence_place ON evidence(activity_id, path_id, pos);
CREATE TABLE IF NOT EXISTS event (
  id INTEGER PRIMARY KEY, at INTEGER NOT NULL, kind INTEGER NOT NULL,
  page_id TEXT, from_page_id TEXT, activity_id TEXT, space_id TEXT,
  transition INTEGER, dwell_ms INTEGER);
CREATE INDEX IF NOT EXISTS event_at ON event(at);
CREATE TABLE IF NOT EXISTS recipe (
  id TEXT PRIMARY KEY, name TEXT NOT NULL, icon TEXT NOT NULL DEFAULT '',
  body TEXT NOT NULL, created INTEGER NOT NULL, updated INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS trail_edge (
  from_key TEXT NOT NULL, to_key TEXT NOT NULL, weight REAL NOT NULL,
  count INTEGER NOT NULL, last INTEGER NOT NULL,
  PRIMARY KEY (from_key, to_key));
CREATE TABLE IF NOT EXISTS checkpoint_ref (
  checkpoint_id TEXT NOT NULL, hash TEXT NOT NULL,
  PRIMARY KEY (checkpoint_id, hash));
)sql";

void BindOptString(sql::Statement& s, int i, const std::string& v) {
  if (v.empty()) {
    s.BindNull(i);
  } else {
    s.BindString(i, v);
  }
}

void BindOptInt(sql::Statement& s, int i, const std::optional<int64_t>& v) {
  if (v) {
    s.BindInt64(i, *v);
  } else {
    s.BindNull(i);
  }
}

std::optional<int64_t> ColumnOptInt(sql::Statement& s, int i) {
  if (s.GetColumnType(i) == sql::ColumnType::kNull) {
    return std::nullopt;
  }
  return s.ColumnInt64(i);
}

std::string ListToJson(const std::vector<std::string>& list) {
  base::ListValue value;
  for (const std::string& id : list) {
    value.Append(id);
  }
  return base::WriteJson(value).value_or("[]");
}

std::vector<std::string> JsonToList(std::string_view json) {
  std::vector<std::string> list;
  std::optional<base::Value> value = base::JSONReader::Read(json, 0);
  if (value && value->is_list()) {
    for (const base::Value& item : value->GetList()) {
      if (item.is_string()) {
        list.push_back(item.GetString());
      }
    }
  }
  return list;
}

bool DeleteById(sql::Database& db, base::cstring_view sql,
                const std::set<std::string>& ids) {
  for (const std::string& id : ids) {
    sql::Statement s(db.GetUniqueStatement(sql));
    s.BindString(0, id);
    if (!s.Run()) {
      return false;
    }
  }
  return true;
}

}  // namespace

std::string Sha256Hex(std::string_view data) {
  return base::HexEncodeLower(crypto::hash::Sha256(data));
}

bool WriteBatch::empty() const {
  return spaces.empty() && activities.empty() && paths.empty() &&
         pages.empty() && scenes.empty() && deleted_spaces.empty() &&
         deleted_activities.empty() && deleted_paths.empty() &&
         deleted_pages.empty() && deleted_scenes.empty() && blobs.empty() &&
         checkpoints.empty() && deleted_checkpoints.empty() && meta.empty() &&
         evidence.empty() && deleted_evidence.empty() && events.empty() &&
         drop_events_before == 0 && !clear_events && recipes.empty() &&
         deleted_recipes.empty() && trail_edges.empty() &&
         deleted_trail_edges.empty() && !clear_trails;
}

WorkspaceStore::WorkspaceStore() = default;
WorkspaceStore::~WorkspaceStore() = default;

bool WorkspaceStore::is_open() const {
  return db_ && db_->is_open() && !catastrophic_;
}

void WorkspaceStore::OnError(int error, sql::Statement* statement) {
  if (sql::IsErrorCatastrophic(error)) {
    catastrophic_ = true;
  }
  LOG(ERROR) << "Ramosus Workspace database error " << error << ": "
             << (db_ ? db_->GetErrorMessage() : "");
}

WorkspaceStore::OpenResult WorkspaceStore::Open(const base::FilePath& path) {
  auto try_open = [&]() {
    catastrophic_ = false;
    newer_version_ = false;
    meta_.reset();
    db_ = std::make_unique<sql::Database>(
        sql::DatabaseOptions().set_wal_mode(true),
        sql::Database::Tag("RamosusWorkspace"));
    db_->set_error_callback(base::BindRepeating(&WorkspaceStore::OnError,
                                                base::Unretained(this)));
    return db_->Open(path) && !catastrophic_ && InitSchema() && !catastrophic_;
  };
  if (try_open()) {
    return OpenResult::kOk;
  }
  if (newer_version_) {
    // Not damaged, just newer: never move or write it (STORE-DOWNGRADE-1).
    db_.reset();
    meta_.reset();
    return OpenInMemory() ? OpenResult::kNewerVersion : OpenResult::kFailed;
  }
  // Keep what could not be read; never delete it.
  db_.reset();
  meta_.reset();
  const std::string stamp = base::NumberToString(
      base::Time::Now().ToDeltaSinceWindowsEpoch().InSeconds());
  const base::FilePath kept =
      path.AddExtensionASCII(base::StrCat({"corrupt-", stamp}));
  if (!base::Move(path, kept)) {
    return OpenResult::kFailed;
  }
  for (const char* suffix : {"-wal", "-journal", "-shm"}) {
    const base::FilePath side(path.value() + suffix);
    if (base::PathExists(side)) {
      base::Move(side, base::FilePath(kept.value() + suffix));
    }
  }
  return try_open() ? OpenResult::kRecovered : OpenResult::kFailed;
}

bool WorkspaceStore::OpenInMemory() {
  catastrophic_ = false;
  db_ = std::make_unique<sql::Database>(sql::DatabaseOptions(),
                                        sql::Database::Tag("RamosusWorkspace"));
  db_->set_error_callback(base::BindRepeating(&WorkspaceStore::OnError,
                                              base::Unretained(this)));
  return db_->OpenInMemory() && InitSchema();
}

bool WorkspaceStore::InitSchema() {
  sql::Transaction transaction(db_.get());
  if (!transaction.Begin()) {
    return false;
  }
  meta_ = std::make_unique<sql::MetaTable>();
  if (!meta_->Init(db_.get(), kVersion, kCompatibleVersion)) {
    return false;
  }
  if (meta_->GetCompatibleVersionNumber() > kVersion) {
    // Written by a newer Ramosus: do not touch it.
    LOG(ERROR) << "Ramosus Workspace database is from a newer version";
    newer_version_ = true;
    return false;
  }
  // v1 -> v2: the page table gains the AU-06 day count. A new file gets the
  // columns from kSchema below; an existing v1 page table gets them here.
  if (meta_->GetVersionNumber() < 2 && db_->DoesTableExist("page") &&
      !db_->DoesColumnExist("page", "use_days")) {
    if (!db_->Execute("ALTER TABLE page ADD COLUMN use_days INTEGER NOT NULL "
                      "DEFAULT 0") ||
        !db_->Execute("ALTER TABLE page ADD COLUMN last_use_day INTEGER NOT "
                      "NULL DEFAULT 0")) {
      return false;
    }
  }
  if (meta_->GetVersionNumber() < kVersion &&
      !meta_->SetVersionNumber(kVersion)) {
    return false;
  }
  for (std::string_view statement :
       base::SplitStringPiece(kSchema, ";", base::TRIM_WHITESPACE,
                              base::SPLIT_WANT_NONEMPTY)) {
    if (!db_->Execute(std::string(statement))) {
      return false;
    }
  }
  return transaction.Commit();
}

std::optional<std::string> WorkspaceStore::GetMeta(const std::string& key) {
  std::string value;
  if (!meta_ || !meta_->GetValue(key, &value)) {
    return std::nullopt;
  }
  return value;
}

std::optional<Model> WorkspaceStore::Load() {
  if (!is_open()) {
    return std::nullopt;
  }
  Model model;
  {
    sql::Statement s(db_->GetUniqueStatement(
        "SELECT id, name, icon, light, pos, open_activities, "
        "selected_page_id FROM space"));
    while (s.Step()) {
      Space space;
      space.id = s.ColumnString(0);
      space.name = s.ColumnString(1);
      space.icon = s.ColumnString(2);
      space.light = static_cast<int>(s.ColumnInt64(3));
      space.pos = static_cast<int>(s.ColumnInt64(4));
      space.open_activities = JsonToList(s.ColumnString(5));
      space.selected_page_id = s.ColumnString(6);
      model.spaces[space.id] = std::move(space);
    }
    if (!s.Succeeded()) {
      return std::nullopt;
    }
  }
  {
    sql::Statement s(db_->GetUniqueStatement(
        "SELECT id, space_id, title, icon, status, current_path_id, note, "
        "collapsed, pos, created, updated, last_open, last_pause, done_at "
        "FROM activity"));
    while (s.Step()) {
      Activity a;
      a.id = s.ColumnString(0);
      a.space_id = s.ColumnString(1);
      a.title = s.ColumnString(2);
      a.icon = s.ColumnString(3);
      a.done = s.ColumnInt64(4) == 1;
      a.current_path_id = s.ColumnString(5);
      a.note = s.ColumnString(6);
      a.collapsed = s.ColumnBool(7);
      a.pos = static_cast<int>(s.ColumnInt64(8));
      a.created = s.ColumnInt64(9);
      a.updated = s.ColumnInt64(10);
      a.last_open = ColumnOptInt(s, 11);
      a.last_pause = ColumnOptInt(s, 12);
      a.done_at = ColumnOptInt(s, 13);
      model.activities[a.id] = std::move(a);
    }
    if (!s.Succeeded()) {
      return std::nullopt;
    }
  }
  {
    sql::Statement s(db_->GetUniqueStatement(
        "SELECT id, activity_id, parent_id, title, status, "
        "forked_from_page_id, pos FROM path"));
    while (s.Step()) {
      Path p;
      p.id = s.ColumnString(0);
      p.activity_id = s.ColumnString(1);
      p.parent_id = s.ColumnString(2);
      p.title = s.ColumnString(3);
      p.closed = s.ColumnInt64(4) == 1;
      p.forked_from_page_id = s.ColumnString(5);
      p.pos = static_cast<int>(s.ColumnInt64(6));
      model.paths[p.id] = std::move(p);
    }
    if (!s.Succeeded()) {
      return std::nullopt;
    }
  }
  {
    sql::Statement s(db_->GetUniqueStatement(
        "SELECT id, space_id, container, activity_id, path_id, kept, folder, "
        "pos, url, title, custom_name, nav_hash, was_live, opener_id, "
        "prior_container, prior_activity_id, created, updated, last_active, "
        "archived, use_days, last_use_day FROM page"));
    while (s.Step()) {
      Page p;
      p.id = s.ColumnString(0);
      p.space_id = s.ColumnString(1);
      const int64_t container = s.ColumnInt64(2);
      if (container < static_cast<int>(Container::kFavorite) ||
          container > static_cast<int>(Container::kArchive)) {
        continue;
      }
      p.container = static_cast<Container>(container);
      p.activity_id = s.ColumnString(3);
      p.path_id = s.ColumnString(4);
      p.kept = s.ColumnBool(5);
      p.folder = s.ColumnString(6);
      p.pos = static_cast<int>(s.ColumnInt64(7));
      p.url = s.ColumnString(8);
      p.title = s.ColumnString(9);
      p.custom_name = s.ColumnString(10);
      p.nav_hash = s.ColumnString(11);
      p.was_live = s.ColumnBool(12);
      p.opener_id = s.ColumnString(13);
      if (std::optional<int64_t> prior = ColumnOptInt(s, 14);
          prior && *prior >= static_cast<int>(Container::kFavorite) &&
          *prior <= static_cast<int>(Container::kArchive)) {
        p.prior_container = static_cast<Container>(*prior);
      }
      p.prior_activity_id = s.ColumnString(15);
      p.created = s.ColumnInt64(16);
      p.updated = s.ColumnInt64(17);
      p.last_active = s.ColumnInt64(18);
      p.archived = ColumnOptInt(s, 19);
      p.use_days = static_cast<int>(s.ColumnInt64(20));
      p.last_use_day = s.ColumnInt64(21);
      model.pages[p.id] = std::move(p);
    }
    if (!s.Succeeded()) {
      return std::nullopt;
    }
  }
  {
    sql::Statement s(db_->GetUniqueStatement(
        "SELECT activity_id, path_id, layout, ratio, start_page_id, "
        "end_page_id, focused FROM scene"));
    while (s.Step()) {
      Scene scene;
      const int64_t layout = s.ColumnInt64(2);
      scene.layout = layout >= 0 && layout <= 2 ? static_cast<Layout>(layout)
                                                : Layout::kSingle;
      scene.ratio = s.ColumnDouble(3);
      scene.start_page_id = s.ColumnString(4);
      scene.end_page_id = s.ColumnString(5);
      scene.focused = static_cast<int>(s.ColumnInt64(6));
      model.scenes[{s.ColumnString(0), s.ColumnString(1)}] = std::move(scene);
    }
    if (!s.Succeeded()) {
      return std::nullopt;
    }
  }
  return model;
}

bool WorkspaceStore::Write(const WriteBatch& batch) {
  if (!is_open()) {
    return false;
  }
  if (batch.empty()) {
    return true;
  }
  const int64_t now = base::Time::Now().ToDeltaSinceWindowsEpoch().InMicroseconds();
  sql::Transaction transaction(db_.get());
  if (!transaction.Begin()) {
    return false;
  }
  for (const Space& space : batch.spaces) {
    sql::Statement s(db_->GetCachedStatement(
        SQL_FROM_HERE,
        // Chromium's SQLite has no UPSERT; keep the first `created`.
        "INSERT OR REPLACE INTO space (id, name, icon, light, pos, "
        "open_activities, selected_page_id, created, updated) "
        "VALUES (?,?,?,?,?,?,?,COALESCE((SELECT created FROM space WHERE "
        "id=?1),?8),?9)"));
    s.BindString(0, space.id);
    s.BindString(1, space.name);
    s.BindString(2, space.icon);
    s.BindInt64(3, space.light);
    s.BindInt64(4, space.pos);
    s.BindString(5, ListToJson(space.open_activities));
    BindOptString(s, 6, space.selected_page_id);
    s.BindInt64(7, now);
    s.BindInt64(8, now);
    if (!s.Run()) {
      return false;
    }
  }
  for (const Activity& a : batch.activities) {
    sql::Statement s(db_->GetCachedStatement(
        SQL_FROM_HERE,
        "INSERT OR REPLACE INTO activity (id, space_id, title, icon, status, "
        "current_path_id, note, collapsed, pos, created, updated, last_open, "
        "last_pause, done_at) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?)"));
    s.BindString(0, a.id);
    s.BindString(1, a.space_id);
    s.BindString(2, a.title);
    s.BindString(3, a.icon);
    s.BindInt64(4, a.done ? 1 : 0);
    s.BindString(5, a.current_path_id);
    s.BindString(6, a.note);
    s.BindBool(7, a.collapsed);
    s.BindInt64(8, a.pos);
    s.BindInt64(9, a.created);
    s.BindInt64(10, a.updated);
    BindOptInt(s, 11, a.last_open);
    BindOptInt(s, 12, a.last_pause);
    BindOptInt(s, 13, a.done_at);
    if (!s.Run()) {
      return false;
    }
  }
  for (const Path& p : batch.paths) {
    sql::Statement s(db_->GetCachedStatement(
        SQL_FROM_HERE,
        "INSERT OR REPLACE INTO path (id, activity_id, parent_id, title, "
        "status, forked_from_page_id, pos, created, updated) "
        "VALUES (?,?,?,?,?,?,?,COALESCE((SELECT created FROM path WHERE "
        "id=?1),?8),?9)"));
    s.BindString(0, p.id);
    s.BindString(1, p.activity_id);
    BindOptString(s, 2, p.parent_id);
    s.BindString(3, p.title);
    s.BindInt64(4, p.closed ? 1 : 0);
    BindOptString(s, 5, p.forked_from_page_id);
    s.BindInt64(6, p.pos);
    s.BindInt64(7, now);
    s.BindInt64(8, now);
    if (!s.Run()) {
      return false;
    }
  }
  for (const Page& p : batch.pages) {
    sql::Statement s(db_->GetCachedStatement(
        SQL_FROM_HERE,
        "INSERT OR REPLACE INTO page (id, space_id, container, activity_id, "
        "path_id, kept, folder, pos, url, title, custom_name, nav_hash, "
        "was_live, opener_id, prior_container, prior_activity_id, created, "
        "updated, last_active, archived, use_days, last_use_day) "
        "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"));
    s.BindString(0, p.id);
    s.BindString(1, p.space_id);
    s.BindInt64(2, static_cast<int>(p.container));
    BindOptString(s, 3, p.activity_id);
    BindOptString(s, 4, p.path_id);
    s.BindBool(5, p.kept);
    s.BindString(6, p.folder);
    s.BindInt64(7, p.pos);
    s.BindString(8, p.url);
    s.BindString(9, p.title);
    s.BindString(10, p.custom_name);
    BindOptString(s, 11, p.nav_hash);
    s.BindBool(12, p.was_live);
    BindOptString(s, 13, p.opener_id);
    if (p.prior_container) {
      s.BindInt64(14, static_cast<int>(*p.prior_container));
    } else {
      s.BindNull(14);
    }
    BindOptString(s, 15, p.prior_activity_id);
    s.BindInt64(16, p.created);
    s.BindInt64(17, p.updated);
    s.BindInt64(18, p.last_active);
    BindOptInt(s, 19, p.archived);
    s.BindInt64(20, p.use_days);
    s.BindInt64(21, p.last_use_day);
    if (!s.Run()) {
      return false;
    }
  }
  for (const auto& [key, scene] : batch.scenes) {
    sql::Statement s(db_->GetCachedStatement(
        SQL_FROM_HERE,
        "INSERT OR REPLACE INTO scene (activity_id, path_id, layout, ratio, "
        "start_page_id, end_page_id, focused, updated) "
        "VALUES (?,?,?,?,?,?,?,?)"));
    s.BindString(0, key.first);
    s.BindString(1, key.second);
    s.BindInt64(2, static_cast<int>(scene.layout));
    s.BindDouble(3, scene.ratio);
    BindOptString(s, 4, scene.start_page_id);
    BindOptString(s, 5, scene.end_page_id);
    s.BindInt64(6, scene.focused);
    s.BindInt64(7, now);
    if (!s.Run()) {
      return false;
    }
  }
  if (!DeleteById(*db_, "DELETE FROM space WHERE id=?", batch.deleted_spaces) ||
      !DeleteById(*db_, "DELETE FROM activity WHERE id=?",
                  batch.deleted_activities) ||
      !DeleteById(*db_, "DELETE FROM path WHERE id=?", batch.deleted_paths) ||
      !DeleteById(*db_, "DELETE FROM page WHERE id=?", batch.deleted_pages)) {
    return false;
  }
  for (const auto& [activity, path] : batch.deleted_scenes) {
    sql::Statement s(db_->GetUniqueStatement(
        "DELETE FROM scene WHERE activity_id=? AND path_id=?"));
    s.BindString(0, activity);
    s.BindString(1, path);
    if (!s.Run()) {
      return false;
    }
  }
  auto put_blob = [&](const std::string& hash, const std::string& data) {
    sql::Statement s(db_->GetCachedStatement(
        SQL_FROM_HERE,
        "INSERT OR IGNORE INTO blob (hash, data, size) VALUES (?,?,?)"));
    s.BindString(0, hash);
    s.BindBlob(1, data);
    s.BindInt64(2, static_cast<int64_t>(data.size()));
    return s.Run();
  };
  for (const auto& [hash, data] : batch.blobs) {
    if (!put_blob(hash, data)) {
      return false;
    }
  }
  for (const WriteBatch::NewCheckpoint& c : batch.checkpoints) {
    const std::string body_hash = Sha256Hex(c.body);
    if (!put_blob(body_hash, c.body)) {
      return false;
    }
    sql::Statement s(db_->GetCachedStatement(
        SQL_FROM_HERE,
        "INSERT OR REPLACE INTO checkpoint (id, space_id, at, reason, label, "
        "body_hash, keep) VALUES (?,?,?,?,?,?,?)"));
    s.BindString(0, c.meta.id);
    s.BindString(1, c.space_id);
    s.BindInt64(2, c.meta.at);
    s.BindInt64(3, c.meta.reason);
    s.BindString(4, c.label);
    s.BindString(5, body_hash);
    s.BindBool(6, c.meta.keep);
    if (!s.Run()) {
      return false;
    }
    for (const std::string& ref : c.refs) {
      sql::Statement r(db_->GetCachedStatement(
          SQL_FROM_HERE,
          "INSERT OR IGNORE INTO checkpoint_ref (checkpoint_id, hash) "
          "VALUES (?,?)"));
      r.BindString(0, c.meta.id);
      r.BindString(1, ref);
      if (!r.Run()) {
        return false;
      }
    }
  }
  for (const std::string& id : batch.deleted_checkpoints) {
    for (base::cstring_view sql :
         {base::cstring_view("DELETE FROM checkpoint_ref WHERE checkpoint_id=?"),
          base::cstring_view("DELETE FROM checkpoint WHERE id=?")}) {
      sql::Statement s(db_->GetUniqueStatement(sql));
      s.BindString(0, id);
      if (!s.Run()) {
        return false;
      }
    }
  }
  for (const auto& [key, value] : batch.meta) {
    if (!meta_->SetValue(key, value)) {
      return false;
    }
  }
  for (const Evidence& e : batch.evidence) {
    sql::Statement s(db_->GetCachedStatement(
        SQL_FROM_HERE,
        "INSERT OR REPLACE INTO evidence (id, activity_id, path_id, page_id, "
        "url, title, quote, selector, conditions, note, captured, pos) "
        "VALUES (?,?,?,?,?,?,?,?,?,?,?,?)"));
    s.BindString(0, e.id);
    s.BindString(1, e.activity_id);
    s.BindString(2, e.path_id);
    BindOptString(s, 3, e.page_id);
    s.BindString(4, e.url);
    s.BindString(5, e.title);
    s.BindString(6, e.quote);
    s.BindString(7, e.selector);
    s.BindString(8, e.conditions);
    s.BindString(9, e.note);
    s.BindInt64(10, e.captured);
    s.BindInt64(11, e.pos);
    if (!s.Run()) {
      return false;
    }
  }
  if (!DeleteById(*db_, "DELETE FROM evidence WHERE id = ?",
                  batch.deleted_evidence)) {
    return false;
  }
  if (batch.clear_events && !db_->Execute("DELETE FROM event")) {
    return false;
  }
  if (batch.drop_events_before > 0) {
    sql::Statement s(db_->GetCachedStatement(
        SQL_FROM_HERE, "DELETE FROM event WHERE at < ?"));
    s.BindInt64(0, batch.drop_events_before);
    if (!s.Run()) {
      return false;
    }
  }
  for (const ready::Event& e : batch.events) {
    sql::Statement s(db_->GetCachedStatement(
        SQL_FROM_HERE,
        "INSERT INTO event (at, kind, activity_id, space_id) VALUES (?,?,?,?)"));
    s.BindInt64(0, e.at);
    s.BindInt64(1, e.kind);
    BindOptString(s, 2, e.activity);
    BindOptString(s, 3, e.space);
    if (!s.Run()) {
      return false;
    }
  }
  for (const Recipe& r : batch.recipes) {
    sql::Statement s(db_->GetCachedStatement(
        SQL_FROM_HERE,
        "INSERT OR REPLACE INTO recipe (id, name, icon, body, created, "
        "updated) VALUES (?,?,?,?,?,?)"));
    s.BindString(0, r.id);
    s.BindString(1, r.name);
    s.BindString(2, r.icon);
    s.BindString(3, r.body);
    s.BindInt64(4, r.created);
    s.BindInt64(5, r.updated);
    if (!s.Run()) {
      return false;
    }
  }
  if (!DeleteById(*db_, "DELETE FROM recipe WHERE id = ?",
                  batch.deleted_recipes)) {
    return false;
  }
  if (batch.clear_trails && !db_->Execute("DELETE FROM trail_edge")) {
    return false;
  }
  for (const TrailEdge& edge : batch.trail_edges) {
    sql::Statement s(db_->GetCachedStatement(
        SQL_FROM_HERE,
        "INSERT OR REPLACE INTO trail_edge (from_key, to_key, weight, count, "
        "last) VALUES (?,?,?,?,?)"));
    s.BindString(0, edge.from);
    s.BindString(1, edge.to);
    s.BindDouble(2, edge.weight);
    s.BindInt64(3, edge.count);
    s.BindInt64(4, edge.last);
    if (!s.Run()) {
      return false;
    }
  }
  for (const TrailKey& key : batch.deleted_trail_edges) {
    sql::Statement s(db_->GetCachedStatement(
        SQL_FROM_HERE,
        "DELETE FROM trail_edge WHERE from_key = ? AND to_key = ?"));
    s.BindString(0, key.first);
    s.BindString(1, key.second);
    if (!s.Run()) {
      return false;
    }
  }
  return transaction.Commit();
}

std::optional<std::vector<ready::Event>> WorkspaceStore::LoadEvents(
    int64_t since) {
  if (!is_open()) {
    return std::nullopt;
  }
  sql::Statement s(db_->GetUniqueStatement(
      "SELECT at, kind, activity_id, space_id FROM event WHERE at >= ? "
      "ORDER BY at, id"));
  s.BindInt64(0, since);
  std::vector<ready::Event> events;
  while (s.Step()) {
    ready::Event e;
    e.at = s.ColumnInt64(0);
    e.kind = static_cast<int>(s.ColumnInt64(1));
    e.activity = s.ColumnString(2);
    e.space = s.ColumnString(3);
    events.push_back(std::move(e));
  }
  if (!s.Succeeded()) {
    return std::nullopt;
  }
  return events;
}

std::optional<std::vector<Recipe>> WorkspaceStore::LoadRecipes() {
  if (!is_open()) {
    return std::nullopt;
  }
  sql::Statement s(db_->GetUniqueStatement(
      "SELECT id, name, icon, body, created, updated FROM recipe "
      "ORDER BY updated DESC"));
  std::vector<Recipe> recipes;
  while (s.Step()) {
    Recipe r;
    r.id = s.ColumnString(0);
    r.name = s.ColumnString(1);
    r.icon = s.ColumnString(2);
    r.body = s.ColumnString(3);
    r.created = s.ColumnInt64(4);
    r.updated = s.ColumnInt64(5);
    recipes.push_back(std::move(r));
  }
  if (!s.Succeeded()) {
    return std::nullopt;
  }
  return recipes;
}

std::optional<std::vector<TrailEdge>> WorkspaceStore::LoadTrails() {
  if (!is_open()) {
    return std::nullopt;
  }
  sql::Statement s(db_->GetUniqueStatement(
      "SELECT from_key, to_key, weight, count, last FROM trail_edge"));
  std::vector<TrailEdge> edges;
  while (s.Step()) {
    TrailEdge edge;
    edge.from = s.ColumnString(0);
    edge.to = s.ColumnString(1);
    edge.weight = s.ColumnDouble(2);
    edge.count = static_cast<int>(s.ColumnInt64(3));
    edge.last = s.ColumnInt64(4);
    edges.push_back(std::move(edge));
  }
  if (!s.Succeeded()) {
    return std::nullopt;
  }
  return edges;
}

std::optional<std::vector<Evidence>> WorkspaceStore::LoadEvidence() {
  if (!is_open()) {
    return std::nullopt;
  }
  sql::Statement s(db_->GetUniqueStatement(
      "SELECT id, activity_id, path_id, page_id, url, title, quote, selector, "
      "conditions, note, captured, pos FROM evidence "
      "ORDER BY activity_id, path_id, pos"));
  std::vector<Evidence> rows;
  while (s.Step()) {
    Evidence e;
    e.id = s.ColumnString(0);
    e.activity_id = s.ColumnString(1);
    e.path_id = s.ColumnString(2);
    e.page_id = s.ColumnString(3);
    e.url = s.ColumnString(4);
    e.title = s.ColumnString(5);
    e.quote = s.ColumnString(6);
    e.selector = s.ColumnString(7);
    e.conditions = s.ColumnString(8);
    e.note = s.ColumnString(9);
    e.captured = s.ColumnInt64(10);
    e.pos = static_cast<int>(s.ColumnInt64(11));
    rows.push_back(std::move(e));
  }
  if (!s.Succeeded()) {
    return std::nullopt;
  }
  return rows;
}

std::optional<std::string> WorkspaceStore::GetBlob(const std::string& hash) {
  if (!is_open()) {
    return std::nullopt;
  }
  sql::Statement s(
      db_->GetCachedStatement(SQL_FROM_HERE, "SELECT data FROM blob WHERE hash=?"));
  s.BindString(0, hash);
  if (!s.Step()) {
    return std::nullopt;
  }
  return s.ColumnBlobAsString(0);
}

std::vector<CheckpointRow> WorkspaceStore::ListCheckpoints(
    const std::string& space_id) {
  std::vector<CheckpointRow> rows;
  if (!is_open()) {
    return rows;
  }
  sql::Statement s(db_->GetUniqueStatement(
      "SELECT id, at, reason, keep, label, body_hash FROM checkpoint "
      "WHERE space_id=? ORDER BY at DESC"));
  s.BindString(0, space_id);
  while (s.Step()) {
    CheckpointRow row;
    row.meta.id = s.ColumnString(0);
    row.meta.at = s.ColumnInt64(1);
    row.meta.reason = static_cast<int>(s.ColumnInt64(2));
    row.meta.keep = s.ColumnBool(3);
    row.space_id = space_id;
    row.label = s.ColumnString(4);
    row.body_hash = s.ColumnString(5);
    rows.push_back(std::move(row));
  }
  return rows;
}

bool WorkspaceStore::SetCheckpointKeep(const std::string& id, bool keep) {
  if (!is_open()) {
    return false;
  }
  sql::Statement s(
      db_->GetUniqueStatement("UPDATE checkpoint SET keep=? WHERE id=?"));
  s.BindBool(0, keep);
  s.BindString(1, id);
  return s.Run();
}

int WorkspaceStore::CollectGarbage(
    int64_t archive_cutoff,
    const std::vector<std::string>& drop_checkpoints) {
  if (!is_open()) {
    return 0;
  }
  sql::Transaction transaction(db_.get());
  if (!transaction.Begin()) {
    return 0;
  }
  int removed = 0;
  if (archive_cutoff > 0) {
    sql::Statement s(db_->GetUniqueStatement(
        "DELETE FROM page WHERE container=? AND archived IS NOT NULL AND "
        "archived < ?"));
    s.BindInt64(0, static_cast<int>(Container::kArchive));
    s.BindInt64(1, archive_cutoff);
    if (!s.Run()) {
      return 0;
    }
    removed += db_->GetLastChangeCount();
  }
  for (const std::string& id : drop_checkpoints) {
    for (base::cstring_view sql :
         {base::cstring_view("DELETE FROM checkpoint_ref WHERE checkpoint_id=?"),
          base::cstring_view("DELETE FROM checkpoint WHERE id=?")}) {
      sql::Statement s(db_->GetUniqueStatement(sql));
      s.BindString(0, id);
      if (!s.Run()) {
        return 0;
      }
    }
    removed += 1;
  }
  sql::Statement blobs(db_->GetUniqueStatement(
      "DELETE FROM blob WHERE hash NOT IN ("
      "SELECT nav_hash FROM page WHERE nav_hash IS NOT NULL "
      "UNION SELECT hash FROM checkpoint_ref "
      "UNION SELECT body_hash FROM checkpoint)"));
  if (!blobs.Run()) {
    return 0;
  }
  removed += db_->GetLastChangeCount();
  return transaction.Commit() ? removed : 0;
}

bool WorkspaceStore::Backup(const base::FilePath& path) {
  if (!is_open()) {
    return false;
  }
  const base::FilePath temp = path.AddExtensionASCII("tmp");
  base::DeleteFile(temp);
  sql::Statement s(db_->GetUniqueStatement("VACUUM INTO ?"));
  s.BindString(0, temp.AsUTF8Unsafe());
  if (!s.Run()) {
    base::DeleteFile(temp);
    return false;
  }
  return base::ReplaceFile(temp, path, nullptr);
}

int WorkspaceStore::CountRowsForTesting(const std::string& table) {
  sql::Statement s(
      db_->GetUniqueStatement(base::StrCat({"SELECT COUNT(*) FROM ", table})));
  return s.Step() ? static_cast<int>(s.ColumnInt64(0)) : -1;
}

bool WorkspaceStore::ExecuteForTesting(const std::string& sql) {
  return db_->Execute(sql);
}

}  // namespace mori::workspace

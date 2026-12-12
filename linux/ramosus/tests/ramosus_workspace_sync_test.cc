// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Workspace Sync: projection and merge (NEXT_GEN_SPEC 10.1).

#include "chrome/browser/ui/views/ramosus/ramosus_workspace_sync_core.h"

#include <iostream>

#include "base/check.h"
#include "base/check_op.h"

namespace {
using namespace mori::workspace;
using namespace mori::workspace::wsync;

constexpr int64_t kNow = 1000000;

void MustApply(Model& model, const Op& op) {
  ApplyResult result = Apply(model, op, kNow);
  CHECK(result.ok) << result.error;
}

// A device with a Space, an Activity (Main + one path), pages and Later.
Model DeviceA() {
  Model model;
  Space space;
  space.id = "home";
  space.name = "Home";
  model.spaces["home"] = space;
  Space work = space;
  work.id = "work";
  work.name = "Work";
  work.pos = 1;
  model.spaces["work"] = work;
  CreateActivity create;
  create.id = "mac";
  create.space = "home";
  create.title = "Mac";
  MustApply(model, create);
  CreatePath path;
  path.id = "mac.mini";
  path.activity = "mac";
  path.parent = "mac.main";
  path.title = "Mac mini";
  MustApply(model, path);
  RestoreRecords pages;
  auto page = [&](std::string id, Container c, std::string activity,
                  std::string path_id, int pos, bool kept) {
    Page p;
    p.id = id;
    p.space_id = "home";
    p.container = c;
    p.activity_id = activity;
    p.path_id = path_id;
    p.pos = pos;
    p.kept = kept;
    p.url = "https://ex.com/" + id;
    p.title = id;
    p.nav_hash = "n-" + id;
    pages.pages.push_back(p);
  };
  page("site", Container::kActivity, "mac", "mac.main", 0, true);
  page("review", Container::kActivity, "mac", "mac.main", 1, false);
  page("mini", Container::kActivity, "mac", "mac.mini", 0, true);
  page("later1", Container::kLater, "", "", 0, false);
  page("later2", Container::kLater, "", "", 1, false);
  page("today", Container::kRecent, "", "", 0, false);
  MustApply(model, pages);
  CHECK(Validate(model).empty()) << Validate(model).front();
  return model;
}

std::map<std::string, Changes> AsChanges(const Model& model) {
  std::map<std::string, Changes> all;
  auto put = [&](const char* name, const Items& items) {
    for (const auto& [id, value] : items) {
      all[name][id] = value.Clone();
    }
  };
  put(kSpaces, SpaceItems(model));
  put(kActivities, ActivityItems(model));
  put(kPaths, PathItems(model));
  put(kPages, PageItems(model));
  put(kScenes, SceneItems(model));
  return all;
}

void Projection() {
  const Model a = DeviceA();
  const Items pages = PageItems(a);
  // Today does not sync; Activity and Later pages do, with their order.
  CHECK(!pages.contains("today"));
  CHECK_EQ(pages.size(), 5u);
  CHECK_EQ(*pages.at("review").GetDict().FindString("prev"), "site");
  CHECK_EQ(*pages.at("site").GetDict().FindString("prev"), "");
  CHECK_EQ(*pages.at("later2").GetDict().FindString("prev"), "later1");
  CHECK_EQ(*pages.at("later1").GetDict().FindString("container"), "later");
  CHECK_EQ(*SpaceItems(a).at("work").GetDict().FindString("prev"), "home");
  CHECK_EQ(*PathItems(a).at("mac.mini").GetDict().FindString("parent"),
           "mac.main");
  // file: pages never leave the device.
  Model b = a;
  b.pages["site"].url = "file:///Users/me/secret.html";
  CHECK(!PageItems(b).contains("site"));
}

// Everything from A arrives on an empty B (spaces come through the Space
// store, so B starts with them), and B then lists exactly the same items.
void RoundTrip() {
  const Model a = DeviceA();
  Model b;
  b.spaces = a.spaces;
  std::map<std::string, Changes> changes = AsChanges(a);
  changes.erase(kSpaces);
  MergeResult merged = Merge(b, changes, Local());
  CHECK(merged.records);
  CHECK_EQ(merged.needs_navigation.size(), 5u);
  FillNavigation(merged, [](const Page& page) { return "one-" + page.id; });
  MustApply(b, *merged.records);
  CHECK(Validate(b).empty()) << Validate(b).front();
  CHECK_EQ(b.pages["later1"].nav_hash, "one-later1");
  CHECK(ActivityItems(b) == ActivityItems(a));
  CHECK(PathItems(b) == PathItems(a));
  CHECK(PageItems(b) == PageItems(a));
  CHECK(!b.pages["site"].was_live);  // Saved, no tab (rule 2).
  // Merging the same again changes nothing.
  CHECK(!Merge(b, changes, Local()).records);
}

void LiveTabsAreSafe() {
  Model b = DeviceA();
  Local local;
  local.live_pages = {"site", "review"};
  local.open_activities = {"mac"};
  // Elsewhere: "site" renamed and moved to the path; "review" deleted.
  std::map<std::string, Changes> changes;
  base::DictValue moved = PageItems(b).at("site").GetDict().Clone();
  moved.Set("path", "mac.mini");
  moved.Set("url", "https://elsewhere.example/");
  changes[kPages]["site"] = base::Value(std::move(moved));
  changes[kPages]["review"] = std::nullopt;
  MergeResult merged = Merge(b, changes, local);
  CHECK(merged.records);
  MustApply(b, *merged.records);
  CHECK(Validate(b).empty()) << Validate(b).front();
  // The live tab's page keeps its place and URL (rules 1, 4) ...
  CHECK_EQ(b.pages["site"].path_id, "mac.main");
  CHECK_EQ(b.pages["site"].url, "https://ex.com/site");
  // ... and the deleted live page stays, back in Today, first (rule 3).
  CHECK(b.pages["review"].container == Container::kRecent);
  CHECK_EQ(b.pages["review"].pos, 0);
  CHECK_EQ(b.pages["today"].pos, 1);
  CHECK(merged.unbound_pages == std::vector<std::string>{"review"});
}

void DeletingAnOpenActivity() {
  Model b = DeviceA();
  Local local;
  local.live_pages = {"site"};
  local.open_activities = {"mac"};
  std::map<std::string, Changes> changes;
  changes[kActivities]["mac"] = std::nullopt;
  changes[kPaths]["mac.main"] = std::nullopt;
  changes[kPaths]["mac.mini"] = std::nullopt;
  MergeResult merged = Merge(b, changes, local);
  CHECK(merged.deleted_open_activities == std::vector<std::string>{"mac"});
  MustApply(b, *merged.records);
  CHECK(Validate(b).empty()) << Validate(b).front();
  CHECK(!b.activities.contains("mac"));
  CHECK(b.pages["site"].container == Container::kRecent);  // The tab stays.
  CHECK(!b.pages.contains("review"));  // Saved pages go with the Activity.
  CHECK(!b.pages.contains("mini"));
}

void Order() {
  Model b = DeviceA();
  // Elsewhere, "review" was moved before "site".
  std::map<std::string, Changes> changes;
  base::DictValue review = PageItems(b).at("review").GetDict().Clone();
  review.Set("prev", "");
  base::DictValue site = PageItems(b).at("site").GetDict().Clone();
  site.Set("prev", "review");
  changes[kPages]["review"] = base::Value(std::move(review));
  changes[kPages]["site"] = base::Value(std::move(site));
  MustApply(b, *Merge(b, changes, Local()).records);
  CHECK_EQ(b.pages["review"].pos, 0);
  CHECK_EQ(b.pages["site"].pos, 1);
}

void OneHome() {
  // Two devices each made "Home" with their own id.
  Changes remote;
  remote["remote-home"] =
      base::Value(base::DictValue().Set("name", "Home").Set("prev", ""));
  remote["remote-work"] =
      base::Value(base::DictValue().Set("name", "Work").Set("prev", ""));
  std::map<std::string, std::string> adopt =
      SpacesToAdopt({{"home", "Home"}, {"play", "Play"}}, remote, {});
  CHECK_EQ(adopt.size(), 1u);
  CHECK_EQ(adopt["home"], "remote-home");
  // A Space that synced before keeps its id.
  CHECK(SpacesToAdopt({{"home", "Home"}}, remote, {"home"}).empty());
  // The rename moves its Activities and pages along.
  Model a = DeviceA();
  MustApply(a, RenameSpace(a, "home", "remote-home"));
  CHECK(Validate(a).empty()) << Validate(a).front();
  CHECK_EQ(a.activities["mac"].space_id, "remote-home");
  CHECK_EQ(a.pages["today"].space_id, "remote-home");
  CHECK(!a.spaces.contains("home"));
}

}  // namespace

int main() {
  Projection();
  RoundTrip();
  LiveTabsAreSafe();
  DeletingAnOpenActivity();
  Order();
  OneHome();
  std::cout << "Workspace Sync regressions passed\n";
}

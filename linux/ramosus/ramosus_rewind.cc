// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_rewind.h"

#include <map>
#include <set>
#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/time_formatting.h"
#include "base/json/json_reader.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/ramosus/ramosus_activities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_folders.h"
#include "chrome/browser/ui/views/ramosus/ramosus_page_binding.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace_core.h"

namespace mori {

namespace {

using workspace::Container;
using workspace::Page;

constexpr size_t kResumeLimit = 12;

WorkspaceService* ServiceFor(BrowserWindowInterface* browser) {
  WorkspaceService* service =
      browser ? WorkspaceService::For(browser->GetProfile()) : nullptr;
  return service && service->loaded() ? service : nullptr;
}

int64_t Now() {
  return base::Time::Now().ToDeltaSinceWindowsEpoch().InMicroseconds();
}

std::string NewId() {
  return base::Uuid::GenerateRandomV4().AsLowercaseString();
}

// A page as the checkpoint body has it.
struct ThenPage {
  std::string id, activity, path, folder, url, title, name, nav;
  int container = 0;
  int pos = 0;
  bool kept = false;
  bool live = false;
};

struct ThenActivity {
  std::string id, title, icon, current_path;
  bool done = false;
};

struct Then {
  base::DictValue body;
  std::vector<ThenPage> pages;
  std::vector<ThenActivity> activities;
  std::vector<std::string> open_activities;
};

std::optional<Then> Parse(const std::string& json) {
  std::optional<base::DictValue> body =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  if (!body) {
    return std::nullopt;
  }
  Then then;
  auto str = [](const base::DictValue& d, const char* key) {
    const std::string* v = d.FindString(key);
    return v ? *v : std::string();
  };
  if (const base::ListValue* pages = body->FindList("pages")) {
    for (const base::Value& value : *pages) {
      const base::DictValue* d = value.GetIfDict();
      if (!d) {
        continue;
      }
      ThenPage p;
      p.id = str(*d, "id");
      p.container = d->FindInt("container").value_or(0);
      p.activity = str(*d, "activity");
      p.path = str(*d, "path");
      p.kept = d->FindBool("kept").value_or(false);
      p.folder = str(*d, "folder");
      p.pos = d->FindInt("pos").value_or(0);
      p.url = str(*d, "url");
      p.title = str(*d, "title");
      p.name = str(*d, "name");
      p.nav = str(*d, "nav");
      p.live = d->FindBool("live").value_or(false);
      if (!p.id.empty() && !p.url.empty()) {
        then.pages.push_back(std::move(p));
      }
    }
  }
  if (const base::ListValue* list = body->FindList("activities")) {
    for (const base::Value& value : *list) {
      const base::DictValue* d = value.GetIfDict();
      if (!d) {
        continue;
      }
      ThenActivity a;
      a.id = str(*d, "id");
      a.title = str(*d, "title");
      a.icon = str(*d, "icon");
      a.current_path = str(*d, "current_path");
      a.done = d->FindInt("status").value_or(0) == 1;
      then.activities.push_back(std::move(a));
    }
  }
  if (const base::ListValue* open = body->FindList("open_activities")) {
    for (const base::Value& value : *open) {
      if (value.is_string()) {
        then.open_activities.push_back(value.GetString());
      }
    }
  }
  then.body = std::move(*body);
  return then;
}

std::string WhereOf(const workspace::Model& model,
                    int container,
                    const std::string& activity,
                    const std::vector<ThenActivity>* then_activities) {
  switch (static_cast<Container>(container)) {
    case Container::kFavorite:
      return "Favorites";
    case Container::kPinned:
      return "Pinned";
    case Container::kRecent:
      return "Today";
    case Container::kLater:
      return "Later";
    case Container::kArchive:
      return "Archive";
    case Container::kActivity: {
      if (auto it = model.activities.find(activity);
          it != model.activities.end()) {
        return it->second.title;
      }
      if (then_activities) {
        for (const ThenActivity& a : *then_activities) {
          if (a.id == activity) {
            return a.title;
          }
        }
      }
      return "An Activity";
    }
  }
  return std::string();
}

// Loads a checkpoint body and runs `then` with it parsed.
void WithThen(BrowserWindowInterface* browser,
              const RewindPoint& point,
              base::OnceCallback<void(BrowserWindowInterface*,
                                      WorkspaceService*,
                                      std::optional<Then>)> then) {
  WorkspaceService* service = ServiceFor(browser);
  if (!service) {
    return;
  }
  service->LoadCheckpointBody(
      point.body_hash,
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak,
             base::OnceCallback<void(BrowserWindowInterface*,
                                     WorkspaceService*, std::optional<Then>)>
                 then,
             std::optional<std::string> body) {
            BrowserWindowInterface* browser = weak.get();
            WorkspaceService* service = ServiceFor(browser);
            if (!service) {
              return;
            }
            std::move(then).Run(browser, service,
                                body ? Parse(*body) : std::nullopt);
          },
          browser->GetWeakPtr(), std::move(then)));
}

std::u16string When(int64_t at) {
  return base::TimeFormatShortDateAndTime(
      base::Time::FromDeltaSinceWindowsEpoch(base::Microseconds(at)));
}

}  // namespace

void ListRewindPoints(BrowserWindowInterface* browser,
                      base::OnceCallback<void(std::vector<RewindPoint>)> done) {
  WorkspaceService* service = ServiceFor(browser);
  const std::string space = WorkspaceSpaceOf(browser);
  if (!service || space.empty()) {
    std::move(done).Run({});
    return;
  }
  service->ListCheckpoints(
      space,
      base::BindOnce(
          [](base::OnceCallback<void(std::vector<RewindPoint>)> done,
             std::vector<workspace::CheckpointRow> rows) {
            std::vector<RewindPoint> points;
            for (const workspace::CheckpointRow& row : rows) {
              RewindPoint point;
              point.id = row.meta.id;
              point.at = row.meta.at;
              point.reason = row.meta.reason;
              point.keep = row.meta.keep;
              point.label = row.label;
              point.body_hash = row.body_hash;
              points.push_back(std::move(point));
            }
            std::move(done).Run(std::move(points));
          },
          std::move(done)));
}

void PreviewRewindPoint(
    BrowserWindowInterface* browser,
    const RewindPoint& point,
    base::OnceCallback<void(std::optional<RewindPreview>)> done) {
  WithThen(
      browser, point,
      base::BindOnce(
          [](base::OnceCallback<void(std::optional<RewindPreview>)> done,
             BrowserWindowInterface* browser, WorkspaceService* service,
             std::optional<Then> then) {
            if (!then) {
              std::move(done).Run(std::nullopt);
              return;
            }
            const workspace::Model& model = service->model();
            const workspace::CheckpointDiff diff = workspace::Diff(
                then->body, model, WorkspaceSpaceOf(browser));
            std::map<std::string, const ThenPage*> by_id;
            for (const ThenPage& page : then->pages) {
              by_id[page.id] = &page;
            }
            RewindPreview preview;
            for (const std::string& id : diff.gone) {
              if (auto it = by_id.find(id); it != by_id.end()) {
                preview.gone.push_back(
                    {id, it->second->title, it->second->url,
                     WhereOf(model, it->second->container,
                             it->second->activity, &then->activities)});
              }
            }
            auto now_page = [&](const std::string& id) {
              auto it = model.pages.find(id);
              if (it == model.pages.end()) {
                return RewindPage{id, std::string(), std::string(),
                                  std::string()};
              }
              return RewindPage{
                  id, it->second.title, it->second.url,
                  WhereOf(model, static_cast<int>(it->second.container),
                          it->second.activity_id, nullptr)};
            };
            for (const std::string& id : diff.added) {
              preview.added.push_back(now_page(id));
            }
            for (const std::string& id : diff.moved) {
              preview.moved.push_back(now_page(id));
            }
            std::move(done).Run(std::move(preview));
          },
          std::move(done)));
}

void OpenRewindPointAsActivity(BrowserWindowInterface* browser,
                               const RewindPoint& point,
                               const std::string& activity_id) {
  WithThen(
      browser, point,
      base::BindOnce(
          [](RewindPoint point, std::string activity_id,
             BrowserWindowInterface* browser, WorkspaceService* service,
             std::optional<Then> then) {
            if (!then) {
              ShowToast(browser, u"That point can't be read");
              return;
            }
            const std::string space = WorkspaceSpaceOf(browser);
            // Its name: the Activity's (or the Space's) and the time.
            std::string base_name;
            for (const ThenActivity& a : then->activities) {
              if (a.id == activity_id) {
                base_name = a.title;
              }
            }
            if (base_name.empty()) {
              if (auto it = service->model().spaces.find(space);
                  it != service->model().spaces.end()) {
                base_name = it->second.name;
              }
            }
            workspace::CreateActivity create;
            create.id = NewId();
            create.space = space;
            create.title = base_name + " (" +
                           base::UTF16ToUTF8(When(point.at)) + ")";
            create.icon = "rotate-ccw";
            if (!service->Apply(create, browser, "Opened a Rewind point")
                     .ok) {
              return;
            }
            const std::string path = create.id + ".main";
            workspace::RestoreRecords records;
            bool any_live = false;
            for (const ThenPage& p : then->pages) {
              const bool wanted =
                  activity_id.empty()
                      ? (p.container == static_cast<int>(Container::kRecent) ||
                         p.container == static_cast<int>(Container::kActivity))
                      : p.activity == activity_id;
              if (!wanted) {
                continue;
              }
              Page page;
              page.id = NewId();
              page.space_id = space;
              page.container = Container::kActivity;
              page.activity_id = create.id;
              page.path_id = path;
              page.kept = p.kept;
              page.pos = static_cast<int>(records.pages.size());
              page.url = p.url;
              page.title = p.title;
              page.custom_name = p.name;
              page.nav_hash = p.nav;
              page.was_live = p.live;
              page.created = page.updated = page.last_active = Now();
              any_live |= p.live;
              records.pages.push_back(std::move(page));
            }
            // Nothing was a tab then: open the first few.
            if (!any_live) {
              for (size_t i = 0; i < records.pages.size() && i < kResumeLimit;
                   ++i) {
                records.pages[i].was_live = true;
              }
            }
            if (!records.pages.empty() && !service->Apply(records).ok) {
              ShowToast(browser, u"Couldn't open that point");
              return;
            }
            ResumeActivity(browser, create.id);
          },
          point, activity_id));
}

void RestoreRewindPages(BrowserWindowInterface* browser,
                        const RewindPoint& point,
                        const std::vector<std::string>& page_ids) {
  WithThen(
      browser, point,
      base::BindOnce(
          [](std::vector<std::string> ids, BrowserWindowInterface* browser,
             WorkspaceService* service, std::optional<Then> then) {
            if (!then) {
              return;
            }
            const workspace::Model& model = service->model();
            std::set<std::string> wanted(ids.begin(), ids.end());
            std::vector<workspace::Op> ops;
            std::vector<std::string> to_open;
            for (const ThenPage& p : then->pages) {
              if (!wanted.contains(p.id)) {
                continue;
              }
              // To its place if that still exists, else Today.
              Container target = static_cast<Container>(p.container);
              std::string activity = p.activity;
              if (target == Container::kActivity &&
                  !model.activities.contains(activity)) {
                target = Container::kRecent;
                activity.clear();
              }
              if (target == Container::kPinned ||
                  target == Container::kFavorite) {
                target = Container::kRecent;
              }
              auto it = model.pages.find(p.id);
              if (it != model.pages.end() &&
                  (it->second.container == Container::kArchive ||
                   it->second.container == Container::kLater)) {
                workspace::RestorePage restore;
                restore.page = p.id;
                restore.container = target;
                restore.activity = activity;
                restore.kept = target == Container::kActivity && p.kept;
                ops.push_back(restore);
              } else if (it == model.pages.end()) {
                // Purged since: the record comes back (in the Archive
                // first, then to its place).
                workspace::RestoreRecords records;
                Page page;
                page.id = p.id;
                page.space_id = WorkspaceSpaceOf(browser);
                page.container = Container::kArchive;
                page.url = p.url;
                page.title = p.title;
                page.custom_name = p.name;
                page.nav_hash =
                    p.nav.empty()
                        ? service->SaveNavigation(WorkspaceService::SingleEntry(
                              p.url, base::UTF8ToUTF16(p.title)))
                        : p.nav;
                page.archived = Now();
                int count = 0;
                for (const auto& [other_id, other] : model.pages) {
                  if (other.container == Container::kArchive &&
                      other.space_id == page.space_id) {
                    ++count;
                  }
                }
                page.pos = count;
                page.created = page.updated = page.last_active = Now();
                records.pages.push_back(page);
                ops.push_back(records);
                workspace::RestorePage restore;
                restore.page = p.id;
                restore.container = target;
                restore.activity = activity;
                restore.kept = target == Container::kActivity && p.kept;
                ops.push_back(restore);
              }
              if (target == Container::kRecent) {
                to_open.push_back(p.id);
              }
            }
            if (ops.empty()) {
              return;
            }
            if (!service->ApplyAll(ops, browser, "Brought pages back")) {
              ShowToast(browser, u"Couldn't bring those pages back");
              return;
            }
            // Today is tabs: open the pages that went there.
            for (const std::string& id : to_open) {
              OpenSavedPage(browser, id, /*foreground=*/false);
            }
            RefreshSidebarRows();
          },
          page_ids));
}

void PromptRestoreRewindPointHere(BrowserWindowInterface* browser,
                                  const RewindPoint& point) {
  ShowConfirmDialog(
      browser, u"Restore this Space to " + When(point.at) + u"?",
      u"Activities, Today and Later go back to how they were. Open tabs stay "
      u"open; anything else that's new moves to the Archive. You can rewind "
      u"this too.",
      u"Restore",
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak, RewindPoint point) {
            BrowserWindowInterface* browser = weak.get();
            WorkspaceService* service = ServiceFor(browser);
            if (!service) {
              return;
            }
            service->Checkpoint(WorkspaceSpaceOf(browser),
                                WorkspaceService::kReasonBeforeRewind,
                                "Before restoring " +
                                    base::UTF16ToUTF8(When(point.at)));
            WithThen(
                browser, point,
                base::BindOnce([](RewindPoint point,
                                  BrowserWindowInterface* browser,
                                  WorkspaceService* service,
                                  std::optional<Then> then) {
                  if (!then) {
                    ShowToast(browser, u"That point can't be read");
                    return;
                  }
                  const workspace::Model& model = service->model();
                  const std::string space = WorkspaceSpaceOf(browser);
                  std::vector<workspace::Op> ops;
                  // Activities the point had that are gone now.
                  for (const ThenActivity& a : then->activities) {
                    if (!model.activities.contains(a.id)) {
                      workspace::CreateActivity create;
                      create.id = a.id;
                      create.space = space;
                      create.title = a.title;
                      create.icon = a.icon;
                      create.path_id = a.current_path;
                      ops.push_back(create);
                    }
                  }
                  // Pages of the point that still exist go back in place.
                  std::set<std::string> then_ids;
                  std::vector<std::string> gone;
                  for (const ThenPage& p : then->pages) {
                    then_ids.insert(p.id);
                    const Container target = static_cast<Container>(p.container);
                    if (target == Container::kPinned ||
                        target == Container::kFavorite) {
                      continue;
                    }
                    auto it = model.pages.find(p.id);
                    if (it == model.pages.end()) {
                      gone.push_back(p.id);
                      continue;
                    }
                    if (it->second.container == Container::kArchive ||
                        it->second.container == Container::kLater) {
                      if (target == Container::kLater &&
                          it->second.container == Container::kLater) {
                        continue;
                      }
                      workspace::RestorePage restore;
                      restore.page = p.id;
                      restore.container = target;
                      restore.activity = p.activity;
                      restore.kept = p.kept;
                      ops.push_back(restore);
                    } else if (it->second.container != target ||
                               it->second.activity_id != p.activity ||
                               it->second.kept != p.kept) {
                      if (target == Container::kLater &&
                          it->second.nav_hash.empty()) {
                        continue;  // a live tab: leave it where it is
                      }
                      workspace::MovePage move;
                      move.page = p.id;
                      move.container = target;
                      move.activity = p.activity;
                      move.kept = p.kept;
                      ops.push_back(move);
                    }
                  }
                  // What is new since: tabs stay (Today), the rest is
                  // archived.
                  std::vector<std::string> archive;
                  for (const auto& [id, page] : model.pages) {
                    if (page.space_id != space || then_ids.contains(id)) {
                      continue;
                    }
                    if (page.container != Container::kActivity &&
                        page.container != Container::kLater &&
                        page.container != Container::kRecent) {
                      continue;
                    }
                    const bool live = TabForPage(browser->GetProfile(), id);
                    if (live) {
                      if (page.container != Container::kRecent) {
                        workspace::MovePage move;
                        move.page = id;
                        move.container = Container::kRecent;
                        ops.push_back(move);
                      }
                    } else if (!page.nav_hash.empty()) {
                      archive.push_back(id);
                    }
                  }
                  if (!archive.empty()) {
                    workspace::ArchivePages op;
                    op.pages = std::move(archive);
                    ops.push_back(op);
                  }
                  if (!ops.empty() &&
                      !service->ApplyAll(ops, browser, "Restored a point")) {
                    ShowToast(browser, u"Couldn't restore that point");
                    return;
                  }
                  // Pages purged since come back too.
                  if (!gone.empty()) {
                    RestoreRewindPages(browser, point, gone);
                  }
                  // The Activities that were open then, open again.
                  for (const std::string& id : then->open_activities) {
                    if (service->model().activities.contains(id)) {
                      ResumeActivity(browser, id);
                    }
                  }
                  RefreshSidebarRows();
                  ShowToast(browser, u"Restored");
                }, point));
          },
          browser->GetWeakPtr(), point));
}

void KeepRewindPoint(BrowserWindowInterface* browser,
                     const RewindPoint& point,
                     bool keep) {
  if (WorkspaceService* service = ServiceFor(browser)) {
    service->SetCheckpointKeep(point.id, keep);
  }
}

}  // namespace mori

// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_workspace_sync.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>

#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/supports_user_data.h"
#include "base/task/single_thread_task_runner.h"
#include "base/timer/timer.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/ramosus/ramosus_activities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_auto_rules.h"
#include "chrome/browser/ui/views/ramosus/ramosus_folders.h"
#include "chrome/browser/ui/views/ramosus/ramosus_little.h"
#include "chrome/browser/ui/views/ramosus/ramosus_page_binding.h"
#include "chrome/browser/ui/views/ramosus/ramosus_rewind.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "chrome/browser/ui/views/ramosus/ramosus_sync.h"
#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace_sync_core.h"
#include "components/tabs/public/tab_interface.h"

namespace mori {

namespace {

namespace ws = workspace::wsync;

constexpr base::TimeDelta kRetry = base::Seconds(30);
constexpr char kHubKey[] = "RamosusWorkspaceSyncHub";

// One per profile: what the ws_* sources show and where their remote
// changes meet. Changes from all collections of one pull are applied
// together (an Activity needs its paths); what cannot apply yet waits and
// is still listed, so the engine never reads it as deleted.
class Hub : public base::SupportsUserData::Data {
 public:
  static Hub* For(Profile* profile) {
    auto* hub = static_cast<Hub*>(profile->GetUserData(kHubKey));
    if (!hub) {
      auto owned = std::make_unique<Hub>(profile);
      hub = owned.get();
      profile->SetUserData(kHubKey, std::move(owned));
    }
    return hub;
  }

  explicit Hub(Profile* profile) : profile_(profile) {}

  WorkspaceService* Service() {
    WorkspaceService* service = WorkspaceService::For(profile_);
    return service && service->loaded() ? service : nullptr;
  }

  void WhenReady(base::OnceClosure ready) {
    WorkspaceService* service = WorkspaceService::For(profile_);
    if (!service) {
      std::move(ready).Run();
      return;
    }
    service->WhenLoaded(base::BindOnce(
        [](base::WeakPtr<Hub> self, base::OnceClosure ready) {
          if (!self || SpacesReady(self->profile_)) {
            std::move(ready).Run();
            return;
          }
          self->waiting_for_spaces_.push_back(std::move(ready));
          if (!self->spaces_ready_subscription_) {
            self->spaces_ready_subscription_ = AddSpacesChangedCallback(
                self->profile_,
                base::BindRepeating(&Hub::OnSpacesMaybeReady, self));
          }
        },
        weak_factory_.GetWeakPtr(), std::move(ready)));
  }

  base::CallbackListSubscription AddChanged(base::RepeatingClosure changed) {
    return changed_.Add(std::move(changed));
  }

  void EnsureObserving() {
    if (observing_) {
      return;
    }
    WorkspaceService* service = WorkspaceService::For(profile_);
    if (!service) {
      return;
    }
    observing_ = true;
    workspace_subscription_ = service->AddChangedCallback(base::BindRepeating(
        [](Hub* hub, const workspace::ChangeSet&) { hub->changed_.Notify(); },
        base::Unretained(this)));
    spaces_subscription_ = AddSpacesChangedCallback(
        profile_, base::BindRepeating([](Hub* hub) { hub->changed_.Notify(); },
                                      base::Unretained(this)));
  }

  ws::Items ItemsFor(const std::string& collection) {
    ws::Items items;
    WorkspaceService* service = Service();
    if (!service) {
      return items;
    }
    const workspace::Model& model = service->model();
    if (collection == ws::kSpaces) {
      // From the Space store (the truth for Spaces), in its order.
      workspace::Model spaces;
      const std::vector<SpaceInfo> list = ListSpaces(profile_);
      for (size_t i = 0; i < list.size(); ++i) {
        workspace::Space space;
        space.id = list[i].id;
        space.name = base::UTF16ToUTF8(list[i].name);
        space.icon = list[i].icon;
        space.light = list[i].light;
        space.pos = static_cast<int>(i);
        spaces.spaces[space.id] = space;
      }
      items = ws::SpaceItems(spaces);
    } else if (collection == ws::kActivities) {
      items = ws::ActivityItems(model);
    } else if (collection == ws::kPaths) {
      items = ws::PathItems(model);
    } else if (collection == ws::kPages) {
      items = ws::PageItems(model);
    } else if (collection == ws::kScenes) {
      items = ws::SceneItems(model);
    } else if (collection == ws::kEvidence) {
      items = ws::EvidenceItems(service->AllEvidence());
    }
    // Remote values still waiting count as present.
    if (auto it = pending_.find(collection); it != pending_.end()) {
      for (const auto& [id, value] : it->second) {
        if (value) {
          items[id] = value->Clone();
        } else {
          items.erase(id);
        }
      }
    }
    return items;
  }

  void Receive(const std::string& collection,
               const ws::Changes& changes,
               bool first_sync) {
    for (const auto& [id, value] : changes) {
      pending_[collection][id] =
          value ? std::optional<base::Value>(value->Clone()) : std::nullopt;
    }
    first_sync_ |= first_sync;
    if (!apply_posted_) {
      apply_posted_ = true;
      // After the engine has handed over every collection of this pull.
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(&Hub::ApplyPending, weak_factory_.GetWeakPtr()));
    }
  }

 private:
  void OnSpacesMaybeReady() {
    if (!SpacesReady(profile_)) {
      return;
    }
    spaces_ready_subscription_ = {};
    std::vector<base::OnceClosure> ready;
    ready.swap(waiting_for_spaces_);
    for (base::OnceClosure& closure : ready) {
      std::move(closure).Run();
    }
  }

  // The pages that are tabs here, and the Activities open in a window.
  ws::Local LocalState() {
    ws::Local local;
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* browser) {
          if (browser->GetProfile() != profile_) {
            return true;
          }
          TabStripModel* model = browser->GetTabStripModel();
          for (int i = 0; model && i < model->count(); ++i) {
            if (std::optional<std::string> id =
                    PageIdOf(model->GetTabAtIndex(i)->GetContents())) {
              local.live_pages.insert(*id);
            }
          }
          return true;
        });
    local.open_activities = OpenActivitiesAnywhere(profile_);
    return local;
  }

  // A window that shows `activity`, for a toast.
  BrowserWindowInterface* WindowWith(const std::string& activity) {
    BrowserWindowInterface* found = nullptr;
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* browser) {
          if (browser->GetProfile() == profile_) {
            const std::vector<std::string> open = OpenActivities(browser);
            if (std::ranges::find(open, activity) != open.end()) {
              found = browser;
              return false;
            }
          }
          return true;
        });
    return found;
  }

  void ApplyPending() {
    apply_posted_ = false;
    WorkspaceService* service = Service();
    if (!service) {
      return;
    }
    // 1. Spaces (into the Space store; the model follows).
    if (auto it = pending_.find(ws::kSpaces); it != pending_.end()) {
      std::map<std::string, std::string> adopt;
      if (first_sync_) {
        std::vector<std::pair<std::string, std::string>> local;
        for (const SpaceInfo& info : ListSpaces(profile_)) {
          local.emplace_back(info.id, base::UTF16ToUTF8(info.name));
        }
        adopt = ws::SpacesToAdopt(local, it->second, {});
        for (const auto& [from, to] : adopt) {
          service->Apply(ws::RenameSpace(service->model(), from, to));
        }
      }
      ApplyRemoteSpaces(profile_, it->second, adopt);
      // The model needs the Spaces before Activities can name them.
      for (const SpaceInfo& info : ListSpaces(profile_)) {
        if (!service->model().spaces.contains(info.id)) {
          workspace::Space space;
          space.id = info.id;
          space.name = base::UTF16ToUTF8(info.name);
          space.icon = info.icon;
          space.light = info.light;
          service->PutSpace(space);
        }
      }
      pending_.erase(it);
    }
    first_sync_ = false;
    // 2. Evidence (its Activity must be here).
    if (auto it = pending_.find(ws::kEvidence); it != pending_.end()) {
      for (auto entry = it->second.begin(); entry != it->second.end();) {
        if (!entry->second) {
          service->RemoveEvidence(entry->first);
          entry = it->second.erase(entry);
          continue;
        }
        std::optional<workspace::Evidence> evidence =
            EvidenceFrom(entry->first, *entry->second);
        if (!evidence) {
          entry = it->second.erase(entry);
        } else if (service->model().activities.contains(evidence->activity_id)) {
          service->PutEvidence(*evidence);
          entry = it->second.erase(entry);
        } else {
          ++entry;  // Waits for its Activity.
        }
      }
      if (it->second.empty()) {
        pending_.erase(it);
      }
    }
    // 3. Activities, paths, pages and Scenes, as one step.
    std::map<std::string, ws::Changes> structure;
    for (const char* name :
         {ws::kActivities, ws::kPaths, ws::kPages, ws::kScenes}) {
      if (auto it = pending_.find(name); it != pending_.end()) {
        for (const auto& [id, value] : it->second) {
          structure[name][id] =
              value ? std::optional<base::Value>(value->Clone()) : std::nullopt;
        }
      }
    }
    if (structure.empty()) {
      return;
    }
    ws::MergeResult merged = ws::Merge(service->model(), structure, LocalState());
    ws::FillNavigation(merged, [&](const workspace::Page& page) {
      return service->SaveNavigation(WorkspaceService::SingleEntry(
          page.url, base::UTF8ToUTF16(page.title)));
    });
    // Rule 5: an Activity open here and deleted elsewhere: a checkpoint
    // first, then a word in the window that had it.
    struct Notice {
      BrowserWindowInterface* window;
      std::u16string title;
      std::string activity;
      RewindPoint point;
    };
    std::vector<Notice> notices;
    for (const std::string& id : merged.deleted_open_activities) {
      auto activity = service->model().activities.find(id);
      if (activity == service->model().activities.end()) {
        continue;
      }
      const std::u16string title = base::UTF8ToUTF16(activity->second.title);
      const std::string label = "Before “" + activity->second.title +
                                "” was deleted on another device";
      WorkspaceService::CheckpointRef ref =
          service->Checkpoint(activity->second.space_id,
                              WorkspaceService::kReasonSyncDelete, label);
      RewindPoint point;
      point.id = ref.id;
      point.at = ref.at;
      point.reason = WorkspaceService::kReasonSyncDelete;
      point.label = label;
      point.body_hash = ref.body_hash;
      notices.push_back({WindowWith(id), title, id, point});
    }
    if (merged.records) {
      workspace::ApplyResult result = service->Apply(*merged.records);
      if (!result.ok) {
        // Something it needs has not arrived: try again later.
        LOG(WARNING) << "Ramosus Workspace Sync: waiting (" << result.error
                     << ")";
        retry_.Start(FROM_HERE, kRetry,
                     base::BindOnce(&Hub::ApplyPending,
                                    weak_factory_.GetWeakPtr()));
        return;
      }
    }
    for (const char* name :
         {ws::kActivities, ws::kPaths, ws::kPages, ws::kScenes}) {
      pending_.erase(name);
    }
    RefreshSidebarRows();
    for (const Notice& notice : notices) {
      if (!notice.window || notice.point.id.empty()) {
        continue;
      }
      // Restore: that Activity, as it was, as a new Activity (Rewind).
      ShowToastWithAction(
          notice.window,
          u"“" + notice.title + u"” was deleted on another device", "trash",
          u"Restore",
          base::BindOnce(
              [](base::WeakPtr<BrowserWindowInterface> weak, RewindPoint point,
                 std::string activity) {
                BrowserWindowInterface* browser = weak.get();
                WorkspaceService* service =
                    browser ? WorkspaceService::For(browser->GetProfile())
                            : nullptr;
                if (!service) {
                  return;
                }
                service->FlushNow();  // The checkpoint is on disk first.
                OpenRewindPointAsActivity(browser, point, activity);
              },
              notice.window->GetWeakPtr(), notice.point, notice.activity));
    }
  }

  static std::optional<workspace::Evidence> EvidenceFrom(
      const std::string& id,
      const base::Value& value) {
    const base::DictValue* d = value.GetIfDict();
    if (!d) {
      return std::nullopt;
    }
    auto str = [&](const char* key) {
      const std::string* s = d->FindString(key);
      return s ? *s : std::string();
    };
    workspace::Evidence e;
    e.id = id;
    e.activity_id = str("activity");
    e.path_id = str("path");
    e.url = str("url");
    e.title = str("title");
    e.quote = workspace::CleanQuote(str("quote"));
    e.selector = str("selector");
    e.conditions = str("conditions");
    e.note = str("note");
    base::StringToInt64(str("captured"), &e.captured);
    if (e.activity_id.empty() || e.quote.empty() ||
        !GURL(e.url).SchemeIsHTTPOrHTTPS()) {
      return std::nullopt;
    }
    return e;
  }

  raw_ptr<Profile> profile_;
  std::map<std::string, ws::Changes> pending_;
  bool apply_posted_ = false;
  bool first_sync_ = false;
  bool observing_ = false;
  base::RepeatingClosureList changed_;
  base::CallbackListSubscription workspace_subscription_;
  base::CallbackListSubscription spaces_subscription_;
  base::CallbackListSubscription spaces_ready_subscription_;
  std::vector<base::OnceClosure> waiting_for_spaces_;
  base::OneShotTimer retry_;
  base::WeakPtrFactory<Hub> weak_factory_{this};
};

class WorkspaceSource : public SyncSource {
 public:
  WorkspaceSource(Profile* profile, const char* collection)
      : profile_(profile), collection_(collection) {}

  const char* collection() const override { return collection_; }
  void WhenReady(base::OnceClosure ready) override {
    Hub::For(profile_)->WhenReady(std::move(ready));
  }
  std::map<std::string, base::Value> Items() override {
    return Hub::For(profile_)->ItemsFor(collection_);
  }
  void Apply(const Changes& changes, bool first_sync) override {
    Hub::For(profile_)->Receive(collection_, changes, first_sync);
  }
  base::CallbackListSubscription AddChangedCallback(
      base::RepeatingClosure changed) override {
    Hub* hub = Hub::For(profile_);
    hub->EnsureObserving();
    return hub->AddChanged(std::move(changed));
  }

 private:
  raw_ptr<Profile> profile_;
  const char* collection_;
};

}  // namespace

bool WorkspaceSyncOn(Profile* profile) {
  return profile && base::FeatureList::IsEnabled(kRamosusWorkspaceSync) &&
         WorkspaceService::IsEnabledFor(profile) && SyncsWorkspace(profile);
}

void AddWorkspaceSyncSources(
    Profile* profile,
    std::vector<std::unique_ptr<SyncSource>>& sources) {
  if (!WorkspaceSyncOn(profile)) {
    return;
  }
  // Spaces first: Activities name them.
  for (const char* collection : {ws::kSpaces, ws::kActivities, ws::kPaths,
                                 ws::kPages, ws::kScenes}) {
    sources.push_back(std::make_unique<WorkspaceSource>(profile, collection));
  }
  if (SyncsEvidence(profile)) {
    sources.push_back(std::make_unique<WorkspaceSource>(profile, ws::kEvidence));
  }
}

}  // namespace mori

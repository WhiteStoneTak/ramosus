// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"

#include <algorithm>
#include <set>

#include "base/command_line.h"
#include "base/feature_list.h"
#include "base/files/file_path.h"
#include "base/no_destructor.h"
#include "base/pickle.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/sessions/content/content_serialized_navigation_builder.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"

namespace mori {

BASE_FEATURE(kRamosusWorkspace, base::FEATURE_DISABLED_BY_DEFAULT);
BASE_FEATURE(kRamosusMoveToFront, base::FEATURE_DISABLED_BY_DEFAULT);
BASE_FEATURE(kRamosusAutoRules, base::FEATURE_DISABLED_BY_DEFAULT);
BASE_FEATURE(kRamosusWorkspaceSpaces, base::FEATURE_DISABLED_BY_DEFAULT);
BASE_FEATURE(kRamosusTrails, base::FEATURE_DISABLED_BY_DEFAULT);
BASE_FEATURE(kRamosusWorkspaceSync, base::FEATURE_DISABLED_BY_DEFAULT);
BASE_FEATURE(kRamosusReflex, base::FEATURE_DISABLED_BY_DEFAULT);
BASE_FEATURE(kRamosusStudio, base::FEATURE_DISABLED_BY_DEFAULT);
BASE_FEATURE(kRamosusIdentities, base::FEATURE_ENABLED_BY_DEFAULT);
BASE_FEATURE(kRamosusSpacesFromOtherProfiles,
             base::FEATURE_DISABLED_BY_DEFAULT);

namespace {

using workspace::ApplyResult;
using workspace::ChangeSet;
using workspace::Container;
using workspace::Model;
using workspace::Op;
using workspace::Page;

constexpr int kNavigationFormat = 1;
constexpr int kMaxNavigationEntries = 50;
constexpr int kMaxEntryBytes = 16 * 1024;
constexpr size_t kMaxUndo = 50;
constexpr base::TimeDelta kCleanupInterval = base::Hours(6);
constexpr base::TimeDelta kPeriodicCheckpoint = base::Minutes(30);
constexpr base::TimeDelta kArchiveRetention = base::Days(30);
constexpr base::TimeDelta kEventRetention = base::Days(90);

int64_t Now() {
  return base::Time::Now().ToDeltaSinceWindowsEpoch().InMicroseconds();
}

int64_t ToMicros(base::Time time) {
  return time.ToDeltaSinceWindowsEpoch().InMicroseconds();
}

std::map<base::FilePath, std::unique_ptr<WorkspaceService>>& Services() {
  static base::NoDestructor<
      std::map<base::FilePath, std::unique_ptr<WorkspaceService>>>
      services;
  return *services;
}

std::string EncodeNavigation(const NavigationList& navigation) {
  base::Pickle pickle;
  pickle.WriteInt(kNavigationFormat);
  pickle.WriteInt(navigation.selected);
  pickle.WriteInt(static_cast<int>(navigation.entries.size()));
  for (const sessions::SerializedNavigationEntry& entry : navigation.entries) {
    entry.WriteToPickle(kMaxEntryBytes, &pickle);
  }
  return std::string(reinterpret_cast<const char*>(pickle.data()),
                     pickle.size());
}

std::optional<NavigationList> DecodeNavigation(const std::string& bytes) {
  base::Pickle pickle = base::Pickle::WithUnownedBuffer(
      base::as_byte_span(bytes));
  base::PickleIterator it(pickle);
  int format = 0;
  int selected = 0;
  int count = 0;
  if (!it.ReadInt(&format) || format != kNavigationFormat ||
      !it.ReadInt(&selected) || !it.ReadInt(&count) || count < 0 ||
      count > kMaxNavigationEntries) {
    return std::nullopt;
  }
  NavigationList navigation;
  for (int i = 0; i < count; ++i) {
    sessions::SerializedNavigationEntry entry;
    if (!entry.ReadFromPickle(&it)) {
      return std::nullopt;
    }
    entry.set_index(i);
    navigation.entries.push_back(std::move(entry));
  }
  if (navigation.entries.empty()) {
    return std::nullopt;
  }
  navigation.selected =
      std::clamp(selected, 0, static_cast<int>(navigation.entries.size()) - 1);
  return navigation;
}

// Space ids an op's pages and activities belong to.
void AddSpaces(const Model& model, const ChangeSet& changes,
               std::set<std::string>* spaces) {
  for (const std::string& id : changes.pages) {
    if (auto it = model.pages.find(id); it != model.pages.end()) {
      spaces->insert(it->second.space_id);
    }
  }
  for (const std::string& id : changes.activities) {
    if (auto it = model.activities.find(id); it != model.activities.end()) {
      spaces->insert(it->second.space_id);
    }
  }
}

}  // namespace

// static
bool WorkspaceService::IsEnabledFor(Profile* profile) {
  return profile && base::FeatureList::IsEnabled(kRamosusWorkspace) &&
         profile->IsRegularProfile() && !profile->IsOffTheRecord() &&
         !profile->IsGuestSession();
}

// static
WorkspaceService* WorkspaceService::For(Profile* profile) {
  if (!IsEnabledFor(profile)) {
    return nullptr;
  }
  auto& service = Services()[profile->GetPath()];
  if (!service) {
    service = std::make_unique<WorkspaceService>(profile);
  }
  return service.get();
}

WorkspaceService::WorkspaceService(Profile* profile)
    : profile_(profile),
      path_(profile->GetPath().AppendASCII(WorkspaceStore::kFileName)),
      store_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
           base::TaskShutdownBehavior::BLOCK_SHUTDOWN})) {
  profile_observation_.Observe(profile);
  if (history::HistoryService* history = HistoryServiceFactory::GetForProfile(
          profile, ServiceAccessType::EXPLICIT_ACCESS)) {
    history_observation_.Observe(history);
  }
  store_.AsyncCall(&WorkspaceStore::Open)
      .WithArgs(path_)
      .Then(base::BindOnce(
          [](base::WeakPtr<WorkspaceService> self,
             base::SequenceBound<WorkspaceStore>* store,
             WorkspaceStore::OpenResult result) {
            if (!self) {
              return;
            }
            store->AsyncCall(&WorkspaceStore::Load)
                .Then(base::BindOnce(&WorkspaceService::OnOpened, self,
                                     result));
          },
          weak_factory_.GetWeakPtr(), &store_));
}

WorkspaceService::~WorkspaceService() = default;

void WorkspaceService::OnOpened(WorkspaceStore::OpenResult result,
                                std::optional<Model> model) {
  if (model) {
    model_ = std::move(*model);
  }
  if (result == WorkspaceStore::OpenResult::kRecovered) {
    LOG(WARNING) << "Ramosus Workspace database was unreadable; kept a copy";
  } else if (result == WorkspaceStore::OpenResult::kNewerVersion) {
    LOG(WARNING) << "Ramosus Workspace database is from a newer Ramosus; "
                    "left untouched, nothing is saved this session";
  }
  loaded_ = true;
  // Meta values the browser side reads (kept small; see Meta()).
  for (const char* key : {"auto_rule_stats"}) {
    store_.AsyncCall(&WorkspaceStore::GetMeta)
        .WithArgs(std::string(key))
        .Then(base::BindOnce(
            [](base::WeakPtr<WorkspaceService> self, std::string key,
               std::optional<std::string> value) {
              if (self && value && !self->meta_cache_.contains(key)) {
                self->meta_cache_[key] = std::move(*value);
              }
            },
            weak_factory_.GetWeakPtr(), std::string(key)));
  }
  // Ready's events (11.2), the last 90 days.
  store_.AsyncCall(&WorkspaceStore::LoadEvents)
      .WithArgs(Now() - kEventRetention.InMicroseconds())
      .Then(base::BindOnce(
          [](base::WeakPtr<WorkspaceService> self,
             std::optional<std::vector<workspace::ready::Event>> events) {
            if (!self || !events || self->pending_.clear_events) {
              return;
            }
            std::vector<workspace::ready::Event> recent = std::move(*events);
            recent.insert(recent.end(), self->events_.begin(),
                          self->events_.end());
            self->events_ = std::move(recent);
          },
          weak_factory_.GetWeakPtr()));
  // Recipes (10.3).
  store_.AsyncCall(&WorkspaceStore::LoadRecipes)
      .Then(base::BindOnce(
          [](base::WeakPtr<WorkspaceService> self,
             std::optional<std::vector<workspace::Recipe>> recipes) {
            if (!self || !recipes) {
              return;
            }
            for (workspace::Recipe& recipe : *recipes) {
              if (!self->recipes_.contains(recipe.id)) {
                self->recipes_[recipe.id] = std::move(recipe);
              }
            }
          },
          weak_factory_.GetWeakPtr()));
  // Trails (9.3).
  store_.AsyncCall(&WorkspaceStore::LoadTrails)
      .Then(base::BindOnce(
          [](base::WeakPtr<WorkspaceService> self,
             std::optional<std::vector<workspace::TrailEdge>> edges) {
            if (!self || !edges) {
              return;
            }
            for (workspace::TrailEdge& edge : *edges) {
              const workspace::TrailKey key(edge.from, edge.to);
              if (!self->trails_.contains(key) &&
                  !self->pending_.clear_trails) {
                self->trails_[key] = std::move(edge);
              }
            }
          },
          weak_factory_.GetWeakPtr()));
  // Evidence (9.2); rows whose Activity is gone are dropped.
  store_.AsyncCall(&WorkspaceStore::LoadEvidence)
      .Then(base::BindOnce(
          [](base::WeakPtr<WorkspaceService> self,
             std::optional<std::vector<workspace::Evidence>> rows) {
            if (!self || !rows) {
              return;
            }
            for (workspace::Evidence& evidence : *rows) {
              if (!self->model_.activities.contains(evidence.activity_id)) {
                self->pending_.deleted_evidence.insert(evidence.id);
                continue;
              }
              if (!self->evidence_.contains(evidence.id)) {
                self->evidence_[evidence.id] = std::move(evidence);
              }
            }
            if (!self->pending_.deleted_evidence.empty()) {
              self->ScheduleFlush(false);
            }
          },
          weak_factory_.GetWeakPtr()));
  PrefetchSavedNavigations();
  cleanup_timer_.Start(FROM_HERE, kCleanupInterval,
                       base::BindRepeating(&WorkspaceService::DailyCleanup,
                                           base::Unretained(this)));
  periodic_checkpoint_timer_.Start(
      FROM_HERE, kPeriodicCheckpoint,
      base::BindRepeating(
          [](WorkspaceService* self) {
            for (const auto& [id, space] : self->model_.spaces) {
              self->Checkpoint(id, kReasonPeriodic, "Every 30 minutes");
            }
          },
          base::Unretained(this)));
  std::vector<base::OnceClosure> callbacks;
  callbacks.swap(when_loaded_);
  for (base::OnceClosure& callback : callbacks) {
    std::move(callback).Run();
  }
}

void WorkspaceService::WhenLoaded(base::OnceClosure callback) {
  if (loaded_) {
    std::move(callback).Run();
  } else {
    when_loaded_.push_back(std::move(callback));
  }
}

base::CallbackListSubscription WorkspaceService::AddChangedCallback(
    base::RepeatingCallback<void(const ChangeSet&)> callback) {
  return callbacks_.Add(std::move(callback));
}

void WorkspaceService::Notify(const ChangeSet& changes) {
  // --ramosus-workspace-log: every change, for debugging (ids and places
  // only, never URLs).
  static const bool log = base::CommandLine::ForCurrentProcess()->HasSwitch(
      "ramosus-workspace-log");
  if (log) {
    for (const std::string& id : changes.pages) {
      auto it = model_.pages.find(id);
      if (it == model_.pages.end()) {
        LOG(WARNING) << "workspace page " << id << " gone";
      } else {
        LOG(WARNING) << "workspace page " << id << " container="
                     << static_cast<int>(it->second.container)
                     << " activity=" << it->second.activity_id
                     << " kept=" << it->second.kept
                     << " live=" << it->second.was_live
                     << " nav=" << !it->second.nav_hash.empty();
      }
    }
    for (const std::string& id : changes.activities) {
      LOG(WARNING) << "workspace activity " << id;
    }
  }
  callbacks_.Notify(changes);
}

std::optional<std::string> WorkspaceService::SpaceOf(const Op& op) const {
  // Apply on a copy is cheap enough only for small models; instead look at
  // the ids the op names.
  return std::visit(
      [this](const auto& o) -> std::optional<std::string> {
        using T = std::decay_t<decltype(o)>;
        auto page_space = [this](const std::string& id)
            -> std::optional<std::string> {
          auto it = model_.pages.find(id);
          if (it == model_.pages.end()) {
            return std::nullopt;
          }
          return it->second.space_id;
        };
        if constexpr (std::is_same_v<T, workspace::DeleteActivity>) {
          auto it = model_.activities.find(o.id);
          if (it != model_.activities.end()) {
            return it->second.space_id;
          }
        } else if constexpr (std::is_same_v<T, workspace::ArchivePages> ||
                             std::is_same_v<T, workspace::PurgePages>) {
          if (!o.pages.empty()) {
            return page_space(o.pages.front());
          }
        } else if constexpr (std::is_same_v<T, workspace::MovePage>) {
          return page_space(o.page);
        } else if constexpr (std::is_same_v<T, workspace::ClosePath>) {
          auto path = model_.paths.find(o.path);
          if (path != model_.paths.end()) {
            auto activity = model_.activities.find(path->second.activity_id);
            if (activity != model_.activities.end()) {
              return activity->second.space_id;
            }
          }
        }
        return std::nullopt;
      },
      op);
}

ApplyResult WorkspaceService::Apply(const Op& op,
                                    const void* undo_key,
                                    std::string undo_label) {
  ApplyResult result;
  if (!loaded_) {
    result.error = "not loaded";
    return result;
  }
  // Destructive ops take a checkpoint of the state before them. Apply on a
  // copy decides whether the op is destructive without touching the model.
  {
    Model probe = model_;
    ApplyResult dry = workspace::Apply(probe, op, Now());
    if (!dry.ok) {
      return dry;
    }
    if (dry.destructive) {
      if (std::optional<std::string> space = SpaceOf(op)) {
        Checkpoint(*space, kReasonArchive,
                   undo_label.empty() ? "Before a change" : undo_label);
      }
    }
  }
  result = workspace::Apply(model_, op, Now());
  if (!result.ok) {
    return result;
  }
  if (undo_key) {
    auto& stack = undo_[undo_key];
    stack.push_back({result.inverse, std::move(undo_label)});
    while (stack.size() > kMaxUndo) {
      stack.pop_front();
    }
  }
  Stage(result.changes);
  ScheduleFlush(result.destructive);
  Notify(result.changes);
  return result;
}

bool WorkspaceService::ApplyAll(const std::vector<Op>& ops,
                                const void* undo_key,
                                std::string undo_label) {
  if (!loaded_ || ops.empty()) {
    return false;
  }
  Model before = model_;
  std::vector<Op> inverse;
  ChangeSet all;
  bool destructive = false;
  for (const Op& op : ops) {
    ApplyResult result = workspace::Apply(model_, op, Now());
    if (!result.ok) {
      model_ = std::move(before);
      return false;
    }
    destructive |= result.destructive;
    // Undo runs the inverses of later ops first.
    inverse.insert(inverse.begin(), result.inverse.begin(),
                   result.inverse.end());
    all.pages.insert(result.changes.pages.begin(), result.changes.pages.end());
    all.activities.insert(result.changes.activities.begin(),
                          result.changes.activities.end());
    all.paths.insert(result.changes.paths.begin(), result.changes.paths.end());
    all.spaces.insert(result.changes.spaces.begin(),
                      result.changes.spaces.end());
  }
  if (destructive) {
    std::set<std::string> spaces;
    AddSpaces(before, all, &spaces);
    // The checkpoint must show the state before: take it from `before`.
    for (const std::string& space : spaces) {
      Model now = std::move(model_);
      model_ = before;
      Checkpoint(space, kReasonArchive, undo_label);
      model_ = std::move(now);
    }
  }
  if (undo_key) {
    auto& stack = undo_[undo_key];
    stack.push_back({std::move(inverse), std::move(undo_label)});
    while (stack.size() > kMaxUndo) {
      stack.pop_front();
    }
  }
  Stage(all);
  ScheduleFlush(destructive);
  Notify(all);
  return true;
}

bool WorkspaceService::CanUndo(const void* undo_key) const {
  auto it = undo_.find(undo_key);
  return it != undo_.end() && !it->second.empty();
}

std::string WorkspaceService::UndoLabel(const void* undo_key) const {
  auto it = undo_.find(undo_key);
  return it == undo_.end() || it->second.empty() ? std::string()
                                                 : it->second.back().label;
}

bool WorkspaceService::Undo(const void* undo_key) {
  auto it = undo_.find(undo_key);
  if (it == undo_.end() || it->second.empty()) {
    return false;
  }
  UndoStep step = std::move(it->second.back());
  it->second.pop_back();
  Model before = model_;
  ChangeSet all;
  for (const Op& op : step.inverse) {
    ApplyResult result = workspace::Apply(model_, op, Now());
    if (!result.ok) {
      model_ = std::move(before);
      return false;
    }
    all.pages.insert(result.changes.pages.begin(), result.changes.pages.end());
    all.activities.insert(result.changes.activities.begin(),
                          result.changes.activities.end());
    all.paths.insert(result.changes.paths.begin(), result.changes.paths.end());
    all.spaces.insert(result.changes.spaces.begin(),
                      result.changes.spaces.end());
  }
  Stage(all);
  ScheduleFlush(true);
  Notify(all);
  return true;
}

void WorkspaceService::ForgetUndo(const void* undo_key) {
  undo_.erase(undo_key);
}

void WorkspaceService::Renumber(const workspace::internal::GroupKey& group,
                                ChangeSet* changes) {
  std::vector<Page*> members;
  for (auto& [id, page] : model_.pages) {
    if (workspace::internal::GroupKeyOf(page) == group) {
      members.push_back(&page);
    }
  }
  std::ranges::stable_sort(members, [](const Page* a, const Page* b) {
    return a->pos < b->pos;
  });
  for (size_t i = 0; i < members.size(); ++i) {
    if (members[i]->pos != static_cast<int>(i)) {
      members[i]->pos = static_cast<int>(i);
      changes->pages.insert(members[i]->id);
    }
  }
}

void WorkspaceService::PutPage(const Page& incoming) {
  if (!loaded_) {
    return;
  }
  Page page = incoming;
  ChangeSet changes;
  changes.pages.insert(page.id);
  auto old = model_.pages.find(page.id);
  const workspace::internal::GroupKey group =
      workspace::internal::GroupKeyOf(page);
  std::optional<workspace::internal::GroupKey> old_group;
  if (old != model_.pages.end()) {
    old_group = workspace::internal::GroupKeyOf(old->second);
  }
  if (old_group == group) {
    page.pos = old->second.pos;  // order inside a group is Apply's business
  } else {
    // New in its group: last, so positions stay 0..n-1 (rule 3).
    int count = 0;
    for (const auto& [id, other] : model_.pages) {
      if (id != page.id && workspace::internal::GroupKeyOf(other) == group) {
        ++count;
      }
    }
    page.pos = count;
  }
  model_.pages[page.id] = page;
  if (old_group && *old_group != group) {
    Renumber(*old_group, &changes);
  }
  Stage(changes);
  ScheduleFlush(false);
  Notify(changes);
}

void WorkspaceService::PutSpace(const workspace::Space& space) {
  if (!loaded_) {
    return;
  }
  model_.spaces[space.id] = space;
  ChangeSet changes;
  changes.spaces.insert(space.id);
  Stage(changes);
  ScheduleFlush(false);
  Notify(changes);
}

void WorkspaceService::DropPage(const std::string& page_id) {
  auto it = model_.pages.find(page_id);
  if (!loaded_ || it == model_.pages.end()) {
    return;
  }
  const workspace::internal::GroupKey group =
      workspace::internal::GroupKeyOf(it->second);
  model_.pages.erase(it);
  ChangeSet changes;
  changes.pages.insert(page_id);
  Renumber(group, &changes);
  Stage(changes);
  ScheduleFlush(false);
  Notify(changes);
}

void WorkspaceService::Stage(const ChangeSet& changes) {
  for (const std::string& id : changes.pages) {
    auto it = model_.pages.find(id);
    if (it == model_.pages.end()) {
      pending_.deleted_pages.insert(id);
      std::erase_if(pending_.pages,
                    [&id](const Page& page) { return page.id == id; });
    } else {
      pending_.deleted_pages.erase(id);
      std::erase_if(pending_.pages,
                    [&id](const Page& page) { return page.id == id; });
      pending_.pages.push_back(it->second);
    }
  }
  for (const std::string& id : changes.activities) {
    std::erase_if(pending_.activities, [&id](const workspace::Activity& a) {
      return a.id == id;
    });
    auto it = model_.activities.find(id);
    if (it == model_.activities.end()) {
      pending_.deleted_activities.insert(id);
    } else {
      pending_.deleted_activities.erase(id);
      pending_.activities.push_back(it->second);
    }
    // Its scenes: rewrite those that exist, delete the rest.
    std::erase_if(pending_.scenes, [&id](const auto& entry) {
      return entry.first.first == id;
    });
    for (const auto& [key, scene] : model_.scenes) {
      if (key.first == id) {
        pending_.scenes.push_back({key, scene});
        pending_.deleted_scenes.erase(key);
      }
    }
    if (it == model_.activities.end()) {
      for (const auto& [path_id, path] : model_.paths) {
        if (path.activity_id == id) {
          pending_.deleted_scenes.insert({id, path_id});
        }
      }
    }
  }
  for (const std::string& id : changes.paths) {
    std::erase_if(pending_.paths,
                  [&id](const workspace::Path& p) { return p.id == id; });
    auto it = model_.paths.find(id);
    if (it == model_.paths.end()) {
      pending_.deleted_paths.insert(id);
    } else {
      pending_.deleted_paths.erase(id);
      pending_.paths.push_back(it->second);
    }
  }
  for (const std::string& id : changes.spaces) {
    std::erase_if(pending_.spaces,
                  [&id](const workspace::Space& s) { return s.id == id; });
    auto it = model_.spaces.find(id);
    if (it == model_.spaces.end()) {
      pending_.deleted_spaces.insert(id);
    } else {
      pending_.deleted_spaces.erase(id);
      pending_.spaces.push_back(it->second);
    }
  }
}

void WorkspaceService::ScheduleFlush(bool now) {
  if (now) {
    Flush();
    return;
  }
  if (!flush_timer_.IsRunning()) {
    flush_timer_.Start(FROM_HERE, kFlushDelay,
                       base::BindOnce(&WorkspaceService::Flush,
                                      base::Unretained(this)));
  }
}

void WorkspaceService::Flush() {
  flush_timer_.Stop();
  if (pending_.empty()) {
    return;
  }
  workspace::WriteBatch batch = std::move(pending_);
  pending_ = workspace::WriteBatch();
  std::vector<std::string> written;
  for (const auto& [hash, data] : batch.blobs) {
    written.push_back(hash);
  }
  store_.AsyncCall(&WorkspaceStore::Write)
      .WithArgs(std::move(batch))
      .Then(base::BindOnce(
          [](base::WeakPtr<WorkspaceService> self,
             std::vector<std::string> written, bool ok) {
            if (!self) {
              return;
            }
            if (!ok) {
              LOG(ERROR) << "Ramosus Workspace: a write failed";
              return;
            }
            for (const std::string& hash : written) {
              self->unwritten_blobs_.erase(hash);
            }
          },
          weak_factory_.GetWeakPtr(), std::move(written)));
}

void WorkspaceService::FlushNow() {
  Flush();
}

std::optional<std::string> WorkspaceService::Meta(
    const std::string& key) const {
  auto it = meta_cache_.find(key);
  return it == meta_cache_.end() ? std::nullopt
                                 : std::optional<std::string>(it->second);
}

std::vector<workspace::Evidence> WorkspaceService::EvidenceOf(
    const std::string& activity_id,
    const std::string& path_id) const {
  std::vector<workspace::Evidence> out;
  for (const auto& [id, evidence] : evidence_) {
    if (evidence.activity_id == activity_id && evidence.path_id == path_id) {
      out.push_back(evidence);
    }
  }
  std::ranges::sort(out, [](const workspace::Evidence& a,
                            const workspace::Evidence& b) {
    return a.pos < b.pos;
  });
  return out;
}

std::vector<workspace::Evidence> WorkspaceService::AllEvidence() const {
  std::vector<workspace::Evidence> out;
  for (const auto& [id, evidence] : evidence_) {
    out.push_back(evidence);
  }
  return out;
}

void WorkspaceService::PutEvidence(workspace::Evidence evidence) {
  pending_.deleted_evidence.erase(evidence.id);
  std::erase_if(pending_.evidence, [&](const workspace::Evidence& e) {
    return e.id == evidence.id;
  });
  pending_.evidence.push_back(evidence);
  evidence_[evidence.id] = std::move(evidence);
  ScheduleFlush(false);
  callbacks_.Notify(workspace::ChangeSet());  // For Workspace Sync.
}

void WorkspaceService::RemoveEvidence(const std::string& id) {
  evidence_.erase(id);
  std::erase_if(pending_.evidence,
                [&](const workspace::Evidence& e) { return e.id == id; });
  pending_.deleted_evidence.insert(id);
  ScheduleFlush(false);
  callbacks_.Notify(workspace::ChangeSet());
}

void WorkspaceService::RecordEvent(int kind,
                                   const std::string& activity_id,
                                   const std::string& space_id) {
  workspace::ready::Event event{Now(), kind, activity_id, space_id};
  events_.push_back(event);
  pending_.events.push_back(std::move(event));
  ScheduleFlush(false);
}

void WorkspaceService::ForgetEvents() {
  events_.clear();
  pending_.events.clear();
  pending_.clear_events = true;
  ScheduleFlush(false);
}

std::vector<workspace::Recipe> WorkspaceService::Recipes() const {
  std::vector<workspace::Recipe> out;
  for (const auto& [id, recipe] : recipes_) {
    out.push_back(recipe);
  }
  std::ranges::sort(out, [](const workspace::Recipe& a,
                            const workspace::Recipe& b) {
    return a.updated > b.updated;
  });
  return out;
}

void WorkspaceService::PutRecipe(workspace::Recipe recipe) {
  pending_.deleted_recipes.erase(recipe.id);
  std::erase_if(pending_.recipes, [&](const workspace::Recipe& r) {
    return r.id == recipe.id;
  });
  pending_.recipes.push_back(recipe);
  recipes_[recipe.id] = std::move(recipe);
  ScheduleFlush(false);
}

void WorkspaceService::RemoveRecipe(const std::string& id) {
  recipes_.erase(id);
  std::erase_if(pending_.recipes,
                [&](const workspace::Recipe& r) { return r.id == id; });
  pending_.deleted_recipes.insert(id);
  ScheduleFlush(false);
}

void WorkspaceService::ReinforceTrail(const std::string& from,
                                      const std::string& to) {
  const workspace::TrailKey key(from, to);
  auto it = trails_.find(key);
  workspace::TrailEdge edge = workspace::Reinforce(
      it == trails_.end() ? nullptr : &it->second, from, to, Now());
  trails_[key] = edge;
  pending_.deleted_trail_edges.erase(key);
  std::erase_if(pending_.trail_edges, [&](const workspace::TrailEdge& e) {
    return e.from == from && e.to == to;
  });
  pending_.trail_edges.push_back(std::move(edge));
  ScheduleFlush(false);
}

std::vector<workspace::TrailEdge> WorkspaceService::TrailsFrom(
    const std::string& from) const {
  return workspace::FromHere(trails_, from, Now());
}

void WorkspaceService::ForgetTrails() {
  trails_.clear();
  pending_.trail_edges.clear();
  pending_.deleted_trail_edges.clear();
  pending_.clear_trails = true;
  ScheduleFlush(false);
}

void WorkspaceService::SetMeta(const std::string& key, std::string value) {
  meta_cache_[key] = value;
  pending_.meta[key] = std::move(value);
  ScheduleFlush(false);
}

// static
NavigationList WorkspaceService::SingleEntry(const std::string& url,
                                              const std::u16string& title) {
  NavigationList navigation;
  sessions::SerializedNavigationEntry entry;
  entry.set_index(0);
  entry.set_virtual_url(GURL(url));
  entry.set_original_request_url(GURL(url));
  entry.set_title(title);
  entry.set_transition_type(ui::PAGE_TRANSITION_AUTO_BOOKMARK);
  entry.set_timestamp(base::Time::Now());
  navigation.entries.push_back(std::move(entry));
  return navigation;
}

std::string WorkspaceService::SaveNavigation(content::WebContents* contents) {
  NavigationList navigation;
  content::NavigationController& controller = contents->GetController();
  const int count = controller.GetEntryCount();
  const int current = std::max(controller.GetCurrentEntryIndex(), 0);
  // At most 50 entries around the current one, nearer ones first kept.
  int first = std::max(0, current - kMaxNavigationEntries / 2);
  int last = std::min(count - 1, first + kMaxNavigationEntries - 1);
  first = std::max(0, last - kMaxNavigationEntries + 1);
  for (int i = first; i <= last; ++i) {
    content::NavigationEntry* entry = controller.GetEntryAtIndex(i);
    if (!entry) {
      continue;
    }
    sessions::SerializedNavigationEntry serialized =
        sessions::ContentSerializedNavigationBuilder::FromNavigationEntry(
            static_cast<int>(navigation.entries.size()), entry,
            sessions::ContentSerializedNavigationBuilder::EXCLUDE_PAGE_STATE);
    // Never keep POST bodies (D-18).
    if (serialized.has_post_data()) {
      if (i == current) {
        navigation = NavigationList();
        NavigationList single = SingleEntry(
            serialized.virtual_url().spec(), serialized.title());
        navigation.entries = std::move(single.entries);
        navigation.selected = 0;
        return SaveNavigation(navigation);
      }
      continue;
    }
    if (i == current) {
      navigation.selected = static_cast<int>(navigation.entries.size());
    }
    navigation.entries.push_back(std::move(serialized));
  }
  if (navigation.entries.empty()) {
    navigation = SingleEntry(contents->GetVisibleURL().spec(),
                             contents->GetTitle());
  }
  return SaveNavigation(navigation);
}

std::string WorkspaceService::SaveNavigation(
    const NavigationList& navigation) {
  const std::string bytes = EncodeNavigation(navigation);
  const std::string hash = workspace::Sha256Hex(bytes);
  navigation_cache_[hash] = bytes;
  if (!unwritten_blobs_.contains(hash)) {
    unwritten_blobs_[hash] = bytes;
    pending_.blobs.push_back({hash, bytes});
    ScheduleFlush(false);
  }
  return hash;
}

std::optional<NavigationList> WorkspaceService::CachedNavigation(
    const std::string& hash) const {
  if (auto it = navigation_cache_.find(hash); it != navigation_cache_.end()) {
    return DecodeNavigation(it->second);
  }
  if (auto it = unwritten_blobs_.find(hash); it != unwritten_blobs_.end()) {
    return DecodeNavigation(it->second);
  }
  return std::nullopt;
}

// Pages a Space switch restores (Today and Pinned pages without a tab):
// their navigation lists, read once, so switching keeps back and forward
// (NEXT_GEN_SPEC 6.6, C2).
void WorkspaceService::PrefetchSavedNavigations() {
  for (const auto& [id, page] : model_.pages) {
    if ((page.container != Container::kRecent &&
         page.container != Container::kPinned) ||
        page.was_live || page.nav_hash.empty() ||
        navigation_cache_.contains(page.nav_hash)) {
      continue;
    }
    store_.AsyncCall(&WorkspaceStore::GetBlob)
        .WithArgs(page.nav_hash)
        .Then(base::BindOnce(
            [](base::WeakPtr<WorkspaceService> self, std::string hash,
               std::optional<std::string> bytes) {
              if (self && bytes) {
                self->navigation_cache_[hash] = std::move(*bytes);
              }
            },
            weak_factory_.GetWeakPtr(), page.nav_hash));
  }
}

void WorkspaceService::LoadNavigation(
    const std::string& hash,
    base::OnceCallback<void(std::optional<NavigationList>)> done) {
  if (hash.empty()) {
    std::move(done).Run(std::nullopt);
    return;
  }
  if (auto it = unwritten_blobs_.find(hash); it != unwritten_blobs_.end()) {
    std::move(done).Run(DecodeNavigation(it->second));
    return;
  }
  store_.AsyncCall(&WorkspaceStore::GetBlob)
      .WithArgs(hash)
      .Then(base::BindOnce(
          [](base::OnceCallback<void(std::optional<NavigationList>)> done,
             std::optional<std::string> bytes) {
            std::move(done).Run(bytes ? DecodeNavigation(*bytes)
                                      : std::nullopt);
          },
          std::move(done)));
}

WorkspaceService::CheckpointRef WorkspaceService::Checkpoint(
    const std::string& space_id,
    int reason,
    std::string label) {
  if (!loaded_ || space_id.empty()) {
    return {};
  }
  workspace::WriteBatch::NewCheckpoint checkpoint;
  checkpoint.meta.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  checkpoint.meta.at = Now();
  checkpoint.meta.reason = reason;
  checkpoint.meta.keep = false;
  checkpoint.space_id = space_id;
  checkpoint.label = std::move(label);
  checkpoint.body = workspace::CheckpointBody(model_, space_id);
  checkpoint.refs = workspace::NavHashesOf(model_, space_id);
  CheckpointRef ref{checkpoint.meta.id, checkpoint.meta.at,
                    workspace::Sha256Hex(checkpoint.body)};
  pending_.checkpoints.push_back(std::move(checkpoint));
  ScheduleFlush(reason != kReasonPeriodic);
  return ref;
}

void WorkspaceService::ListCheckpoints(
    const std::string& space_id,
    base::OnceCallback<void(std::vector<workspace::CheckpointRow>)> done) {
  Flush();
  store_.AsyncCall(&WorkspaceStore::ListCheckpoints)
      .WithArgs(space_id)
      .Then(std::move(done));
}

void WorkspaceService::SetCheckpointKeep(const std::string& id, bool keep) {
  Flush();
  store_.AsyncCall(&WorkspaceStore::SetCheckpointKeep).WithArgs(id, keep);
}

void WorkspaceService::LoadCheckpointBody(
    const std::string& body_hash,
    base::OnceCallback<void(std::optional<std::string>)> done) {
  store_.AsyncCall(&WorkspaceStore::GetBlob)
      .WithArgs(body_hash)
      .Then(std::move(done));
}

void WorkspaceService::DailyCleanup() {
  const int64_t now = Now();
  // Ready's events: 90 days.
  {
    const int64_t cutoff = now - kEventRetention.InMicroseconds();
    std::erase_if(events_, [cutoff](const workspace::ready::Event& e) {
      return e.at < cutoff;
    });
    pending_.drop_events_before = cutoff;
  }
  // Trails (9.3): once a week, edges that faded below 0.5 go.
  if (now - last_trail_sweep_ >= 7 * workspace::kTrailMicrosPerDay) {
    last_trail_sweep_ = now;
    for (const workspace::TrailKey& key : workspace::FadedEdges(trails_, now)) {
      trails_.erase(key);
      pending_.deleted_trail_edges.insert(key);
    }
  }
  const int64_t cutoff = now - kArchiveRetention.InMicroseconds();
  // Drop archived pages from the model first, so it matches the store.
  ChangeSet changes;
  for (auto it = model_.pages.begin(); it != model_.pages.end();) {
    if (it->second.container == Container::kArchive &&
        it->second.archived.value_or(now) < cutoff) {
      changes.pages.insert(it->first);
      it = model_.pages.erase(it);
    } else {
      ++it;
    }
  }
  Flush();
  // Thin checkpoints per Space, then collect.
  for (const auto& [space_id, space] : model_.spaces) {
    store_.AsyncCall(&WorkspaceStore::ListCheckpoints)
        .WithArgs(space_id)
        .Then(base::BindOnce(
            [](base::WeakPtr<WorkspaceService> self, int64_t now,
               std::vector<workspace::CheckpointRow> rows) {
              if (!self) {
                return;
              }
              std::vector<workspace::CheckpointMeta> metas;
              for (const workspace::CheckpointRow& row : rows) {
                metas.push_back(row.meta);
              }
              std::vector<std::string> drop = workspace::CheckpointsToDrop(
                  std::move(metas), now, workspace::RetentionPolicy());
              self->store_.AsyncCall(&WorkspaceStore::CollectGarbage)
                  .WithArgs(int64_t{0}, std::move(drop));
            },
            weak_factory_.GetWeakPtr(), now));
  }
  store_.AsyncCall(&WorkspaceStore::CollectGarbage)
      .WithArgs(cutoff, std::vector<std::string>());
  store_.AsyncCall(&WorkspaceStore::Backup)
      .WithArgs(path_.AddExtensionASCII("backup"));
  if (!changes.pages.empty()) {
    Notify(changes);
  }
}

void WorkspaceService::OnHistoryDeletions(
    history::HistoryService* history_service,
    const history::DeletionInfo& deletion_info) {
  if (!loaded_ || deletion_info.is_from_expiration()) {
    return;
  }
  // Archived pages in the deleted range go (5.4). Pages the person kept on
  // purpose (Activities, Later, Pinned) stay, as bookmarks do.
  const bool all = deletion_info.IsAllHistory();
  const history::DeletionTimeRange& range = deletion_info.time_range();
  std::set<GURL> urls;
  for (const history::URLRow& row : deletion_info.deleted_rows()) {
    urls.insert(row.url());
  }
  if (deletion_info.restrict_urls()) {
    urls.insert(deletion_info.restrict_urls()->begin(),
                deletion_info.restrict_urls()->end());
  }
  // Trails follow too: all history → none; a time range → edges used in
  // it; pages → edges that start or end on them.
  if (all) {
    ForgetTrails();
  } else {
    std::set<std::string> keys;
    for (const GURL& url : urls) {
      keys.insert(workspace::TrailKeyOf(url));
    }
    for (auto it = trails_.begin(); it != trails_.end();) {
      const workspace::TrailEdge& edge = it->second;
      const bool in_range =
          range.IsValid() && edge.last >= ToMicros(range.begin()) &&
          (range.end().is_null() || edge.last <= ToMicros(range.end()));
      if (in_range || keys.contains(edge.from) || keys.contains(edge.to)) {
        pending_.deleted_trail_edges.insert(it->first);
        it = trails_.erase(it);
      } else {
        ++it;
      }
    }
  }
  std::vector<std::string> purge;
  for (const auto& [id, page] : model_.pages) {
    if (page.container != Container::kArchive) {
      continue;
    }
    const bool in_range =
        all || (range.IsValid() &&
                page.last_active >= ToMicros(range.begin()) &&
                (range.end().is_null() ||
                 page.last_active <= ToMicros(range.end())));
    if (in_range || urls.contains(GURL(page.url))) {
      purge.push_back(id);
    }
  }
  if (!purge.empty()) {
    workspace::PurgePages op;
    op.pages = std::move(purge);
    workspace::ApplyResult result = workspace::Apply(model_, op, Now());
    if (result.ok) {
      Stage(result.changes);
      Notify(result.changes);
    }
  }
  Flush();
  // Checkpoints may name deleted pages: with all history gone, drop them.
  if (all) {
    for (const auto& [space_id, space] : model_.spaces) {
      store_.AsyncCall(&WorkspaceStore::ListCheckpoints)
          .WithArgs(space_id)
          .Then(base::BindOnce(
              [](base::WeakPtr<WorkspaceService> self,
                 std::vector<workspace::CheckpointRow> rows) {
                if (!self) {
                  return;
                }
                std::vector<std::string> drop;
                for (const workspace::CheckpointRow& row : rows) {
                  drop.push_back(row.meta.id);
                }
                self->store_.AsyncCall(&WorkspaceStore::CollectGarbage)
                    .WithArgs(int64_t{0}, std::move(drop));
              },
              weak_factory_.GetWeakPtr()));
    }
  }
}

void WorkspaceService::OnProfileWillBeDestroyed(Profile* profile) {
  Flush();
  history_observation_.Reset();
  profile_observation_.Reset();
  // The store finishes its queued writes on its sequence (BLOCK_SHUTDOWN);
  // the service goes with the profile, after this call returns.
  auto it = Services().find(profile->GetPath());
  if (it != Services().end()) {
    std::unique_ptr<WorkspaceService> self = std::move(it->second);
    Services().erase(it);
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
        FROM_HERE, std::move(self));
  }
}

}  // namespace mori

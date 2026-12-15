// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_H_

#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/feature_list.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/threading/sequence_bound.h"
#include "base/timer/timer.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace_store.h"
#include "components/history/core/browser/history_service_observer.h"
#include "components/sessions/core/serialized_navigation_entry.h"

class BrowserWindowInterface;
class Profile;

namespace content {
class WebContents;
}

namespace history {
class HistoryService;
}

namespace mori {

using workspace::WorkspaceStore;

// The next-gen workspace (docs/ramosus/NEXT_GEN_SPEC.md). Off by default
// until its acceptance rows pass (D-08); every part checks this.
BASE_DECLARE_FEATURE(kRamosusWorkspace);
// Recent (Today) and Loose sections ordered by last use (5.2).
BASE_DECLARE_FEATURE(kRamosusMoveToFront);
// Automatic rules (6.8): features fire from normal use, with Undo.
BASE_DECLARE_FEATURE(kRamosusAutoRules);
// One Space per window (3.6, D-17), with the workspace on.
BASE_DECLARE_FEATURE(kRamosusWorkspaceSpaces);
// Trails (9.3), an experiment.
BASE_DECLARE_FEATURE(kRamosusTrails);
// Workspace Sync (10.1): Activities, Later and Scenes through Mori Sync.
BASE_DECLARE_FEATURE(kRamosusWorkspaceSync);
// Ready and Reflex (11.2, 11.3), Layer 2, no language model.
BASE_DECLARE_FEATURE(kRamosusReflex);
// Ramosus Studio, the developer mode (docs/ramosus/STUDIO_SPEC.md 8): every
// stage (ST0-ST3) checks this; see ramosus_studio.h.
BASE_DECLARE_FEATURE(kRamosusStudio);
// Identities (docs/ramosus/PROFILES_SPEC.md P2-P3): the Spaces bar across
// profiles, the window handoff, Space search and link routing. Every new
// behaviour checks this; see ramosus_identity_core.h.
BASE_DECLARE_FEATURE(kRamosusIdentities);
// The Spaces bar, the Space list and ⌘K also list other profiles' Spaces, and
// choosing one hands the window off to that profile's window (PROFILES_SPEC
// P2a). Off by default since 2026-12-15 (owner: the window swap makes the
// screen jump; "one profile"): each window lists its own profile's Spaces
// and a Space switch never changes windows. An Arc import goes into the
// current profile.
BASE_DECLARE_FEATURE(kRamosusSpacesFromOtherProfiles);

// A saved navigation list (4.3): entries without page state or POST data,
// and the selected one.
struct NavigationList {
  std::vector<sessions::SerializedNavigationEntry> entries;
  int selected = 0;
};

// The workspace of one regular profile: the model, its database, Undo and
// checkpoints (NEXT_GEN_SPEC 4, 13.3). UI thread only. Structure changes go
// through Apply() alone (NG-WS-03).
class WorkspaceService : public ProfileObserver,
                         public history::HistoryServiceObserver {
 public:
  // Checkpoint reasons (8.1).
  enum Reason : int {
    kReasonPeriodic = 0,
    kReasonClear = 1,
    kReasonPause = 2,
    kReasonDelete = 3,
    kReasonSpaceSwitch = 4,
    kReasonArchive = 5,
    kReasonBeforeRewind = 6,
    kReasonManual = 7,
    kReasonQuit = 8,
    // Before applying a synced change that deletes an Activity open here.
    kReasonSyncDelete = 9,
  };

  // Null for incognito and guest profiles and while the feature is off
  // (NG-WS-02).
  static WorkspaceService* For(Profile* profile);
  static bool IsEnabledFor(Profile* profile);

  explicit WorkspaceService(Profile* profile);
  WorkspaceService(const WorkspaceService&) = delete;
  WorkspaceService& operator=(const WorkspaceService&) = delete;
  ~WorkspaceService() override;

  Profile* profile() const { return profile_; }
  bool loaded() const { return loaded_; }
  const workspace::Model& model() const { return model_; }

  // Runs `callback` once loaded (now, if it is).
  void WhenLoaded(base::OnceClosure callback);
  base::CallbackListSubscription AddChangedCallback(
      base::RepeatingCallback<void(const workspace::ChangeSet&)> callback);

  // The only way to change structure. A destructive op takes a checkpoint of
  // its Space first. `undo_key` (a window) gets the inverse on its stack.
  workspace::ApplyResult Apply(const workspace::Op& op,
                               const void* undo_key = nullptr,
                               std::string undo_label = std::string());
  // Several ops as one Undo step.
  bool ApplyAll(const std::vector<workspace::Op>& ops,
                const void* undo_key,
                std::string undo_label);
  bool CanUndo(const void* undo_key) const;
  std::string UndoLabel(const void* undo_key) const;
  bool Undo(const void* undo_key);
  void ForgetUndo(const void* undo_key);

  // Pages created outside Apply (a new tab bound to a new page, title and
  // URL updates, last_active): not Undo-able, written in the next batch.
  void PutPage(const workspace::Page& page);
  void PutSpace(const workspace::Space& space);
  // Removes pages created only to track a tab (closing at quit, ...).
  void DropPage(const std::string& page_id);

  // Navigation lists (4.3). Saving serializes now and queues the blob.
  std::string SaveNavigation(content::WebContents* contents);
  std::string SaveNavigation(const NavigationList& navigation);
  static NavigationList SingleEntry(const std::string& url,
                                     const std::u16string& title);
  void LoadNavigation(const std::string& hash,
                      base::OnceCallback<void(std::optional<NavigationList>)>
                          done);

  // A navigation list already in memory (saved this session, or prefetched
  // for pages a Space switch may bring back), for code that must restore
  // synchronously. Nullopt if not cached.
  std::optional<NavigationList> CachedNavigation(const std::string& hash) const;

  // Checkpoints (8). `label` is shown in Rewind.
  // Returns what Rewind needs to open it (empty id if none was taken).
  struct CheckpointRef {
    std::string id;
    int64_t at = 0;
    std::string body_hash;
  };
  CheckpointRef Checkpoint(const std::string& space_id,
                           int reason,
                           std::string label);
  void ListCheckpoints(
      const std::string& space_id,
      base::OnceCallback<void(std::vector<workspace::CheckpointRow>)> done);
  void SetCheckpointKeep(const std::string& id, bool keep);
  void LoadCheckpointBody(const std::string& body_hash,
                          base::OnceCallback<void(std::optional<std::string>)>
                              done);

  // Writes everything pending now (pause, Clear, quit).
  void FlushNow();

  // Small values kept in the database's meta table, on this Mac only
  // (the automatic rules' accept/dismiss counts, NEXT_GEN_SPEC 6.8.4).
  // Read once after load; nullopt until then or when unset.
  std::optional<std::string> Meta(const std::string& key) const;
  void SetMeta(const std::string& key, std::string value);

  // Evidence (9.2): quotes the user kept, per Activity path, in order.
  // Read once after load; kept outside the page model (no Op, no Rewind).
  std::vector<workspace::Evidence> EvidenceOf(const std::string& activity_id,
                                              const std::string& path_id) const;
  std::vector<workspace::Evidence> AllEvidence() const;
  void PutEvidence(workspace::Evidence evidence);
  void RemoveEvidence(const std::string& id);

  // Ready's events (11.2): pauses and resumes of the last 90 days, on this
  // Mac only. Recorded only while asked to (see ramosus_ready.h).
  void RecordEvent(int kind,
                   const std::string& activity_id,
                   const std::string& space_id);
  const std::vector<workspace::ready::Event>& Events() const {
    return events_;
  }
  void ForgetEvents();

  // Recipes (10.3), newest first.
  std::vector<workspace::Recipe> Recipes() const;
  void PutRecipe(workspace::Recipe recipe);
  void RemoveRecipe(const std::string& id);

  // Trails (9.3), on this Mac only. Keys are workspace::TrailKeyOf values.
  void ReinforceTrail(const std::string& from, const std::string& to);
  std::vector<workspace::TrailEdge> TrailsFrom(const std::string& from) const;
  // "Forget Learned Routes and Suggestions": every edge goes.
  void ForgetTrails();

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override;
  // history::HistoryServiceObserver:
  void OnHistoryDeletions(history::HistoryService* history_service,
                          const history::DeletionInfo& deletion_info) override;

  // For tests and the store's daily cleanup.
  static constexpr base::TimeDelta kFlushDelay = base::Milliseconds(200);

 private:
  struct UndoStep {
    std::vector<workspace::Op> inverse;  // applied in order
    std::string label;
  };

  void OnOpened(WorkspaceStore::OpenResult result,
                std::optional<workspace::Model> model);
  void Notify(const workspace::ChangeSet& changes);
  void Renumber(const workspace::internal::GroupKey& group,
                workspace::ChangeSet* changes);
  void Stage(const workspace::ChangeSet& changes);
  void ScheduleFlush(bool now);
  void Flush();
  void DailyCleanup();
  std::optional<std::string> SpaceOf(const workspace::Op& op) const;

  raw_ptr<Profile> profile_;
  base::FilePath path_;
  base::SequenceBound<WorkspaceStore> store_;
  bool loaded_ = false;
  workspace::Model model_;
  std::vector<base::OnceClosure> when_loaded_;
  base::RepeatingCallbackList<void(const workspace::ChangeSet&)> callbacks_;
  std::map<const void*, std::deque<UndoStep>> undo_;

  workspace::WriteBatch pending_;
  std::map<std::string, std::string> meta_cache_;
  std::map<std::string, workspace::Evidence> evidence_;
  std::map<workspace::TrailKey, workspace::TrailEdge> trails_;
  std::map<std::string, workspace::Recipe> recipes_;
  std::vector<workspace::ready::Event> events_;
  int64_t last_trail_sweep_ = 0;
  // Blobs not yet written, so a load right after a save finds them.
  std::map<std::string, std::string> unwritten_blobs_;
  // Encoded navigation lists kept for synchronous restores (Spaces).
  std::map<std::string, std::string> navigation_cache_;
  void PrefetchSavedNavigations();
  base::OneShotTimer flush_timer_;
  base::RepeatingTimer cleanup_timer_;
  base::RepeatingTimer periodic_checkpoint_timer_;

  base::ScopedObservation<Profile, ProfileObserver> profile_observation_{this};
  base::ScopedObservation<history::HistoryService,
                          history::HistoryServiceObserver>
      history_observation_{this};
  base::WeakPtrFactory<WorkspaceService> weak_factory_{this};
};

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_H_

// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_ready.h"

#include <map>

#include "base/feature_list.h"
#include "base/no_destructor.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/ramosus/ramosus_little.h"
#include "chrome/browser/ui/views/ramosus/ramosus_ready_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"

namespace mori {

namespace {

namespace ready = workspace::ready;

int64_t Now() {
  return base::Time::Now().ToDeltaSinceWindowsEpoch().InMicroseconds();
}

WorkspaceService* ServiceOf(BrowserWindowInterface* browser) {
  WorkspaceService* service =
      browser ? WorkspaceService::For(browser->GetProfile()) : nullptr;
  return service && service->loaded() ? service : nullptr;
}

ready::Slot LocalSlot(int64_t at) {
  base::Time::Exploded exploded;
  base::Time::FromDeltaSinceWindowsEpoch(base::Microseconds(at))
      .LocalExplode(&exploded);
  return {exploded.day_of_week == 0 || exploded.day_of_week == 6,
          exploded.hour * 60 + exploded.minute};
}

// The replay is worked out again only when there are new events.
struct CachedReplay {
  size_t events = static_cast<size_t>(-1);
  bool adopt = false;
};

std::map<Profile*, CachedReplay>& Replays() {
  static base::NoDestructor<std::map<Profile*, CachedReplay>> replays;
  return *replays;
}

void Note(BrowserWindowInterface* browser,
          int kind,
          const std::string& activity_id) {
  WorkspaceService* service = ServiceOf(browser);
  if (!service || !ReflexOn(browser->GetProfile())) {
    return;
  }
  auto activity = service->model().activities.find(activity_id);
  if (activity != service->model().activities.end()) {
    service->RecordEvent(kind, activity_id, activity->second.space_id);
  }
}

}  // namespace

bool ReflexOn(Profile* profile) {
  return profile && base::FeatureList::IsEnabled(kRamosusReflex) &&
         WorkspaceService::IsEnabledFor(profile) && LearnsFromUse(profile);
}

void NoteActivityPaused(BrowserWindowInterface* browser,
                        const std::string& activity_id) {
  Note(browser, ready::kPause, activity_id);
}

void NoteActivityResumed(BrowserWindowInterface* browser,
                         const std::string& activity_id) {
  Note(browser, ready::kResume, activity_id);
}

std::vector<workspace::Activity> OrderForShelf(
    BrowserWindowInterface* browser,
    std::vector<workspace::Activity> paused) {
  WorkspaceService* service = ServiceOf(browser);
  if (!service || paused.size() < 2 || !ReflexOn(browser->GetProfile())) {
    return paused;
  }
  const std::vector<ready::Event>& events = service->Events();
  CachedReplay& cached = Replays()[browser->GetProfile()];
  if (cached.events != events.size()) {
    cached.events = events.size();
    cached.adopt = ready::ReplayResumes(events, &LocalSlot).adopt;
  }
  if (!cached.adopt) {
    return paused;  // H5 not met: most recently paused, as before.
  }
  std::vector<ready::Candidate> candidates;
  for (const workspace::Activity& a : paused) {
    candidates.push_back({a.id, a.last_open.value_or(0),
                          a.last_pause.value_or(0), a.done});
  }
  const std::vector<std::string> order =
      ready::RankByScore(candidates, events, Now(), &LocalSlot);
  std::vector<workspace::Activity> sorted;
  for (const std::string& id : order) {
    for (const workspace::Activity& a : paused) {
      if (a.id == id) {
        sorted.push_back(a);
      }
    }
  }
  return sorted;
}

}  // namespace mori

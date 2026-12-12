// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_trails.h"

#include <map>
#include <string>
#include <utility>

#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/ramosus/ramosus_little.h"
#include "chrome/browser/ui/views/ramosus/ramosus_page_binding.h"
#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"
#include "chrome/browser/ui/views/ramosus/ramosus_trails_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "content/public/browser/web_contents.h"

namespace mori {

namespace {

int64_t Now() {
  return base::Time::Now().ToDeltaSinceWindowsEpoch().InMicroseconds();
}

// The last page used in each window, and when.
struct LastUse {
  std::string key;
  int64_t at = 0;
};

std::map<BrowserWindowInterface*, LastUse>& LastUses() {
  static base::NoDestructor<std::map<BrowserWindowInterface*, LastUse>> uses;
  return *uses;
}

std::map<BrowserWindowInterface*, base::CallbackListSubscription>&
Subscriptions() {
  static base::NoDestructor<
      std::map<BrowserWindowInterface*, base::CallbackListSubscription>>
      subscriptions;
  return *subscriptions;
}

WorkspaceService* LoadedService(Profile* profile) {
  WorkspaceService* service = WorkspaceService::For(profile);
  return service && service->loaded() ? service : nullptr;
}

}  // namespace

bool TrailsOn(Profile* profile) {
  return profile && base::FeatureList::IsEnabled(kRamosusTrails) &&
         WorkspaceService::IsEnabledFor(profile) && LearnsFromUse(profile);
}

void NoteTrailUse(BrowserWindowInterface* browser,
                  content::WebContents* contents) {
  Profile* profile = browser->GetProfile();
  WorkspaceService* service = LoadedService(profile);
  if (!contents || !service || !TrailsOn(profile)) {
    return;
  }
  const std::string key = workspace::TrailKeyOf(
      contents->GetLastCommittedURL(),
      workspace::ParseExcludedSites(LearningExcludedSites(profile)));
  const int64_t now = Now();
  if (!Subscriptions().contains(browser)) {
    Subscriptions()[browser] =
        browser->RegisterBrowserDidClose(base::BindRepeating(
            [](BrowserWindowInterface* closed) {
              LastUses().erase(closed);
              const uintptr_t key = reinterpret_cast<uintptr_t>(closed);
              base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
                  FROM_HERE, base::BindOnce(
                                 [](uintptr_t key) {
                                   std::erase_if(
                                       Subscriptions(), [key](const auto& e) {
                                         return reinterpret_cast<uintptr_t>(
                                                    e.first) == key;
                                       });
                                 },
                                 key));
            }));
  }
  LastUse& last = LastUses()[browser];
  if (workspace::Continues(last.key, last.at, key, now)) {
    service->ReinforceTrail(last.key, key);
  }
  // An excluded or internal page breaks the chain (nothing links across it).
  last = {key, now};
}

std::vector<GURL> TrailSuggestions(BrowserWindowInterface* browser,
                                   const GURL& current) {
  std::vector<GURL> out;
  Profile* profile = browser->GetProfile();
  WorkspaceService* service = LoadedService(profile);
  if (!service || !TrailsOn(profile)) {
    return out;
  }
  const std::vector<std::string> excluded =
      workspace::ParseExcludedSites(LearningExcludedSites(profile));
  const std::string from = workspace::TrailKeyOf(current, excluded);
  if (from.empty()) {
    return out;
  }
  for (const workspace::TrailEdge& edge : service->TrailsFrom(from)) {
    GURL url(edge.to);
    if (url.is_valid() && !workspace::TrailKeyOf(url, excluded).empty()) {
      out.push_back(url);
    }
  }
  return out;
}

std::optional<std::string> SavedPageForTrail(BrowserWindowInterface* browser,
                                             const GURL& url) {
  WorkspaceService* service = LoadedService(browser->GetProfile());
  const std::string key = workspace::TrailKeyOf(url);
  if (!service || key.empty()) {
    return std::nullopt;
  }
  for (const auto& [id, page] : service->model().pages) {
    if (page.container == workspace::Container::kLater &&
        page.space_id == WorkspaceSpaceOf(browser) &&
        workspace::TrailKeyOf(GURL(page.url)) == key &&
        !TabForPage(browser->GetProfile(), id)) {
      return id;
    }
  }
  return std::nullopt;
}

void ForgetLearning(BrowserWindowInterface* browser) {
  WorkspaceService* service = LoadedService(browser->GetProfile());
  if (!service) {
    return;
  }
  service->ForgetTrails();
  service->ForgetEvents();  // Ready's pauses and resumes (11.2).
  service->SetMeta("auto_rule_stats", "{}");
  for (const auto& [id, page] : service->model().pages) {
    if (page.use_days != 0 || page.last_use_day != 0) {
      workspace::Page reset = page;
      reset.use_days = 0;
      reset.last_use_day = 0;
      service->PutPage(reset);
    }
  }
  LastUses().clear();
  service->FlushNow();
  ShowToast(browser, u"Forgot learned routes and suggestions", "trash");
}

}  // namespace mori

// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_search_engines.h"

#include <map>
#include <memory>
#include <string>

#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/ui/views/ramosus/ramosus_little.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_data.h"
#include "components/search_engines/template_url_service.h"
#include "url/gurl.h"

namespace mori {

namespace {

// Waiting for a profile's engine list to load.
std::map<Profile*, base::CallbackListSubscription>& Waiting() {
  static base::NoDestructor<std::map<Profile*, base::CallbackListSubscription>>
      waiting;
  return *waiting;
}

void Apply(Profile* profile) {
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(profile);
  if (!service || !service->loaded()) {
    return;
  }
  for (const SearchEngine& engine : kSearchEngines) {
    const std::u16string keyword(engine.keyword);
    if (service->GetTemplateURLForKeyword(keyword)) {
      continue;
    }
    TemplateURLData data;
    data.SetShortName(engine.label);
    data.SetKeyword(keyword);
    data.SetURL(std::string(engine.search_url));
    data.suggestions_url = std::string(engine.suggest_url);
    data.favicon_url = GURL(std::string(engine.favicon_url));
    data.safe_for_autoreplace = false;
    data.is_active = TemplateURLData::ActiveStatus::kTrue;
    service->Add(std::make_unique<TemplateURL>(data));
  }
  if (SearchEnginesSetUp(profile)) {
    return;  // The default is the user's from here on.
  }
  if (TemplateURL* google = service->GetTemplateURLForKeyword(
          std::u16string(kSearchEngines[0].keyword));
      google && service->CanMakeDefault(google)) {
    service->SetUserSelectedDefaultSearchProvider(google);
  }
  SetSearchEnginesSetUp(profile);
}

}  // namespace

void SetUpSearchEngines(Profile* profile) {
  if (!profile || profile->IsOffTheRecord() || Waiting().contains(profile)) {
    return;
  }
  WhenMoriSettingsLoaded(
      profile, base::BindOnce(
                   [](Profile* profile) {
                     TemplateURLService* service =
                         TemplateURLServiceFactory::GetForProfile(profile);
                     if (!service) {
                       return;
                     }
                     if (service->loaded()) {
                       Apply(profile);
                       return;
                     }
                     Waiting()[profile] = service->RegisterOnLoadedCallback(
                         base::BindOnce(
                             [](Profile* profile) {
                               Apply(profile);
                               // Not from inside its own notification.
                               base::SingleThreadTaskRunner::GetCurrentDefault()
                                   ->PostTask(FROM_HERE,
                                              base::BindOnce(
                                                  [](Profile* profile) {
                                                    Waiting().erase(profile);
                                                  },
                                                  profile));
                             },
                             profile));
                     service->Load();
                   },
                   profile));
}

}  // namespace mori

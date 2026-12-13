// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_identity_links.h"

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/hash/sha1.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_window.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/ui/browser_tabrestore.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_json_file.h"
#include "chrome/browser/ui/views/ramosus/ramosus_little.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/serialized_user_agent_override.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/base_window.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace mori {
namespace {

constexpr char kFileName[] = "Ramosus Identities.json";
// After a window is created: long enough for session restore to start, so
// IsRestoring() tells whether to wait for its callback instead.
constexpr base::TimeDelta kAfterWindowCreated = base::Seconds(2);

ProfileManager* Manager() {
  return g_browser_process ? g_browser_process->profile_manager() : nullptr;
}

base::FilePath PathForKey(const std::string& key) {
  ProfileManager* manager = Manager();
  if (!manager || !routing::IsValidProfileKey(key)) {
    return base::FilePath();
  }
  return manager->user_data_dir().Append(base::FilePath::FromUTF8Unsafe(key));
}

// The profile list's entry for `key`, if it is listed and not omitted (an
// omitted profile is one the user removed from the picker, or an ephemeral
// one being deleted).
ProfileAttributesEntry* ListedEntry(const std::string& key) {
  ProfileManager* manager = Manager();
  const base::FilePath path = PathForKey(key);
  if (!manager || path.empty()) {
    return nullptr;
  }
  ProfileAttributesEntry* entry =
      manager->GetProfileAttributesStorage().GetProfileAttributesWithPath(path);
  return entry && !entry->IsOmitted() ? entry : nullptr;
}

// A normal tabbed window of `profile` that links and favorites can go to.
bool IsTabWindowOf(BrowserWindowInterface* browser, Profile* profile) {
  return browser && browser->GetProfile() == profile &&
         browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
         !browser->IsDeleteScheduled() && !IsLittleWindow(browser);
}

// `profile`'s tabbed windows, most recently active first.
std::vector<BrowserWindowInterface*> TabWindowsOf(Profile* profile) {
  std::vector<BrowserWindowInterface*> windows;
  if (GlobalBrowserCollection* browsers =
          GlobalBrowserCollection::GetInstance()) {
    browsers->ForEach(
        [&](BrowserWindowInterface* browser) {
          if (IsTabWindowOf(browser, profile)) {
            windows.push_back(browser);
          }
          return true;
        },
        BrowserCollection::Order::kActivation);
  }
  return windows;
}

int64_t NowMicros() {
  return base::Time::Now().ToDeltaSinceWindowsEpoch().InMicroseconds();
}

// A favorite's id: the same shareable address (routing::ShareableFavoriteUrl)
// is the same favorite in every profile.
std::string FavoriteIdFor(const std::string& shareable_url) {
  return base::HexEncode(base::SHA1HashString(shareable_url));
}

// Whether opening a window of `profile_key` needs the user to sign in first
// (the force-sign-in policy locked it). profiles::OpenBrowserWindowForProfile
// checks this itself (profile_window.cc) and shows the profile picker; every
// path here that could open a window without it (a Little window, loading
// the profile) checks it first.
bool SigninRequired(const std::string& profile_key) {
  ProfileAttributesEntry* entry = ListedEntry(profile_key);
  return entry && entry->IsSigninRequired();
}

// ---- The shared file -------------------------------------------------------

class IdentityLinksStore {
 public:
  static IdentityLinksStore& Get() {
    static base::NoDestructor<IdentityLinksStore> store;
    return *store;
  }

  IdentityLinksStore() = default;

  void Start() {
    if (file_) {
      return;
    }
    ProfileManager* manager = Manager();
    if (!manager) {
      return;
    }
    file_ = std::make_unique<JsonFile>(
        manager->user_data_dir().AppendASCII(kFileName),
        base::BindOnce(&IdentityLinksStore::OnLoaded, base::Unretained(this)));
    restored_ = SessionRestore::RegisterOnSessionRestoredCallback(
        base::BindRepeating(&IdentityLinksStore::OnSessionRestored,
                            base::Unretained(this)));
  }

  bool loaded() const { return loaded_; }

  base::CallbackListSubscription Add(base::RepeatingClosure callback) {
    return callbacks_.Add(std::move(callback));
  }

  const std::vector<routing::Rule>& rules() const { return rules_; }
  void SetRules(std::vector<routing::Rule> rules) {
    if (!loaded_) {
      return;
    }
    // Round trip through the stored form: normalized, valid, capped.
    const base::ListValue list = routing::SerializeRules(rules);
    rules_ = routing::ParseRules(&list);
    Save();
  }

  routing::FavoritesSharing SharingFor(const std::string& key) const {
    return routing::SharingFor(sharing_, key);
  }
  void SetSharing(const std::string& key, routing::FavoritesSharing sharing) {
    if (!loaded_ || !routing::IsValidProfileKey(key)) {
      return;
    }
    if (sharing == routing::FavoritesSharing::kShared) {
      sharing_[key] = sharing;
    } else {
      // Leaving the group: what the others already have stays with them,
      // but what only this profile contributed leaves the group, so a
      // profile that joins later never receives it.
      group_ = routing::WithoutSoleContributions(group_, published_, key);
      sharing_.erase(key);
      published_.erase(key);
      declined_.erase(key);
    }
    Save();
  }

  // A deleted profile: its consent, its records, its sole contributions and
  // the rules that send links to it all go. Before the file is read, done
  // as soon as it is.
  void ForgetProfile(const std::string& key) {
    if (!routing::IsValidProfileKey(key)) {
      return;
    }
    turn_taken_.erase(key);
    if (!loaded_) {
      pending_forget_.insert(key);
      return;
    }
    group_ = routing::WithoutSoleContributions(group_, published_, key);
    sharing_.erase(key);
    published_.erase(key);
    declined_.erase(key);
    std::erase_if(rules_, [&key](const routing::Rule& rule) {
      return rule.destination.profile_key == key;
    });
    Save();
  }
  int SharedCount() const {
    int count = 0;
    for (const auto& [key, sharing] : sharing_) {
      if (sharing == routing::FavoritesSharing::kShared && ListedEntry(key)) {
        ++count;
      }
    }
    return count;
  }

  // ---- Favorites: one profile's turn ----

  // Runs SyncProfileFavorites for `profile` and adds what it lacks to its
  // most recently active window. Returns false when the turn could not be
  // taken yet (no window, still restoring), so it is tried again later.
  bool TakeFavoritesTurn(Profile* profile) {
    if (!loaded_ || !IdentitiesEnabled() || !profile ||
        !profile->IsRegularProfile()) {
      return true;
    }
    const std::string key = IdentityKeyOf(profile);
    if (SharingFor(key) != routing::FavoritesSharing::kShared ||
        SharedCount() < 2) {
      return true;
    }
    if (SessionRestore::IsRestoring(profile)) {
      return false;
    }
    const std::vector<BrowserWindowInterface*> windows = TabWindowsOf(profile);
    if (windows.empty()) {
      return false;
    }
    // What the profile has: the pinned tabs of all its windows.
    std::vector<routing::FavoriteEntry> own;
    std::set<std::string> own_urls;
    for (BrowserWindowInterface* window : windows) {
      TabStripModel* model = window->GetTabStripModel();
      if (!model) {
        continue;
      }
      for (int i = 0; i < model->IndexOfFirstNonPinnedTab(); ++i) {
        content::WebContents* contents = model->GetWebContentsAt(i);
        if (!contents) {
          continue;
        }
        GURL url = contents->GetLastCommittedURL();
        if (!url.is_valid() || url.is_empty()) {
          url = contents->GetVisibleURL();
        }
        // Never user name, password, fragment or secret-looking query
        // parameters: see routing::ShareableFavoriteUrl.
        const std::optional<std::string> shareable =
            routing::ShareableFavoriteUrl(url);
        if (!shareable || !own_urls.insert(*shareable).second) {
          continue;
        }
        // Only the address and the title: nothing else of the tab.
        std::string title;
        base::TruncateUTF8ToByteSize(base::UTF16ToUTF8(contents->GetTitle()),
                                     routing::kMaxFavoriteTitleLength, &title);
        own.push_back({FavoriteIdFor(*shareable), *shareable, title, 0,
                       false});
      }
    }
    routing::ProfileFavoritesSync turn = routing::SyncProfileFavorites(
        group_, own, published_[key], declined_[key], NowMicros());

    // Added unloaded and unselected at the end of the favorites, as session
    // restore makes tabs: nothing loads until the user opens one.
    BrowserWindowInterface* window = windows.front();
    for (const routing::FavoriteEntry& entry : turn.to_add) {
      TabStripModel* model = window->GetTabStripModel();
      const std::optional<std::string> shareable =
          routing::ShareableFavoriteUrl(GURL(entry.url));
      if (!model || !shareable || own_urls.contains(*shareable)) {
        continue;  // Never a second copy of a favorite it has.
      }
      sessions::SerializedNavigationEntry navigation;
      navigation.set_index(0);
      navigation.set_virtual_url(GURL(entry.url));
      navigation.set_title(base::UTF8ToUTF16(entry.title));
      navigation.set_transition_type(ui::PAGE_TRANSITION_AUTO_BOOKMARK);
      navigation.set_timestamp(base::Time::Now());
      const sessions::SerializedNavigationEntry entries[] = {navigation};
      if (chrome::AddRestoredTab(
              window, entries, model->IndexOfFirstNonPinnedTab(), 0,
              std::string(), std::nullopt, /*select=*/false, /*pin=*/true,
              base::TimeTicks(), base::Time(), nullptr,
              sessions::SerializedUserAgentOverride(), {},
              /*from_session_restore=*/false, std::nullopt)) {
        // Now this profile's too: removing it later declines it.
        turn.published.push_back(entry.id);
      }
    }
    group_ = std::move(turn.group);
    published_[key] = std::move(turn.published);
    declined_[key] = std::move(turn.declined);
    Save();
    return true;
  }

  // Once per launch per profile (and again after it is unloaded).
  void MaybeTakeTurnOnce(Profile* profile) {
    if (!profile || !profile->IsRegularProfile()) {
      return;
    }
    const std::string key = IdentityKeyOf(profile);
    if (turn_taken_.contains(key)) {
      return;
    }
    if (TakeFavoritesTurn(profile)) {
      turn_taken_.insert(key);
    }
  }

  // Every loaded shared profile, twice, so the first also gets what the
  // later ones bring.
  void TakeAllTurnsNow() {
    ProfileManager* manager = Manager();
    if (!manager) {
      return;
    }
    for (int pass = 0; pass < 2; ++pass) {
      for (Profile* profile : manager->GetLoadedProfiles()) {
        if (profile->IsRegularProfile() && TakeFavoritesTurn(profile)) {
          turn_taken_.insert(IdentityKeyOf(profile));
        }
      }
    }
  }

  void ForgetTurn(const std::string& key) { turn_taken_.erase(key); }

  // Later, by path: the profile may be gone by then.
  void MaybeTakeTurnSoon(const base::FilePath& path, base::TimeDelta delay) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::FilePath path) {
              ProfileManager* manager = Manager();
              if (Profile* profile =
                      manager ? manager->GetProfileByPath(path) : nullptr) {
                IdentityLinksStore::Get().MaybeTakeTurnOnce(profile);
              }
            },
            path),
        delay);
  }

 private:
  void OnLoaded(std::optional<base::Value> value) {
    if (value && value->is_dict()) {
      const base::DictValue& dict = value->GetDict();
      rules_ = routing::ParseRules(dict.FindList("link_rules"));
      sharing_ = routing::ParseSharingMap(dict.FindDict("favorites_sharing"));
      group_ = routing::ParseFavorites(dict.FindList("shared_favorites"));
      published_ = routing::ParseIdLists(dict.FindDict("favorites_published"));
      declined_ = routing::ParseIdLists(dict.FindDict("favorites_declined"));
    }
    loaded_ = true;
    for (const std::string& key : std::exchange(pending_forget_, {})) {
      ForgetProfile(key);
    }
    callbacks_.Notify();
    // Profiles that were restored before the file was read.
    if (ProfileManager* manager = Manager()) {
      for (Profile* profile : manager->GetLoadedProfiles()) {
        MaybeTakeTurnOnce(profile);
      }
    }
  }

  void OnSessionRestored(Profile* profile, int /*tabs*/) {
    if (profile && profile->IsRegularProfile()) {
      MaybeTakeTurnSoon(profile->GetPath(), base::TimeDelta());
    }
  }

  void Save() {
    if (!loaded_ || !file_) {
      return;
    }
    base::DictValue dict;
    dict.Set("link_rules", routing::SerializeRules(rules_));
    dict.Set("favorites_sharing", routing::SerializeSharingMap(sharing_));
    dict.Set("shared_favorites", routing::SerializeFavorites(group_));
    dict.Set("favorites_published", routing::SerializeIdLists(published_));
    dict.Set("favorites_declined", routing::SerializeIdLists(declined_));
    file_->Write(base::Value(std::move(dict)));
    callbacks_.Notify();
  }

  bool loaded_ = false;
  std::vector<routing::Rule> rules_;
  std::map<std::string, routing::FavoritesSharing> sharing_;
  std::vector<routing::FavoriteEntry> group_;
  std::map<std::string, std::vector<std::string>> published_;
  std::map<std::string, std::vector<std::string>> declined_;
  std::set<std::string> turn_taken_;
  std::set<std::string> pending_forget_;
  base::RepeatingClosureList callbacks_;
  base::CallbackListSubscription restored_;
  // Last: its load callback uses the members above.
  std::unique_ptr<JsonFile> file_;
};

// ---- Opening a routed link --------------------------------------------------

// Today's behaviour, for when a rule could not be followed.
void OpenAsBefore(const base::FilePath& from_path, const GURL& url) {
  ProfileManager* manager = Manager();
  Profile* from = manager ? manager->GetProfileByPath(from_path) : nullptr;
  if (!from) {
    return;
  }
  if (LinksOpenInLittle(from)) {
    OpenLittleWindow(from, url);
    return;
  }
  NavigateParams params(from, url, ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  params.disposition = WindowOpenDisposition::NEW_FOREGROUND_TAB;
  params.window_action = NavigateParams::WindowAction::kShowWindow;
  Navigate(&params);
}

bool HasSpace(Profile* profile, const std::string& space_id) {
  for (const SpaceInfo& info : ListSpaces(profile)) {
    if (info.id == space_id) {
      return true;
    }
  }
  return false;
}

// A tab for `url` in `window`, showing `space_id` first when it is one of
// the profile's Spaces and they are read.
void OpenInWindow(BrowserWindowInterface* window,
                  const GURL& url,
                  const std::string& space_id) {
  Profile* profile = window->GetProfile();
  if (!space_id.empty() && SpacesReady(profile) &&
      ShownSpaceIdFor(window) != space_id && HasSpace(profile, space_id)) {
    SwitchSpace(window, space_id);
  }
  NavigateParams params(window, url, ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  params.disposition = WindowOpenDisposition::NEW_FOREGROUND_TAB;
  params.window_action = NavigateParams::WindowAction::kShowWindow;
  Navigate(&params);
  // Also a window a handoff ordered out comes back.
  window->GetWindow()->Show();
  window->GetWindow()->Activate();
}

void OpenInProfile(Profile* profile,
                   const GURL& url,
                   const routing::Destination& destination,
                   const base::FilePath& from_path) {
  // A locked profile (force sign-in) never gets a window from a rule: the
  // link opens as without one. (OpenLittleWindow would build the window
  // directly, skipping the lock check of OpenBrowserWindowForProfile.)
  if (SigninRequired(IdentityKeyOf(profile))) {
    OpenAsBefore(from_path, url);
    return;
  }
  if (destination.little) {
    OpenLittleWindow(profile, url);
    return;
  }
  // A window that already shows the Space (one Space per window, so another
  // window would only offer "Move Here"), else the most recent one.
  const std::vector<BrowserWindowInterface*> windows = TabWindowsOf(profile);
  BrowserWindowInterface* target = windows.empty() ? nullptr : windows.front();
  if (!destination.space_id.empty()) {
    for (BrowserWindowInterface* window : windows) {
      if (ShownSpaceIdFor(window) == destination.space_id) {
        target = window;
        break;
      }
    }
  }
  if (target) {
    OpenInWindow(target, url, destination.space_id);
    return;
  }
  profiles::OpenBrowserWindowForProfile(
      base::BindOnce(
          [](GURL url, std::string space_id, base::FilePath from_path,
             base::FilePath profile_path, BrowserWindowInterface* opened) {
            // The callback gets the first window of any type made for the
            // profile (BrowserAddedForProfileObserver): a restored popup,
            // app or Little window, or an off-the-record one when incognito
            // is forced. Only a normal tabbed window of the profile is used.
            ProfileManager* manager = Manager();
            Profile* profile =
                manager ? manager->GetProfileByPath(profile_path) : nullptr;
            if (!profile || !IsTabWindowOf(opened, profile)) {
              const std::vector<BrowserWindowInterface*> windows =
                  profile ? TabWindowsOf(profile)
                          : std::vector<BrowserWindowInterface*>();
              opened = windows.empty() ? nullptr : windows.front();
            }
            if (opened) {
              OpenInWindow(opened, url, space_id);
            } else {
              OpenAsBefore(from_path, url);
            }
          },
          url, destination.space_id, from_path, profile->GetPath()),
      /*always_create=*/false, /*is_new_profile=*/false,
      /*open_command_line_urls=*/false, profile);
}

}  // namespace

void StartIdentityLinks() {
  if (IdentitiesEnabled()) {
    IdentityLinksStore::Get().Start();
  }
}

bool IdentityLinksReady() {
  return IdentityLinksStore::Get().loaded();
}

base::CallbackListSubscription AddIdentityLinksCallback(
    base::RepeatingClosure callback) {
  StartIdentityLinks();
  return IdentityLinksStore::Get().Add(std::move(callback));
}

std::vector<routing::Rule> LinkRules() {
  return IdentityLinksStore::Get().rules();
}

void SetLinkRules(std::vector<routing::Rule> rules) {
  IdentityLinksStore::Get().SetRules(std::move(rules));
}

std::vector<IdentityChoice> ListIdentityChoices() {
  std::vector<IdentityChoice> choices;
  ProfileManager* manager = Manager();
  if (!manager) {
    return choices;
  }
  const ProfileAttributesStorage& storage =
      manager->GetProfileAttributesStorage();
  for (ProfileAttributesEntry* entry :
       storage.GetAllProfilesAttributesSortedForDisplay()) {
    if (!entry || entry->IsOmitted()) {
      continue;
    }
    IdentityChoice choice;
    choice.key = entry->GetPath().BaseName().AsUTF8Unsafe();
    choice.name = entry->GetName();
    // Never loads a profile: Spaces only for the loaded ones.
    Profile* profile = manager->GetProfileByPath(entry->GetPath());
    if (profile && profile->IsRegularProfile() && SpacesReady(profile)) {
      choice.loaded = true;
      for (const SpaceInfo& info : ListSpaces(profile)) {
        choice.spaces.emplace_back(info.id, info.name);
      }
    }
    choices.push_back(std::move(choice));
  }
  return choices;
}

std::optional<routing::Destination> RouteLinkFrom(Profile* from,
                                                  const GURL& url) {
  if (!IdentitiesEnabled() || !from || !from->IsRegularProfile()) {
    return std::nullopt;
  }
  IdentityLinksStore& store = IdentityLinksStore::Get();
  store.Start();
  if (!store.loaded()) {
    return std::nullopt;
  }
  // The sending app is not known here (PROFILES_SPEC 3.3): app rules never
  // match.
  std::optional<routing::Destination> destination =
      routing::Route(url, /*source_app=*/std::string_view(), store.rules());
  if (!destination || !ListedEntry(destination->profile_key)) {
    return std::nullopt;
  }
  return destination;
}

void OpenRoutedLink(Profile* from,
                    const GURL& url,
                    const routing::Destination& destination) {
  const base::FilePath from_path = from->GetOriginalProfile()->GetPath();
  ProfileManager* manager = Manager();
  const base::FilePath path = PathForKey(destination.profile_key);
  // Not listed, or locked by force sign-in: never loaded or opened here.
  if (!manager || path.empty() || !ListedEntry(destination.profile_key) ||
      SigninRequired(destination.profile_key)) {
    OpenAsBefore(from_path, url);
    return;
  }
  if (Profile* loaded = manager->GetProfileByPath(path);
      loaded && loaded->IsRegularProfile()) {
    OpenInProfile(loaded, url, destination, from_path);
    return;
  }
  // Loaded only now, because the user's rule sends this link there. For a
  // profile that is not on disk the callback runs at once with nullptr
  // (ProfileManager::LoadProfileByPath), which falls back.
  manager->LoadProfileByPath(
      path, /*incognito=*/false,
      base::BindOnce(
          [](GURL url, routing::Destination destination,
             base::FilePath from_path, Profile* profile) {
            if (profile && profile->IsRegularProfile()) {
              OpenInProfile(profile, url, destination, from_path);
            } else {
              OpenAsBefore(from_path, url);
            }
          },
          url, destination, from_path));
}

routing::FavoritesSharing FavoritesSharingOf(const std::string& profile_key) {
  return IdentityLinksStore::Get().SharingFor(profile_key);
}

void SetFavoritesSharing(const std::string& profile_key,
                         routing::FavoritesSharing sharing) {
  IdentityLinksStore& store = IdentityLinksStore::Get();
  if (!store.loaded()) {
    return;
  }
  store.SetSharing(profile_key, sharing);
  if (sharing == routing::FavoritesSharing::kShared) {
    // After the click that chose it: this adds tabs to windows.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce([] {
          IdentityLinksStore::Get().TakeAllTurnsNow();
        }));
  }
}

void NoteBrowserCreatedForFavorites(BrowserWindowInterface* browser) {
  if (!IdentitiesEnabled() || !browser) {
    return;
  }
  Profile* profile = browser->GetProfile();
  if (!profile || !profile->IsRegularProfile()) {
    return;
  }
  IdentityLinksStore::Get().MaybeTakeTurnSoon(profile->GetPath(),
                                              kAfterWindowCreated);
}

void ForgetFavoritesTurn(const std::string& profile_key) {
  IdentityLinksStore::Get().ForgetTurn(profile_key);
}

void ForgetIdentityLinksFor(const std::string& profile_key) {
  if (!IdentitiesEnabled()) {
    return;
  }
  IdentityLinksStore& store = IdentityLinksStore::Get();
  store.Start();
  store.ForgetProfile(profile_key);
}

}  // namespace mori

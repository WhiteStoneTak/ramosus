// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Identities P3 at runtime (docs/ramosus/PROFILES_SPEC.md 3.3), behind
// kRamosusIdentities (default off). With the flag off nothing here runs: the
// Little hook asks RouteLinkFrom only when the flag is on, Settings shows the
// Profiles controls only when it is on, and the store is never read.
//
//   - Link routing ("Air Traffic Control"): a link another app hands to the
//     running browser goes to the Identity and Space of the first matching
//     rule (routing::Route), as a tab or in a Little window. Only host rules
//     work: the sending app is not passed to the hook (see the spec), so
//     rules by app are kept in the file but never match.
//   - Favorites sharing: each Identity keeps its own Favorites (the default)
//     or takes part in a shared group. Only Ramosus favorites (a pinned tab's
//     address and title) move, and only between profiles set to Shared;
//     cookies, sign-ins, history, passwords and extensions never leave their
//     profile. The merge runs when a shared profile is loaded (its windows
//     are restored) and when the user turns sharing on, never live.
//
// The rules and the sharing choices span profiles, so they live in one file
// in the user data directory, "Ramosus Identities.json", beside Local State
// (see the spec for why not Local State itself). Mori Sync sends named
// settings only, so this file is never synced. No network.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_IDENTITY_LINKS_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_IDENTITY_LINKS_H_

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback_forward.h"
#include "chrome/browser/ui/views/ramosus/ramosus_link_routing_core.h"

class BrowserWindowInterface;
class GURL;
class Profile;

namespace mori {

// Starts reading "Ramosus Identities.json" (once; only with the flag on).
void StartIdentityLinks();
// Whether the file has been read. Before that no link is routed and Settings
// changes are not saved.
bool IdentityLinksReady();
// Runs when the file has been read or a rule or sharing choice changed.
base::CallbackListSubscription AddIdentityLinksCallback(
    base::RepeatingClosure callback);

// ---- Rules ----

std::vector<routing::Rule> LinkRules();
// Stores `rules` (each normalized; invalid ones are dropped, at most
// routing::kMaxRules). Ignored before the file is read.
void SetLinkRules(std::vector<routing::Rule> rules);

// The Identities a rule can send links to: every profile in the profile
// list that is not omitted, in the picker's order. Spaces are known only
// for loaded profiles whose Spaces are read (a profile is never loaded to
// list them).
struct IdentityChoice {
  std::string key;
  std::u16string name;
  bool loaded = false;
  // (space id, name), in Space order.
  std::vector<std::pair<std::string, std::u16string>> spaces;
};
std::vector<IdentityChoice> ListIdentityChoices();

// The destination for `url`, handed by another app to a window of `from`,
// or nullopt to keep today's behaviour: the flag is off, `from` is not a
// regular profile, the file is not read yet, no rule matches, or the rule's
// Identity is not in the profile list.
std::optional<routing::Destination> RouteLinkFrom(Profile* from,
                                                  const GURL& url);

// Opens `url` at `destination`: loads that profile if it is not loaded
// (ProfileManager::LoadProfileByPath), then a Little window or a tab in a
// window of that profile showing the Space (a missing Space or Spaces not
// read yet: the Space the window shows). If the profile cannot be loaded or
// no window opens, the link opens as it would have without the rule: Little
// or a tab of `from`'s last window.
void OpenRoutedLink(Profile* from,
                    const GURL& url,
                    const routing::Destination& destination);

// ---- Favorites sharing ----

routing::FavoritesSharing FavoritesSharingOf(const std::string& profile_key);
// Stores the choice; turning sharing on merges the loaded shared profiles at
// once. Ignored before the file is read.
void SetFavoritesSharing(const std::string& profile_key,
                         routing::FavoritesSharing sharing);

// A window was created (IdentityDirectory): once its profile's session is
// restored, a shared profile takes its turn in the group (once per launch).
void NoteBrowserCreatedForFavorites(BrowserWindowInterface* browser);
// The profile was unloaded: it takes its turn again when loaded again.
void ForgetFavoritesTurn(const std::string& profile_key);
// The profile is being deleted (IdentityDirectory, from
// ProfileManagerObserver::OnProfileMarkedForPermanentDeletion): its sharing
// choice, its published and declined records, the favorites only it
// contributed (routing::WithoutSoleContributions) and every rule whose
// destination is that profile are removed from "Ramosus Identities.json".
void ForgetIdentityLinksFor(const std::string& profile_key);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_IDENTITY_LINKS_H_

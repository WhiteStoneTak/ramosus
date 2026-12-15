// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Identities at runtime (docs/ramosus/PROFILES_SPEC.md P2a, "one window"),
// behind kRamosusIdentities (default off). With the flag off nothing here is
// reached: the Spaces bar never asks for the merged bar and no observer is
// registered.
//
//   - The merged Spaces bar: the Spaces of every loaded regular profile
//     whose Ramosus Spaces are read, merged by identity::MergeBarOrder, other
//     Identities' chips carrying a small mark. As in Arc, every listed
//     profile is loaded at launch (no window; not ones left out of the
//     picker, locked or ephemeral) and kept loaded while the app runs, so its
//     Spaces stay in the bar after its last window closes. An Identity leaves
//     the bar when it is deleted.
//   - The window handoff: choosing another Identity's Space shows that
//     profile's window where this one is (identity::PlanHandoff), switches it
//     to the Space and orders this window out.
//   - Hidden windows are never a dead end: picking one of their Spaces from
//     any window raises them, and when the last reachable window closes, the
//     most recently hidden one is shown again.
//
// Only Ramosus data crosses profiles here, and only for display: each
// profile's Space names and icons, read from its own "Ramosus Spaces.json".
// Cookies, passwords, history and extensions stay in their profile; a
// handoff is just two windows of two profiles changing places. No network.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_IDENTITIES_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_IDENTITIES_H_

#include <map>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback_forward.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identity_core.h"

class BrowserWindowInterface;
class Profile;

namespace mori {

// Whether kRamosusIdentities is on.
bool IdentitiesEnabled();

// The profile directory's basename ("Default", "Profile 1"): the
// identity::IdentityInfo::profile_key of `profile`'s original profile.
std::string IdentityKeyOf(Profile* profile);

// The merged bar as `browser`'s window shows it.
struct IdentityBar {
  // In bar order. The current Identity's Spaces have no mark and `active`
  // means "shown in this window"; other Identities' Spaces are never active.
  std::vector<identity::BarEntry> entries;
  // profile_key -> display name, for every Identity in `entries`.
  std::map<std::string, std::u16string> names;
  std::string current_key;

  // True when another Identity's Spaces are in the bar. When false the bar
  // behaves exactly as without the flag (own order, own drag).
  bool HasOtherIdentities() const;
};
IdentityBar IdentityBarFor(BrowserWindowInterface* browser);

// Runs when the merged bar may have changed: a profile was loaded, unloaded
// or deleted, any loaded profile's Spaces changed, or the stored order
// changed. Registering starts the observers (only call with the flag on).
base::CallbackListSubscription AddIdentityBarCallback(
    base::RepeatingClosure callback);

// Stores the merged bar order (identity::BarOrderKeys) in `browser`'s
// profile's Ramosus Settings and refreshes every bar.
void SetIdentityBarOrderFor(BrowserWindowInterface* browser,
                            std::vector<std::string> keys);

// Shows the Space (profile_key, space_id) from `from`'s window: a Space of
// `from`'s own profile switches in place (or raises the window that a
// handoff hid, if that window shows it); another Identity's Space performs
// the window handoff. Does nothing for a profile that is not loaded.
void SwitchToIdentitySpace(BrowserWindowInterface* from,
                           const std::string& profile_key,
                           const std::string& space_id);

// Like SwitchToIdentitySpace, but after the current event returns: a handoff
// orders `from`'s window out and rebuilds its bar, which must not happen
// inside a click or key event of one of its views (a bar chip, a command bar
// row, a Space list row). Does nothing if `from` is gone by then.
void SwitchToIdentitySpaceSoon(BrowserWindowInterface* from,
                               const std::string& profile_key,
                               const std::string& space_id);

// ---- P2b: Space list and search ----

// Whether `browser`'s window offers the cross-Identity Space search (the
// command bar's "Go to" rows and the Space list): the flag is on, the window
// belongs to a regular profile (never incognito or Guest) and its Spaces are
// read.
bool SpaceSearchAvailable(BrowserWindowInterface* browser);

// Every Space the merged bar knows (this Identity's and every other loaded
// Identity's), as search items in bar order, each ranked by how recently it
// was shown. Recency is kept in memory only (never stored): the Spaces shown
// since launch, most recent first, then the Spaces the windows show, most
// recently active window first.
struct SpaceCatalog {
  std::vector<identity::SearchItem> items;
  std::string current_key;
  // BarKey of the Space `browser`'s window shows ("" while none).
  std::string shown_key;
};
SpaceCatalog SpaceCatalogFor(BrowserWindowInterface* browser);

// Orders `browser`'s window out the way a handoff does, so its profile's
// Spaces stay in the merged bar of the window the user is looking at (Arc
// import: one visible window for every imported profile). Does nothing, and
// returns false, unless Identities are on, `browser` is a normal tabbed window
// of a regular profile, and `keep_visible` is another visible normal window
// (the app must never be left without one).
bool TuckAwayIdentityWindow(BrowserWindowInterface* browser,
                            BrowserWindowInterface* keep_visible);

// The Space list sheet (ramosus_space_list.cc): every Space grouped by
// Identity, a search field on top, Up/Down/Return/Esc. Choosing a row calls
// SwitchToIdentitySpaceSoon. Does nothing unless SpaceSearchAvailable.
void ShowSpaceList(BrowserWindowInterface* browser);

// The loaded profile a bar key's profile part names (`browser`'s own, or
// another Identity's); null when it is not loaded.
Profile* IdentityProfileForKey(BrowserWindowInterface* browser,
                               const std::string& profile_key);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_IDENTITIES_H_

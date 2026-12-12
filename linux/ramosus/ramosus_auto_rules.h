// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_AUTO_RULES_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_AUTO_RULES_H_

#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback_forward.h"

#include "chrome/browser/ui/views/ramosus/ramosus_auto_rules_core.h"

class BrowserWindowInterface;
class Profile;

namespace tabs {
class TabInterface;
}

// Automatic rules (docs/ramosus/NEXT_GEN_SPEC.md 6.8): features that fire
// from normal use instead of waiting for a menu item, each visible and
// undone in one step. Stage 1: Name (AU-02), Pause idle Activities (AU-03),
// Resume on revisit (AU-04), Save unread tabs for Later (AU-05, in
// ramosus_tab_list.cc) and Resting (AU-09). Everything is off unless the
// RamosusAutoRules feature and the workspace are on.
namespace mori {

workspace::autorules::Mode AutoRuleMode(Profile* profile,
                                        workspace::autorules::Rule rule);
void SetAutoRuleMode(Profile* profile,
                     workspace::autorules::Rule rule,
                     workspace::autorules::Mode mode);
// The rule may act on its own now (feature on, workspace on, mode Auto).
bool AutoRuleOn(Profile* profile, workspace::autorules::Rule rule);
// The rule asks first, in the suggestion chip (mode Suggest).
bool AutoRuleSuggests(Profile* profile, workspace::autorules::Rule rule);

// 6.8.4 / 11.3: the one suggestion a window shows ("Compare side by side?"
// with "Compare"), accepted or turned down from the chip.
struct Suggestion {
  workspace::autorules::Rule rule;
  std::string key;
  std::u16string text;
  std::u16string action;
};
std::optional<Suggestion> CurrentSuggestion(BrowserWindowInterface* browser);
void AcceptSuggestion(BrowserWindowInterface* browser);
void DismissSuggestion(BrowserWindowInterface* browser);
base::CallbackListSubscription AddSuggestionChangedCallback(
    base::RepeatingClosure callback);

// Starts watching a normal window (from AttachWorkspaceWindow).
void AttachAutoRules(BrowserWindowInterface* browser);

// 6.8.3: at most one automatic structural change per three minutes per
// window. True (and the slot taken) when a rule may act and show it now.
bool TakeNoticeSlot(BrowserWindowInterface* browser);

// AU-02: a name for an Activity made from `tabs`.
std::u16string AutoActivityName(BrowserWindowInterface* browser,
                                const std::vector<tabs::TabInterface*>& tabs);
// AU-02: the Activity takes its name from the first page opened in it, as
// long as nobody renames it first.
void MarkActivityNamePending(BrowserWindowInterface* browser,
                             const std::string& activity_id);

// AU-09: paused and untouched for 14 days; the Resume shelf leaves it out.
bool IsRestingActivity(BrowserWindowInterface* browser,
                       const std::string& activity_id);

// A tab stayed selected for a second (page binding's dwell): AU-06 counts
// the day, AU-07 follows where the work is.
void NoteTabUsed(BrowserWindowInterface* browser, tabs::TabInterface* tab);

// 6.8.3 "Why is this here?": the rule that last placed the page in this
// window, as a sentence ("Grouped automatically · 10:42"), and that rule.
struct PlacementReason {
  std::u16string text;
  workspace::autorules::Rule rule;
};
std::optional<PlacementReason> ExplainPlacement(BrowserWindowInterface* browser,
                                          const std::string& page_id);

// Activities open in any window of `profile`.
std::set<std::string> OpenActivitiesAnywhere(Profile* profile);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_AUTO_RULES_H_

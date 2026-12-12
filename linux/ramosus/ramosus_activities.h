// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_ACTIVITIES_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_ACTIVITIES_H_

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace_core.h"

class BrowserWindowInterface;
class GURL;
class Profile;

namespace content {
class WebContents;
}

namespace tabs {
class TabInterface;
}

namespace views {
class View;
}

// Activities v1 (docs/ramosus/NEXT_GEN_SPEC.md 6): work units inside a Space
// that keep their pages (Kept and Loose), pause into the Resume shelf and
// come back with their split. A window shows the Activities open in it
// between the Space's folders and Today.
namespace mori {

// The Activities open in `browser`, in sidebar order.
std::vector<std::string> OpenActivities(BrowserWindowInterface* browser);
// Runs `callback` when a window's open Activities or any Activity changes.
base::CallbackListSubscription AddActivitiesChangedCallback(
    base::RepeatingClosure callback);
// Session data for the window (ramosus_activities) and its restore.
std::string EncodeOpenActivities(BrowserWindowInterface* browser);
void RestoreOpenActivities(BrowserWindowInterface* browser,
                           const std::string& encoded);

// Where a tab sits among the window's Activities: the Activity's rank in
// the window and whether the tab is Kept. Nullopt for tabs outside them.
struct ActivitySlot {
  int rank = 0;
  bool kept = false;
  std::string id;
};
std::optional<ActivitySlot> ActivitySlotOf(BrowserWindowInterface* browser,
                                           const tabs::TabInterface* tab);

// A tab of `activity_id` is in `browser`: the Activity is open there.
void NoteActivityOpenIn(BrowserWindowInterface* browser,
                        const std::string& activity_id);

// The open Activities of `from` become open in `to` (their tabs moved
// there with Move Here, NEXT_GEN_SPEC 3.6).
void MoveOpenActivities(BrowserWindowInterface* from,
                        BrowserWindowInterface* to);

// Index where Today starts: after favorites, folders and Activities.
int IndexAfterActivities(BrowserWindowInterface* browser);

// NG-ACT-01: a new Activity in the window's Space, opened here. With tabs,
// they move into it as Kept; without, a blank tab opens in it. Asks for a
// name first.
void PromptNewActivity(BrowserWindowInterface* browser,
                       std::vector<tabs::TabInterface*> tabs = {});
void MoveTabsToActivity(BrowserWindowInterface* browser,
                        const std::vector<tabs::TabInterface*>& tabs,
                        const std::string& activity_id,
                        bool kept);
void SetTabKept(BrowserWindowInterface* browser,
                tabs::TabInterface* tab,
                bool kept);
// Opens a blank tab as a Loose page of the Activity.
void NewTabInActivity(BrowserWindowInterface* browser,
                      const std::string& activity_id);

// Peripheral Signals (7.8): starts noticing finished downloads for the
// profile (once), and forgets a tab's signal when it is looked at.
void WatchDownloadSignals(Profile* profile);
void ClearPeripheralSignal(const content::WebContents* contents);

// Paths (NEXT_GEN_SPEC 9.1). Explore Another Path: a new path of the tab's
// Activity, starting with a copy of the tab's page; the current path's tabs
// are saved and the new path is shown. Keep in Main: the tab's page copied
// into Main as Kept. Switching and closing work on the Activity's current
// path (closing archives its pages, with Undo).
void ExplorePath(BrowserWindowInterface* browser, tabs::TabInterface* from);
void ExplorePathOf(BrowserWindowInterface* browser,
                   const std::string& activity_id);
void SwitchActivityPath(BrowserWindowInterface* browser,
                        const std::string& activity_id,
                        const std::string& path_id);
void KeepTabInMain(BrowserWindowInterface* browser, tabs::TabInterface* tab);
// The tab is on a path other than its Activity's Main.
bool TabIsOffMain(BrowserWindowInterface* browser,
                  const tabs::TabInterface* tab);
void CloseCurrentPath(BrowserWindowInterface* browser,
                      const std::string& activity_id);
// Compare Paths (9.1, NG-PTH-07): the current path's page beside the other
// path's most recent page, in a split that is not kept as the Scene; the
// other page opens as a plain tab (closing it changes neither path).
void ComparePaths(BrowserWindowInterface* browser,
                  const std::string& activity_id,
                  const std::string& other_path_id);

// Evidence (NEXT_GEN_SPEC 9.2). The Activity a selection from `contents`
// would be kept in: the tab's own, else the first open in the window.
std::optional<std::pair<std::string, std::u16string>> EvidenceTarget(
    BrowserWindowInterface* browser,
    content::WebContents* contents);
// Keeps the selected text as Evidence (quote, page, date, a link back to
// the passage), with Undo.
void KeepAsEvidence(BrowserWindowInterface* browser,
                    content::WebContents* contents,
                    const std::u16string& selection,
                    const GURL& page_url);
// No Activity open: a new one (named from the page) keeps the Evidence.
void KeepAsEvidenceInNewActivity(BrowserWindowInterface* browser,
                                 content::WebContents* contents,
                                 const std::u16string& selection,
                                 const GURL& page_url);

// Scene v1 (7.1): records each open Activity's split, after a split change.
void RecordActivityScenes(BrowserWindowInterface* browser);

// NG-ACT-04/05.
// `show_toast` false: no "Paused · Undo" toast (an automatic rule's Undo).
void PauseActivity(BrowserWindowInterface* browser,
                   const std::string& activity_id,
                   bool show_toast = true);
// `keep_selection`: the selected tab stays selected and no blank tab opens
// (Resume on revisit, NEXT_GEN_SPEC 6.8 AU-04).
void ResumeActivity(BrowserWindowInterface* browser,
                    const std::string& activity_id,
                    bool keep_selection = false);
// A window closing (not quitting, NEXT_GEN_SPEC 6.8 AU-03): its open
// Activities are saved as paused (scene, navigations, was_live) without
// closing anything, so the Resume shelf has them when the tabs are gone.
// Returns their ids for ReopenActivitiesAfterCancelledClose.
std::vector<std::string> PauseActivitiesForClosingWindow(
    BrowserWindowInterface* browser);
// The close was cancelled (an unload dialog): the ones still with tabs are
// open again.
void ReopenActivitiesAfterCancelledClose(
    BrowserWindowInterface* browser,
    const std::vector<std::string>& activity_ids);
void MarkActivityDone(BrowserWindowInterface* browser,
                      const std::string& activity_id);
void PromptRenameActivity(BrowserWindowInterface* browser,
                          const std::string& activity_id);
void PromptDeleteActivity(BrowserWindowInterface* browser,
                          const std::string& activity_id);
void ToggleActivityCollapsed(BrowserWindowInterface* browser,
                             const std::string& activity_id);

// Paused Activities of the window's Space, most recently paused first.
std::vector<workspace::Activity> PausedActivities(
    BrowserWindowInterface* browser);
// All Activities of the window's Space (for the Library), newest work first.
std::vector<workspace::Activity> SpaceActivities(
    BrowserWindowInterface* browser,
    bool done);

// The sidebar's views (NEXT_GEN_SPEC 6.3), placed by GetFolderRows.
std::unique_ptr<views::View> CreateActivityHeader(
    BrowserWindowInterface* browser,
    const std::string& activity_id);
std::optional<std::string> ActivityIdOfHeader(const views::View* view);
// The Resume shelf: up to three paused Activities.
std::unique_ptr<views::View> CreateResumeShelf(BrowserWindowInterface* browser);
// Focus (Responsive Folding, NEXT_GEN_SPEC 7.7): the sidebar shows only
// this Activity and a one-line summary of the rest. Per window, not saved;
// selecting a tab outside the Activity ends it.
std::optional<std::string> FocusedActivity(BrowserWindowInterface* browser);
void SetFocusedActivity(BrowserWindowInterface* browser,
                        std::optional<std::string> activity_id);
// The summary row shown while focused ("Pinned 6 · Today 12 · …"); a click
// ends Focus.
std::unique_ptr<views::View> CreateFocusSummary(
    BrowserWindowInterface* browser);

// The suggestion chip (NEXT_GEN_SPEC 6.8.4, 11.3): one quiet suggestion
// ("Compare side by side?") with its action and a dismiss button; hidden
// while there is none.
std::unique_ptr<views::View> CreateSuggestionChip(
    BrowserWindowInterface* browser);

// "Later · N", shown while Later holds pages.
std::unique_ptr<views::View> CreateLaterRow(BrowserWindowInterface* browser);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_ACTIVITIES_H_

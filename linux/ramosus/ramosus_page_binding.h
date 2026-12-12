// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_PAGE_BINDING_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_PAGE_BINDING_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "chrome/browser/ui/views/ramosus/ramosus_workspace_core.h"

class BrowserWindowInterface;
class Profile;

namespace content {
class WebContents;
}

namespace tabs {
class TabInterface;
}

// Tabs and pages (docs/ramosus/NEXT_GEN_SPEC.md 3.4, 3.5, 4.5): every tab of
// a regular window is bound to a page with a durable id, kept in the
// session as `ramosus_page`. A per-window tracker gives new tabs their place,
// keeps URL, title and container current, and records closed tabs in the
// Archive (or Later) with their navigation list.
class TabStripModel;

namespace mori {

// The page a tab is bound to, if any.
std::optional<std::string> PageIdOf(const content::WebContents* contents);
void SetPageId(content::WebContents* contents, const std::string& page_id);

// The tab bound to `page_id` in any window of `profile`.
tabs::TabInterface* TabForPage(Profile* profile, const std::string& page_id);

// A tab ScopedKeepPagesOnClose::Close asked to close: it may stay in the
// strip a moment (unload handlers) but no longer holds its page.
bool IsClosingKeepingPage(const content::WebContents* contents);

// Starts tracking `browser`'s tabs (called from CreateSidebarBar). Does
// nothing while the workspace is off.
void AttachWorkspaceWindow(BrowserWindowInterface* browser);

// The Space a window shows (the existing Spaces' active id until
// per-window Spaces land).
std::string WorkspaceSpaceOf(BrowserWindowInterface* browser);

// While alive, tabs that close in `browser` are not archived: their pages
// stay where they are, marked not live (Space switches). A live page's tab
// can finish closing later (after its unload handlers), when this scope is
// gone: close through Close(), which marks the tab so its page is kept
// whenever the removal arrives.
class ScopedKeepPagesOnClose {
 public:
  explicit ScopedKeepPagesOnClose(BrowserWindowInterface* browser);
  ScopedKeepPagesOnClose(const ScopedKeepPagesOnClose&) = delete;
  ScopedKeepPagesOnClose& operator=(const ScopedKeepPagesOnClose&) = delete;
  ~ScopedKeepPagesOnClose();

  // TabStripModel::CloseWebContentsAt, keeping the tab's page.
  void Close(TabStripModel* model, int index, uint32_t close_types);

 private:
  BrowserWindowInterface* browser_;
};

// The next tab inserted into `browser` becomes a Loose page of `activity_id`
// (New Tab in Activity).
void PlaceNextNewTabInActivity(BrowserWindowInterface* browser,
                               const std::string& activity_id);

// Later (5.3): saves the given tabs' navigations, closes them and files
// their pages under Later. Returns how many went. Shows the toast.
int SaveTabsForLater(BrowserWindowInterface* browser,
                     const std::vector<tabs::TabInterface*>& tabs,
                     std::u16string toast_text = std::u16string());

// A tab opened in the background and never selected during this run (Save
// unread tabs for Later, NEXT_GEN_SPEC 6.8 AU-05). Restored tabs count as
// seen.
bool NeverShownThisRun(const content::WebContents* contents);
// The selected tabs of `browser`.
int SaveSelectionForLater(BrowserWindowInterface* browser);

// Opens a saved page (Later, Archive, an Activity's Saved list) as a tab at
// the top of Today, with its navigation list, and moves the page to Recent.
void OpenSavedPage(BrowserWindowInterface* browser,
                   const std::string& page_id,
                   bool foreground);

// Pages of `container` in the window's Space, newest first (Later by when
// they were saved, Archive by when they were archived).
std::vector<workspace::Page> PagesIn(BrowserWindowInterface* browser,
                                     workspace::Container container);

// Removes a page from Later or Archive for good (Archive) / to the Archive
// (Later), with Undo.
void RemoveSavedPage(BrowserWindowInterface* browser,
                     const std::string& page_id);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_PAGE_BINDING_H_

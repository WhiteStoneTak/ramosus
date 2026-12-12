// The Library, as in Arc but inside the sidebar: the footer's library button
// (or Cmd+Y) turns the sidebar's favorites and tabs into the Library, with
// Spaces, Downloads, History, Bookmarks, Later, Rewind and the Archive (tabs closed by hand,
// by Clear or by auto-archive) and one search. Back, Esc or the button again
// return to the tabs.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_LIBRARY_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_LIBRARY_H_

#include <memory>
#include <string_view>

#include "base/functional/callback_forward.h"

class BrowserWindowInterface;

namespace views {
class View;
}

namespace mori {

// The library button and Cmd+Y.
void ToggleLibrary(BrowserWindowInterface* browser);

// Opens the Library at `section` ("spaces", "downloads", "history",
// "bookmarks", "later", "archive" or "rewind"; anything else is ignored). The Library
// opens in the window's sidebar, or switches section if already open. "later"
// falls back to History while the workspace is off. For the sidebar's Later
// entry and the command bar's "Open Later".
void ShowLibrarySection(BrowserWindowInterface* browser,
                        std::string_view section);

// The panel itself, for the sidebar's footer to place over the tabs.
// `close` returns to the tabs.
std::unique_ptr<views::View> CreateLibraryPanel(BrowserWindowInterface* browser,
                                                base::RepeatingClosure close);

// Shows `panel` (made by CreateLibraryPanel) with its search focused, and
// hides it again (each slides unless motion is reduced).
void OpenLibraryPanel(views::View* panel);
void CloseLibraryPanel(views::View* panel);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_LIBRARY_H_

// The Library, as in Arc but inside the sidebar: the footer's library button
// (or Cmd+Y) turns the sidebar's favorites and tabs into the Library, with
// Spaces, Downloads, History, Bookmarks and the Archive (tabs closed by hand,
// by Clear or by auto-archive) and one search. Back, Esc or the button again
// return to the tabs.

#ifndef CHROME_BROWSER_UI_VIEWS_MORI_MORI_LIBRARY_H_
#define CHROME_BROWSER_UI_VIEWS_MORI_MORI_LIBRARY_H_

#include <memory>

#include "base/functional/callback_forward.h"

class BrowserWindowInterface;

namespace views {
class View;
}

namespace mori {

// The library button and Cmd+Y.
void ToggleLibrary(BrowserWindowInterface* browser);

// The panel itself, for the sidebar's footer to place over the tabs.
// `close` returns to the tabs.
std::unique_ptr<views::View> CreateLibraryPanel(BrowserWindowInterface* browser,
                                                base::RepeatingClosure close);

// Shows `panel` (made by CreateLibraryPanel) with its search focused, and
// hides it again (each slides unless motion is reduced).
void OpenLibraryPanel(views::View* panel);
void CloseLibraryPanel(views::View* panel);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_MORI_MORI_LIBRARY_H_

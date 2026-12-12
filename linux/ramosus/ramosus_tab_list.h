// The sidebar's rows around the tabs: the shown Space's name above its saved
// tabs, the divider (with Clear) and New Tab before today's tabs, and the
// bar at the bottom (the library, the Spaces, New).
// The bar also runs Arc's auto-archive and Mori's new tab page.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_TAB_LIST_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_TAB_LIST_H_

#include <memory>
#include <optional>
#include "components/tabs/public/tab_interface.h"

class BrowserWindowInterface;

namespace views {
class View;
}

namespace mori {

// New ordinary tabs go immediately after the saved folder section.
int IndexForNewTab(BrowserWindowInterface* browser);

// Arc's "Archive Today" (Mori's Clear): closes every tab that isn't a
// favorite or in a folder, leaving a new tab. They stay in History and Reopen Closed Tab.
// Returns the blank tab left on screen in their place, if it made one.
std::optional<tabs::TabHandle> ArchiveUnpinnedTabs(
    BrowserWindowInterface* browser);

// The divider below the folder tree: a hairline with Clear, and "New Tab".
// Its class name is "MoriTabListHeader".
std::unique_ptr<views::View> CreateTabListHeader(
    BrowserWindowInterface* browser);

// The shown Space's icon and name, above its saved tabs.
// Its class name is "MoriSpaceHeader".
std::unique_ptr<views::View> CreateSpaceHeader(BrowserWindowInterface* browser);

// Shown where favorites go while there are none: a dashed well saying that
// tabs dropped there become favorites.
std::unique_ptr<views::View> CreateEmptyFavoritesHint();

// Opens or closes the Library over `browser`'s sidebar (docking a hidden
// sidebar first).
void ToggleSidebarLibrary(BrowserWindowInterface* browser);

// The bar at the bottom of the sidebar.
std::unique_ptr<views::View> CreateSidebarBar(BrowserWindowInterface* browser);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_TAB_LIST_H_

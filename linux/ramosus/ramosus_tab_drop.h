// Dragging tabs, with lines of light.
//
// While tabs are dragged inside their own window they never tear off into a
// new window:
//
// - over the tab list Chromium moves their rows, and the folder they would
//   go into lights up at its header;
// - over a folder's header, the Space's name or the favorites, the rows wait
//   in place, the destination lights up (between favorites, a line of light
//   marks the slot) and a glass ghost of the tab follows the pointer;
// - over the page, two glass halves offer to open the tab beside the page
//   you were on (the page shows it while you choose).
//
// Dragging out of the window still tears the tabs off into a new one.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_TAB_DROP_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_TAB_DROP_H_

#include <vector>

#include "components/tabs/public/tab_interface.h"

class BrowserWindowInterface;

namespace gfx {
class Point;
}

namespace mori {

// Who handles a drag at a point (UpdateSidebarTabDrag).
enum class SidebarTabDrag {
  // Over the tab list: Chromium moves the dragged rows.
  kStrip,
  // Elsewhere in the window: the rows wait in place; nothing tears off.
  kHeld,
  // Out of the window: Chromium may tear the tabs off into a new window.
  kOutside,
};

// Called by the tab drag controller each time tabs dragged in `browser`'s
// window move; lights the destination.
SidebarTabDrag UpdateSidebarTabDrag(BrowserWindowInterface* browser,
                                    const std::vector<tabs::TabHandle>& tabs,
                                    const gfx::Point& screen_point);

// In a window with the sidebar, dragging every tab (one tab in the Space,
// or all selected) is still a tab drag: Chromium would move the window
// instead (patch after-linux 0012). The window moves by its title area.
bool SidebarTabDragStaysInWindow(BrowserWindowInterface* browser);

// The drag ended (dropped or cancelled): the lights fade where they are.
void EndSidebarTabDrag(BrowserWindowInterface* browser);

// If `screen_point` is over a half of the page, opens the dragged tab in that
// half beside the page you were on (once the drag controller has let go of
// it) and returns true.
bool QueueSplitDrop(BrowserWindowInterface* browser,
                    const std::vector<tabs::TabHandle>& tabs,
                    const gfx::Point& screen_point);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_TAB_DROP_H_

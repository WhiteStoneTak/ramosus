// Peek (Arc's Peek, Zen's Glance, Mori's Peek): Alt+click on a link shows
// it in a large card over the page. The page behind dims, and round buttons
// beside the card close it, open it as a tab, or open it in a split.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_PEEK_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_PEEK_H_

#include <memory>

class BrowserWindowInterface;
class GURL;

namespace content {
class WebContents;
}

namespace tabs {
class TabInterface;
}

namespace mori {

// Gecko Docking (docs/ramosus/NEXT_GEN_SPEC.md 7.2-7.4): Peek sticks to an
// edge of the page and becomes half of a split; a split's pane floats back
// into Peek. The page is the same WebContents throughout (no reload).
enum class DockSide { kLeft, kRight, kBottom };
bool IsPeekOpen(BrowserWindowInterface* browser);
// Docks the open Peek. False when Peek is not open.
bool DockPeek(BrowserWindowInterface* browser, DockSide side);
// Takes `tab` (a pane of a split, or any tab) out of the strip into Peek.
bool FloatTabIntoPeek(BrowserWindowInterface* browser, tabs::TabInterface* tab);

// Shows `url` in Peek over `browser`'s page. False when the window has no
// Peek (an app or popup window).
bool ShowPeek(BrowserWindowInterface* browser, const GURL& url);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_PEEK_H_

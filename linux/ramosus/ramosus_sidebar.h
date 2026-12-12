// Arc's Ctrl+S (and Mori's compact mode): the sidebar hides, the page takes
// the whole window, and touching the window's left edge slides the sidebar
// in over the page until the pointer moves away.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SIDEBAR_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SIDEBAR_H_

#include <memory>

class BrowserWindowInterface;

namespace views {
class ResizeArea;
class ResizeAreaDelegate;
class View;
}

namespace mori {

// Hides or shows the sidebar of `browser`'s window.
void ToggleSidebarHidden(BrowserWindowInterface* browser);

// Whether `browser`'s sidebar is hidden.
bool IsSidebarHiddenIn(BrowserWindowInterface* browser);

// Read by the browser layout (`browser_view` is the BrowserView).
bool IsSidebarHidden(const views::View* browser_view);
// The hidden sidebar is laid out floating over the page (translated out of
// sight until the pointer reveals it).
bool IsSidebarPeeking(const views::View* browser_view);

// The floating sidebar's distance from the window edges.
inline constexpr int kSidebarPeekInset = 4;

// The sidebar's resize handle, which shows a line of light along the edge
// while the pointer rests on it or drags it (Arc). Built by the vertical tab
// strip in place of Chromium's plain ResizeArea.
std::unique_ptr<views::ResizeArea> CreateSidebarResizeArea(
    views::ResizeAreaDelegate* delegate,
    BrowserWindowInterface* browser);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SIDEBAR_H_

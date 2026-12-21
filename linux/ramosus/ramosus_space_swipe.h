// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Arc's two-finger swipe across the sidebar switches Spaces
// (ramosus_space_swipe_core.h has the rules).

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SPACE_SWIPE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SPACE_SWIPE_H_

class BrowserWindowInterface;

namespace views {
class View;
}

namespace mori {

// Once `sidebar_part` (any view inside the sidebar) joins the window, the
// whole sidebar region around it turns horizontal trackpad swipes into Space
// switches for `browser`. Swipes over the page still go back and forward.
void AttachSpaceSwipe(views::View* sidebar_part,
                      BrowserWindowInterface* browser);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SPACE_SWIPE_H_

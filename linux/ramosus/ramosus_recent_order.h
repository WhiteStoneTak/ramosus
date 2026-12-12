// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_RECENT_ORDER_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_RECENT_ORDER_H_

class BrowserWindowInterface;

namespace tabs {
class TabInterface;
}

// Move-to-Front for Today (docs/ramosus/NEXT_GEN_SPEC.md 5.2): a tab used for
// a second rises to the top of Today, unless it is among the first three or
// the sidebar is busy (pointer, drag, keyboard focus), in which case it waits
// until the sidebar is quiet. Favorites, folder tabs and split tabs never
// move. Off unless kRamosusMoveToFront is on and the setting says so.
namespace mori {

void MoveRecentToFront(BrowserWindowInterface* browser, tabs::TabInterface* tab);

// True while the pointer or keyboard focus is in the sidebar, or a tab drag
// is under way.
bool SidebarBusy(BrowserWindowInterface* browser);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_RECENT_ORDER_H_

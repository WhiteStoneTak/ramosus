// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_HOOKS_H_

#include <map>
#include <string>

class BrowserWindowInterface;

namespace content {
class WebContents;
}

// Where Chromium's session code meets Ramosus's workspace (after-linux patch
// 0007, docs/ramosus/NEXT_GEN_SPEC.md 3.6 and 13.4). The functions return
// and read whole maps, so new keys never need another Chromium patch.
namespace mori {

// A tab's durable page id (NEXT_GEN_SPEC 3.2).
inline constexpr char kTabPageKey[] = "ramosus_page";
// The Space a window shows, and the Activities open in it, in order.
inline constexpr char kWindowSpaceKey[] = "ramosus_space";
inline constexpr char kWindowActivitiesKey[] = "ramosus_activities";

// What Ramosus keeps with `contents` in the session file and in closed-tab
// entries. Empty for tabs Ramosus does not track (incognito, guest).
std::map<std::string, std::string> GetWorkspaceTabData(
    content::WebContents* contents);

// Reads the keys above back onto a restored tab, before it joins a strip.
void RestoreTabWorkspace(content::WebContents* contents,
                         const std::map<std::string, std::string>& extra_data);

// The same for a window: written with the window's session commands and
// read when session restore or Undo Close Window recreates it.
std::map<std::string, std::string> GetWorkspaceWindowData(
    BrowserWindowInterface* browser);
void RestoreWindowWorkspace(
    BrowserWindowInterface* browser,
    const std::map<std::string, std::string>& extra_data);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WORKSPACE_HOOKS_H_

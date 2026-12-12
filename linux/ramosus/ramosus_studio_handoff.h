// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Ramosus Studio Send to Agent, Visual Diff, Session Memory runtime
// (STUDIO_SPEC.md 5.3, ST3).
//
// Send to Agent: a small sheet under the toolbar asks for one line ("What
// should change?") and builds a Handoff Bundle from what Studio already
// knows about the tab: the Visual Inspector's selection and overrides, the
// element's computed style and parents (read in Studio's isolated world),
// recent console errors, recent requests (the Network domain is enabled
// only while the tab is a Studio tab), source candidates (data-ramosus-src,
// matched CSS sources), the Why Inspector's rule-based diagnoses and a
// screenshot of the element's surroundings (Page.captureScreenshot with a
// clip). Everything goes through handoff::Sanitize before it leaves the
// browser.
//
// Delivery, by owner decision clipboard and folder first (no MCP bridge, no
// network): Copy for Agent puts the Markdown on the clipboard and the
// screenshot in a new temporary file; Save to Project Folder writes a new
// <folder>/.ramosus/handoff/<time>.md and .png inside the folder the user
// chose for the site (never anywhere else, never over an existing file);
// Keep in Activity saves a summary as Evidence in the tab's Activity.
//
// Visual Diff: each handoff keeps a layout snapshot (boxes of the
// selection's surroundings plus the screenshot, animations paused while
// capturing). After the page reloads or Vite reports a hot update, or when
// the user presses Compare, Studio captures again and lists the
// differences (handoff::Diff), with a before / after screenshot toggle.
//
// Nothing here calls a model: diagnoses are the Why Inspector's rules (AI
// diagnoses are deferred, docs/ramosus/ISSUES.md).

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_HANDOFF_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_HANDOFF_H_

#include <memory>

#include "ui/gfx/geometry/rect.h"

class BrowserView;

namespace content {
class WebContents;
}  // namespace content

namespace views {
class WebView;
}  // namespace views

namespace mori::studio {

class StudioSession;

// Starts the tab's handoff side for `session`: the recent-requests ring
// (Network domain on while Studio is on) and the reload / hot-update watch
// for Visual Diff. Called by the tab helper right after the session starts.
// Does nothing with the feature off.
void WatchHandoff(StudioSession* session);

// Opens the Send to Agent sheet for `contents` in its window (the Visual
// Inspector popover's button). Does nothing with the feature off or when the
// tab is not a Studio tab.
void RequestSendToAgent(content::WebContents* contents);

// The Send to Agent sheet and Visual Diff for one browser window. Owned by
// Studio's window tracker (ramosus_studio.cc), which calls Update() with the
// active tab's session (or null) whenever the tab, its mode or the page
// view's bounds change.
class StudioHandoff {
 public:
  explicit StudioHandoff(BrowserView* browser_view);
  StudioHandoff(const StudioHandoff&) = delete;
  StudioHandoff& operator=(const StudioHandoff&) = delete;
  ~StudioHandoff();

  // `toolbar`: the Studio toolbar's bounds in BrowserView coordinates; the
  // sheet hangs below its end, under Send to Agent.
  void Update(StudioSession* session,
              views::WebView* web_view,
              const gfx::Rect& toolbar);

  // The toolbar's Send to Agent: shows or hides the sheet.
  void ToggleSheet();

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace mori::studio

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_HANDOFF_H_

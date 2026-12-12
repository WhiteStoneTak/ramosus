// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Ramosus Studio Why Inspector runtime (STUDIO_SPEC.md 5.2, ST2).
//
// Active in Debug mode on Studio tabs, and from the Visual Inspector's
// "Why?" button. Clicking an element collects its layout facts over the
// tab's in-process CDP session (CSS.getMatchedStylesForNode for the cascade
// and source lines, DOM.getBoxModel for its box, and one read-only function
// in Studio's isolated world for computed styles, ancestors, sizes and
// elementFromPoint at its center), runs the five rule-based diagnoses of
// ramosus_studio_why_core.h and shows them next to the element as
// "observation -> contributing rule & source -> try this".
//
// Owner decision: rule-based only. Nothing here calls a model or the
// network (AI diagnoses are deferred, docs/ramosus/ISSUES.md). When no rule
// matches, the panel says so and offers Chromium's DevTools.
//
// "Try" applies the suggested CSS as a temporary override through the
// Visual Inspector's stylesheet (ApplyInspectorOverrides), so it is undoable
// and disappears when Studio turns off. Nothing writes the user's files.
//
// Also here: the toolbar's error count opens a small list of the tab's
// recent console errors.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_WHY_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_WHY_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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

namespace why {

// A "Try" suggestion that is plain CSS: `selector { property: value; ... }`.
// Prose suggestions ("Remove the disabled attribute") have none.
struct TryRule {
  TryRule();
  TryRule(const TryRule&);
  TryRule& operator=(const TryRule&);
  ~TryRule();

  std::string selector;
  // (property, value), in the order written; "!important" removed (the
  // inspector stylesheet marks every override important itself).
  std::vector<std::pair<std::string, std::string>> declarations;
};

// Parses a Diagnosis::try_this. nullopt for prose, or when the selector,
// a property or a value is not safe for the inspector stylesheet
// (inspector::IsSafeSelector / IsSafeProperty / IsSafeValue).
std::optional<TryRule> ParseTryRule(std::string_view try_this);

// Caps for one tab's console error list.
inline constexpr size_t kMaxConsoleErrors = 50;
inline constexpr size_t kMaxConsoleErrorText = 300;
// Diagnoses handed to an agent at most (WhyDiagnosesFor).
inline constexpr size_t kMaxHandoffDiagnoses = 10;

}  // namespace why

// One console error of a Studio tab, newest last.
struct ConsoleError {
  std::string text;
  // "app.js:12" or "" when unknown.
  std::string location;
};

// Starts recording `session`'s console errors (uncaught exceptions,
// console.error/assert, Log entries at "error") for the toolbar list.
// Called by the tab helper right after the session starts, so the errors
// Runtime replays on enable are kept too. A new session starts a new list.
void WatchConsoleErrors(StudioSession* session);

// The tab's recent console errors (at most why::kMaxConsoleErrors), oldest
// first. Empty with the feature off.
std::vector<ConsoleError> RecentConsoleErrors(content::WebContents* contents);

// The tab's current Why Inspector result as plain sentences, one per
// rule-based diagnosis ("For <element>: observation Rule: ... Try: ..."),
// at most why::kMaxHandoffDiagnoses; candidates say so. Empty with the
// feature off or when nothing has been explained. For Send to Agent (ST3).
std::vector<std::string> WhyDiagnosesFor(content::WebContents* contents);

// Asks the Why Inspector to explain the element with `backend_node_id` on
// the tab (the Visual Inspector's "Why?"). The caller switches the tab to
// Debug mode; the panel shows the result there.
void RequestWhy(content::WebContents* contents, int backend_node_id);

// The Why Inspector and the console error list for one browser window.
// Owned by Studio's window tracker (ramosus_studio.cc), which calls Update()
// with the active tab's session (or null) whenever the tab, its mode or the
// page view's bounds change, before the Visual Inspector's Update().
class StudioWhy {
 public:
  explicit StudioWhy(BrowserView* browser_view);
  StudioWhy(const StudioWhy&) = delete;
  StudioWhy& operator=(const StudioWhy&) = delete;
  ~StudioWhy();

  // `top_inset`: the part of the page view covered by the Studio toolbar.
  void Update(StudioSession* session, views::WebView* web_view, int top_inset);

  // The toolbar's error count was pressed: shows (or hides) the active
  // tab's recent console errors below `anchor` (BrowserView coordinates).
  void ToggleConsoleErrors(const gfx::Rect& anchor);

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace mori::studio

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_WHY_H_

// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Ramosus Studio Visual Inspector runtime (STUDIO_SPEC.md 5.1, ST1).
//
// Active in Design mode on Studio tabs. Hovering the page highlights the
// element under the pointer and a click selects it (CDP Overlay inspect
// mode, with Chromium's own highlight drawn invisible). Ramosus draws the
// selection itself in Views: margin / border / padding / content bands and
// the gaps between a flex or grid container's children. Holding Option
// shows the distances between the selection and the hovered element.
//
// Edits are temporary: every override lives in one "via-inspector"
// stylesheet that Studio creates for itself (CSS.createStyleSheet with
// force) and rewrites with CSS.setStyleSheetText. Nothing touches the DOM
// or the user's files. The stylesheet is emptied when Studio turns off;
// a reload re-applies the tab's overrides until then. Undo / Redo and the
// Before / After toggle work on Ramosus's own history of overrides.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_INSPECTOR_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_INSPECTOR_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "chrome/browser/ui/views/ramosus/ramosus_studio_inspector_core.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"

class BrowserView;

namespace content {
class WebContents;
}  // namespace content

namespace views {
class WebView;
}  // namespace views

namespace mori::studio {

class StudioSession;

// StyleOverride and the pure helpers (IsSafe*, StyleSheetText,
// OverrideHistory...) are in ramosus_studio_inspector_core.h.
namespace inspector {

// The axis-aligned bounds of a CDP quad (8 numbers: x1 y1 … x4 y4). Empty
// for anything else.
gfx::RectF QuadBounds(const std::vector<double>& quad);

// One distance line for Option-measure, in the rects' coordinate space.
struct MeasureLine {
  gfx::PointF from;
  gfx::PointF to;
  double length = 0;
};

// The distances between the selected element's border box and the hovered
// one's: edge to edge when one contains the other, the gaps between them
// when they are apart, and the offsets of their top and left edges when
// they overlap. Zero-length distances are omitted.
std::vector<MeasureLine> Measure(const gfx::RectF& selected,
                                 const gfx::RectF& hovered);

// The gaps between consecutive children of a flex or grid container
// (children in DOM order): a band wherever two neighbours sit side by side
// or one above the other with space between them.
std::vector<gfx::RectF> GapBands(const std::vector<gfx::RectF>& children);

}  // namespace inspector

// What the inspector has selected on a tab, for Send to Agent (ST3).
struct InspectorSelection {
  InspectorSelection();
  InspectorSelection(const InspectorSelection&);
  InspectorSelection& operator=(const InspectorSelection&);
  ~InspectorSelection();

  // A selector that matches the element in its document ("#id" or a
  // child path from html), the tag name, and the nearest
  // data-ramosus-src value ("src/App.tsx:24:5"; empty if none).
  std::string selector;
  std::string tag;
  std::string source;
  // The source came from an ancestor (the component that rendered it).
  bool source_is_ancestor = false;
  // Border box in CSS px, relative to the viewport.
  gfx::RectF border_box;
  // Matched author rules: "selector — file:line", most specific last.
  std::vector<std::string> rule_sources;
};

// The tab's current overrides (after Undo / Redo), in the order they apply.
// Empty when the feature is off or the tab has none. For Send to Agent.
std::vector<StyleOverride> InspectorOverridesFor(
    content::WebContents* contents);
// The tab's selection, if any.
std::optional<InspectorSelection> InspectorSelectionFor(
    content::WebContents* contents);

// Applies `changes` as one undoable step of the tab's temporary overrides,
// in Studio's inspector stylesheet (the Why Inspector's "Try"). Works in any
// mode. False when the feature is off, the tab has no attached Studio
// session, `changes` is empty, or any change is unsafe or would exceed
// inspector::kMaxOverrides (then nothing is applied).
bool ApplyInspectorOverrides(content::WebContents* contents,
                             const std::vector<StyleOverride>& changes);
// Undoes the tab's last override step. False when there is none.
bool UndoInspectorOverride(content::WebContents* contents);

// The Design-mode inspector for one browser window: draws the selection
// over the page and shows the Properties popover next to it. Owned by
// Studio's window tracker (ramosus_studio.cc), which calls Update() with
// the active tab's session (or null) whenever the tab, its mode or the
// page view's bounds change.
class StudioInspector {
 public:
  explicit StudioInspector(BrowserView* browser_view);
  StudioInspector(const StudioInspector&) = delete;
  StudioInspector& operator=(const StudioInspector&) = delete;
  ~StudioInspector();

  // `top_inset`: the part of the page view covered by the Studio toolbar.
  void Update(StudioSession* session, views::WebView* web_view, int top_inset);

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace mori::studio

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_INSPECTOR_H_

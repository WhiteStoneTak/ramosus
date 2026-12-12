// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_studio_inspector.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <utility>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "build/build_config.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/path_effect.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_overlay.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio_handoff.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio_why.h"
#include "chrome/browser/ui/views/ramosus/ramosus_style.h"
#include "chrome/browser/ui/views/ramosus/ramosus_typography.h"
#include "content/public/browser/host_zoom_map.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_widget_host.h"
#include "content/public/browser/render_widget_host_observer.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"
#include "third_party/blink/public/common/input/web_input_event.h"
#include "third_party/blink/public/common/page/page_zoom.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/cursor/cursor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_elider.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view.h"
#include "ui/views/view_targeter.h"
#include "ui/views/view_targeter_delegate.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"
#include "url/gurl.h"

namespace mori::studio {

// --- InspectorSelection -------------------------------------------------------

InspectorSelection::InspectorSelection() = default;
InspectorSelection::InspectorSelection(const InspectorSelection&) = default;
InspectorSelection& InspectorSelection::operator=(const InspectorSelection&) =
    default;
InspectorSelection::~InspectorSelection() = default;

// --- Pure helpers (geometry; the rest is in ramosus_studio_inspector_core.h) -

namespace inspector {

gfx::RectF QuadBounds(const std::vector<double>& quad) {
  if (quad.size() != 8 ||
      !std::all_of(quad.begin(), quad.end(),
                   [](double v) { return std::isfinite(v); })) {
    return gfx::RectF();
  }
  double min_x = quad[0], max_x = quad[0], min_y = quad[1], max_y = quad[1];
  for (size_t i = 0; i < 8; i += 2) {
    min_x = std::min(min_x, quad[i]);
    max_x = std::max(max_x, quad[i]);
    min_y = std::min(min_y, quad[i + 1]);
    max_y = std::max(max_y, quad[i + 1]);
  }
  return gfx::RectF(min_x, min_y, max_x - min_x, max_y - min_y);
}

namespace {

bool Contains(const gfx::RectF& outer, const gfx::RectF& inner) {
  return outer.x() <= inner.x() && outer.y() <= inner.y() &&
         outer.right() >= inner.right() && outer.bottom() >= inner.bottom();
}

void AddLine(std::vector<MeasureLine>& lines,
             gfx::PointF from,
             gfx::PointF to) {
  const double length = std::hypot(to.x() - from.x(), to.y() - from.y());
  if (length >= 0.5) {
    lines.push_back({from, to, length});
  }
}

}  // namespace

std::vector<MeasureLine> Measure(const gfx::RectF& a, const gfx::RectF& b) {
  std::vector<MeasureLine> lines;
  if (a.IsEmpty() && b.IsEmpty()) {
    return lines;
  }
  if (Contains(a, b) || Contains(b, a)) {
    const gfx::RectF& outer = Contains(a, b) ? a : b;
    const gfx::RectF& inner = Contains(a, b) ? b : a;
    const float cx = inner.CenterPoint().x();
    const float cy = inner.CenterPoint().y();
    AddLine(lines, {cx, outer.y()}, {cx, inner.y()});
    AddLine(lines, {inner.right(), cy}, {outer.right(), cy});
    AddLine(lines, {cx, inner.bottom()}, {cx, outer.bottom()});
    AddLine(lines, {outer.x(), cy}, {inner.x(), cy});
    return lines;
  }
  const bool apart_x = b.x() >= a.right() || a.x() >= b.right();
  const bool apart_y = b.y() >= a.bottom() || a.y() >= b.bottom();
  if (!apart_x && !apart_y) {
    // Overlapping: how far their top and left edges are from each other.
    const float x = std::max(a.x(), b.x());
    const float y = std::max(a.y(), b.y());
    AddLine(lines, {x, std::min(a.y(), b.y())}, {x, y});
    AddLine(lines, {std::min(a.x(), b.x()), y}, {x, y});
    return lines;
  }
  if (apart_x) {
    const float top = std::max(a.y(), b.y());
    const float bottom = std::min(a.bottom(), b.bottom());
    const float y = top <= bottom ? (top + bottom) / 2 : a.CenterPoint().y();
    if (b.x() >= a.right()) {
      AddLine(lines, {a.right(), y}, {b.x(), y});
    } else {
      AddLine(lines, {b.right(), y}, {a.x(), y});
    }
  }
  if (apart_y) {
    const float left = std::max(a.x(), b.x());
    const float right = std::min(a.right(), b.right());
    const float x = left <= right ? (left + right) / 2 : a.CenterPoint().x();
    if (b.y() >= a.bottom()) {
      AddLine(lines, {x, a.bottom()}, {x, b.y()});
    } else {
      AddLine(lines, {x, b.bottom()}, {x, a.y()});
    }
  }
  return lines;
}

std::vector<gfx::RectF> GapBands(const std::vector<gfx::RectF>& children) {
  std::vector<gfx::RectF> bands;
  for (size_t i = 1; i < children.size(); ++i) {
    const gfx::RectF& a = children[i - 1];
    const gfx::RectF& b = children[i];
    const float top = std::max(a.y(), b.y());
    const float bottom = std::min(a.bottom(), b.bottom());
    const float left = std::max(a.x(), b.x());
    const float right = std::min(a.right(), b.right());
    if (bottom > top) {
      // Side by side (row or row-reverse).
      if (b.x() - a.right() >= 0.5f) {
        bands.emplace_back(a.right(), top, b.x() - a.right(), bottom - top);
      } else if (a.x() - b.right() >= 0.5f) {
        bands.emplace_back(b.right(), top, a.x() - b.right(), bottom - top);
      }
    } else if (right > left) {
      // One above the other (column, or the next grid row).
      if (b.y() - a.bottom() >= 0.5f) {
        bands.emplace_back(left, a.bottom(), right - left, b.y() - a.bottom());
      } else if (a.y() - b.bottom() >= 0.5f) {
        bands.emplace_back(left, b.bottom(), right - left, a.y() - b.bottom());
      }
    }
  }
  return bands;
}

}  // namespace inspector

// --- The per-tab controller (CDP) ---------------------------------------------

namespace {

constexpr char kObjectGroup[] = "ramosus-studio-inspector";
constexpr char kWorldName[] = "Ramosus Studio";

// Runs in Studio's own isolated world, never the page's: the page's scripts
// cannot see or patch it. Read-only: it builds a selector for the element,
// finds the nearest data-ramosus-src (the Vite plugin's attribute) and
// reports the children's boxes for the flex/grid gap bands.
constexpr char kDescribe[] = R"JS(function() {
  const el = this;
  const doc = el.ownerDocument;
  const esc = (s) => CSS.escape(s);
  const unique = (s) => {
    try { return doc.querySelectorAll(s).length === 1; } catch (e) {
      return false;
    }
  };
  const step = (n) => {
    let s = n.localName;
    const classes = Array.from(n.classList).slice(0, 2).map(esc);
    if (classes.length) s += '.' + classes.join('.');
    const p = n.parentElement;
    if (p) {
      const same = Array.from(p.children).filter(
          (c) => c.localName === n.localName);
      if (same.length > 1) s += ':nth-of-type(' + (same.indexOf(n) + 1) + ')';
    }
    return s;
  };
  const parts = [];
  for (let n = el; n && n.nodeType === 1; n = n.parentElement) {
    if (n.id && unique('#' + esc(n.id))) { parts.unshift('#' + esc(n.id)); break; }
    if (n === doc.documentElement) { parts.unshift('html'); break; }
    parts.unshift(step(n));
  }
  const src = el.closest('[data-ramosus-src]');
  const children = [];
  for (const c of el.children) {
    if (children.length >= 64) break;
    const b = c.getBoundingClientRect();
    if (b.width > 0 || b.height > 0) children.push([b.x, b.y, b.width, b.height]);
  }
  return {selector: parts.join(' > '), tag: el.localName,
          source: src ? String(src.getAttribute('data-ramosus-src')) : '',
          sourceIsSelf: src === el, children: children};
})JS";

struct Box {
  gfx::RectF content;
  gfx::RectF padding;
  gfx::RectF border;
  gfx::RectF margin;
};

std::optional<Box> ParseBoxModel(const base::DictValue& result) {
  const base::DictValue* model = result.FindDict("model");
  if (!model) {
    return std::nullopt;
  }
  auto quad = [&](std::string_view key) -> std::optional<gfx::RectF> {
    const base::ListValue* list = model->FindList(key);
    if (!list) {
      return std::nullopt;
    }
    std::vector<double> numbers;
    for (const base::Value& value : *list) {
      if (std::optional<double> d = value.GetIfDouble()) {
        numbers.push_back(*d);
      }
    }
    if (numbers.size() != 8) {
      return std::nullopt;
    }
    return inspector::QuadBounds(numbers);
  };
  std::optional<gfx::RectF> content = quad("content");
  std::optional<gfx::RectF> padding = quad("padding");
  std::optional<gfx::RectF> border = quad("border");
  std::optional<gfx::RectF> margin = quad("margin");
  if (!content || !padding || !border || !margin) {
    return std::nullopt;
  }
  return Box{*content, *padding, *border, *margin};
}

struct Selected {
  int backend_node_id = 0;
  int node_id = 0;
  std::optional<Box> box;
  std::vector<std::pair<std::string, std::string>> computed;
  std::string selector;
  std::string tag;
  std::string source;
  bool source_is_ancestor = false;
  std::vector<gfx::RectF> children;
  std::vector<std::string> rules;
};

struct SheetInfo {
  std::string source_url;
  double start_line = 0;
  bool has_source_map = false;
};

std::string ShortSourcePath(const std::string& url) {
  const GURL gurl(url);
  std::string path = gurl.is_valid() && gurl.has_path() ? std::string(gurl.path()) : url;
  if (path.size() > 60) {
    path = "…" + path.substr(path.size() - 59);
  }
  return path;
}

// One Studio tab's inspector state: the CDP side of the Visual Inspector.
// Lives as long as the tab; bound to the tab's current StudioSession.
class InspectorController
    : public content::WebContentsUserData<InspectorController>,
      public content::RenderWidgetHost::InputEventObserver,
      public content::RenderWidgetHostObserver {
 public:
  ~InspectorController() override = default;

  base::WeakPtr<InspectorController> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

  base::CallbackListSubscription AddChangedCallback(
      base::RepeatingClosure callback) {
    return changed_callbacks_.Add(std::move(callback));
  }

  // Follows `session`. A new session starts from nothing: the previous one
  // emptied its stylesheet when it shut down.
  void Bind(StudioSession* session) {
    if (!session || (session_ && session_.get() == session)) {
      return;
    }
    Reset(/*keep_history=*/false);
    session_ = session->GetWeakPtr();
    event_subscription_ = session->AddEventObserver(base::BindRepeating(
        &InspectorController::OnEvent, weak_factory_.GetWeakPtr()));
    shutdown_subscription_ = session->AddWillShutdownCallback(base::BindOnce(
        &InspectorController::OnWillShutdown, weak_factory_.GetWeakPtr()));
    // CSS needs DOM; the session keeps commands in order. getDocument makes
    // the hovered node's id available to Overlay.nodeHighlightRequested.
    Send("DOM.enable", base::DictValue(), base::DoNothing());
    Send("CSS.enable", base::DictValue(), base::DoNothing());
    Send("Overlay.enable", base::DictValue(), base::DoNothing());
    Send("DOM.getDocument", base::DictValue().Set("depth", 0),
         base::DoNothing());
    SyncInspectMode();
  }

  // Whether this tab is the one on screen in Design mode.
  void SetActive(bool active) {
    if (active_ == active) {
      return;
    }
    active_ = active;
    if (!active_) {
      hover_.reset();
      hover_node_id_ = 0;
      alt_down_ = false;
      refresh_timer_.Stop();
      input_observation_.Reset();
      widget_observation_.Reset();
    } else {
      ObserveWidget();
      // The page moves under a selection (scrolling, animations, HMR);
      // input events refresh it at once, this catches the rest.
      refresh_timer_.Start(FROM_HERE, base::Milliseconds(600),
                           base::BindRepeating(&InspectorController::Refresh,
                                               base::Unretained(this)));
    }
    SyncInspectMode();
    Notify();
  }

  const Selected* selection() const {
    return selection_ ? &*selection_ : nullptr;
  }
  const std::optional<Box>& hover() const { return hover_; }
  bool alt_down() const { return alt_down_; }
  bool picking() const { return picking_; }
  bool showing_before() const { return showing_before_; }
  const inspector::OverrideHistory& history() const { return history_; }

  void SetPicking(bool picking) {
    picking_ = picking;
    if (!picking_) {
      hover_.reset();
      hover_node_id_ = 0;
    }
    SyncInspectMode();
    Notify();
  }

  // Before / After: the overrides stay in the history; the stylesheet is
  // emptied while "Before" shows.
  void SetShowingBefore(bool before) {
    if (showing_before_ == before) {
      return;
    }
    showing_before_ = before;
    ApplySheet();
    Notify();
  }

  // Overrides `property` on the selected element's selector. False when
  // nothing is selected yet or the value is not safe to apply.
  bool SetProperty(const std::string& property,
                   const std::string& value,
                   bool new_step) {
    if (!selection_ || selection_->selector.empty()) {
      return false;
    }
    if (!history_.Set(StyleOverride(selection_->selector, property,
                                    Computed(property), value),
                      new_step)) {
      return false;
    }
    showing_before_ = false;
    ApplySheet();
    Notify();
    return true;
  }

  // Several overrides as one Undo step (the Why Inspector's "Try"). All or
  // nothing: every change is checked before the history changes.
  bool SetOverrides(const std::vector<StyleOverride>& changes) {
    if (!session_ || changes.empty() ||
        history_.current().size() + changes.size() >
            inspector::kMaxOverrides) {
      return false;
    }
    for (const StyleOverride& change : changes) {
      if (!inspector::IsSafeSelector(change.selector) ||
          !inspector::IsSafeProperty(change.property) ||
          !inspector::IsSafeValue(change.after)) {
        return false;
      }
    }
    bool first = true;
    for (const StyleOverride& change : changes) {
      history_.Set(change, /*new_step=*/first);
      first = false;
    }
    showing_before_ = false;
    ApplySheet();
    Notify();
    return true;
  }

  StudioSession* session() const { return session_.get(); }

  void Undo() {
    if (history_.Undo()) {
      showing_before_ = false;
      ApplySheet();
      Notify();
    }
  }
  void Redo() {
    if (history_.Redo()) {
      showing_before_ = false;
      ApplySheet();
      Notify();
    }
  }

  void ClearSelection() {
    ++selection_generation_;
    selection_.reset();
    Notify();
  }

  // The selected element's computed value; the four sides, corners or two
  // gaps collapsed into their shorthand.
  std::string Computed(std::string_view name) const {
    if (name == "margin" || name == "padding") {
      const std::string base(name);
      return inspector::CollapseSides(
          Longhand(base + "-top"), Longhand(base + "-right"),
          Longhand(base + "-bottom"), Longhand(base + "-left"));
    }
    if (name == "border-radius") {
      return inspector::CollapseSides(Longhand("border-top-left-radius"),
                                      Longhand("border-top-right-radius"),
                                      Longhand("border-bottom-right-radius"),
                                      Longhand("border-bottom-left-radius"));
    }
    if (name == "gap") {
      const std::string row = Longhand("row-gap");
      const std::string column = Longhand("column-gap");
      return row == column ? row : row + " " + column;
    }
    return Longhand(name);
  }

  std::vector<double> Tokens() const {
    return selection_ ? inspector::SpacingTokens(selection_->computed)
                      : std::vector<double>();
  }

  std::optional<InspectorSelection> SelectionInfo() const {
    if (!selection_ || selection_->selector.empty()) {
      return std::nullopt;
    }
    InspectorSelection info;
    info.selector = selection_->selector;
    info.tag = selection_->tag;
    info.source = selection_->source;
    info.source_is_ancestor = selection_->source_is_ancestor;
    if (selection_->box) {
      info.border_box = selection_->box->border;
    }
    info.rule_sources = selection_->rules;
    return info;
  }

  // content::RenderWidgetHost::InputEventObserver:
  void OnInputEvent(const content::RenderWidgetHost& host,
                    const blink::WebInputEvent& event,
                    InputEventSource source) override {
    using Type = blink::WebInputEvent::Type;
    const Type type = event.GetType();
    if (blink::WebInputEvent::IsMouseEventType(type) ||
        blink::WebInputEvent::IsKeyboardEventType(type)) {
      const bool alt =
          (event.GetModifiers() & blink::WebInputEvent::kAltKey) != 0;
      if (alt != alt_down_) {
        alt_down_ = alt;
        Notify();
      }
    }
    if (type == Type::kMouseLeave && hover_) {
      hover_.reset();
      hover_node_id_ = 0;
      Notify();
    }
    if (type == Type::kMouseWheel || type == Type::kGestureScrollUpdate ||
        type == Type::kGestureScrollEnd || type == Type::kMouseUp ||
        type == Type::kKeyUp) {
      ScheduleRefresh();
    }
  }

  // content::RenderWidgetHostObserver:
  void RenderWidgetHostDestroyed(content::RenderWidgetHost* host) override {
    input_observation_.Reset();
    widget_observation_.Reset();
  }

 private:
  friend class content::WebContentsUserData<InspectorController>;

  explicit InspectorController(content::WebContents* contents)
      : content::WebContentsUserData<InspectorController>(*contents) {}

  std::string Longhand(std::string_view name) const {
    if (!selection_) {
      return std::string();
    }
    for (const auto& [key, value] : selection_->computed) {
      if (key == name) {
        return value;
      }
    }
    return std::string();
  }

  void Send(const char* method, base::DictValue params, CdpCallback callback) {
    if (session_) {
      session_->Send(method, std::move(params), std::move(callback));
    }
  }

  template <typename Method, typename... Args>
  CdpCallback Reply(Method method, Args... args) {
    return base::BindOnce(method, weak_factory_.GetWeakPtr(), epoch_,
                          std::move(args)...);
  }

  void Notify() { changed_callbacks_.Notify(); }

  // Forgets everything that belongs to a document (node ids, stylesheet,
  // isolated world) and, unless kept, the overrides.
  void Reset(bool keep_history) {
    ++epoch_;
    ++selection_generation_;
    selection_.reset();
    hover_.reset();
    hover_node_id_ = 0;
    sheet_id_.clear();
    creating_sheet_ = false;
    apply_in_flight_ = false;
    apply_dirty_ = false;
    context_id_ = 0;
    frame_id_.clear();
    sheets_.clear();
    inspect_mode_on_ = false;
    if (!keep_history) {
      history_.Clear();
      showing_before_ = false;
      event_subscription_ = {};
      shutdown_subscription_ = {};
      session_ = nullptr;
    }
  }

  void OnWillShutdown() {
    // Studio is turning off (or the tab closing): leave the page as it was.
    // Inspector stylesheets outlive the DevTools session, so empty it now,
    // while the session still reaches the page.
    if (!sheet_id_.empty() && session_) {
      session_->Send("CSS.setStyleSheetText",
                     base::DictValue()
                         .Set("styleSheetId", sheet_id_)
                         .Set("text", std::string()),
                     base::DoNothing());
    }
    Reset(/*keep_history=*/false);
    Notify();
  }

  void ObserveWidget() {
    content::RenderFrameHost* frame =
        GetWebContents().GetPrimaryMainFrame();
    content::RenderWidgetHost* host =
        frame ? frame->GetRenderWidgetHost() : nullptr;
    if (!host || input_observation_.IsObservingSource(host)) {
      return;
    }
    input_observation_.Reset();
    widget_observation_.Reset();
    input_observation_.Observe(host);
    widget_observation_.Observe(host);
  }

  void SyncInspectMode() {
    const bool want = session_ && active_ && picking_;
    if (want == inspect_mode_on_) {
      return;
    }
    inspect_mode_on_ = want;
    // Chromium's own highlight is configured to draw nothing: Ramosus draws
    // the selection in Views (STUDIO_SPEC 4: no DevTools overlay colours).
    base::DictValue config;
    config.Set("showInfo", false);
    config.Set("showStyles", false);
    config.Set("showRulers", false);
    config.Set("showAccessibilityInfo", false);
    config.Set("showExtensionLines", false);
    Send("Overlay.setInspectMode",
         base::DictValue()
             .Set("mode", want ? "searchForNode" : "none")
             .Set("highlightConfig", std::move(config)),
         base::DoNothing());
  }

  void OnEvent(const std::string& method, const base::DictValue& params) {
    if (method == "Overlay.nodeHighlightRequested") {
      if (std::optional<int> id = params.FindInt("nodeId")) {
        hover_node_id_ = *id;
        FetchHover();
      }
    } else if (method == "Overlay.inspectNodeRequested") {
      if (std::optional<int> id = params.FindInt("backendNodeId")) {
        Select(*id);
      }
    } else if (method == "Overlay.inspectModeCanceled") {
      inspect_mode_on_ = false;
      picking_ = false;
      Notify();
    } else if (method == "DOM.documentUpdated") {
      OnNewDocument();
    } else if (method == "Runtime.executionContextsCleared") {
      context_id_ = 0;
    } else if (method == "CSS.styleSheetAdded") {
      const base::DictValue* header = params.FindDict("header");
      const std::string* id = header ? header->FindString("styleSheetId")
                                     : nullptr;
      if (id && sheets_.size() < 2000) {
        SheetInfo info;
        if (const std::string* url = header->FindString("sourceURL")) {
          info.source_url = *url;
        }
        info.start_line = header->FindDouble("startLine").value_or(0);
        const std::string* map = header->FindString("sourceMapURL");
        info.has_source_map = map && !map->empty();
        sheets_[*id] = std::move(info);
      }
    } else if (method == "CSS.styleSheetRemoved") {
      if (const std::string* id = params.FindString("styleSheetId")) {
        sheets_.erase(*id);
        if (*id == sheet_id_) {
          sheet_id_.clear();
        }
      }
    }
  }

  // A new document (reload, HMR full reload, navigation): node ids and the
  // stylesheet are gone. The overrides stay and are applied again until
  // Studio turns off, so a reload does not lose the user's experiment.
  void OnNewDocument() {
    Reset(/*keep_history=*/true);
    ObserveWidget();
    Send("DOM.getDocument", base::DictValue().Set("depth", 0),
         base::DoNothing());
    SyncInspectMode();
    if (!history_.current().empty()) {
      ApplySheet();
    }
    Notify();
  }

  void ScheduleRefresh() {
    if (refresh_pending_) {
      return;
    }
    refresh_pending_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&InspectorController::Refresh,
                       weak_factory_.GetWeakPtr()),
        base::Milliseconds(50));
  }

  void Refresh() {
    refresh_pending_ = false;
    if (!session_ || !active_) {
      return;
    }
    if (selection_ && selection_->node_id) {
      FetchBox(selection_generation_);
      Describe(selection_generation_);
    }
    if (hover_node_id_) {
      FetchHover();
    }
  }

  // --- Hover ---

  void FetchHover() {
    Send("DOM.getBoxModel", base::DictValue().Set("nodeId", hover_node_id_),
         Reply(&InspectorController::OnHoverBox, hover_node_id_));
  }

  void OnHoverBox(int epoch, int node_id, base::DictValue result) {
    if (epoch != epoch_ || node_id != hover_node_id_) {
      return;
    }
    hover_ = IsCdpError(result) ? std::nullopt : ParseBoxModel(result);
    Notify();
  }

  // --- Selection ---

  void Select(int backend_node_id) {
    ++selection_generation_;
    selection_.emplace();
    selection_->backend_node_id = backend_node_id;
    base::ListValue ids;
    ids.Append(backend_node_id);
    Send("DOM.pushNodesByBackendIdsToFrontend",
         base::DictValue().Set("backendNodeIds", std::move(ids)),
         Reply(&InspectorController::OnPushed, selection_generation_));
    Notify();
  }

  bool Current(int epoch, int generation) const {
    return epoch == epoch_ && generation == selection_generation_ &&
           selection_.has_value();
  }

  void OnPushed(int epoch, int generation, base::DictValue result) {
    if (!Current(epoch, generation)) {
      return;
    }
    const base::ListValue* ids = result.FindList("nodeIds");
    std::optional<int> id =
        ids && !ids->empty() ? ids->front().GetIfInt() : std::nullopt;
    if (!id || *id == 0) {
      ClearSelection();
      return;
    }
    selection_->node_id = *id;
    FetchBox(generation);
    FetchComputed(generation);
    FetchMatched(generation);
    Describe(generation);
  }

  void FetchBox(int generation) {
    Send("DOM.getBoxModel",
         base::DictValue().Set("nodeId", selection_->node_id),
         Reply(&InspectorController::OnBox, generation));
  }

  void OnBox(int epoch, int generation, base::DictValue result) {
    if (!Current(epoch, generation)) {
      return;
    }
    if (!IsCdpError(result)) {
      selection_->box = ParseBoxModel(result);
    }
    Notify();
  }

  void FetchComputed(int generation) {
    Send("CSS.getComputedStyleForNode",
         base::DictValue().Set("nodeId", selection_->node_id),
         Reply(&InspectorController::OnComputed, generation));
  }

  void OnComputed(int epoch, int generation, base::DictValue result) {
    if (!Current(epoch, generation)) {
      return;
    }
    const base::ListValue* list = result.FindList("computedStyle");
    if (!list) {
      return;
    }
    selection_->computed.clear();
    for (const base::Value& item : *list) {
      const base::DictValue* dict = item.GetIfDict();
      const std::string* name = dict ? dict->FindString("name") : nullptr;
      const std::string* value = dict ? dict->FindString("value") : nullptr;
      if (name && value) {
        selection_->computed.emplace_back(*name, *value);
      }
    }
    Notify();
  }

  void FetchMatched(int generation) {
    Send("CSS.getMatchedStylesForNode",
         base::DictValue().Set("nodeId", selection_->node_id),
         Reply(&InspectorController::OnMatched, generation));
  }

  // The author rules that match, with where they come from (display only).
  void OnMatched(int epoch, int generation, base::DictValue result) {
    if (!Current(epoch, generation)) {
      return;
    }
    std::vector<std::string> rules;
    if (const base::ListValue* matched = result.FindList("matchedCSSRules")) {
      for (const base::Value& item : *matched) {
        const base::DictValue* match = item.GetIfDict();
        const base::DictValue* rule = match ? match->FindDict("rule") : nullptr;
        const std::string* origin = rule ? rule->FindString("origin") : nullptr;
        if (!rule || !origin || *origin != "regular") {
          continue;
        }
        const std::string* text =
            rule->FindStringByDottedPath("selectorList.text");
        if (!text) {
          continue;
        }
        std::string line = *text;
        if (line.size() > 80) {
          line = line.substr(0, 79) + "…";
        }
        const std::string* sheet_id = rule->FindString("styleSheetId");
        auto sheet = sheet_id ? sheets_.find(*sheet_id) : sheets_.end();
        if (sheet != sheets_.end()) {
          std::string where = sheet->second.source_url.empty()
                                  ? std::string("inline <style>")
                                  : ShortSourcePath(sheet->second.source_url);
          if (std::optional<double> start =
                  rule->FindDoubleByDottedPath("style.range.startLine")) {
            where += base::StringPrintf(
                ":%d", static_cast<int>(sheet->second.start_line + *start) + 1);
          }
          if (sheet->second.has_source_map) {
            where += " (source map)";
          }
          line += "  —  " + where;
        }
        rules.push_back(std::move(line));
      }
    }
    // Most specific last, as the cascade lists them; the last few matter.
    if (rules.size() > 4) {
      rules.erase(rules.begin(), rules.end() - 4);
    }
    selection_->rules = std::move(rules);
    Notify();
  }

  void Describe(int generation) {
    EnsureWorld(base::BindOnce(&InspectorController::DescribeInWorld,
                               weak_factory_.GetWeakPtr(), epoch_,
                               generation));
  }

  void DescribeInWorld(int epoch, int generation, int context_id) {
    if (!Current(epoch, generation) || !context_id || !selection_->node_id) {
      return;
    }
    Send("DOM.resolveNode",
         base::DictValue()
             .Set("nodeId", selection_->node_id)
             .Set("executionContextId", context_id)
             .Set("objectGroup", kObjectGroup),
         Reply(&InspectorController::OnResolved, generation));
  }

  void OnResolved(int epoch, int generation, base::DictValue result) {
    if (!Current(epoch, generation)) {
      return;
    }
    const std::string* object_id =
        result.FindStringByDottedPath("object.objectId");
    if (!object_id) {
      return;
    }
    Send("Runtime.callFunctionOn",
         base::DictValue()
             .Set("functionDeclaration", kDescribe)
             .Set("objectId", *object_id)
             .Set("returnByValue", true)
             .Set("silent", true),
         Reply(&InspectorController::OnDescribed, generation));
  }

  void OnDescribed(int epoch, int generation, base::DictValue result) {
    Send("Runtime.releaseObjectGroup",
         base::DictValue().Set("objectGroup", kObjectGroup),
         base::DoNothing());
    if (!Current(epoch, generation)) {
      return;
    }
    const base::DictValue* value = result.FindDictByDottedPath("result.value");
    if (!value || result.FindDict("exceptionDetails")) {
      return;
    }
    if (const std::string* selector = value->FindString("selector");
        selector && inspector::IsSafeSelector(*selector)) {
      selection_->selector = *selector;
    }
    if (const std::string* tag = value->FindString("tag")) {
      selection_->tag = tag->substr(0, 64);
    }
    selection_->source.clear();
    if (const std::string* source = value->FindString("source");
        source && ParseSourceAttribute(*source)) {
      selection_->source = FormatSourceLocation(*ParseSourceAttribute(*source));
      selection_->source_is_ancestor =
          !value->FindBool("sourceIsSelf").value_or(false);
    }
    selection_->children.clear();
    if (const base::ListValue* children = value->FindList("children")) {
      for (const base::Value& child : *children) {
        const base::ListValue* r = child.GetIfList();
        if (!r || r->size() != 4) {
          continue;
        }
        std::array<double, 4> v = {};
        bool ok = true;
        for (size_t i = 0; i < 4; ++i) {
          std::optional<double> d = (*r)[i].GetIfDouble();
          ok = ok && d && std::isfinite(*d);
          v[i] = d.value_or(0);
        }
        if (ok) {
          selection_->children.emplace_back(v[0], v[1], v[2], v[3]);
        }
      }
    }
    Notify();
  }

  // --- Frame, isolated world, stylesheet ---

  void EnsureFrame(base::OnceCallback<void(bool)> done) {
    if (!frame_id_.empty()) {
      std::move(done).Run(true);
      return;
    }
    Send("Page.getFrameTree", base::DictValue(),
         Reply(&InspectorController::OnFrameTree, std::move(done)));
  }

  void OnFrameTree(int epoch,
                   base::OnceCallback<void(bool)> done,
                   base::DictValue result) {
    if (epoch != epoch_) {
      return;
    }
    if (const std::string* id =
            result.FindStringByDottedPath("frameTree.frame.id")) {
      frame_id_ = *id;
    }
    std::move(done).Run(!frame_id_.empty());
  }

  void EnsureWorld(base::OnceCallback<void(int)> done) {
    if (context_id_) {
      std::move(done).Run(context_id_);
      return;
    }
    EnsureFrame(base::BindOnce(&InspectorController::CreateWorld,
                               weak_factory_.GetWeakPtr(), epoch_,
                               std::move(done)));
  }

  void CreateWorld(int epoch, base::OnceCallback<void(int)> done, bool ok) {
    if (epoch != epoch_ || !ok) {
      return;
    }
    Send("Page.createIsolatedWorld",
         base::DictValue()
             .Set("frameId", frame_id_)
             .Set("worldName", kWorldName)
             .Set("grantUniveralAccess", false),
         Reply(&InspectorController::OnWorld, std::move(done)));
  }

  void OnWorld(int epoch,
               base::OnceCallback<void(int)> done,
               base::DictValue result) {
    if (epoch != epoch_) {
      return;
    }
    context_id_ = result.FindInt("executionContextId").value_or(0);
    std::move(done).Run(context_id_);
  }

  // Writes the history into Studio's own inspector stylesheet. Only the
  // CSS domain changes the page; one write is in flight at a time and the
  // latest state wins.
  void ApplySheet() {
    if (!session_) {
      return;
    }
    if (sheet_id_.empty()) {
      if (history_.current().empty() || creating_sheet_) {
        return;
      }
      creating_sheet_ = true;
      EnsureFrame(base::BindOnce(&InspectorController::CreateSheet,
                                 weak_factory_.GetWeakPtr(), epoch_));
      return;
    }
    if (apply_in_flight_) {
      apply_dirty_ = true;
      return;
    }
    apply_in_flight_ = true;
    Send("CSS.setStyleSheetText",
         base::DictValue()
             .Set("styleSheetId", sheet_id_)
             .Set("text", showing_before_
                              ? std::string()
                              : inspector::StyleSheetText(history_.current())),
         Reply(&InspectorController::OnApplied));
  }

  void CreateSheet(int epoch, bool ok) {
    if (epoch != epoch_) {
      return;
    }
    if (!ok) {
      creating_sheet_ = false;
      return;
    }
    // force: Studio's own sheet, never the one the user's DevTools adds
    // rules to.
    Send("CSS.createStyleSheet",
         base::DictValue().Set("frameId", frame_id_).Set("force", true),
         Reply(&InspectorController::OnSheetCreated));
  }

  void OnSheetCreated(int epoch, base::DictValue result) {
    if (epoch != epoch_) {
      return;
    }
    creating_sheet_ = false;
    if (const std::string* id = result.FindString("styleSheetId")) {
      sheet_id_ = *id;
      ApplySheet();
    }
  }

  void OnApplied(int epoch, base::DictValue result) {
    if (epoch != epoch_) {
      return;
    }
    apply_in_flight_ = false;
    if (IsCdpError(result)) {
      // The sheet went away under Studio (a new document racing the write).
      sheet_id_.clear();
      apply_dirty_ = false;
      if (!history_.current().empty()) {
        ApplySheet();
      }
      return;
    }
    if (apply_dirty_) {
      apply_dirty_ = false;
      ApplySheet();
      return;
    }
    // The page re-laid out: new box, new computed values for the fields.
    if (selection_ && selection_->node_id) {
      FetchBox(selection_generation_);
      FetchComputed(selection_generation_);
      Describe(selection_generation_);
    }
  }

  base::WeakPtr<StudioSession> session_;
  base::CallbackListSubscription event_subscription_;
  base::CallbackListSubscription shutdown_subscription_;
  base::RepeatingClosureList changed_callbacks_;

  bool active_ = false;
  bool picking_ = true;
  bool inspect_mode_on_ = false;
  bool alt_down_ = false;
  bool refresh_pending_ = false;
  base::RepeatingTimer refresh_timer_;

  // Bumped for every new document or session: answers to older commands are
  // dropped.
  int epoch_ = 0;
  int selection_generation_ = 0;
  std::optional<Selected> selection_;
  std::optional<Box> hover_;
  int hover_node_id_ = 0;

  std::string frame_id_;
  int context_id_ = 0;
  std::map<std::string, SheetInfo> sheets_;

  inspector::OverrideHistory history_;
  bool showing_before_ = false;
  std::string sheet_id_;
  bool creating_sheet_ = false;
  bool apply_in_flight_ = false;
  bool apply_dirty_ = false;

  base::ScopedObservation<content::RenderWidgetHost,
                          content::RenderWidgetHost::InputEventObserver>
      input_observation_{this};
  base::ScopedObservation<content::RenderWidgetHost,
                          content::RenderWidgetHostObserver>
      widget_observation_{this};
  base::WeakPtrFactory<InspectorController> weak_factory_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(InspectorController);

}  // namespace

std::vector<StyleOverride> InspectorOverridesFor(
    content::WebContents* contents) {
  if (!contents || !StudioEnabled()) {
    return {};
  }
  InspectorController* controller =
      InspectorController::FromWebContents(contents);
  return controller ? controller->history().current()
                    : std::vector<StyleOverride>();
}

std::optional<InspectorSelection> InspectorSelectionFor(
    content::WebContents* contents) {
  if (!contents || !StudioEnabled()) {
    return std::nullopt;
  }
  InspectorController* controller =
      InspectorController::FromWebContents(contents);
  return controller ? controller->SelectionInfo() : std::nullopt;
}

bool ApplyInspectorOverrides(content::WebContents* contents,
                             const std::vector<StyleOverride>& changes) {
  if (!contents || !StudioEnabled() || changes.empty()) {
    return false;
  }
  StudioSession* session = StudioSessionFor(contents);
  if (!session || !session->attached()) {
    return false;
  }
  // The controller may not exist yet (Debug mode from the start); binding
  // keeps the history with the session that will empty the sheet on
  // shutdown.
  InspectorController* controller =
      InspectorController::GetOrCreateForWebContents(contents);
  controller->Bind(session);
  return controller->SetOverrides(changes);
}

bool UndoInspectorOverride(content::WebContents* contents) {
  if (!contents || !StudioEnabled()) {
    return false;
  }
  InspectorController* controller =
      InspectorController::FromWebContents(contents);
  if (!controller || !controller->history().CanUndo()) {
    return false;
  }
  controller->Undo();
  return true;
}

// --- Views ----------------------------------------------------------------------

namespace {

// Ramosus's own selection colours, deliberately unlike Chromium's DevTools
// overlay (blue / green / yellow / orange): the brand blue for the element
// and its padding, violet for margin and gaps, coral for measurements.
constexpr SkColor kViolet = SkColorSetRGB(0x9B, 0x6B, 0xF2);
constexpr SkColor kCoral = SkColorSetRGB(0xF0, 0x5A, 0x7E);

// Handles: a pill on each padding (inner) and margin (outer) edge.
constexpr float kHandleLength = 16;
constexpr float kHandleThickness = 4;
// Pointer slop around a handle: easy to grab, small enough to leave the
// page's own content clickable in between.
constexpr float kHandleSlop = 5;
// Label pills (sizes, measurements, the drag value).
constexpr int kPillPaddingH = 6;
constexpr int kPillHeight = 18;

enum class Side { kTop, kRight, kBottom, kLeft };

struct Handle {
  std::string property;
  Side side;
  bool padding;
  gfx::RectF pill;
};

gfx::RectF CssToView(const gfx::RectF& css, float zoom) {
  return gfx::RectF(css.x() * zoom, css.y() * zoom, css.width() * zoom,
                    css.height() * zoom);
}

void PaintPill(gfx::Canvas* canvas,
               const views::View* view,
               const std::u16string& text,
               gfx::PointF anchor,
               SkColor color) {
  const gfx::FontList font = UiCaptionFont(gfx::Font::Weight::MEDIUM);
  const int width = gfx::GetStringWidth(text, font) + 2 * kPillPaddingH;
  gfx::RectF pill(anchor.x() - width / 2.f, anchor.y() - kPillHeight / 2.f,
                  width, kPillHeight);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(color);
  canvas->DrawRoundRect(pill, kRadiusChip, flags);
  canvas->DrawStringRectWithFlags(
      text, font, SK_ColorWHITE, gfx::ToEnclosingRect(pill),
      gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
}

// Diagonal lines over `area` (clipped by the caller).
void PaintHatch(gfx::Canvas* canvas, const gfx::RectF& area, SkColor color) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStrokeWidth(1);
  flags.setColor(color);
  constexpr float kStep = 6;
  for (float d = -area.height(); d < area.width(); d += kStep) {
    canvas->DrawLine(gfx::PointF(area.x() + d, area.bottom()),
                     gfx::PointF(area.x() + d + area.height(), area.y()),
                     flags);
  }
}

// Fills `outer` minus `inner`.
void FillBand(gfx::Canvas* canvas,
              const gfx::RectF& outer,
              const gfx::RectF& inner,
              SkColor fill,
              std::optional<SkColor> hatch = std::nullopt) {
  gfx::ScopedCanvas scoped(canvas);
  canvas->ClipRect(outer);
  if (!inner.IsEmpty()) {
    canvas->ClipRect(inner, SkClipOp::kDifference);
  }
  canvas->DrawRect(outer, fill);
  if (hatch) {
    PaintHatch(canvas, outer, *hatch);
  }
}

// The selection over the page: box model bands, gap bands, the hovered
// element, Option-measure lines and the padding / margin drag handles. It
// covers the whole page view but takes the pointer only over its handles,
// so the page underneath keeps hover and clicks.
class SelectionView : public views::View, public views::ViewTargeterDelegate {
  METADATA_HEADER(SelectionView, views::View)

 public:
  struct State {
    float zoom = 1;
    int top_inset = 0;
    std::optional<Box> selected;
    std::optional<Box> hover;
    std::vector<gfx::RectF> gaps;
    std::vector<inspector::MeasureLine> measure;
    bool showing_before = false;
    std::vector<double> tokens;
    // Computed px values of the eight longhands the handles change.
    std::map<std::string, double> start_values;
  };
  // (property, CSS value, first change of this drag)
  using DragCallback =
      base::RepeatingCallback<void(const std::string&, const std::string&,
                                   bool)>;

  explicit SelectionView(DragCallback on_drag) : on_drag_(std::move(on_drag)) {
    SetEventTargeter(std::make_unique<views::ViewTargeter>(this));
    // Drawing only; the Properties popover carries the accessible state.
    GetViewAccessibility().SetIsIgnored(true);
  }
  ~SelectionView() override {
    if (parent()) {
      parent()->SetEventTargeter(nullptr);
    }
  }

  void SetState(State state) {
    // While dragging, keep the values the drag started from.
    if (drag_) {
      state.start_values = std::move(state_.start_values);
      state.tokens = std::move(state_.tokens);
    }
    state_ = std::move(state);
    BuildHandles();
    SchedulePaint();
  }

  // views::View:
  void AddedToWidget() override {
    // The Overlay's host fills the page view too: it must let the pointer
    // through wherever this view does.
    if (parent()) {
      parent()->SetEventTargeter(std::make_unique<views::ViewTargeter>(this));
    }
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    const Handle* handle = HandleAt(gfx::PointF(event.location()));
    if (!handle || !event.IsOnlyLeftMouseButton()) {
      return false;
    }
    auto start = state_.start_values.find(handle->property);
    drag_ = Drag{*handle, gfx::PointF(event.location()),
                 start != state_.start_values.end() ? start->second : 0.0,
                 std::nullopt, true, std::u16string()};
    return true;
  }

  bool OnMouseDragged(const ui::MouseEvent& event) override {
    if (!drag_) {
      return false;
    }
    const gfx::Vector2dF delta =
        gfx::PointF(event.location()) - drag_->press;
    float along = 0;
    switch (drag_->handle.side) {
      case Side::kTop:
        along = delta.y();
        break;
      case Side::kBottom:
        along = -delta.y();
        break;
      case Side::kLeft:
        along = delta.x();
        break;
      case Side::kRight:
        along = -delta.x();
        break;
    }
    // Padding grows inward, margin outward.
    if (!drag_->handle.padding) {
      along = -along;
    }
    double raw = drag_->start + along / std::max(state_.zoom, 0.01f);
    if (drag_->handle.padding) {
      raw = std::max(0.0, raw);
    }
    raw = std::round(raw);
    const double snapped =
        SnapToScale(raw, state_.tokens, kDefaultSnapThreshold, drag_->held);
    // SnapToScale keeps `held` only while it is a step, so passing the last
    // result back is exactly its hysteresis contract.
    drag_->held = snapped;
    const std::string value = inspector::FormatPx(snapped);
    drag_->label = base::UTF8ToUTF16(drag_->handle.property + " " + value);
    on_drag_.Run(drag_->handle.property, value, drag_->first);
    drag_->first = false;
    SchedulePaint();
    return true;
  }

  void OnMouseReleased(const ui::MouseEvent& event) override {
    drag_.reset();
    SchedulePaint();
  }
  void OnMouseCaptureLost() override {
    drag_.reset();
    SchedulePaint();
  }

  void OnMouseMoved(const ui::MouseEvent& event) override {
    const Handle* handle = HandleAt(gfx::PointF(event.location()));
    const std::string hovered = handle ? handle->property : std::string();
    if (hovered != hovered_handle_) {
      hovered_handle_ = hovered;
      SchedulePaint();
    }
  }
  void OnMouseExited(const ui::MouseEvent& event) override {
    if (!hovered_handle_.empty()) {
      hovered_handle_.clear();
      SchedulePaint();
    }
  }

  ui::Cursor GetCursor(const ui::MouseEvent& event) override {
    const Handle* handle = HandleAt(gfx::PointF(event.location()));
    if (!handle) {
      return ui::Cursor();
    }
    return ui::Cursor(handle->side == Side::kTop ||
                              handle->side == Side::kBottom
                          ? ui::mojom::CursorType::kRowResize
                          : ui::mojom::CursorType::kColumnResize);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    gfx::ScopedCanvas scoped(canvas);
    // Never over the Studio toolbar.
    canvas->ClipRect(gfx::Rect(0, state_.top_inset, width(),
                               std::max(0, height() - state_.top_inset)));
    const SkColor primary = Primary(this);
    const float zoom = state_.zoom;

    if (state_.hover && !drag_) {
      cc::PaintFlags outline;
      outline.setAntiAlias(true);
      outline.setStyle(cc::PaintFlags::kStroke_Style);
      outline.setStrokeWidth(1);
      outline.setColor(SkColorSetA(primary, 0xB3));
      gfx::RectF r = CssToView(state_.hover->border, zoom);
      r.Inset(0.5f);
      canvas->DrawRect(r, outline);
    }

    if (state_.selected) {
      const Box& box = *state_.selected;
      const gfx::RectF margin = CssToView(box.margin, zoom);
      const gfx::RectF border = CssToView(box.border, zoom);
      const gfx::RectF padding = CssToView(box.padding, zoom);
      const gfx::RectF content = CssToView(box.content, zoom);
      FillBand(canvas, margin, border, SkColorSetA(kViolet, 0x24));
      FillBand(canvas, border, padding, Foreground(this, 0x2E));
      FillBand(canvas, padding, content, SkColorSetA(primary, 0x1F),
               SkColorSetA(primary, 0x59));
      canvas->DrawRect(content, SkColorSetA(primary, 0x1A));
      for (const gfx::RectF& gap : state_.gaps) {
        FillBand(canvas, CssToView(gap, zoom), gfx::RectF(),
                 SkColorSetA(kViolet, 0x1A), SkColorSetA(kViolet, 0x66));
      }

      cc::PaintFlags dashed;
      dashed.setAntiAlias(true);
      dashed.setStyle(cc::PaintFlags::kStroke_Style);
      dashed.setStrokeWidth(1);
      dashed.setColor(SkColorSetA(kViolet, 0xB3));
      const float intervals[] = {3, 3};
      dashed.setPathEffect(cc::PathEffect::MakeDash(intervals, 2, 0));
      gfx::RectF m = margin;
      m.Inset(0.5f);
      canvas->DrawRect(m, dashed);

      cc::PaintFlags solid;
      solid.setAntiAlias(true);
      solid.setStyle(cc::PaintFlags::kStroke_Style);
      solid.setStrokeWidth(1);
      solid.setColor(primary);
      gfx::RectF b = border;
      b.Inset(0.5f);
      canvas->DrawRect(b, solid);

      // Size under the element, as a design tool shows it.
      const std::string size =
          ViewportLabel(static_cast<int>(std::lround(box.border.width())),
                        static_cast<int>(std::lround(box.border.height())));
      if (!size.empty()) {
        PaintPill(canvas, this, base::UTF8ToUTF16(size),
                  gfx::PointF(border.CenterPoint().x(),
                              border.bottom() + 4 + kPillHeight / 2.f),
                  primary);
      }
      if (state_.showing_before) {
        PaintPill(canvas, this, u"Before",
                  gfx::PointF(border.x() + 28,
                              border.y() - 4 - kPillHeight / 2.f),
                  Foreground(this, 0xCC));
      }

      for (const Handle& handle : handles_) {
        cc::PaintFlags flags;
        flags.setAntiAlias(true);
        const bool hot = handle.property == hovered_handle_ ||
                         (drag_ && drag_->handle.property == handle.property);
        const SkColor color = handle.padding ? primary : kViolet;
        flags.setColor(hot ? color : SkColorSetA(color, 0xCC));
        gfx::RectF pill = handle.pill;
        if (hot) {
          pill.Outset(1);
        }
        canvas->DrawRoundRect(pill, kHandleThickness / 2, flags);
      }
    }

    for (const inspector::MeasureLine& line : state_.measure) {
      const gfx::PointF from(line.from.x() * zoom, line.from.y() * zoom);
      const gfx::PointF to(line.to.x() * zoom, line.to.y() * zoom);
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setStrokeWidth(1);
      flags.setColor(kCoral);
      canvas->DrawLine(from, to, flags);
      // End ticks across the line.
      const bool vertical = std::fabs(to.x() - from.x()) < 0.5f;
      for (const gfx::PointF& p : {from, to}) {
        canvas->DrawLine(
            vertical ? gfx::PointF(p.x() - 3, p.y()) : gfx::PointF(p.x(), p.y() - 3),
            vertical ? gfx::PointF(p.x() + 3, p.y()) : gfx::PointF(p.x(), p.y() + 3),
            flags);
      }
      PaintPill(canvas, this,
                base::UTF8ToUTF16(inspector::FormatPx(line.length)),
                gfx::PointF((from.x() + to.x()) / 2, (from.y() + to.y()) / 2),
                kCoral);
    }

    if (drag_ && !drag_->label.empty()) {
      PaintPill(canvas, this, drag_->label,
                gfx::PointF(drag_->handle.pill.CenterPoint().x(),
                            drag_->handle.pill.y() - 4 - kPillHeight / 2.f),
                drag_->handle.padding ? primary : kViolet);
    }
  }

  // views::ViewTargeterDelegate:
  bool DoesIntersectRect(const views::View* target,
                         const gfx::Rect& rect) const override {
    if (drag_) {
      return true;
    }
    const gfx::RectF r(rect);
    for (const Handle& handle : handles_) {
      gfx::RectF hit = handle.pill;
      hit.Outset(kHandleSlop);
      if (hit.Intersects(r) && hit.y() + hit.height() > state_.top_inset) {
        return true;
      }
    }
    return false;
  }

 private:
  struct Drag {
    Handle handle;
    gfx::PointF press;
    double start = 0;
    std::optional<double> held;
    bool first = true;
    std::u16string label;
  };

  void BuildHandles() {
    if (drag_) {
      // The handle follows the edge it moves.
      for (const Handle& handle : handles_) {
        if (handle.property == drag_->handle.property) {
          drag_->handle.pill = handle.pill;
        }
      }
    }
    handles_.clear();
    if (!state_.selected || state_.showing_before) {
      return;
    }
    const gfx::RectF content = CssToView(state_.selected->content, state_.zoom);
    const gfx::RectF margin = CssToView(state_.selected->margin, state_.zoom);
    auto add = [&](const char* property, Side side, bool padding,
                   const gfx::RectF& edge) {
      // Padding pills sit just inside the content edge, margin pills just
      // outside the margin edge, so the two never share a spot.
      const float inset = padding ? 2 : -2 - kHandleThickness;
      gfx::RectF pill;
      switch (side) {
        case Side::kTop:
          pill = gfx::RectF(edge.CenterPoint().x() - kHandleLength / 2,
                            edge.y() + inset, kHandleLength, kHandleThickness);
          break;
        case Side::kBottom:
          pill = gfx::RectF(edge.CenterPoint().x() - kHandleLength / 2,
                            edge.bottom() - inset - kHandleThickness,
                            kHandleLength, kHandleThickness);
          break;
        case Side::kLeft:
          pill = gfx::RectF(edge.x() + inset,
                            edge.CenterPoint().y() - kHandleLength / 2,
                            kHandleThickness, kHandleLength);
          break;
        case Side::kRight:
          pill = gfx::RectF(edge.right() - inset - kHandleThickness,
                            edge.CenterPoint().y() - kHandleLength / 2,
                            kHandleThickness, kHandleLength);
          break;
      }
      handles_.push_back({property, side, padding, pill});
    };
    // Too small to hold four inner pills: margin handles only.
    if (content.width() >= 2 * kHandleLength &&
        content.height() >= 2 * kHandleLength) {
      add("padding-top", Side::kTop, true, content);
      add("padding-right", Side::kRight, true, content);
      add("padding-bottom", Side::kBottom, true, content);
      add("padding-left", Side::kLeft, true, content);
    }
    add("margin-top", Side::kTop, false, margin);
    add("margin-right", Side::kRight, false, margin);
    add("margin-bottom", Side::kBottom, false, margin);
    add("margin-left", Side::kLeft, false, margin);
    if (drag_) {
      for (const Handle& handle : handles_) {
        if (handle.property == drag_->handle.property) {
          drag_->handle.pill = handle.pill;
        }
      }
    }
  }

  const Handle* HandleAt(const gfx::PointF& point) const {
    if (point.y() < state_.top_inset) {
      return nullptr;
    }
    for (const Handle& handle : handles_) {
      gfx::RectF hit = handle.pill;
      hit.Outset(kHandleSlop);
      if (hit.Contains(point)) {
        return &handle;
      }
    }
    return nullptr;
  }

  DragCallback on_drag_;
  State state_;
  std::vector<Handle> handles_;
  std::string hovered_handle_;
  std::optional<Drag> drag_;
};

BEGIN_METADATA(SelectionView)
END_METADATA

// --- The Properties popover ---------------------------------------------------

// Dense like the Studio toolbar: a working surface used constantly while
// designing, not a settings page (SPACING.md rule 6). Values from the one
// scale.
constexpr int kPopoverWidth = 288;
// Room for PaintPopover's shadow around the panel.
constexpr auto kShadowInsets = gfx::Insets::TLBR(8, 16, 24, 16);
// Panel edge → its text.
constexpr int kPanelPadding = 12;
constexpr int kHeaderHeight = 28;
constexpr int kIconButtonSize = 24;
constexpr int kIconSize = 14;
// Label column, then the field.
constexpr int kLabelWidth = 84;
constexpr int kRowHeight = 28;
constexpr int kFieldHeight = 24;
// Section title → its rows, and between sections (3× apart: rule 1).
constexpr int kTitleGap = 4;
constexpr int kSectionGap = 12;
constexpr int kTitleHeight = 16;
constexpr int kInfoLineHeight = 18;
// Popover ↔ the selection it belongs to.
constexpr int kAnchorGap = 12;

struct PropertySpec {
  const char* property;
  const char16_t* label;
};
struct SectionSpec {
  const char16_t* title;
  std::vector<PropertySpec> properties;
};

const std::vector<SectionSpec>& Sections() {
  static const base::NoDestructor<std::vector<SectionSpec>> kSections(
      std::vector<SectionSpec>{
      {u"LAYOUT",
       {{"width", u"Width"},
        {"height", u"Height"},
        {"margin", u"Margin"},
        {"padding", u"Padding"},
        {"gap", u"Gap"}}},
      {u"APPEARANCE",
       {{"border-radius", u"Radius"},
        {"background-color", u"Background"},
        {"color", u"Color"},
        {"box-shadow", u"Shadow"}}},
      {u"TEXT",
       {{"font-size", u"Size"},
        {"font-weight", u"Weight"},
        {"line-height", u"Line height"}}},
  });
  return *kSections;
}

// A small icon button in the popover header.
class IconButton : public views::Button {
  METADATA_HEADER(IconButton, views::Button)

 public:
  IconButton(PressedCallback callback,
             std::string_view icon,
             std::u16string name)
      : views::Button(std::move(callback)), icon_(icon) {
    GetViewAccessibility().SetName(name);
    SetTooltipText(name);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(), static_cast<int>(kRadiusControl));
  }

  void SetToggled(bool toggled) {
    if (toggled_ != toggled) {
      toggled_ = toggled;
      GetViewAccessibility().SetCheckedState(
          toggled ? ax::mojom::CheckedState::kTrue
                  : ax::mojom::CheckedState::kFalse);
      SchedulePaint();
    }
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (toggled_) {
      flags.setColor(SkColorSetA(Primary(this), 0x33));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kRadiusControl,
                            flags);
    } else if (GetEnabled() &&
               (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED)) {
      flags.setColor(Foreground(this, 0x14));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kRadiusControl,
                            flags);
    }
    gfx::ScopedCanvas scoped(canvas);
    canvas->Translate(gfx::Vector2d((width() - kIconSize) / 2,
                                    (height() - kIconSize) / 2));
    gfx::PaintVectorIcon(canvas, LucideIcon(icon_), kIconSize,
                         toggled_ ? Primary(this)
                                  : Foreground(this, GetEnabled() ? 0xCC : 0x4D));
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  std::string icon_;
  bool toggled_ = false;
};

BEGIN_METADATA(IconButton)
END_METADATA

// One property's field. Return or leaving the field applies the value;
// Escape restores it; Up / Down nudge a px value by 1 (10 with Shift).
class PropertyField : public views::Textfield,
                      public views::TextfieldController {
  METADATA_HEADER(PropertyField, views::Textfield)

 public:
  using CommitCallback =
      base::RepeatingCallback<bool(const std::string& property,
                                   const std::string& value)>;

  PropertyField(std::string property,
                std::u16string label,
                CommitCallback commit)
      : property_(std::move(property)), commit_(std::move(commit)) {
    set_controller(this);
    SetFontList(UiMonospaceFont().DeriveWithSizeDelta(-1));
    SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(0, 6)));
    GetViewAccessibility().SetName(std::move(label));
  }

  const std::string& property() const { return property_; }

  // Shows the page's value unless the user is typing in the field. A new
  // element replaces what was typed: it was meant for the old one.
  void ShowValue(const std::string& value, bool new_element) {
    shown_ = base::UTF8ToUTF16(value);
    if (!HasFocus() || new_element) {
      SetText(shown_);
    }
  }

  void OnThemeChanged() override {
    views::Textfield::OnThemeChanged();
    SetBackground(views::CreateRoundedRectBackground(
        IsDark(this) ? SkColorSetARGB(0x14, 0xFF, 0xFF, 0xFF)
                     : SkColorSetARGB(0x0D, 0x00, 0x00, 0x00),
        kRadiusChip));
    SetTextColorId(kColorOmniboxText);
  }

  void OnBlur() override {
    views::Textfield::OnBlur();
    Commit();
  }

  // views::TextfieldController:
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& event) override {
    if (event.type() != ui::EventType::kKeyPressed) {
      return false;
    }
    switch (event.key_code()) {
      case ui::VKEY_RETURN:
        Commit();
        SelectAll(false);
        return true;
      case ui::VKEY_ESCAPE:
        SetText(shown_);
        SelectAll(false);
        return true;
      case ui::VKEY_UP:
      case ui::VKEY_DOWN: {
        std::optional<double> px =
            inspector::ParsePx(base::UTF16ToUTF8(GetText()));
        if (!px) {
          return false;
        }
        const double step = event.IsShiftDown() ? 10 : 1;
        SetText(base::UTF8ToUTF16(inspector::FormatPx(
            *px + (event.key_code() == ui::VKEY_UP ? step : -step))));
        Commit();
        return true;
      }
      default:
        return false;
    }
  }

 private:
  void Commit() {
    const std::u16string text(GetText());
    if (text == shown_) {
      return;
    }
    if (!commit_.Run(property_, base::UTF16ToUTF8(text))) {
      // Not a value Studio can apply safely: show the page's value again.
      SetText(shown_);
    }
  }

  std::string property_;
  CommitCallback commit_;
  std::u16string shown_;
};

BEGIN_METADATA(PropertyField)
END_METADATA

// Compact Properties next to the selection (STUDIO_SPEC 3, Level 2: the
// information appears where the element is).
class PropertiesPopover : public views::View,
                          public views::ViewTargeterDelegate {
  METADATA_HEADER(PropertiesPopover, views::View)

 public:
  struct Delegate {
    PropertyField::CommitCallback commit;
    base::RepeatingClosure undo;
    base::RepeatingClosure redo;
    base::RepeatingClosure toggle_before;
    base::RepeatingClosure toggle_picking;
    base::RepeatingClosure close;
    // ST2: explain the selection in the Why Inspector (Debug mode).
    base::RepeatingClosure why;
    // ST3: hand the selection to a coding agent (Send to Agent sheet).
    base::RepeatingClosure send;
  };

  struct Content {
    std::string title;
    std::string source;
    bool source_is_ancestor = false;
    std::vector<std::string> rules;
    std::map<std::string, std::string> values;
    bool can_undo = false;
    bool can_redo = false;
    bool showing_before = false;
    bool picking = true;
    size_t override_count = 0;
  };

  explicit PropertiesPopover(Delegate delegate)
      : delegate_(std::move(delegate)) {
    SetEventTargeter(std::make_unique<views::ViewTargeter>(this));
    GetViewAccessibility().SetRole(ax::mojom::Role::kDialog);
    GetViewAccessibility().SetName(u"Properties");
    send_ = AddChildView(std::make_unique<IconButton>(
        delegate_.send, "share-2", u"Send to Agent"));
    why_ = AddChildView(std::make_unique<IconButton>(
        delegate_.why, "lightbulb", u"Why? Explain this element's layout"));
    undo_ = AddChildView(std::make_unique<IconButton>(delegate_.undo, "undo-2",
                                                      u"Undo override"));
    redo_ = AddChildView(std::make_unique<IconButton>(delegate_.redo, "redo-2",
                                                      u"Redo override"));
    before_ = AddChildView(std::make_unique<IconButton>(
        delegate_.toggle_before, "eye", u"Show the page before your changes"));
    pick_ = AddChildView(std::make_unique<IconButton>(
        delegate_.toggle_picking, "scan", u"Pick elements on the page"));
    close_ = AddChildView(
        std::make_unique<IconButton>(delegate_.close, "x", u"Close"));
    for (const SectionSpec& section : Sections()) {
      for (const PropertySpec& spec : section.properties) {
        fields_.push_back(AddChildView(std::make_unique<PropertyField>(
            spec.property, spec.label, delegate_.commit)));
      }
    }
    // Cmd+Z / Cmd+Shift+Z while focus is in the popover (not in a field,
    // where they edit the text). macOS also sends the Edit menu's Undo as
    // Ctrl+Z to a focused view.
    AddAccelerator(ui::Accelerator(ui::VKEY_Z, ui::EF_PLATFORM_ACCELERATOR));
    AddAccelerator(ui::Accelerator(
        ui::VKEY_Z, ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN));
#if BUILDFLAG(IS_MAC)
    AddAccelerator(ui::Accelerator(ui::VKEY_Z, ui::EF_CONTROL_DOWN));
    AddAccelerator(
        ui::Accelerator(ui::VKEY_Z, ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN));
#endif
  }

  ~PropertiesPopover() override {
    if (parent()) {
      parent()->SetEventTargeter(nullptr);
    }
  }

  void SetContent(Content content) {
    const bool new_element = content.title != content_.title;
    content_ = std::move(content);
    undo_->SetEnabled(content_.can_undo);
    redo_->SetEnabled(content_.can_redo);
    before_->SetToggled(content_.showing_before);
    pick_->SetToggled(content_.picking);
    for (PropertyField* field : fields_) {
      auto it = content_.values.find(field->property());
      field->ShowValue(
          it != content_.values.end() ? it->second : std::string(),
          new_element);
    }
    GetViewAccessibility().SetDescription(base::UTF8ToUTF16(content_.title));
    InvalidateLayout();
    SchedulePaint();
  }

  // The whole overlay size, shadow included.
  gfx::Size PreferredOverlaySize() const {
    return gfx::Size(kPopoverWidth + kShadowInsets.width(),
                     PanelHeight() + kShadowInsets.height());
  }

  // views::View:
  void AddedToWidget() override {
    if (parent()) {
      parent()->SetEventTargeter(std::make_unique<views::ViewTargeter>(this));
    }
  }

  void Layout(PassKey) override {
    const gfx::Rect panel = Panel();
    int x = panel.right() - kPanelPadding + 4;
    const int y = panel.y() + kPanelPadding - 2;
    for (IconButton* button : {close_.get(), pick_.get(), before_.get(),
                               redo_.get(), undo_.get(), why_.get(),
                               send_.get()}) {
      x -= kIconButtonSize;
      button->SetBounds(x, y, kIconButtonSize, kIconButtonSize);
    }
    int row_y = FieldsTop();
    size_t index = 0;
    for (const SectionSpec& section : Sections()) {
      row_y += kTitleHeight + kTitleGap;
      for (size_t i = 0; i < section.properties.size(); ++i, ++index) {
        fields_[index]->SetBounds(
            panel.x() + kPanelPadding + kLabelWidth,
            row_y + (kRowHeight - kFieldHeight) / 2,
            panel.width() - 2 * kPanelPadding - kLabelWidth, kFieldHeight);
        row_y += kRowHeight;
      }
      row_y += kSectionGap;
    }
  }

  void OnPaintBackground(gfx::Canvas* canvas) override {
    PaintPopover(this, canvas, Panel());
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const gfx::Rect panel = Panel();
    const int left = panel.x() + kPanelPadding;
    const int text_width = panel.width() - 2 * kPanelPadding;

    // Title: the element, monospace, elided before the header buttons.
    const gfx::FontList mono = UiMonospaceFont().DeriveWithSizeDelta(-1);
    const int title_width = send_->x() - 8 - left;
    canvas->DrawStringRectWithFlags(
        gfx::ElideText(base::UTF8ToUTF16(content_.title), mono, title_width,
                       gfx::ELIDE_TAIL),
        mono, Foreground(this),
        gfx::Rect(left, panel.y() + kPanelPadding - 2, title_width,
                  kIconButtonSize),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);

    // Where it comes from (display only: Studio never writes files).
    int y = panel.y() + kPanelPadding + kHeaderHeight - 2;
    const gfx::FontList caption = UiCaptionFont();
    for (const std::u16string& line : InfoLines()) {
      canvas->DrawStringRectWithFlags(
          gfx::ElideText(line, caption, text_width, gfx::ELIDE_MIDDLE), caption,
          Muted(this), gfx::Rect(left, y, text_width, kInfoLineHeight),
          gfx::Canvas::NO_SUBPIXEL_RENDERING);
      y += kInfoLineHeight;
    }

    // Sections and labels.
    const gfx::FontList title_font = UiCaptionFont(gfx::Font::Weight::MEDIUM);
    const gfx::FontList label_font = UiFont();
    int row_y = FieldsTop();
    for (const SectionSpec& section : Sections()) {
      canvas->DrawStringRectWithFlags(
          section.title, title_font, Muted(this),
          gfx::Rect(left, row_y, text_width, kTitleHeight),
          gfx::Canvas::NO_SUBPIXEL_RENDERING);
      row_y += kTitleHeight + kTitleGap;
      for (const PropertySpec& spec : section.properties) {
        canvas->DrawStringRectWithFlags(
            spec.label, label_font, Foreground(this, 0xCC),
            gfx::Rect(left, row_y, kLabelWidth - 8, kRowHeight),
            gfx::Canvas::NO_SUBPIXEL_RENDERING);
        row_y += kRowHeight;
      }
      row_y += kSectionGap;
    }

    // Footer: how much is overridden, and that it is temporary.
    const std::u16string footer =
        content_.override_count == 0
            ? u"No changes yet · nothing is written to your files"
            : base::UTF8ToUTF16(base::StringPrintf(
                  "%zu temporary change%s · nothing is written to your files",
                  content_.override_count,
                  content_.override_count == 1 ? "" : "s"));
    canvas->DrawStringRectWithFlags(
        gfx::ElideText(footer, caption, text_width, gfx::ELIDE_TAIL), caption,
        Muted(this), gfx::Rect(left, row_y - kSectionGap, text_width,
                               kInfoLineHeight),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

  bool AcceleratorPressed(const ui::Accelerator& accelerator) override {
    if (accelerator.IsShiftDown()) {
      delegate_.redo.Run();
    } else {
      delegate_.undo.Run();
    }
    return true;
  }

  bool CanHandleAccelerators() const override {
    // The accelerators are registered with the whole browser window's focus
    // manager: only while focus is on the popover's own buttons.
    const views::FocusManager* focus = GetFocusManager();
    const views::View* focused = focus ? focus->GetFocusedView() : nullptr;
    return IsDrawn() && focused && Contains(focused) &&
           !views::IsViewClass<views::Textfield>(focused);
  }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    SchedulePaint();
  }

  // views::ViewTargeterDelegate:
  bool DoesIntersectRect(const views::View* target,
                         const gfx::Rect& rect) const override {
    return Panel().Intersects(rect);
  }

 private:
  gfx::Rect Panel() const {
    gfx::Rect panel = GetLocalBounds();
    panel.Inset(kShadowInsets);
    return panel;
  }

  std::vector<std::u16string> InfoLines() const {
    std::vector<std::u16string> lines;
    if (!content_.source.empty()) {
      lines.push_back(base::UTF8ToUTF16(
          (content_.source_is_ancestor ? "In " : "Source ") + content_.source));
    } else {
      lines.push_back(u"No source attribute (add vite-plugin-ramosus)");
    }
    for (const std::string& rule : content_.rules) {
      lines.push_back(base::UTF8ToUTF16(rule));
    }
    return lines;
  }

  int InfoHeight() const {
    return static_cast<int>(InfoLines().size()) * kInfoLineHeight;
  }

  int FieldsTop() const {
    return Panel().y() + kPanelPadding + kHeaderHeight - 2 + InfoHeight() +
           kSectionGap;
  }

  int PanelHeight() const {
    int height = kPanelPadding + kHeaderHeight - 2 + InfoHeight() + kSectionGap;
    for (const SectionSpec& section : Sections()) {
      height += kTitleHeight + kTitleGap +
                static_cast<int>(section.properties.size()) * kRowHeight +
                kSectionGap;
    }
    // The footer takes the last section gap's place, then the edge.
    return height - kSectionGap + kInfoLineHeight + kPanelPadding;
  }

  Delegate delegate_;
  Content content_;
  raw_ptr<IconButton> send_ = nullptr;
  raw_ptr<IconButton> why_ = nullptr;
  raw_ptr<IconButton> undo_ = nullptr;
  raw_ptr<IconButton> redo_ = nullptr;
  raw_ptr<IconButton> before_ = nullptr;
  raw_ptr<IconButton> pick_ = nullptr;
  raw_ptr<IconButton> close_ = nullptr;
  std::vector<raw_ptr<PropertyField>> fields_;
};

BEGIN_METADATA(PropertiesPopover)
END_METADATA

}  // namespace

// --- StudioInspector ---------------------------------------------------------

class StudioInspector::Impl {
 public:
  explicit Impl(BrowserView* browser_view) : browser_view_(browser_view) {}
  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;
  ~Impl() {
    if (controller_) {
      controller_->SetActive(false);
    }
  }

  void Update(StudioSession* session, views::WebView* web_view, int top_inset) {
    const bool design = StudioEnabled() && session && session->attached() &&
                        session->web_contents() && web_view &&
                        session->mode() == Mode::kDesign;
    InspectorController* controller =
        design ? InspectorController::GetOrCreateForWebContents(
                     session->web_contents())
               : nullptr;
    if (controller != controller_.get()) {
      if (controller_) {
        controller_->SetActive(false);
      }
      controller_ = controller ? controller->GetWeakPtr() : nullptr;
      controller_changed_ =
          controller ? controller->AddChangedCallback(base::BindRepeating(
                           &Impl::Render, base::Unretained(this)))
                     : base::CallbackListSubscription();
    }
    if (controller) {
      controller->Bind(session);
      controller->SetActive(true);
    }
    web_view_.SetView(web_view);
    top_inset_ = top_inset;
    Render();
  }

 private:
  SelectionView* selection_view() {
    return box_overlay_ ? static_cast<SelectionView*>(box_overlay_->contents())
                        : nullptr;
  }
  PropertiesPopover* popover() {
    return popover_overlay_
               ? static_cast<PropertiesPopover*>(popover_overlay_->contents())
               : nullptr;
  }

  void Hide() {
    if (box_overlay_) {
      box_overlay_->Hide();
    }
    if (popover_overlay_) {
      popover_overlay_->Hide();
    }
  }

  void EnsureOverlays() {
    // The selection first, so the popover stacks above it.
    if (!box_overlay_) {
      box_overlay_ = std::make_unique<Overlay>(
          browser_view_,
          std::make_unique<SelectionView>(base::BindRepeating(
              &Impl::OnDrag, weak_factory_.GetWeakPtr())),
          "RamosusStudioSelection", Overlay::Layer::kPageContent);
    }
    if (!popover_overlay_) {
      PropertiesPopover::Delegate delegate;
      delegate.commit = base::BindRepeating(&Impl::OnCommit,
                                            base::Unretained(this));
      delegate.undo = base::BindRepeating(&Impl::OnUndo, base::Unretained(this));
      delegate.redo = base::BindRepeating(&Impl::OnRedo, base::Unretained(this));
      delegate.toggle_before = base::BindRepeating(&Impl::OnToggleBefore,
                                                   base::Unretained(this));
      delegate.toggle_picking = base::BindRepeating(&Impl::OnTogglePicking,
                                                    base::Unretained(this));
      delegate.close =
          base::BindRepeating(&Impl::OnClose, base::Unretained(this));
      delegate.why = base::BindRepeating(&Impl::OnWhy, base::Unretained(this));
      delegate.send =
          base::BindRepeating(&Impl::OnSend, base::Unretained(this));
      popover_overlay_ = std::make_unique<Overlay>(
          browser_view_, std::make_unique<PropertiesPopover>(std::move(delegate)),
          "RamosusStudioProperties", Overlay::Layer::kPageContent);
    }
  }

  void Render() {
    InspectorController* controller = controller_.get();
    views::View* web_view = web_view_.view();
    if (!controller || !web_view || !web_view->GetWidget() ||
        !web_view->IsDrawn()) {
      Hide();
      return;
    }
    EnsureOverlays();
    SelectionView* view = selection_view();
    PropertiesPopover* panel = popover();
    if (!view || !panel) {
      return;
    }

    // CDP boxes are CSS px of the viewport; the page view shows them scaled
    // by the tab's zoom.
    const float zoom = static_cast<float>(blink::ZoomLevelToZoomFactor(
        content::HostZoomMap::GetZoomLevel(&controller->GetWebContents())));
    const Selected* selected = controller->selection();

    SelectionView::State state;
    state.zoom = zoom > 0 ? zoom : 1;
    state.top_inset = top_inset_;
    state.hover = controller->hover();
    state.showing_before = controller->showing_before();
    if (selected && selected->box) {
      state.selected = selected->box;
      state.tokens = controller->Tokens();
      for (const char* property :
           {"padding-top", "padding-right", "padding-bottom", "padding-left",
            "margin-top", "margin-right", "margin-bottom", "margin-left"}) {
        state.start_values[property] =
            inspector::ParsePx(controller->Computed(property)).value_or(0);
      }
      const std::string display = controller->Computed("display");
      if (display.find("flex") != std::string::npos ||
          display.find("grid") != std::string::npos) {
        state.gaps = inspector::GapBands(selected->children);
      }
      if (controller->alt_down() && controller->hover()) {
        state.measure = inspector::Measure(selected->box->border,
                                           controller->hover()->border);
      }
    }
    view->SetState(std::move(state));

    const gfx::Rect page = views::View::ConvertRectToTarget(
        web_view, browser_view_, web_view->GetLocalBounds());
    box_overlay_->Show(page);

    if (!selected || !selected->box) {
      popover_overlay_->Hide();
      return;
    }
    PropertiesPopover::Content content;
    content.title = selected->selector.empty() ? selected->tag
                                               : selected->selector;
    content.source = selected->source;
    content.source_is_ancestor = selected->source_is_ancestor;
    content.rules = selected->rules;
    for (const SectionSpec& section : Sections()) {
      for (const PropertySpec& spec : section.properties) {
        content.values[spec.property] = controller->Computed(spec.property);
      }
    }
    content.can_undo = controller->history().CanUndo();
    content.can_redo = controller->history().CanRedo();
    content.showing_before = controller->showing_before();
    content.picking = controller->picking();
    content.override_count = controller->history().current().size();
    panel->SetContent(std::move(content));

    // Next to the selection: to its right, else its left, else inside the
    // page's right edge; vertically level with it, kept on the page.
    const gfx::Size size = panel->PreferredOverlaySize();
    const gfx::RectF border =
        CssToView(selected->box->border, zoom > 0 ? zoom : 1);
    const gfx::Rect anchor = gfx::ToEnclosingRect(gfx::RectF(
        page.x() + border.x(), page.y() + border.y(), border.width(),
        border.height()));
    const int panel_width = kPopoverWidth;
    int x = anchor.right() + kAnchorGap;
    if (x + panel_width > page.right() - kAnchorGap) {
      x = anchor.x() - kAnchorGap - panel_width;
    }
    if (x < page.x() + kAnchorGap) {
      x = page.right() - kAnchorGap - panel_width;
    }
    const int top = page.y() + top_inset_ + kAnchorGap;
    const int bottom = page.bottom() - kAnchorGap;
    int y = std::clamp(anchor.y(), top,
                       std::max(top, bottom - (size.height() -
                                               kShadowInsets.height())));
    gfx::Rect bounds(x - kShadowInsets.left(), y - kShadowInsets.top(),
                     size.width(), size.height());
    popover_overlay_->Show(bounds);
  }

  void OnDrag(const std::string& property,
              const std::string& value,
              bool first) {
    if (controller_) {
      controller_->SetProperty(property, value, first);
    }
  }

  bool OnCommit(const std::string& property, const std::string& value) {
    return controller_ && controller_->SetProperty(property, value, true);
  }
  void OnUndo() {
    if (controller_) {
      controller_->Undo();
    }
  }
  void OnRedo() {
    if (controller_) {
      controller_->Redo();
    }
  }
  void OnToggleBefore() {
    if (controller_) {
      controller_->SetShowingBefore(!controller_->showing_before());
    }
  }
  void OnTogglePicking() {
    if (controller_) {
      controller_->SetPicking(!controller_->picking());
    }
  }
  void OnClose() {
    if (controller_) {
      controller_->ClearSelection();
    }
  }
  // "Why?": hand the selection to the Why Inspector and switch to Debug.
  // The mode changes in a later task: SetMode updates this inspector, and
  // the press is still on the popover's stack.
  void OnWhy() {
    const Selected* selected = controller_ ? controller_->selection() : nullptr;
    StudioSession* session = controller_ ? controller_->session() : nullptr;
    if (!selected || !selected->backend_node_id || !session) {
      return;
    }
    RequestWhy(&controller_->GetWebContents(), selected->backend_node_id);
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<StudioSession> session) {
                         if (session) {
                           session->SetMode(Mode::kDebug);
                         }
                       },
                       session->GetWeakPtr()));
  }

  // "Send to Agent": the window's handoff sheet takes the selection.
  void OnSend() {
    if (controller_) {
      RequestSendToAgent(&controller_->GetWebContents());
    }
  }

  raw_ptr<BrowserView> browser_view_;
  views::ViewTracker web_view_;
  int top_inset_ = 0;
  base::WeakPtr<InspectorController> controller_;
  base::CallbackListSubscription controller_changed_;
  // The overlays' views call back into this Impl (unretained), so they are
  // destroyed before the rest of it.
  std::unique_ptr<Overlay> box_overlay_;
  std::unique_ptr<Overlay> popover_overlay_;
  base::WeakPtrFactory<Impl> weak_factory_{this};
};

StudioInspector::StudioInspector(BrowserView* browser_view)
    : impl_(std::make_unique<Impl>(browser_view)) {}

StudioInspector::~StudioInspector() = default;

void StudioInspector::Update(StudioSession* session,
                             views::WebView* web_view,
                             int top_inset) {
  impl_->Update(session, web_view, top_inset);
}

}  // namespace mori::studio

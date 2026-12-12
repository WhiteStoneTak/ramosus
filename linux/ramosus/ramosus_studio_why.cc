// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_studio_why.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <map>
#include <set>
#include <utility>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_overlay.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio_inspector.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio_why_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_style.h"
#include "chrome/browser/ui/views/ramosus/ramosus_typography.h"
#include "content/public/browser/host_zoom_map.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"
#include "third_party/blink/public/common/page/page_zoom.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/view.h"
#include "ui/views/view_targeter.h"
#include "ui/views/view_targeter_delegate.h"
#include "ui/views/view_tracker.h"
#include "url/gurl.h"

namespace mori::studio {

// --- Pure helpers -------------------------------------------------------------

namespace why {

TryRule::TryRule() = default;
TryRule::TryRule(const TryRule&) = default;
TryRule& TryRule::operator=(const TryRule&) = default;
TryRule::~TryRule() = default;

std::optional<TryRule> ParseTryRule(std::string_view try_this) {
  const size_t open = try_this.find('{');
  const size_t close = try_this.rfind('}');
  if (open == std::string_view::npos || close == std::string_view::npos ||
      close < open) {
    return std::nullopt;  // Prose: nothing to apply.
  }
  TryRule rule;
  rule.selector = std::string(
      base::TrimWhitespaceASCII(try_this.substr(0, open), base::TRIM_ALL));
  if (rule.selector.empty() || !inspector::IsSafeSelector(rule.selector) ||
      !base::TrimWhitespaceASCII(try_this.substr(close + 1), base::TRIM_ALL)
           .empty()) {
    return std::nullopt;
  }
  const std::string_view body = try_this.substr(open + 1, close - open - 1);
  for (std::string_view declaration : base::SplitStringPiece(
           body, ";", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    const size_t colon = declaration.find(':');
    if (colon == std::string_view::npos) {
      return std::nullopt;
    }
    std::string property = base::ToLowerASCII(base::TrimWhitespaceASCII(
        declaration.substr(0, colon), base::TRIM_ALL));
    std::string_view value = base::TrimWhitespaceASCII(
        declaration.substr(colon + 1), base::TRIM_ALL);
    // The inspector stylesheet marks every override !important itself.
    constexpr std::string_view kImportant = "!important";
    if (base::EndsWith(value, kImportant,
                       base::CompareCase::INSENSITIVE_ASCII)) {
      value = base::TrimWhitespaceASCII(
          value.substr(0, value.size() - kImportant.size()), base::TRIM_ALL);
    }
    if (!inspector::IsSafeProperty(property) || value.empty() ||
        !inspector::IsSafeValue(value)) {
      return std::nullopt;
    }
    rule.declarations.emplace_back(std::move(property), std::string(value));
  }
  if (rule.declarations.empty()) {
    return std::nullopt;
  }
  return rule;
}

}  // namespace why

namespace {

// --- Console errors (toolbar list) ----------------------------------------------

std::string Truncate(std::string text, size_t max) {
  if (text.size() > max) {
    // Cut on a UTF-8 boundary.
    size_t cut = max;
    while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) {
      --cut;
    }
    text = text.substr(0, cut) + "…";
  }
  return text;
}

std::string FirstLine(std::string_view text) {
  const size_t newline = text.find('\n');
  return std::string(base::TrimWhitespaceASCII(
      newline == std::string_view::npos ? text : text.substr(0, newline),
      base::TRIM_ALL));
}

// "…/src/App.tsx" from a URL: the path is what a developer recognises.
std::string ShortSourcePath(const std::string& url) {
  const GURL gurl(url);
  std::string path =
      gurl.is_valid() && gurl.has_path() ? std::string(gurl.path()) : url;
  if (path.size() > 60) {
    path = "…" + path.substr(path.size() - 59);
  }
  return path;
}

// CDP line numbers are 0-based (V8 and Log.entryAdded alike).
std::string LocationOf(const std::string* url, std::optional<int> line) {
  if (!url || url->empty()) {
    return std::string();
  }
  std::string location = ShortSourcePath(*url);
  if (line && *line >= 0) {
    location += ":" + base::NumberToString(*line + 1);
  }
  return location;
}

std::string LocationOfStack(const base::DictValue* stack) {
  const base::ListValue* frames = stack ? stack->FindList("callFrames")
                                        : nullptr;
  const base::DictValue* top =
      frames && !frames->empty() ? frames->front().GetIfDict() : nullptr;
  if (!top) {
    return std::string();
  }
  return LocationOf(top->FindString("url"), top->FindInt("lineNumber"));
}

// One console argument as console.error shows it, roughly.
std::string ArgumentText(const base::Value& argument) {
  const base::DictValue* object = argument.GetIfDict();
  if (!object) {
    return std::string();
  }
  if (const base::Value* value = object->Find("value")) {
    if (const std::string* text = value->GetIfString()) {
      return *text;
    }
    if (value->is_int() || value->is_double()) {
      return base::NumberToString(value->GetDouble());
    }
    if (value->is_bool()) {
      return value->GetBool() ? "true" : "false";
    }
    if (value->is_none()) {
      return "null";
    }
  }
  if (const std::string* text = object->FindString("unserializableValue")) {
    return *text;
  }
  if (const std::string* text = object->FindString("description")) {
    return FirstLine(*text);
  }
  if (const std::string* type = object->FindString("type")) {
    return *type;
  }
  return std::string();
}

// The tab's recent console errors, for the toolbar's error list. Fed by the
// session's events only; it never asks the page for anything.
class ConsoleLog : public content::WebContentsUserData<ConsoleLog> {
 public:
  ~ConsoleLog() override = default;

  void Bind(StudioSession* session) {
    entries_.clear();
    subscription_ = session->AddEventObserver(base::BindRepeating(
        &ConsoleLog::OnEvent, weak_factory_.GetWeakPtr()));
  }

  std::vector<ConsoleError> Errors() const {
    std::vector<ConsoleError> out;
    out.reserve(entries_.size());
    for (const Entry& entry : entries_) {
      out.push_back(entry.error);
    }
    return out;
  }

 private:
  friend class content::WebContentsUserData<ConsoleLog>;

  struct Entry {
    ConsoleError error;
    int exception_id = 0;
  };

  explicit ConsoleLog(content::WebContents* contents)
      : content::WebContentsUserData<ConsoleLog>(*contents) {}

  void OnEvent(const std::string& method, const base::DictValue& params) {
    if (method == "Runtime.exceptionThrown") {
      const base::DictValue* details = params.FindDict("exceptionDetails");
      if (!details) {
        return;
      }
      std::string text;
      if (const std::string* description =
              details->FindStringByDottedPath("exception.description")) {
        text = FirstLine(*description);
      }
      if (text.empty()) {
        if (const std::string* summary = details->FindString("text")) {
          text = *summary;
        }
      }
      std::string location = LocationOf(details->FindString("url"),
                                        details->FindInt("lineNumber"));
      if (location.empty()) {
        location = LocationOfStack(details->FindDict("stackTrace"));
      }
      Add(std::move(text), std::move(location),
          details->FindInt("exceptionId").value_or(0));
    } else if (method == "Runtime.exceptionRevoked") {
      // A rejection that got a handler later, as the toolbar's count.
      const int id = params.FindInt("exceptionId").value_or(0);
      if (id) {
        std::erase_if(entries_,
                      [id](const Entry& e) { return e.exception_id == id; });
      }
    } else if (method == "Runtime.consoleAPICalled") {
      const std::string* type = params.FindString("type");
      if (!type || (*type != "error" && *type != "assert")) {
        return;
      }
      std::string text;
      if (const base::ListValue* args = params.FindList("args")) {
        for (const base::Value& argument : *args) {
          const std::string piece = ArgumentText(argument);
          if (!piece.empty()) {
            text += text.empty() ? piece : " " + piece;
          }
          if (text.size() > why::kMaxConsoleErrorText) {
            break;
          }
        }
      }
      if (*type == "assert") {
        text = text.empty() ? "Assertion failed"
                            : "Assertion failed: " + text;
      }
      Add(std::move(text), LocationOfStack(params.FindDict("stackTrace")), 0);
    } else if (method == "Log.entryAdded") {
      const base::DictValue* entry = params.FindDict("entry");
      const std::string* level = entry ? entry->FindString("level") : nullptr;
      if (!level || *level != "error") {
        return;
      }
      const std::string* text = entry->FindString("text");
      Add(text ? *text : std::string(),
          LocationOf(entry->FindString("url"), entry->FindInt("lineNumber")),
          0);
    } else if (method == "Runtime.executionContextsCleared") {
      // A new document in the main frame, as the toolbar's count.
      entries_.clear();
    }
  }

  void Add(std::string text, std::string location, int exception_id) {
    if (text.empty()) {
      text = "Error";
    }
    Entry entry;
    entry.error.text = Truncate(FirstLine(text).empty() ? text : FirstLine(text),
                                why::kMaxConsoleErrorText);
    entry.error.location = std::move(location);
    entry.exception_id = exception_id;
    entries_.push_back(std::move(entry));
    while (entries_.size() > why::kMaxConsoleErrors) {
      entries_.pop_front();
    }
  }

  std::deque<Entry> entries_;
  base::CallbackListSubscription subscription_;
  base::WeakPtrFactory<ConsoleLog> weak_factory_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(ConsoleLog);

// --- The per-tab controller (CDP) ---------------------------------------------

constexpr char kObjectGroup[] = "ramosus-studio-why";
constexpr char kWorldName[] = "Ramosus Studio";
// The spec's limits: ancestors up to the root or 25 levels.
constexpr size_t kMaxAncestors = 25;
constexpr size_t kMaxDeclarations = 400;
// Most results one question shows; the rest are counted.
constexpr size_t kMaxShownDiagnoses = 4;

constexpr std::array<why::Kind, 5> kKinds = {
    why::Kind::kOverflow, why::Kind::kZIndex, why::Kind::kNotCentered,
    why::Kind::kNotClickable, why::Kind::kCssNotApplying};

const char16_t* KindLabel(why::Kind kind) {
  switch (kind) {
    case why::Kind::kOverflow:
      return u"Overflow";
    case why::Kind::kZIndex:
      return u"z-index";
    case why::Kind::kNotCentered:
      return u"Centering";
    case why::Kind::kNotClickable:
      return u"Click";
    case why::Kind::kCssNotApplying:
      return u"CSS";
  }
  return u"";
}

const char16_t* KindQuestion(why::Kind kind) {
  switch (kind) {
    case why::Kind::kOverflow:
      return u"Why does it overflow?";
    case why::Kind::kZIndex:
      return u"Why doesn't z-index work?";
    case why::Kind::kNotCentered:
      return u"Why isn't it centered?";
    case why::Kind::kNotClickable:
      return u"Why can't I click it?";
    case why::Kind::kCssNotApplying:
      return u"Why doesn't this CSS apply?";
  }
  return u"";
}

// Computed properties the diagnoses read (and the "before" of a Try).
// Read with getComputedStyle in Studio's isolated world, for the element
// and each ancestor.
constexpr char kFacts[] = R"JS(function() {
  const el = this;
  if (!el || el.nodeType !== 1) return null;
  const doc = el.ownerDocument;
  const win = doc.defaultView;
  const PROPS = ['display', 'position', 'z-index', 'opacity', 'transform',
      'filter', 'backdrop-filter', 'perspective', 'clip-path', 'mask-image',
      'isolation', 'mix-blend-mode', 'will-change', 'contain',
      'container-type', 'pointer-events', 'visibility', 'overflow-x',
      'overflow-y', 'white-space', 'box-sizing', 'min-width', 'max-width',
      'width', 'flex-shrink', 'align-self', 'justify-self', 'flex-direction',
      'justify-content', 'align-items', 'justify-items', 'text-align',
      'margin-left', 'margin-right', 'margin-top', 'margin-bottom',
      'background-color'];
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
  const selectorOf = (target) => {
    const parts = [];
    for (let n = target; n && n.nodeType === 1; n = n.parentElement) {
      if (n.id && unique('#' + esc(n.id))) { parts.unshift('#' + esc(n.id)); break; }
      if (n === doc.documentElement) { parts.unshift('html'); break; }
      parts.unshift(step(n));
    }
    return parts.join(' > ');
  };
  const styleOf = (n) => {
    const cs = win.getComputedStyle(n);
    const out = {};
    for (const p of PROPS) out[p] = cs.getPropertyValue(p);
    return out;
  };
  const px = (v) => parseFloat(v) || 0;
  const parentOf = (n) => n.assignedSlot || n.parentElement ||
      (n.parentNode && n.parentNode.host) || null;
  const r = el.getBoundingClientRect();
  const s = win.getComputedStyle(el);
  const out = {
    selector: selectorOf(el), tag: el.localName, style: styleOf(el),
    inert: !!el.inert, width: r.width, height: r.height,
    scrollWidth: el.scrollWidth, clientWidth: el.clientWidth,
    disabled: el.matches(':disabled'), ancestors: []
  };
  const p = parentOf(el);
  if (p && p.nodeType === 1) {
    const pr = p.getBoundingClientRect();
    const ps = win.getComputedStyle(p);
    if (ps.display !== 'inline') {
      out.parentContentWidth = Math.max(
          0, p.clientWidth - px(ps.paddingLeft) - px(ps.paddingRight));
    }
    const cl = pr.left + px(ps.borderLeftWidth) + px(ps.paddingLeft);
    const cr = pr.right - px(ps.borderRightWidth) - px(ps.paddingRight);
    const ct = pr.top + px(ps.borderTopWidth) + px(ps.paddingTop);
    const cb = pr.bottom - px(ps.borderBottomWidth) - px(ps.paddingBottom);
    out.gaps = {
      left: (r.left - px(s.marginLeft)) - cl,
      right: cr - (r.right + px(s.marginRight)),
      top: (r.top - px(s.marginTop)) - ct,
      bottom: cb - (r.bottom + px(s.marginBottom))
    };
  }
  const cx = r.left + r.width / 2;
  const cy = r.top + r.height / 2;
  if (r.width > 0 && r.height > 0 && cx >= 0 && cy >= 0 &&
      cx < win.innerWidth && cy < win.innerHeight) {
    const root = el.getRootNode();
    const hit = (root && root.elementFromPoint ? root : doc)
        .elementFromPoint(cx, cy);
    if (hit) {
      const hs = win.getComputedStyle(hit);
      out.hit = {selector: selectorOf(hit), self: hit === el || el.contains(hit),
                 pointerEvents: hs.pointerEvents, opacity: hs.opacity,
                 background: hs.backgroundColor};
    }
  }
  for (let n = p; n && n.nodeType === 1 && out.ancestors.length < 25;
       n = parentOf(n)) {
    out.ancestors.push({selector: selectorOf(n), tag: n.localName,
                        style: styleOf(n), inert: !!n.inert});
  }
  return out;
})JS";

struct SheetInfo {
  std::string source_url;
  int start_line = 0;
};

// What one diagnosis run produced, for the panel and for Try.
struct WhyResult {
  WhyResult() = default;
  WhyResult(const WhyResult&) = default;
  WhyResult& operator=(const WhyResult&) = default;
  ~WhyResult() = default;

  std::string title;
  std::array<std::vector<why::Diagnosis>, kKinds.size()> by_kind;
  // Selectors a Try may target: the element, its ancestors, what covers it
  // and the matched rules'. Anything else in a try_this is a placeholder
  // ("this element") and is not applied.
  std::set<std::string> selectors;
  // selector -> computed (property -> value), for a Try's "before".
  std::map<std::string, std::map<std::string, std::string>> computed;
};

std::string StyleValue(const base::DictValue* style,
                       std::string_view property,
                       std::string_view fallback) {
  const std::string* value = style ? style->FindString(property) : nullptr;
  if (!value || value->empty()) {
    return std::string(fallback);
  }
  return *value;
}

double StyleNumber(const base::DictValue* style,
                   std::string_view property,
                   double fallback) {
  double number = fallback;
  if (const std::string* value = style ? style->FindString(property) : nullptr;
      value && base::StringToDouble(*value, &number) && std::isfinite(number)) {
    return number;
  }
  return fallback;
}

// The element facts from one entry of kFacts ("style", "selector", ...).
void FillElement(const base::DictValue& info, why::ElementFacts& element) {
  if (const std::string* selector = info.FindString("selector");
      selector && inspector::IsSafeSelector(*selector)) {
    element.selector = *selector;
  }
  if (const std::string* tag = info.FindString("tag")) {
    element.tag = tag->substr(0, 64);
  }
  element.inert = info.FindBool("inert").value_or(false);
  const base::DictValue* style = info.FindDict("style");
  element.display = StyleValue(style, "display", element.display);
  element.position = StyleValue(style, "position", element.position);
  int z = 0;
  if (const std::string* value = style ? style->FindString("z-index") : nullptr;
      value && *value != "auto" && base::StringToInt(*value, &z)) {
    element.z_index = z;
  }
  element.opacity = StyleNumber(style, "opacity", 1.0);
  element.transform = StyleValue(style, "transform", element.transform);
  element.filter = StyleValue(style, "filter", element.filter);
  element.backdrop_filter =
      StyleValue(style, "backdrop-filter", element.backdrop_filter);
  element.perspective = StyleValue(style, "perspective", element.perspective);
  element.clip_path = StyleValue(style, "clip-path", element.clip_path);
  element.mask_image = StyleValue(style, "mask-image", element.mask_image);
  element.isolation = StyleValue(style, "isolation", element.isolation);
  element.mix_blend_mode =
      StyleValue(style, "mix-blend-mode", element.mix_blend_mode);
  element.will_change = StyleValue(style, "will-change", element.will_change);
  element.contain = StyleValue(style, "contain", element.contain);
  element.container_type =
      StyleValue(style, "container-type", element.container_type);
  element.pointer_events =
      StyleValue(style, "pointer-events", element.pointer_events);
  element.visibility = StyleValue(style, "visibility", element.visibility);
}

std::map<std::string, std::string> ComputedMap(const base::DictValue& info) {
  std::map<std::string, std::string> out;
  if (const base::DictValue* style = info.FindDict("style")) {
    for (const auto [key, value] : *style) {
      if (const std::string* text = value.GetIfString()) {
        out[key] = *text;
      }
    }
  }
  return out;
}

// The specified value of one margin side: the longhand, else the logical
// or shorthand that sets it (LTR, horizontal writing). Computed margins are
// already px and lose "auto", which the centering rules need.
std::string SpecifiedMargin(const why::ElementFacts& element,
                            std::string_view side) {
  using why::internal::Winning;
  const bool inline_axis = side == "left" || side == "right";
  const bool start = side == "left" || side == "top";
  if (const why::MatchedDeclaration* d =
          Winning(element, base::StrCat({"margin-", side}))) {
    return d->value;
  }
  const std::string axis = inline_axis ? "inline" : "block";
  if (const why::MatchedDeclaration* d = Winning(
          element, base::StrCat({"margin-", axis, start ? "-start" : "-end"}))) {
    return d->value;
  }
  if (const why::MatchedDeclaration* d =
          Winning(element, base::StrCat({"margin-", axis}))) {
    std::vector<std::string> parts = base::SplitString(
        d->value, " ", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
    if (!parts.empty()) {
      return parts.size() > 1 && !start ? parts[1] : parts[0];
    }
  }
  if (const why::MatchedDeclaration* d = Winning(element, "margin")) {
    std::vector<std::string> parts = base::SplitString(
        d->value, " ", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
    // CSS order: top right bottom left, with the usual repetition.
    if (!parts.empty() && parts.size() <= 4) {
      const size_t n = parts.size();
      const size_t top = 0;
      const size_t right = n > 1 ? 1 : 0;
      const size_t bottom = n > 2 ? 2 : 0;
      const size_t left = n > 3 ? 3 : right;
      if (side == "top") {
        return parts[top];
      }
      if (side == "right") {
        return parts[right];
      }
      if (side == "bottom") {
        return parts[bottom];
      }
      return parts[left];
    }
  }
  return "0px";
}

// One Studio tab's Why Inspector state: the CDP side. Lives as long as the
// tab; bound to the tab's current StudioSession.
class WhyController : public content::WebContentsUserData<WhyController> {
 public:
  enum class Phase { kIdle, kLoading, kReady, kFailed };

  ~WhyController() override = default;

  base::WeakPtr<WhyController> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

  base::CallbackListSubscription AddChangedCallback(
      base::RepeatingClosure callback) {
    return changed_callbacks_.Add(std::move(callback));
  }

  // Follows `session`. Subscribes before the inspector enables CSS (Studio's
  // window tracker updates this first), so the style sheets it reports are
  // known here too. Sends nothing until something is explained.
  void Bind(StudioSession* session) {
    if (!session || (session_ && session_.get() == session)) {
      return;
    }
    Reset();
    session_ = session->GetWeakPtr();
    event_subscription_ = session->AddEventObserver(base::BindRepeating(
        &WhyController::OnEvent, weak_factory_.GetWeakPtr()));
    shutdown_subscription_ = session->AddWillShutdownCallback(base::BindOnce(
        &WhyController::OnWillShutdown, weak_factory_.GetWeakPtr()));
  }

  // Whether this tab is the one on screen in Debug mode.
  void SetActive(bool active) {
    if (active_ == active) {
      return;
    }
    active_ = active;
    if (active_) {
      if (pending_) {
        const int pending = pending_;
        pending_ = 0;
        Explain(pending, /*keep_kind=*/false);
      }
      picking_ = !target_;
      // The page moves under the element (scrolling, HMR): follow its box.
      refresh_timer_.Start(FROM_HERE, base::Milliseconds(600),
                           base::BindRepeating(&WhyController::FetchBox,
                                               base::Unretained(this)));
    } else {
      refresh_timer_.Stop();
      hover_.reset();
    }
    SyncInspectMode();
    Notify();
  }

  // The Visual Inspector's "Why?": explained once Debug mode shows.
  void Request(int backend_node_id) {
    if (active_ && session_) {
      Explain(backend_node_id, /*keep_kind=*/false);
      picking_ = false;
      SyncInspectMode();
      return;
    }
    pending_ = backend_node_id;
  }

  void SetPicking(bool picking) {
    picking_ = picking;
    if (!picking_) {
      hover_.reset();
    }
    SyncInspectMode();
    Notify();
  }

  void ClearTarget() {
    ++generation_;
    target_ = 0;
    phase_ = Phase::kIdle;
    result_.reset();
    box_.reset();
    picking_ = true;
    SyncInspectMode();
    Notify();
  }

  void SelectKind(size_t index) {
    if (index < kKinds.size() && index != kind_index_) {
      kind_index_ = index;
      Notify();
    }
  }

  // Applies diagnosis `item` of the selected question as a temporary
  // override (one Undo step). False when it is prose or not applicable.
  bool Try(size_t item) {
    if (!result_ || kind_index_ >= kKinds.size()) {
      return false;
    }
    const std::vector<why::Diagnosis>& list = result_->by_kind[kind_index_];
    if (item >= list.size()) {
      return false;
    }
    std::optional<why::TryRule> rule = TryRuleFor(list[item]);
    if (!rule) {
      return false;
    }
    std::vector<StyleOverride> changes;
    const auto computed = result_->computed.find(rule->selector);
    for (const auto& [property, value] : rule->declarations) {
      std::string before;
      if (computed != result_->computed.end()) {
        auto it = computed->second.find(property);
        if (it != computed->second.end()) {
          before = it->second;
        }
      }
      changes.emplace_back(rule->selector, property, std::move(before), value);
    }
    if (!ApplyInspectorOverrides(&GetWebContents(), changes)) {
      return false;
    }
    last_try_ = list[item].try_this;
    ScheduleReexplain();
    Notify();
    return true;
  }

  void UndoTry() {
    UndoInspectorOverride(&GetWebContents());
    last_try_.clear();
    ScheduleReexplain();
    Notify();
  }

  // A try_this Studio can apply: CSS whose selector is one it knows.
  std::optional<why::TryRule> TryRuleFor(const why::Diagnosis& diagnosis) const {
    std::optional<why::TryRule> rule = why::ParseTryRule(diagnosis.try_this);
    if (!rule || !result_ || !result_->selectors.contains(rule->selector)) {
      return std::nullopt;
    }
    return rule;
  }

  Phase phase() const { return phase_; }
  const std::optional<WhyResult>& result() const { return result_; }
  const std::optional<gfx::RectF>& box() const { return box_; }
  const std::optional<gfx::RectF>& hover() const { return hover_; }
  bool picking() const { return picking_; }
  bool has_target() const { return target_ != 0; }
  size_t kind_index() const { return kind_index_; }
  const std::string& last_try() const { return last_try_; }

 private:
  friend class content::WebContentsUserData<WhyController>;

  explicit WhyController(content::WebContents* contents)
      : content::WebContentsUserData<WhyController>(*contents) {}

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

  // Forgets the session and everything that belongs to its documents.
  void Reset() {
    ++epoch_;
    ++generation_;
    target_ = 0;
    pending_ = 0;
    phase_ = Phase::kIdle;
    result_.reset();
    box_.reset();
    hover_.reset();
    matched_.reset();
    facts_.reset();
    last_try_.clear();
    sheets_.clear();
    frame_id_.clear();
    context_id_ = 0;
    enabled_ = false;
    inspect_on_ = false;
    picking_ = true;
    event_subscription_ = {};
    shutdown_subscription_ = {};
    session_ = nullptr;
  }

  void OnWillShutdown() {
    // The inspector empties its stylesheet (and with it every Try) itself.
    refresh_timer_.Stop();
    Reset();
    Notify();
  }

  void EnsureEnabled() {
    if (enabled_) {
      return;
    }
    enabled_ = true;
    // Idempotent when the inspector enabled them already.
    Send("DOM.enable", base::DictValue(), base::DoNothing());
    Send("CSS.enable", base::DictValue(), base::DoNothing());
    Send("Overlay.enable", base::DictValue(), base::DoNothing());
  }

  // Chromium's own highlight draws nothing (STUDIO_SPEC 4): Ramosus draws
  // the outlines in Views. Turning picking on waits a task so it lands after
  // the Visual Inspector turns its own picking off in the same update;
  // turning it off is immediate, before the inspector turns its on.
  void SyncInspectMode() {
    const bool want = session_ && active_ && picking_;
    if (want == inspect_on_) {
      return;
    }
    inspect_on_ = want;
    if (!want) {
      SendInspectMode(false);
      return;
    }
    EnsureEnabled();
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&WhyController::SendInspectModeIfWanted,
                                  weak_factory_.GetWeakPtr()));
  }

  void SendInspectModeIfWanted() {
    if (inspect_on_ && session_ && active_ && picking_) {
      SendInspectMode(true);
    }
  }

  void SendInspectMode(bool on) {
    base::DictValue config;
    config.Set("showInfo", false);
    config.Set("showStyles", false);
    config.Set("showRulers", false);
    config.Set("showAccessibilityInfo", false);
    config.Set("showExtensionLines", false);
    Send("Overlay.setInspectMode",
         base::DictValue()
             .Set("mode", on ? "searchForNode" : "none")
             .Set("highlightConfig", std::move(config)),
         base::DoNothing());
  }

  void OnEvent(const std::string& method, const base::DictValue& params) {
    if (method == "Overlay.inspectNodeRequested") {
      if (!active_) {
        return;
      }
      if (std::optional<int> id = params.FindInt("backendNodeId")) {
        Explain(*id, /*keep_kind=*/false);
        // Picking ends with a choice, so the page is clickable again (the
        // question may be "why can't I click it?").
        picking_ = false;
        hover_.reset();
        SyncInspectMode();
        Notify();
      }
    } else if (method == "Overlay.nodeHighlightRequested") {
      if (active_ && picking_) {
        if (std::optional<int> id = params.FindInt("nodeId")) {
          Send("DOM.getBoxModel", base::DictValue().Set("nodeId", *id),
               Reply(&WhyController::OnHoverBox, *id));
          hover_node_id_ = *id;
        }
      }
    } else if (method == "Overlay.inspectModeCanceled") {
      inspect_on_ = false;
      picking_ = false;
      hover_.reset();
      Notify();
    } else if (method == "DOM.documentUpdated") {
      // A new document: the element is gone. Tries stay (the inspector
      // applies its overrides again until Studio turns off).
      ++epoch_;
      ++generation_;
      target_ = 0;
      phase_ = Phase::kIdle;
      result_.reset();
      box_.reset();
      hover_.reset();
      frame_id_.clear();
      context_id_ = 0;
      inspect_on_ = false;
      picking_ = true;
      SyncInspectMode();
      Notify();
    } else if (method == "Runtime.executionContextsCleared") {
      context_id_ = 0;
      frame_id_.clear();
    } else if (method == "CSS.styleSheetAdded") {
      const base::DictValue* header = params.FindDict("header");
      const std::string* id =
          header ? header->FindString("styleSheetId") : nullptr;
      if (id && sheets_.size() < 2000) {
        SheetInfo info;
        if (const std::string* url = header->FindString("sourceURL")) {
          info.source_url = *url;
        }
        info.start_line =
            static_cast<int>(header->FindDouble("startLine").value_or(0));
        sheets_[*id] = std::move(info);
      }
    } else if (method == "CSS.styleSheetRemoved") {
      if (const std::string* id = params.FindString("styleSheetId")) {
        sheets_.erase(*id);
      }
    }
  }

  void OnHoverBox(int epoch, int node_id, base::DictValue result) {
    if (epoch != epoch_ || node_id != hover_node_id_ || !picking_) {
      return;
    }
    hover_ = BorderBox(result);
    Notify();
  }

  static std::optional<gfx::RectF> BorderBox(const base::DictValue& result) {
    if (IsCdpError(result)) {
      return std::nullopt;
    }
    const base::ListValue* list = result.FindListByDottedPath("model.border");
    if (!list) {
      return std::nullopt;
    }
    std::vector<double> quad;
    for (const base::Value& value : *list) {
      if (std::optional<double> d = value.GetIfDouble()) {
        quad.push_back(*d);
      }
    }
    if (quad.size() != 8) {
      return std::nullopt;
    }
    return inspector::QuadBounds(quad);
  }

  // --- Explaining one element ---

  void ScheduleReexplain() {
    // After the inspector's sheet write lands: the facts changed.
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&WhyController::Reexplain, weak_factory_.GetWeakPtr(),
                       generation_),
        base::Milliseconds(350));
  }

  void Reexplain(int generation) {
    if (generation == generation_ && target_) {
      Explain(target_, /*keep_kind=*/true);
    }
  }

  void Explain(int backend_node_id, bool keep_kind) {
    if (!session_ || backend_node_id <= 0) {
      return;
    }
    EnsureEnabled();
    ++generation_;
    const bool same = backend_node_id == target_;
    target_ = backend_node_id;
    phase_ = Phase::kLoading;
    if (!same) {
      // A Try's result is shown for the element it was made on; another
      // element starts clean (its Undo stays in the Visual Inspector).
      result_.reset();
      box_.reset();
      last_try_.clear();
    }
    keep_kind_ = keep_kind && same;
    matched_.reset();
    facts_.reset();
    FetchBox();
    Push(generation_, /*retried=*/false);
    Describe(generation_, /*retried=*/false);
    Notify();
  }

  bool Current(int epoch, int generation) const {
    return epoch == epoch_ && generation == generation_;
  }

  void FetchBox() {
    if (!target_ || !session_) {
      return;
    }
    Send("DOM.getBoxModel", base::DictValue().Set("backendNodeId", target_),
         Reply(&WhyController::OnBox, target_));
  }

  void OnBox(int epoch, int target, base::DictValue result) {
    if (epoch != epoch_ || target != target_) {
      return;
    }
    std::optional<gfx::RectF> box = BorderBox(result);
    if (box != box_) {
      box_ = box;
      Notify();
    }
  }

  // CSS.getMatchedStylesForNode needs a frontend node id.
  void Push(int generation, bool retried) {
    base::ListValue ids;
    ids.Append(target_);
    Send("DOM.pushNodesByBackendIdsToFrontend",
         base::DictValue().Set("backendNodeIds", std::move(ids)),
         Reply(&WhyController::OnPushed, generation, retried));
  }

  void OnPushed(int epoch,
                int generation,
                bool retried,
                base::DictValue result) {
    if (!Current(epoch, generation)) {
      return;
    }
    const base::ListValue* ids = result.FindList("nodeIds");
    std::optional<int> id =
        ids && !ids->empty() ? ids->front().GetIfInt() : std::nullopt;
    if (IsCdpError(result) || !id || *id == 0) {
      if (!retried) {
        // "Document needs to be requested first": the Visual Inspector has
        // not asked for this document (Debug from the start).
        Send("DOM.getDocument", base::DictValue().Set("depth", 0),
             Reply(&WhyController::OnDocument, generation));
        return;
      }
      // No cascade facts; the computed ones still allow most diagnoses.
      matched_ = base::DictValue();
      MaybeFinish();
      return;
    }
    Send("CSS.getMatchedStylesForNode", base::DictValue().Set("nodeId", *id),
         Reply(&WhyController::OnMatched, generation));
  }

  void OnDocument(int epoch, int generation, base::DictValue result) {
    if (Current(epoch, generation)) {
      Push(generation, /*retried=*/true);
    }
  }

  void OnMatched(int epoch, int generation, base::DictValue result) {
    if (!Current(epoch, generation)) {
      return;
    }
    matched_ = IsCdpError(result) ? base::DictValue() : std::move(result);
    MaybeFinish();
  }

  void Describe(int generation, bool retried) {
    EnsureWorld(base::BindOnce(&WhyController::DescribeInWorld,
                               weak_factory_.GetWeakPtr(), epoch_, generation,
                               retried));
  }

  void DescribeInWorld(int epoch, int generation, bool retried, int context) {
    if (!Current(epoch, generation)) {
      return;
    }
    if (!context) {
      Fail();
      return;
    }
    Send("DOM.resolveNode",
         base::DictValue()
             .Set("backendNodeId", target_)
             .Set("executionContextId", context)
             .Set("objectGroup", kObjectGroup),
         Reply(&WhyController::OnResolved, generation, retried));
  }

  void OnResolved(int epoch,
                  int generation,
                  bool retried,
                  base::DictValue result) {
    if (!Current(epoch, generation)) {
      return;
    }
    const std::string* object_id =
        result.FindStringByDottedPath("object.objectId");
    if (!object_id) {
      if (!retried) {
        // The isolated world went away with its document; make a new one.
        context_id_ = 0;
        frame_id_.clear();
        Describe(generation, /*retried=*/true);
      } else {
        Fail();
      }
      return;
    }
    Send("Runtime.callFunctionOn",
         base::DictValue()
             .Set("functionDeclaration", kFacts)
             .Set("objectId", *object_id)
             .Set("returnByValue", true)
             .Set("silent", true),
         Reply(&WhyController::OnFacts, generation));
  }

  void OnFacts(int epoch, int generation, base::DictValue result) {
    Send("Runtime.releaseObjectGroup",
         base::DictValue().Set("objectGroup", kObjectGroup),
         base::DoNothing());
    if (!Current(epoch, generation)) {
      return;
    }
    base::DictValue* value = result.FindDictByDottedPath("result.value");
    if (!value || result.FindDict("exceptionDetails")) {
      Fail();
      return;
    }
    facts_ = std::move(*value);
    MaybeFinish();
  }

  void Fail() {
    phase_ = result_ ? Phase::kReady : Phase::kFailed;
    Notify();
  }

  // --- Frame and isolated world (as the Visual Inspector) ---

  void EnsureWorld(base::OnceCallback<void(int)> done) {
    if (context_id_) {
      std::move(done).Run(context_id_);
      return;
    }
    if (!frame_id_.empty()) {
      CreateWorld(epoch_, std::move(done));
      return;
    }
    Send("Page.getFrameTree", base::DictValue(),
         Reply(&WhyController::OnFrameTree, std::move(done)));
  }

  void OnFrameTree(int epoch,
                   base::OnceCallback<void(int)> done,
                   base::DictValue result) {
    if (epoch != epoch_) {
      return;
    }
    if (const std::string* id =
            result.FindStringByDottedPath("frameTree.frame.id")) {
      frame_id_ = *id;
    }
    if (frame_id_.empty()) {
      std::move(done).Run(0);
      return;
    }
    CreateWorld(epoch, std::move(done));
  }

  void CreateWorld(int epoch, base::OnceCallback<void(int)> done) {
    if (epoch != epoch_) {
      return;
    }
    Send("Page.createIsolatedWorld",
         base::DictValue()
             .Set("frameId", frame_id_)
             .Set("worldName", kWorldName)
             .Set("grantUniveralAccess", false),
         Reply(&WhyController::OnWorld, std::move(done)));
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

  // --- Building the facts ---

  std::string SheetLabel(const std::string* sheet_id, int* start_line) const {
    *start_line = 0;
    if (!sheet_id) {
      return std::string();
    }
    auto sheet = sheets_.find(*sheet_id);
    if (sheet == sheets_.end()) {
      return std::string();
    }
    *start_line = sheet->second.start_line;
    return sheet->second.source_url.empty()
               ? std::string("inline <style>")
               : ShortSourcePath(sheet->second.source_url);
  }

  void AppendStyle(const base::DictValue* style,
                   const std::string& selector,
                   why::Specificity specificity,
                   bool inline_style,
                   bool user_agent,
                   const std::string& source,
                   int sheet_start_line,
                   std::vector<why::MatchedDeclaration>& out) const {
    const base::ListValue* properties =
        style ? style->FindList("cssProperties") : nullptr;
    if (!properties) {
      return;
    }
    const std::optional<int> style_line =
        style->FindIntByDottedPath("range.startLine");
    for (const base::Value& item : *properties) {
      if (out.size() >= kMaxDeclarations) {
        return;
      }
      const base::DictValue* property = item.GetIfDict();
      const std::string* name = property ? property->FindString("name")
                                         : nullptr;
      const std::string* value = property ? property->FindString("value")
                                          : nullptr;
      if (!name || !value || value->empty() ||
          property->FindBool("disabled").value_or(false)) {
        continue;
      }
      why::MatchedDeclaration declaration;
      declaration.property = base::ToLowerASCII(*name);
      declaration.value = *value;
      declaration.selector = selector;
      declaration.specificity = specificity;
      declaration.important = property->FindBool("important").value_or(false);
      declaration.inline_style = inline_style;
      declaration.user_agent = user_agent;
      declaration.source_url = source;
      if (!source.empty()) {
        std::optional<int> line =
            property->FindIntByDottedPath("range.startLine");
        if (!line) {
          line = style_line;
        }
        if (line) {
          declaration.line = sheet_start_line + *line + 1;
        }
      }
      out.push_back(std::move(declaration));
    }
  }

  // matchedCSSRules (cascade order) and the inline style, as declarations.
  void AppendMatches(const base::ListValue* matches,
                     const base::DictValue* inline_style,
                     std::vector<why::MatchedDeclaration>& out) const {
    if (matches) {
      for (const base::Value& item : *matches) {
        const base::DictValue* match = item.GetIfDict();
        const base::DictValue* rule = match ? match->FindDict("rule") : nullptr;
        if (!rule) {
          continue;
        }
        const std::string* origin = rule->FindString("origin");
        const bool user_agent = origin && *origin == "user-agent";
        const std::string* text =
            rule->FindStringByDottedPath("selectorList.text");
        if (!text) {
          continue;
        }
        std::string selector = FirstLine(*text);
        if (selector.size() > 200) {
          selector = selector.substr(0, 199) + "…";
        }
        why::Specificity specificity;
        const base::ListValue* selectors =
            rule->FindListByDottedPath("selectorList.selectors");
        const base::ListValue* matching = match->FindList("matchingSelectors");
        if (selectors && matching) {
          for (const base::Value& index : *matching) {
            std::optional<int> i = index.GetIfInt();
            if (!i || *i < 0 || static_cast<size_t>(*i) >= selectors->size()) {
              continue;
            }
            const base::DictValue* one = (*selectors)[*i].GetIfDict();
            const base::DictValue* spec =
                one ? one->FindDict("specificity") : nullptr;
            if (!spec) {
              continue;
            }
            why::Specificity candidate{spec->FindInt("a").value_or(0),
                                       spec->FindInt("b").value_or(0),
                                       spec->FindInt("c").value_or(0)};
            specificity = std::max(specificity, candidate);
          }
        }
        int start_line = 0;
        std::string source;
        if (origin && *origin == "inspector") {
          // A via-inspector sheet: Studio's overrides (or DevTools' edits).
          source = "temporary override";
        } else if (!user_agent) {
          source = SheetLabel(rule->FindString("styleSheetId"), &start_line);
        }
        AppendStyle(rule->FindDict("style"), selector, specificity,
                    /*inline_style=*/false, user_agent, source, start_line,
                    out);
      }
    }
    if (inline_style) {
      AppendStyle(inline_style, "element.style", why::Specificity{1, 0, 0},
                  /*inline_style=*/true, /*user_agent=*/false, std::string(), 0,
                  out);
    }
  }

  void MaybeFinish() {
    if (!matched_ || !facts_) {
      return;
    }
    const base::DictValue& facts = *facts_;
    WhyResult result;
    why::NodeFacts node;
    FillElement(facts, node);
    AppendMatches(matched_->FindList("matchedCSSRules"),
                  matched_->FindDict("inlineStyle"), node.declarations);
    result.computed[node.selector] = ComputedMap(facts);

    const base::DictValue* style = facts.FindDict("style");
    node.width = facts.FindDouble("width").value_or(0);
    node.height = facts.FindDouble("height").value_or(0);
    node.scroll_width = facts.FindDouble("scrollWidth").value_or(0);
    node.client_width = facts.FindDouble("clientWidth").value_or(0);
    if (std::optional<double> w = facts.FindDouble("parentContentWidth")) {
      node.parent_content_width = *w;
    }
    if (const base::DictValue* gaps = facts.FindDict("gaps")) {
      why::Gaps g;
      g.left = gaps->FindDouble("left").value_or(0);
      g.right = gaps->FindDouble("right").value_or(0);
      g.top = gaps->FindDouble("top").value_or(0);
      g.bottom = gaps->FindDouble("bottom").value_or(0);
      node.gaps = g;
    }
    node.overflow_x = StyleValue(style, "overflow-x", node.overflow_x);
    node.overflow_y = StyleValue(style, "overflow-y", node.overflow_y);
    node.white_space = StyleValue(style, "white-space", node.white_space);
    node.box_sizing = StyleValue(style, "box-sizing", node.box_sizing);
    node.min_width = StyleValue(style, "min-width", node.min_width);
    node.flex_shrink = StyleNumber(style, "flex-shrink", 1);
    node.align_self = StyleValue(style, "align-self", node.align_self);
    node.justify_self = StyleValue(style, "justify-self", node.justify_self);
    node.disabled = facts.FindBool("disabled").value_or(false);
    if (const why::MatchedDeclaration* width =
            why::internal::Winning(node, "width")) {
      node.specified_width = width->value;
    }
    node.margin_left = SpecifiedMargin(node, "left");
    node.margin_right = SpecifiedMargin(node, "right");
    node.margin_top = SpecifiedMargin(node, "top");
    node.margin_bottom = SpecifiedMargin(node, "bottom");

    // Ancestors, nearest first, with their own matched rules from the
    // "inherited" chain (same order: parent first).
    const base::ListValue* inherited = matched_->FindList("inherited");
    if (const base::ListValue* ancestors = facts.FindList("ancestors")) {
      for (size_t i = 0; i < ancestors->size() && i < kMaxAncestors; ++i) {
        const base::DictValue* info = (*ancestors)[i].GetIfDict();
        if (!info) {
          break;
        }
        why::AncestorFacts ancestor;
        FillElement(*info, ancestor);
        if (inherited && i < inherited->size()) {
          if (const base::DictValue* entry = (*inherited)[i].GetIfDict()) {
            AppendMatches(entry->FindList("matchedCSSRules"),
                          entry->FindDict("inlineStyle"),
                          ancestor.declarations);
          }
        }
        if (!ancestor.selector.empty()) {
          result.computed[ancestor.selector] = ComputedMap(*info);
        }
        if (i == 0) {
          const base::DictValue* parent_style = info->FindDict("style");
          node.parent_flex_direction = StyleValue(
              parent_style, "flex-direction", node.parent_flex_direction);
          node.parent_justify_content = StyleValue(
              parent_style, "justify-content", node.parent_justify_content);
          node.parent_align_items = StyleValue(parent_style, "align-items",
                                               node.parent_align_items);
          node.parent_justify_items = StyleValue(
              parent_style, "justify-items", node.parent_justify_items);
          node.parent_text_align =
              StyleValue(parent_style, "text-align", node.parent_text_align);
        }
        node.ancestors.push_back(std::move(ancestor));
      }
    }
    // Each element's parent display, from the next one up.
    if (!node.ancestors.empty()) {
      node.parent_display = node.ancestors.front().display;
      for (size_t i = 0; i + 1 < node.ancestors.size(); ++i) {
        node.ancestors[i].parent_display = node.ancestors[i + 1].display;
      }
    }
    node.is_flex_item = why::internal::IsFlex(node.parent_display) &&
                        !why::internal::Is(node.position, "absolute") &&
                        !why::internal::Is(node.position, "fixed");

    if (const base::DictValue* hit = facts.FindDict("hit")) {
      why::HitFacts hit_facts;
      if (const std::string* selector = hit->FindString("selector");
          selector && inspector::IsSafeSelector(*selector)) {
        hit_facts.selector = *selector;
        result.selectors.insert(*selector);
      }
      hit_facts.is_self_or_descendant = hit->FindBool("self").value_or(false);
      if (const std::string* pe = hit->FindString("pointerEvents")) {
        hit_facts.pointer_events = *pe;
      }
      if (const std::string* opacity = hit->FindString("opacity")) {
        double number = 1;
        if (base::StringToDouble(*opacity, &number)) {
          hit_facts.opacity = number;
        }
      }
      if (const std::string* background = hit->FindString("background")) {
        hit_facts.background_color = *background;
      }
      node.topmost_at_center = std::move(hit_facts);
    }

    // What a Try may target.
    auto add_selectors = [&](const why::ElementFacts& element) {
      if (!element.selector.empty()) {
        result.selectors.insert(element.selector);
      }
      for (const why::MatchedDeclaration& d : element.declarations) {
        if (!d.user_agent && !d.inline_style &&
            inspector::IsSafeSelector(d.selector)) {
          result.selectors.insert(d.selector);
        }
      }
    };
    add_selectors(node);
    for (const why::AncestorFacts& ancestor : node.ancestors) {
      add_selectors(ancestor);
    }

    result.title = node.selector.empty() ? node.tag : node.selector;
    for (size_t i = 0; i < kKinds.size(); ++i) {
      result.by_kind[i] = why::Diagnose(kKinds[i], node);
    }
    if (!keep_kind_) {
      // The first question with an answer; centering always has an opinion
      // about a box that is not centered, so it is only chosen by the user.
      kind_index_ = 0;
      for (why::Kind kind :
           {why::Kind::kOverflow, why::Kind::kNotClickable, why::Kind::kZIndex,
            why::Kind::kCssNotApplying}) {
        const size_t index = static_cast<size_t>(
            std::find(kKinds.begin(), kKinds.end(), kind) - kKinds.begin());
        if (!result.by_kind[index].empty()) {
          kind_index_ = index;
          break;
        }
      }
    }
    result_ = std::move(result);
    phase_ = Phase::kReady;
    matched_.reset();
    facts_.reset();
    Notify();
  }

  base::WeakPtr<StudioSession> session_;
  base::CallbackListSubscription event_subscription_;
  base::CallbackListSubscription shutdown_subscription_;
  base::RepeatingClosureList changed_callbacks_;

  bool active_ = false;
  bool enabled_ = false;
  bool picking_ = true;
  bool inspect_on_ = false;
  base::RepeatingTimer refresh_timer_;

  // Bumped for every new document or session: answers to older commands
  // are dropped. `generation_` is bumped for every explanation.
  int epoch_ = 0;
  int generation_ = 0;
  int target_ = 0;
  int pending_ = 0;
  int hover_node_id_ = 0;
  Phase phase_ = Phase::kIdle;
  bool keep_kind_ = false;
  size_t kind_index_ = 0;
  std::optional<base::DictValue> matched_;
  std::optional<base::DictValue> facts_;
  std::optional<WhyResult> result_;
  std::optional<gfx::RectF> box_;
  std::optional<gfx::RectF> hover_;
  std::string last_try_;

  std::string frame_id_;
  int context_id_ = 0;
  std::map<std::string, SheetInfo> sheets_;

  base::WeakPtrFactory<WhyController> weak_factory_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(WhyController);

// --- Views ----------------------------------------------------------------------

// Dense like the Properties popover: a working surface next to the page
// (SPACING.md rule 6). Values from the one scale.
constexpr int kPanelWidth = 320;
constexpr int kErrorsWidth = 360;
// Room for PaintPopover's shadow around the panel.
constexpr auto kShadowInsets = gfx::Insets::TLBR(8, 16, 24, 16);
// Panel edge → its content.
constexpr int kPanelPadding = 12;
constexpr int kControlHeight = 24;
constexpr int kIconSize = 14;
// Header → the question chips; chips side by side.
constexpr int kHeaderGap = 8;
constexpr int kChipGap = 4;
constexpr int kChipPadding = 8;
// Lines of one diagnosis sit close; diagnoses are 3x apart (rule 1).
constexpr int kLineGap = 4;
constexpr int kItemGap = 12;
// A label → the button beside it.
constexpr int kButtonGap = 8;
// Panel ↔ the element it explains.
constexpr int kAnchorGap = 12;

enum class Tone { kNormal, kMuted, kAccent, kWarning };

// A label whose colour follows the theme.
class WhyLabel : public views::Label {
  METADATA_HEADER(WhyLabel, views::Label)

 public:
  WhyLabel(const std::u16string& text,
           const gfx::FontList& font,
           Tone tone,
           size_t max_lines)
      : views::Label(text), tone_(tone) {
    SetFontList(font);
    SetMultiLine(max_lines != 1);
    if (max_lines > 1) {
      SetMaxLines(max_lines);
    }
    SetAllowCharacterBreak(true);
    SetHorizontalAlignment(gfx::ALIGN_LEFT);
    SetElideBehavior(gfx::ELIDE_TAIL);
    SetAutoColorReadabilityEnabled(false);
    SetSubpixelRenderingEnabled(false);
  }

  void OnThemeChanged() override {
    views::Label::OnThemeChanged();
    switch (tone_) {
      case Tone::kNormal:
        SetEnabledColor(Foreground(this));
        break;
      case Tone::kMuted:
        SetEnabledColor(Muted(this));
        break;
      case Tone::kAccent:
        SetEnabledColor(Primary(this));
        break;
      case Tone::kWarning:
        SetEnabledColor(SkColorSetRGB(0xE8, 0xA3, 0x3D));
        break;
    }
  }

 private:
  Tone tone_;
};

BEGIN_METADATA(WhyLabel)
END_METADATA

// A small text button: "Try", "Undo", "Open DevTools".
class PillButton : public views::Button {
  METADATA_HEADER(PillButton, views::Button)

 public:
  PillButton(PressedCallback callback, std::u16string label, bool primary)
      : views::Button(std::move(callback)),
        label_(std::move(label)),
        primary_(primary) {
    GetViewAccessibility().SetName(label_);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(), static_cast<int>(kRadiusControl));
  }

  int PreferredWidth() const {
    return gfx::GetStringWidth(label_, Font()) + 2 * kChipPadding + 4;
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    const bool hot = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (primary_) {
      flags.setColor(SkColorSetA(Primary(this), hot ? 0xFF : 0xE6));
    } else {
      flags.setColor(Foreground(this, hot ? 0x24 : 0x14));
    }
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kRadiusControl, flags);
    canvas->DrawStringRectWithFlags(
        label_, Font(), primary_ ? SK_ColorWHITE : Foreground(this, 0xE6),
        GetLocalBounds(),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  static gfx::FontList Font() {
    return UiCaptionFont(gfx::Font::Weight::MEDIUM);
  }

  std::u16string label_;
  bool primary_;
};

BEGIN_METADATA(PillButton)
END_METADATA

// One of the five questions, with its number of answers.
class ChipButton : public views::Button {
  METADATA_HEADER(ChipButton, views::Button)

 public:
  ChipButton(PressedCallback callback, std::u16string label)
      : views::Button(std::move(callback)), label_(std::move(label)) {
    GetViewAccessibility().SetRole(ax::mojom::Role::kRadioButton);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(), static_cast<int>(kRadiusControl));
    SetChip(false, 0, u"");
  }

  void SetChip(bool selected, size_t count, const std::u16string& question) {
    selected_ = selected;
    count_ = count;
    text_ = count ? label_ + u" " + base::NumberToString16(count) : label_;
    GetViewAccessibility().SetName(text_);
    GetViewAccessibility().SetDescription(question);
    GetViewAccessibility().SetCheckedState(selected
                                               ? ax::mojom::CheckedState::kTrue
                                               : ax::mojom::CheckedState::kFalse);
    SetTooltipText(question);
    SchedulePaint();
  }

  int PreferredWidth() const {
    return gfx::GetStringWidth(text_, Font()) + 2 * kChipPadding;
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    const bool hot = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (selected_) {
      flags.setColor(SkColorSetA(Primary(this), 0x33));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kRadiusControl,
                            flags);
    } else if (hot) {
      flags.setColor(Foreground(this, 0x14));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kRadiusControl,
                            flags);
    }
    const SkColor color = selected_   ? Primary(this)
                          : count_ > 0 ? Foreground(this, 0xE6)
                                       : Foreground(this, 0x80);
    canvas->DrawStringRectWithFlags(
        text_, Font(), color, GetLocalBounds(),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  static gfx::FontList Font() {
    return UiCaptionFont(gfx::Font::Weight::MEDIUM);
  }

  std::u16string label_;
  std::u16string text_;
  bool selected_ = false;
  size_t count_ = 0;
};

BEGIN_METADATA(ChipButton)
END_METADATA

// A small icon button in a panel header.
class HeaderButton : public views::Button {
  METADATA_HEADER(HeaderButton, views::Button)

 public:
  HeaderButton(PressedCallback callback,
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
    } else if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      flags.setColor(Foreground(this, 0x14));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kRadiusControl,
                            flags);
    }
    gfx::ScopedCanvas scoped(canvas);
    canvas->Translate(gfx::Vector2d((width() - kIconSize) / 2,
                                    (height() - kIconSize) / 2));
    gfx::PaintVectorIcon(canvas, LucideIcon(icon_), kIconSize,
                         toggled_ ? Primary(this) : Foreground(this, 0xCC));
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  std::string icon_;
  bool toggled_ = false;
};

BEGIN_METADATA(HeaderButton)
END_METADATA

// One row of a panel's body: a label, and a button beside it.
struct Row {
  raw_ptr<views::View> label = nullptr;
  raw_ptr<PillButton> button = nullptr;
  int gap_before = 0;
};

// What the Why panel shows; compared to skip needless rebuilds.
struct PanelContent {
  enum class Body { kHint, kLoading, kFailed, kResults };
  struct Item {
    bool candidate = false;
    std::string observation;
    std::vector<std::string> contributing;
    std::string try_this;
    bool can_try = false;
    bool operator==(const Item&) const = default;
  };

  Body body = Body::kHint;
  std::string title;
  bool picking = false;
  size_t kind_index = 0;
  std::array<size_t, kKinds.size()> counts = {};
  std::vector<Item> items;
  size_t more = 0;
  std::string last_try;
  bool operator==(const PanelContent&) const = default;
};

// The Why panel: header (element, pick, close), the five questions, and
// the selected question's diagnoses as observation → rule & source → try.
class WhyPanel : public views::View {
  METADATA_HEADER(WhyPanel, views::View)

 public:
  struct Delegate {
    base::RepeatingCallback<void(size_t)> select_kind;
    base::RepeatingCallback<void(size_t)> try_item;
    base::RepeatingClosure undo_try;
    base::RepeatingClosure toggle_picking;
    base::RepeatingClosure close;
    base::RepeatingClosure open_devtools;
  };

  explicit WhyPanel(Delegate delegate) : delegate_(std::move(delegate)) {
    GetViewAccessibility().SetRole(ax::mojom::Role::kDialog);
    GetViewAccessibility().SetName(u"Why Inspector");
    title_ = AddChildView(std::make_unique<WhyLabel>(
        u"", UiMonospaceFont().DeriveWithSizeDelta(-1), Tone::kNormal, 1));
    pick_ = AddChildView(std::make_unique<HeaderButton>(
        delegate_.toggle_picking, "scan", u"Pick an element on the page"));
    close_ = AddChildView(
        std::make_unique<HeaderButton>(delegate_.close, "x", u"Close"));
    for (size_t i = 0; i < kKinds.size(); ++i) {
      chips_.push_back(AddChildView(std::make_unique<ChipButton>(
          base::BindRepeating(delegate_.select_kind, i),
          KindLabel(kKinds[i]))));
    }
    content_.body = PanelContent::Body::kLoading;  // Forces the first build.
  }

  void SetContent(const PanelContent& content) {
    if (content == content_) {
      return;
    }
    content_ = content;
    title_->SetText(base::UTF8ToUTF16(content_.title));
    pick_->SetToggled(content_.picking);
    const bool show_chips = content_.body == PanelContent::Body::kResults;
    for (size_t i = 0; i < chips_.size(); ++i) {
      chips_[i]->SetVisible(show_chips);
      chips_[i]->SetChip(i == content_.kind_index, content_.counts[i],
                          KindQuestion(kKinds[i]));
    }
    RebuildBody();
    InvalidateLayout();
    SchedulePaint();
  }

  // The whole overlay size, shadow included.
  gfx::Size PreferredOverlaySize() {
    return gfx::Size(kPanelWidth + kShadowInsets.width(),
                     DoLayout(/*apply=*/false) + kShadowInsets.height());
  }

  gfx::Rect Panel() const {
    gfx::Rect panel = GetLocalBounds();
    panel.Inset(kShadowInsets);
    return panel;
  }

  // views::View:
  void Layout(PassKey) override { DoLayout(/*apply=*/true); }

  void OnPaintBackground(gfx::Canvas* canvas) override {
    PaintPopover(this, canvas, Panel());
  }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    SchedulePaint();
  }

 private:
  void AddRow(std::unique_ptr<views::View> label,
              std::unique_ptr<PillButton> button,
              int gap_before) {
    Row row;
    row.label = AddChildView(std::move(label));
    if (button) {
      row.button = AddChildView(std::move(button));
    }
    row.gap_before = gap_before;
    rows_.push_back(row);
  }

  void AddText(const std::u16string& text,
               const gfx::FontList& font,
               Tone tone,
               size_t max_lines,
               int gap_before,
               std::unique_ptr<PillButton> button = nullptr) {
    AddRow(std::make_unique<WhyLabel>(text, font, tone, max_lines),
           std::move(button), gap_before);
  }

  std::unique_ptr<PillButton> DevToolsButton() {
    return std::make_unique<PillButton>(delegate_.open_devtools,
                                        u"Open DevTools", false);
  }

  void RebuildBody() {
    for (Row& row : rows_) {
      if (row.button) {
        RemoveChildViewT(row.button.get());
      }
      RemoveChildViewT(row.label.get());
    }
    rows_.clear();

    const gfx::FontList body = UiFont();
    const gfx::FontList caption = UiCaptionFont();
    const gfx::FontList mono = UiMonospaceFont().DeriveWithSizeDelta(-2);
    switch (content_.body) {
      case PanelContent::Body::kHint:
        AddText(u"Click an element to ask why it looks the way it does.",
                body, Tone::kMuted, 3, 0);
        break;
      case PanelContent::Body::kLoading:
        AddText(u"Reading the element…", body, Tone::kMuted, 1, 0);
        break;
      case PanelContent::Body::kFailed:
        AddText(u"Couldn't read this element — open DevTools for details",
                body, Tone::kNormal, 3, 0, DevToolsButton());
        break;
      case PanelContent::Body::kResults: {
        if (content_.items.empty()) {
          AddText(u"No rule matched — open DevTools for details", body,
                  Tone::kNormal, 3, 0, DevToolsButton());
          break;
        }
        for (size_t i = 0; i < content_.items.size(); ++i) {
          const PanelContent::Item& item = content_.items[i];
          int gap = i == 0 ? 0 : kItemGap;
          if (item.candidate) {
            // The spec: say "candidate" when the cause is not proven.
            AddText(u"Possible cause",
                    UiCaptionFont(gfx::Font::Weight::MEDIUM), Tone::kWarning,
                    1, gap);
            gap = kLineGap;
          }
          AddText(base::UTF8ToUTF16(item.observation), body, Tone::kNormal, 4,
                  gap);
          if (!item.contributing.empty()) {
            AddText(base::UTF8ToUTF16(
                        base::JoinString(item.contributing, "\n")),
                    caption, Tone::kMuted, 3, kLineGap);
          }
          if (!item.try_this.empty()) {
            std::unique_ptr<PillButton> button;
            if (item.can_try) {
              button = std::make_unique<PillButton>(
                  base::BindRepeating(delegate_.try_item, i), u"Try", true);
            }
            AddText(base::UTF8ToUTF16("Try  " + item.try_this), mono,
                    Tone::kAccent, 3, kLineGap, std::move(button));
          }
        }
        if (content_.more) {
          AddText(base::UTF8ToUTF16(base::StringPrintf(
                      "+%zu more", content_.more)),
                  caption, Tone::kMuted, 1, kItemGap);
        }
        break;
      }
    }
    if (!content_.last_try.empty()) {
      AddText(base::UTF8ToUTF16("Applied  " + content_.last_try), mono,
              Tone::kMuted, 2, kItemGap,
              std::make_unique<PillButton>(delegate_.undo_try, u"Undo",
                                           false));
    }
    AddText(u"Rule-based · Try is temporary, nothing is written to your files",
            caption, Tone::kMuted, 2, kItemGap);
  }

  // Lays out (or only measures) the panel; returns its height.
  int DoLayout(bool apply) {
    const int left = kShadowInsets.left() + kPanelPadding;
    const int width = kPanelWidth - 2 * kPanelPadding;
    int y = kShadowInsets.top() + kPanelPadding;
    if (apply) {
      int x = left + width + 4;
      for (HeaderButton* button : {close_.get(), pick_.get()}) {
        x -= kControlHeight;
        button->SetBounds(x, y, kControlHeight, kControlHeight);
      }
      title_->SetBounds(left, y, x - kButtonGap - left, kControlHeight);
    }
    y += kControlHeight;
    if (content_.body == PanelContent::Body::kResults) {
      y += kHeaderGap;
      int x = left;
      for (ChipButton* chip : chips_) {
        const int w = chip->PreferredWidth();
        if (x > left && x + w > left + width) {
          x = left;
          y += kControlHeight + kChipGap;
        }
        if (apply) {
          chip->SetBounds(x, y, w, kControlHeight);
        }
        x += w + kChipGap;
      }
      y += kControlHeight;
    }
    y += kItemGap;
    for (const Row& row : rows_) {
      y += row.gap_before;
      const int button_width = row.button ? row.button->PreferredWidth() : 0;
      const int label_width =
          width - (row.button ? button_width + kButtonGap : 0);
      const int label_height = row.label->GetHeightForWidth(label_width);
      const int height =
          std::max(label_height, row.button ? kControlHeight : 0);
      if (apply) {
        row.label->SetBounds(left, y, label_width, label_height);
        if (row.button) {
          row.button->SetBounds(left + width - button_width, y, button_width,
                                kControlHeight);
        }
      }
      y += height;
    }
    return y + kPanelPadding - kShadowInsets.top();
  }

  Delegate delegate_;
  PanelContent content_;
  raw_ptr<WhyLabel> title_ = nullptr;
  raw_ptr<HeaderButton> pick_ = nullptr;
  raw_ptr<HeaderButton> close_ = nullptr;
  std::vector<raw_ptr<ChipButton>> chips_;
  std::vector<Row> rows_;
};

BEGIN_METADATA(WhyPanel)
END_METADATA

// Fills the page view: outlines the explained and the hovered element and
// hosts the panel. Only the panel takes the pointer; the page gets the rest.
class WhyView : public views::View, public views::ViewTargeterDelegate {
  METADATA_HEADER(WhyView, views::View)

 public:
  struct State {
    float zoom = 1;
    int top_inset = 0;
    std::optional<gfx::RectF> box;
    std::optional<gfx::RectF> hover;
  };

  explicit WhyView(WhyPanel::Delegate delegate) {
    SetEventTargeter(std::make_unique<views::ViewTargeter>(this));
    panel_ = AddChildView(std::make_unique<WhyPanel>(std::move(delegate)));
  }
  ~WhyView() override {
    if (parent()) {
      parent()->SetEventTargeter(nullptr);
    }
  }

  WhyPanel* panel() { return panel_; }

  void SetState(State state, const gfx::Rect& panel_bounds) {
    state_ = std::move(state);
    panel_->SetBoundsRect(panel_bounds);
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

  void OnPaint(gfx::Canvas* canvas) override {
    gfx::ScopedCanvas scoped(canvas);
    // Never over the Studio toolbar.
    canvas->ClipRect(gfx::Rect(0, state_.top_inset, width(),
                               std::max(0, height() - state_.top_inset)));
    const SkColor primary = Primary(this);
    auto to_view = [&](const gfx::RectF& css) {
      return gfx::RectF(css.x() * state_.zoom, css.y() * state_.zoom,
                        css.width() * state_.zoom, css.height() * state_.zoom);
    };
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (state_.hover) {
      gfx::RectF hover = to_view(*state_.hover);
      flags.setStyle(cc::PaintFlags::kFill_Style);
      flags.setColor(SkColorSetA(primary, 0x14));
      canvas->DrawRect(hover, flags);
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(1);
      flags.setColor(SkColorSetA(primary, 0x99));
      hover.Inset(0.5f);
      canvas->DrawRect(hover, flags);
    }
    if (state_.box) {
      gfx::RectF box = to_view(*state_.box);
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(2);
      flags.setColor(primary);
      box.Inset(1);
      canvas->DrawRect(box, flags);
    }
  }

  // views::ViewTargeterDelegate:
  bool DoesIntersectRect(const views::View* target,
                         const gfx::Rect& rect) const override {
    if (!panel_->GetVisible()) {
      return false;
    }
    gfx::Rect inner = panel_->Panel();
    inner.Offset(panel_->bounds().OffsetFromOrigin());
    return inner.Intersects(rect);
  }

 private:
  State state_;
  raw_ptr<WhyPanel> panel_ = nullptr;
};

BEGIN_METADATA(WhyView)
END_METADATA

// The toolbar's error list: the tab's recent console errors, newest first.
class ErrorsPanel : public views::View, public views::ViewTargeterDelegate {
  METADATA_HEADER(ErrorsPanel, views::View)

 public:
  ErrorsPanel(base::RepeatingClosure close,
              base::RepeatingClosure open_devtools) {
    SetEventTargeter(std::make_unique<views::ViewTargeter>(this));
    GetViewAccessibility().SetRole(ax::mojom::Role::kDialog);
    GetViewAccessibility().SetName(u"Console errors");
    title_ = AddChildView(std::make_unique<WhyLabel>(
        u"Console errors", UiFont(gfx::Font::Weight::MEDIUM), Tone::kNormal,
        1));
    devtools_ = AddChildView(std::make_unique<PillButton>(
        std::move(open_devtools), u"Open DevTools", false));
    close_ = AddChildView(
        std::make_unique<HeaderButton>(std::move(close), "x", u"Close"));
  }
  ~ErrorsPanel() override {
    if (parent()) {
      parent()->SetEventTargeter(nullptr);
    }
  }

  void SetErrors(const std::vector<ConsoleError>& errors) {
    for (auto& view : rows_) {
      RemoveChildViewT(view.get());
    }
    rows_.clear();
    constexpr size_t kShown = 8;
    if (errors.empty()) {
      rows_.push_back(AddChildView(std::make_unique<WhyLabel>(
          u"No errors since Studio started watching this tab", UiFont(),
          Tone::kMuted, 2)));
    }
    size_t shown = 0;
    for (auto it = errors.rbegin(); it != errors.rend() && shown < kShown;
         ++it, ++shown) {
      rows_.push_back(AddChildView(std::make_unique<WhyLabel>(
          base::UTF8ToUTF16(it->text), UiCaptionFont(), Tone::kNormal, 2)));
      rows_.push_back(AddChildView(std::make_unique<WhyLabel>(
          base::UTF8ToUTF16(it->location.empty() ? std::string("(no source)")
                                                 : it->location),
          UiMonospaceFont().DeriveWithSizeDelta(-2), Tone::kMuted, 1)));
    }
    if (errors.size() > kShown) {
      rows_.push_back(AddChildView(std::make_unique<WhyLabel>(
          base::UTF8ToUTF16(base::StringPrintf("%zu earlier not shown",
                                               errors.size() - kShown)),
          UiCaptionFont(), Tone::kMuted, 1)));
    }
    InvalidateLayout();
    SchedulePaint();
  }

  gfx::Size PreferredOverlaySize() {
    return gfx::Size(kErrorsWidth + kShadowInsets.width(),
                     DoLayout(false) + kShadowInsets.height());
  }

  // views::View:
  void AddedToWidget() override {
    if (parent()) {
      parent()->SetEventTargeter(std::make_unique<views::ViewTargeter>(this));
    }
  }
  void Layout(PassKey) override { DoLayout(true); }
  void OnPaintBackground(gfx::Canvas* canvas) override {
    gfx::Rect panel = GetLocalBounds();
    panel.Inset(kShadowInsets);
    PaintPopover(this, canvas, panel);
  }

  // views::ViewTargeterDelegate:
  bool DoesIntersectRect(const views::View* target,
                         const gfx::Rect& rect) const override {
    gfx::Rect panel = GetLocalBounds();
    panel.Inset(kShadowInsets);
    return panel.Intersects(rect);
  }

 private:
  int DoLayout(bool apply) {
    const int left = kShadowInsets.left() + kPanelPadding;
    const int width = kErrorsWidth - 2 * kPanelPadding;
    int y = kShadowInsets.top() + kPanelPadding;
    if (apply) {
      int x = left + width + 4 - kControlHeight;
      close_->SetBounds(x, y, kControlHeight, kControlHeight);
      const int dw = devtools_->PreferredWidth();
      x -= kButtonGap + dw;
      devtools_->SetBounds(x, y, dw, kControlHeight);
      title_->SetBounds(left, y, x - kButtonGap - left, kControlHeight);
    }
    y += kControlHeight + kHeaderGap;
    // Pairs of text + location hug; pairs sit 8 apart.
    for (size_t i = 0; i < rows_.size(); ++i) {
      const int h = rows_[i]->GetHeightForWidth(width);
      if (apply) {
        rows_[i]->SetBounds(left, y, width, h);
      }
      y += h + (i % 2 == 1 ? kHeaderGap : 2);
    }
    return y + kPanelPadding - kShadowInsets.top();
  }

  raw_ptr<WhyLabel> title_ = nullptr;
  raw_ptr<PillButton> devtools_ = nullptr;
  raw_ptr<HeaderButton> close_ = nullptr;
  std::vector<raw_ptr<views::View>> rows_;
};

BEGIN_METADATA(ErrorsPanel)
END_METADATA

std::string ContributionLine(const why::Contribution& c) {
  std::string line = c.selector;
  if (!c.property.empty()) {
    line += "  " + c.property + ": " + c.value;
  }
  const std::string location = c.Location();
  if (!location.empty()) {
    line += "  —  " + location;
  }
  return Truncate(std::move(line), 160);
}

}  // namespace

// --- Public functions -------------------------------------------------------------

void WatchConsoleErrors(StudioSession* session) {
  if (!session || !session->web_contents() || !StudioEnabled()) {
    return;
  }
  ConsoleLog::GetOrCreateForWebContents(session->web_contents())->Bind(session);
}

std::vector<ConsoleError> RecentConsoleErrors(content::WebContents* contents) {
  if (!contents || !StudioEnabled()) {
    return {};
  }
  ConsoleLog* log = ConsoleLog::FromWebContents(contents);
  return log ? log->Errors() : std::vector<ConsoleError>();
}

std::vector<std::string> WhyDiagnosesFor(content::WebContents* contents) {
  if (!contents || !StudioEnabled()) {
    return {};
  }
  WhyController* controller = WhyController::FromWebContents(contents);
  if (!controller || controller->phase() != WhyController::Phase::kReady ||
      !controller->result()) {
    return {};
  }
  const WhyResult& result = *controller->result();
  std::vector<std::string> out;
  for (const std::vector<why::Diagnosis>& list : result.by_kind) {
    for (const why::Diagnosis& item : list) {
      if (out.size() >= why::kMaxHandoffDiagnoses) {
        return out;
      }
      // The diagnosed element may not be the one being handed off.
      std::string line = result.title.empty() ? std::string()
                                              : "For " + result.title + ": ";
      if (item.certainty == why::Certainty::kCandidate) {
        line += "(candidate) ";
      }
      line += item.observation;
      for (size_t i = 0; i < item.contributing.size() && i < 2; ++i) {
        line += " Rule: " + ContributionLine(item.contributing[i]) + ".";
      }
      if (!item.try_this.empty()) {
        line += " Try: " + item.try_this;
      }
      out.push_back(std::move(line));
    }
  }
  return out;
}

void RequestWhy(content::WebContents* contents, int backend_node_id) {
  if (!contents || !StudioEnabled() || backend_node_id <= 0) {
    return;
  }
  WhyController* controller = WhyController::GetOrCreateForWebContents(contents);
  if (StudioSession* session = StudioSessionFor(contents)) {
    controller->Bind(session);
  }
  controller->Request(backend_node_id);
}

// --- StudioWhy ----------------------------------------------------------------------

class StudioWhy::Impl {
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
    StudioSession* live = StudioEnabled() && session && session->attached() &&
                                  session->web_contents()
                              ? session
                              : nullptr;
    WhyController* controller =
        live ? WhyController::GetOrCreateForWebContents(live->web_contents())
             : nullptr;
    if (controller) {
      // Every mode: subscribed before the inspector enables CSS.
      controller->Bind(live);
    }
    // The error list belongs to the tab it was opened for.
    if (!live || !session_ || session_.get() != live) {
      HideErrors();
    }
    session_ = live ? live->GetWeakPtr() : nullptr;
    web_view_.SetView(web_view);
    top_inset_ = top_inset;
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
      controller->SetActive(web_view && live->mode() == Mode::kDebug);
    }
    Render();
    if (errors_overlay_ && errors_overlay_->IsVisible()) {
      ShowErrors();
    }
  }

  void ToggleConsoleErrors(const gfx::Rect& anchor) {
    if (errors_overlay_ && errors_overlay_->IsVisible()) {
      HideErrors();
      return;
    }
    if (!session_) {
      return;
    }
    errors_anchor_ = anchor;
    if (!errors_overlay_) {
      errors_overlay_ = std::make_unique<Overlay>(
          browser_view_,
          std::make_unique<ErrorsPanel>(
              base::BindRepeating(&Impl::HideErrors, base::Unretained(this)),
              base::BindRepeating(&Impl::OpenDevTools,
                                  base::Unretained(this))),
          "RamosusStudioErrors", Overlay::Layer::kPageContent);
    }
    ShowErrors();
  }

 private:
  WhyView* why_view() {
    return overlay_ ? static_cast<WhyView*>(overlay_->contents()) : nullptr;
  }

  void EnsureOverlay() {
    if (overlay_) {
      return;
    }
    WhyPanel::Delegate delegate;
    delegate.select_kind =
        base::BindRepeating(&Impl::OnSelectKind, base::Unretained(this));
    delegate.try_item =
        base::BindRepeating(&Impl::OnTry, base::Unretained(this));
    delegate.undo_try =
        base::BindRepeating(&Impl::OnUndoTry, base::Unretained(this));
    delegate.toggle_picking =
        base::BindRepeating(&Impl::OnTogglePicking, base::Unretained(this));
    delegate.close = base::BindRepeating(&Impl::OnClose, base::Unretained(this));
    delegate.open_devtools =
        base::BindRepeating(&Impl::OpenDevTools, base::Unretained(this));
    overlay_ = std::make_unique<Overlay>(
        browser_view_, std::make_unique<WhyView>(std::move(delegate)),
        "RamosusStudioWhy", Overlay::Layer::kPageContent);
  }

  void Render() {
    WhyController* controller = controller_.get();
    views::View* web_view = web_view_.view();
    if (!controller || !session_ || session_->mode() != Mode::kDebug ||
        !web_view || !web_view->GetWidget() || !web_view->IsDrawn()) {
      if (overlay_) {
        overlay_->Hide();
      }
      return;
    }
    EnsureOverlay();
    WhyView* view = why_view();
    if (!view) {
      return;
    }
    WhyPanel* panel = view->panel();
    panel->SetContent(Content(*controller));

    const float zoom = static_cast<float>(blink::ZoomLevelToZoomFactor(
        content::HostZoomMap::GetZoomLevel(&controller->GetWebContents())));
    WhyView::State state;
    state.zoom = zoom > 0 ? zoom : 1;
    state.top_inset = top_inset_;
    state.box = controller->box();
    state.hover = controller->hover();

    const gfx::Rect page = views::View::ConvertRectToTarget(
        web_view, browser_view_, web_view->GetLocalBounds());
    // Next to the element: to its right, else its left, else inside the
    // page's right edge; level with it, kept on the page. Without an
    // element, top right under the toolbar.
    const gfx::Size size = panel->PreferredOverlaySize();
    const int panel_height = size.height() - kShadowInsets.height();
    int x = page.width() - kAnchorGap - kPanelWidth;
    int y = top_inset_ + kAnchorGap;
    if (state.box) {
      const gfx::RectF b(state.box->x() * state.zoom,
                         state.box->y() * state.zoom,
                         state.box->width() * state.zoom,
                         state.box->height() * state.zoom);
      const gfx::Rect anchor = gfx::ToEnclosingRect(b);
      x = anchor.right() + kAnchorGap;
      if (x + kPanelWidth > page.width() - kAnchorGap) {
        x = anchor.x() - kAnchorGap - kPanelWidth;
      }
      if (x < kAnchorGap) {
        x = page.width() - kAnchorGap - kPanelWidth;
      }
      const int top = top_inset_ + kAnchorGap;
      const int bottom = page.height() - kAnchorGap;
      y = std::clamp(anchor.y(), top, std::max(top, bottom - panel_height));
    }
    view->SetState(std::move(state),
                   gfx::Rect(x - kShadowInsets.left(), y - kShadowInsets.top(),
                             size.width(), size.height()));
    overlay_->Show(page);
  }

  static PanelContent Content(const WhyController& controller) {
    PanelContent content;
    content.picking = controller.picking();
    content.kind_index = controller.kind_index();
    content.last_try = controller.last_try();
    const std::optional<WhyResult>& result = controller.result();
    if (result) {
      content.body = PanelContent::Body::kResults;
      content.title = result->title;
      for (size_t i = 0; i < kKinds.size(); ++i) {
        content.counts[i] = result->by_kind[i].size();
      }
      const std::vector<why::Diagnosis>& list =
          result->by_kind[std::min(content.kind_index, kKinds.size() - 1)];
      for (size_t i = 0; i < list.size() && i < kMaxShownDiagnoses; ++i) {
        const why::Diagnosis& d = list[i];
        PanelContent::Item item;
        item.candidate = d.certainty == why::Certainty::kCandidate;
        item.observation = d.observation;
        for (size_t j = 0; j < d.contributing.size() && j < 3; ++j) {
          item.contributing.push_back(ContributionLine(d.contributing[j]));
        }
        item.try_this = d.try_this;
        item.can_try = controller.TryRuleFor(d).has_value();
        content.items.push_back(std::move(item));
      }
      content.more = list.size() > kMaxShownDiagnoses
                         ? list.size() - kMaxShownDiagnoses
                         : 0;
      return content;
    }
    switch (controller.phase()) {
      case WhyController::Phase::kLoading:
        content.body = PanelContent::Body::kLoading;
        content.title = "Why";
        break;
      case WhyController::Phase::kFailed:
        content.body = PanelContent::Body::kFailed;
        content.title = "Why";
        break;
      case WhyController::Phase::kIdle:
      case WhyController::Phase::kReady:
        content.body = PanelContent::Body::kHint;
        content.title = "Why";
        break;
    }
    return content;
  }

  void ShowErrors() {
    if (!errors_overlay_ || !session_ || !session_->web_contents()) {
      return;
    }
    auto* panel = static_cast<ErrorsPanel*>(errors_overlay_->contents());
    if (!panel) {
      return;
    }
    panel->SetErrors(RecentConsoleErrors(session_->web_contents()));
    const gfx::Size size = panel->PreferredOverlaySize();
    // Below the error count, kept inside the window.
    int x = errors_anchor_.x() - kShadowInsets.left();
    x = std::clamp(x, 0, std::max(0, browser_view_->width() - size.width()));
    const int y = errors_anchor_.bottom() + kChipGap - kShadowInsets.top();
    errors_overlay_->Show(gfx::Rect(x, y, size.width(), size.height()));
  }

  void HideErrors() {
    if (errors_overlay_) {
      errors_overlay_->Hide();
    }
  }

  void OnSelectKind(size_t index) {
    if (controller_) {
      controller_->SelectKind(index);
    }
  }
  void OnTry(size_t item) {
    if (controller_) {
      controller_->Try(item);
    }
  }
  void OnUndoTry() {
    if (controller_) {
      controller_->UndoTry();
    }
  }
  void OnTogglePicking() {
    if (controller_) {
      controller_->SetPicking(!controller_->picking());
    }
  }
  void OnClose() {
    if (controller_) {
      controller_->ClearTarget();
    }
  }
  // Rule-based diagnoses stop where the facts stop; DevTools has the rest.
  void OpenDevTools() {
    if (BrowserWindowInterface* browser = browser_view_->browser()) {
      chrome::ExecuteCommand(browser, IDC_DEV_TOOLS);
    }
  }

  raw_ptr<BrowserView> browser_view_;
  views::ViewTracker web_view_;
  int top_inset_ = 0;
  base::WeakPtr<StudioSession> session_;
  base::WeakPtr<WhyController> controller_;
  base::CallbackListSubscription controller_changed_;
  gfx::Rect errors_anchor_;
  // The overlays' views call back into this Impl (unretained), so they are
  // destroyed before the rest of it.
  std::unique_ptr<Overlay> overlay_;
  std::unique_ptr<Overlay> errors_overlay_;
};

StudioWhy::StudioWhy(BrowserView* browser_view)
    : impl_(std::make_unique<Impl>(browser_view)) {}

StudioWhy::~StudioWhy() = default;

void StudioWhy::Update(StudioSession* session,
                       views::WebView* web_view,
                       int top_inset) {
  impl_->Update(session, web_view, top_inset);
}

void StudioWhy::ToggleConsoleErrors(const gfx::Rect& anchor) {
  impl_->ToggleConsoleErrors(anchor);
}

}  // namespace mori::studio

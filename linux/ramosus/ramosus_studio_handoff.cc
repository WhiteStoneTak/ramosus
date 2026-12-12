// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_studio_handoff.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/base64.h"
#include "base/callback_list.h"
#include "base/containers/span.h"
#include "base/files/file.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/select_file_policy/chrome_select_file_policy.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_activities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_evidence_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_little.h"
#include "chrome/browser/ui/views/ramosus/ramosus_overlay.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio_handoff_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio_inspector.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio_why.h"
#include "chrome/browser/ui/views/ramosus/ramosus_style.h"
#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"
#include "chrome/browser/ui/views/ramosus/ramosus_typography.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/clipboard/clipboard.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/image/image.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_utils.h"
#include "ui/shell_dialogs/select_file_dialog.h"
#include "ui/shell_dialogs/selected_file_info.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/view.h"
#include "ui/views/view_targeter.h"
#include "ui/views/view_targeter_delegate.h"
#include "ui/views/view_tracker.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace mori::studio {

namespace {

// --- Limits -------------------------------------------------------------------

// Requests kept per tab; the bundle takes the most recent of them.
constexpr size_t kMaxRingRequests = 100;
// "Related" requests: those of the last minute (STUDIO_SPEC 5.3: the same
// time window as the problem being handed off).
constexpr base::TimeDelta kRelatedWindow = base::Minutes(1);
// Layout boxes per snapshot: the selection's parent and its subtree.
constexpr int kMaxBoxes = 300;
// Room around the element in its screenshot, in CSS px.
constexpr double kShotMargin = 32;
// Source candidates handed over at most.
constexpr size_t kMaxSources = 5;
// Distinct file names tried in one folder before giving up.
constexpr int kMaxNameTries = 100;
// After a reload's load event or Vite's hot update: let the page settle.
constexpr base::TimeDelta kReloadSettle = base::Milliseconds(800);
constexpr base::TimeDelta kHotUpdateSettle = base::Milliseconds(500);

// Studio's isolated world (as the Visual and Why Inspectors): page script
// can't see or change what Studio's function reads.
constexpr char kWorldName[] = "Ramosus Studio";

// Reads the selection's facts and the layout boxes of its surroundings.
// Read only: no DOM writes, no storage, no network. Runs in Studio's
// isolated world with the selector passed as an argument, never spliced
// into the source.
constexpr char kCollect[] = R"JS(function(selector, maxBoxes) {
  let el = null;
  if (selector) {
    try { el = document.querySelector(selector); } catch (e) { el = null; }
  }
  const out = {
    title: document.title || '',
    vw: window.innerWidth, vh: window.innerHeight,
    dpr: window.devicePixelRatio || 1,
    scheme: window.matchMedia('(prefers-color-scheme: dark)').matches
        ? 'dark' : 'light',
    locale: navigator.language || '',
    sx: window.scrollX, sy: window.scrollY,
    found: !!el, html: '', computed: [], parents: [], sources: [],
    rect: null, boxes: [],
  };
  const label = (n) => {
    let s = n.localName;
    if (n.id) {
      s += '#' + n.id;
    } else if (n.classList && n.classList.length) {
      s += '.' + Array.from(n.classList).slice(0, 2).join('.');
    }
    return s;
  };
  const names = ['display', 'position', 'top', 'right', 'bottom', 'left',
    'box-sizing', 'width', 'height', 'min-width', 'min-height', 'max-width',
    'max-height', 'margin', 'padding', 'gap', 'flex', 'flex-direction',
    'flex-wrap', 'justify-content', 'align-items', 'align-self',
    'grid-template-columns', 'grid-template-rows', 'font-family',
    'font-size', 'font-weight', 'line-height', 'color', 'background-color'];
  if (el) {
    out.html = el.outerHTML.slice(0, 32768);
    const cs = getComputedStyle(el);
    for (const name of names) {
      const value = cs.getPropertyValue(name);
      if (value) out.computed.push([name, value]);
    }
    for (let n = el.parentElement; n && out.parents.length < 8;
         n = n.parentElement) {
      out.parents.push(label(n));
    }
    for (let n = el; n && out.sources.length < 3; n = n.parentElement) {
      const src = n.getAttribute('data-ramosus-src');
      if (src && !out.sources.includes(src)) out.sources.push(src.slice(0, 300));
    }
    const r = el.getBoundingClientRect();
    out.rect = [r.left, r.top, r.width, r.height];
  }
  const root = el ? (el.parentElement || el)
                  : (document.body || document.documentElement);
  const px = (v) => parseFloat(v) || 0;
  const queue = root ? [[root, root.localName + (root.id ? '#' + root.id : '')]]
                     : [];
  while (queue.length && out.boxes.length < maxBoxes) {
    const [n, key] = queue.shift();
    if (n.getClientRects().length) {
      const r = n.getBoundingClientRect();
      const s = getComputedStyle(n);
      out.boxes.push({key: key,
        x: r.left + window.scrollX, y: r.top + window.scrollY,
        w: r.width, h: r.height,
        m: [px(s.marginTop), px(s.marginRight), px(s.marginBottom),
            px(s.marginLeft)],
        p: [px(s.paddingTop), px(s.paddingRight), px(s.paddingBottom),
            px(s.paddingLeft)],
        f: px(s.fontSize), c: s.color, b: s.backgroundColor});
    }
    const counts = {};
    for (const c of n.children) {
      if (queue.length > 4 * maxBoxes) break;
      const t = c.localName;
      counts[t] = (counts[t] || 0) + 1;
      queue.push([c, key + ' > ' + t + (c.id ? '#' + c.id : '[' + counts[t] + ']')]);
    }
  }
  return out;
})JS";

// --- Pure helpers ---------------------------------------------------------------

std::string StringIn(const base::DictValue& dict, std::string_view key) {
  const std::string* value = dict.FindString(key);
  return value ? *value : std::string();
}

double NumberIn(const base::DictValue& dict, std::string_view key) {
  const std::optional<double> value = dict.FindDouble(key);
  return value && std::isfinite(*value) ? *value : 0;
}

// The file stem of a handoff: its local time, digits and dashes only, so it
// can never name another directory.
std::string HandoffStem(base::Time time) {
  base::Time::Exploded t;
  time.LocalExplode(&t);
  return base::StringPrintf("%04d-%02d-%02d-%02d%02d%02d", t.year, t.month,
                            t.day_of_month, t.hour, t.minute, t.second);
}

bool IsSafeStem(std::string_view stem) {
  return !stem.empty() && stem.size() <= 32 &&
         std::all_of(stem.begin(), stem.end(), [](char c) {
           return base::IsAsciiDigit(c) || c == '-';
         });
}

// "src/App.tsx:24:5" → {src/App.tsx, 24, 5}; "app.css:12" → {app.css, 12, 0}.
handoff::SourceCandidate ParseSource(std::string_view text) {
  handoff::SourceCandidate source;
  std::string path(base::TrimWhitespaceASCII(text, base::TRIM_ALL));
  int numbers[2] = {0, 0};
  int found = 0;
  for (int i = 0; i < 2; ++i) {
    const size_t colon = path.rfind(':');
    int number = 0;
    if (colon == std::string::npos || colon + 1 >= path.size() ||
        !base::StringToInt(std::string_view(path).substr(colon + 1), &number) ||
        number < 0) {
      break;
    }
    numbers[i] = number;
    ++found;
    path.resize(colon);
  }
  source.path = handoff::CleanText(path.substr(0, 300));
  if (found == 2) {
    source.line = numbers[1];
    source.column = numbers[0];
  } else if (found == 1) {
    source.line = numbers[0];
  }
  return source;
}

// "app.js:12" (why::ConsoleError::location) → url and line.
void SplitLocation(const std::string& location, std::string* url, int* line) {
  *url = location;
  *line = 0;
  const size_t colon = location.rfind(':');
  int number = 0;
  if (colon != std::string::npos &&
      base::StringToInt(std::string_view(location).substr(colon + 1),
                        &number) &&
      number > 0) {
    *url = location.substr(0, colon);
    *line = number;
  }
}

std::vector<handoff::Box> BoxesFrom(const base::ListValue* list) {
  std::vector<handoff::Box> boxes;
  if (!list) {
    return boxes;
  }
  auto sides = [](const base::DictValue& dict, std::string_view key) {
    std::array<double, 4> out{};
    if (const base::ListValue* values = dict.FindList(key)) {
      for (size_t i = 0; i < 4 && i < values->size(); ++i) {
        const std::optional<double> v = (*values)[i].GetIfDouble();
        out[i] = v && std::isfinite(*v) ? *v : 0;
      }
    }
    return out;
  };
  for (const base::Value& value : *list) {
    const base::DictValue* dict = value.GetIfDict();
    if (!dict || boxes.size() >= static_cast<size_t>(kMaxBoxes)) {
      continue;
    }
    handoff::Box box;
    box.key = StringIn(*dict, "key").substr(0, 300);
    box.x = NumberIn(*dict, "x");
    box.y = NumberIn(*dict, "y");
    box.w = NumberIn(*dict, "w");
    box.h = NumberIn(*dict, "h");
    box.margin = sides(*dict, "m");
    box.padding = sides(*dict, "p");
    box.font_size = NumberIn(*dict, "f");
    box.color = StringIn(*dict, "c").substr(0, 64);
    box.background = StringIn(*dict, "b").substr(0, 64);
    if (!box.key.empty()) {
      boxes.push_back(std::move(box));
    }
  }
  return boxes;
}

// The screenshot clip: the element and kShotMargin around it, kept inside
// the viewport (CDP clips are in document CSS px, so the scroll is added).
// The whole viewport when there is no element or it is off screen.
struct Clip {
  double x = 0, y = 0, width = 0, height = 0;
  bool empty() const { return width < 1 || height < 1; }
};

Clip ClipFor(const base::DictValue& info) {
  const double vw = NumberIn(info, "vw");
  const double vh = NumberIn(info, "vh");
  const double sx = NumberIn(info, "sx");
  const double sy = NumberIn(info, "sy");
  double x0 = 0, y0 = 0, x1 = vw, y1 = vh;
  if (const base::ListValue* rect = info.FindList("rect");
      rect && rect->size() == 4) {
    const double left = (*rect)[0].GetIfDouble().value_or(0);
    const double top = (*rect)[1].GetIfDouble().value_or(0);
    const double width = (*rect)[2].GetIfDouble().value_or(0);
    const double height = (*rect)[3].GetIfDouble().value_or(0);
    const double ex0 = std::max(0.0, left - kShotMargin);
    const double ey0 = std::max(0.0, top - kShotMargin);
    const double ex1 = std::min(vw, left + width + kShotMargin);
    const double ey1 = std::min(vh, top + height + kShotMargin);
    if (ex1 - ex0 >= 8 && ey1 - ey0 >= 8) {
      x0 = ex0;
      y0 = ey0;
      x1 = ex1;
      y1 = ey1;
    }
  }
  return Clip{std::floor(x0 + sx), std::floor(y0 + sy), std::ceil(x1 - x0),
              std::ceil(y1 - y0)};
}

// --- Files (blocking task runner only) -----------------------------------------

// Creates `path` only if nothing is there (O_CREAT | O_EXCL, mode 0600): an
// existing file, or a link planted in its place, is never written through.
bool WriteNewFile(const base::FilePath& path,
                  base::span<const uint8_t> data,
                  bool* exists) {
  *exists = false;
  base::File file(path, base::File::FLAG_CREATE | base::File::FLAG_WRITE);
  if (!file.IsValid()) {
    *exists = file.error_details() == base::File::FILE_ERROR_EXISTS;
    return false;
  }
  return file.WriteAtCurrentPosAndCheck(data);
}

// One directory level: made if missing; a link or a file in its place is
// refused, so writes cannot be redirected out of the chosen folder.
bool EnsurePlainDirectory(const base::FilePath& dir) {
  if (base::IsLink(dir)) {
    return false;
  }
  if (base::DirectoryExists(dir)) {
    return true;
  }
  if (base::PathExists(dir)) {
    return false;
  }
  return base::CreateDirectory(dir) && !base::IsLink(dir) &&
         base::DirectoryExists(dir);
}

// Copy for Agent's screenshot: a new file in the user's temporary folder.
base::FilePath WriteTempScreenshot(std::string stem, std::vector<uint8_t> png) {
  base::FilePath temp;
  if (png.empty() || !IsSafeStem(stem) || !base::GetTempDir(&temp)) {
    return base::FilePath();
  }
  const base::FilePath dir = temp.Append(FILE_PATH_LITERAL("Ramosus Studio"));
  if (!EnsurePlainDirectory(dir)) {
    return base::FilePath();
  }
  for (int i = 0; i < kMaxNameTries; ++i) {
    const std::string name =
        "handoff-" + stem + (i ? "-" + base::NumberToString(i + 1) : "");
    const base::FilePath path = dir.AppendASCII(name + ".png");
    bool exists = false;
    if (WriteNewFile(path, png, &exists)) {
      return path;
    }
    if (!exists) {
      return base::FilePath();
    }
  }
  return base::FilePath();
}

struct FolderResult {
  bool ok = false;
  base::FilePath markdown;
  std::string error;
};

// Save to Project Folder: <folder>/.ramosus/handoff/<stem>.md (+ .png), and
// nowhere else. The Markdown is rendered here, after the screenshot's path
// is known; ToMarkdown sanitises the bundle again.
FolderResult WriteToProjectFolder(base::FilePath folder,
                                  std::string stem,
                                  handoff::Bundle bundle,
                                  std::vector<uint8_t> png) {
  FolderResult result;
  if (!folder.IsAbsolute() || !IsSafeStem(stem)) {
    result.error = "Not a usable folder";
    return result;
  }
  const base::FilePath root = base::MakeAbsoluteFilePath(folder);
  if (root.empty() || !base::DirectoryExists(root)) {
    result.error = "The project folder is gone";
    return result;
  }
  const base::FilePath ramosus = root.Append(FILE_PATH_LITERAL(".ramosus"));
  const base::FilePath dir = ramosus.Append(FILE_PATH_LITERAL("handoff"));
  if (!EnsurePlainDirectory(ramosus) || !EnsurePlainDirectory(dir)) {
    result.error = "Couldn't create .ramosus/handoff";
    return result;
  }
  // Belt and braces after the link checks: the real directory is inside.
  const base::FilePath real = base::MakeAbsoluteFilePath(dir);
  if (real.empty() || !root.IsParent(real)) {
    result.error = ".ramosus/handoff points outside the folder";
    return result;
  }
  for (int i = 0; i < kMaxNameTries; ++i) {
    const std::string name =
        stem + (i ? "-" + base::NumberToString(i + 1) : "");
    const base::FilePath markdown = real.AppendASCII(name + ".md");
    const base::FilePath image = real.AppendASCII(name + ".png");
    if (base::PathExists(markdown) || base::PathExists(image) ||
        base::IsLink(markdown) || base::IsLink(image)) {
      continue;
    }
    bool exists = false;
    bundle.screenshot_path.clear();
    if (!png.empty()) {
      if (!WriteNewFile(image, png, &exists)) {
        if (exists) {
          continue;
        }
        result.error = "Couldn't write the screenshot";
        return result;
      }
      bundle.screenshot_path = image.AsUTF8Unsafe();
    }
    const std::string text = handoff::ToMarkdown(bundle);
    if (!WriteNewFile(markdown, base::as_byte_span(text), &exists)) {
      if (!png.empty()) {
        // Only the image this call just created.
        base::DeleteFile(image);
      }
      if (exists) {
        continue;
      }
      result.error = "Couldn't write the handoff";
      return result;
    }
    result.ok = true;
    result.markdown = markdown;
    return result;
  }
  result.error = "Too many handoffs this second";
  return result;
}

constexpr base::TaskTraits kFileTraits = {
    base::MayBlock(), base::TaskPriority::USER_VISIBLE,
    base::TaskShutdownBehavior::BLOCK_SHUTDOWN};

// --- Per tab --------------------------------------------------------------------

// One capture: the facts read in the isolated world, the layout boxes and
// the screenshot of the clip.
struct Capture {
  Capture() = default;
  Capture(Capture&&) = default;
  Capture& operator=(Capture&&) = default;
  ~Capture() = default;

  bool ok = false;
  base::DictValue info;
  std::vector<handoff::Box> boxes;
  Clip clip;
  std::vector<uint8_t> png;
  std::string error;
};

// What Send to Agent left behind for Visual Diff.
struct Snapshot {
  Snapshot() = default;
  Snapshot(Snapshot&&) = default;
  Snapshot& operator=(Snapshot&&) = default;
  ~Snapshot() = default;

  std::string selector;
  Clip clip;
  std::vector<handoff::Box> boxes;
  std::vector<uint8_t> png;
};

struct Request {
  std::string id;
  std::string method;
  std::string url;
  int status = 0;
  double start = 0;  // CDP MonotonicTime, seconds.
  double end = 0;
  std::string error;
  base::TimeTicks seen;
};

// One Studio tab's handoff state: the CDP side of Send to Agent and Visual
// Diff. Lives as long as the tab; bound to the tab's current StudioSession.
class HandoffController
    : public content::WebContentsUserData<HandoffController> {
 public:
  using BundleCallback =
      base::OnceCallback<void(std::optional<handoff::Bundle> bundle,
                              std::vector<uint8_t> png)>;

  ~HandoffController() override = default;

  base::WeakPtr<HandoffController> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

  // Follows `session`: the Network domain on (only while the tab is a
  // Studio tab: the session ends with it) and the reload / hot-update
  // watch.
  void Bind(StudioSession* session) {
    if (!session || (session_ && session_.get() == session)) {
      return;
    }
    ++epoch_;
    session_ = session->GetWeakPtr();
    requests_.clear();
    context_id_ = 0;
    frame_id_.clear();
    page_enabled_ = false;
    capturing_ = false;
    frozen_rate_.reset();
    compare_timer_.Stop();
    event_subscription_ = session->AddEventObserver(base::BindRepeating(
        &HandoffController::OnEvent, weak_factory_.GetWeakPtr()));
    shutdown_subscription_ = session->AddWillShutdownCallback(base::BindOnce(
        &HandoffController::OnWillShutdown, weak_factory_.GetWeakPtr()));
    session->Send("Network.enable", base::DictValue(), base::DoNothing());
    if (baseline_) {
      EnablePage();
    }
    Notify();
  }

  base::CallbackListSubscription AddChangedCallback(
      base::RepeatingClosure callback) {
    return changed_callbacks_.Add(std::move(callback));
  }
  base::CallbackListSubscription AddOpenCallback(
      base::RepeatingClosure callback) {
    return open_callbacks_.Add(std::move(callback));
  }
  void RequestOpen() { open_callbacks_.Notify(); }

  bool bound() const { return session_ && session_->attached(); }
  bool capturing() const { return capturing_; }
  const std::optional<Snapshot>& baseline() const { return baseline_; }
  const std::optional<Snapshot>& after() const { return after_; }
  const std::vector<handoff::Change>& changes() const { return changes_; }
  bool compared() const { return compared_; }
  bool element_missing() const { return element_missing_; }
  // Changes whenever the before or after snapshot does (decoded images are
  // cached by it).
  int snapshot_generation() const { return snapshot_generation_; }
  const base::FilePath& last_saved() const { return last_saved_; }
  void set_last_saved(base::FilePath path) { last_saved_ = std::move(path); }

  // Builds the Handoff Bundle for `note`, and keeps the capture as Visual
  // Diff's "before". `done` gets nullopt when the page could not be read.
  void BuildBundle(std::u16string note, BundleCallback done) {
    if (!bound() || capturing_) {
      std::move(done).Run(std::nullopt, {});
      return;
    }
    std::optional<InspectorSelection> selection =
        InspectorSelectionFor(&GetWebContents());
    const std::string selector = selection ? selection->selector : std::string();
    Start(selector, std::nullopt,
          base::BindOnce(&HandoffController::OnBundleCapture,
                         weak_factory_.GetWeakPtr(), std::move(note),
                         std::move(selection), std::move(done)));
  }

  // Visual Diff: capture again with the snapshot's selector and clip.
  void Compare() {
    if (!baseline_ || !bound()) {
      return;
    }
    if (capturing_) {
      compare_after_capture_ = true;
      return;
    }
    Start(baseline_->selector, baseline_->clip,
          base::BindOnce(&HandoffController::OnCompareCapture,
                         weak_factory_.GetWeakPtr()));
  }

  // Recent requests, oldest first: those of the last minute, at least the
  // last few.
  std::vector<handoff::NetworkEntry> RelatedRequests() const {
    std::vector<handoff::NetworkEntry> out;
    const base::TimeTicks now = base::TimeTicks::Now();
    const size_t first =
        requests_.size() > handoff::kMaxNetworkEntries
            ? requests_.size() - handoff::kMaxNetworkEntries
            : 0;
    for (size_t i = first; i < requests_.size(); ++i) {
      const Request& request = requests_[i];
      const bool recent = now - request.seen <= kRelatedWindow;
      if (!recent && requests_.size() - i > 5) {
        continue;
      }
      handoff::NetworkEntry entry;
      entry.method = request.method;
      entry.url = request.url;
      entry.status = request.status;
      entry.duration_ms = request.end > request.start
                              ? (request.end - request.start) * 1000
                              : 0;
      entry.error = request.error;
      out.push_back(std::move(entry));
    }
    return out;
  }

 private:
  friend class content::WebContentsUserData<HandoffController>;

  using CaptureCallback = base::OnceCallback<void(Capture)>;

  explicit HandoffController(content::WebContents* contents)
      : content::WebContentsUserData<HandoffController>(*contents) {}

  void Notify() { changed_callbacks_.Notify(); }

  void Send(const char* method, base::DictValue params, CdpCallback callback) {
    if (session_) {
      session_->Send(method, std::move(params), std::move(callback));
      return;
    }
    // As StudioSession::Send: an error answer, never from inside the call.
    base::DictValue error;
    error.Set("error", base::DictValue()
                           .Set("code", -32000)
                           .Set("message", "Ramosus Studio session closed"));
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(std::move(callback), std::move(error)));
  }

  // Replies bound to the current session only.
  template <typename Method, typename... Args>
  CdpCallback Reply(Method method, Args... args) {
    return base::BindOnce(method, weak_factory_.GetWeakPtr(), epoch_,
                          std::move(args)...);
  }

  void EnablePage() {
    // Page.loadEventFired needs the Page domain; only once Studio has
    // something to compare.
    if (!page_enabled_ && session_) {
      page_enabled_ = true;
      session_->Send("Page.enable", base::DictValue(), base::DoNothing());
    }
  }

  // --- Events ---

  void OnEvent(const std::string& method, const base::DictValue& params) {
    if (method == "Network.requestWillBeSent") {
      const std::string id = StringIn(params, "requestId");
      const base::DictValue* request = params.FindDict("request");
      if (id.empty() || !request) {
        return;
      }
      const std::string url = StringIn(*request, "url");
      if (base::StartsWith(url, "data:") || base::StartsWith(url, "blob:")) {
        return;
      }
      // A redirect reuses the id: the request continues at its new URL.
      if (Request* existing = Find(id)) {
        existing->url = handoff::CleanUrl(url);
        return;
      }
      Request entry;
      entry.id = id;
      entry.method = StringIn(*request, "method");
      // Only the cleaned URL is ever kept: no secrets in memory either.
      entry.url = handoff::CleanUrl(url);
      entry.start = NumberIn(params, "timestamp");
      entry.seen = base::TimeTicks::Now();
      requests_.push_back(std::move(entry));
      while (requests_.size() > kMaxRingRequests) {
        requests_.pop_front();
      }
    } else if (method == "Network.responseReceived") {
      if (Request* request = Find(StringIn(params, "requestId"))) {
        if (const base::DictValue* response = params.FindDict("response")) {
          request->status = static_cast<int>(NumberIn(*response, "status"));
        }
      }
    } else if (method == "Network.loadingFinished") {
      if (Request* request = Find(StringIn(params, "requestId"))) {
        request->end = NumberIn(params, "timestamp");
      }
    } else if (method == "Network.loadingFailed") {
      if (Request* request = Find(StringIn(params, "requestId"))) {
        request->end = NumberIn(params, "timestamp");
        request->error = params.FindBool("canceled").value_or(false)
                             ? std::string("canceled")
                             : StringIn(params, "errorText").substr(0, 200);
      }
    } else if (method == "Runtime.executionContextsCleared") {
      // A new document: its isolated world is new too.
      context_id_ = 0;
      frame_id_.clear();
    } else if (method == "Page.loadEventFired") {
      if (baseline_) {
        compare_timer_.Start(FROM_HERE, kReloadSettle,
                             base::BindOnce(&HandoffController::Compare,
                                            base::Unretained(this)));
      }
    } else if (method == "Runtime.consoleAPICalled") {
      // Vite's client logs "[vite] hot updated: /src/App.tsx" (and "css hot
      // updated") after an HMR update: the moment to compare.
      const base::ListValue* args = params.FindList("args");
      const base::DictValue* first =
          args && !args->empty() ? (*args)[0].GetIfDict() : nullptr;
      const std::string* text = first ? first->FindString("value") : nullptr;
      if (baseline_ && text &&
          (base::StartsWith(*text, "[vite] hot updated") ||
           base::StartsWith(*text, "[vite] css hot updated"))) {
        compare_timer_.Start(FROM_HERE, kHotUpdateSettle,
                             base::BindOnce(&HandoffController::Compare,
                                            base::Unretained(this)));
      }
    }
  }

  Request* Find(const std::string& id) {
    if (id.empty()) {
      return nullptr;
    }
    for (auto it = requests_.rbegin(); it != requests_.rend(); ++it) {
      if (it->id == id) {
        return &*it;
      }
    }
    return nullptr;
  }

  void OnWillShutdown() {
    // Still attached: put the page's animations back.
    RestoreAnimations();
    session_ = nullptr;
    ++epoch_;
    capturing_ = false;
    compare_timer_.Stop();
    Notify();
  }

  // --- Capture: freeze animations, read, screenshot, restore ---

  void Start(std::string selector,
             std::optional<Clip> clip,
             CaptureCallback done) {
    capturing_ = true;
    Notify();
    Send("Animation.getPlaybackRate", base::DictValue(),
         Reply(&HandoffController::OnPlaybackRate, std::move(selector), clip,
               std::move(done)));
  }

  void OnPlaybackRate(int epoch,
                      std::string selector,
                      std::optional<Clip> clip,
                      CaptureCallback done,
                      base::DictValue result) {
    if (epoch != epoch_) {
      return;
    }
    // Same conditions before and after (STUDIO_SPEC 5.3): animations stand
    // still while Studio reads the layout and takes the picture.
    if (!IsCdpError(result)) {
      frozen_rate_ = result.FindDouble("playbackRate").value_or(1);
      Send("Animation.setPlaybackRate",
           base::DictValue().Set("playbackRate", 0.0), base::DoNothing());
    }
    EnsureWorld(base::BindOnce(&HandoffController::CollectInWorld,
                               weak_factory_.GetWeakPtr(), epoch_,
                               std::move(selector), clip, std::move(done),
                               /*retried=*/false));
  }

  void CollectInWorld(int epoch,
                      std::string selector,
                      std::optional<Clip> clip,
                      CaptureCallback done,
                      bool retried,
                      int context) {
    if (epoch != epoch_) {
      return;
    }
    if (!context) {
      Finish(std::move(done), Capture(), "Couldn't read the page");
      return;
    }
    base::ListValue arguments;
    arguments.Append(base::DictValue().Set("value", selector));
    arguments.Append(base::DictValue().Set("value", kMaxBoxes));
    Send("Runtime.callFunctionOn",
         base::DictValue()
             .Set("functionDeclaration", kCollect)
             .Set("executionContextId", context)
             .Set("arguments", std::move(arguments))
             .Set("returnByValue", true)
             .Set("silent", true),
         Reply(&HandoffController::OnCollected, std::move(selector), clip,
               std::move(done), retried));
  }

  void OnCollected(int epoch,
                   std::string selector,
                   std::optional<Clip> clip,
                   CaptureCallback done,
                   bool retried,
                   base::DictValue result) {
    if (epoch != epoch_) {
      return;
    }
    base::DictValue* value = result.FindDictByDottedPath("result.value");
    if (!value || IsCdpError(result) || result.FindDict("exceptionDetails")) {
      if (!retried) {
        // The world went away with its document; make a new one.
        context_id_ = 0;
        frame_id_.clear();
        EnsureWorld(base::BindOnce(&HandoffController::CollectInWorld,
                                   weak_factory_.GetWeakPtr(), epoch_,
                                   std::move(selector), clip, std::move(done),
                                   /*retried=*/true));
        return;
      }
      Finish(std::move(done), Capture(), "Couldn't read the page");
      return;
    }
    Capture capture;
    capture.info = std::move(*value);
    capture.boxes = BoxesFrom(capture.info.FindList("boxes"));
    capture.info.Remove("boxes");
    capture.clip = clip ? *clip : ClipFor(capture.info);
    if (capture.clip.empty()) {
      capture.ok = true;
      Finish(std::move(done), std::move(capture), std::string());
      return;
    }
    // Page.captureScreenshot (Page.pdl): png, a clip in document CSS px at
    // scale 1, from the compositor surface (the default; an untrusted
    // client may not capture the window).
    const Clip& c = capture.clip;
    Send("Page.captureScreenshot",
         base::DictValue()
             .Set("format", "png")
             .Set("clip", base::DictValue()
                              .Set("x", c.x)
                              .Set("y", c.y)
                              .Set("width", c.width)
                              .Set("height", c.height)
                              .Set("scale", 1.0))
             .Set("fromSurface", true),
         Reply(&HandoffController::OnScreenshot, std::move(capture),
               std::move(done)));
  }

  void OnScreenshot(int epoch,
                    Capture capture,
                    CaptureCallback done,
                    base::DictValue result) {
    if (epoch != epoch_) {
      return;
    }
    capture.ok = true;
    std::string error;
    if (const std::string* data = result.FindString("data")) {
      if (std::optional<std::vector<uint8_t>> png = base::Base64Decode(*data)) {
        capture.png = std::move(*png);
      }
    }
    if (capture.png.empty()) {
      error = "Screenshot unavailable";
    }
    Finish(std::move(done), std::move(capture), error);
  }

  void Finish(CaptureCallback done, Capture capture, std::string error) {
    RestoreAnimations();
    capture.error = std::move(error);
    capturing_ = false;
    std::move(done).Run(std::move(capture));
    Notify();
    if (compare_after_capture_) {
      compare_after_capture_ = false;
      Compare();
    }
  }

  void RestoreAnimations() {
    if (frozen_rate_ && session_) {
      session_->Send("Animation.setPlaybackRate",
                     base::DictValue().Set("playbackRate", *frozen_rate_),
                     base::DoNothing());
    }
    frozen_rate_.reset();
  }

  // --- Frame and isolated world (as the Visual and Why Inspectors) ---

  void EnsureWorld(base::OnceCallback<void(int)> done) {
    if (context_id_) {
      std::move(done).Run(context_id_);
      return;
    }
    if (!frame_id_.empty()) {
      CreateWorld(std::move(done));
      return;
    }
    Send("Page.getFrameTree", base::DictValue(),
         Reply(&HandoffController::OnFrameTree, std::move(done)));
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
    CreateWorld(std::move(done));
  }

  void CreateWorld(base::OnceCallback<void(int)> done) {
    Send("Page.createIsolatedWorld",
         base::DictValue()
             .Set("frameId", frame_id_)
             .Set("worldName", kWorldName)
             .Set("grantUniveralAccess", false),
         Reply(&HandoffController::OnWorld, std::move(done)));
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

  // --- Results ---

  void OnBundleCapture(std::u16string note,
                       std::optional<InspectorSelection> selection,
                       BundleCallback done,
                       Capture capture) {
    if (!capture.ok) {
      std::move(done).Run(std::nullopt, {});
      return;
    }
    content::WebContents* contents = &GetWebContents();
    const base::DictValue& info = capture.info;
    handoff::Bundle bundle;
    bundle.page_url = contents->GetLastCommittedURL().spec();
    bundle.title = base::UTF16ToUTF8(contents->GetTitle());
    bundle.viewport_width = static_cast<int>(NumberIn(info, "vw"));
    bundle.viewport_height = static_cast<int>(NumberIn(info, "vh"));
    bundle.device_scale = NumberIn(info, "dpr") > 0 ? NumberIn(info, "dpr") : 1;
    bundle.color_scheme = StringIn(info, "scheme") == "dark" ? "dark" : "light";
    bundle.locale = handoff::OneLine(StringIn(info, "locale"), 35);
    // The core cleans URLs, HTML, console and network; Studio cleans the
    // rest the same way before anything is rendered.
    bundle.user_note = handoff::CleanText(
        handoff::OneLine(base::UTF16ToUTF8(note), 500));
    const bool found = info.FindBool("found").value_or(false);
    if (selection && found) {
      bundle.selector = handoff::CleanText(selection->selector);
      bundle.outer_html_excerpt = StringIn(info, "html");
      if (const base::ListValue* computed = info.FindList("computed")) {
        for (const base::Value& pair : *computed) {
          const base::ListValue* item = pair.GetIfList();
          if (item && item->size() == 2 && (*item)[0].is_string() &&
              (*item)[1].is_string()) {
            bundle.computed.push_back(
                {(*item)[0].GetString(),
                 handoff::CleanText(
                     handoff::OneLine((*item)[1].GetString(), 300))});
          }
        }
      }
      if (const base::ListValue* parents = info.FindList("parents")) {
        for (const base::Value& parent : *parents) {
          if (parent.is_string()) {
            bundle.parent_chain.push_back(
                handoff::CleanText(handoff::OneLine(parent.GetString(), 200)));
          }
        }
      }
      // Source candidates: the component that rendered it (Vite + React
      // plugin attribute), then the CSS rules that style it.
      if (const base::ListValue* sources = info.FindList("sources")) {
        for (const base::Value& source : *sources) {
          if (source.is_string() &&
              bundle.source_candidates.size() < kMaxSources) {
            AddSource(&bundle, ParseSource(source.GetString()));
          }
        }
      }
      if (!selection->source.empty()) {
        AddSource(&bundle, ParseSource(selection->source));
      }
      for (const std::string& rule : selection->rule_sources) {
        // "selector — /path.css:12": most specific last.
        const size_t dash = rule.rfind("—");
        if (dash != std::string::npos) {
          AddSource(&bundle,
                    ParseSource(rule.substr(dash + std::string("—").size())));
        }
      }
    } else if (selection) {
      bundle.notices.push_back(
          "The selected element was not found when the bundle was made.");
    } else {
      bundle.notices.push_back(
          "No element was selected; the bundle describes the page.");
    }
    for (const ConsoleError& error : RecentConsoleErrors(contents)) {
      handoff::ConsoleEntry entry;
      entry.level = "error";
      entry.text = error.text;
      SplitLocation(error.location, &entry.source_url, &entry.line);
      bundle.console.push_back(std::move(entry));
    }
    bundle.network = RelatedRequests();
    for (const StyleOverride& item : InspectorOverridesFor(contents)) {
      bundle.css_overrides.push_back(
          {handoff::CleanText(item.selector), item.property,
           handoff::CleanText(item.before), handoff::CleanText(item.after)});
    }
    for (const std::string& diagnosis : WhyDiagnosesFor(contents)) {
      bundle.diagnoses.push_back(diagnosis);
    }
    if (!capture.error.empty()) {
      bundle.notices.push_back(capture.error + ".");
    }
    bundle = handoff::Sanitize(std::move(bundle));

    // Visual Diff's "before".
    Snapshot snapshot;
    snapshot.selector = selection && found ? selection->selector : std::string();
    snapshot.clip = capture.clip;
    snapshot.boxes = std::move(capture.boxes);
    snapshot.png = capture.png;
    baseline_ = std::move(snapshot);
    ++snapshot_generation_;
    after_.reset();
    changes_.clear();
    compared_ = false;
    element_missing_ = false;
    EnablePage();
    std::move(done).Run(std::move(bundle), std::move(capture.png));
    Notify();
  }

  static void AddSource(handoff::Bundle* bundle,
                        handoff::SourceCandidate source) {
    if (source.path.empty() ||
        bundle->source_candidates.size() >= kMaxSources) {
      return;
    }
    for (const handoff::SourceCandidate& known : bundle->source_candidates) {
      if (known.path == source.path && known.line == source.line) {
        return;
      }
    }
    bundle->source_candidates.push_back(std::move(source));
  }

  void OnCompareCapture(Capture capture) {
    if (!capture.ok || !baseline_) {
      return;
    }
    Snapshot snapshot;
    snapshot.selector = baseline_->selector;
    snapshot.clip = capture.clip;
    snapshot.boxes = std::move(capture.boxes);
    snapshot.png = std::move(capture.png);
    changes_ = handoff::Diff(baseline_->boxes, snapshot.boxes);
    element_missing_ = !baseline_->selector.empty() &&
                       !capture.info.FindBool("found").value_or(false);
    after_ = std::move(snapshot);
    ++snapshot_generation_;
    compared_ = true;
    Notify();
    AnnounceDiff();
  }

  // After a reload or hot update the sheet may be closed: say what changed
  // where the user is looking, with a way to see it.
  void AnnounceDiff() {
    tabs::TabInterface* tab =
        tabs::TabInterface::MaybeGetFromContents(&GetWebContents());
    BrowserWindowInterface* browser =
        tab ? tab->GetBrowserWindowInterface() : nullptr;
    if (!browser || !tab->IsActivated()) {
      return;
    }
    const std::string summary =
        element_missing_ ? std::string("the element is gone")
                         : handoff::SummaryText(handoff::Summarize(changes_));
    ShowToastWithAction(
        browser, u"Visual Diff: " + base::UTF8ToUTF16(summary), "image",
        u"Show",
        base::BindOnce(
            [](base::WeakPtr<HandoffController> self) {
              if (self) {
                self->RequestOpen();
              }
            },
            weak_factory_.GetWeakPtr()));
  }

  base::WeakPtr<StudioSession> session_;
  int epoch_ = 0;
  base::CallbackListSubscription event_subscription_;
  base::CallbackListSubscription shutdown_subscription_;
  base::RepeatingClosureList changed_callbacks_;
  base::RepeatingClosureList open_callbacks_;
  std::deque<Request> requests_;
  int context_id_ = 0;
  std::string frame_id_;
  bool page_enabled_ = false;
  bool capturing_ = false;
  bool compare_after_capture_ = false;
  std::optional<double> frozen_rate_;
  std::optional<Snapshot> baseline_;
  std::optional<Snapshot> after_;
  std::vector<handoff::Change> changes_;
  bool compared_ = false;
  bool element_missing_ = false;
  int snapshot_generation_ = 0;
  base::FilePath last_saved_;
  base::OneShotTimer compare_timer_;
  base::WeakPtrFactory<HandoffController> weak_factory_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(HandoffController);

// One folder dialog; deletes itself when done (as ramosus_share.cc's).
class FolderDialog : public ui::SelectFileDialog::Listener {
 public:
  using Done = base::OnceCallback<void(base::FilePath)>;

  static void Run(BrowserWindowInterface* browser,
                  content::WebContents* contents,
                  base::FilePath suggested,
                  Done done) {
    auto* self = new FolderDialog(std::move(done));
    self->dialog_ = ui::SelectFileDialog::Create(
        self, std::make_unique<ChromeSelectFilePolicy>(contents));
    self->dialog_->SelectFile(
        ui::SelectFileDialog::SELECT_FOLDER,
        u"Choose the project folder for Ramosus Studio handoffs", suggested,
        nullptr, 0, base::FilePath::StringType(),
        browser->GetWindow()->GetNativeWindow());
  }

  void FileSelected(const ui::SelectedFileInfo& file, int index) override {
    std::move(done_).Run(file.file_path);
    Finish();
  }
  void FileSelectionCanceled() override { Finish(); }

 private:
  explicit FolderDialog(Done done) : done_(std::move(done)) {}
  ~FolderDialog() override = default;

  void Finish() {
    if (dialog_) {
      dialog_->ListenerDestroyed();
    }
    delete this;
  }

  Done done_;
  scoped_refptr<ui::SelectFileDialog> dialog_;
};

// --- The sheet --------------------------------------------------------------------

// A working surface like the Studio popovers (SPACING.md rule 6: dense, used
// while working). Values from the one scale.
constexpr int kSheetWidth = 360;
// Room for PaintPopover's shadow around the panel.
constexpr auto kShadowInsets = gfx::Insets::TLBR(8, 16, 24, 16);
// Panel edge → its content.
constexpr int kPanelPadding = 12;
constexpr int kControlHeight = 24;
constexpr int kFieldHeight = 28;
constexpr int kIconSize = 14;
// Inside a group (title → its line, buttons side by side).
constexpr int kLineGap = 8;
constexpr int kButtonGap = 8;
// A hint hugs the row it explains (rule 2).
constexpr int kHintGap = 4;
// Between the Send and Visual Diff groups: 3x the in-group gap (rule 1).
constexpr int kGroupGap = 24;
constexpr int kButtonPadding = 10;
// Toolbar → the sheet below it.
constexpr int kAnchorGap = 4;
constexpr int kEdgeInset = 12;
constexpr int kMaxShotHeight = 200;
constexpr size_t kShownChanges = 6;

enum class Tone { kNormal, kMuted, kTitle };

class SheetLabel : public views::Label {
  METADATA_HEADER(SheetLabel, views::Label)

 public:
  SheetLabel(const std::u16string& text,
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
    SetEnabledColor(tone_ == Tone::kMuted ? Muted(this) : Foreground(this));
  }

 private:
  Tone tone_;
};

BEGIN_METADATA(SheetLabel)
END_METADATA

// "Copy for Agent", "Save to Folder", "Compare", "Before" ...
class SheetButton : public views::Button {
  METADATA_HEADER(SheetButton, views::Button)

 public:
  SheetButton(PressedCallback callback, std::u16string label, bool primary)
      : views::Button(std::move(callback)),
        label_(std::move(label)),
        primary_(primary) {
    GetViewAccessibility().SetName(label_);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(), static_cast<int>(kRadiusControl));
  }

  int PreferredWidth() const {
    return gfx::GetStringWidth(label_, Font()) + 2 * kButtonPadding;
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
    const bool enabled = GetEnabled();
    const bool hot = enabled && (GetState() == STATE_HOVERED ||
                                 GetState() == STATE_PRESSED);
    SkColor text = Foreground(this, enabled ? 0xE6 : 0x66);
    if (primary_) {
      flags.setColor(SkColorSetA(Primary(this),
                                 !enabled ? 0x66 : hot ? 0xFF : 0xE6));
      text = SK_ColorWHITE;
    } else if (toggled_) {
      flags.setColor(SkColorSetA(Primary(this), 0x33));
      text = Primary(this);
    } else {
      flags.setColor(Foreground(this, hot ? 0x24 : 0x14));
    }
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kRadiusControl, flags);
    canvas->DrawStringRectWithFlags(
        label_, Font(), text, GetLocalBounds(),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  static gfx::FontList Font() {
    return UiCaptionFont(gfx::Font::Weight::MEDIUM);
  }

  std::u16string label_;
  bool primary_;
  bool toggled_ = false;
};

BEGIN_METADATA(SheetButton)
END_METADATA

class CloseButton : public views::Button {
  METADATA_HEADER(CloseButton, views::Button)

 public:
  explicit CloseButton(PressedCallback callback)
      : views::Button(std::move(callback)) {
    GetViewAccessibility().SetName(u"Close");
    SetTooltipText(u"Close");
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(), static_cast<int>(kRadiusControl));
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(Foreground(this, 0x14));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kRadiusControl,
                            flags);
    }
    gfx::ScopedCanvas scoped(canvas);
    canvas->Translate(gfx::Vector2d((width() - kIconSize) / 2,
                                    (height() - kIconSize) / 2));
    gfx::PaintVectorIcon(canvas, LucideIcon("x"), kIconSize,
                         Foreground(this, 0xCC));
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }
};

BEGIN_METADATA(CloseButton)
END_METADATA

// The one line for the agent. Return sends with Copy for Agent; Escape
// closes the sheet.
class NoteField : public views::Textfield, public views::TextfieldController {
  METADATA_HEADER(NoteField, views::Textfield)

 public:
  NoteField(base::RepeatingClosure submit, base::RepeatingClosure cancel)
      : submit_(std::move(submit)), cancel_(std::move(cancel)) {
    set_controller(this);
    SetFontList(UiFont());
    SetPlaceholderText(u"What should change?");
    SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(0, 8)));
    GetViewAccessibility().SetName(u"What should change?");
  }

  void OnThemeChanged() override {
    views::Textfield::OnThemeChanged();
    SetBackground(views::CreateRoundedRectBackground(
        IsDark(this) ? SkColorSetARGB(0x14, 0xFF, 0xFF, 0xFF)
                     : SkColorSetARGB(0x0D, 0x00, 0x00, 0x00),
        kRadiusControl));
    SetTextColorId(kColorOmniboxText);
  }

  // views::TextfieldController:
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& event) override {
    if (event.type() != ui::EventType::kKeyPressed) {
      return false;
    }
    if (event.key_code() == ui::VKEY_RETURN) {
      submit_.Run();
      return true;
    }
    if (event.key_code() == ui::VKEY_ESCAPE) {
      cancel_.Run();
      return true;
    }
    return false;
  }

 private:
  base::RepeatingClosure submit_;
  base::RepeatingClosure cancel_;
};

BEGIN_METADATA(NoteField)
END_METADATA

// Visual Diff's screenshot, scaled to the sheet's width.
class ShotView : public views::View {
  METADATA_HEADER(ShotView, views::View)

 public:
  ShotView() {
    GetViewAccessibility().SetRole(ax::mojom::Role::kImage);
  }

  void SetImage(gfx::ImageSkia image, std::u16string name) {
    image_ = std::move(image);
    GetViewAccessibility().SetName(name);
    SchedulePaint();
  }

  int HeightForWidth(int width) const {
    if (image_.isNull() || image_.width() <= 0) {
      return 0;
    }
    return std::min(kMaxShotHeight,
                    width * image_.height() / std::max(1, image_.width()));
  }

  void OnPaint(gfx::Canvas* canvas) override {
    if (image_.isNull() || width() <= 0 || height() <= 0) {
      return;
    }
    // Fit inside, centred: the whole picture, never cropped.
    const double scale =
        std::min(static_cast<double>(width()) / image_.width(),
                 static_cast<double>(height()) / image_.height());
    const int w = std::max(1, static_cast<int>(image_.width() * scale));
    const int h = std::max(1, static_cast<int>(image_.height() * scale));
    const int x = (width() - w) / 2;
    canvas->DrawImageInt(image_, 0, 0, image_.width(), image_.height(), x, 0,
                         w, h, true);
    cc::PaintFlags edge;
    edge.setAntiAlias(true);
    edge.setStyle(cc::PaintFlags::kStroke_Style);
    edge.setStrokeWidth(1);
    edge.setColor(SurfaceEdge(this));
    canvas->DrawRect(gfx::RectF(x + 0.5f, 0.5f, w - 1, h - 1), edge);
  }

 private:
  gfx::ImageSkia image_;
};

BEGIN_METADATA(ShotView)
END_METADATA

class HandoffSheet : public views::View, public views::ViewTargeterDelegate {
  METADATA_HEADER(HandoffSheet, views::View)

 public:
  struct Delegate {
    base::RepeatingClosure copy;
    base::RepeatingClosure save;
    base::RepeatingClosure keep;
    base::RepeatingClosure change_folder;
    base::RepeatingClosure compare;
    base::RepeatingCallback<void(bool after)> show_shot;
    base::RepeatingClosure close;
  };

  struct Content {
    std::u16string target;
    std::u16string folder;
    std::u16string status;
    bool busy = false;
    bool has_folder = false;
    bool has_baseline = false;
    bool has_after = false;
    bool show_after = false;
    std::u16string summary;
    std::vector<std::u16string> rows;
    gfx::ImageSkia shot;
    std::u16string shot_name;
  };

  explicit HandoffSheet(Delegate delegate) : delegate_(std::move(delegate)) {
    SetEventTargeter(std::make_unique<views::ViewTargeter>(this));
    GetViewAccessibility().SetRole(ax::mojom::Role::kDialog);
    GetViewAccessibility().SetName(u"Send to Agent");
    title_ = AddChildView(std::make_unique<SheetLabel>(
        u"Send to Agent", UiFont(gfx::Font::Weight::MEDIUM), Tone::kTitle, 1));
    close_ = AddChildView(std::make_unique<CloseButton>(delegate_.close));
    target_ = AddChildView(std::make_unique<SheetLabel>(
        std::u16string(), UiCaptionFont(), Tone::kMuted, 2));
    note_ = AddChildView(
        std::make_unique<NoteField>(delegate_.copy, delegate_.close));
    copy_ = AddChildView(std::make_unique<SheetButton>(
        delegate_.copy, u"Copy for Agent", /*primary=*/true));
    save_ = AddChildView(std::make_unique<SheetButton>(
        delegate_.save, u"Save to Folder", false));
    keep_ = AddChildView(std::make_unique<SheetButton>(
        delegate_.keep, u"Keep in Activity", false));
    folder_ = AddChildView(std::make_unique<SheetLabel>(
        std::u16string(), UiCaptionFont(), Tone::kMuted, 1));
    change_ = AddChildView(std::make_unique<SheetButton>(
        delegate_.change_folder, u"Change", false));
    status_ = AddChildView(std::make_unique<SheetLabel>(
        std::u16string(), UiCaptionFont(), Tone::kMuted, 2));
    diff_title_ = AddChildView(std::make_unique<SheetLabel>(
        u"Visual Diff", UiFont(gfx::Font::Weight::MEDIUM), Tone::kTitle, 1));
    before_ = AddChildView(std::make_unique<SheetButton>(
        base::BindRepeating(delegate_.show_shot, false), u"Before", false));
    after_ = AddChildView(std::make_unique<SheetButton>(
        base::BindRepeating(delegate_.show_shot, true), u"After", false));
    compare_ = AddChildView(std::make_unique<SheetButton>(
        delegate_.compare, u"Compare", false));
    summary_ = AddChildView(std::make_unique<SheetLabel>(
        std::u16string(), UiCaptionFont(), Tone::kNormal, 3));
    shot_ = AddChildView(std::make_unique<ShotView>());
  }

  ~HandoffSheet() override {
    if (parent()) {
      parent()->SetEventTargeter(nullptr);
    }
  }

  std::u16string note() const { return std::u16string(note_->GetText()); }
  void FocusNote() { note_->RequestFocus(); }
  void ClearNote() { note_->SetText(std::u16string()); }

  void SetContent(Content content) {
    content_ = std::move(content);
    target_->SetText(content_.target);
    folder_->SetText(content_.folder);
    status_->SetText(content_.status);
    for (SheetButton* button : {copy_.get(), save_.get(), keep_.get(),
                                change_.get(), compare_.get()}) {
      button->SetEnabled(!content_.busy);
    }
    change_->SetVisible(content_.has_folder);
    const bool diff = content_.has_baseline;
    for (views::View* view :
         {static_cast<views::View*>(diff_title_.get()),
          static_cast<views::View*>(before_.get()),
          static_cast<views::View*>(after_.get()),
          static_cast<views::View*>(compare_.get()),
          static_cast<views::View*>(summary_.get()),
          static_cast<views::View*>(shot_.get())}) {
      view->SetVisible(diff);
    }
    after_->SetEnabled(content_.has_after);
    before_->SetToggled(!content_.show_after);
    after_->SetToggled(content_.show_after);
    summary_->SetText(content_.summary);
    for (auto& row : rows_) {
      RemoveChildViewT(row.get());
    }
    rows_.clear();
    if (diff) {
      for (const std::u16string& text : content_.rows) {
        rows_.push_back(AddChildView(std::make_unique<SheetLabel>(
            text, UiMonospaceFont().DeriveWithSizeDelta(-2), Tone::kNormal,
            2)));
      }
    }
    shot_->SetImage(content_.shot, content_.shot_name);
    InvalidateLayout();
    SchedulePaint();
  }

  gfx::Size PreferredOverlaySize() {
    return gfx::Size(kSheetWidth + kShadowInsets.width(),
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

  // views::ViewTargeterDelegate: the shadow lets the pointer through.
  bool DoesIntersectRect(const views::View* target,
                         const gfx::Rect& rect) const override {
    gfx::Rect panel = GetLocalBounds();
    panel.Inset(kShadowInsets);
    return panel.Intersects(rect);
  }

 private:
  // Lays out (or only measures) the sheet; returns the panel's height.
  int DoLayout(bool apply) {
    const int left = kShadowInsets.left() + kPanelPadding;
    const int width = kSheetWidth - 2 * kPanelPadding;
    const int right = left + width;
    int y = kShadowInsets.top() + kPanelPadding;
    auto place = [&](views::View* view, int x, int top, int w, int h) {
      if (apply) {
        view->SetBounds(x, top, w, h);
      }
    };

    // Send group: title, what is sent, the line, the three ways.
    place(close_, right + 4 - kControlHeight, y, kControlHeight,
          kControlHeight);
    place(title_, left, y, width - kControlHeight - kButtonGap,
          kControlHeight);
    y += kControlHeight + kHintGap;
    const int target_height = target_->GetHeightForWidth(width);
    place(target_, left, y, width, target_height);
    y += target_height + kLineGap;
    place(note_, left, y, width, kFieldHeight);
    y += kFieldHeight + kLineGap;
    int x = left;
    for (SheetButton* button : {copy_.get(), save_.get(), keep_.get()}) {
      const int w = button->PreferredWidth();
      place(button, x, y, w, kControlHeight);
      x += w + kButtonGap;
    }
    y += kControlHeight + kHintGap;
    // The folder hint hugs the buttons (rule 2).
    int folder_width = width;
    if (content_.has_folder) {
      const int cw = change_->PreferredWidth();
      place(change_, right - cw, y, cw, kControlHeight);
      folder_width -= cw + kButtonGap;
    }
    place(folder_, left, y, folder_width, kControlHeight);
    y += kControlHeight;
    if (!content_.status.empty()) {
      const int h = status_->GetHeightForWidth(width);
      place(status_, left, y, width, h);
      y += h;
    } else {
      place(status_, left, y, width, 0);
    }

    if (content_.has_baseline) {
      y += kGroupGap;
      int bx = right;
      for (SheetButton* button : {compare_.get(), after_.get(), before_.get()}) {
        const int w = button->PreferredWidth();
        bx -= w;
        place(button, bx, y, w, kControlHeight);
        bx -= button == compare_.get() ? kButtonGap * 2 : kHintGap;
      }
      place(diff_title_, left, y, bx - left, kControlHeight);
      y += kControlHeight + kLineGap;
      const int h = summary_->GetHeightForWidth(width);
      place(summary_, left, y, width, h);
      y += h;
      for (views::View* row : rows_) {
        const int rh = row->GetHeightForWidth(width);
        place(row, left, y + kHintGap, width, rh);
        y += rh + kHintGap;
      }
      const int shot_height = shot_->HeightForWidth(width);
      if (shot_height > 0) {
        y += kLineGap;
        place(shot_, left, y, width, shot_height);
        y += shot_height;
      }
    }
    return y + kPanelPadding - kShadowInsets.top();
  }

  Delegate delegate_;
  Content content_;
  raw_ptr<SheetLabel> title_ = nullptr;
  raw_ptr<CloseButton> close_ = nullptr;
  raw_ptr<SheetLabel> target_ = nullptr;
  raw_ptr<NoteField> note_ = nullptr;
  raw_ptr<SheetButton> copy_ = nullptr;
  raw_ptr<SheetButton> save_ = nullptr;
  raw_ptr<SheetButton> keep_ = nullptr;
  raw_ptr<SheetLabel> folder_ = nullptr;
  raw_ptr<SheetButton> change_ = nullptr;
  raw_ptr<SheetLabel> status_ = nullptr;
  raw_ptr<SheetLabel> diff_title_ = nullptr;
  raw_ptr<SheetButton> before_ = nullptr;
  raw_ptr<SheetButton> after_ = nullptr;
  raw_ptr<SheetButton> compare_ = nullptr;
  raw_ptr<SheetLabel> summary_ = nullptr;
  raw_ptr<ShotView> shot_ = nullptr;
  std::vector<raw_ptr<views::View>> rows_;
};

BEGIN_METADATA(HandoffSheet)
END_METADATA

std::u16string FolderLabel(const std::string& path) {
  if (path.empty()) {
    return u"Save to Folder asks once per site, then writes "
           u".ramosus/handoff there";
  }
  return u"Folder: " +
         base::UTF8ToUTF16(base::FilePath::FromUTF8Unsafe(path)
                               .BaseName()
                               .AsUTF8Unsafe()) +
         u"/.ramosus/handoff";
}

std::u16string ChangeRow(const handoff::Change& change) {
  std::string text = change.key + " — " + handoff::KindName(change.kind);
  if (change.kind == handoff::ChangeKind::kAdded) {
    text += ": " + change.after_text;
  } else if (change.kind != handoff::ChangeKind::kRemoved) {
    text += ": " + change.before_text + " → " + change.after_text;
  }
  return base::UTF8ToUTF16(text);
}

}  // namespace

// --- Public functions -------------------------------------------------------------

void WatchHandoff(StudioSession* session) {
  if (!session || !session->web_contents() || !StudioEnabled()) {
    return;
  }
  HandoffController::GetOrCreateForWebContents(session->web_contents())
      ->Bind(session);
}

void RequestSendToAgent(content::WebContents* contents) {
  if (!contents || !StudioEnabled() || !IsStudioOn(contents)) {
    return;
  }
  HandoffController::GetOrCreateForWebContents(contents)->RequestOpen();
}

// --- StudioHandoff ----------------------------------------------------------------

class StudioHandoff::Impl {
 public:
  explicit Impl(BrowserView* browser_view) : browser_view_(browser_view) {}
  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;
  ~Impl() = default;

  void Update(StudioSession* session,
              views::WebView* web_view,
              const gfx::Rect& toolbar) {
    StudioSession* live = StudioEnabled() && session && session->attached() &&
                                  session->web_contents()
                              ? session
                              : nullptr;
    HandoffController* controller =
        live ? HandoffController::GetOrCreateForWebContents(
                   live->web_contents())
             : nullptr;
    if (controller) {
      controller->Bind(live);
    }
    // The sheet belongs to the tab it was opened for.
    if (!live || !session_ || session_.get() != live) {
      Hide();
    }
    session_ = live ? live->GetWeakPtr() : nullptr;
    web_view_.SetView(web_view);
    toolbar_ = toolbar;
    if (controller != controller_.get()) {
      controller_ = controller ? controller->GetWeakPtr() : nullptr;
      show_after_ = false;
      controller_changed_ =
          controller ? controller->AddChangedCallback(base::BindRepeating(
                           &Impl::Render, base::Unretained(this)))
                     : base::CallbackListSubscription();
      controller_open_ =
          controller ? controller->AddOpenCallback(base::BindRepeating(
                           &Impl::Show, base::Unretained(this)))
                     : base::CallbackListSubscription();
    }
    Render();
  }

  void ToggleSheet() {
    if (overlay_ && overlay_->IsVisible()) {
      Hide();
    } else {
      Show();
    }
  }

 private:
  HandoffSheet* sheet() {
    return overlay_ ? static_cast<HandoffSheet*>(overlay_->contents())
                    : nullptr;
  }

  content::WebContents* contents() {
    return session_ ? session_->web_contents() : nullptr;
  }

  Profile* profile() {
    content::WebContents* web = contents();
    return web ? Profile::FromBrowserContext(web->GetBrowserContext())
               : nullptr;
  }

  std::string OriginKey() {
    content::WebContents* web = contents();
    return web ? url::Origin::Create(web->GetLastCommittedURL()).Serialize()
               : std::string();
  }

  void Show() {
    if (!session_ || !controller_) {
      return;
    }
    if (!overlay_) {
      HandoffSheet::Delegate delegate;
      delegate.copy = base::BindRepeating(&Impl::OnCopy, base::Unretained(this));
      delegate.save = base::BindRepeating(&Impl::OnSave, base::Unretained(this));
      delegate.keep = base::BindRepeating(&Impl::OnKeep, base::Unretained(this));
      delegate.change_folder =
          base::BindRepeating(&Impl::OnChangeFolder, base::Unretained(this));
      delegate.compare =
          base::BindRepeating(&Impl::OnCompare, base::Unretained(this));
      delegate.show_shot =
          base::BindRepeating(&Impl::OnShowShot, base::Unretained(this));
      delegate.close = base::BindRepeating(&Impl::Hide, base::Unretained(this));
      overlay_ = std::make_unique<Overlay>(
          browser_view_, std::make_unique<HandoffSheet>(std::move(delegate)),
          "RamosusStudioHandoff", Overlay::Layer::kPageContent);
    }
    status_.clear();
    visible_ = true;
    // The folder is read from Ramosus's settings file, which loads once.
    if (Profile* p = profile()) {
      WhenMoriSettingsLoaded(p, base::BindOnce(&Impl::Render,
                                               weak_factory_.GetWeakPtr()));
    }
    Render();
    if (HandoffSheet* panel = sheet()) {
      panel->FocusNote();
    }
  }

  void Hide() {
    visible_ = false;
    if (overlay_) {
      overlay_->Hide();
    }
  }

  void Render() {
    HandoffSheet* panel = sheet();
    HandoffController* controller = controller_.get();
    views::View* web_view = web_view_.view();
    if (!visible_ || !panel || !controller || !session_ || !web_view ||
        !web_view->GetWidget() || !web_view->IsDrawn()) {
      if (overlay_) {
        overlay_->Hide();
      }
      return;
    }
    HandoffSheet::Content content;
    content.busy = controller->capturing() || writing_;
    std::optional<InspectorSelection> selection =
        InspectorSelectionFor(contents());
    if (selection) {
      std::string target = selection->tag.empty() ? selection->selector
                                                  : selection->tag;
      if (!selection->source.empty()) {
        target += "  ·  " + selection->source;
      }
      content.target = base::UTF8ToUTF16(target);
    } else {
      content.target =
          u"No element selected: the page is sent as it is. Pick one in "
          u"Design mode to include it.";
    }
    const std::string folder =
        profile() ? StudioProjectFolder(profile(), OriginKey()) : std::string();
    content.has_folder = !folder.empty();
    content.folder = FolderLabel(folder);
    content.status = content.busy && status_.empty()
                         ? std::u16string(u"Collecting…")
                         : status_;
    if (const std::optional<Snapshot>& before = controller->baseline()) {
      content.has_baseline = true;
      content.has_after = controller->after().has_value();
      if (!content.has_after) {
        show_after_ = false;
      }
      content.show_after = show_after_;
      if (!controller->compared()) {
        content.summary =
            u"Kept the layout of the last handoff. Save your code: Studio "
            u"compares after the reload or Vite hot update, or press Compare.";
      } else if (controller->element_missing()) {
        content.summary = u"The handed-off element is gone after the update.";
      } else {
        content.summary = base::UTF8ToUTF16(
            handoff::SummaryText(handoff::Summarize(controller->changes())));
      }
      const std::vector<handoff::Change>& changes = controller->changes();
      for (size_t i = 0; i < changes.size() && i < kShownChanges; ++i) {
        content.rows.push_back(ChangeRow(changes[i]));
      }
      if (changes.size() > kShownChanges) {
        content.rows.push_back(base::UTF8ToUTF16(base::StringPrintf(
            "+%zu more", changes.size() - kShownChanges)));
      }
      const std::vector<uint8_t>& png =
          show_after_ && controller->after() ? controller->after()->png
                                             : before->png;
      if (!png.empty()) {
        // Studio's own capture, encoded by the browser (page_handler.cc).
        // Decoded once per snapshot and side, not on every update.
        const std::pair<int, bool> key(controller->snapshot_generation(),
                                       show_after_);
        if (key != shot_key_ || shot_controller_.get() != controller) {
          shot_key_ = key;
          shot_controller_ = controller->GetWeakPtr();
          shot_ = gfx::Image::CreateFrom1xPNGBytes(png).AsImageSkia();
        }
        content.shot = shot_;
        content.shot_name =
            show_after_ ? u"Screenshot after the update"
                        : u"Screenshot at the handoff";
      }
    }
    panel->SetContent(std::move(content));

    // Below the toolbar's end (Send to Agent), kept inside the page.
    const gfx::Rect page = views::View::ConvertRectToTarget(
        web_view, browser_view_, web_view->GetLocalBounds());
    const gfx::Size size = panel->PreferredOverlaySize();
    const int anchor_right = toolbar_.IsEmpty() ? page.right() - kEdgeInset
                                                : toolbar_.right() - kEdgeInset;
    const int top = toolbar_.IsEmpty() ? page.y() + kEdgeInset
                                       : toolbar_.bottom() + kAnchorGap;
    int x = anchor_right - kSheetWidth - kShadowInsets.left();
    x = std::clamp(x, 0, std::max(0, browser_view_->width() - size.width()));
    const int y = top - kShadowInsets.top();
    overlay_->Show(gfx::Rect(x, y, size.width(), size.height()));
  }

  void SetStatus(std::u16string status) {
    status_ = std::move(status);
    Render();
  }

  BrowserWindowInterface* browser() { return browser_view_->browser(); }

  // --- Actions ---

  void OnCopy() {
    HandoffSheet* panel = sheet();
    if (!controller_ || !panel || controller_->capturing() || writing_) {
      return;
    }
    status_.clear();
    controller_->BuildBundle(
        panel->note(),
        base::BindOnce(&Impl::OnBundleForCopy, weak_factory_.GetWeakPtr()));
  }

  void OnBundleForCopy(std::optional<handoff::Bundle> bundle,
                       std::vector<uint8_t> png) {
    if (!bundle) {
      SetStatus(u"Couldn't read the page. Try again after it loads.");
      return;
    }
    writing_ = true;
    Render();
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, kFileTraits,
        base::BindOnce(&WriteTempScreenshot, HandoffStem(base::Time::Now()),
                       std::move(png)),
        base::BindOnce(&Impl::OnTempScreenshot, weak_factory_.GetWeakPtr(),
                       std::move(*bundle)));
  }

  void OnTempScreenshot(handoff::Bundle bundle, base::FilePath screenshot) {
    writing_ = false;
    bundle.screenshot_path = screenshot.AsUTF8Unsafe();
    // ToMarkdown sanitises once more; only then does it reach the clipboard.
    const std::string markdown = handoff::ToMarkdown(bundle);
    ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
        .WriteText(base::UTF8ToUTF16(markdown));
    if (BrowserWindowInterface* window = browser()) {
      ShowToast(window,
                screenshot.empty()
                    ? std::u16string(u"Copied for Agent")
                    : u"Copied for Agent · screenshot in " +
                          base::UTF8ToUTF16(screenshot.BaseName().AsUTF8Unsafe()),
                "copy");
    }
    if (HandoffSheet* panel = sheet()) {
      panel->ClearNote();
    }
    Hide();
  }

  void OnSave() {
    HandoffSheet* panel = sheet();
    Profile* p = profile();
    if (!controller_ || !panel || !p || controller_->capturing() || writing_) {
      return;
    }
    WhenMoriSettingsLoaded(
        p, base::BindOnce(&Impl::SaveWithFolder, weak_factory_.GetWeakPtr(),
                          OriginKey(), panel->note()));
  }

  void SaveWithFolder(std::string origin, std::u16string note) {
    Profile* p = profile();
    if (!p || origin != OriginKey()) {
      return;
    }
    const std::string folder = StudioProjectFolder(p, origin);
    if (folder.empty()) {
      ChooseFolder(origin, std::move(note), /*then_save=*/true);
      return;
    }
    if (!controller_) {
      return;
    }
    // The capture takes several round trips; the tab may change meanwhile.
    // The result belongs to the controller (tab) that captured it.
    controller_->BuildBundle(
        std::move(note),
        base::BindOnce(&Impl::OnBundleForFolder, weak_factory_.GetWeakPtr(),
                       controller_, base::FilePath::FromUTF8Unsafe(folder)));
  }

  void ChooseFolder(std::string origin, std::u16string note, bool then_save) {
    BrowserWindowInterface* window = browser();
    content::WebContents* web = contents();
    Profile* p = profile();
    if (!window || !web || !p) {
      return;
    }
    const std::string current = StudioProjectFolder(p, origin);
    FolderDialog::Run(
        window, web, base::FilePath::FromUTF8Unsafe(current),
        base::BindOnce(&Impl::OnFolderChosen, weak_factory_.GetWeakPtr(),
                       std::move(origin), std::move(note), then_save));
  }

  void OnFolderChosen(std::string origin,
                      std::u16string note,
                      bool then_save,
                      base::FilePath folder) {
    Profile* p = profile();
    if (!p || folder.empty() || !folder.IsAbsolute()) {
      return;
    }
    SetStudioProjectFolder(p, origin, folder.AsUTF8Unsafe());
    Render();
    if (then_save && origin == OriginKey()) {
      SaveWithFolder(std::move(origin), std::move(note));
    }
  }

  void OnBundleForFolder(base::WeakPtr<HandoffController> origin,
                         base::FilePath folder,
                         std::optional<handoff::Bundle> bundle,
                         std::vector<uint8_t> png) {
    if (!bundle) {
      SetStatus(u"Couldn't read the page. Try again after it loads.");
      return;
    }
    writing_ = true;
    Render();
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, kFileTraits,
        base::BindOnce(&WriteToProjectFolder, std::move(folder),
                       HandoffStem(base::Time::Now()), std::move(*bundle),
                       std::move(png)),
        base::BindOnce(&Impl::OnSaved, weak_factory_.GetWeakPtr(),
                       std::move(origin)));
  }

  void OnSaved(base::WeakPtr<HandoffController> origin, FolderResult result) {
    writing_ = false;
    if (!result.ok) {
      SetStatus(base::UTF8ToUTF16(result.error));
      return;
    }
    // The tab the handoff was captured on, even if another is active now.
    if (origin) {
      origin->set_last_saved(result.markdown);
    }
    if (BrowserWindowInterface* window = browser()) {
      // Claude Code and other agents take the file's path.
      ShowToastWithAction(
          window,
          u"Saved .ramosus/handoff/" +
              base::UTF8ToUTF16(result.markdown.BaseName().AsUTF8Unsafe()),
          "folder", u"Copy Path",
          base::BindOnce(
              [](base::FilePath path) {
                ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
                    .WriteText(base::UTF8ToUTF16(path.AsUTF8Unsafe()));
              },
              result.markdown));
    }
    if (HandoffSheet* panel = sheet()) {
      panel->ClearNote();
    }
    Hide();
  }

  void OnChangeFolder() {
    ChooseFolder(OriginKey(), std::u16string(), /*then_save=*/false);
  }

  // Session Memory: the handoff's summary as Evidence in the tab's Activity
  // (existing Activities and Evidence; no new schema).
  void OnKeep() {
    HandoffSheet* panel = sheet();
    BrowserWindowInterface* window = browser();
    if (!controller_ || !panel || !window || controller_->capturing() ||
        writing_) {
      return;
    }
    if (!WorkspaceService::IsEnabledFor(profile())) {
      ShowToast(window,
                u"Keep in Activity needs Activities (RamosusWorkspace)",
                "layers");
      return;
    }
    controller_->BuildBundle(
        panel->note(),
        base::BindOnce(&Impl::OnBundleForKeep, weak_factory_.GetWeakPtr(),
                       controller_, OriginKey()));
  }

  // `origin` / `origin_key`: the tab (and its origin) the capture started
  // on. contents() follows the active tab, so a capture that finishes after
  // a tab switch or a navigation would otherwise land in the wrong
  // Activity; it is dropped instead.
  void OnBundleForKeep(base::WeakPtr<HandoffController> origin,
                       std::string origin_key,
                       std::optional<handoff::Bundle> bundle,
                       std::vector<uint8_t> png) {
    BrowserWindowInterface* window = browser();
    content::WebContents* web = contents();
    if (!origin || origin.get() != controller_.get() ||
        origin_key != OriginKey()) {
      if (window) {
        ShowToast(window, u"Not kept: the tab changed while Studio read it",
                  "layers");
      }
      return;
    }
    if (!bundle || !window || !web) {
      SetStatus(u"Couldn't read the page. Try again after it loads.");
      return;
    }
    std::string quote = "Ramosus Studio handoff: " +
                        (bundle->user_note.empty() ? std::string("(no note)")
                                                   : bundle->user_note);
    if (!bundle->selector.empty()) {
      quote += " · Element " + bundle->selector;
    }
    if (!bundle->source_candidates.empty()) {
      quote += " · Source " + handoff::SourceText(bundle->source_candidates[0]);
    }
    size_t failed = 0;
    for (const handoff::NetworkEntry& entry : bundle->network) {
      failed += handoff::FailedRequest(entry) ? 1 : 0;
    }
    quote += base::StringPrintf(" · %zu console errors, %zu failed requests",
                                bundle->console.size(), failed);
    if (!bundle->css_overrides.empty()) {
      quote += " · Overrides:";
      for (const handoff::CssOverride& item : bundle->css_overrides) {
        quote += " " + item.selector + " { " + item.property + ": " +
                 item.after + " }";
      }
    }
    if (!origin->last_saved().empty()) {
      quote += " · Last saved handoff " + origin->last_saved().AsUTF8Unsafe();
    }
    const std::u16string text =
        base::UTF8ToUTF16(workspace::CleanQuote(handoff::CleanText(quote)));
    // The page as the bundle has it: secrets in the query are gone.
    const GURL page(bundle->page_url);
    if (EvidenceTarget(window, web)) {
      KeepAsEvidence(window, web, text, page);
    } else {
      KeepAsEvidenceInNewActivity(window, web, text, page);
    }
    if (HandoffSheet* panel = sheet()) {
      panel->ClearNote();
    }
    Hide();
  }

  void OnCompare() {
    if (controller_) {
      controller_->Compare();
    }
  }

  void OnShowShot(bool after) {
    show_after_ = after;
    Render();
  }

  raw_ptr<BrowserView> browser_view_;
  views::ViewTracker web_view_;
  gfx::Rect toolbar_;
  base::WeakPtr<StudioSession> session_;
  base::WeakPtr<HandoffController> controller_;
  base::CallbackListSubscription controller_changed_;
  base::CallbackListSubscription controller_open_;
  bool visible_ = false;
  bool writing_ = false;
  bool show_after_ = false;
  std::u16string status_;
  std::pair<int, bool> shot_key_{-1, false};
  base::WeakPtr<HandoffController> shot_controller_;
  gfx::ImageSkia shot_;
  // The overlay's views call back into this Impl (unretained), so it is
  // destroyed before the rest of it (members are destroyed in reverse).
  std::unique_ptr<Overlay> overlay_;
  base::WeakPtrFactory<Impl> weak_factory_{this};
};

StudioHandoff::StudioHandoff(BrowserView* browser_view)
    : impl_(std::make_unique<Impl>(browser_view)) {}

StudioHandoff::~StudioHandoff() = default;

void StudioHandoff::Update(StudioSession* session,
                           views::WebView* web_view,
                           const gfx::Rect& toolbar) {
  impl_->Update(session, web_view, toolbar);
}

void StudioHandoff::ToggleSheet() {
  impl_->ToggleSheet();
}

}  // namespace mori::studio

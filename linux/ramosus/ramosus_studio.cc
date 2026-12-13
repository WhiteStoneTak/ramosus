// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_studio.h"

#include <algorithm>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/scoped_multi_source_observation.h"
#include "base/strings/string_view_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/supports_user_data.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/devtools/devtools_availability_checker.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/url_constants.h"
#include "chrome/browser/ui/views/ramosus/ramosus_film.h"
#include "chrome/browser/ui/views/ramosus/ramosus_glass.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_layout.h"
#include "chrome/browser/ui/views/ramosus/ramosus_link_routing_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_overlay.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio_handoff.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio_inspector.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio_why.h"
#include "chrome/browser/ui/views/ramosus/ramosus_style.h"
#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"
#include "chrome/browser/ui/views/ramosus/ramosus_typography.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/devtools_agent_host_client.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "content/public/common/url_constants.h"
#include "third_party/skia/include/core/SkPath.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/class_property.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/url_constants.h"

namespace mori::studio {

namespace {

// JSON-RPC's "server error" range, which CDP uses for its own failures.
constexpr int kDetachedErrorCode = -32000;

base::DictValue ErrorAnswer(std::string_view message) {
  base::DictValue error;
  error.Set("code", kDetachedErrorCode);
  error.Set("message", message);
  base::DictValue answer;
  answer.Set("error", std::move(error));
  return answer;
}

void PostAnswer(CdpCallback callback, base::DictValue answer) {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(std::move(callback), std::move(answer)));
}

Profile* ProfileOf(content::WebContents* contents) {
  return contents ? Profile::FromBrowserContext(contents->GetBrowserContext())
                  : nullptr;
}

// What this run of the browser remembers per profile: private-network
// origins the user said yes to, and those already offered (spec section 2:
// "once"). Not saved: the next run offers again.
class ProfileMemory : public base::SupportsUserData::Data {
 public:
  static ProfileMemory* For(Profile* profile) {
    static const char kKey[] = "ramosus_studio_memory";
    auto* memory = static_cast<ProfileMemory*>(profile->GetUserData(kKey));
    if (!memory) {
      auto created = std::make_unique<ProfileMemory>();
      memory = created.get();
      profile->SetUserData(kKey, std::move(created));
    }
    return memory;
  }

  std::set<url::Origin> accepted;
  std::set<url::Origin> offered;
};

}  // namespace

bool StudioEnabled() {
  return base::FeatureList::IsEnabled(kRamosusStudio);
}

TargetRules RulesFor(Profile* profile) {
  return TargetRules();
}

bool IsCdpError(const base::DictValue& result_or_error) {
  return result_or_error.FindDict("error") != nullptr;
}

// --- StudioSession ----------------------------------------------------------

// The in-process DevTools client. It claims no privilege: Chromium's
// defaults for these hooks are permissive (true), so every one is overridden
// here. Studio never opens a remote debugging port or pipe.
class StudioSession::Client : public content::DevToolsAgentHostClient {
 public:
  explicit Client(StudioSession* session) : session_(session) {}
  Client(const Client&) = delete;
  Client& operator=(const Client&) = delete;
  ~Client() override = default;

  // content::DevToolsAgentHostClient:
  void DispatchProtocolMessage(content::DevToolsAgentHost* agent_host,
                               base::span<const uint8_t> message) override {
    session_->OnClientMessage(std::string(base::as_string_view(message)));
  }
  void AgentHostClosed(content::DevToolsAgentHost* agent_host) override {
    session_->OnClientHostClosed();
  }
  // Re-checks the Studio target decision on every navigation the host
  // checks; a page that is not a Studio target detaches the client.
  bool MayAttachToURL(const GURL& url, bool is_webui) override {
    return !is_webui && session_->may_attach_ &&
           session_->may_attach_.Run(url, is_webui);
  }
  // Only the frames of Studio's own tab.
  bool MayAttachToRenderFrameHost(
      content::RenderFrameHost* render_frame_host) override {
    return render_frame_host && session_->web_contents_ &&
           content::WebContents::FromRenderFrameHost(render_frame_host) ==
               session_->web_contents_;
  }
  bool IsTrusted() override { return false; }
  bool MayReadLocalFiles() override { return false; }
  bool MayWriteLocalFiles() override { return false; }
  bool AllowUnsafeOperations() override { return false; }
  bool UsesBinaryProtocol() override { return false; }
  std::string GetTypeForMetrics() override { return "Other"; }

 private:
  raw_ptr<StudioSession> session_;
};

StudioSession::StudioSession(content::WebContents* contents,
                             MayAttachCallback may_attach,
                             base::OnceClosure on_closed)
    : web_contents_(contents),
      may_attach_(std::move(may_attach)),
      on_closed_(std::move(on_closed)),
      client_(std::make_unique<Client>(this)) {}

StudioSession::~StudioSession() {
  Shutdown();
}

bool StudioSession::Start() {
  if (shut_down_ || attached_ || !web_contents_) {
    return attached_;
  }
  agent_host_ = content::DevToolsAgentHost::GetOrCreateFor(web_contents_);
  if (!agent_host_ || !agent_host_->AttachClient(client_.get())) {
    agent_host_ = nullptr;
    return false;
  }
  attached_ = true;
  // ST0 needs only the issue counts. Both domains replay what the page
  // buffered before Studio attached, so the counts cover the whole document.
  Send("Runtime.enable", base::DictValue(), base::DoNothing());
  Send("Log.enable", base::DictValue(), base::DoNothing());
  return true;
}

void StudioSession::Shutdown() {
  if (shut_down_) {
    return;
  }
  shut_down_ = true;
  // Still attached: observers can send their last clean-up commands.
  will_shutdown_callbacks_.Notify();
  // Nothing posted for this session runs from now on.
  weak_factory_.InvalidateWeakPtrs();
  if (attached_ && agent_host_) {
    agent_host_->DetachClient(client_.get());
  }
  attached_ = false;
  agent_host_ = nullptr;
  web_contents_ = nullptr;
  FailPending("Ramosus Studio session closed");
  on_closed_.Reset();
}

void StudioSession::Send(const std::string& method,
                         base::DictValue params,
                         CdpCallback callback) {
  if (!attached_ || !agent_host_) {
    PostAnswer(std::move(callback),
               ErrorAnswer("Ramosus Studio session is not attached"));
    return;
  }
  const int id = next_id_++;
  base::DictValue request;
  request.Set("id", id);
  request.Set("method", method);
  request.Set("params", std::move(params));
  std::optional<std::string> json = base::WriteJson(request);
  if (!json) {
    PostAnswer(std::move(callback), ErrorAnswer("Unserializable params"));
    return;
  }
  pending_.emplace(id, std::move(callback));
  agent_host_->DispatchProtocolMessage(client_.get(),
                                       base::as_byte_span(*json));
}

base::CallbackListSubscription StudioSession::AddEventObserver(
    CdpEventCallback callback) {
  return event_callbacks_.Add(std::move(callback));
}

base::CallbackListSubscription StudioSession::AddEventObserver(
    std::string method,
    CdpEventCallback callback) {
  return event_callbacks_.Add(base::BindRepeating(
      [](const std::string& wanted, const CdpEventCallback& callback,
         const std::string& method, const base::DictValue& params) {
        if (method == wanted) {
          callback.Run(method, params);
        }
      },
      std::move(method), std::move(callback)));
}

base::CallbackListSubscription StudioSession::AddChangedCallback(
    base::RepeatingClosure callback) {
  return changed_callbacks_.Add(std::move(callback));
}

base::CallbackListSubscription StudioSession::AddWillShutdownCallback(
    base::OnceClosure callback) {
  return will_shutdown_callbacks_.Add(std::move(callback));
}

void StudioSession::ResetCounts() {
  if (errors_ == 0 && warnings_ == 0) {
    return;
  }
  errors_ = 0;
  warnings_ = 0;
  NotifyChanged();
}

void StudioSession::SetMode(Mode mode) {
  if (mode_ == mode) {
    return;
  }
  mode_ = mode;
  NotifyChanged();
}

void StudioSession::OnClientMessage(std::string message) {
  // The host may call in from inside Send() (errors are answered at once)
  // or from inside its own navigation handling; handle it on a clean stack.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&StudioSession::HandleMessage,
                                weak_factory_.GetWeakPtr(),
                                std::move(message)));
}

void StudioSession::OnClientHostClosed() {
  // The host has already dropped the client (navigation away from a
  // target, the tab's frame tree going away, DevTools policy).
  attached_ = false;
  agent_host_ = nullptr;
  FailPending("Ramosus Studio session detached");
  if (on_closed_) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, std::move(on_closed_));
  }
}

void StudioSession::HandleMessage(const std::string& message) {
  std::optional<base::DictValue> dict =
      base::JSONReader::ReadDict(message, base::JSON_PARSE_RFC);
  if (!dict) {
    return;
  }
  if (std::optional<int> id = dict->FindInt("id")) {
    auto it = pending_.find(*id);
    if (it == pending_.end()) {
      return;
    }
    CdpCallback callback = std::move(it->second);
    pending_.erase(it);
    if (base::DictValue* error = dict->FindDict("error")) {
      base::DictValue answer;
      answer.Set("error", std::move(*error));
      std::move(callback).Run(std::move(answer));
    } else if (base::DictValue* result = dict->FindDict("result")) {
      std::move(callback).Run(std::move(*result));
    } else {
      std::move(callback).Run(base::DictValue());
    }
    return;
  }
  const std::string* method = dict->FindString("method");
  if (!method) {
    return;
  }
  base::DictValue params;
  if (base::DictValue* found = dict->FindDict("params")) {
    params = std::move(*found);
  }
  const std::string method_name = *method;
  base::WeakPtr<StudioSession> alive = weak_factory_.GetWeakPtr();
  CountEvent(method_name, params);
  if (!alive) {
    return;
  }
  // The session is destroyed only in a later task (see StudioTabHelper), so
  // the list outlives this call even if an observer turns Studio off.
  event_callbacks_.Notify(method_name, params);
}

void StudioSession::CountEvent(const std::string& method,
                               const base::DictValue& params) {
  int errors = errors_;
  int warnings = warnings_;
  if (method == "Runtime.exceptionThrown") {
    ++errors;
  } else if (method == "Runtime.exceptionRevoked") {
    // An unhandled rejection that got a handler later.
    errors = std::max(0, errors - 1);
  } else if (method == "Runtime.consoleAPICalled") {
    const std::string* type = params.FindString("type");
    if (type && (*type == "error" || *type == "assert")) {
      ++errors;
    } else if (type && *type == "warning") {
      ++warnings;
    }
  } else if (method == "Log.entryAdded") {
    // Log entries never repeat console API calls (Log.pdl has no
    // console-api source), so nothing is counted twice.
    const base::DictValue* entry = params.FindDict("entry");
    const std::string* level = entry ? entry->FindString("level") : nullptr;
    if (level && *level == "error") {
      ++errors;
    } else if (level && *level == "warning") {
      ++warnings;
    }
  } else if (method == "Runtime.executionContextsCleared") {
    // A new document in the main frame.
    errors = 0;
    warnings = 0;
  }
  if (errors != errors_ || warnings != warnings_) {
    errors_ = errors;
    warnings_ = warnings;
    NotifyChanged();
  }
}

void StudioSession::FailPending(std::string_view message) {
  std::map<int, CdpCallback> pending;
  pending.swap(pending_);
  for (auto& [id, callback] : pending) {
    PostAnswer(std::move(callback), ErrorAnswer(message));
  }
}

void StudioSession::NotifyChanged() {
  if (!shut_down_) {
    changed_callbacks_.Notify();
  }
}

// --- Per tab ----------------------------------------------------------------

namespace {

// Schemes a Studio tab's frames are never allowed to load while Studio is
// attached: local files and Chromium's own privileged pages. Everything else
// a web page can embed (http(s), about:, data:, blob:, an extension's or a
// custom scheme's iframe) is the page's business.
bool PrivilegedScheme(const GURL& url) {
  return url.SchemeIs(url::kFileScheme) ||
         url.SchemeIs(url::kFileSystemScheme) ||
         url.SchemeIs(content::kChromeUIScheme) ||
         url.SchemeIs(content::kChromeUIUntrustedScheme) ||
         url.SchemeIs(content::kChromeDevToolsScheme) ||
         url.SchemeIs(chrome::kChromeSearchScheme);
}

// When the DevTools host closes Studio's session itself, the session's
// will-shutdown callbacks run only after the detach, so the inspector cannot
// empty its stylesheet, and inspector stylesheets belong to the document,
// not to the session (STUDIO_SPEC 7: temporary changes disappear when Studio
// turns off). This attaches once more, finds the document's inspector
// stylesheets that start with Studio's marker (one the user's own DevTools
// made is left alone), empties them, and detaches. Best effort: if the host
// refuses, the overrides last until the next document, as before.
class StaleSheetSweeper {
 public:
  StaleSheetSweeper(content::WebContents* contents,
                    StudioSession::MayAttachCallback may_attach,
                    base::OnceClosure done)
      : done_(std::move(done)) {
    session_ = std::make_unique<StudioSession>(
        contents, std::move(may_attach),
        base::BindOnce(&StaleSheetSweeper::Finish,
                       weak_factory_.GetWeakPtr()));
  }
  StaleSheetSweeper(const StaleSheetSweeper&) = delete;
  StaleSheetSweeper& operator=(const StaleSheetSweeper&) = delete;
  ~StaleSheetSweeper() { Stop(); }

  // Detaches and stops every callback; the sweeper may then be deleted in
  // a later task. Idempotent.
  void Stop() {
    weak_factory_.InvalidateWeakPtrs();
    timeout_.Stop();
    done_.Reset();
    session_->Shutdown();
  }

  void Start() {
    if (!session_->Start()) {
      Finish();
      return;
    }
    added_ = session_->AddEventObserver(
        "CSS.styleSheetAdded",
        base::BindRepeating(&StaleSheetSweeper::OnSheetAdded,
                            weak_factory_.GetWeakPtr()));
    // CSS.enable reports every stylesheet the document already has before
    // it answers; the session hands both over in order.
    session_->Send("DOM.enable", base::DictValue(), base::DoNothing());
    session_->Send("CSS.enable", base::DictValue(),
                   base::BindOnce(&StaleSheetSweeper::OnEnabled,
                                  weak_factory_.GetWeakPtr()));
    timeout_.Start(FROM_HERE, base::Seconds(5),
                   base::BindOnce(&StaleSheetSweeper::Finish,
                                  weak_factory_.GetWeakPtr()));
  }

 private:
  void OnSheetAdded(const std::string& method, const base::DictValue& params) {
    if (enabled_) {
      return;  // Only the sheets that were there when the sweep began.
    }
    const base::DictValue* header = params.FindDict("header");
    const std::string* origin = header ? header->FindString("origin") : nullptr;
    const std::string* id =
        header ? header->FindString("styleSheetId") : nullptr;
    if (!origin || *origin != "inspector" || !id) {
      return;
    }
    ++outstanding_;
    session_->Send("CSS.getStyleSheetText",
                   base::DictValue().Set("styleSheetId", *id),
                   base::BindOnce(&StaleSheetSweeper::OnText,
                                  weak_factory_.GetWeakPtr(), *id));
  }

  void OnText(const std::string& id, base::DictValue result) {
    const std::string* text = result.FindString("text");
    if (!IsCdpError(result) && text &&
        text->starts_with(inspector::kStyleSheetMarker)) {
      ++outstanding_;
      session_->Send("CSS.setStyleSheetText",
                     base::DictValue()
                         .Set("styleSheetId", id)
                         .Set("text", std::string()),
                     base::BindOnce(&StaleSheetSweeper::OnStepDone,
                                    weak_factory_.GetWeakPtr()));
    }
    OnStepDone(base::DictValue());
  }

  void OnEnabled(base::DictValue result) {
    enabled_ = true;
    MaybeFinish();
  }

  void OnStepDone(base::DictValue result) {
    --outstanding_;
    MaybeFinish();
  }

  void MaybeFinish() {
    if (enabled_ && outstanding_ == 0) {
      Finish();
    }
  }

  void Finish() {
    timeout_.Stop();
    if (done_) {
      std::move(done_).Run();
    }
  }

  std::unique_ptr<StudioSession> session_;
  base::OnceClosure done_;
  base::CallbackListSubscription added_;
  base::OneShotTimer timeout_;
  bool enabled_ = false;
  int outstanding_ = 0;
  base::WeakPtrFactory<StaleSheetSweeper> weak_factory_{this};
};

// Decides whether its tab is a Studio tab and owns the tab's session.
class StudioTabHelper : public content::WebContentsObserver,
                        public content::WebContentsUserData<StudioTabHelper> {
 public:
  ~StudioTabHelper() override {
    DropSession();
    DropSweeper();
  }

  StudioSession* session() { return session_.get(); }

  base::CallbackListSubscription AddChangedCallback(
      base::RepeatingClosure callback) {
    return changed_callbacks_.Add(std::move(callback));
  }

  base::WeakPtr<StudioTabHelper> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

  // Turned on or off by hand for the current origin.
  void SetManual(bool on) {
    const GURL& url = web_contents()->GetLastCommittedURL();
    if (!url.SchemeIsHTTPOrHTTPS()) {
      return;
    }
    const url::Origin origin = url::Origin::Create(url);
    if (on) {
      manual_on_ = origin;
      manual_off_.reset();
    } else {
      manual_off_ = origin;
      manual_on_.reset();
    }
    refused_.reset();
    Update();
  }

  // The tab's window may now show a Space with a different Developer Mode
  // (a Space switch, the switch flipped, the tab moved to another window):
  // re-evaluates only when that changed.
  void RefreshSpaceMode() {
    if (InDeveloperSpace() != developer_space_) {
      Update();
    }
  }

  // Re-evaluates the committed page (also on window attach).
  void Update() {
    developer_space_ = InDeveloperSpace();
    const GURL& url = web_contents()->GetLastCommittedURL();
    const bool want =
        ShouldBeOn(url) &&
        !(refused_ && refused_->IsSameOriginWith(url::Origin::Create(url)));
    if (!want) {
      DropSession();
    } else if (!session_) {
      // The new session's inspector starts from nothing; a sweep still
      // running could only race it.
      DropSweeper();
      auto session = std::make_unique<StudioSession>(
          web_contents(),
          // The helper owns the session, which owns the client asking.
          base::BindRepeating(&StudioTabHelper::MayAttachToURL,
                              base::Unretained(this)),
          base::BindOnce(&StudioTabHelper::OnSessionClosed,
                         weak_factory_.GetWeakPtr()));
      if (session->Start()) {
        session_ = std::move(session);
        // ST2: the toolbar's error list, from the first replayed message.
        WatchConsoleErrors(session_.get());
        // ST3: recent requests and the Visual Diff reload watch.
        WatchHandoff(session_.get());
        session_changed_ = session_->AddChangedCallback(base::BindRepeating(
            &StudioTabHelper::NotifyChanged, base::Unretained(this)));
      } else {
        // The host refused (policy, a crashed frame): not again until the
        // next document or a manual toggle.
        refused_ = url::Origin::Create(url);
        session->Shutdown();
        base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
            FROM_HERE, std::move(session));
      }
    }
    NotifyChanged();
  }

  // The one-time offer for a private-network origin (spec section 2): only
  // while the tab is the one on screen, so the toast is about what the user
  // sees.
  void MaybeOffer() {
    if (session_ || !StudioEnabled()) {
      return;
    }
    const GURL& url = web_contents()->GetLastCommittedURL();
    Profile* profile = ProfileOf(web_contents());
    if (!profile ||
        DecideTarget(url, RulesFor(profile)) != TargetKind::kSuggest) {
      return;
    }
    tabs::TabInterface* tab =
        tabs::TabInterface::MaybeGetFromContents(web_contents());
    BrowserWindowInterface* browser =
        tab ? tab->GetBrowserWindowInterface() : nullptr;
    if (!browser || !tab->IsActivated()) {
      return;
    }
    const url::Origin origin = url::Origin::Create(url);
    ProfileMemory* memory = ProfileMemory::For(profile);
    if (memory->accepted.contains(origin) || memory->offered.contains(origin)) {
      return;
    }
    memory->offered.insert(origin);
    ShowToastWithAction(
        browser, u"This looks like a development server", "code",
        u"Use Ramosus Studio",
        base::BindOnce(&StudioTabHelper::AcceptOffer,
                       weak_factory_.GetWeakPtr(), origin));
  }

  // content::WebContentsObserver:
  void DidStartNavigation(content::NavigationHandle* handle) override {
    if (handle->IsInPrimaryMainFrame() && !handle->IsSameDocument()) {
      pending_main_url_ = handle->GetURL();
    }
  }
  void DidRedirectNavigation(content::NavigationHandle* handle) override {
    if (handle->IsInPrimaryMainFrame() && !handle->IsSameDocument()) {
      pending_main_url_ = handle->GetURL();
    }
  }
  void DidFinishNavigation(content::NavigationHandle* handle) override {
    if (!handle->IsInPrimaryMainFrame()) {
      return;
    }
    pending_main_url_.reset();
    if (!handle->HasCommitted() || handle->IsSameDocument()) {
      return;
    }
    // A new document: retry a refused attach, start the counts again. Its
    // inspector stylesheets went with the old one.
    refused_.reset();
    DropSweeper();
    if (session_) {
      session_->ResetCounts();
    }
    Update();
    MaybeOffer();
  }
  void WebContentsDestroyed() override {
    // Detach while the tab's frames still exist.
    DropSession();
    DropSweeper();
  }

 private:
  friend class content::WebContentsUserData<StudioTabHelper>;

  explicit StudioTabHelper(content::WebContents* contents)
      : content::WebContentsObserver(contents),
        content::WebContentsUserData<StudioTabHelper>(*contents) {}

  bool ShouldBeOn(const GURL& url) {
    if (!StudioEnabled() || !url.SchemeIsHTTPOrHTTPS()) {
      return false;
    }
    Profile* profile = ProfileOf(web_contents());
    // The DeveloperToolsAvailability policy and its URL lists govern Studio
    // as they govern DevTools.
    if (!profile || !IsInspectionAllowed(profile, url)) {
      return false;
    }
    const url::Origin origin = url::Origin::Create(url);
    if (manual_off_ && manual_off_->IsSameOriginWith(origin)) {
      return false;
    }
    if (manual_on_ && manual_on_->IsSameOriginWith(origin)) {
      return true;
    }
    bool dev_target = false;
    switch (DecideTarget(url, RulesFor(profile))) {
      case TargetKind::kAuto:
      case TargetKind::kRegistered:
        dev_target = true;
        break;
      case TargetKind::kSuggest:
        dev_target = ProfileMemory::For(profile)->accepted.contains(origin);
        break;
      case TargetKind::kOptIn:
      case TargetKind::kNone:
        break;
    }
    // PROFILES_SPEC 4: in a Developer Mode Space every http(s) page is a
    // Studio page. The policy, privileged schemes (http(s) only, above) and
    // the user's "off" for this origin still come first.
    return routing::ShouldStudioRunFor(
        routing::SpaceMode{.developer = InDeveloperSpace()}, url, dev_target);
  }

  // Whether the tab's window shows a Space in Developer Mode. Regular
  // profiles only: an off-the-record window shares its original profile's
  // Spaces file but is never a developer Space. Needs kRamosusIdentities too
  // (PROFILES_SPEC 4.1): with it off, Studio behaves exactly as before.
  bool InDeveloperSpace() {
    if (!IdentitiesEnabled()) {
      return false;
    }
    tabs::TabInterface* tab =
        tabs::TabInterface::MaybeGetFromContents(web_contents());
    BrowserWindowInterface* browser =
        tab ? tab->GetBrowserWindowInterface() : nullptr;
    return browser &&
           browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
           browser->GetProfile()->IsRegularProfile() &&
           ShownSpaceIsDeveloper(browser);
  }

  // StudioSession::MayAttachCallback. The host asks for the main frame and
  // for every subframe navigation in the page (it walks up to the root and
  // force-detaches on false); it does not say which. The main frame's
  // navigation is the one DidStartNavigation recorded: it must lead to a
  // Studio target. Anything else is allowed while the tab's own page is a
  // Studio target, unless it is privileged (file:, chrome:, devtools:...).
  // Studio never attaches to subframes (no Target auto-attach, and
  // MayAttachToRenderFrameHost keeps it to this tab), so refusing an
  // extension's or a custom scheme's iframe would only throw Studio off a
  // page it may inspect, leaving its overrides behind.
  bool MayAttachToURL(const GURL& url, bool is_webui) {
    if (is_webui) {
      return false;
    }
    if (pending_main_url_ && url == *pending_main_url_) {
      return ShouldBeOn(url);
    }
    return !PrivilegedScheme(url) &&
           ShouldBeOn(web_contents()->GetLastCommittedURL());
  }

  void OnSessionClosed() {
    if (!session_) {
      return;
    }
    // Closed by the host, not by Studio: stay off on this origin until the
    // next document, so a host that keeps refusing is not retried in a loop.
    const GURL& url = web_contents()->GetLastCommittedURL();
    refused_ = url::Origin::Create(url);
    DropSession();
    // Studio's overrides may still be in the page: take them out.
    if (ShouldBeOn(url)) {
      sweeper_ = std::make_unique<StaleSheetSweeper>(
          web_contents(),
          base::BindRepeating(&StudioTabHelper::MayAttachToURL,
                              base::Unretained(this)),
          base::BindOnce(&StudioTabHelper::DropSweeper,
                         weak_factory_.GetWeakPtr()));
      sweeper_->Start();
    }
    NotifyChanged();
  }

  // Sweepers end in a later task: the caller may be the sweeper's own
  // session callback.
  void DropSweeper() {
    if (sweeper_) {
      // Detached now, so the host never asks MayAttachToURL through a
      // sweeper that outlives this helper.
      sweeper_->Stop();
      base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
          FROM_HERE, std::move(sweeper_));
    }
  }

  void AcceptOffer(const url::Origin& origin) {
    if (Profile* profile = ProfileOf(web_contents())) {
      ProfileMemory::For(profile)->accepted.insert(origin);
    }
    refused_.reset();
    Update();
  }

  // Sessions die in a later task: the caller may be one of the session's
  // own callbacks or observers.
  void DropSession() {
    if (!session_) {
      return;
    }
    session_changed_ = {};
    session_->Shutdown();
    base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
        FROM_HERE, std::move(session_));
  }

  void NotifyChanged() { changed_callbacks_.Notify(); }

  std::unique_ptr<StudioSession> session_;
  // Owned here so MayAttachToURL can be bound unretained.
  std::unique_ptr<StaleSheetSweeper> sweeper_;
  base::CallbackListSubscription session_changed_;
  base::RepeatingClosureList changed_callbacks_;
  std::optional<GURL> pending_main_url_;
  std::optional<url::Origin> manual_on_;
  std::optional<url::Origin> manual_off_;
  std::optional<url::Origin> refused_;
  // InDeveloperSpace() at the last Update(), for RefreshSpaceMode().
  bool developer_space_ = false;
  base::WeakPtrFactory<StudioTabHelper> weak_factory_{this};

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(StudioTabHelper);

}  // namespace

StudioSession* StudioSessionFor(content::WebContents* contents) {
  if (!contents) {
    return nullptr;
  }
  StudioTabHelper* helper = StudioTabHelper::FromWebContents(contents);
  return helper ? helper->session() : nullptr;
}

bool IsStudioOn(content::WebContents* contents) {
  StudioSession* session = StudioSessionFor(contents);
  return session && session->attached();
}

void SetStudioOn(content::WebContents* contents, bool on) {
  if (!contents || !StudioEnabled()) {
    return;
  }
  StudioTabHelper::GetOrCreateForWebContents(contents)->SetManual(on);
}

base::CallbackListSubscription AddStudioChangedCallback(
    content::WebContents* contents,
    base::RepeatingClosure callback) {
  if (!contents || !StudioEnabled()) {
    return {};
  }
  return StudioTabHelper::GetOrCreateForWebContents(contents)
      ->AddChangedCallback(std::move(callback));
}

void ToggleStudio(BrowserWindowInterface* browser) {
  if (!browser || !StudioEnabled()) {
    return;
  }
  content::WebContents* contents =
      browser->GetTabStripModel()->GetActiveWebContents();
  if (!contents) {
    return;
  }
  const bool on = !IsStudioOn(contents);
  SetStudioOn(contents, on);
  if (!on) {
    ShowToast(browser, u"Ramosus Studio off", "code");
  } else if (IsStudioOn(contents)) {
    ShowToast(browser, u"Ramosus Studio on", "code");
  } else {
    ShowToast(browser, u"Ramosus Studio can't inspect this page", "code");
  }
}

// --- The Level 1 toolbar ----------------------------------------------------

namespace {

// STUDIO_SPEC 3: 32pt, the sidebar's density. Values from SPACING.md's one
// scale; the strip is used constantly, so it stays dense like the sidebar.
constexpr int kToolbarHeight = 32;
// Strip edge → its first and last controls.
constexpr int kEdgeInset = 12;
// Between unrelated groups (issues, viewport, modes, Send).
constexpr int kGroupGap = 16;
// Icon or dot → its text: they read as one item.
constexpr int kItemGap = 4;
// Controls sit 4 above and below inside the 32pt strip.
constexpr int kControlHeight = 24;
constexpr int kIconSize = 14;
constexpr int kDotSize = 8;
// Padding inside a mode segment and the Send pill.
constexpr int kSegmentPadding = 12;
constexpr int kSegmentTrackInset = 2;

gfx::FontList ToolbarFont(bool emphasis = false) {
  return UiCaptionFont(emphasis ? gfx::Font::Weight::MEDIUM
                                : gfx::Font::Weight::NORMAL);
}

int TextWidth(const std::u16string& text, bool emphasis = false) {
  return gfx::GetStringWidth(text, ToolbarFont(emphasis));
}

// One option of Design | Debug | Test.
class ModeButton : public views::Button {
  METADATA_HEADER(ModeButton, views::Button)

 public:
  ModeButton(PressedCallback callback, std::u16string label)
      : views::Button(std::move(callback)), label_(std::move(label)) {
    GetViewAccessibility().SetRole(ax::mojom::Role::kRadioButton);
    GetViewAccessibility().SetName(label_);
    SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(), static_cast<int>(kRadiusControl));
    SetSelected(false);
  }

  void SetSelected(bool selected) {
    selected_ = selected;
    GetViewAccessibility().SetCheckedState(
        selected ? ax::mojom::CheckedState::kTrue
                 : ax::mojom::CheckedState::kFalse);
    SchedulePaint();
  }

  int PreferredWidth() const {
    return TextWidth(label_, true) + 2 * kSegmentPadding;
  }

  // views::Button:
  void PaintButtonContents(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    const gfx::RectF bounds(GetLocalBounds());
    if (selected_) {
      flags.setColor(IsDark(this) ? SkColorSetA(SK_ColorWHITE, 0x29)
                                  : SK_ColorWHITE);
      canvas->DrawRoundRect(bounds, kRadiusControl, flags);
    } else if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      flags.setColor(Foreground(this, 0x12));
      canvas->DrawRoundRect(bounds, kRadiusControl, flags);
    }
    canvas->DrawStringRectWithFlags(
        label_, ToolbarFont(selected_),
        selected_ ? Foreground(this) : Foreground(this, 0xBF),
        GetLocalBounds(),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  std::u16string label_;
  bool selected_ = false;
};

BEGIN_METADATA(ModeButton)
END_METADATA

// "Send to Agent" (ST3, STUDIO_SPEC 5.3): opens the handoff sheet below
// the strip (ramosus_studio_handoff.h).
class SendButton : public views::Button {
  METADATA_HEADER(SendButton, views::Button)

 public:
  explicit SendButton(PressedCallback callback)
      : views::Button(std::move(callback)) {
    GetViewAccessibility().SetName(kLabel);
    SetTooltipText(
        u"Send to Agent: copy or save a handoff for your coding agent");
    SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(), static_cast<int>(kRadiusControl));
  }

  int PreferredWidth() const {
    return kSegmentPadding + kIconSize + kItemGap + TextWidth(kLabel, true) +
           kSegmentPadding;
  }

  // views::Button:
  void PaintButtonContents(gfx::Canvas* canvas) override {
    const SkAlpha alpha = GetEnabled() ? 0xE6 : 0x66;
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (GetEnabled() &&
        (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED)) {
      cc::PaintFlags hover;
      hover.setAntiAlias(true);
      hover.setColor(Foreground(this, 0x12));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kRadiusControl,
                            hover);
    }
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1);
    flags.setColor(Foreground(this, GetEnabled() ? 0x2A : 0x18));
    gfx::RectF pill(GetLocalBounds());
    pill.Inset(0.5f);
    canvas->DrawRoundRect(pill, kRadiusControl - 0.5f, flags);
    const SkColor color = Foreground(this, alpha);
    {
      gfx::ScopedCanvas scoped(canvas);
      canvas->Translate(
          gfx::Vector2d(kSegmentPadding, (height() - kIconSize) / 2));
      gfx::PaintVectorIcon(canvas, LucideIcon("share-2"), kIconSize, color);
    }
    const int x = kSegmentPadding + kIconSize + kItemGap;
    canvas->DrawStringRectWithFlags(
        kLabel, ToolbarFont(true), color,
        gfx::Rect(x, 0, width() - x - kSegmentPadding, height()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  static constexpr char16_t kLabel[] = u"Send to Agent";
};

BEGIN_METADATA(SendButton)
END_METADATA

// The issue count as a button (ST2): opens the recent console errors. The
// strip paints the dot and the count; this adds the press and hover.
class IssuesButton : public views::Button {
  METADATA_HEADER(IssuesButton, views::Button)

 public:
  explicit IssuesButton(PressedCallback callback)
      : views::Button(std::move(callback)) {
    GetViewAccessibility().SetName(u"Show recent console errors");
    SetTooltipText(u"Recent console errors");
    SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(), static_cast<int>(kRadiusControl));
  }

  // views::Button:
  void PaintButtonContents(gfx::Canvas* canvas) override {
    if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(Foreground(this, 0x12));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kRadiusControl,
                            flags);
    }
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }
};

BEGIN_METADATA(IssuesButton)
END_METADATA

// The strip itself: issues and viewport at the start, the mode switch in
// the middle, Send to Agent at the end.
class StudioToolbar : public views::View {
  METADATA_HEADER(StudioToolbar, views::View)

 public:
  StudioToolbar() {
    GetViewAccessibility().SetRole(ax::mojom::Role::kToolbar);
    GetViewAccessibility().SetName(u"Ramosus Studio");
    for (Mode mode : {Mode::kDesign, Mode::kDebug, Mode::kTest}) {
      modes_.push_back(AddChildView(std::make_unique<ModeButton>(
          base::BindRepeating(&StudioToolbar::OnModePressed,
                              base::Unretained(this), mode),
          base::UTF8ToUTF16(ModeLabel(mode)))));
    }
    send_ = AddChildView(std::make_unique<SendButton>(base::BindRepeating(
        &StudioToolbar::OnSendPressed, base::Unretained(this))));
  }

  void SetState(const ToolbarState& state,
                base::WeakPtr<StudioSession> session) {
    session_ = std::move(session);
    state_ = state;
    issues_ = base::UTF8ToUTF16(IssuesLabel(state.errors, state.warnings));
    viewport_ = base::UTF8ToUTF16(
        ViewportLabel(state.viewport_width, state.viewport_height));
    GetViewAccessibility().SetDescription(
        base::UTF8ToUTF16(ToolbarSummary(state)));
    const Mode all[] = {Mode::kDesign, Mode::kDebug, Mode::kTest};
    for (size_t i = 0; i < modes_.size(); ++i) {
      modes_[i]->SetSelected(all[i] == state.mode);
    }
    InvalidateLayout();
    SchedulePaint();
  }

  // ST2: pressing the issue count calls `callback` with the count's bounds
  // in this view's coordinates.
  void SetIssuesCallback(
      base::RepeatingCallback<void(const gfx::Rect&)> callback) {
    issues_callback_ = std::move(callback);
    if (!issues_button_) {
      issues_button_ = AddChildView(std::make_unique<IssuesButton>(
          base::BindRepeating(&StudioToolbar::OnIssuesPressed,
                              base::Unretained(this))));
      InvalidateLayout();
    }
  }

  // ST3: pressing Send to Agent.
  void SetSendCallback(base::RepeatingClosure callback) {
    send_callback_ = std::move(callback);
  }

  // views::View:
  void Layout(PassKey) override {
    const int y = (height() - kControlHeight) / 2;
    if (issues_button_) {
      // Over the dot and the count, with a little room around them.
      issues_button_->SetBounds(
          kEdgeInset - kItemGap, y,
          kDotSize + kItemGap + TextWidth(issues_, true) + 2 * kItemGap,
          kControlHeight);
    }
    const int send_width = send_->PreferredWidth();
    const int send_x = width() - kEdgeInset - send_width;
    send_->SetBounds(send_x, y, send_width, kControlHeight);

    int modes_width = 2 * kSegmentTrackInset;
    for (const ModeButton* mode : modes_) {
      modes_width += mode->PreferredWidth();
    }
    modes_width += kSegmentTrackInset * static_cast<int>(modes_.size() - 1);
    // Centred on the page when it fits between the start group and Send;
    // otherwise just before Send.
    int modes_x = (width() - modes_width) / 2;
    const int start_group_end = kEdgeInset + StartGroupWidth() + kGroupGap;
    if (modes_x < start_group_end ||
        modes_x + modes_width + kGroupGap > send_x) {
      modes_x = send_x - kGroupGap - modes_width;
    }
    track_ = gfx::Rect(modes_x, y, modes_width, kControlHeight);
    int x = modes_x + kSegmentTrackInset;
    for (ModeButton* mode : modes_) {
      const int w = mode->PreferredWidth();
      mode->SetBounds(x, y + kSegmentTrackInset, w,
                      kControlHeight - 2 * kSegmentTrackInset);
      x += w + kSegmentTrackInset;
    }
    // Hidden rather than overlapping when the page is very narrow.
    const bool fits = modes_x >= kEdgeInset;
    for (ModeButton* mode : modes_) {
      mode->SetVisible(fits);
    }
    send_->SetVisible(send_x >= kEdgeInset);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const bool dark = IsDark(this);
    gfx::ScopedCanvas scoped(canvas);
    canvas->ClipRect(GetLocalBounds());
    // The page card's top corners are rounded; the strip's bottom is
    // straight (the extra height is clipped away).
    gfx::RectF strip(GetLocalBounds());
    strip.set_height(strip.height() + kContentCardRadius);
    const SkPath path = SkPath::RRect(gfx::RectFToSkRect(strip),
                                      kContentCardRadius, kContentCardRadius);
    // Glass over the page, as the toasts: a dense tint so the page shows
    // only faintly through it.
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setColor(dark ? SkColorSetARGB(0xF2, 0x15, 0x19, 0x2A)
                       : SkColorSetARGB(0xF5, 0xFF, 0xFF, 0xFF));
    canvas->DrawPath(path, fill);
    PaintGlass(canvas, path, Glass::kInset, dark);
    film::PaintSpectralRim(canvas, path, dark, 0.6f);
    // Where the strip meets the page: a page under it can be any colour.
    canvas->FillRect(gfx::Rect(0, height() - 1, width(), 1),
                     SurfaceEdge(this));

    // Mode track.
    if (!modes_.empty() && modes_.front()->GetVisible()) {
      cc::PaintFlags track;
      track.setAntiAlias(true);
      track.setColor(Foreground(this, 0x0F));
      canvas->DrawRoundRect(gfx::RectF(track_), kRadiusRow, track);
    }

    // Issues: a dot in the issue's colour, then the count.
    int x = kEdgeInset;
    const int mid = height() / 2;
    cc::PaintFlags dot;
    dot.setAntiAlias(true);
    dot.setColor(state_.errors > 0     ? SkColorSetRGB(0xE5, 0x48, 0x4D)
                 : state_.warnings > 0 ? SkColorSetRGB(0xE8, 0xA3, 0x3D)
                                       : SkColorSetRGB(0x3F, 0xB9, 0x50));
    canvas->DrawCircle(gfx::PointF(x + kDotSize / 2.f, mid), kDotSize / 2.f,
                       dot);
    x += kDotSize + kItemGap;
    const int issues_width = TextWidth(issues_, true);
    canvas->DrawStringRectWithFlags(
        issues_, ToolbarFont(true), Foreground(this, 0xE6),
        gfx::Rect(x, 0, issues_width, height()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
    x += issues_width;

    // Viewport.
    if (!viewport_.empty()) {
      x += kGroupGap;
      const SkColor muted = Muted(this);
      {
        gfx::ScopedCanvas icon(canvas);
        canvas->Translate(gfx::Vector2d(x, (height() - kIconSize) / 2));
        gfx::PaintVectorIcon(canvas, LucideIcon("monitor"), kIconSize, muted);
      }
      x += kIconSize + kItemGap;
      canvas->DrawStringRectWithFlags(
          viewport_, ToolbarFont(), muted,
          gfx::Rect(x, 0, TextWidth(viewport_), height()),
          gfx::Canvas::NO_SUBPIXEL_RENDERING);
    }
  }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    SchedulePaint();
  }

 private:
  int StartGroupWidth() const {
    int w = kDotSize + kItemGap + TextWidth(issues_, true);
    if (!viewport_.empty()) {
      w += kGroupGap + kIconSize + kItemGap + TextWidth(viewport_);
    }
    return w;
  }

  void OnIssuesPressed() {
    if (issues_callback_ && issues_button_) {
      issues_callback_.Run(issues_button_->bounds());
    }
  }

  void OnSendPressed() {
    if (send_callback_) {
      send_callback_.Run();
    }
  }

  void OnModePressed(Mode mode) {
    if (session_) {
      // The session notifies its tab, which updates this strip.
      session_->SetMode(mode);
    }
  }

  ToolbarState state_;
  base::WeakPtr<StudioSession> session_;
  std::u16string issues_;
  std::u16string viewport_;
  std::vector<raw_ptr<ModeButton>> modes_;
  raw_ptr<SendButton> send_ = nullptr;
  raw_ptr<IssuesButton> issues_button_ = nullptr;
  base::RepeatingCallback<void(const gfx::Rect&)> issues_callback_;
  base::RepeatingClosure send_callback_;
  gfx::Rect track_;
};

BEGIN_METADATA(StudioToolbar)
END_METADATA

// One window: gives its tabs a Studio helper and shows the strip over the
// page card while the tab on screen is a Studio tab.
class StudioWindow : public TabStripModelObserver, public views::ViewObserver {
 public:
  explicit StudioWindow(BrowserView* browser_view)
      : browser_view_(browser_view),
        browser_(browser_view->browser()->GetWeakPtr()) {
    browser_view->browser()->GetTabStripModel()->AddObserver(this);
    // PROFILES_SPEC 4: a Space switch, or a Space's Developer Mode flipped,
    // re-evaluates every tab (Favorites stay through a switch).
    // Only with kRamosusIdentities (Developer Mode needs it).
    if (IdentitiesEnabled()) {
      spaces_changed_ = AddSpacesChangedCallback(
          browser_view->browser()->GetProfile(),
          base::BindRepeating(&StudioWindow::PostSync, base::Unretained(this),
                              /*active_changed=*/false));
    }
    PostSync(/*active_changed=*/true);
  }

  // Owned by a BrowserView property, so this runs after ~BrowserView: the
  // browser is gone. ~TabStripModelObserver stops the observation, and
  // posted tasks hold weak pointers.
  ~StudioWindow() override = default;

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override {
    // Never touch tabs from inside the strip's own notification.
    PostSync(selection.active_tab_changed());
  }

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override { Update(); }
  void OnViewIsDeleting(views::View* observed_view) override {
    view_observation_.RemoveObservation(observed_view);
  }

 private:
  void PostSync(bool active_changed) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&StudioWindow::Sync,
                                  weak_factory_.GetWeakPtr(), active_changed));
  }

  void Sync(bool active_changed) {
    if (!browser_) {
      return;
    }
    TabStripModel* model = browser_->GetTabStripModel();
    for (int i = 0; i < model->count(); ++i) {
      content::WebContents* contents = model->GetWebContentsAt(i);
      const bool created = !StudioTabHelper::FromWebContents(contents);
      StudioTabHelper* helper =
          StudioTabHelper::GetOrCreateForWebContents(contents);
      if (created) {
        // A tab that loaded before its window was followed.
        helper->Update();
      } else {
        helper->RefreshSpaceMode();
      }
    }
    content::WebContents* active = model->GetActiveWebContents();
    StudioTabHelper* helper =
        active ? StudioTabHelper::FromWebContents(active) : nullptr;
    if (helper != active_helper_.get() || !helper) {
      active_helper_ = helper ? helper->GetWeakPtr() : nullptr;
      active_changed_subscription_ =
          helper ? helper->AddChangedCallback(base::BindRepeating(
                       &StudioWindow::Update, base::Unretained(this)))
                 : base::CallbackListSubscription();
    }
    if (active_changed && helper) {
      helper->MaybeOffer();
    }
    Update();
  }

  void Update() {
    if (!browser_) {
      return;
    }
    views::View* card = browser_view_->contents_container();
    StudioSession* session =
        active_helper_ ? active_helper_->session() : nullptr;
    if (!card || !session || !session->attached() ||
        !browser_view_->GetWidget()) {
      if (overlay_) {
        overlay_->Hide();
      }
      if (why_) {
        why_->Update(nullptr, nullptr, 0);
      }
      if (inspector_) {
        inspector_->Update(nullptr, nullptr, 0);
      }
      if (handoff_) {
        handoff_->Update(nullptr, nullptr, gfx::Rect());
      }
      return;
    }
    if (!overlay_) {
      overlay_ = std::make_unique<Overlay>(browser_view_,
                                           std::make_unique<StudioToolbar>(),
                                           "RamosusStudioToolbar",
                                           Overlay::Layer::kPageContent);
      if (overlay_->contents()) {
        auto* toolbar = static_cast<StudioToolbar*>(overlay_->contents());
        toolbar->SetIssuesCallback(base::BindRepeating(
            &StudioWindow::OnIssuesPressed, weak_factory_.GetWeakPtr()));
        toolbar->SetSendCallback(base::BindRepeating(
            &StudioWindow::OnSendPressed, weak_factory_.GetWeakPtr()));
      }
    }
    // Follow the card (sidebar, window size) and the page view in it
    // (docked DevTools, split view).
    Observe(card);
    Observe(browser_view_.get());
    views::WebView* web_view = browser_view_->GetActiveContentsWebView();
    if (web_view) {
      Observe(web_view);
    }
    ToolbarState state;
    state.errors = session->errors();
    state.warnings = session->warnings();
    state.mode = session->mode();
    if (web_view) {
      state.viewport_width = web_view->width();
      state.viewport_height = web_view->height();
    }
    if (!overlay_->contents()) {
      return;
    }
    static_cast<StudioToolbar*>(overlay_->contents())
        ->SetState(state, session->GetWeakPtr());
    gfx::Rect bounds = views::View::ConvertRectToTarget(
        card, browser_view_, card->GetLocalBounds());
    bounds.set_height(std::min(bounds.height(), kToolbarHeight));
    overlay_->Show(bounds);

    // ST1: the Visual Inspector, in Design mode. Created after the strip so
    // its views stack above it; it keeps clear of the strip's height.
    if (!inspector_) {
      inspector_ = std::make_unique<StudioInspector>(browser_view_);
    }
    int top_inset = 0;
    if (web_view) {
      const gfx::Rect page = views::View::ConvertRectToTarget(
          web_view, browser_view_, web_view->GetLocalBounds());
      top_inset = std::max(0, bounds.bottom() - page.y());
    }
    // ST2: the Why Inspector (Debug mode) updates first, so its CSS
    // subscription and its picking hand-over come before the inspector's.
    if (!why_) {
      why_ = std::make_unique<StudioWhy>(browser_view_);
    }
    why_->Update(session, web_view, top_inset);
    inspector_->Update(session, web_view, top_inset);
    // ST3: the Send to Agent sheet, created last so it stacks above the
    // inspector's popover; it hangs below the strip's end.
    if (!handoff_) {
      handoff_ = std::make_unique<StudioHandoff>(browser_view_);
    }
    handoff_->Update(session, web_view, bounds);
  }

  // The toolbar's Send to Agent.
  void OnSendPressed() {
    if (handoff_) {
      handoff_->ToggleSheet();
    }
  }

  // The toolbar's issue count: the recent console errors below it.
  void OnIssuesPressed(const gfx::Rect& bounds_in_toolbar) {
    if (!overlay_ || !overlay_->contents() || !why_) {
      return;
    }
    why_->ToggleConsoleErrors(views::View::ConvertRectToTarget(
        overlay_->contents(), browser_view_, bounds_in_toolbar));
  }

  void Observe(views::View* view) {
    if (!view_observation_.IsObservingSource(view)) {
      view_observation_.AddObservation(view);
    }
  }

  raw_ptr<BrowserView> browser_view_;
  base::WeakPtr<BrowserWindowInterface> browser_;
  std::unique_ptr<Overlay> overlay_;
  std::unique_ptr<StudioInspector> inspector_;
  std::unique_ptr<StudioWhy> why_;
  std::unique_ptr<StudioHandoff> handoff_;
  base::WeakPtr<StudioTabHelper> active_helper_;
  base::CallbackListSubscription active_changed_subscription_;
  base::CallbackListSubscription spaces_changed_;
  base::ScopedMultiSourceObservation<views::View, views::ViewObserver>
      view_observation_{this};
  base::WeakPtrFactory<StudioWindow> weak_factory_{this};
};

}  // namespace
}  // namespace mori::studio

DEFINE_UI_CLASS_PROPERTY_TYPE(mori::studio::StudioWindow*)

namespace mori::studio {
namespace {
DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(StudioWindow, kStudioWindowKey)
}  // namespace

void AttachStudioWindow(BrowserWindowInterface* browser) {
  if (!browser || !StudioEnabled() ||
      browser->GetType() != BrowserWindowInterface::TYPE_NORMAL) {
    return;
  }
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  if (!browser_view || browser_view->GetProperty(kStudioWindowKey)) {
    return;
  }
  browser_view->SetProperty(kStudioWindowKey,
                            std::make_unique<StudioWindow>(browser_view));
}

}  // namespace mori::studio

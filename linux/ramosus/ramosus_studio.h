// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Ramosus Studio runtime (STUDIO_SPEC.md ST0): dev-target tabs, the
// in-process CDP session (no remote port) and the Level 1 toolbar.
//
// Every part is behind the RamosusStudio feature (off by default). A tab
// becomes a Studio tab when its page is a dev target (studio::DecideTarget:
// loopback or a registered pattern), when the user accepts the one-time
// suggestion for a private-network origin, or when the user turns Studio on
// by hand (command bar "Ramosus Studio"). A Studio tab owns one
// StudioSession: an in-process DevTools client attached to that tab only.
// No remote debugging port or pipe is opened, and the client claims no
// privilege (not trusted, no local files, no unsafe operations).

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_H_

#include <map>
#include <memory>
#include <string>
#include <string_view>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio_core.h"

class BrowserWindowInterface;
class GURL;
class Profile;

namespace content {
class DevToolsAgentHost;
class WebContents;
}  // namespace content

namespace mori::studio {

// Whether the RamosusStudio feature (mori::kRamosusStudio) is on.
bool StudioEnabled();

// The dev-target rules for `profile`. Until the Studio settings land (the
// .test switch and registered patterns), these are the spec defaults:
// loopback only, .test opt-in, nothing registered.
TargetRules RulesFor(Profile* profile);

// A CDP command's answer: the "result" object on success, or
// {"error": {"code": int, "message": string}} on failure (including when
// the session is detached or goes away first). Always called exactly once,
// asynchronously, never from inside Send(). Bind objects with weak pointers:
// the callback may run after the caller is gone.
using CdpCallback = base::OnceCallback<void(base::DictValue result_or_error)>;
// A CDP event: its method ("Runtime.consoleAPICalled") and params.
using CdpEventCallback =
    base::RepeatingCallback<void(const std::string& method,
                                 const base::DictValue& params)>;

// True for an error answer of CdpCallback.
bool IsCdpError(const base::DictValue& result_or_error);

// One Studio tab's connection to its page. Owned by the tab (see
// StudioSessionFor); UI thread only. Destroyed asynchronously after
// Shutdown(), so a callback or observer that turns Studio off never deletes
// the session under its own caller.
class StudioSession {
 public:
  // Asked on every navigation the DevTools host checks (main frame and
  // subframes); false detaches the client.
  using MayAttachCallback =
      base::RepeatingCallback<bool(const GURL& url, bool is_webui)>;

  StudioSession(content::WebContents* contents,
                MayAttachCallback may_attach,
                base::OnceClosure on_closed);
  StudioSession(const StudioSession&) = delete;
  StudioSession& operator=(const StudioSession&) = delete;
  ~StudioSession();

  // Attaches to the tab and enables what ST0 needs (Runtime, Log). False
  // when the DevTools host refuses the client.
  bool Start();
  // Detaches, fails pending commands and stops every callback. Idempotent.
  void Shutdown();

  bool attached() const { return attached_; }
  content::WebContents* web_contents() const { return web_contents_; }

  // Sends one CDP command to the tab's page target.
  void Send(const std::string& method,
            base::DictValue params,
            CdpCallback callback);

  // Every CDP event, or only `method`'s.
  base::CallbackListSubscription AddEventObserver(CdpEventCallback callback);
  base::CallbackListSubscription AddEventObserver(std::string method,
                                                  CdpEventCallback callback);

  // Counts or mode changed.
  base::CallbackListSubscription AddChangedCallback(
      base::RepeatingClosure callback);

  // Runs once at the start of Shutdown(), while Send() still reaches the
  // page, so later stages can undo their temporary page changes (the
  // inspector's override stylesheet outlives the DevTools session).
  base::CallbackListSubscription AddWillShutdownCallback(
      base::OnceClosure callback);

  // Errors: uncaught exceptions, console.error/assert, Log entries at
  // "error". Warnings: console.warn, Log entries at "warning". Since the
  // page's document loaded (Runtime/Log replay what they buffered).
  int errors() const { return errors_; }
  int warnings() const { return warnings_; }
  // A new document: counts start again.
  void ResetCounts();

  // Design | Debug | Test (state only in ST0).
  Mode mode() const { return mode_; }
  void SetMode(Mode mode);

  base::WeakPtr<StudioSession> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

 private:
  class Client;

  void OnClientMessage(std::string message);
  void OnClientHostClosed();
  void HandleMessage(const std::string& message);
  void CountEvent(const std::string& method, const base::DictValue& params);
  void FailPending(std::string_view message);
  void NotifyChanged();

  raw_ptr<content::WebContents> web_contents_;
  MayAttachCallback may_attach_;
  base::OnceClosure on_closed_;
  std::unique_ptr<Client> client_;
  scoped_refptr<content::DevToolsAgentHost> agent_host_;
  bool attached_ = false;
  bool shut_down_ = false;
  int next_id_ = 1;
  std::map<int, CdpCallback> pending_;
  base::RepeatingCallbackList<void(const std::string&, const base::DictValue&)>
      event_callbacks_;
  base::RepeatingClosureList changed_callbacks_;
  base::OnceClosureList will_shutdown_callbacks_;
  int errors_ = 0;
  int warnings_ = 0;
  Mode mode_ = Mode::kDesign;
  // Messages from the client are handled in posted tasks bound to this, so
  // nothing runs inside the DevTools host's own call stack. Invalidated by
  // Shutdown().
  base::WeakPtrFactory<StudioSession> weak_factory_{this};
};

// The tab's session while it is a Studio tab, else null.
StudioSession* StudioSessionFor(content::WebContents* contents);
// Whether `contents` is a Studio tab right now.
bool IsStudioOn(content::WebContents* contents);
// Turns Studio on or off by hand for the tab's current origin (remembered for
// the tab while it stays on that origin). Does nothing with the feature off.
void SetStudioOn(content::WebContents* contents, bool on);
// Called when `contents` becomes or stops being a Studio tab, or its session
// changes (counts, mode).
base::CallbackListSubscription AddStudioChangedCallback(
    content::WebContents* contents,
    base::RepeatingClosure callback);

// The command bar's "Ramosus Studio": toggles the window's active tab.
void ToggleStudio(BrowserWindowInterface* browser);

// Starts following `browser`'s tabs and shows the Level 1 toolbar over the
// page card of Studio tabs. Called once per normal window after its
// BrowserView exists; does nothing with the feature off.
void AttachStudioWindow(BrowserWindowInterface* browser);

}  // namespace mori::studio

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_H_

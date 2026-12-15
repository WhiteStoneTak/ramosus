// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_identities.h"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/feature_list.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/lifetime/application_lifetime_desktop.h"
#include "chrome/browser/lifetime/browser_shutdown.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/keep_alive/profile_keep_alive_types.h"
#include "chrome/browser/profiles/keep_alive/scoped_profile_keep_alive.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_manager_observer.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "chrome/browser/profiles/profile_window.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/web_contents.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identity_links.h"
#include "chrome/browser/ui/views/ramosus/ramosus_little.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "chrome/browser/ui/views/ramosus/ramosus_window_events.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "ui/base/base_window.h"
#include "ui/base/mojom/ui_base_types.mojom.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"

namespace mori {
namespace {

// A window the bar can hand off to or from: a normal tabbed window (not a
// popup, app or Little window) that is not closing.
bool IsHandoffWindow(BrowserWindowInterface* browser) {
  return browser &&
         browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
         !browser->IsDeleteScheduled() && !IsLittleWindow(browser);
}

// How long a chip of an Identity whose window is being opened ignores
// further clicks. profiles::OpenBrowserWindowForProfile may never call back
// (the profile picker or a first-run flow opened instead of a window;
// BrowserAddedForProfileObserver then waits for a browser that never comes),
// so the wait must end on its own.
constexpr base::TimeDelta kOpeningTimeout = base::Seconds(5);

bool OtherProfilesInBar() {
  return base::FeatureList::IsEnabled(kRamosusSpacesFromOtherProfiles);
}

bool Quitting() {
  return browser_shutdown::IsTryingToQuit() ||
         browser_shutdown::HasShutdownStarted();
}

// The copied frame is only used while its display is still attached (the
// new-window path applies it a moment later, after a display may have gone).
bool DisplayStillThere(std::optional<int64_t> id) {
  const display::Screen* screen = display::Screen::Get();
  if (!id || !screen || *id == display::kInvalidDisplayId) {
    return false;
  }
  display::Display display;
  return screen->GetDisplayWithDisplayId(*id, &display);
}

// A tab of `browser` could ask "Leave site?" when closed (a beforeunload
// handler). Such a window must be on screen when it closes.
bool HasLeavePrompt(BrowserWindowInterface* browser) {
  TabStripModel* model = browser->GetTabStripModel();
  if (!model) {
    return false;
  }
  for (int i = 0; i < model->count(); ++i) {
    content::WebContents* contents = model->GetWebContentsAt(i);
    if (contents && contents->NeedToFireBeforeUnload()) {
      return true;
    }
  }
  return false;
}

// The registry behind the merged bar. As in Arc, every Identity's Spaces are
// in the bar from launch: Start() loads each listed profile (no window), and
// every watched profile is kept loaded while the app runs, so closing its
// last window does not drop its Spaces from the bar. It watches:
//   - ProfileManager, for profiles that get loaded (OnProfileAdded) and for
//     its own teardown;
//   - each loaded regular profile, for its destruction, and its Ramosus
//     Spaces store, for changes to its Spaces;
//   - every browser window closing, to keep hidden windows reachable.
// It also remembers the windows a handoff ordered out. A singleton that is
// never destroyed; it drops every observation when ProfileManager goes away
// (BrowserProcessImpl::StartTearDown, before the browser collection).
class IdentityDirectory : public ProfileManagerObserver,
                          public ProfileObserver,
                          public BrowserCollectionObserver {
 public:
  static IdentityDirectory& Get() {
    static base::NoDestructor<IdentityDirectory> directory;
    return *directory;
  }

  IdentityDirectory() = default;

  void Start() {
    if (started_) {
      return;
    }
    started_ = true;
    ProfileManager* manager =
        g_browser_process ? g_browser_process->profile_manager() : nullptr;
    if (!manager) {
      return;
    }
    manager_observation_.Observe(manager);
    for (Profile* profile : manager->GetLoadedProfiles()) {
      Watch(profile);
    }
    LoadEveryIdentity(manager);
    if (GlobalBrowserCollection* browsers =
            GlobalBrowserCollection::GetInstance()) {
      browsers_observation_.Observe(browsers);
    }
    // Quit (and "close all windows") starts here, before any beforeunload
    // prompt (app_controller_mac.mm, application_lifetime.cc call
    // chrome::OnClosingAllBrowsers(true) before closing the browsers).
    closing_all_ = chrome::AddClosingAllBrowsersCallback(base::BindRepeating(
        &IdentityDirectory::OnClosingAllBrowsers, base::Unretained(this)));
    // P3: link rules and Favorites sharing (ramosus_identity_links.h).
    StartIdentityLinks();
  }

  base::CallbackListSubscription Add(base::RepeatingClosure callback) {
    Start();
    return callbacks_.Add(std::move(callback));
  }

  void Notify() { callbacks_.Notify(); }

  const std::set<Profile*>& profiles() const {
    return profiles_;
  }

  Profile* ProfileForKey(const std::string& key) const {
    for (Profile* profile : profiles_) {
      if (IdentityKeyOf(profile) == key) {
        return profile;
      }
    }
    return nullptr;
  }

  // Loads each profile the profile list shows (ProfileAttributesStorage),
  // without opening a window, so that its Spaces join the bar. Skipped: a
  // profile left out of the picker (IsOmitted), one that needs its password
  // first (IsSigninRequired: loading it would bypass the lock) and an
  // ephemeral one. Each arrives through OnProfileAdded.
  void LoadEveryIdentity(ProfileManager* manager) {
    // Only for the merged bar: in one window nothing lists their Spaces, so
    // they would only take memory.
    if (!IdentitiesEnabled() || !OtherProfilesInBar()) {
      return;
    }
    for (ProfileAttributesEntry* entry :
         manager->GetProfileAttributesStorage().GetAllProfilesAttributes()) {
      if (!entry || entry->IsOmitted() || entry->IsSigninRequired() ||
          entry->IsEphemeral() || manager->GetProfileByPath(entry->GetPath())) {
        continue;
      }
      manager->LoadProfileByPath(entry->GetPath(), /*incognito=*/false,
                                 base::DoNothing());
    }
  }

  // ---- Windows a handoff ordered out ----

  // `browser` was ordered out and `stands_in` took its place on screen.
  // Hidden windows form one group with the visible window that stands in for
  // them: the windows `browser` stood in for now belong to `stands_in` too, so
  // after A -> B -> C every hidden window points at C, the one on screen.
  void RememberHidden(BrowserWindowInterface* browser,
                      BrowserWindowInterface* stands_in) {
    ForgetHidden(browser);
    const uintptr_t from = KeyOf(browser);
    const uintptr_t to = KeyOf(stands_in);
    for (Hidden& entry : hidden_) {
      if (entry.stands_in == from) {
        entry.stands_in = to;
      }
    }
    hidden_.push_back({browser->GetWeakPtr(), to});
  }

  void ForgetHidden(BrowserWindowInterface* browser) {
    std::erase_if(hidden_, [browser](const Hidden& entry) {
      return !entry.window || entry.window.get() == browser;
    });
  }

  // A new window is about to be opened for the Identity `key` in a handoff:
  // it is placed at `frame` as soon as it exists, before it is first shown
  // (OnBrowserCreated), so it appears where the current window is instead of
  // cascading from it and jumping into place.
  void ExpectWindow(const std::string& key,
                    gfx::Rect frame,
                    std::optional<int64_t> display_id) {
    expected_frames_[key] = {frame, display_id};
  }
  void ForgetExpectedWindow(const std::string& key) {
    expected_frames_.erase(key);
  }

  // Hidden by a handoff and still ordered out: anything that showed it again
  // since (a link from another app, the Window menu) makes it an ordinary
  // window once more.
  bool IsHidden(BrowserWindowInterface* browser) const {
    for (const Hidden& entry : hidden_) {
      if (entry.window.get() == browser) {
        const ui::BaseWindow* window = browser->GetWindow();
        return window && !window->IsVisible() && !window->IsMinimized();
      }
    }
    return false;
  }

  // The most recently hidden window that is still hidden, and how many are.
  BrowserWindowInterface* MostRecentHidden(int* count) {
    std::erase_if(hidden_, [](const Hidden& entry) { return !entry.window; });
    BrowserWindowInterface* recent = nullptr;
    *count = 0;
    for (const Hidden& entry : hidden_) {
      if (IsHandoffWindow(entry.window.get()) &&
          IsHidden(entry.window.get())) {
        recent = entry.window.get();
        ++*count;
      }
    }
    return recent;
  }

  // ---- Recently shown Spaces (P2b search ranking; memory only) ----

  void NoteShown(std::string_view key) {
    recent_ = identity::NoteRecent(recent_, key);
  }
  const std::vector<std::string>& recent() const { return recent_; }

  // A new window is being opened for this Identity: a second click on its
  // chip waits instead of opening another.
  // Returns 0 while one is already being opened, else a token for
  // EndOpening. The wait also ends by itself after kOpeningTimeout.
  int BeginOpening(const std::string& key) {
    if (opening_.contains(key)) {
      return 0;
    }
    const int token = ++next_opening_token_;
    opening_[key] = token;
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&IdentityDirectory::EndOpening, base::Unretained(this),
                       key, token),
        kOpeningTimeout);
    return token;
  }
  // Only the opening that `token` started: a later one is left alone.
  void EndOpening(const std::string& key, int token) {
    const auto it = opening_.find(key);
    if (it != opening_.end() && it->second == token) {
      opening_.erase(it);
      expected_frames_.erase(key);
    }
  }

 private:
  void Watch(Profile* profile) {
    // Regular profiles only: no incognito, Guest or system profile.
    if (!profile || !profile->IsRegularProfile() ||
        profiles_.contains(profile)) {
      return;
    }
    profiles_.insert(profile);
    profile_observations_.AddObservation(profile);
    // Kept loaded while the app runs (ProfileManager otherwise destroys a
    // profile when its last window closes, kDestroyProfileOnBrowserClose).
    // kBackgroundMode is the generic "alive without a window" origin
    // (Chromium's own tests use it the same way); no new origin, no patch.
    // Released when the profile is deleted (OnProfileMarkedForPermanentDeletion
    // runs before DeleteProfileHelper lets it go) and at teardown.
    keep_alives_[profile] = ScopedProfileKeepAlive::TryAcquire(
        profile, ProfileKeepAliveOrigin::kBackgroundMode);
    // Reading the Spaces store of a loaded profile is Ramosus data only
    // (Space names, icons), and the same file that profile's own window reads.
    spaces_[profile] = AddSpacesChangedCallback(
        profile, base::BindRepeating(&IdentityDirectory::OnSpacesChanged,
                                     base::Unretained(this),
                                     base::Unretained(profile)));
  }

  // A loaded profile's Spaces changed (made, renamed, removed or switched
  // to): its shown Space counts as recently used, then every bar refreshes.
  // The subscription is dropped in Unwatch, before `profile` goes away.
  void OnSpacesChanged(Profile* profile) {
    if (profiles_.contains(profile)) {
      const std::string shown = ShownSpaceId(profile);
      if (!shown.empty()) {
        NoteShown(identity::BarKey(IdentityKeyOf(profile), shown));
      }
    }
    Notify();
  }

  void Unwatch(Profile* profile) {
    if (!profiles_.erase(profile)) {
      return;
    }
    profile_observations_.RemoveObservation(profile);
    spaces_.erase(profile);
    keep_alives_.erase(profile);
    // Loaded again later, it takes its Favorites turn again.
    const std::string key = IdentityKeyOf(profile);
    ForgetFavoritesTurn(key);
    opening_.erase(key);
    Notify();
  }

  // ProfileManagerObserver:
  void OnProfileAdded(Profile* profile) override {
    Watch(profile);
    Notify();
  }
  void OnProfileMarkedForPermanentDeletion(Profile* profile) override {
    if (profile && profile->IsRegularProfile()) {
      // Its sharing consent, records and the rules to it (P3).
      ForgetIdentityLinksFor(IdentityKeyOf(profile));
    }
    Unwatch(profile);
  }
  void OnProfileManagerDestroying() override {
    profile_observations_.RemoveAllObservations();
    spaces_.clear();
    keep_alives_.clear();  // Removal is skipped while shutting down.
    profiles_.clear();
    hidden_.clear();
    expected_frames_.clear();
    recent_.clear();
    opening_.clear();
    closing_all_ = {};
    browsers_observation_.Reset();
    manager_observation_.Reset();
  }

  // Quitting or closing every window. Two things, both so that the app comes
  // back as the one window the user saw (owner: "every Space has its own
  // window"):
  //  - A hidden window whose page has a "Leave site?" prompt (beforeunload)
  //    comes back first, without taking the focus, so the prompt is visible
  //    instead of holding the quit behind an invisible window. The others stay
  //    hidden; before, every hidden window was shown here, so the quit flashed
  //    them all and the next launch restored them all side by side.
  //  - The profiles to restore at the next launch (profile.last_active_profiles,
  //    which ProfileManager saved a moment ago and leaves alone while the
  //    windows close) become those with a window on screen. A profile that
  //    only had hidden windows is not opened at launch; its window and tabs
  //    are still in its own session, which Chromium restores when that
  //    profile's first window opens (SessionService::RestoreIfNecessary), the
  //    first time the user picks one of its Spaces.
  // If the quit is cancelled, ProfileManager saves the full list again and
  // the windows shown for a prompt stay shown: never a dead end.
  void OnClosingAllBrowsers(bool closing) {
    if (!closing) {
      return;
    }
    std::set<std::string> on_screen;
    if (GlobalBrowserCollection* browsers =
            GlobalBrowserCollection::GetInstance()) {
      browsers->ForEach([&](BrowserWindowInterface* browser) {
        Profile* profile = browser->GetProfile();
        if (IsHandoffWindow(browser) && profile &&
            profile->IsRegularProfile() && !IsHidden(browser)) {
          on_screen.insert(profile->GetBaseName().AsUTF8Unsafe());
        }
        return true;
      });
    }
    std::vector<Hidden> hidden = std::move(hidden_);
    hidden_.clear();
    for (const Hidden& entry : hidden) {
      BrowserWindowInterface* browser = entry.window.get();
      if (browser && !browser->IsDeleteScheduled() && browser->GetWindow() &&
          !browser->GetWindow()->IsVisible() &&
          !browser->GetWindow()->IsMinimized()) {
        if (HasLeavePrompt(browser)) {
          browser->GetWindow()->ShowInactive();
          on_screen.insert(browser->GetProfile()->GetBaseName().AsUTF8Unsafe());
        } else {
          hidden_.push_back(entry);  // Still hidden while the quit runs.
        }
      }
    }
    if (on_screen.empty() || !g_browser_process ||
        !g_browser_process->local_state()) {
      return;
    }
    ScopedListPrefUpdate update(g_browser_process->local_state(),
                                prefs::kProfilesLastActive);
    base::ListValue& list = update.Get();
    list.EraseIf([&on_screen](const base::Value& value) {
      return !value.is_string() || !on_screen.contains(value.GetString());
    });
  }

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override {
    Unwatch(profile);
  }

  // BrowserCollectionObserver:
  void OnBrowserCreated(BrowserWindowInterface* browser) override {
    // P3: a shared profile's window merges its Favorites once restored.
    NoteBrowserCreatedForFavorites(browser);
    // A window a handoff is waiting for: in place before it is first shown
    // (Browser::Create tells observers before its caller shows the window).
    Profile* profile = browser->GetProfile();
    if (IsHandoffWindow(browser) && profile && profile->IsRegularProfile() &&
        browser->GetWindow()) {
      const auto it = expected_frames_.find(IdentityKeyOf(profile));
      if (it != expected_frames_.end()) {
        const auto [frame, display_id] = it->second;
        expected_frames_.erase(it);
        if (DisplayStillThere(display_id)) {
          browser->GetWindow()->SetBounds(frame);
        }
      }
    }
  }
  void OnBrowserClosed(BrowserWindowInterface* browser) override {
    ForgetHidden(browser);
    if (Quitting()) {
      return;  // Session restore keeps the hidden windows; see the spec.
    }
    // The user closed the window on screen: the windows hidden behind it (its
    // other Identities' Spaces) close with it, as one window would. Before,
    // the most recently hidden one came back (MaybeReshowHidden), so closing
    // "the" window showed another one. Each keeps its tabs in its profile's
    // session (closing a profile's last window keeps it for the next one,
    // SessionService::WindowClosing) and its Favorites (PinnedTabService), and
    // its profile stays loaded, so its Spaces stay in the bar.
    const uintptr_t closed = KeyOf(browser);
    std::vector<base::WeakPtr<BrowserWindowInterface>> group;
    std::erase_if(hidden_, [&](const Hidden& entry) {
      if (entry.window && entry.stands_in == closed) {
        group.push_back(entry.window);
        return true;
      }
      return !entry.window;
    });
    for (const auto& weak : group) {
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(
              [](base::WeakPtr<BrowserWindowInterface> weak) {
                BrowserWindowInterface* window = weak.get();
                if (!window || window->IsDeleteScheduled() || Quitting() ||
                    !window->GetWindow()) {
                  return;
                }
                // A "Leave site?" prompt must be seen to be answered.
                if (HasLeavePrompt(window)) {
                  window->GetWindow()->ShowInactive();
                }
                window->GetWindow()->Close();
              },
              weak));
    }
    // Not from inside the close: the collection is still being updated.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&IdentityDirectory::MaybeReshowHidden,
                                  base::Unretained(this)));
  }

  // Closing the last window the user can reach (visible, or minimised in the
  // Dock) must not leave the app with only ordered-out windows: macOS would
  // show no window, and a Dock click would open a new one
  // (applicationShouldHandleReopen) while the hidden ones stayed hidden.
  // So the most recently hidden window comes back.
  void MaybeReshowHidden() {
    GlobalBrowserCollection* browsers = GlobalBrowserCollection::GetInstance();
    // While the app is hidden (⌘H) every window reports not visible; a window
    // closed then (window.close(), a crash) must not unhide the app.
    if (!browsers || IsAppHidden()) {
      return;
    }
    int reachable = 0;
    browsers->ForEach([&](BrowserWindowInterface* browser) {
      if (IsHandoffWindow(browser) && !IsHidden(browser)) {
        const ui::BaseWindow* window = browser->GetWindow();
        if (window && (window->IsVisible() || window->IsMinimized())) {
          ++reachable;
        }
      }
      return true;
    });
    int hidden = 0;
    BrowserWindowInterface* recent = MostRecentHidden(&hidden);
    if (!identity::ShouldReshowHidden(reachable, hidden, Quitting()) ||
        !recent) {
      return;
    }
    ForgetHidden(recent);
    // Only take the focus when the app has it already.
    if (IsAppActive()) {
      recent->GetWindow()->Show();
      recent->GetWindow()->Activate();
    } else {
      recent->GetWindow()->ShowInactive();
    }
  }

  bool started_ = false;
  std::set<Profile*> profiles_;
  std::map<Profile*, base::CallbackListSubscription> spaces_;
  std::map<Profile*, std::unique_ptr<ScopedProfileKeepAlive>> keep_alives_;
  struct Hidden {
    base::WeakPtr<BrowserWindowInterface> window;
    // The window on screen in its place (KeyOf; only compared, never used).
    uintptr_t stands_in = 0;
  };
  static uintptr_t KeyOf(BrowserWindowInterface* browser) {
    return reinterpret_cast<uintptr_t>(browser);
  }
  std::vector<Hidden> hidden_;
  // profile_key -> where its next window goes (ExpectWindow).
  std::map<std::string, std::pair<gfx::Rect, std::optional<int64_t>>>
      expected_frames_;
  // profile_key -> the token of the opening in progress.
  std::map<std::string, int> opening_;
  int next_opening_token_ = 0;
  base::CallbackListSubscription closing_all_;
  std::vector<std::string> recent_;
  base::RepeatingClosureList callbacks_;
  base::ScopedObservation<ProfileManager, ProfileManagerObserver>
      manager_observation_{this};
  base::ScopedMultiSourceObservation<Profile, ProfileObserver>
      profile_observations_{this};
  base::ScopedObservation<GlobalBrowserCollection, BrowserCollectionObserver>
      browsers_observation_{this};
};

// `profile`'s most recently active normal tabbed window, if any.
BrowserWindowInterface* FirstHandoffWindowOf(Profile* profile) {
  BrowserWindowInterface* found = nullptr;
  if (GlobalBrowserCollection* browsers =
          GlobalBrowserCollection::GetInstance()) {
    browsers->ForEach(
        [&](BrowserWindowInterface* browser) {
          if (IsHandoffWindow(browser) && browser->GetProfile() == profile) {
            found = browser;
            return false;
          }
          return true;
        },
        BrowserCollection::Order::kActivation);
  }
  return found;
}

identity::Frame FrameOf(const gfx::Rect& rect) {
  return {rect.x(), rect.y(), rect.width(), rect.height()};
}

gfx::Rect RectOf(const identity::Frame& frame) {
  return gfx::Rect(frame.x, frame.y, frame.width, frame.height);
}

int64_t DisplayOf(const gfx::Rect& rect) {
  const display::Screen* screen = display::Screen::Get();
  return screen ? screen->GetDisplayMatching(rect).id()
                : display::kInvalidDisplayId;
}

// A window with a sheet (a window- or tab-modal dialog) is never ordered
// out: AppKit loses a sheet whose window gets -orderOut:
// (native_widget_ns_window_bridge.mm, crbug.com/667602). The handoff then
// keeps it visible behind the target, like the fullscreen fallback.
bool HasModalSheet(BrowserWindowInterface* browser) {
  BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser);
  views::Widget* widget = view ? view->GetWidget() : nullptr;
  if (!widget) {
    return false;
  }
  for (views::Widget* owned :
       views::Widget::GetAllOwnedWidgets(widget->GetNativeView())) {
    if (owned && owned->IsVisible() && owned->widget_delegate() &&
        owned->widget_delegate()->GetModalType() !=
            ui::mojom::ModalType::kNone) {
      return true;
    }
  }
  return false;
}

identity::CurrentWindowState StateOf(BrowserWindowInterface* browser) {
  const ui::BaseWindow* window = browser->GetWindow();
  identity::CurrentWindowState state;
  state.is_minimized = window->IsMinimized();
  state.is_fullscreen = window->IsFullscreen();
  // A minimised window's frame is where it would be restored to.
  const gfx::Rect bounds =
      state.is_minimized ? window->GetRestoredBounds() : window->GetBounds();
  state.frame = FrameOf(bounds);
  state.display_id = DisplayOf(bounds);
  return state;
}

// The second half of a handoff, once the target window exists. Order matters
// (identity::PlanHandoff): the target is placed and shown first, and only
// then is the current window ordered out, so the app always has a visible
// window and macOS never activates another app in between.
void FinishHandoff(base::WeakPtr<BrowserWindowInterface> weak_from,
                   base::WeakPtr<BrowserWindowInterface> weak_target,
                   identity::HandoffPlan plan,
                   std::string space_id) {
  BrowserWindowInterface* target = weak_target.get();
  // Only a normal tabbed window of a regular profile takes `from`'s place;
  // never a popup, app, Little or off-the-record window.
  if (!IsHandoffWindow(target) || !target->GetProfile() ||
      !target->GetProfile()->IsRegularProfile()) {
    return;
  }
  ui::BaseWindow* window = target->GetWindow();
  if (plan.frame && DisplayStillThere(plan.display_id)) {
    window->SetBounds(RectOf(*plan.frame));
  }
  if (SpacesReady(target->GetProfile()) &&
      ShownSpaceIdFor(target) != space_id) {
    SwitchSpace(target, space_id);
  }
  IdentityDirectory::Get().ForgetHidden(target);
  window->Show();
  window->Activate();

  BrowserWindowInterface* from = weak_from.get();
  if (!plan.hide_current || !from || from == target ||
      from->IsDeleteScheduled() || !from->GetWindow()->IsVisible() ||
      HasModalSheet(from)) {
    return;
  }
  // views::Widget::Hide -> NativeWidgetMac::Hide -> -orderOut: on macOS
  // (BrowserView::Hide, native_widget_ns_window_bridge.mm). The window keeps
  // its tabs, its Space and its place in the session, and its profile stays
  // loaded, so its Identity stays in the bar. Closing it instead would let
  // Chromium unload the profile with its last window, and the Identity would
  // drop out of the bar; minimising would animate into the Dock and break the
  // "same window" illusion. Closing the window on screen closes it too
  // (OnBrowserClosed), and a quit restores only the profiles that were on
  // screen (OnClosingAllBrowsers).
  from->GetWindow()->Hide();
  IdentityDirectory::Get().RememberHidden(from, target);
}

}  // namespace

bool IdentitiesEnabled() {
  return base::FeatureList::IsEnabled(kRamosusIdentities);
}

bool TuckAwayIdentityWindow(BrowserWindowInterface* browser,
                            BrowserWindowInterface* keep_visible) {
  if (!IdentitiesEnabled() || Quitting() || !browser || !keep_visible ||
      browser == keep_visible || !IsHandoffWindow(browser) ||
      !IsHandoffWindow(keep_visible) || !browser->GetProfile() ||
      !browser->GetProfile()->IsRegularProfile() ||
      browser->IsDeleteScheduled() || keep_visible->IsDeleteScheduled() ||
      !browser->GetWindow()->IsVisible() ||
      !keep_visible->GetWindow()->IsVisible() || HasModalSheet(browser)) {
    return false;
  }
  // Same ordering rule as FinishHandoff: the window that stays is in front
  // before the other is ordered out, so macOS never activates another app.
  keep_visible->GetWindow()->Show();
  keep_visible->GetWindow()->Activate();
  browser->GetWindow()->Hide();
  IdentityDirectory::Get().RememberHidden(browser, keep_visible);
  return true;
}

std::string IdentityKeyOf(Profile* profile) {
  return profile->GetOriginalProfile()->GetPath().BaseName().AsUTF8Unsafe();
}

bool IdentityBar::HasOtherIdentities() const {
  return std::ranges::any_of(entries, [](const identity::BarEntry& entry) {
    return entry.mark.has_value();
  });
}

IdentityBar IdentityBarFor(BrowserWindowInterface* browser) {
  IdentityBar bar;
  Profile* own = browser->GetProfile();
  // An incognito or Guest window keeps the plain bar: it has no Identity to
  // hand off from, and must not list other profiles' Spaces.
  if (!own || !own->IsRegularProfile()) {
    return bar;
  }
  IdentityDirectory& directory = IdentityDirectory::Get();
  directory.Start();
  ProfileManager* manager =
      g_browser_process ? g_browser_process->profile_manager() : nullptr;
  ProfileAttributesStorage* storage =
      manager ? &manager->GetProfileAttributesStorage() : nullptr;

  std::vector<identity::IdentityInfo> identities;
  std::vector<identity::SpaceRef> spaces;
  auto add = [&](Profile* profile, bool is_current) {
    if (!SpacesReady(profile)) {
      return;
    }
    ProfileAttributesEntry* entry =
        storage ? storage->GetProfileAttributesWithPath(profile->GetPath())
                : nullptr;
    // A profile the user removed from the picker (omitted) stays out.
    if (!is_current && (!entry || entry->IsOmitted())) {
      return;
    }
    const std::string key = IdentityKeyOf(profile);
    const std::u16string name = entry ? entry->GetName() : std::u16string();
    identities.push_back({key, name, is_current});
    bar.names[key] = name;
    const std::vector<SpaceInfo> list =
        is_current ? ListSpaces(browser) : ListSpaces(profile);
    for (const SpaceInfo& info : list) {
      spaces.push_back({key, info.id, info.name, info.icon,
                        is_current && info.active, info.light,
                        info.tab_count});
    }
  };
  bar.current_key = IdentityKeyOf(own);
  add(own, /*is_current=*/true);
  // One window (kRamosusSpacesFromOtherProfiles off, the default): only this
  // profile's Spaces, so no choice in the bar, the Space list or ⌘K ever
  // hands the window off to another profile's window.
  if (OtherProfilesInBar()) {
    for (Profile* profile : directory.profiles()) {
      if (profile != own) {
        add(profile, /*is_current=*/false);
      }
    }
  }
  bar.entries =
      identity::MergeBarOrder(identities, spaces, IdentityBarOrder(own));
  return bar;
}

Profile* IdentityProfileForKey(BrowserWindowInterface* browser,
                               const std::string& profile_key) {
  Profile* own = browser ? browser->GetProfile() : nullptr;
  if (own && own->IsRegularProfile() && IdentityKeyOf(own) == profile_key) {
    return own->GetOriginalProfile();
  }
  return IdentityDirectory::Get().ProfileForKey(profile_key);
}

base::CallbackListSubscription AddIdentityBarCallback(
    base::RepeatingClosure callback) {
  return IdentityDirectory::Get().Add(std::move(callback));
}

void SetIdentityBarOrderFor(BrowserWindowInterface* browser,
                            std::vector<std::string> keys) {
  // One bar for every window: the order goes to every loaded Identity, so a
  // handoff to another profile's window shows the chips where the user put
  // them (each profile keeps a copy; the stored keys name Spaces of all of
  // them and nothing else).
  IdentityDirectory& directory = IdentityDirectory::Get();
  Profile* own = browser->GetProfile();
  for (Profile* profile : directory.profiles()) {
    if (profile != own) {
      SetIdentityBarOrder(profile, keys);
    }
  }
  SetIdentityBarOrder(own, std::move(keys));
  directory.Notify();
}

void SwitchToIdentitySpace(BrowserWindowInterface* from,
                           const std::string& profile_key,
                           const std::string& space_id) {
  if (!from || from->IsDeleteScheduled()) {
    return;
  }
  IdentityDirectory& directory = IdentityDirectory::Get();
  directory.Start();
  Profile* own = from->GetProfile();
  Profile* profile = own && own->IsRegularProfile() &&
                             IdentityKeyOf(own) == profile_key
                         ? own
                         : directory.ProfileForKey(profile_key);
  if (!profile) {
    return;  // Not loaded (locked, left out, or gone).
  }
  directory.NoteShown(identity::BarKey(profile_key, space_id));

  // The target profile's windows, most recently active first.
  std::vector<BrowserWindowInterface*> windows;
  std::vector<identity::WindowCandidate> candidates;
  if (GlobalBrowserCollection* browsers =
          GlobalBrowserCollection::GetInstance()) {
    browsers->ForEach(
        [&](BrowserWindowInterface* browser) {
          if (browser != from && IsHandoffWindow(browser) &&
              browser->GetProfile() == profile) {
            windows.push_back(browser);
            candidates.push_back({ShownSpaceIdFor(browser) == space_id,
                                  directory.IsHidden(browser)});
          }
          return true;
        },
        BrowserCollection::Order::kActivation);
  }

  if (profile == own) {
    // One of this window's own Spaces. If a handoff hid a window of this
    // profile that shows it (one Space per window), bring that window back
    // in this one's place rather than offering "Move Here"; otherwise switch
    // in place as without the flag.
    for (size_t i = 0; i < windows.size(); ++i) {
      if (candidates[i].shows_space && candidates[i].hidden_by_handoff &&
          ShownSpaceIdFor(from) != space_id) {
        identity::TargetWindowState target{
            true, FrameOf(windows[i]->GetWindow()->GetBounds()),
            windows[i]->GetWindow()->IsFullscreen()};
        FinishHandoff(from->GetWeakPtr(), windows[i]->GetWeakPtr(),
                      identity::PlanHandoff(StateOf(from), target), space_id);
        return;
      }
    }
    SwitchSpace(from, space_id);
    return;
  }

  const int pick = identity::PickTargetWindow(candidates);
  identity::TargetWindowState target;
  if (pick >= 0) {
    const ui::BaseWindow* window = windows[pick]->GetWindow();
    target = {true, FrameOf(window->GetBounds()), window->IsFullscreen()};
  }
  const identity::HandoffPlan plan =
      identity::PlanHandoff(StateOf(from), target);
  if (pick >= 0) {
    FinishHandoff(from->GetWeakPtr(), windows[pick]->GetWeakPtr(), plan,
                  space_id);
    return;
  }
  // The Identity is loaded but has no window: open one (session restore of
  // that profile may bring back its windows; the callback gets the one to
  // use), then finish the handoff in it. The new window first appears at
  // Chromium's default frame and is moved a moment later; see the spec.
  const int token = directory.BeginOpening(profile_key);
  if (!token) {
    return;
  }
  if (plan.frame && DisplayStillThere(plan.display_id)) {
    directory.ExpectWindow(profile_key, RectOf(*plan.frame), plan.display_id);
  }
  profiles::OpenBrowserWindowForProfile(
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> from,
             identity::HandoffPlan plan, std::string space_id,
             std::string key, int token, base::FilePath profile_path,
             BrowserWindowInterface* opened) {
            IdentityDirectory& directory = IdentityDirectory::Get();
            directory.EndOpening(key, token);
            directory.ForgetExpectedWindow(key);
            // The callback gets the first window of any type made for the
            // profile (BrowserAddedForProfileObserver, profile_window.cc): a
            // restored popup, app or Little window, or an off-the-record one
            // when incognito is forced. Only a normal tabbed window of the
            // profile itself is handed off to; else nothing is hidden.
            ProfileManager* manager = g_browser_process
                                          ? g_browser_process->profile_manager()
                                          : nullptr;
            Profile* profile =
                manager ? manager->GetProfileByPath(profile_path) : nullptr;
            if (!profile ||
                !(IsHandoffWindow(opened) && opened->GetProfile() == profile)) {
              opened = profile ? FirstHandoffWindowOf(profile) : nullptr;
            }
            if (opened) {
              FinishHandoff(std::move(from), opened->GetWeakPtr(), plan,
                            std::move(space_id));
            }
          },
          from->GetWeakPtr(), plan, space_id, profile_key, token,
          profile->GetPath()),
      /*always_create=*/false, /*is_new_profile=*/false,
      /*open_command_line_urls=*/false, profile);
}

void SwitchToIdentitySpaceSoon(BrowserWindowInterface* from,
                               const std::string& profile_key,
                               const std::string& space_id) {
  if (!from) {
    return;
  }
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<BrowserWindowInterface> weak,
                        std::string key, std::string id) {
                       if (BrowserWindowInterface* browser = weak.get()) {
                         SwitchToIdentitySpace(browser, key, id);
                       }
                     },
                     from->GetWeakPtr(), profile_key, space_id));
}

bool SpaceSearchAvailable(BrowserWindowInterface* browser) {
  if (!IdentitiesEnabled() || !browser) {
    return false;
  }
  Profile* profile = browser->GetProfile();
  return profile && profile->IsRegularProfile() && SpacesReady(profile);
}

SpaceCatalog SpaceCatalogFor(BrowserWindowInterface* browser) {
  SpaceCatalog catalog;
  if (!SpaceSearchAvailable(browser)) {
    return catalog;
  }
  IdentityBar bar = IdentityBarFor(browser);
  catalog.current_key = bar.current_key;
  const std::string shown = ShownSpaceIdFor(browser);
  if (!shown.empty()) {
    catalog.shown_key = identity::BarKey(bar.current_key, shown);
  }
  // Recency: Spaces shown since launch first, then what each window shows,
  // most recently active window first (covers windows the user switched to
  // with the Window menu or ⌘`, which no Spaces change reports).
  IdentityDirectory& directory = IdentityDirectory::Get();
  std::vector<std::string> recent = directory.recent();
  if (GlobalBrowserCollection* browsers =
          GlobalBrowserCollection::GetInstance()) {
    browsers->ForEach(
        [&](BrowserWindowInterface* window) {
          Profile* profile = window->GetProfile();
          if (IsHandoffWindow(window) && profile &&
              profile->IsRegularProfile()) {
            const std::string id = ShownSpaceIdFor(window);
            if (!id.empty()) {
              recent.push_back(identity::BarKey(IdentityKeyOf(profile), id));
            }
          }
          return true;
        },
        BrowserCollection::Order::kActivation);
  }
  catalog.items = identity::SearchItemsFor(bar.entries, bar.names, recent);
  return catalog;
}

}  // namespace mori

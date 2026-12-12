// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_page_binding.h"

#include <algorithm>
#include <map>
#include <memory>
#include <set>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/tab_list/tab_removed_reason.h"
#include "chrome/browser/ui/browser_tabrestore.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/views/ramosus/ramosus_activities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_auto_rules.h"
#include "chrome/browser/ui/views/ramosus/ramosus_favicons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_folders.h"
#include "chrome/browser/ui/views/ramosus/ramosus_recent_order.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "chrome/browser/ui/views/ramosus/ramosus_tab_list.h"
#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"
#include "chrome/browser/ui/views/ramosus/ramosus_trails.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace_hooks.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/tabs/public/tab_interface.h"
#include "chrome/common/webui_url_constants.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"

namespace mori {

namespace {

using workspace::Container;
using workspace::Page;

int64_t Now() {
  return base::Time::Now().ToDeltaSinceWindowsEpoch().InMicroseconds();
}

// A tab's page id, kept with its WebContents.
class PageTag : public content::WebContentsUserData<PageTag> {
 public:
  PageTag(content::WebContents* contents, std::string id)
      : content::WebContentsUserData<PageTag>(*contents), id_(std::move(id)) {}
  const std::string& id() const { return id_; }

 private:
  friend class content::WebContentsUserData<PageTag>;
  std::string id_;
  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(PageTag);

// A tab opened in the background and not selected since (this run only;
// a restored tab is never marked, so it counts as seen). AU-05.
class UnseenTag : public content::WebContentsUserData<UnseenTag> {
 public:
  explicit UnseenTag(content::WebContents* contents)
      : content::WebContentsUserData<UnseenTag>(*contents) {}

 private:
  friend class content::WebContentsUserData<UnseenTag>;
  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(UnseenTag);

// Window data read by session restore before the window has a tracker.
std::map<BrowserWindowInterface*, std::map<std::string, std::string>>&
RestoredWindowData() {
  static base::NoDestructor<
      std::map<BrowserWindowInterface*, std::map<std::string, std::string>>>
      data;
  return *data;
}

// On a tab closed by ScopedKeepPagesOnClose::Close.
const char kKeepPageOnCloseKey[] = "mori_keep_page_on_close";

std::map<BrowserWindowInterface*, int>& KeepOnClose() {
  static base::NoDestructor<std::map<BrowserWindowInterface*, int>> keep;
  return *keep;
}

// New Tab in Activity: the next tab inserted into the window goes there.
std::map<BrowserWindowInterface*, std::string>& NextTabActivity() {
  static base::NoDestructor<std::map<BrowserWindowInterface*, std::string>>
      next;
  return *next;
}

// Page ids closed by Save for Later, and the Space they go to.
std::set<std::string>& ClosingForLater() {
  static base::NoDestructor<std::set<std::string>> ids;
  return *ids;
}

std::string NewId() {
  return base::Uuid::GenerateRandomV4().AsLowercaseString();
}

std::string UrlOf(content::WebContents* contents) {
  GURL url = contents->GetLastCommittedURL();
  if (!url.is_valid() || url.is_empty()) {
    url = contents->GetVisibleURL();
  }
  return url.spec();
}

// The container a live tab's state implies, for tabs outside Activities.
Container DerivedContainer(const tabs::TabInterface* tab) {
  if (tab->IsPinned()) {
    return Container::kFavorite;
  }
  if (GetTabFolder(tab)) {
    return Container::kPinned;
  }
  return Container::kRecent;
}

class WindowTracker;

std::map<BrowserWindowInterface*, std::unique_ptr<WindowTracker>>&
Trackers() {
  static base::NoDestructor<
      std::map<BrowserWindowInterface*, std::unique_ptr<WindowTracker>>>
      trackers;
  return *trackers;
}

// Follows one window's tab strip (NEXT_GEN_SPEC 3.4, 3.5).
class WindowTracker : public TabStripModelObserver {
 public:
  WindowTracker(BrowserWindowInterface* browser, WorkspaceService* service)
      : browser_(browser), service_(service) {
    close_subscription_ = browser->RegisterBrowserDidClose(base::BindRepeating(
        [](BrowserWindowInterface* browser) {
          KeepOnClose().erase(browser);
          RestoredWindowData().erase(browser);
          NextTabActivity().erase(browser);
          // Deleted after the notification returns.
          auto it = Trackers().find(browser);
          if (it != Trackers().end()) {
            std::unique_ptr<WindowTracker> tracker = std::move(it->second);
            Trackers().erase(it);
            // Deaf from now on: another window closing in the same quit
            // notifies Spaces changes, and this window is gone.
            tracker->Shutdown();
            base::SingleThreadTaskRunner::GetCurrentDefault()->DeleteSoon(
                FROM_HERE, std::move(tracker));
          }
        }));
    if (auto it = RestoredWindowData().find(browser);
        it != RestoredWindowData().end()) {
      if (auto activities = it->second.find(kWindowActivitiesKey);
          activities != it->second.end()) {
        RestoreOpenActivities(browser, activities->second);
      }
      if (auto space = it->second.find(kWindowSpaceKey);
          space != it->second.end()) {
        remembered_space_ = space->second;
      }
      RestoredWindowData().erase(it);
    }
    browser->GetTabStripModel()->AddObserver(this);
    spaces_subscription_ = AddSpacesChangedCallback(
        browser->GetProfile(),
        base::BindRepeating(&WindowTracker::OnSpacesChanged,
                            weak_factory_.GetWeakPtr()));
    changed_subscription_ = service_->AddChangedCallback(base::BindRepeating(
        &WindowTracker::OnWorkspaceChanged, weak_factory_.GetWeakPtr()));
    service_->WhenLoaded(base::BindOnce(&WindowTracker::BindAll,
                                        weak_factory_.GetWeakPtr()));
  }
  ~WindowTracker() override = default;

  // The window closed: closed tabs still waiting are recorded now, then no
  // callback, timer or posted task reaches this tracker again.
  void Shutdown() {
    if (flush_posted_) {
      FlushClosed();
    }
    dwell_.Stop();
    spaces_subscription_ = {};
    changed_subscription_ = {};
    weak_factory_.InvalidateWeakPtrs();
    if (TabStripModel* model = browser_->GetTabStripModel()) {
      model->RemoveObserver(this);
    }
    browser_ = nullptr;
  }

  WorkspaceService* service() { return service_; }

  // The Spaces (still kept in Ramosus Spaces.json) as model records, so pages
  // can name them (NEXT_GEN_SPEC 4.6).
  void SyncSpaces() {
    if (!service_->loaded() || !SpacesReady(browser_->GetProfile())) {
      return;
    }
    const std::vector<SpaceInfo> spaces = ListSpaces(browser_->GetProfile());
    for (size_t i = 0; i < spaces.size(); ++i) {
      workspace::Space space;
      auto it = service_->model().spaces.find(spaces[i].id);
      if (it != service_->model().spaces.end()) {
        space = it->second;
      }
      space.id = spaces[i].id;
      space.name = base::UTF16ToUTF8(spaces[i].name);
      space.icon = spaces[i].icon;
      space.light = spaces[i].light;
      space.pos = static_cast<int>(i);
      if (it == service_->model().spaces.end() || !(it->second == space)) {
        service_->PutSpace(space);
      }
    }
  }

  void OnSpacesChanged() {
    SyncSpaces();
    if (!bound_) {
      BindAll();
    }
  }

  // Every tab gets a page; pages follow their tabs' state. Waits for both
  // the workspace and the Spaces to load.
  void BindAll() {
    if (!service_->loaded() || !SpacesReady(browser_->GetProfile())) {
      return;
    }
    SyncSpaces();
    // One Space per window (3.6): chosen before the tabs get pages, so
    // they are filed under it.
    EnsureWindowSpace(browser_, remembered_space_);
    bound_ = true;
    TabStripModel* model = browser_->GetTabStripModel();
    for (int i = 0; i < model->count(); ++i) {
      Bind(model->GetTabAtIndex(i), /*inserted=*/false);
    }
  }

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override {
    if (!bound_ && change.type() != TabStripModelChange::kReplaced) {
      return;
    }
    if (change.type() == TabStripModelChange::kInserted) {
      for (const auto& inserted : change.GetInsert()->contents) {
        Bind(inserted.tab, /*inserted=*/true);
      }
    } else if (change.type() == TabStripModelChange::kRemoved) {
      for (const auto& removed : change.GetRemove()->contents) {
        OnRemoved(tab_strip_model, removed);
      }
    } else if (change.type() == TabStripModelChange::kReplaced) {
      // Discarding swaps the WebContents; the page belongs to the entry.
      const auto* replace = change.GetReplace();
      if (std::optional<std::string> id = PageIdOf(replace->old_contents)) {
        replace->new_contents->RemoveUserData(PageTag::UserDataKey());
        PageTag::CreateForWebContents(replace->new_contents, *id);
      }
      ScheduleReconcile();
    } else if (change.type() == TabStripModelChange::kMoved) {
      ScheduleReconcile();
    }
    if (selection.active_tab_changed() && selection.new_tab) {
      OnActivated(selection.new_tab);
    }
  }

  // The window closes: its tabs are saved as its Space's (3.6).
  void WillCloseAllTabs(TabStripModel* model) override {
    SaveWindowSpaceOnClose(browser_);
  }

  void OnTabChangedAt(tabs::TabInterface* tab,
                      TabChangeType change_type) override {
    if (change_type == TabChangeType::kAll) {
      ScheduleReconcile();
    }
  }

  void OnTabPinnedStateChanged(tabs::TabInterface* tab, int index) override {
    ScheduleReconcile();
  }

  // A split made, changed or undone: the Activity's Scene follows, once the
  // change settles (an intermediate ratio is not recorded).
  void OnSplitTabChanged(const SplitTabChange& change) override {
    if (!bound_ || scene_posted_) {
      return;
    }
    scene_posted_ = true;
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<WindowTracker> self) {
              if (self) {
                self->scene_posted_ = false;
                RecordActivityScenes(self->browser_);
              }
            },
            weak_factory_.GetWeakPtr()),
        base::Milliseconds(300));
  }

 private:
  std::string SpaceId() const { return WorkspaceSpaceOf(browser_); }

  void Bind(tabs::TabInterface* tab, bool inserted) {
    content::WebContents* contents = tab ? tab->GetContents() : nullptr;
    if (!contents) {
      return;
    }
    const workspace::Model& model = service_->model();
    if (std::optional<std::string> id = PageIdOf(contents)) {
      auto it = model.pages.find(*id);
      if (it != model.pages.end()) {
        Page page = it->second;
        // Back from the Archive or Later (Undo Clear, Reopen Closed Tab):
        // Today again.
        if (page.container == Container::kArchive ||
            page.container == Container::kLater) {
          workspace::RestorePage op;
          op.page = page.id;
          op.container = DerivedContainer(tab);
          op.pos = 0;
          service_->Apply(op);
          it = model.pages.find(*id);
          if (it == model.pages.end()) {
            return;
          }
          page = it->second;
        }
        // Another tab already holds this page (a duplicate restore): give
        // this tab its own page.
        tabs::TabInterface* holder = TabForPage(browser_->GetProfile(), *id);
        if (holder && holder != tab) {
          SetPageId(contents, NewPage(tab, Container::kRecent, *id));
          return;
        }
        page.was_live = true;
        if (page.container == Container::kActivity) {
          NoteActivityOpenIn(browser_, page.activity_id);
        } else {
          page.space_id = page.container == Container::kFavorite
                              ? std::string()
                              : SpaceId();
        }
        page.url = UrlOf(contents);
        page.title = base::UTF16ToUTF8(contents->GetTitle());
        service_->PutPage(page);
        return;
      }
    }
    // A new page (3.5): rules 2-6 here; an opener in an Activity puts it
    // there once Activities are live (S8), else Recent.
    std::string opener_page;
    if (inserted) {
      TabStripModel* strip = browser_->GetTabStripModel();
      const int index = strip->GetIndexOfTab(tab);
      if (index != TabStripModel::kNoTab) {
        if (tabs::TabInterface* opener = strip->GetOpenerOfTabAt(index)) {
          opener_page = PageIdOf(opener->GetContents()).value_or("");
        }
      }
    }
    std::string activity;
    if (inserted) {
      if (auto next = NextTabActivity().find(browser_);
          next != NextTabActivity().end()) {
        activity = next->second;
        NextTabActivity().erase(next);
      } else if (!opener_page.empty() &&
                 contents->GetVisibleURL() !=
                     GURL(chrome::kChromeUINewTabURL)) {
        // Not a new-tab page (Clear's blank tab, ⌘T): those go to Today.
        // A link opened from an Activity's page stays in it, Loose (3.5).
        auto opener = model.pages.find(opener_page);
        if (opener != model.pages.end() &&
            opener->second.container == Container::kActivity) {
          activity = opener->second.activity_id;
        }
      }
    }
    if (!activity.empty() && DerivedContainer(tab) == Container::kRecent) {
      auto it = model.activities.find(activity);
      if (it != model.activities.end()) {
        Page page;
        page.id = NewId();
        page.space_id = it->second.space_id;
        page.container = Container::kActivity;
        page.activity_id = activity;
        page.path_id = it->second.current_path_id;
        page.url = UrlOf(contents);
        page.title = base::UTF16ToUTF8(contents->GetTitle());
        page.opener_id = opener_page;
        page.was_live = true;
        page.created = page.updated = page.last_active = Now();
        service_->PutPage(page);
        SetPageId(contents, page.id);
        if (!tab->IsActivated()) {
          UnseenTag::CreateForWebContents(contents);
        }
        NoteActivityOpenIn(browser_, activity);
        RefreshSidebarRows();
        return;
      }
    }
    SetPageId(contents, NewPage(tab, DerivedContainer(tab), opener_page));
    if (inserted && !tab->IsActivated()) {
      UnseenTag::CreateForWebContents(contents);
    }
  }

  std::string NewPage(tabs::TabInterface* tab,
                      Container container,
                      const std::string& opener) {
    content::WebContents* contents = tab->GetContents();
    Page page;
    page.id = NewId();
    page.space_id = container == Container::kFavorite ? std::string() : SpaceId();
    page.container = container;
    page.pos = 0;
    page.url = UrlOf(contents);
    page.title = base::UTF16ToUTF8(contents->GetTitle());
    page.opener_id = opener;
    page.was_live = true;
    if (std::optional<FolderInfo> folder = GetTabFolder(tab)) {
      page.folder = GetTabFolderData(contents);
    }
    page.created = page.updated = page.last_active = Now();
    service_->PutPage(page);
    return page.id;
  }

  void OnRemoved(TabStripModel* strip,
                 const TabStripModelChange::RemovedTab& removed) {
    if (removed.remove_reason != TabRemovedReason::kDeleted &&
        removed.remove_reason != TabRemovedReason::kDeletedAndExpandSidePanel) {
      return;  // Moved to another window: its tracker binds it there.
    }
    content::WebContents* contents = removed.contents;
    std::optional<std::string> id =
        contents ? PageIdOf(contents) : std::nullopt;
    if (!id) {
      return;
    }
    const workspace::Model& model = service_->model();
    auto it = model.pages.find(*id);
    if (it == model.pages.end()) {
      return;
    }
    Page page = it->second;
    // Window closing or quitting: the session keeps the tab.
    if (strip->closing_all()) {
      return;
    }
    page.url = UrlOf(contents);
    page.title = base::UTF16ToUTF8(contents->GetTitle());
    const std::vector<std::string> open = OpenActivities(browser_);
    const bool activity_open =
        std::ranges::find(open, page.activity_id) != open.end();
    // A Space switch or a pause: the page stays put, saved, and keeps its
    // was_live (Resume reopens the pages that were tabs).
    if (KeepOnClose()[browser_] > 0 ||
        contents->GetUserData(kKeepPageOnCloseKey) ||
        (page.container == Container::kActivity && !activity_open)) {
      page.nav_hash = service_->SaveNavigation(contents);
      // A Space switch: no longer a tab (an Activity keeps was_live, which
      // Resume uses).
      if (page.container != Container::kActivity) {
        page.was_live = false;
      }
      service_->PutPage(page);
      return;
    }
    page.nav_hash = service_->SaveNavigation(contents);
    page.was_live = false;
    service_->PutPage(page);
    // An Activity's Kept page stays in it (as folder tabs do), saved.
    if (page.container == Container::kActivity && page.kept) {
      return;
    }
    if (ClosingForLater().erase(*id)) {
      later_.push_back(*id);
    } else {
      archive_.push_back(*id);
    }
    // One op per task: Clear closes many tabs in one go (one Undo step,
    // one checkpoint).
    if (!flush_posted_) {
      flush_posted_ = true;
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&WindowTracker::FlushClosed,
                                    weak_factory_.GetWeakPtr()));
    }
  }

  void FlushClosed() {
    flush_posted_ = false;
    if (!archive_.empty()) {
      workspace::ArchivePages op;
      op.pages = std::move(archive_);
      archive_.clear();
      const size_t count = op.pages.size();
      service_->Apply(op, browser_,
                      count == 1 ? "Closed a tab"
                                 : "Closed " + base::NumberToString(count) +
                                       " tabs");
    }
    if (!later_.empty()) {
      std::vector<workspace::Op> ops;
      for (const std::string& id : later_) {
        workspace::MovePage move;
        move.page = id;
        move.container = Container::kLater;
        move.pos = 0;
        ops.push_back(move);
      }
      later_.clear();
      service_->ApplyAll(ops, browser_, "Saved for later");
    }
  }

  void OnActivated(tabs::TabInterface* tab) {
    if (content::WebContents* contents = tab->GetContents()) {
      contents->RemoveUserData(UnseenTag::UserDataKey());
      ClearPeripheralSignal(contents);
    }
    EndFocusIfOutside(tab);
    dwell_.Start(FROM_HERE, base::Milliseconds(1000),
                 base::BindOnce(&WindowTracker::Touch,
                                weak_factory_.GetWeakPtr(), tab->GetHandle()));
  }

  // Focus ends when a tab outside the focused Activity is chosen (7.7).
  void EndFocusIfOutside(tabs::TabInterface* tab) {
    std::optional<std::string> focused = FocusedActivity(browser_);
    if (!focused) {
      return;
    }
    std::optional<ActivitySlot> slot = ActivitySlotOf(browser_, tab);
    if (!slot || slot->id != *focused) {
      SetFocusedActivity(browser_, std::nullopt);
    }
  }

  // The tab stayed selected: it was used (5.2).
  void Touch(tabs::TabHandle handle) {
    tabs::TabInterface* tab = handle.Get();
    if (!tab || !tab->GetContents()) {
      return;
    }
    std::optional<std::string> id = PageIdOf(tab->GetContents());
    if (!id) {
      return;
    }
    auto it = service_->model().pages.find(*id);
    if (it == service_->model().pages.end()) {
      return;
    }
    Page page = it->second;
    page.last_active = Now();
    service_->PutPage(page);
    MoveRecentToFront(browser_, tab);
    NoteTabUsed(browser_, tab);
    NoteTrailUse(browser_, tab->GetContents());
  }

  void ScheduleReconcile() {
    if (reconcile_posted_) {
      return;
    }
    reconcile_posted_ = true;
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&WindowTracker::Reconcile, weak_factory_.GetWeakPtr()),
        base::Milliseconds(250));
  }

  // Pages follow their tabs: pinned, put in a folder, taken out of one;
  // URL and title.
  void Reconcile() {
    reconcile_posted_ = false;
    if (!bound_) {
      return;
    }
    TabStripModel* strip = browser_->GetTabStripModel();
    const workspace::Model& model = service_->model();
    for (int i = 0; i < strip->count(); ++i) {
      tabs::TabInterface* tab = strip->GetTabAtIndex(i);
      content::WebContents* contents = tab->GetContents();
      std::optional<std::string> id =
          contents ? PageIdOf(contents) : std::nullopt;
      if (!id) {
        Bind(tab, /*inserted=*/false);
        continue;
      }
      auto it = model.pages.find(*id);
      if (it == model.pages.end()) {
        Bind(tab, /*inserted=*/false);
        continue;
      }
      const Page& page = it->second;
      Container want = DerivedContainer(tab);
      // An Activity's tab stays in its Activity unless pinned or filed.
      if (page.container == Container::kActivity &&
          want == Container::kRecent) {
        want = Container::kActivity;
      }
      const std::string url = UrlOf(contents);
      const std::string title = base::UTF16ToUTF8(contents->GetTitle());
      const std::string folder = GetTabFolderData(contents);
      if (want == page.container && url == page.url && title == page.title &&
          (want != Container::kPinned || folder == page.folder)) {
        continue;
      }
      Page updated = page;
      if (want != page.container) {
        updated.container = want;
        updated.activity_id.clear();
        updated.path_id.clear();
        updated.kept = false;
        updated.space_id =
            want == Container::kFavorite ? std::string() : SpaceId();
      }
      updated.folder = want == Container::kPinned ? folder : std::string();
      updated.url = url;
      updated.title = title;
      updated.updated = Now();
      service_->PutPage(updated);
    }
  }

  void OnWorkspaceChanged(const workspace::ChangeSet& changes) {}

  raw_ptr<BrowserWindowInterface> browser_;
  raw_ptr<WorkspaceService> service_;
  base::CallbackListSubscription close_subscription_;
  base::CallbackListSubscription changed_subscription_;
  base::CallbackListSubscription spaces_subscription_;
  std::vector<std::string> archive_;
  std::vector<std::string> later_;
  bool flush_posted_ = false;
  bool bound_ = false;
  bool reconcile_posted_ = false;
  bool scene_posted_ = false;
  std::string remembered_space_;
  base::OneShotTimer dwell_;
  base::WeakPtrFactory<WindowTracker> weak_factory_{this};
};

}  // namespace

std::optional<std::string> PageIdOf(const content::WebContents* contents) {
  if (!contents) {
    return std::nullopt;
  }
  const PageTag* tag = PageTag::FromWebContents(contents);
  return tag ? std::optional<std::string>(tag->id()) : std::nullopt;
}

void SetPageId(content::WebContents* contents, const std::string& page_id) {
  if (PageIdOf(contents) == page_id) {
    return;
  }
  contents->RemoveUserData(PageTag::UserDataKey());
  if (!page_id.empty()) {
    PageTag::CreateForWebContents(contents, page_id);
  }
  // Into the session now; rewrites of the session file get it from the
  // hooks (GetWorkspaceTabData).
  Profile* profile = Profile::FromBrowserContext(contents->GetBrowserContext());
  SessionService* session = SessionServiceFactory::GetForProfile(profile);
  if (!session) {
    return;
  }
  const SessionID window_id =
      sessions::SessionTabHelper::IdForWindowContainingTab(contents);
  const SessionID tab_id = sessions::SessionTabHelper::IdForTab(contents);
  if (window_id.is_valid() && tab_id.is_valid()) {
    session->AddTabExtraData(window_id, tab_id, kTabPageKey, page_id);
  }
}

tabs::TabInterface* TabForPage(Profile* profile, const std::string& page_id) {
  tabs::TabInterface* found = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* browser) {
        if (browser->GetProfile() != profile) {
          return true;
        }
        TabStripModel* model = browser->GetTabStripModel();
        for (int i = 0; model && i < model->count(); ++i) {
          tabs::TabInterface* tab = model->GetTabAtIndex(i);
          if (PageIdOf(tab->GetContents()) == page_id &&
              !IsClosingKeepingPage(tab->GetContents())) {
            found = tab;
            return false;
          }
        }
        return true;
      });
  return found;
}

void AttachWorkspaceWindow(BrowserWindowInterface* browser) {
  if (browser->GetType() != BrowserWindowInterface::TYPE_NORMAL) {
    return;
  }
  WorkspaceService* service = WorkspaceService::For(browser->GetProfile());
  if (!service || Trackers().contains(browser)) {
    return;
  }
  Trackers()[browser] = std::make_unique<WindowTracker>(browser, service);
  AttachAutoRules(browser);
  WatchDownloadSignals(browser->GetProfile());
}

bool NeverShownThisRun(const content::WebContents* contents) {
  return contents && UnseenTag::FromWebContents(contents);
}

void PlaceNextNewTabInActivity(BrowserWindowInterface* browser,
                               const std::string& activity_id) {
  NextTabActivity()[browser] = activity_id;
}

std::string WorkspaceSpaceOf(BrowserWindowInterface* browser) {
  return ShownSpaceIdFor(browser);
}

ScopedKeepPagesOnClose::ScopedKeepPagesOnClose(BrowserWindowInterface* browser)
    : browser_(browser) {
  ++KeepOnClose()[browser_];
}

ScopedKeepPagesOnClose::~ScopedKeepPagesOnClose() {
  if (--KeepOnClose()[browser_] <= 0) {
    KeepOnClose().erase(browser_);
  }
}

bool IsClosingKeepingPage(const content::WebContents* contents) {
  return contents && contents->GetUserData(kKeepPageOnCloseKey);
}

void ScopedKeepPagesOnClose::Close(TabStripModel* model,
                                   int index,
                                   uint32_t close_types) {
  if (content::WebContents* contents = model->GetWebContentsAt(index)) {
    contents->SetUserData(kKeepPageOnCloseKey,
                          std::make_unique<base::SupportsUserData::Data>());
  }
  model->CloseWebContentsAt(index, close_types);
}

int SaveTabsForLater(BrowserWindowInterface* browser,
                     const std::vector<tabs::TabInterface*>& tabs,
                     std::u16string toast_text) {
  WorkspaceService* service = WorkspaceService::For(browser->GetProfile());
  if (!service || !service->loaded()) {
    return 0;
  }
  TabStripModel* model = browser->GetTabStripModel();
  std::vector<tabs::TabHandle> handles;
  for (tabs::TabInterface* tab : tabs) {
    std::optional<std::string> id = PageIdOf(tab->GetContents());
    if (!id) {
      continue;
    }
    ClosingForLater().insert(*id);
    handles.push_back(tab->GetHandle());
  }
  // A blank tab keeps the window open when every tab goes.
  if (static_cast<int>(handles.size()) == model->count()) {
    chrome::AddTabAt(browser, GURL(), -1, /*foreground=*/true);
  }
  int count = 0;
  for (const tabs::TabHandle& handle : handles) {
    tabs::TabInterface* tab = handle.Get();
    const int index = tab ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
    if (index != TabStripModel::kNoTab) {
      // Not CLOSE_CREATE_HISTORICAL_TAB: Later holds it, once.
      model->CloseWebContentsAt(index, TabCloseTypes::CLOSE_USER_GESTURE);
      ++count;
    }
  }
  if (count > 0) {
    ShowToastWithAction(
        browser,
        !toast_text.empty() ? toast_text
        : count == 1        ? u"Saved for later"
                            : u"Saved " + base::NumberToString16(count) +
                           u" tabs for later",
        "clock", u"Undo",
        base::BindOnce(
            [](base::WeakPtr<BrowserWindowInterface> weak) {
              BrowserWindowInterface* browser = weak.get();
              if (!browser) {
                return;
              }
              WorkspaceService* service =
                  WorkspaceService::For(browser->GetProfile());
              if (!service) {
                return;
              }
              // The pages saved by the last step, back as tabs.
              std::vector<std::string> ids;
              for (const Page& page : PagesIn(browser, Container::kLater)) {
                ids.push_back(page.id);
              }
              if (service->Undo(browser)) {
                for (const std::string& id : ids) {
                  auto it = service->model().pages.find(id);
                  if (it != service->model().pages.end() &&
                      it->second.container != Container::kLater) {
                    OpenSavedPage(browser, id, /*foreground=*/false);
                  }
                }
              }
            },
            browser->GetWeakPtr()));
  }
  return count;
}

int SaveSelectionForLater(BrowserWindowInterface* browser) {
  TabStripModel* model = browser->GetTabStripModel();
  std::vector<tabs::TabInterface*> tabs;
  for (tabs::TabInterface* tab : model->selection_model().selected_tabs()) {
    tabs.push_back(tab);
  }
  return SaveTabsForLater(browser, tabs);
}

void OpenSavedPage(BrowserWindowInterface* browser,
                   const std::string& page_id,
                   bool foreground) {
  WorkspaceService* service = WorkspaceService::For(browser->GetProfile());
  if (!service || !service->loaded()) {
    return;
  }
  auto it = service->model().pages.find(page_id);
  if (it == service->model().pages.end()) {
    return;
  }
  if (tabs::TabInterface* tab = TabForPage(browser->GetProfile(), page_id)) {
    TabStripModel* model = browser->GetTabStripModel();
    const int index = model->GetIndexOfTab(tab);
    if (index != TabStripModel::kNoTab) {
      model->ActivateTabAt(index);
    }
    return;
  }
  const Page page = it->second;
  service->LoadNavigation(
      page.nav_hash,
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak, Page page,
             bool foreground, std::optional<NavigationList> navigation) {
            BrowserWindowInterface* browser = weak.get();
            if (!browser) {
              return;
            }
            if (!navigation) {
              navigation = WorkspaceService::SingleEntry(
                  page.url, base::UTF8ToUTF16(page.title));
            }
            std::map<std::string, std::string> extra_data;
            extra_data[kTabPageKey] = page.id;
            TabStripModel* model = browser->GetTabStripModel();
            content::WebContents* contents = chrome::AddRestoredTab(
                browser, navigation->entries, IndexForNewTab(browser),
                navigation->selected, std::string(), std::nullopt, foreground,
                /*pin=*/false, base::TimeTicks(), base::Time(), nullptr,
                sessions::SerializedUserAgentOverride(), extra_data,
                /*from_session_restore=*/false, std::nullopt);
            if (contents) {
              FetchIconForUnloadedTab(contents);
              if (foreground) {
                const int index = model->GetIndexOfWebContents(contents);
                if (index != TabStripModel::kNoTab) {
                  model->ActivateTabAt(index);
                }
              }
            }
          },
          browser->GetWeakPtr(), page, foreground));
}

std::vector<Page> PagesIn(BrowserWindowInterface* browser,
                          Container container) {
  std::vector<Page> pages;
  WorkspaceService* service = WorkspaceService::For(browser->GetProfile());
  if (!service || !service->loaded()) {
    return pages;
  }
  const std::string space = WorkspaceSpaceOf(browser);
  for (const auto& [id, page] : service->model().pages) {
    if (page.container == container && page.space_id == space) {
      pages.push_back(page);
    }
  }
  std::ranges::sort(pages, [container](const Page& a, const Page& b) {
    if (container == Container::kArchive) {
      return a.archived.value_or(0) > b.archived.value_or(0);
    }
    return a.updated > b.updated;
  });
  return pages;
}

void RemoveSavedPage(BrowserWindowInterface* browser,
                     const std::string& page_id) {
  WorkspaceService* service = WorkspaceService::For(browser->GetProfile());
  if (!service || !service->loaded()) {
    return;
  }
  auto it = service->model().pages.find(page_id);
  if (it == service->model().pages.end()) {
    return;
  }
  if (it->second.container == Container::kArchive) {
    workspace::PurgePages op;
    op.pages = {page_id};
    service->Apply(op, browser, "Removed from the Archive");
  } else {
    workspace::ArchivePages op;
    op.pages = {page_id};
    service->Apply(op, browser, "Removed");
  }
}

// --- Hooks (ramosus_workspace_hooks.h) ----------------------------------------

std::map<std::string, std::string> GetWorkspaceTabData(
    content::WebContents* contents) {
  std::map<std::string, std::string> data;
  if (std::optional<std::string> id = PageIdOf(contents)) {
    data[kTabPageKey] = *id;
  }
  return data;
}

void RestoreTabWorkspace(content::WebContents* contents,
                         const std::map<std::string, std::string>& extra_data) {
  auto it = extra_data.find(kTabPageKey);
  if (it == extra_data.end() || it->second.empty()) {
    return;
  }
  contents->RemoveUserData(PageTag::UserDataKey());
  PageTag::CreateForWebContents(contents, it->second);
}

std::map<std::string, std::string> GetWorkspaceWindowData(
    BrowserWindowInterface* browser) {
  std::map<std::string, std::string> data;
  if (!browser || !WorkspaceService::IsEnabledFor(browser->GetProfile())) {
    return data;
  }
  const std::string space = WorkspaceSpaceOf(browser);
  if (!space.empty()) {
    data[kWindowSpaceKey] = space;
  }
  data[kWindowActivitiesKey] = EncodeOpenActivities(browser);
  return data;
}

void RestoreWindowWorkspace(
    BrowserWindowInterface* browser,
    const std::map<std::string, std::string>& extra_data) {
  if (!browser) {
    return;
  }
  std::map<std::string, std::string> ours;
  for (const char* key : {kWindowSpaceKey, kWindowActivitiesKey}) {
    if (auto it = extra_data.find(key); it != extra_data.end()) {
      ours[key] = it->second;
    }
  }
  if (!ours.empty()) {
    RestoredWindowData()[browser] = std::move(ours);
  }
}

}  // namespace mori

// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_activities.h"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "base/values.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/ui/browser_tabrestore.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/views/ramosus/ramosus_auto_rules.h"
#include "chrome/browser/ui/views/ramosus/ramosus_evidence_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_favicons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_folders.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_library.h"
#include "chrome/browser/ui/views/ramosus/ramosus_page_binding.h"
#include "chrome/browser/ui/views/ramosus/ramosus_ready.h"
#include "chrome/browser/ui/views/ramosus/ramosus_share.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "chrome/browser/ui/views/ramosus/ramosus_style.h"
#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"
#include "chrome/browser/ui/views/ramosus/ramosus_typography.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace_hooks.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/download/content/public/all_download_item_notifier.h"
#include "components/download/public/common/download_item.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "content/public/browser/download_item_utils.h"
#include "content/public/browser/download_manager.h"
#include "content/public/browser/web_contents.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/base/base_window.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_utils.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace mori {

namespace {

using workspace::Activity;
using workspace::Container;
using workspace::Page;

constexpr size_t kResumeLimit = 12;
constexpr size_t kShelfLimit = 3;
constexpr int kRowIconCenter = 15;
constexpr int kRowTextX = 32;
constexpr char kDefaultIcon[] = "layers";

int64_t Now() {
  return base::Time::Now().ToDeltaSinceWindowsEpoch().InMicroseconds();
}

WorkspaceService* ServiceFor(BrowserWindowInterface* browser) {
  WorkspaceService* service =
      browser ? WorkspaceService::For(browser->GetProfile()) : nullptr;
  return service && service->loaded() ? service : nullptr;
}

std::map<BrowserWindowInterface*, std::vector<std::string>>& OpenLists() {
  static base::NoDestructor<
      std::map<BrowserWindowInterface*, std::vector<std::string>>>
      lists;
  return *lists;
}

std::map<BrowserWindowInterface*, base::CallbackListSubscription>&
CloseSubscriptions() {
  static base::NoDestructor<
      std::map<BrowserWindowInterface*, base::CallbackListSubscription>>
      subscriptions;
  return *subscriptions;
}

std::map<BrowserWindowInterface*, std::string>& Focused() {
  static base::NoDestructor<std::map<BrowserWindowInterface*, std::string>>
      focused;
  return *focused;
}

base::RepeatingClosureList& ChangedCallbacks() {
  static base::NoDestructor<base::RepeatingClosureList> callbacks;
  return *callbacks;
}

void NotifyChanged() {
  ChangedCallbacks().Notify();
  RefreshSidebarRows();
}

void WriteWindowSession(BrowserWindowInterface* browser) {
  SessionService* session =
      SessionServiceFactory::GetForProfile(browser->GetProfile());
  if (session) {
    session->AddWindowExtraData(browser->GetSessionID(), kWindowActivitiesKey,
                                EncodeOpenActivities(browser));
  }
}

void SetOpenList(BrowserWindowInterface* browser,
                 std::vector<std::string> list) {
  if (!CloseSubscriptions().contains(browser)) {
    CloseSubscriptions()[browser] =
        browser->RegisterBrowserDidClose(base::BindRepeating(
            [](BrowserWindowInterface* closed) {
              OpenLists().erase(closed);
              Focused().erase(closed);
              // The subscription goes after this notification; the window
              // is gone by then, so only its address is kept, as a key.
              const uintptr_t key = reinterpret_cast<uintptr_t>(closed);
              base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
                  FROM_HERE, base::BindOnce(
                                 [](uintptr_t key) {
                                   std::erase_if(
                                       CloseSubscriptions(),
                                       [key](const auto& entry) {
                                         return reinterpret_cast<uintptr_t>(
                                                    entry.first) == key;
                                       });
                                 },
                                 key));
            }));
  }
  OpenLists()[browser] = std::move(list);
  WriteWindowSession(browser);
  NotifyChanged();
}

void AddOpen(BrowserWindowInterface* browser, const std::string& id) {
  std::vector<std::string> list = OpenLists()[browser];
  if (std::ranges::find(list, id) == list.end()) {
    list.push_back(id);
    SetOpenList(browser, std::move(list));
  }
}

void RemoveOpen(BrowserWindowInterface* browser, const std::string& id) {
  std::vector<std::string> list = OpenLists()[browser];
  std::erase(list, id);
  SetOpenList(browser, std::move(list));
}

// The window of `profile` with `id` open, if any.
BrowserWindowInterface* WindowWithOpen(Profile* profile,
                                       const std::string& id) {
  BrowserWindowInterface* found = nullptr;
  for (auto& [browser, list] : OpenLists()) {
    if (browser->GetProfile() == profile &&
        std::ranges::find(list, id) != list.end()) {
      found = browser;
    }
  }
  return found;
}

const Activity* FindActivity(WorkspaceService* service,
                             const std::string& id) {
  auto it = service->model().activities.find(id);
  return it == service->model().activities.end() ? nullptr : &it->second;
}

// Sets timestamps the ops leave to the service (last_open, last_pause).
void TouchActivity(WorkspaceService* service,
                   const std::string& id,
                   bool opened) {
  const Activity* activity = FindActivity(service, id);
  if (!activity) {
    return;
  }
  workspace::RestoreRecords op;
  Activity updated = *activity;
  (opened ? updated.last_open : updated.last_pause) = Now();
  op.activities.push_back(std::move(updated));
  service->Apply(op);
}

// Peripheral Signals (7.8): pages whose download finished while nobody was
// looking at them. Cleared when the tab is selected. This run only.
std::set<std::string>& DownloadDots() {
  static base::NoDestructor<std::set<std::string>> dots;
  return *dots;
}

class DownloadSignals;
std::map<Profile*, std::unique_ptr<DownloadSignals>>& Signals();

class DownloadSignals : public download::AllDownloadItemNotifier::Observer {
 public:
  DownloadSignals(Profile* profile, content::DownloadManager* manager)
      : profile_(profile), notifier_(manager, this) {}

  // The profile is going away: forget it (after this notification).
  void OnManagerGoingDown(content::DownloadManager* manager) override {
    const uintptr_t key = reinterpret_cast<uintptr_t>(profile_.get());
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](uintptr_t key) {
                         std::erase_if(Signals(), [key](const auto& entry) {
                           return reinterpret_cast<uintptr_t>(entry.first) ==
                                  key;
                         });
                       },
                       key));
  }

  // download::AllDownloadItemNotifier::Observer:
  void OnDownloadUpdated(content::DownloadManager* manager,
                         download::DownloadItem* item) override {
    if (item->GetState() != download::DownloadItem::COMPLETE ||
        !finished_.insert(item->GetGuid()).second) {
      return;
    }
    // Dangerous or blocked downloads keep Chromium's own UI; this only adds
    // a quiet dot for the page that started it.
    content::WebContents* contents =
        content::DownloadItemUtils::GetWebContents(item);
    tabs::TabInterface* tab =
        contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
    std::optional<std::string> page_id =
        contents ? PageIdOf(contents) : std::nullopt;
    if (!tab || tab->IsActivated() || !page_id) {
      return;
    }
    DownloadDots().insert(*page_id);
    NotifyChanged();
  }

 private:
  raw_ptr<Profile> profile_;
  std::set<std::string> finished_;
  download::AllDownloadItemNotifier notifier_;
};

std::map<Profile*, std::unique_ptr<DownloadSignals>>& Signals() {
  static base::NoDestructor<std::map<Profile*, std::unique_ptr<DownloadSignals>>>
      signals;
  return *signals;
}

// The live tabs of `id` in the window, in strip order.
std::vector<tabs::TabInterface*> TabsOf(BrowserWindowInterface* browser,
                                       const std::string& id) {
  std::vector<tabs::TabInterface*> tabs;
  TabStripModel* model = browser->GetTabStripModel();
  for (int i = 0; i < model->count(); ++i) {
    tabs::TabInterface* tab = model->GetTabAtIndex(i);
    // A paused tab still closing (unload handlers) is no longer its tab.
    if (IsClosingKeepingPage(tab->GetContents())) {
      continue;
    }
    if (std::optional<ActivitySlot> slot = ActivitySlotOf(browser, tab);
        slot && slot->id == id) {
      tabs.push_back(tab);
    }
  }
  return tabs;
}

int SavedCount(WorkspaceService* service,
               BrowserWindowInterface* browser,
               const std::string& id) {
  int count = 0;
  for (const auto& [page_id, page] : service->model().pages) {
    if (page.container == Container::kActivity && page.activity_id == id &&
        !TabForPage(browser->GetProfile(), page_id)) {
      ++count;
    }
  }
  return count;
}

std::u16string TitleOf(const Activity& activity) {
  return activity.title.empty() ? u"Untitled Activity"
                                : base::UTF8ToUTF16(activity.title);
}

std::u16string Ago(int64_t micros) {
  const base::TimeDelta age =
      base::Time::Now() -
      base::Time::FromDeltaSinceWindowsEpoch(base::Microseconds(micros));
  if (age < base::Minutes(1)) {
    return u"now";
  }
  if (age < base::Hours(1)) {
    return base::NumberToString16(age.InMinutes()) + u"m";
  }
  if (age < base::Days(1)) {
    return base::NumberToString16(age.InHours()) + u"h";
  }
  if (age < base::Days(2)) {
    return u"Yesterday";
  }
  return base::NumberToString16(age.InDays()) + u"d";
}

void PaintLucide(gfx::Canvas* canvas,
                 std::string_view name,
                 const gfx::Point& center,
                 int size,
                 SkColor color) {
  if (!IsLucideIcon(name)) {
    name = kDefaultIcon;
  }
  gfx::ScopedCanvas scoped(canvas);
  canvas->Translate(
      gfx::Vector2d(center.x() - size / 2, center.y() - size / 2));
  gfx::PaintVectorIcon(canvas, LucideIcon(name), size, color);
}

void PaintRowHover(gfx::Canvas* canvas,
                   const views::View* view,
                   const gfx::RectF& bounds) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(IsDark(view) ? SkColorSetA(SK_ColorWHITE, 0x0F)
                              : SkColorSetA(SkColorSetRGB(0x1E, 0x19, 0x3C),
                                            0x0C));
  canvas->DrawRoundRect(bounds, kRadiusRow, flags);
}

// Restores `pages` (with their navigation lists) as tabs at the end of the
// Activity section, then the scene's split and focus.
class Resumer {
 public:
  static void Start(BrowserWindowInterface* browser,
                    std::string activity_id,
                    std::vector<Page> pages,
                    workspace::Scene scene,
                    bool keep_selection) {
    auto* resumer =
        new Resumer(browser, std::move(activity_id), std::move(pages),
                    std::move(scene), keep_selection);
    resumer->Next();
  }

 private:
  Resumer(BrowserWindowInterface* browser,
          std::string activity_id,
          std::vector<Page> pages,
          workspace::Scene scene,
          bool keep_selection)
      : browser_(browser->GetWeakPtr()),
        activity_id_(std::move(activity_id)),
        pages_(std::move(pages)),
        scene_(std::move(scene)),
        keep_selection_(keep_selection) {}

  void Next() {
    BrowserWindowInterface* browser = browser_.get();
    WorkspaceService* service = ServiceFor(browser);
    if (!browser || !service) {
      delete this;
      return;
    }
    if (next_ >= pages_.size()) {
      Finish(browser);
      delete this;
      return;
    }
    const Page& page = pages_[next_];
    service->LoadNavigation(
        page.nav_hash,
        base::BindOnce(&Resumer::OnLoaded, base::Unretained(this)));
  }

  void OnLoaded(std::optional<NavigationList> navigation) {
    BrowserWindowInterface* browser = browser_.get();
    if (!browser) {
      delete this;
      return;
    }
    const Page& page = pages_[next_++];
    if (!navigation) {
      navigation = WorkspaceService::SingleEntry(
          page.url, base::UTF8ToUTF16(page.title));
    }
    std::map<std::string, std::string> extra_data;
    extra_data[kTabPageKey] = page.id;
    content::WebContents* contents = chrome::AddRestoredTab(
        browser, navigation->entries, IndexAfterActivities(browser),
        navigation->selected, std::string(), std::nullopt, /*select=*/false,
        /*pin=*/false, base::TimeTicks(), base::Time(), nullptr,
        sessions::SerializedUserAgentOverride(), extra_data,
        /*from_session_restore=*/false, std::nullopt);
    if (contents) {
      FetchIconForUnloadedTab(contents);
      added_[page.id] = contents;
    }
    Next();
  }

  void Finish(BrowserWindowInterface* browser) {
    RefreshSidebarRows();
    TabStripModel* model = browser->GetTabStripModel();
    auto index_of = [&](const std::string& page_id) {
      auto it = added_.find(page_id);
      return it == added_.end() ? TabStripModel::kNoTab
                                : model->GetIndexOfWebContents(it->second);
    };
    int focus = TabStripModel::kNoTab;
    if (scene_.layout != workspace::Layout::kSingle) {
      const int start = index_of(scene_.start_page_id);
      const int end = index_of(scene_.end_page_id);
      if (start != TabStripModel::kNoTab && end != TabStripModel::kNoTab &&
          start != end) {
        split_tabs::SplitTabVisualData visual(
            scene_.layout == workspace::Layout::kStacked
                ? split_tabs::SplitTabLayout::kStacked
                : split_tabs::SplitTabLayout::kSideBySide,
            scene_.ratio);
        model->AddToNewSplit({start, end}, visual,
                             split_tabs::SplitTabCreatedSource::kTabContextMenu);
        focus = index_of(scene_.focused == 1 ? scene_.end_page_id
                                             : scene_.start_page_id);
      }
    }
    if (focus == TabStripModel::kNoTab && !pages_.empty()) {
      focus = index_of(pages_.front().id);
    }
    if (focus != TabStripModel::kNoTab && !keep_selection_) {
      model->ActivateTabAt(focus);
    }
  }

  base::WeakPtr<BrowserWindowInterface> browser_;
  std::string activity_id_;
  std::vector<Page> pages_;
  workspace::Scene scene_;
  size_t next_ = 0;
  bool keep_selection_ = false;
  std::map<std::string, raw_ptr<content::WebContents>> added_;
};

// Returns the new Activity's id, or empty.
std::string CreateAndOpen(BrowserWindowInterface* browser,
                          std::u16string name,
                          std::vector<tabs::TabHandle> handles) {
  WorkspaceService* service = ServiceFor(browser);
  const std::string space = WorkspaceSpaceOf(browser);
  if (!service || space.empty()) {
    return std::string();
  }
  workspace::CreateActivity create;
  create.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  create.space = space;
  create.title = base::UTF16ToUTF8(name);
  create.icon = kDefaultIcon;
  workspace::ApplyResult result = service->Apply(create, browser,
                                                 "New Activity");
  if (!result.ok) {
    ShowToast(browser, u"Couldn't make the Activity");
    return std::string();
  }
  TouchActivity(service, create.id, /*opened=*/true);
  AddOpen(browser, create.id);
  std::vector<tabs::TabInterface*> tabs;
  for (const tabs::TabHandle& handle : handles) {
    if (tabs::TabInterface* tab = handle.Get()) {
      tabs.push_back(tab);
    }
  }
  if (tabs.empty()) {
    NewTabInActivity(browser, create.id);
  } else {
    MoveTabsToActivity(browser, tabs, create.id, /*kept=*/true);
  }
  return create.id;
}

// --- Views ------------------------------------------------------------------

class HeaderButton : public views::Button {
  METADATA_HEADER(HeaderButton, views::Button)

 public:
  HeaderButton(PressedCallback callback,
               std::string icon,
               std::u16string name)
      : views::Button(std::move(callback)), icon_(std::move(icon)) {
    SetTooltipText(name);
    GetViewAccessibility().SetName(std::move(name));
    SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(), 6);
  }

  void SetShown(bool shown) {
    if (shown_ != shown) {
      shown_ = shown;
      SchedulePaint();
    }
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    if (!shown_ && !HasFocus()) {
      return;
    }
    if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      PaintRowHover(canvas, this, gfx::RectF(GetLocalBounds()));
    }
    PaintLucide(canvas, icon_, GetLocalBounds().CenterPoint(), 14,
                Foreground(this, GetState() == STATE_NORMAL ? 0xA0 : 0xE6));
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  std::string icon_;
  bool shown_ = false;
};

BEGIN_METADATA(HeaderButton)
END_METADATA

// NEXT_GEN_SPEC 6.3: icon, name, "live · saved"; + and ⋯ on hover.
class ActivityHeader : public views::View,
                       public ui::SimpleMenuModel::Delegate,
                       public TabStripModelObserver {
  METADATA_HEADER(ActivityHeader, views::View)

 public:
  ActivityHeader(BrowserWindowInterface* browser, std::string id)
      : browser_(browser), id_(std::move(id)), menu_model_(this) {
    SetNotifyEnterExitOnChild(true);
    GetViewAccessibility().SetRole(ax::mojom::Role::kButton);
    SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
    views::FocusRing::Install(this);
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(), static_cast<int>(kRadiusRow));
    add_ = AddChildView(std::make_unique<HeaderButton>(
        base::BindRepeating(&ActivityHeader::NewTab, base::Unretained(this)),
        "plus", u"New Tab in Activity"));
    more_ = AddChildView(std::make_unique<HeaderButton>(
        base::BindRepeating(&ActivityHeader::ShowMenuFromButton,
                            base::Unretained(this)),
        "ellipsis", u"Activity options"));
    if (WorkspaceService* service = ServiceFor(browser_)) {
      workspace_subscription_ = service->AddChangedCallback(base::BindRepeating(
          [](ActivityHeader* header, const workspace::ChangeSet&) {
            header->Update();
          },
          base::Unretained(this)));
    }
    browser_->GetTabStripModel()->AddObserver(this);
    Update();
  }

  ~ActivityHeader() override {
    if (browser_) {
      browser_->GetTabStripModel()->RemoveObserver(this);
    }
  }

  const std::string& id() const { return id_; }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0, 32);
  }

  void Layout(PassKey) override {
    constexpr int kButton = 22;
    more_->SetBounds(width() - kButton - 5, (height() - kButton) / 2, kButton,
                     kButton);
    add_->SetBounds(more_->x() - kButton - 2, more_->y(), kButton, kButton);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    if (hovered_) {
      PaintRowHover(canvas, this, gfx::RectF(GetLocalBounds()));
    }
    const int center_y = height() / 2;
    // The light along the Activity's left edge (NEXT_GEN_SPEC 6.3).
    {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(SkColorSetA(Primary(this), 0xB0));
      canvas->DrawRoundRect(gfx::RectF(2, 8, 2.5f, height() - 16), 1.25f,
                            flags);
    }
    PaintLucide(canvas, icon_, gfx::Point(kRowIconCenter, center_y), 14,
                Foreground(this, 0xD0));
    if (signal_) {
      cc::PaintFlags dot;
      dot.setAntiAlias(true);
      dot.setColor(Primary(this));
      canvas->DrawCircle(gfx::PointF(kRowIconCenter + 8, center_y - 7), 3,
                         dot);
    }
    const int right = hovered_ ? add_->x() - 4 : width() - 8;
    const gfx::FontList count_font = UiCaptionFont();
    const int count_width = gfx::GetStringWidth(count_, count_font) + 6;
    canvas->DrawStringRectWithFlags(
        title_, UiFont(gfx::Font::Weight::SEMIBOLD), Foreground(this, 0xE6),
        gfx::Rect(kRowTextX - 4, 0,
                  std::max(0, right - count_width - kRowTextX + 4), height()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
    if (!hovered_) {
      canvas->DrawStringRectWithFlags(
          count_, count_font, Muted(this),
          gfx::Rect(right - count_width, 0, count_width, height()),
          gfx::Canvas::TEXT_ALIGN_RIGHT);
    }
  }

  void OnMouseEntered(const ui::MouseEvent&) override { SetHovered(true); }
  void OnMouseExited(const ui::MouseEvent&) override {
    SetHovered(IsMouseHovered());
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (event.IsRightMouseButton()) {
      gfx::Point point = event.location();
      views::View::ConvertPointToScreen(this, &point);
      ShowMenu(gfx::Rect(point, gfx::Size()),
               ui::mojom::MenuSourceType::kMouse);
      return true;
    }
    if (!event.IsOnlyLeftMouseButton()) {
      return false;
    }
    if (event.GetClickCount() == 2) {
      PromptRenameActivity(browser_, id_);
      return true;
    }
    SelectLastTab();
    return true;
  }

  bool OnKeyPressed(const ui::KeyEvent& event) override {
    if (event.key_code() == ui::VKEY_RETURN ||
        event.key_code() == ui::VKEY_SPACE) {
      SelectLastTab();
      return true;
    }
    return false;
  }

  // TabStripModelObserver:
  void OnTabStripModelChanged(TabStripModel*,
                              const TabStripModelChange& change,
                              const TabStripSelectionChange&) override {
    if (change.type() != TabStripModelChange::kSelectionOnly) {
      Update();
    }
  }
  void OnTabStripModelDestroyed(TabStripModel*) override { browser_ = nullptr; }
  void OnTabChangedAt(tabs::TabInterface* tab,
                      TabChangeType change_type) override {
    Update();
  }

  // ui::SimpleMenuModel::Delegate:
  void ExecuteCommand(int command_id, int event_flags) override {
    if (!browser_) {
      return;
    }
    if (command_id >= kCompareBase) {
      const size_t index = static_cast<size_t>(command_id - kCompareBase);
      if (index < compare_paths_.size()) {
        ComparePaths(browser_, id_, compare_paths_[index]);
      }
      return;
    }
    if (command_id >= kEvidenceBase) {
      const size_t index =
          static_cast<size_t>((command_id - kEvidenceBase) / 4);
      const int action = (command_id - kEvidenceBase) % 4;
      if (index < evidence_.size()) {
        EvidenceAction(evidence_[index], action);
      }
      return;
    }
    if (command_id >= kPathBase) {
      const size_t index = static_cast<size_t>(command_id - kPathBase);
      if (index < paths_.size()) {
        SwitchActivityPath(browser_, id_, paths_[index]);
      }
      return;
    }
    if (command_id >= kSavedBase) {
      const size_t index = static_cast<size_t>(command_id - kSavedBase);
      if (index < saved_.size()) {
        OpenSavedPage(browser_, saved_[index], /*foreground=*/true);
      }
      return;
    }
    switch (command_id) {
      case kNewTab:
        NewTab();
        break;
      case kFocus:
        SetFocusedActivity(browser_,
                           FocusedActivity(browser_) == id_
                               ? std::nullopt
                               : std::optional<std::string>(id_));
        break;
      case kRename:
        PromptRenameActivity(browser_, id_);
        break;
      case kPause:
        PauseActivity(browser_, id_);
        break;
      case kDone:
        MarkActivityDone(browser_, id_);
        break;
      case kDelete:
        PromptDeleteActivity(browser_, id_);
        break;
      case kExplore:
        ExplorePathOf(browser_, id_);
        break;
      case kShareMarkdown:
        CopySceneAsMarkdown(browser_, id_);
        break;
      case kShareFile:
        SaveSceneFile(browser_, id_, /*as_html=*/false);
        break;
      case kShareHtml:
        SaveSceneFile(browser_, id_, /*as_html=*/true);
        break;
      case kSaveRecipe:
        SaveAsRecipe(browser_, id_);
        break;
      case kCopyEvidence:
        ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
            .WriteText(base::UTF8ToUTF16(workspace::EvidenceMarkdown(evidence_)));
        ShowToast(browser_, u"Copied Evidence", "copy");
        break;
      case kClosePath:
        CloseCurrentPath(browser_, id_);
        break;
    }
  }

 private:
  enum {
    kNewTab = 1,
    kRename,
    kPause,
    kDone,
    kDelete,
    kFocus,
    kExplore,
    kClosePath,
    kCopyEvidence,
    kShareMarkdown,
    kShareFile,
    kShareHtml,
    kSaveRecipe,
    kSavedBase = 1000,
    kPathBase = 2000,
    kEvidenceBase = 3000,
    kCompareBase = 5000,
  };

  void Update() {
    WorkspaceService* service = ServiceFor(browser_);
    if (!service || !browser_) {
      return;
    }
    const Activity* activity = FindActivity(service, id_);
    if (!activity) {
      return;
    }
    title_ = TitleOf(*activity);
    // On another path than Main: "Mac · Mac mini" (9.1).
    if (auto path = service->model().paths.find(activity->current_path_id);
        path != service->model().paths.end() && !path->second.parent_id.empty()) {
      title_ += u" · " + base::UTF8ToUTF16(path->second.title);
    }
    icon_ = activity->icon.empty() ? kDefaultIcon : activity->icon;
    const int live = static_cast<int>(TabsOf(browser_, id_).size());
    const int saved = SavedCount(service, browser_, id_);
    count_ = base::NumberToString16(live) + u" · " +
             base::NumberToString16(saved);
    // Peripheral Signals (7.8): a tab of the Activity playing sound where
    // nobody is looking leaves a quiet dot on the header (no toast).
    // A finished download where nobody was looking does the same, until
    // that tab is selected.
    signal_ = false;
    for (tabs::TabInterface* tab : TabsOf(browser_, id_)) {
      content::WebContents* contents = tab->GetContents();
      if (!contents) {
        continue;
      }
      if (!tab->IsActivated() && contents->IsCurrentlyAudible()) {
        signal_ = true;
      }
      if (std::optional<std::string> page = PageIdOf(contents);
          page && DownloadDots().contains(*page)) {
        signal_ = true;
      }
    }
    GetViewAccessibility().SetName(
        u"Activity " + title_ + u", " + base::NumberToString16(live) +
        u" open, " + base::NumberToString16(saved) + u" saved");
    SchedulePaint();
  }

  // 0 open (the passage, highlighted, as a tab of this Activity),
  // 1 conditions, 2 note, 3 remove (with Undo).
  void EvidenceAction(workspace::Evidence evidence, int action) {
    WorkspaceService* service = ServiceFor(browser_);
    if (!service) {
      return;
    }
    switch (action) {
      case 0:
        PlaceNextNewTabInActivity(browser_, id_);
        chrome::AddTabAt(browser_, GURL(workspace::EvidenceLink(evidence)), -1,
                         /*foreground=*/true);
        return;
      case 1:
      case 2: {
        const bool conditions = action == 1;
        PromptForName(
            browser_, conditions ? u"Conditions" : u"Note", u"Save",
            base::UTF8ToUTF16(conditions ? evidence.conditions : evidence.note),
            base::BindOnce(
                [](base::WeakPtr<BrowserWindowInterface> weak,
                   workspace::Evidence evidence, bool conditions,
                   std::u16string text) {
                  WorkspaceService* service = ServiceFor(weak.get());
                  if (!service) {
                    return;
                  }
                  std::string value(base::TrimWhitespaceASCII(
                      base::UTF16ToUTF8(text), base::TRIM_ALL));
                  if (value.size() > 500) {
                    value.resize(500);
                  }
                  (conditions ? evidence.conditions : evidence.note) =
                      workspace::CleanQuote(value);
                  service->PutEvidence(evidence);
                },
                browser_->GetWeakPtr(), evidence, conditions));
        return;
      }
      case 3:
        service->RemoveEvidence(evidence.id);
        ShowToastWithAction(
            browser_, u"Removed Evidence", "trash", u"Undo",
            base::BindOnce(
                [](base::WeakPtr<BrowserWindowInterface> weak,
                   workspace::Evidence evidence) {
                  if (WorkspaceService* service = ServiceFor(weak.get())) {
                    service->PutEvidence(evidence);
                  }
                },
                browser_->GetWeakPtr(), evidence));
        return;
    }
  }

  void SetHovered(bool hovered) {
    hovered_ = hovered;
    add_->SetShown(hovered);
    more_->SetShown(hovered);
    SchedulePaint();
  }

  void NewTab() {
    if (browser_) {
      NewTabInActivity(browser_, id_);
    }
  }

  void SelectLastTab() {
    if (!browser_) {
      return;
    }
    tabs::TabInterface* best = nullptr;
    for (tabs::TabInterface* tab : TabsOf(browser_, id_)) {
      if (!best || tab->GetContents()->GetLastActiveTimeTicks() >
                       best->GetContents()->GetLastActiveTimeTicks()) {
        best = tab;
      }
    }
    TabStripModel* model = browser_->GetTabStripModel();
    if (best) {
      model->ActivateTabAt(model->GetIndexOfTab(best));
    } else {
      NewTab();
    }
  }

  void ShowMenuFromButton() {
    ShowMenu(more_->GetBoundsInScreen(), ui::mojom::MenuSourceType::kMouse);
  }

  void ShowMenu(const gfx::Rect& anchor, ui::mojom::MenuSourceType source) {
    WorkspaceService* service = ServiceFor(browser_);
    if (!service) {
      return;
    }
    menu_model_.Clear();
    saved_menu_.reset();
    saved_.clear();
    auto icon = [](const char* name) {
      return ui::ImageModel::FromVectorIcon(LucideIcon(name),
                                            ui::kColorMenuIcon);
    };
    menu_model_.AddItemWithIcon(kNewTab, u"New Tab in Activity", icon("plus"));
    // Saved pages (no tab): reopen one.
    const Activity* activity = FindActivity(service, id_);
    if (!activity) {
      return;
    }
    std::vector<const Page*> saved;
    for (const auto& [page_id, page] : service->model().pages) {
      if (page.container == Container::kActivity && page.activity_id == id_ &&
          page.path_id == activity->current_path_id &&
          !TabForPage(browser_->GetProfile(), page_id)) {
        saved.push_back(&page);
      }
    }
    std::ranges::sort(saved, [](const Page* a, const Page* b) {
      if (a->kept != b->kept) {
        return a->kept;
      }
      return a->last_active > b->last_active;
    });
    if (!saved.empty()) {
      saved_menu_ = std::make_unique<ui::SimpleMenuModel>(this);
      for (size_t i = 0; i < saved.size() && i < 20; ++i) {
        saved_.push_back(saved[i]->id);
        saved_menu_->AddItem(
            kSavedBase + static_cast<int>(i),
            saved[i]->title.empty() ? base::UTF8ToUTF16(saved[i]->url)
                                    : base::UTF8ToUTF16(saved[i]->title));
      }
      menu_model_.AddSubMenuWithIcon(
          0, u"Saved · " + base::NumberToString16(saved.size()),
          saved_menu_.get(), icon("bookmark"));
    }
    menu_model_.AddSeparator(ui::NORMAL_SEPARATOR);
    const bool focused = FocusedActivity(browser_) == id_;
    menu_model_.AddItemWithIcon(
        kFocus, focused ? u"End Focus" : u"Focus on This Activity",
        icon(focused ? "minus" : "maximize-2"));
    // Paths (9.1): explore, switch among the open ones, close this one.
    menu_model_.AddItemWithIcon(kExplore, u"Explore Another Path",
                                icon("route"));
    paths_.clear();
    paths_menu_.reset();
    const std::vector<workspace::Path> open =
        workspace::OpenPathsOf(service->model(), id_);
    if (open.size() > 1) {
      paths_menu_ = std::make_unique<ui::SimpleMenuModel>(this);
      for (size_t i = 0; i < open.size(); ++i) {
        paths_.push_back(open[i].id);
        const std::u16string name = base::UTF8ToUTF16(open[i].title);
        if (open[i].id == activity->current_path_id) {
          paths_menu_->AddCheckItem(kPathBase + static_cast<int>(i), name);
        } else {
          paths_menu_->AddItem(kPathBase + static_cast<int>(i), name);
        }
      }
      menu_model_.AddSubMenuWithIcon(0, u"Paths", paths_menu_.get(),
                                     icon("route"));
    }
    if (open.size() > 1) {
      compare_menu_ = std::make_unique<ui::SimpleMenuModel>(this);
      compare_paths_.clear();
      for (const workspace::Path& path : open) {
        if (path.id == activity->current_path_id) {
          continue;
        }
        compare_menu_->AddItem(
            kCompareBase + static_cast<int>(compare_paths_.size()),
            base::UTF8ToUTF16(path.title));
        compare_paths_.push_back(path.id);
      }
      menu_model_.AddSubMenuWithIcon(0, u"Compare With", compare_menu_.get(),
                                     icon("columns-2"));
    }
    if (open.size() > 1 &&
        activity->current_path_id !=
            workspace::MainPathOf(service->model(), id_)) {
      menu_model_.AddItemWithIcon(kClosePath, u"Close This Path",
                                  icon("x"));
    }
    // Evidence of this path (9.2): open a passage, or copy them all.
    evidence_.clear();
    evidence_menu_.reset();
    const std::vector<workspace::Evidence> evidence =
        service->EvidenceOf(id_, activity->current_path_id);
    if (!evidence.empty()) {
      evidence_menu_ = std::make_unique<ui::SimpleMenuModel>(this);
      evidence_item_menus_.clear();
      for (size_t i = 0; i < evidence.size() && i < 30; ++i) {
        evidence_.push_back(evidence[i]);
        // Each quote: open it, say under which conditions, a note, remove.
        auto item = std::make_unique<ui::SimpleMenuModel>(this);
        const int base_id = kEvidenceBase + static_cast<int>(i) * 4;
        item->AddItemWithIcon(base_id, u"Open", icon("eye"));
        item->AddItemWithIcon(
            base_id + 1,
            evidence[i].conditions.empty()
                ? std::u16string(u"Conditions…")
                : u"Conditions: " + workspace::autorules::ShortName(
                                        base::UTF8ToUTF16(evidence[i].conditions)),
            icon("pencil"));
        item->AddItemWithIcon(
            base_id + 2,
            evidence[i].note.empty()
                ? std::u16string(u"Note…")
                : u"Note: " + workspace::autorules::ShortName(
                                  base::UTF8ToUTF16(evidence[i].note)),
            icon("pencil"));
        item->AddItemWithIcon(base_id + 3, u"Remove", icon("trash"));
        evidence_menu_->AddSubMenu(
            0,
            workspace::autorules::ShortName(
                base::UTF8ToUTF16("“" + evidence[i].quote + "”")),
            item.get());
        evidence_item_menus_.push_back(std::move(item));
      }
      evidence_menu_->AddSeparator(ui::NORMAL_SEPARATOR);
      evidence_menu_->AddItemWithIcon(kCopyEvidence, u"Copy All as Markdown",
                                      icon("copy"));
      menu_model_.AddSubMenuWithIcon(
          0, u"Evidence · " + base::NumberToString16(evidence.size()),
          evidence_menu_.get(), icon("bookmark"));
    }
    // Share a Scene and Recipes (10.2, 10.3).
    share_menu_ = std::make_unique<ui::SimpleMenuModel>(this);
    share_menu_->AddItemWithIcon(kShareMarkdown, u"Copy as Markdown",
                                 icon("copy"));
    share_menu_->AddItemWithIcon(kShareFile, u"Save File…", icon("bookmark"));
    share_menu_->AddItemWithIcon(kShareHtml, u"Save as HTML…", icon("bookmark"));
    menu_model_.AddSubMenuWithIcon(0, u"Share Scene", share_menu_.get(),
                                   icon("copy"));
    menu_model_.AddItemWithIcon(kSaveRecipe, u"Save as Recipe",
                                icon("bookmark"));
    menu_model_.AddSeparator(ui::NORMAL_SEPARATOR);
    menu_model_.AddItemWithIcon(kRename, u"Rename…", icon("pencil"));
    menu_model_.AddItemWithIcon(kPause, u"Pause", icon("pause"));
    menu_model_.AddItemWithIcon(kDone, u"Mark as Done", icon("check"));
    menu_model_.AddSeparator(ui::NORMAL_SEPARATOR);
    menu_model_.AddItemWithIcon(kDelete, u"Delete Activity…", icon("trash"));
    runner_ = std::make_unique<views::MenuRunner>(
        &menu_model_, views::MenuRunner::HAS_MNEMONICS,
        base::BindRepeating(&ActivityHeader::OnMenuClosed,
                            weak_factory_.GetWeakPtr()));
    runner_->RunMenuAt(GetWidget(), nullptr, anchor,
                       views::MenuAnchorPosition::kTopRight, source);
  }

  void OnMenuClosed() { SetHovered(IsMouseHovered()); }

  raw_ptr<BrowserWindowInterface> browser_;
  const std::string id_;
  raw_ptr<HeaderButton> add_ = nullptr;
  raw_ptr<HeaderButton> more_ = nullptr;
  std::u16string title_;
  std::u16string count_;
  std::string icon_ = kDefaultIcon;
  bool hovered_ = false;
  bool signal_ = false;
  ui::SimpleMenuModel menu_model_;
  std::unique_ptr<ui::SimpleMenuModel> saved_menu_;
  std::vector<std::string> saved_;
  std::unique_ptr<ui::SimpleMenuModel> paths_menu_;
  std::vector<std::string> paths_;
  std::unique_ptr<ui::SimpleMenuModel> compare_menu_;
  std::vector<std::string> compare_paths_;
  std::unique_ptr<ui::SimpleMenuModel> share_menu_;
  std::unique_ptr<ui::SimpleMenuModel> evidence_menu_;
  std::vector<std::unique_ptr<ui::SimpleMenuModel>> evidence_item_menus_;
  std::vector<workspace::Evidence> evidence_;
  std::unique_ptr<views::MenuRunner> runner_;
  base::CallbackListSubscription workspace_subscription_;
  base::WeakPtrFactory<ActivityHeader> weak_factory_{this};
};

BEGIN_METADATA(ActivityHeader)
END_METADATA

// One paused Activity in the shelf.
class ResumeRow : public views::Button {
  METADATA_HEADER(ResumeRow, views::Button)

 public:
  ResumeRow(BrowserWindowInterface* browser, const Activity& activity)
      : views::Button(base::BindRepeating(&ResumeRow::Resume,
                                          base::Unretained(this))),
        browser_(browser),
        id_(activity.id),
        title_(TitleOf(activity)),
        ago_(activity.last_pause ? Ago(*activity.last_pause) : u"") {
    GetViewAccessibility().SetName(u"Resume " + title_);
    SetTooltipText(u"Resume “" + title_ + u"”");
    SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(), static_cast<int>(kRadiusRow));
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0, 28);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      PaintRowHover(canvas, this, gfx::RectF(GetLocalBounds()));
    }
    const SkColor muted = Muted(this);
    PaintLucide(canvas, "rotate-ccw", gfx::Point(kRowIconCenter, height() / 2),
                13, muted);
    const gfx::FontList caption = UiCaptionFont();
    const int ago_width = gfx::GetStringWidth(ago_, caption) + 8;
    canvas->DrawStringRectWithFlags(
        title_, UiFont(), Foreground(this, 0xB0),
        gfx::Rect(kRowTextX - 4, 0,
                  std::max(0, width() - ago_width - kRowTextX), height()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
    canvas->DrawStringRectWithFlags(
        ago_, caption, muted, gfx::Rect(width() - ago_width - 6, 0, ago_width,
                                        height()),
        gfx::Canvas::TEXT_ALIGN_RIGHT);
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  void Resume() { ResumeActivity(browser_, id_); }

  raw_ptr<BrowserWindowInterface> browser_;
  std::string id_;
  std::u16string title_;
  std::u16string ago_;
};

BEGIN_METADATA(ResumeRow)
END_METADATA

class ResumeShelf : public views::View {
  METADATA_HEADER(ResumeShelf, views::View)

 public:
  explicit ResumeShelf(BrowserWindowInterface* browser) : browser_(browser) {
    GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);
    GetViewAccessibility().SetName(u"Paused Activities");
    activities_subscription_ = AddActivitiesChangedCallback(
        base::BindRepeating(&ResumeShelf::ScheduleRebuild,
                            base::Unretained(this)));
    if (WorkspaceService* service =
            WorkspaceService::For(browser->GetProfile())) {
      workspace_subscription_ = service->AddChangedCallback(base::BindRepeating(
          [](ResumeShelf* shelf, const workspace::ChangeSet& changes) {
            if (!changes.activities.empty()) {
              shelf->ScheduleRebuild();
            }
          },
          base::Unretained(this)));
      service->WhenLoaded(base::BindOnce(&ResumeShelf::Rebuild,
                                         weak_factory_.GetWeakPtr()));
    }
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    int height = 0;
    for (const views::View* child : children()) {
      height += child->GetPreferredSize().height();
    }
    return gfx::Size(0, height);
  }

  void Layout(PassKey) override {
    int y = 0;
    for (views::View* child : children()) {
      const int h = child->GetPreferredSize().height();
      child->SetBounds(0, y, width(), h);
      y += h;
    }
  }

 private:
  // Never synchronously: a row's own click starts most changes, and the
  // row must outlive its callback.
  void ScheduleRebuild() {
    if (rebuild_posted_) {
      return;
    }
    rebuild_posted_ = true;
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&ResumeShelf::Rebuild, weak_factory_.GetWeakPtr()));
  }

  void Rebuild() {
    rebuild_posted_ = false;
    RemoveAllChildViews();
    // In the Ready order once it has earned it (11.2).
    std::vector<Activity> paused =
        OrderForShelf(browser_, PausedActivities(browser_));
    // Resting Activities (6.8 AU-09) wait in the Library instead.
    std::erase_if(paused, [&](const Activity& activity) {
      return IsRestingActivity(browser_, activity.id);
    });
    for (size_t i = 0; i < paused.size() && i < kShelfLimit; ++i) {
      AddChildView(std::make_unique<ResumeRow>(browser_, paused[i]));
    }
    PreferredSizeChanged();
    SchedulePaint();
  }

  raw_ptr<BrowserWindowInterface> browser_;
  bool rebuild_posted_ = false;
  base::CallbackListSubscription activities_subscription_;
  base::CallbackListSubscription workspace_subscription_;
  base::WeakPtrFactory<ResumeShelf> weak_factory_{this};
};

BEGIN_METADATA(ResumeShelf)
END_METADATA

class LaterRow : public views::Button {
  METADATA_HEADER(LaterRow, views::Button)

 public:
  explicit LaterRow(BrowserWindowInterface* browser)
      : views::Button(base::BindRepeating(&LaterRow::Open,
                                          base::Unretained(this))),
        browser_(browser) {
    SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(), static_cast<int>(kRadiusRow));
    if (WorkspaceService* service =
            WorkspaceService::For(browser->GetProfile())) {
      subscription_ = service->AddChangedCallback(base::BindRepeating(
          [](LaterRow* row, const workspace::ChangeSet&) { row->Update(); },
          base::Unretained(this)));
      service->WhenLoaded(
          base::BindOnce(&LaterRow::Update, weak_factory_.GetWeakPtr()));
    }
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0, count_ > 0 ? 30 : 0);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    if (count_ == 0) {
      return;
    }
    if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      PaintRowHover(canvas, this, gfx::RectF(GetLocalBounds()));
    }
    PaintLucide(canvas, "clock", gfx::Point(kRowIconCenter, height() / 2), 13,
                Muted(this));
    canvas->DrawStringRectWithFlags(
        u"Later · " + base::NumberToString16(count_), UiFont(),
        Foreground(this, 0xA0),
        gfx::Rect(kRowTextX - 4, 0, std::max(0, width() - kRowTextX), height()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  void Update() {
    const int count =
        static_cast<int>(PagesIn(browser_, Container::kLater).size());
    GetViewAccessibility().SetName(u"Later, " + base::NumberToString16(count) +
                                   u" pages");
    if (count != count_) {
      count_ = count;
      SetVisible(count_ > 0);
      PreferredSizeChanged();
    }
    SchedulePaint();
  }

  void Open();

  raw_ptr<BrowserWindowInterface> browser_;
  int count_ = -1;
  base::CallbackListSubscription subscription_;
  base::WeakPtrFactory<LaterRow> weak_factory_{this};
};

BEGIN_METADATA(LaterRow)
END_METADATA

// One button of the suggestion chip: the suggestion (icon + text + action)
// or its dismiss "×".
class ChipButton : public views::Button {
  METADATA_HEADER(ChipButton, views::Button)

 public:
  ChipButton(PressedCallback callback, bool dismiss)
      : views::Button(std::move(callback)), dismiss_(dismiss) {
    SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(), static_cast<int>(kRadiusRow));
    if (dismiss_) {
      SetTooltipText(u"Dismiss Suggestion");
      GetViewAccessibility().SetName(u"Dismiss Suggestion");
    }
  }

  void SetSuggestion(std::u16string text, std::u16string action) {
    text_ = std::move(text);
    action_ = std::move(action);
    if (!dismiss_) {
      GetViewAccessibility().SetName(text_ + u" " + action_);
    }
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      PaintRowHover(canvas, this, gfx::RectF(GetLocalBounds()));
    }
    if (dismiss_) {
      PaintLucide(canvas, "x", gfx::Point(width() / 2, height() / 2), 12,
                  Muted(this));
      return;
    }
    PaintLucide(canvas, "lightbulb", gfx::Point(kRowIconCenter, height() / 2),
                13, Muted(this));
    const int action_width =
        gfx::GetStringWidth(action_, UiFont()) + 8;
    canvas->DrawStringRectWithFlags(
        text_, UiFont(), Foreground(this, 0xC0),
        gfx::Rect(kRowTextX - 4, 0,
                  std::max(0, width() - kRowTextX - action_width), height()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
    canvas->DrawStringRectWithFlags(
        action_, UiFont(), Foreground(this, 0xFF),
        gfx::Rect(std::max(0, width() - action_width), 0, action_width,
                  height()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  const bool dismiss_;
  std::u16string text_, action_;
};

BEGIN_METADATA(ChipButton)
END_METADATA

class SuggestionChip : public views::View {
  METADATA_HEADER(SuggestionChip, views::View)

 public:
  explicit SuggestionChip(BrowserWindowInterface* browser)
      : browser_(browser) {
    accept_ = AddChildView(std::make_unique<ChipButton>(
        base::BindRepeating(
            [](SuggestionChip* chip) { AcceptSuggestion(chip->browser_); },
            base::Unretained(this)),
        /*dismiss=*/false));
    dismiss_ = AddChildView(std::make_unique<ChipButton>(
        base::BindRepeating(
            [](SuggestionChip* chip) { DismissSuggestion(chip->browser_); },
            base::Unretained(this)),
        /*dismiss=*/true));
    subscription_ = AddSuggestionChangedCallback(base::BindRepeating(
        &SuggestionChip::Update, base::Unretained(this)));
    Update();
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0, shown_ ? 32 : 0);
  }

  void Layout(PassKey) override {
    const int close = 28;
    accept_->SetBounds(0, 0, std::max(0, width() - close), height());
    dismiss_->SetBounds(std::max(0, width() - close), 0, close, height());
  }

  void OnPaint(gfx::Canvas* canvas) override {
    if (!shown_) {
      return;
    }
    // A faint glass pill behind the two buttons.
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(Foreground(this, 0x10));
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kRadiusRow, flags);
  }

 private:
  void Update() {
    std::optional<Suggestion> suggestion = CurrentSuggestion(browser_);
    const bool shown = suggestion.has_value();
    if (suggestion) {
      accept_->SetSuggestion(suggestion->text, suggestion->action);
    }
    if (shown != shown_) {
      shown_ = shown;
      SetVisible(shown_);
      PreferredSizeChanged();
      RefreshSidebarRows();
    }
    SchedulePaint();
  }

  raw_ptr<BrowserWindowInterface> browser_;
  raw_ptr<ChipButton> accept_ = nullptr;
  raw_ptr<ChipButton> dismiss_ = nullptr;
  bool shown_ = true;  // Update() hides it when there is nothing.
  base::CallbackListSubscription subscription_;
};

BEGIN_METADATA(SuggestionChip)
END_METADATA

// While focused: "Pinned 6 · Today 12 · 2 other activities"; a click ends
// Focus.
class FocusSummary : public views::Button {
  METADATA_HEADER(FocusSummary, views::Button)

 public:
  explicit FocusSummary(BrowserWindowInterface* browser)
      : views::Button(base::BindRepeating(
            [](BrowserWindowInterface* browser) {
              SetFocusedActivity(browser, std::nullopt);
            },
            browser)),
        browser_(browser) {
    SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
    views::InstallRoundRectHighlightPathGenerator(
        this, gfx::Insets(), static_cast<int>(kRadiusRow));
    subscription_ = AddActivitiesChangedCallback(base::BindRepeating(
        &FocusSummary::Update, base::Unretained(this)));
    Update();
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0, FocusedActivity(browser_) ? 30 : 0);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    if (!FocusedActivity(browser_)) {
      return;
    }
    if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      PaintRowHover(canvas, this, gfx::RectF(GetLocalBounds()));
    }
    PaintLucide(canvas, "minus", gfx::Point(kRowIconCenter, height() / 2),
                13, Muted(this));
    canvas->DrawStringRectWithFlags(
        text_, UiCaptionFont(), Muted(this),
        gfx::Rect(kRowTextX - 4, 0, std::max(0, width() - kRowTextX), height()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  void Update() {
    TabStripModel* model = browser_->GetTabStripModel();
    int pinned = 0, today = 0;
    for (int i = model->IndexOfFirstNonPinnedTab(); i < model->count(); ++i) {
      tabs::TabInterface* tab = model->GetTabAtIndex(i);
      if (GetTabFolder(tab)) {
        ++pinned;
      } else if (!ActivitySlotOf(browser_, tab)) {
        ++today;
      }
    }
    const int others =
        std::max(0, static_cast<int>(OpenActivities(browser_).size()) - 1);
    text_ = u"Pinned " + base::NumberToString16(pinned) + u" · Today " +
            base::NumberToString16(today);
    if (others > 0) {
      text_ += u" · " + base::NumberToString16(others) +
               (others == 1 ? u" other activity" : u" other activities");
    }
    GetViewAccessibility().SetName(u"End Focus, " + text_);
    PreferredSizeChanged();
    SchedulePaint();
  }

  raw_ptr<BrowserWindowInterface> browser_;
  std::u16string text_;
  base::CallbackListSubscription subscription_;
};

BEGIN_METADATA(FocusSummary)
END_METADATA

}  // namespace

// --- State -----------------------------------------------------------------

std::optional<std::string> FocusedActivity(BrowserWindowInterface* browser) {
  auto it = Focused().find(browser);
  if (it == Focused().end()) {
    return std::nullopt;
  }
  return it->second;
}

void SetFocusedActivity(BrowserWindowInterface* browser,
                        std::optional<std::string> activity_id) {
  if (activity_id) {
    Focused()[browser] = *activity_id;
  } else {
    Focused().erase(browser);
  }
  NotifyChanged();
}

std::unique_ptr<views::View> CreateFocusSummary(
    BrowserWindowInterface* browser) {
  return std::make_unique<FocusSummary>(browser);
}

std::vector<std::string> OpenActivities(BrowserWindowInterface* browser) {
  WorkspaceService* service = ServiceFor(browser);
  auto it = OpenLists().find(browser);
  if (!service || it == OpenLists().end()) {
    return {};
  }
  const std::string space = WorkspaceSpaceOf(browser);
  std::vector<std::string> open;
  for (const std::string& id : it->second) {
    const Activity* activity = FindActivity(service, id);
    if (activity && activity->space_id == space && !activity->done) {
      open.push_back(id);
    }
  }
  return open;
}

base::CallbackListSubscription AddActivitiesChangedCallback(
    base::RepeatingClosure callback) {
  return ChangedCallbacks().Add(std::move(callback));
}

std::string EncodeOpenActivities(BrowserWindowInterface* browser) {
  base::ListValue list;
  auto it = OpenLists().find(browser);
  if (it != OpenLists().end()) {
    for (const std::string& id : it->second) {
      list.Append(id);
    }
  }
  return base::WriteJson(list).value_or("[]");
}

void RestoreOpenActivities(BrowserWindowInterface* browser,
                           const std::string& encoded) {
  std::vector<std::string> list;
  if (std::optional<base::Value> value = base::JSONReader::Read(encoded, 0);
      value && value->is_list()) {
    for (const base::Value& item : value->GetList()) {
      if (item.is_string()) {
        list.push_back(item.GetString());
      }
    }
  }
  OpenLists()[browser] = std::move(list);
}

std::optional<ActivitySlot> ActivitySlotOf(BrowserWindowInterface* browser,
                                           const tabs::TabInterface* tab) {
  WorkspaceService* service = ServiceFor(browser);
  if (!service || !tab || tab->IsPinned()) {
    return std::nullopt;
  }
  std::optional<std::string> page_id = PageIdOf(tab->GetContents());
  if (!page_id) {
    return std::nullopt;
  }
  auto page = service->model().pages.find(*page_id);
  if (page == service->model().pages.end() ||
      page->second.container != Container::kActivity) {
    return std::nullopt;
  }
  const std::vector<std::string>& list = OpenLists()[browser];
  auto at = std::ranges::find(list, page->second.activity_id);
  ActivitySlot slot;
  slot.id = page->second.activity_id;
  slot.kept = page->second.kept;
  slot.rank = at == list.end() ? static_cast<int>(list.size())
                               : static_cast<int>(at - list.begin());
  return slot;
}

void NoteActivityOpenIn(BrowserWindowInterface* browser,
                        const std::string& activity_id) {
  if (std::ranges::find(OpenLists()[browser], activity_id) ==
      OpenLists()[browser].end()) {
    AddOpen(browser, activity_id);
  }
}

void MoveOpenActivities(BrowserWindowInterface* from,
                        BrowserWindowInterface* to) {
  const std::vector<std::string> moving = OpenLists()[from];
  for (const std::string& id : moving) {
    AddOpen(to, id);
  }
  SetOpenList(from, {});
}

int IndexAfterActivities(BrowserWindowInterface* browser) {
  TabStripModel* model = browser->GetTabStripModel();
  int index = IndexAfterFolders(browser);
  while (index < model->count() &&
         ActivitySlotOf(browser, model->GetTabAtIndex(index))) {
    ++index;
  }
  return index;
}

// --- Operations --------------------------------------------------------------

void PromptNewActivity(BrowserWindowInterface* browser,
                       std::vector<tabs::TabInterface*> tabs) {
  if (!ServiceFor(browser)) {
    return;
  }
  std::vector<tabs::TabHandle> handles;
  for (tabs::TabInterface* tab : tabs) {
    handles.push_back(tab->GetHandle());
  }
  // AU-02 (6.8): no name dialog. The name comes from the tabs, or, for an
  // empty Activity, from the first page opened in it.
  if (AutoRuleOn(browser->GetProfile(), workspace::autorules::Rule::kName)) {
    const std::u16string name = tabs.empty()
                                    ? std::u16string(workspace::autorules::kUntitled)
                                    : AutoActivityName(browser, tabs);
    const std::string id = CreateAndOpen(browser, name, std::move(handles));
    if (id.empty()) {
      return;
    }
    if (name == workspace::autorules::kUntitled) {
      MarkActivityNamePending(browser, id);
    }
    ShowToastWithAction(
        browser, u"New Activity “" + name + u"”", "layers", u"Rename",
        base::BindOnce(
            [](base::WeakPtr<BrowserWindowInterface> weak, std::string id) {
              if (BrowserWindowInterface* browser = weak.get()) {
                PromptRenameActivity(browser, id);
              }
            },
            browser->GetWeakPtr(), id));
    return;
  }
  PromptForName(
      browser, u"New Activity", u"Create", u"Untitled Activity",
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak,
             std::vector<tabs::TabHandle> handles, std::u16string name) {
            if (BrowserWindowInterface* browser = weak.get()) {
              CreateAndOpen(browser, std::move(name), std::move(handles));
            }
          },
          browser->GetWeakPtr(), std::move(handles)));
}

void MoveTabsToActivity(BrowserWindowInterface* browser,
                        const std::vector<tabs::TabInterface*>& tabs,
                        const std::string& activity_id,
                        bool kept) {
  WorkspaceService* service = ServiceFor(browser);
  if (!service || !FindActivity(service, activity_id)) {
    return;
  }
  TabStripModel* model = browser->GetTabStripModel();
  std::vector<workspace::Op> ops;
  for (tabs::TabInterface* tab : tabs) {
    const int index = model->GetIndexOfTab(tab);
    if (index == TabStripModel::kNoTab) {
      continue;
    }
    if (tab->IsPinned()) {
      model->SetTabPinned(index, false);
    }
    if (GetTabFolder(tab)) {
      RemoveTabFromFolder(browser, tab);
    }
    std::optional<std::string> page_id = PageIdOf(tab->GetContents());
    if (!page_id || !service->model().pages.contains(*page_id)) {
      continue;
    }
    workspace::MovePage move;
    move.page = *page_id;
    move.container = Container::kActivity;
    move.activity = activity_id;
    move.kept = kept;
    ops.push_back(std::move(move));
  }
  if (ops.empty()) {
    return;
  }
  AddOpen(browser, activity_id);
  service->ApplyAll(ops, browser, "Moved to Activity");
  NotifyChanged();
}

void SetTabKept(BrowserWindowInterface* browser,
                tabs::TabInterface* tab,
                bool kept) {
  WorkspaceService* service = ServiceFor(browser);
  std::optional<ActivitySlot> slot = ActivitySlotOf(browser, tab);
  if (!service || !slot || slot->kept == kept) {
    return;
  }
  workspace::MovePage move;
  move.page = *PageIdOf(tab->GetContents());
  move.container = Container::kActivity;
  move.activity = slot->id;
  move.kept = kept;
  service->Apply(move, browser, kept ? "Kept" : "Unkept");
  NotifyChanged();
}

void NewTabInActivity(BrowserWindowInterface* browser,
                      const std::string& activity_id) {
  if (!ServiceFor(browser)) {
    return;
  }
  AddOpen(browser, activity_id);
  PlaceNextNewTabInActivity(browser, activity_id);
  chrome::AddTabAt(browser, GURL(), IndexAfterActivities(browser),
                   /*foreground=*/true);
}

namespace {
// The split among `tabs` (an Activity's), as a Scene; single if none.
workspace::Scene SceneOf(BrowserWindowInterface* browser,
                         const std::vector<tabs::TabInterface*>& tabs) {
  workspace::Scene scene;
  TabStripModel* model = browser->GetTabStripModel();
  for (tabs::TabInterface* tab : tabs) {
    std::optional<split_tabs::SplitTabId> split = tab->GetSplit();
    if (!split) {
      continue;
    }
    split_tabs::SplitTabData* data = model->GetSplitData(*split);
    if (!data) {
      continue;
    }
    std::vector<tabs::TabInterface*> pair = data->ListTabs();
    if (pair.size() != 2) {
      continue;
    }
    std::optional<std::string> start = PageIdOf(pair[0]->GetContents());
    std::optional<std::string> end = PageIdOf(pair[1]->GetContents());
    if (!start || !end) {
      continue;
    }
    const split_tabs::SplitTabVisualData* visual = data->visual_data();
    scene.layout = visual->split_layout() == split_tabs::SplitTabLayout::kStacked
                       ? workspace::Layout::kStacked
                       : workspace::Layout::kSideBySide;
    scene.ratio = std::clamp(visual->split_ratio(), 0.1, 0.9);
    scene.start_page_id = *start;
    scene.end_page_id = *end;
    scene.focused = pair[1]->IsActivated() ? 1 : 0;
    break;
  }
  return scene;
}
}  // namespace

void RecordActivityScenes(BrowserWindowInterface* browser) {
  WorkspaceService* service = ServiceFor(browser);
  if (!service) {
    return;
  }
  TabStripModel* model = browser->GetTabStripModel();
  // A split joins one container (7.1): a Today pane split with an
  // Activity's page joins that Activity, Loose.
  std::vector<workspace::Op> joins;
  for (int i = 0; i < model->count(); ++i) {
    tabs::TabInterface* tab = model->GetTabAtIndex(i);
    std::optional<split_tabs::SplitTabId> split = tab->GetSplit();
    std::optional<ActivitySlot> slot = ActivitySlotOf(browser, tab);
    if (!split || !slot) {
      continue;
    }
    split_tabs::SplitTabData* data = model->GetSplitData(*split);
    if (!data) {
      continue;
    }
    for (tabs::TabInterface* pane : data->ListTabs()) {
      if (pane == tab || pane->IsPinned() || GetTabFolder(pane) ||
          ActivitySlotOf(browser, pane)) {
        continue;
      }
      if (std::optional<std::string> page = PageIdOf(pane->GetContents());
          page && service->model().pages.contains(*page)) {
        workspace::MovePage move;
        move.page = *page;
        move.container = Container::kActivity;
        move.activity = slot->id;
        joins.push_back(move);
      }
    }
  }
  if (!joins.empty()) {
    service->ApplyAll(joins, browser, "Joined the Activity");
  }
  for (const std::string& id : OpenActivities(browser)) {
    const Activity* activity = FindActivity(service, id);
    if (!activity) {
      continue;
    }
    const workspace::Scene scene = SceneOf(browser, TabsOf(browser, id));
    auto it = service->model().scenes.find({id, activity->current_path_id});
    if (it != service->model().scenes.end() && it->second == scene) {
      continue;
    }
    if (it == service->model().scenes.end() &&
        scene.layout == workspace::Layout::kSingle) {
      continue;
    }
    workspace::SetScene set;
    set.activity = id;
    set.path = activity->current_path_id;
    set.scene = scene;
    service->Apply(set);
  }
  if (!joins.empty()) {
    NotifyChanged();
  }
}

// ---- Paths (9.1) -------------------------------------------------------------

void SwitchActivityPath(BrowserWindowInterface* browser,
                        const std::string& activity_id,
                        const std::string& path_id) {
  WorkspaceService* service = ServiceFor(browser);
  const Activity* activity = service ? FindActivity(service, activity_id)
                                     : nullptr;
  if (!activity || activity->current_path_id == path_id) {
    return;
  }
  // The path being left: saved like a pause; the other comes back like a
  // resume (its own pages and scene).
  PauseActivity(browser, activity_id, /*show_toast=*/false);
  workspace::SwitchPath op;
  op.activity = activity_id;
  op.path = path_id;
  if (service->Apply(op).ok) {
    ResumeActivity(browser, activity_id);
  }
}

void ExplorePath(BrowserWindowInterface* browser, tabs::TabInterface* from) {
  WorkspaceService* service = ServiceFor(browser);
  std::optional<ActivitySlot> slot =
      from ? ActivitySlotOf(browser, from) : std::nullopt;
  std::optional<std::string> page_id =
      slot ? PageIdOf(from->GetContents()) : std::nullopt;
  if (!service || !page_id) {
    return;
  }
  const std::string activity_id = slot->id;
  const Activity* activity = FindActivity(service, activity_id);
  auto page = service->model().pages.find(*page_id);
  if (!activity || page == service->model().pages.end()) {
    return;
  }
  const std::string old_path = activity->current_path_id;
  Page source = page->second;
  source.nav_hash = service->SaveNavigation(from->GetContents());
  const std::string path_id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  std::u16string title = workspace::autorules::ShortName(from->GetContents()->GetTitle());
  if (title.empty()) {
    title = u"Another path";
  }
  PauseActivity(browser, activity_id, /*show_toast=*/false);
  workspace::CreatePath create;
  create.id = path_id;
  create.activity = activity_id;
  create.parent = old_path;
  create.title = base::UTF16ToUTF8(title);
  create.forked_from_page = source.id;
  workspace::RestoreRecords start;
  // Created after the path exists (CopyIntoPath only counts pages).
  Page copy = workspace::CopyIntoPath(
      service->model(), source,
      base::Uuid::GenerateRandomV4().AsLowercaseString(), path_id,
      /*kept=*/true, Now());
  copy.was_live = true;  // Opens as the path's first tab.
  start.pages.push_back(copy);
  workspace::SwitchPath to;
  to.activity = activity_id;
  to.path = path_id;
  if (!service->ApplyAll({create, start, to}, browser, "Explore Another Path")) {
    ShowToast(browser, u"Couldn't start another path");
    ResumeActivity(browser, activity_id);
    return;
  }
  ResumeActivity(browser, activity_id);
  ShowToastWithAction(
      browser, u"Exploring “" + title + u"”", "route", u"Back",
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak, std::string activity,
             std::string path) {
            if (BrowserWindowInterface* browser = weak.get()) {
              SwitchActivityPath(browser, activity, path);
            }
          },
          browser->GetWeakPtr(), activity_id, old_path));
}

void ExplorePathOf(BrowserWindowInterface* browser,
                   const std::string& activity_id) {
  // From the selected tab when it is in the Activity, else its last used.
  TabStripModel* model = browser->GetTabStripModel();
  tabs::TabInterface* from = nullptr;
  if (tabs::TabInterface* active = model->GetActiveTab()) {
    if (std::optional<ActivitySlot> slot = ActivitySlotOf(browser, active);
        slot && slot->id == activity_id) {
      from = active;
    }
  }
  if (!from) {
    for (tabs::TabInterface* tab : TabsOf(browser, activity_id)) {
      if (!from || tab->GetContents()->GetLastActiveTimeTicks() >
                       from->GetContents()->GetLastActiveTimeTicks()) {
        from = tab;
      }
    }
  }
  if (from) {
    ExplorePath(browser, from);
  }
}

bool TabIsOffMain(BrowserWindowInterface* browser,
                  const tabs::TabInterface* tab) {
  WorkspaceService* service = ServiceFor(browser);
  std::optional<std::string> page_id =
      service && tab ? PageIdOf(tab->GetContents()) : std::nullopt;
  if (!page_id) {
    return false;
  }
  auto page = service->model().pages.find(*page_id);
  return page != service->model().pages.end() &&
         page->second.container == Container::kActivity &&
         page->second.path_id !=
             workspace::MainPathOf(service->model(), page->second.activity_id);
}

void KeepTabInMain(BrowserWindowInterface* browser, tabs::TabInterface* tab) {
  WorkspaceService* service = ServiceFor(browser);
  std::optional<std::string> page_id =
      service && tab ? PageIdOf(tab->GetContents()) : std::nullopt;
  if (!page_id) {
    return;
  }
  std::optional<Page> copy = workspace::KeepInMainCopy(
      service->model(), *page_id,
      base::Uuid::GenerateRandomV4().AsLowercaseString(), Now());
  if (!copy) {
    ShowToast(browser, u"Already in Main", "check");
    return;
  }
  copy->nav_hash = service->SaveNavigation(tab->GetContents());
  workspace::RestoreRecords keep;
  keep.pages.push_back(*copy);
  if (!service->Apply(keep, browser, "Keep in Main").ok) {
    return;
  }
  // The page's Evidence comes along (9.1 Keep in Main).
  int pos = static_cast<int>(
      service->EvidenceOf(copy->activity_id, copy->path_id).size());
  for (const workspace::Evidence& evidence : service->AllEvidence()) {
    if (evidence.page_id == *page_id) {
      workspace::Evidence moved = evidence;
      moved.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
      moved.page_id = copy->id;
      moved.path_id = copy->path_id;
      moved.pos = pos++;
      service->PutEvidence(moved);
    }
  }
  NotifyChanged();
  ShowToastWithAction(
      browser, u"Kept in Main", "check", u"Undo",
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak) {
            BrowserWindowInterface* browser = weak.get();
            WorkspaceService* service = ServiceFor(browser);
            if (service && service->UndoLabel(browser) == "Keep in Main") {
              service->Undo(browser);
              NotifyChanged();
            }
          },
          browser->GetWeakPtr()));
}

void CloseCurrentPath(BrowserWindowInterface* browser,
                      const std::string& activity_id) {
  WorkspaceService* service = ServiceFor(browser);
  const Activity* activity = service ? FindActivity(service, activity_id)
                                     : nullptr;
  if (!activity) {
    return;
  }
  const std::string path_id = activity->current_path_id;
  auto path = service->model().paths.find(path_id);
  if (path == service->model().paths.end() || path->second.parent_id.empty()) {
    return;  // Main stays.
  }
  const std::u16string title = base::UTF8ToUTF16(path->second.title);
  // Its tabs are saved first, so every page has its navigation for the
  // Archive.
  PauseActivity(browser, activity_id, /*show_toast=*/false);
  workspace::ClosePath close;
  close.path = path_id;
  if (!service->Apply(close, browser, "Close Path").ok) {
    ShowToast(browser, u"Couldn't close the path");
    ResumeActivity(browser, activity_id);
    return;
  }
  ResumeActivity(browser, activity_id);
  ShowToastWithAction(
      browser, u"Closed “" + title + u"”", "route", u"Undo",
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak, std::string activity) {
            BrowserWindowInterface* browser = weak.get();
            WorkspaceService* service = ServiceFor(browser);
            if (!service || service->UndoLabel(browser) != "Close Path") {
              return;
            }
            PauseActivity(browser, activity, /*show_toast=*/false);
            service->Undo(browser);
            ResumeActivity(browser, activity);
          },
          browser->GetWeakPtr(), activity_id));
}

// ---- Evidence (9.2) -----------------------------------------------------------

std::optional<std::pair<std::string, std::u16string>> EvidenceTarget(
    BrowserWindowInterface* browser,
    content::WebContents* contents) {
  WorkspaceService* service = ServiceFor(browser);
  if (!service) {
    return std::nullopt;
  }
  std::string activity_id;
  if (tabs::TabInterface* tab =
          contents ? tabs::TabInterface::MaybeGetFromContents(contents)
                   : nullptr) {
    if (std::optional<ActivitySlot> slot = ActivitySlotOf(browser, tab)) {
      activity_id = slot->id;
    }
  }
  if (activity_id.empty()) {
    const std::vector<std::string> open = OpenActivities(browser);
    if (open.empty()) {
      return std::nullopt;
    }
    activity_id = open.front();
  }
  const Activity* activity = FindActivity(service, activity_id);
  if (!activity) {
    return std::nullopt;
  }
  return std::make_pair(activity_id, TitleOf(*activity));
}

void KeepAsEvidence(BrowserWindowInterface* browser,
                    content::WebContents* contents,
                    const std::u16string& selection,
                    const GURL& page_url) {
  WorkspaceService* service = ServiceFor(browser);
  std::optional<std::pair<std::string, std::u16string>> target =
      EvidenceTarget(browser, contents);
  if (!service || !target) {
    return;
  }
  const Activity* activity = FindActivity(service, target->first);
  // Only the text the user selected is kept (NEXT_GEN_SPEC 1.4-5).
  const std::string quote = workspace::CleanQuote(base::UTF16ToUTF8(selection));
  if (!activity || quote.empty() || !page_url.SchemeIsHTTPOrHTTPS()) {
    return;
  }
  workspace::Evidence evidence;
  evidence.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  evidence.activity_id = target->first;
  evidence.path_id = activity->current_path_id;
  if (std::optional<std::string> page = PageIdOf(contents)) {
    auto it = service->model().pages.find(*page);
    if (it != service->model().pages.end() &&
        it->second.activity_id == target->first) {
      evidence.page_id = *page;
      evidence.path_id = it->second.path_id;
    }
  }
  evidence.url = workspace::WithoutFragment(page_url);
  evidence.title = contents ? base::UTF16ToUTF8(contents->GetTitle())
                            : std::string();
  evidence.quote = quote;
  evidence.selector = workspace::TextFragmentFor(quote);
  evidence.captured = Now();
  evidence.pos = static_cast<int>(
      service->EvidenceOf(evidence.activity_id, evidence.path_id).size());
  service->PutEvidence(evidence);
  NotifyChanged();
  ShowToastWithAction(
      browser, u"Kept as Evidence in “" + target->second + u"”", "bookmark",
      u"Undo",
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak, std::string id) {
            if (WorkspaceService* service = ServiceFor(weak.get())) {
              service->RemoveEvidence(id);
              NotifyChanged();
            }
          },
          browser->GetWeakPtr(), evidence.id));
}

void ComparePaths(BrowserWindowInterface* browser,
                  const std::string& activity_id,
                  const std::string& other_path_id) {
  WorkspaceService* service = ServiceFor(browser);
  if (!service) {
    return;
  }
  // This path's page: the selected tab if it is in the Activity, else its
  // last used tab.
  TabStripModel* model = browser->GetTabStripModel();
  tabs::TabInterface* here = nullptr;
  if (tabs::TabInterface* active = model->GetActiveTab()) {
    if (std::optional<ActivitySlot> slot = ActivitySlotOf(browser, active);
        slot && slot->id == activity_id && !active->IsSplit()) {
      here = active;
    }
  }
  if (!here) {
    for (tabs::TabInterface* tab : TabsOf(browser, activity_id)) {
      if (!tab->IsSplit() &&
          (!here || tab->GetContents()->GetLastActiveTimeTicks() >
                        here->GetContents()->GetLastActiveTimeTicks())) {
        here = tab;
      }
    }
  }
  // The other path's most recently used page.
  const Page* there = nullptr;
  for (const auto& [id, page] : service->model().pages) {
    if (page.container == Container::kActivity &&
        page.activity_id == activity_id && page.path_id == other_path_id &&
        (!there || page.last_active > there->last_active)) {
      there = &page;
    }
  }
  if (!here || !there) {
    ShowToast(browser, u"Nothing to compare yet");
    return;
  }
  const std::u16string title = base::UTF8ToUTF16(there->title);
  const GURL url(there->url);
  service->LoadNavigation(
      there->nav_hash,
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak, tabs::TabHandle here,
             GURL url, std::u16string title,
             std::optional<NavigationList> navigation) {
            BrowserWindowInterface* browser = weak.get();
            tabs::TabInterface* tab = here.Get();
            if (!browser || !tab) {
              return;
            }
            if (!navigation) {
              navigation = WorkspaceService::SingleEntry(url.spec(), title);
            }
            TabStripModel* model = browser->GetTabStripModel();
            // No page id: a plain tab, not the other path's page (closing it
            // leaves both paths as they were).
            content::WebContents* contents = chrome::AddRestoredTab(
                browser, navigation->entries, model->GetIndexOfTab(tab) + 1,
                navigation->selected, std::string(), std::nullopt,
                /*select=*/false, /*pin=*/false, base::TimeTicks(),
                base::Time(), nullptr, sessions::SerializedUserAgentOverride(),
                {}, /*from_session_restore=*/false, std::nullopt);
            if (!contents) {
              return;
            }
            const int index = model->GetIndexOfWebContents(contents);
            model->AddToNewSplit(
                {model->GetIndexOfTab(tab), index},
                split_tabs::SplitTabVisualData(
                    split_tabs::SplitTabLayout::kSideBySide),
                split_tabs::SplitTabCreatedSource::kTabContextMenu);
          },
          browser->GetWeakPtr(), here->GetHandle(), url, title));
}

void KeepAsEvidenceInNewActivity(BrowserWindowInterface* browser,
                                 content::WebContents* contents,
                                 const std::u16string& selection,
                                 const GURL& page_url) {
  WorkspaceService* service = ServiceFor(browser);
  const std::string space = WorkspaceSpaceOf(browser);
  if (!service || space.empty() || !contents) {
    return;
  }
  workspace::CreateActivity create;
  create.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  create.space = space;
  std::u16string name = workspace::autorules::ShortName(contents->GetTitle());
  create.title = name.empty() ? std::string("Evidence") : base::UTF16ToUTF8(name);
  create.icon = kDefaultIcon;
  if (!service->Apply(create, browser, "New Activity").ok) {
    return;
  }
  TouchActivity(service, create.id, /*opened=*/true);
  AddOpen(browser, create.id);
  KeepAsEvidence(browser, contents, selection, page_url);
}

void WatchDownloadSignals(Profile* profile) {
  if (!profile || profile->IsOffTheRecord() || Signals().contains(profile)) {
    return;
  }
  if (content::DownloadManager* manager = profile->GetDownloadManager()) {
    Signals()[profile] = std::make_unique<DownloadSignals>(profile, manager);
  }
}

void ClearPeripheralSignal(const content::WebContents* contents) {
  if (std::optional<std::string> page = PageIdOf(contents);
      page && DownloadDots().erase(*page)) {
    NotifyChanged();
  }
}

void PauseActivity(BrowserWindowInterface* browser,
                   const std::string& activity_id,
                   bool show_toast) {
  WorkspaceService* service = ServiceFor(browser);
  const Activity* activity = service ? FindActivity(service, activity_id)
                                     : nullptr;
  if (!activity) {
    return;
  }
  const std::u16string title = TitleOf(*activity);
  const std::string space = activity->space_id;
  TabStripModel* model = browser->GetTabStripModel();
  std::vector<tabs::TabInterface*> tabs = TabsOf(browser, activity_id);
  NoteActivityPaused(browser, activity_id);  // Ready (11.2).
  // 1. A checkpoint of the Space as it was.
  service->Checkpoint(space, WorkspaceService::kReasonPause,
                      "Paused " + base::UTF16ToUTF8(title));
  // 2. The scene: a split among its tabs, and which side had focus.
  const workspace::Scene scene = SceneOf(browser, tabs);
  std::vector<workspace::Op> ops;
  {
    workspace::SetScene set;
    set.activity = activity_id;
    set.path = activity->current_path_id;
    set.scene = scene;
    ops.push_back(set);
  }
  // 3. Each tab's navigation, marked as live when paused.
  for (tabs::TabInterface* tab : tabs) {
    std::optional<std::string> page_id = PageIdOf(tab->GetContents());
    if (!page_id) {
      continue;
    }
    workspace::SavePage save;
    save.page = *page_id;
    save.nav_hash = service->SaveNavigation(tab->GetContents());
    save.was_live = true;
    ops.push_back(save);
  }
  if (!service->ApplyAll(ops, nullptr, std::string())) {
    // A scene the model rejects (pages gone) must not stop the pause.
    ops.erase(ops.begin());
    service->ApplyAll(ops, nullptr, std::string());
  }
  TouchActivity(service, activity_id, /*opened=*/false);
  // 4. Close its tabs; their pages stay in the Activity (not archived).
  RemoveOpen(browser, activity_id);
  std::vector<tabs::TabHandle> handles;
  for (tabs::TabInterface* tab : tabs) {
    handles.push_back(tab->GetHandle());
  }
  if (static_cast<int>(handles.size()) == model->count()) {
    chrome::AddTabAt(browser, GURL(), -1, /*foreground=*/true);
  }
  {
    ScopedKeepPagesOnClose keep(browser);
    for (const tabs::TabHandle& handle : handles) {
      tabs::TabInterface* tab = handle.Get();
      const int index = tab ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
      if (index != TabStripModel::kNoTab) {
        keep.Close(model, index, TabCloseTypes::CLOSE_USER_GESTURE);
      }
    }
  }
  service->FlushNow();
  NotifyChanged();
  if (!show_toast) {
    return;
  }
  ShowToastWithAction(
      browser, u"Paused “" + title + u"”", "pause", u"Undo",
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak, std::string id) {
            if (BrowserWindowInterface* browser = weak.get()) {
              ResumeActivity(browser, id);
            }
          },
          browser->GetWeakPtr(), activity_id));
}

void ResumeActivity(BrowserWindowInterface* browser,
                    const std::string& activity_id,
                    bool keep_selection) {
  WorkspaceService* service = ServiceFor(browser);
  const Activity* activity = service ? FindActivity(service, activity_id)
                                     : nullptr;
  if (!activity) {
    return;
  }
  // Open in another window: go there.
  if (BrowserWindowInterface* other =
          WindowWithOpen(browser->GetProfile(), activity_id);
      other && other != browser) {
    other->GetWindow()->Activate();
    return;
  }
  if (activity->space_id != WorkspaceSpaceOf(browser)) {
    SwitchSpace(browser, activity->space_id);
  }
  if (activity->done) {
    workspace::UpdateActivity update;
    update.id = activity_id;
    update.status = 0;
    service->Apply(update);
    activity = FindActivity(service, activity_id);
  }
  // Already open here: show its last tab.
  if (!TabsOf(browser, activity_id).empty() && !keep_selection) {
    AddOpen(browser, activity_id);
    TabStripModel* model = browser->GetTabStripModel();
    model->ActivateTabAt(model->GetIndexOfTab(TabsOf(browser, activity_id)[0]));
    return;
  }
  const std::string path = activity->current_path_id;
  workspace::Scene scene;
  if (auto it = service->model().scenes.find({activity_id, path});
      it != service->model().scenes.end()) {
    scene = it->second;
  }
  // The scene's panes, then the pages that were tabs, then Kept pages.
  std::vector<Page> pages;
  std::set<std::string> chosen;
  auto take = [&](const std::string& id) {
    auto it = service->model().pages.find(id);
    if (it == service->model().pages.end() || chosen.contains(id) ||
        it->second.container != Container::kActivity ||
        it->second.activity_id != activity_id ||
        pages.size() >= kResumeLimit ||
        TabForPage(browser->GetProfile(), id)) {
      return;
    }
    chosen.insert(id);
    pages.push_back(it->second);
  };
  if (scene.layout != workspace::Layout::kSingle) {
    take(scene.start_page_id);
    take(scene.end_page_id);
  }
  std::vector<const Page*> members;
  for (const auto& [id, page] : service->model().pages) {
    if (page.container == Container::kActivity &&
        page.activity_id == activity_id && page.path_id == path) {
      members.push_back(&page);
    }
  }
  std::ranges::sort(members, [](const Page* a, const Page* b) {
    if (a->kept != b->kept) {
      return a->kept;
    }
    return a->pos < b->pos;
  });
  for (const Page* page : members) {
    if (page->was_live) {
      take(page->id);
    }
  }
  if (pages.empty()) {
    for (const Page* page : members) {
      if (page->kept) {
        take(page->id);
      }
    }
  }
  TouchActivity(service, activity_id, /*opened=*/true);
  NoteActivityResumed(browser, activity_id);  // Ready (11.2).
  AddOpen(browser, activity_id);
  if (pages.empty()) {
    if (keep_selection) {
      RefreshSidebarRows();
    } else {
      NewTabInActivity(browser, activity_id);
    }
    return;
  }
  Resumer::Start(browser, activity_id, std::move(pages), scene,
                 keep_selection);
}

std::vector<std::string> PauseActivitiesForClosingWindow(
    BrowserWindowInterface* browser) {
  WorkspaceService* service = ServiceFor(browser);
  if (!service) {
    return {};
  }
  std::vector<std::string> paused;
  for (const std::string& id : OpenActivities(browser)) {
    const Activity* activity = FindActivity(service, id);
    if (!activity) {
      continue;
    }
    std::vector<tabs::TabInterface*> tabs = TabsOf(browser, id);
    std::vector<workspace::Op> ops;
    {
      workspace::SetScene set;
      set.activity = id;
      set.path = activity->current_path_id;
      set.scene = SceneOf(browser, tabs);
      ops.push_back(set);
    }
    for (tabs::TabInterface* tab : tabs) {
      std::optional<std::string> page_id = PageIdOf(tab->GetContents());
      if (!page_id) {
        continue;
      }
      workspace::SavePage save;
      save.page = *page_id;
      save.nav_hash = service->SaveNavigation(tab->GetContents());
      save.was_live = true;
      ops.push_back(save);
    }
    if (!service->ApplyAll(ops, nullptr, std::string())) {
      ops.erase(ops.begin());
      service->ApplyAll(ops, nullptr, std::string());
    }
    TouchActivity(service, id, /*opened=*/false);
    NoteActivityPaused(browser, id);
    paused.push_back(id);
  }
  for (const std::string& id : paused) {
    RemoveOpen(browser, id);
  }
  if (!paused.empty()) {
    service->FlushNow();
    NotifyChanged();
  }
  return paused;
}

void ReopenActivitiesAfterCancelledClose(
    BrowserWindowInterface* browser,
    const std::vector<std::string>& activity_ids) {
  WorkspaceService* service = ServiceFor(browser);
  if (!service) {
    return;
  }
  for (const std::string& id : activity_ids) {
    if (!TabsOf(browser, id).empty()) {
      TouchActivity(service, id, /*opened=*/true);
      AddOpen(browser, id);
    }
  }
  NotifyChanged();
}

void MarkActivityDone(BrowserWindowInterface* browser,
                      const std::string& activity_id) {
  WorkspaceService* service = ServiceFor(browser);
  if (!service || !FindActivity(service, activity_id)) {
    return;
  }
  const std::vector<std::string> open = OpenActivities(browser);
  if (!TabsOf(browser, activity_id).empty() ||
      std::ranges::find(open, activity_id) != open.end()) {
    PauseActivity(browser, activity_id);
  }
  workspace::UpdateActivity update;
  update.id = activity_id;
  update.status = 1;
  service->Apply(update, browser, "Marked as done");
  NotifyChanged();
}

void PromptRenameActivity(BrowserWindowInterface* browser,
                          const std::string& activity_id) {
  WorkspaceService* service = ServiceFor(browser);
  const Activity* activity = service ? FindActivity(service, activity_id)
                                     : nullptr;
  if (!activity) {
    return;
  }
  PromptForName(
      browser, u"Rename Activity", u"Rename", TitleOf(*activity),
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak, std::string id,
             std::u16string name) {
            BrowserWindowInterface* browser = weak.get();
            WorkspaceService* service = ServiceFor(browser);
            if (!service || name.empty()) {
              return;
            }
            workspace::UpdateActivity update;
            update.id = id;
            update.title = base::UTF16ToUTF8(name);
            service->Apply(update, browser, "Renamed");
            NotifyChanged();
          },
          browser->GetWeakPtr(), activity_id));
}

void PromptDeleteActivity(BrowserWindowInterface* browser,
                          const std::string& activity_id) {
  WorkspaceService* service = ServiceFor(browser);
  const Activity* activity = service ? FindActivity(service, activity_id)
                                     : nullptr;
  if (!activity) {
    return;
  }
  const std::u16string title = TitleOf(*activity);
  ShowConfirmDialog(
      browser, u"Delete “" + title + u"”?",
      u"Its tabs close and its pages move to the Archive. You can undo this.",
      u"Delete",
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak, std::string id,
             std::u16string title) {
            BrowserWindowInterface* browser = weak.get();
            WorkspaceService* service = ServiceFor(browser);
            if (!service) {
              return;
            }
            // Its tabs' navigations first, so the Archive can reopen them.
            TabStripModel* model = browser->GetTabStripModel();
            std::vector<tabs::TabInterface*> tabs = TabsOf(browser, id);
            std::vector<workspace::Op> saves;
            for (tabs::TabInterface* tab : tabs) {
              if (std::optional<std::string> page =
                      PageIdOf(tab->GetContents())) {
                workspace::SavePage save;
                save.page = *page;
                save.nav_hash = service->SaveNavigation(tab->GetContents());
                save.was_live = true;
                saves.push_back(save);
              }
            }
            service->ApplyAll(saves, nullptr, std::string());
            RemoveOpen(browser, id);
            std::vector<tabs::TabHandle> handles;
            for (tabs::TabInterface* tab : tabs) {
              handles.push_back(tab->GetHandle());
            }
            if (static_cast<int>(handles.size()) == model->count()) {
              chrome::AddTabAt(browser, GURL(), -1, /*foreground=*/true);
            }
            {
              ScopedKeepPagesOnClose keep(browser);
              for (const tabs::TabHandle& handle : handles) {
                tabs::TabInterface* tab = handle.Get();
                const int index =
                    tab ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
                if (index != TabStripModel::kNoTab) {
                  keep.Close(model, index, TabCloseTypes::CLOSE_USER_GESTURE);
                }
              }
            }
            workspace::DeleteActivity remove;
            remove.id = id;
            service->Apply(remove, browser,
                           "Deleted " + base::UTF16ToUTF8(title));
            NotifyChanged();
            ShowToastWithAction(
                browser, u"Deleted “" + title + u"”", "trash", u"Undo",
                base::BindOnce(
                    [](base::WeakPtr<BrowserWindowInterface> weak) {
                      BrowserWindowInterface* browser = weak.get();
                      if (WorkspaceService* service = ServiceFor(browser)) {
                        service->Undo(browser);
                        NotifyChanged();
                      }
                    },
                    browser->GetWeakPtr()));
          },
          browser->GetWeakPtr(), activity_id, title));
}

void ToggleActivityCollapsed(BrowserWindowInterface* browser,
                             const std::string& activity_id) {
  WorkspaceService* service = ServiceFor(browser);
  const Activity* activity = service ? FindActivity(service, activity_id)
                                     : nullptr;
  if (!activity) {
    return;
  }
  workspace::UpdateActivity update;
  update.id = activity_id;
  update.collapsed = !activity->collapsed;
  service->Apply(update);
  NotifyChanged();
}

std::vector<Activity> PausedActivities(BrowserWindowInterface* browser) {
  std::vector<Activity> paused;
  WorkspaceService* service = ServiceFor(browser);
  if (!service) {
    return paused;
  }
  const std::string space = WorkspaceSpaceOf(browser);
  for (const auto& [id, activity] : service->model().activities) {
    if (activity.space_id == space && !activity.done &&
        !WindowWithOpen(browser->GetProfile(), id)) {
      paused.push_back(activity);
    }
  }
  std::ranges::sort(paused, [](const Activity& a, const Activity& b) {
    return a.last_pause.value_or(a.updated) > b.last_pause.value_or(b.updated);
  });
  return paused;
}

std::vector<Activity> SpaceActivities(BrowserWindowInterface* browser,
                                      bool done) {
  std::vector<Activity> list;
  WorkspaceService* service = ServiceFor(browser);
  if (!service) {
    return list;
  }
  const std::string space = WorkspaceSpaceOf(browser);
  for (const auto& [id, activity] : service->model().activities) {
    if (activity.space_id == space && activity.done == done) {
      list.push_back(activity);
    }
  }
  std::ranges::sort(list, [](const Activity& a, const Activity& b) {
    return std::max(a.last_open.value_or(0), a.last_pause.value_or(0)) >
           std::max(b.last_open.value_or(0), b.last_pause.value_or(0));
  });
  return list;
}

std::unique_ptr<views::View> CreateActivityHeader(
    BrowserWindowInterface* browser,
    const std::string& activity_id) {
  return std::make_unique<ActivityHeader>(browser, activity_id);
}

std::optional<std::string> ActivityIdOfHeader(const views::View* view) {
  if (const auto* header = views::AsViewClass<ActivityHeader>(view)) {
    return header->id();
  }
  return std::nullopt;
}

std::unique_ptr<views::View> CreateResumeShelf(
    BrowserWindowInterface* browser) {
  return std::make_unique<ResumeShelf>(browser);
}

std::unique_ptr<views::View> CreateSuggestionChip(
    BrowserWindowInterface* browser) {
  return std::make_unique<SuggestionChip>(browser);
}

std::unique_ptr<views::View> CreateLaterRow(BrowserWindowInterface* browser) {
  return std::make_unique<LaterRow>(browser);
}

namespace {
void LaterRow::Open() {
  // The Library's Later section (ramosus_library), or the first page.
  ShowLibrarySection(browser_, "later");
}
}  // namespace

}  // namespace mori

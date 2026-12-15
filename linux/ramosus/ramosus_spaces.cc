#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/memory/ref_counted.h"
#include "base/task/thread_pool.h"
#include "base/functional/bind.h"
#include "base/task/single_thread_task_runner.h"
#include "base/i18n/case_conversion.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "base/values.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_tabrestore.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_favicons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_film.h"
#include "chrome/browser/ui/views/ramosus/ramosus_folders.h"
#include "chrome/browser/ui/views/ramosus/ramosus_glass.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identity_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_json_file.h"
#include "chrome/browser/ui/views/ramosus/ramosus_little.h"
#include "chrome/browser/ui/views/ramosus/ramosus_page_binding.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_tab_names.h"
#include "chrome/browser/ui/views/ramosus/ramosus_themes.h"
#include "chrome/browser/ui/views/ramosus/ramosus_activities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_sync_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace_hooks.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "components/constrained_window/constrained_window_views.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_model.h"
#include "chrome/common/webui_url_constants.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/serialized_user_agent_override.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/base/mojom/ui_base_types.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/checkbox.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/dialog_delegate.h"
#include "url/gurl.h"

namespace mori {
namespace {

constexpr int kChipSize = 28;
// Buttons shown before the rest go into the "more" menu: the sidebar is narrow.
constexpr size_t kMaxChips = 5;
constexpr int kNewSpaceMenuCommand = 9000;

// The profile's Spaces, read from and written to "Ramosus Spaces.json".
class SpaceStore {
 public:
  static SpaceStore* For(Profile* profile) {
    return ForPath(profile->GetOriginalProfile()->GetPath());
  }

  // The store of the profile in folder `path`, loaded or not (Copy Spaces
  // from Other Profiles reads one without loading that profile).
  static SpaceStore* ForPath(const base::FilePath& path) {
    static base::NoDestructor<
        std::map<base::FilePath, std::unique_ptr<SpaceStore>>>
        all;
    auto& store = (*all)[path];
    if (!store) {
      store =
          std::make_unique<SpaceStore>(path.AppendASCII("Ramosus Spaces.json"));
    }
    return store.get();
  }

  explicit SpaceStore(base::FilePath path)
      : file_(std::move(path),
              base::BindOnce(&SpaceStore::OnLoaded, base::Unretained(this))) {}

  bool loaded() const { return loaded_; }
  spaces::Store& store() { return store_; }
  const spaces::Store& store() const { return store_; }

  // After any change to store(): saves it and tells the observers.
  void Changed() {
    file_.Write(base::Value(spaces::ToValue(store_)));
    observers_.Notify();
  }

  base::CallbackListSubscription AddObserver(base::RepeatingClosure closure) {
    return observers_.Add(std::move(closure));
  }

  // The last deleted Space and where it was, for Undo Delete Space.
  std::optional<std::pair<spaces::Space, size_t>> deleted;

 private:
  void OnLoaded(std::optional<base::Value> value) {
    std::optional<spaces::Store> parsed =
        value ? spaces::FromValue(*value) : std::nullopt;
    if (parsed) {
      store_ = std::move(*parsed);
    } else {
      // A profile that never used Spaces (or a damaged file: the live tabs are
      // in the session, so nothing is lost by starting again).
      store_ = spaces::DefaultStore(
          base::Uuid::GenerateRandomV4().AsLowercaseString());
      file_.Write(base::Value(spaces::ToValue(store_)));
    }
    loaded_ = true;
    observers_.Notify();
  }

  spaces::Store store_;
  bool loaded_ = false;
  base::RepeatingClosureList observers_;
  JsonFile file_;
};

std::string NewId() {
  return base::Uuid::GenerateRandomV4().AsLowercaseString();
}

// ---- One Space per window (3.6, D-17) ---------------------------------------

bool PerWindow(Profile* profile) {
  return base::FeatureList::IsEnabled(kRamosusWorkspaceSpaces) &&
         WorkspaceService::IsEnabledFor(profile);
}

std::map<BrowserWindowInterface*, std::string>& WindowSpaces() {
  static base::NoDestructor<std::map<BrowserWindowInterface*, std::string>>
      spaces;
  return *spaces;
}

std::map<BrowserWindowInterface*, base::CallbackListSubscription>&
WindowSpaceSubscriptions() {
  static base::NoDestructor<
      std::map<BrowserWindowInterface*, base::CallbackListSubscription>>
      subscriptions;
  return *subscriptions;
}

// The Space the window shows; empty with the feature on and none chosen
// yet. Without the feature, the profile's.
std::string CurrentOf(BrowserWindowInterface* browser,
                      const spaces::Store& store) {
  if (!PerWindow(browser->GetProfile())) {
    return store.active;
  }
  auto it = WindowSpaces().find(browser);
  return it == WindowSpaces().end() ? std::string() : it->second;
}

std::set<std::string> ShownElsewhere(BrowserWindowInterface* browser) {
  std::set<std::string> shown;
  for (const auto& [other, id] : WindowSpaces()) {
    if (other != browser && other->GetProfile() == browser->GetProfile()) {
      shown.insert(id);
    }
  }
  return shown;
}

BrowserWindowInterface* WindowShowing(Profile* profile,
                                      const std::string& id,
                                      BrowserWindowInterface* except) {
  for (const auto& [window, shown] : WindowSpaces()) {
    if (window != except && window->GetProfile() == profile && shown == id) {
      return window;
    }
  }
  return nullptr;
}

void SetWindowSpace(BrowserWindowInterface* browser,
                    spaces::Store& store,
                    const std::string& id) {
  WindowSpaces()[browser] = id;
  store.active = id;  // The last one shown: new windows and older builds.
  if (!WindowSpaceSubscriptions().contains(browser)) {
    WindowSpaceSubscriptions()[browser] =
        browser->RegisterBrowserDidClose(base::BindRepeating(
            [](BrowserWindowInterface* closed) {
              WindowSpaces().erase(closed);
              const uintptr_t key = reinterpret_cast<uintptr_t>(closed);
              base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
                  FROM_HERE,
                  base::BindOnce(
                      [](uintptr_t key) {
                        std::erase_if(WindowSpaceSubscriptions(),
                                      [key](const auto& entry) {
                                        return reinterpret_cast<uintptr_t>(
                                                   entry.first) == key;
                                      });
                      },
                      key));
            }));
  }
  if (SessionService* session =
          SessionServiceFactory::GetForProfile(browser->GetProfile())) {
    session->AddWindowExtraData(browser->GetSessionID(), kWindowSpaceKey, id);
  }
}

// The tabs that belong to a Space: everything but favorites.
std::vector<spaces::SavedTab> Snapshot(TabStripModel* model, int* selected) {
  std::vector<spaces::SavedTab> out;
  *selected = -1;
  for (int i = model->IndexOfFirstNonPinnedTab(); i < model->count(); ++i) {
    content::WebContents* contents = model->GetWebContentsAt(i);
    GURL url = contents->GetLastCommittedURL();
    if (!url.is_valid() || url.is_empty()) {
      url = contents->GetVisibleURL();
    }
    if (!url.is_valid() || url.is_empty()) {
      continue;
    }
    spaces::SavedTab saved;
    saved.url = url.spec();
    saved.title = base::UTF16ToUTF8(contents->GetTitle());
    saved.folder = GetTabFolderData(contents);
    if (std::optional<std::u16string> name = GetTabName(contents)) {
      saved.custom_name = base::UTF16ToUTF8(*name);
    }
    saved.page_id = PageIdOf(contents).value_or(std::string());
    if (i == model->active_index()) {
      *selected = static_cast<int>(out.size());
    }
    out.push_back(std::move(saved));
  }
  return out;
}

// An unloaded tab at the end of the window, as session restore makes them.
content::WebContents* RestoreSavedTab(BrowserWindowInterface* browser,
                                      const spaces::SavedTab& tab) {
  // With the workspace on, the page's whole back/forward list (C2).
  if (!tab.page_id.empty()) {
    if (WorkspaceService* service =
            WorkspaceService::For(browser->GetProfile());
        service && service->loaded()) {
      auto page = service->model().pages.find(tab.page_id);
      if (page != service->model().pages.end() &&
          !page->second.nav_hash.empty()) {
        if (std::optional<NavigationList> navigation =
                service->CachedNavigation(page->second.nav_hash)) {
          std::map<std::string, std::string> extra_data;
          if (!tab.folder.empty()) {
            extra_data[kTabFolderKey] = tab.folder;
          }
          if (!tab.custom_name.empty()) {
            extra_data[kTabNameKey] = tab.custom_name;
          }
          extra_data[kTabPageKey] = tab.page_id;
          content::WebContents* contents = chrome::AddRestoredTab(
              browser, navigation->entries,
              browser->GetTabStripModel()->count(), navigation->selected,
              std::string(), std::nullopt, /*select=*/false, /*pin=*/false,
              base::TimeTicks(), base::Time(), nullptr,
              sessions::SerializedUserAgentOverride(), extra_data,
              /*from_session_restore=*/false, std::nullopt);
          if (contents) {
            FetchIconForUnloadedTab(contents);
            if (!tab.folder.empty()) {
              PersistTabFolder(contents);
            }
          }
          return contents;
        }
      }
    }
  }
  sessions::SerializedNavigationEntry entry;
  entry.set_index(0);
  entry.set_virtual_url(GURL(tab.url));
  entry.set_title(base::UTF8ToUTF16(tab.title));
  entry.set_transition_type(ui::PAGE_TRANSITION_AUTO_BOOKMARK);
  entry.set_timestamp(base::Time::Now());
  std::map<std::string, std::string> extra_data;
  if (!tab.folder.empty()) {
    extra_data[kTabFolderKey] = tab.folder;
  }
  if (!tab.custom_name.empty()) {
    extra_data[kTabNameKey] = tab.custom_name;
  }
  if (!tab.page_id.empty()) {
    extra_data[kTabPageKey] = tab.page_id;
  }
  const sessions::SerializedNavigationEntry entries[] = {entry};
  content::WebContents* contents = chrome::AddRestoredTab(
      browser, entries, browser->GetTabStripModel()->count(), 0, std::string(),
      std::nullopt, /*select=*/false, /*pin=*/false, base::TimeTicks(),
      base::Time(), nullptr, sessions::SerializedUserAgentOverride(),
      extra_data, /*from_session_restore=*/false, std::nullopt);
  if (contents) {
    FetchIconForUnloadedTab(contents);
    if (!tab.folder.empty()) {
      PersistTabFolder(contents);
    }
  }
  return contents;
}

// Saves the window's tabs as the active Space, shows `id`, and returns.
void Show(BrowserWindowInterface* browser,
          SpaceStore* spaces_store,
          const std::string& id) {
  spaces::Store& store = spaces_store->store();
  const std::string current = CurrentOf(browser, store);
  if (id == current || !spaces::Find(store, id)) {
    return;
  }
  // D-17: a Space is shown in one window at a time.
  if (PerWindow(browser->GetProfile()) &&
      WindowShowing(browser->GetProfile(), id, browser)) {
    ShowToastWithAction(
        browser,
        u"“" + base::UTF8ToUTF16(spaces::Find(store, id)->name) +
            u"” is open in another window",
        "layers", u"Move Here",
        base::BindOnce(
            [](base::WeakPtr<BrowserWindowInterface> weak, std::string id) {
              if (BrowserWindowInterface* browser = weak.get()) {
                MoveSpaceHere(browser, id);
              }
            },
            browser->GetWeakPtr(), id));
    return;
  }
  TabStripModel* model = browser->GetTabStripModel();

  // Leaving: remember what is on screen.
  if (spaces::Space* leaving = spaces::Find(store, current)) {
    int selected = -1;
    leaving->tabs = Snapshot(model, &selected);
    leaving->selected = selected;
  }
  std::vector<tabs::TabHandle> old_tabs;
  for (int i = model->IndexOfFirstNonPinnedTab(); i < model->count(); ++i) {
    old_tabs.push_back(model->GetTabAtIndex(i)->GetHandle());
  }

  // Arriving: the Space's tabs, or one blank tab.
  const spaces::Space* arriving = spaces::Find(store, id);
  std::vector<spaces::SavedTab> tabs = arriving->tabs;
  const int selected = arriving->selected;
  if (tabs.empty()) {
    tabs.push_back({"chrome://newtab/", "New Tab", "", ""});
  }
  std::vector<tabs::TabHandle> added;
  for (const spaces::SavedTab& tab : tabs) {
    if (content::WebContents* contents = RestoreSavedTab(browser, tab)) {
      if (!tab.custom_name.empty()) {
        if (tabs::TabInterface* ti =
                tabs::TabInterface::GetFromContents(contents)) {
          SetTabName(ti, base::UTF8ToUTF16(tab.custom_name));
        }
      }
      added.push_back(
          tabs::TabInterface::GetFromContents(contents)->GetHandle());
    }
  }
  if (added.empty()) {
    ShowToast(browser, u"Couldn't open that Space's tabs");
    return;
  }
  // Show the tab to select before the old ones close, so that closing them
  // doesn't load whichever tab happens to sit beside them.
  const size_t pick =
      selected >= 0 && static_cast<size_t>(selected) < added.size()
          ? static_cast<size_t>(selected)
          : 0;
  if (tabs::TabInterface* tab = added[pick].Get()) {
    const int index = model->GetIndexOfTab(tab);
    if (index != TabStripModel::kNoTab) {
      model->ActivateTabAt(index);
    }
  }
  {
    // The pages of the Space being left stay where they are (saved).
    ScopedKeepPagesOnClose keep(browser);
    for (const tabs::TabHandle& handle : old_tabs) {
      tabs::TabInterface* tab = handle.Get();
      const int index =
          tab ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
      if (index != TabStripModel::kNoTab) {
        keep.Close(model, index, TabCloseTypes::CLOSE_NONE);
      }
    }
  }
  if (PerWindow(browser->GetProfile())) {
    SetWindowSpace(browser, store, id);
  } else {
    store.active = id;
  }
  spaces_store->Changed();
}

bool Ready(BrowserWindowInterface* browser, SpaceStore* spaces_store) {
  if (!spaces_store->loaded()) {
    ShowToast(browser, u"Spaces are still loading");
    return false;
  }
  return true;
}

// ---- Dialogs ---------------------------------------------------------------

// Asks for a name.
class NameDialog : public views::DialogDelegate {
 public:
  NameDialog(std::u16string title,
             std::u16string accept_label,
             std::u16string initial,
             base::OnceCallback<void(std::u16string)> accepted)
      : accepted_(std::move(accepted)) {
    SetTitle(title);
    SetButtonLabel(ui::mojom::DialogButton::kOk, std::move(accept_label));
    SetModalType(ui::mojom::ModalType::kWindow);
    SetShowCloseButton(false);
    set_margins(gfx::Insets::VH(16, 20));
    auto contents = std::make_unique<views::View>();
    contents->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical));
    field_ = contents->AddChildView(std::make_unique<views::Textfield>());
    field_->SetText(initial);
    field_->SelectAll(false);
    field_->GetViewAccessibility().SetName(u"Space name");
    field_->SetPreferredSize(
        gfx::Size(280, field_->GetPreferredSize().height()));
    SetContentsView(std::move(contents));
    SetInitiallyFocusedView(field_);
    SetAcceptCallback(
        base::BindOnce(&NameDialog::OnAccepted, base::Unretained(this)));
  }

 private:
  void OnAccepted() {
    std::move(accepted_).Run(std::u16string(field_->GetText()));
  }

  base::OnceCallback<void(std::u16string)> accepted_;
  raw_ptr<views::Textfield> field_ = nullptr;
};

// Asks for any number of items from a list, then confirms the selection.
class MultiSelectionDialog : public views::DialogDelegate {
 public:
  MultiSelectionDialog(std::u16string title,
                       std::u16string message,
                       const std::vector<std::u16string>& choices,
                       std::u16string accept_label,
                       base::OnceCallback<void(std::vector<size_t>)> accepted)
      : accepted_(std::move(accepted)) {
    SetTitle(title);
    SetButtonLabel(ui::mojom::DialogButton::kOk, std::move(accept_label));
    SetModalType(ui::mojom::ModalType::kWindow);
    SetShowCloseButton(false);
    set_margins(gfx::Insets::VH(16, 20));
    set_fixed_width(480);
    auto contents = std::make_unique<views::View>();
    contents->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 10));
    auto* label =
        contents->AddChildView(std::make_unique<views::Label>(message));
    label->SetMultiLine(true);
    label->SetMaximumWidth(440);
    label->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    auto list = std::make_unique<views::View>();
    list->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 8));
    for (size_t i = 0; i < choices.size(); ++i) {
      auto checkbox = std::make_unique<views::Checkbox>(choices[i]);
      checkbox->SetMultiLine(true);
      checkbox->SetChecked(true);
      checkbox->SetCallback(base::BindRepeating(
          [](MultiSelectionDialog* dialog) { dialog->DialogModelChanged(); },
          base::Unretained(this)));
      if (i == 0) {
        SetInitiallyFocusedView(checkbox.get());
      }
      checkboxes_.push_back(list->AddChildView(std::move(checkbox)));
    }
    auto scroll = std::make_unique<views::ScrollView>();
    scroll->ClipHeightTo(0, 320);
    scroll->SetHorizontalScrollBarMode(
        views::ScrollView::ScrollBarMode::kDisabled);
    scroll->SetContents(std::move(list));
    contents->AddChildView(std::move(scroll));
    SetContentsView(std::move(contents));
    SetAcceptCallback(base::BindOnce(
        [](MultiSelectionDialog* dialog) {
          std::vector<size_t> selected;
          for (size_t i = 0; i < dialog->checkboxes_.size(); ++i) {
            if (dialog->checkboxes_[i]->GetChecked()) {
              selected.push_back(i);
            }
          }
          std::move(dialog->accepted_).Run(std::move(selected));
        },
        base::Unretained(this)));
  }

  bool IsDialogButtonEnabled(ui::mojom::DialogButton button) const override {
    if (button != ui::mojom::DialogButton::kOk) {
      return views::DialogDelegate::IsDialogButtonEnabled(button);
    }
    return std::ranges::any_of(
        checkboxes_,
        [](const views::Checkbox* checkbox) { return checkbox->GetChecked(); });
  }

 private:
  std::vector<raw_ptr<views::Checkbox>> checkboxes_;
  base::OnceCallback<void(std::vector<size_t>)> accepted_;
};

// Asks to confirm.
class ConfirmDialog : public views::DialogDelegate {
 public:
  ConfirmDialog(std::u16string title,
                std::u16string message,
                std::u16string accept_label,
                base::OnceClosure accepted,
                bool offer_cancel = true) {
    SetTitle(title);
    SetButtonLabel(ui::mojom::DialogButton::kOk, std::move(accept_label));
    if (!offer_cancel) {
      SetButtons(static_cast<int>(ui::mojom::DialogButton::kOk));
    }
    SetModalType(ui::mojom::ModalType::kWindow);
    SetShowCloseButton(false);
    set_margins(gfx::Insets::VH(16, 20));
    auto label = std::make_unique<views::Label>(message);
    label->SetMultiLine(true);
    label->SetMaximumWidth(440);
    label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    SetContentsView(std::move(label));
    SetAcceptCallback(std::move(accepted));
  }
};

void ShowDialog(BrowserWindowInterface* browser,
                std::unique_ptr<views::DialogDelegate> dialog) {
  BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser);
  if (!view || !view->GetWidget()) {
    return;
  }
  constrained_window::CreateBrowserModalDialogViews(
      std::move(dialog), view->GetWidget()->GetNativeWindow())
      ->Show();
}

// ---- The switcher ----------------------------------------------------------

// One Space's button: its Lucide icon (or its first letter), quiet until
// hovered; the shown Space sits in a lens of glass.
class SpaceChip : public views::Button {
  METADATA_HEADER(SpaceChip, views::Button)

 public:
  SpaceChip(PressedCallback callback,
            std::u16string label,
            std::u16string tooltip,
            bool active,
            bool is_space = false,
            std::string icon = std::string())
      : views::Button(std::move(callback)),
        label_(std::move(label)),
        icon_(std::move(icon)),
        active_(active) {
    SetPreferredSize(gfx::Size(kChipSize, kChipSize));
    SetTooltipText(tooltip);
    GetViewAccessibility().SetName(std::move(tooltip));
    if (is_space) {
      // A Space is one of a set, exactly one of which is shown.
      GetViewAccessibility().SetRole(ax::mojom::Role::kRadioButton);
      GetViewAccessibility().SetCheckedState(
          active ? ax::mojom::CheckedState::kTrue
                 : ax::mojom::CheckedState::kFalse);
    }
    SetFocusBehavior(FocusBehavior::ALWAYS);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const ui::ColorProvider* colors = GetColorProvider();
    const bool lit = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    gfx::RectF bounds(GetLocalBounds());
    bounds.Inset(1);
    // No frame: the shown Space is marked by the switcher's bead, and a
    // hovered one only brightens.
    const SkColor foreground =
        colors->GetColor(kColorTabForegroundActiveFrameActive);
    const SkColor color =
        SkColorSetA(foreground, active_ ? 0xF5 : lit ? 0xD0 : 0x66);
    if (IsLucideIcon(icon_)) {
      gfx::ScopedCanvas scoped(canvas);
      constexpr int kIcon = 16;
      canvas->Translate(gfx::Vector2d((width() - kIcon) / 2,
                                      (height() - kIcon) / 2));
      gfx::PaintVectorIcon(canvas, LucideIcon(icon_), kIcon, color);
    } else if (!icon_.empty()) {
      // An emoji chosen in Mori.
      canvas->DrawStringRectWithFlags(base::UTF8ToUTF16(icon_), gfx::FontList(),
                                      color, GetLocalBounds(),
                                      gfx::Canvas::TEXT_ALIGN_CENTER);
    } else {
      canvas->DrawStringRectWithFlags(
          label_,
          gfx::FontList()
              .DeriveWithWeight(gfx::Font::Weight::SEMIBOLD)
              .DeriveWithSizeDelta(-1),
          color, GetLocalBounds(),
          gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    }
    if (mark_) {
      PaintMark(canvas, colors);
    }
    if (HasFocus()) {
      cc::PaintFlags ring;
      ring.setAntiAlias(true);
      ring.setStyle(cc::PaintFlags::kStroke_Style);
      ring.setStrokeWidth(2);
      ring.setColor(colors->GetColor(ui::kColorFocusableBorderFocused));
      canvas->DrawRoundRect(bounds, 8, ring);
    }
  }

  void StateChanged(ButtonState old_state) override { SchedulePaint(); }

  // Dragged past the system's threshold, a Space chip reorders the bar
  // instead of switching to its Space (SpaceSwitcher::OnChipDrag).
  using DragCallback = base::RepeatingCallback<
      void(views::View* chip, const gfx::Point& screen_point, bool done)>;
  void set_drag_callback(DragCallback callback) { drag_ = std::move(callback); }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    press_ = event.location();
    dragging_ = false;
    return views::Button::OnMousePressed(event);
  }
  bool OnMouseDragged(const ui::MouseEvent& event) override {
    if (drag_ && !dragging_ && event.IsOnlyLeftMouseButton() &&
        ExceededDragThreshold(event.location() - press_)) {
      dragging_ = true;
    }
    if (dragging_) {
      drag_.Run(this, ScreenPoint(event), /*done=*/false);
      return true;
    }
    return views::Button::OnMouseDragged(event);
  }
  void OnMouseReleased(const ui::MouseEvent& event) override {
    if (dragging_) {
      dragging_ = false;
      SetState(STATE_NORMAL);  // A drag is not a click: no switch.
      drag_.Run(this, ScreenPoint(event), /*done=*/true);  // Last: may rebuild.
      return;
    }
    views::Button::OnMouseReleased(event);
  }
  void OnMouseCaptureLost() override {
    if (dragging_) {
      dragging_ = false;
      drag_.Run(this, gfx::Point(), /*done=*/true);  // Cancelled: no point.
    }
    views::Button::OnMouseCaptureLost();
  }

  void OnFocus() override {
    views::Button::OnFocus();
    SchedulePaint();
  }
  void OnBlur() override {
    views::Button::OnBlur();
    SchedulePaint();
  }

  bool active() const { return active_; }

  // Identities (kRamosusIdentities): another Identity's Space carries that
  // Identity's mark, one letter on a tinted dot in the chip's lower right.
  void set_mark(identity::IdentityMark mark) {
    mark_ = std::move(mark);
    SchedulePaint();
  }

 private:
  // The dot is 12px: big enough for one 8px letter, small enough to leave
  // the 16px icon readable inside the 28px chip (it overlaps only the icon's
  // corner). Its hue comes from the profile key (identity::MarkHue), so an
  // Identity looks the same in every window and on every launch.
  void PaintMark(gfx::Canvas* canvas, const ui::ColorProvider* colors) {
    constexpr float kDot = 12;
    const gfx::RectF dot(width() - kDot, height() - kDot, kDot, kDot);
    const SkScalar hsv[3] = {static_cast<SkScalar>(mark_->hue), 0.55f, 0.80f};
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setColor(SkHSVToColor(0xFF, hsv));
    canvas->DrawRoundRect(dot, kDot / 2, fill);
    // A hairline in the frame's colour keeps the dot apart from the icon.
    cc::PaintFlags edge;
    edge.setAntiAlias(true);
    edge.setStyle(cc::PaintFlags::kStroke_Style);
    edge.setStrokeWidth(1);
    edge.setColor(SkColorSetA(colors->GetColor(ui::kColorFrameActive), 0xCC));
    canvas->DrawRoundRect(dot, kDot / 2, edge);
    canvas->DrawStringRectWithFlags(
        mark_->letter,
        gfx::FontList()
            .DeriveWithWeight(gfx::Font::Weight::BOLD)
            .DeriveWithSizeDelta(-5),
        SK_ColorWHITE, gfx::ToEnclosingRect(dot),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

  gfx::Point ScreenPoint(const ui::MouseEvent& event) const {
    gfx::Point point = event.location();
    views::View::ConvertPointToScreen(this, &point);
    return point;
  }

  std::u16string label_;
  std::string icon_;
  bool active_;
  std::optional<identity::IdentityMark> mark_;
  DragCallback drag_;
  gfx::Point press_;
  bool dragging_ = false;
};

BEGIN_METADATA(SpaceChip)
END_METADATA

std::u16string FirstLetter(const std::u16string& name) {
  if (name.empty()) {
    return u"?";
  }
  const size_t length =
      name.size() > 1 && name[0] >= 0xD800 && name[0] < 0xDC00 ? 2 : 1;
  return base::i18n::ToUpper(name.substr(0, length));
}

class SpaceSwitcher : public views::View,
                      public views::ContextMenuController,
                      public ui::SimpleMenuModel::Delegate,
                      public gfx::AnimationDelegate {
  METADATA_HEADER(SpaceSwitcher, views::View)

 public:
  explicit SpaceSwitcher(BrowserWindowInterface* browser)
      : browser_(browser), menu_model_(this) {
    glide_.SetSlideDuration(base::Milliseconds(320));
    glide_.SetTweenType(gfx::Tween::EASE_OUT_3);
    SetLayoutManager(
        std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 2))
        ->set_cross_axis_alignment(
            views::BoxLayout::CrossAxisAlignment::kCenter);
    GetViewAccessibility().SetName(u"Spaces");
    subscription_ = AddSpacesChangedCallback(
        browser->GetProfile(),
        base::BindRepeating(&SpaceSwitcher::Rebuild, base::Unretained(this)));
    // Identities (PROFILES_SPEC P2a): with the flag on, the bar also lists
    // the Spaces of every other loaded Identity and rebuilds when any of them
    // changes. With it off nothing below runs and the bar is as before.
    if (IdentitiesEnabled()) {
      identities_subscription_ = AddIdentityBarCallback(
          base::BindRepeating(&SpaceSwitcher::Rebuild, base::Unretained(this)));
    }
    Rebuild();
  }

  // views::View:
  void Layout(PassKey) override {
    LayoutSuperclass<views::View>(this);
    std::optional<float> target;
    for (views::View* child : children()) {
      auto* chip = views::AsViewClass<SpaceChip>(child);
      if (chip && chip->active()) {
        target = chip->x();
      }
    }
    if (!target) {
      has_lens_ = false;
      return;
    }
    bead_light_ = -1;
    for (const SpaceInfo& info : ListSpaces(browser_)) {
      if (info.active) {
        bead_light_ = info.light;
      }
    }
    if (!has_lens_ || gfx::Animation::PrefersReducedMotion()) {
      from_ = to_ = *target;
      has_lens_ = true;
      glide_.Reset(1);
    } else if (*target != to_) {
      from_ = LensX();
      to_ = *target;
      glide_.Reset(0);
      glide_.Show();
    }
    SchedulePaint();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    if (drop_x_ >= 0) {
      // Where the dragged Space would go.
      cc::PaintFlags line;
      line.setAntiAlias(true);
      line.setColor(GetColorProvider()->GetColor(ui::kColorFocusableBorderFocused));
      canvas->DrawRoundRect(
          gfx::RectF(drop_x_ - 1, (height() - kChipSize) / 2 + 4, 2,
                     kChipSize - 8),
          1, line);
    }
    if (!has_lens_) {
      return;
    }
    // The shown Space: a bead of its light under its icon. It glides to the
    // chosen Space, drawn out a little on the way, and settles round.
    const float t = static_cast<float>(glide_.GetCurrentValue());
    const float stretch =
        std::abs(to_ - from_) > 0 ? 10 * std::sin(t * 3.14159265f) : 0;
    constexpr float kBead = 4;
    const gfx::RectF bead(LensX() + (kChipSize - kBead) / 2 - stretch / 2,
                          (height() + kChipSize) / 2 - 1.5f,
                          kBead + stretch, kBead);
    const film::Palette palette = film::PaletteForLight(
        bead_light_ >= 0 ? ThemeColors(kThemeGradients[bead_light_])
                         : film::LightFor(browser_));
    const SkPoint points[] = {{bead.x(), 0}, {bead.right(), 0}};
    const SkColor4f colors[] = {palette[1], palette[2], palette[3]};
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setShader(cc::PaintShader::MakeLinearGradient(
        points, colors, nullptr, 3, SkTileMode::kClamp));
    canvas->DrawRoundRect(bead, kBead / 2, flags);
  }

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation*) override { SchedulePaint(); }

  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(views::View* source,
                                  const gfx::Point& point,
                                  ui::mojom::MenuSourceType type) override {
    // Another Identity's chip (merged bar): its Space is managed here too,
    // in its own profile (owner: Spaces should be manageable everywhere).
    menu_profile_.clear();
    size_t count = ListSpaces(browser_).size();
    if (auto other = chip_others_.find(source); other != chip_others_.end()) {
      menu_profile_ = other->second.first;
      menu_target_ = other->second.second;
      count = std::ranges::count_if(merged_, [&](const identity::BarEntry& e) {
        return e.space.profile_key == menu_profile_;
      });
    } else if (auto it = chip_ids_.find(source); it != chip_ids_.end()) {
      menu_target_ = it->second;
    } else {
      return;
    }
    menu_anchor_ = source;
    menu_model_.Clear();
    menu_model_.AddItem(kRename, u"Edit Space…");
    menu_model_.AddItem(kDelete, u"Delete Space…");
    menu_model_.SetEnabledAt(1, count > 1);
    runner_ = std::make_unique<views::MenuRunner>(
        &menu_model_,
        views::MenuRunner::HAS_MNEMONICS | views::MenuRunner::CONTEXT_MENU);
    runner_->RunMenuAt(GetWidget(), nullptr, gfx::Rect(point, gfx::Size()),
                       views::MenuAnchorPosition::kTopLeft, type);
  }

  // ui::SimpleMenuModel::Delegate:
  void ExecuteCommand(int command_id, int event_flags) override {
    Profile* other = menu_profile_.empty()
                         ? nullptr
                         : IdentityProfileForKey(browser_, menu_profile_);
    if (!menu_profile_.empty() && !other &&
        (command_id == kRename || command_id == kDelete)) {
      return;  // That profile is no longer loaded.
    }
    if (command_id == kRename) {
      ShowEditSpace(browser_, menu_target_,
                    menu_anchor_ ? menu_anchor_.get() : this, other);
    } else if (command_id == kDelete) {
      if (other) {
        PromptDeleteSpaceIn(browser_, other, menu_target_);
      } else {
        PromptDeleteSpace(browser_, menu_target_);
      }
    } else if (command_id >= kSwitchBase && !merged_.empty()) {
      const size_t index = static_cast<size_t>(command_id - kSwitchBase);
      if (index < merged_.size()) {
        SwitchEntry(merged_[index].space.profile_key,
                    merged_[index].space.space_id);
      }
    } else if (command_id >= kSwitchBase) {
      const auto spaces = ListSpaces(browser_);
      const size_t index = static_cast<size_t>(command_id - kSwitchBase);
      if (index < spaces.size()) {
        SwitchSpace(browser_, spaces[index].id);
      }
    } else if (command_id == kNewSpaceMenuCommand) {
      PromptNewSpace(browser_);
    }
  }

 private:
  enum { kRename = 1, kDelete = 2, kSwitchBase = 100 };

  void Rebuild() {
    menu_anchor_ = nullptr;
    RemoveAllChildViews();
    chip_ids_.clear();
    chip_keys_.clear();
    chip_others_.clear();
    merged_.clear();
    if (IdentitiesEnabled()) {
      IdentityBar bar = IdentityBarFor(browser_);
      // Only when another Identity has Spaces to show: alone, the bar keeps
      // its own order and drag exactly as without the flag.
      if (bar.HasOtherIdentities()) {
        RebuildMerged(std::move(bar));
        return;
      }
    }
    const std::vector<SpaceInfo> all = ListSpaces(browser_);
    // Up to kMaxChips buttons; with more Spaces, the fixed page holding the
    // active one (identity::ChipPage: chips never trade places) and "…",
    // which lists them all.
    std::optional<size_t> active;
    for (size_t i = 0; i < all.size(); ++i) {
      if (all[i].active) {
        active = i;
      }
    }
    const auto [first, last] = identity::ChipPage(all.size(), active, kMaxChips);
    const bool overflow = all.size() > kMaxChips;
    std::vector<const SpaceInfo*> shown;
    for (size_t i = first; i < last; ++i) {
      shown.push_back(&all[i]);
    }
    for (const SpaceInfo* info : shown) {
      auto* chip = AddChildView(std::make_unique<SpaceChip>(
          base::BindRepeating(&SpaceSwitcher::Switch, base::Unretained(this),
                              info->id),
          FirstLetter(info->name), info->name, info->active,
          /*is_space=*/true, info->icon));
      chip->set_context_menu_controller(this);
      chip->set_drag_callback(base::BindRepeating(&SpaceSwitcher::OnChipDrag,
                                                  base::Unretained(this)));
      chip_ids_[chip] = info->id;
    }
    if (overflow) {
      AddChildView(std::make_unique<SpaceChip>(
          base::BindRepeating(&SpaceSwitcher::ShowAll, base::Unretained(this)),
          u"…", u"All Spaces", false, false, "ellipsis"));
    }
    // New Space is in the footer's New menu (and the Spaces' menus).
    PreferredSizeChanged();
  }

  void Switch(const std::string& id) { SwitchSpace(browser_, id); }

  // The merged bar (kRamosusIdentities): every loaded Identity's Spaces in
  // identity::MergeBarOrder's order. This Identity's chips work as before
  // (switch in place, Edit/Delete menu); another Identity's chips carry its
  // mark, name it in the tooltip, and hand the window off. Their Edit/Delete
  // menu edits that profile's Spaces store (PromptDeleteSpaceIn, the editor
  // with a target profile); nothing else of that profile is touched.
  void RebuildMerged(IdentityBar bar) {
    merged_ = std::move(bar.entries);
    identity_names_ = std::move(bar.names);
    std::optional<size_t> active;
    for (size_t i = 0; i < merged_.size(); ++i) {
      if (merged_[i].space.active) {
        active = i;
      }
    }
    const auto [first, last] =
        identity::ChipPage(merged_.size(), active, kMaxChips);
    const bool overflow = merged_.size() > kMaxChips;
    std::vector<size_t> shown;
    for (size_t i = first; i < last; ++i) {
      shown.push_back(i);
    }
    for (size_t index : shown) {
      const identity::BarEntry& entry = merged_[index];
      const bool own = !entry.mark.has_value();
      auto* chip = AddChildView(std::make_unique<SpaceChip>(
          base::BindRepeating(&SpaceSwitcher::SwitchEntry,
                              base::Unretained(this), entry.space.profile_key,
                              entry.space.space_id),
          FirstLetter(entry.space.name), EntryLabel(entry), entry.space.active,
          /*is_space=*/true, entry.space.icon));
      chip->set_context_menu_controller(this);
      if (own) {
        chip_ids_[chip] = entry.space.space_id;
      } else {
        chip->set_mark(*entry.mark);
        chip_others_[chip] = {entry.space.profile_key, entry.space.space_id};
      }
      chip->set_drag_callback(base::BindRepeating(&SpaceSwitcher::OnChipDrag,
                                                  base::Unretained(this)));
      chip_keys_[chip] = identity::BarKey(entry.space);
    }
    if (overflow) {
      AddChildView(std::make_unique<SpaceChip>(
          base::BindRepeating(&SpaceSwitcher::ShowAll, base::Unretained(this)),
          u"…", u"All Spaces", false, false, "ellipsis"));
    }
    PreferredSizeChanged();
  }

  // "Space" for this Identity's Spaces, "Space · Identity" for the others'
  // (tooltip, accessible name and the All Spaces menu).
  std::u16string EntryLabel(const identity::BarEntry& entry) const {
    if (!entry.mark) {
      return entry.space.name;
    }
    auto it = identity_names_.find(entry.space.profile_key);
    return it == identity_names_.end() || it->second.empty()
               ? entry.space.name
               : entry.space.name + u" · " + it->second;
  }

  // A chip of the merged bar, always after the click returns: another
  // Identity's Space is handed off, and an own Space may bring back a window
  // a handoff hid (which orders this window out). Either rebuilds the bar,
  // which must not happen inside the chip's own event. (Own Spaces otherwise
  // switch in place as before, one task later.)
  void SwitchEntry(const std::string& profile_key, const std::string& id) {
    SwitchToIdentitySpaceSoon(browser_, profile_key, id);
  }

  std::string CurrentKey() const {
    return IdentityKeyOf(browser_->GetProfile());
  }

  // A chip dragged along the bar: a line marks where it would go; dropped,
  // its Space moves there. (A point outside the bar, or none, cancels.)
  void OnChipDrag(views::View* chip, const gfx::Point& screen_point, bool done) {
    // The merged bar drags by bar key ("profile/space"); the plain bar by
    // Space id, as before.
    const std::map<views::View*, std::string>& ids =
        merged_.empty() ? chip_ids_ : chip_keys_;
    auto dragged = ids.find(chip);
    gfx::Point point = screen_point;
    views::View::ConvertPointFromScreen(this, &point);
    gfx::Rect area = GetLocalBounds();
    area.Outset(gfx::Outsets::VH(12, 8));  // A little slack around the bar.
    const bool inside = !screen_point.IsOrigin() && area.Contains(point);
    // The chips in order, and the first whose middle is past the point.
    std::vector<std::pair<views::View*, std::string>> chips;
    for (views::View* child : children()) {
      if (auto it = ids.find(child); it != ids.end()) {
        chips.emplace_back(child, it->second);
      }
    }
    size_t gap = chips.size();
    for (size_t i = 0; i < chips.size(); ++i) {
      if (point.x() < chips[i].first->bounds().CenterPoint().x()) {
        gap = i;
        break;
      }
    }
    if (!done) {
      drop_x_ = inside ? (gap < chips.size() ? chips[gap].first->x() - 1
                                            : chips.empty()
                                                  ? 0
                                                  : chips.back().first->bounds().right() + 1)
                       : -1;
      SchedulePaint();
      return;
    }
    drop_x_ = -1;
    SchedulePaint();
    if (!inside || dragged == ids.end()) {
      return;
    }
    const std::string id = dragged->second;
    const std::string before = gap < chips.size() ? chips[gap].second : "";
    if (!merged_.empty()) {
      DropMerged(id, before);
      return;
    }
    // Not from inside the chip's own event: moving rebuilds every chip.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<BrowserWindowInterface> weak,
                          std::string id, std::string before) {
                         if (BrowserWindowInterface* browser = weak.get()) {
                           MoveSpace(browser, id, before);
                         }
                       },
                       browser_->GetWeakPtr(), id, before));
  }

  // A chip of the merged bar dropped before `before` (a bar key, "" for the
  // end). The whole order is stored in this profile's Ramosus Settings; if
  // the chip is one of this Identity's Spaces, its own store follows too, so
  // ⌘1-9 and the next/previous Space keep matching the bar.
  void DropMerged(const std::string& key, const std::string& before) {
    std::vector<std::string> keys = identity::MoveBarKey(
        identity::BarOrderKeys(merged_), key, before);
    std::optional<std::string> own_before =
        identity::OwnSpaceAfter(keys, key, CurrentKey());
    std::string own_id;
    if (own_before) {
      own_id = key.substr(CurrentKey().size() + 1);
    }
    // Not from inside the chip's own event: both rebuild every chip.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<BrowserWindowInterface> weak,
               std::vector<std::string> keys, std::string own_id,
               std::optional<std::string> own_before) {
              BrowserWindowInterface* browser = weak.get();
              if (!browser) {
                return;
              }
              if (own_before) {
                MoveSpace(browser, own_id, *own_before);
              }
              SetIdentityBarOrderFor(browser, std::move(keys));
            },
            browser_->GetWeakPtr(), std::move(keys), std::move(own_id),
            std::move(own_before)));
  }

  void ShowAll() {
    // Identities (PROFILES_SPEC P2b): "…" opens the named, searchable Space
    // list instead of the menu. With the flag off, the menu as before.
    if (SpaceSearchAvailable(browser_)) {
      ShowSpaceList(browser_);
      return;
    }
    menu_model_.Clear();
    // The merged bar without the search: only while this window's own Spaces
    // are not read yet (SpaceSearchAvailable needs SpacesReady) but other
    // Identities' are, so merged_ holds only theirs.
    if (!merged_.empty()) {
      for (size_t i = 0; i < merged_.size(); ++i) {
        menu_model_.AddCheckItem(kSwitchBase + static_cast<int>(i),
                                 EntryLabel(merged_[i]));
      }
      menu_model_.AddSeparator(ui::NORMAL_SEPARATOR);
      menu_model_.AddItem(kNewSpaceMenuCommand, u"New Space…");
      runner_ = std::make_unique<views::MenuRunner>(
          &menu_model_, views::MenuRunner::HAS_MNEMONICS);
      runner_->RunMenuAt(GetWidget(), nullptr,
                         gfx::Rect(GetBoundsInScreen().origin(), gfx::Size()),
                         views::MenuAnchorPosition::kBubbleTopRight,
                         ui::mojom::MenuSourceType::kMouse);
      return;
    }
    const auto all = ListSpaces(browser_);
    for (size_t i = 0; i < all.size(); ++i) {
      menu_model_.AddCheckItem(kSwitchBase + static_cast<int>(i), all[i].name);
    }
    menu_model_.AddSeparator(ui::NORMAL_SEPARATOR);
    menu_model_.AddItem(kNewSpaceMenuCommand, u"New Space…");
    runner_ = std::make_unique<views::MenuRunner>(
        &menu_model_, views::MenuRunner::HAS_MNEMONICS);
    runner_->RunMenuAt(GetWidget(), nullptr,
                       gfx::Rect(GetBoundsInScreen().origin(), gfx::Size()),
                       views::MenuAnchorPosition::kBubbleTopRight,
                       ui::mojom::MenuSourceType::kMouse);
  }

  bool IsCommandIdChecked(int command_id) const override {
    if (command_id < kSwitchBase) {
      return false;
    }
    if (!merged_.empty()) {
      const size_t index = static_cast<size_t>(command_id - kSwitchBase);
      return index < merged_.size() && merged_[index].space.active;
    }
    const auto all = ListSpaces(browser_);
    const size_t index = static_cast<size_t>(command_id - kSwitchBase);
    return index < all.size() && all[index].active;
  }

  float LensX() const {
    return from_ +
           (to_ - from_) * static_cast<float>(glide_.GetCurrentValue());
  }

  raw_ptr<BrowserWindowInterface> browser_;
  base::CallbackListSubscription subscription_;
  // kRamosusIdentities only: other Identities' Spaces, the stored order.
  base::CallbackListSubscription identities_subscription_;
  // The merged bar as last built; empty when the bar is the plain one.
  std::vector<identity::BarEntry> merged_;
  std::map<std::string, std::u16string> identity_names_;
  // The merged bar's chips by bar key, this Identity's and the others'.
  std::map<views::View*, std::string> chip_keys_;
  // The shown Space's bead: where it was and where it's going, and its light.
  bool has_lens_ = false;
  int bead_light_ = -1;
  raw_ptr<views::View> menu_anchor_ = nullptr;
  float from_ = 0;
  float to_ = 0;
  gfx::SlideAnimation glide_{this};
  std::map<views::View*, std::string> chip_ids_;
  int drop_x_ = -1;  // The insertion line while a chip is dragged.
  std::string menu_target_;
  // The menu's Space belongs to this other Identity ("" for this window's).
  std::string menu_profile_;
  // Another Identity's chips: profile key and Space id.
  std::map<views::View*, std::pair<std::string, std::string>> chip_others_;
  ui::SimpleMenuModel menu_model_;
  std::unique_ptr<views::MenuRunner> runner_;
};

BEGIN_METADATA(SpaceSwitcher)
END_METADATA

}  // namespace

std::vector<SpaceInfo> ListSpaces(Profile* profile) {
  std::vector<SpaceInfo> out;
  SpaceStore* spaces_store = SpaceStore::For(profile);
  if (!spaces_store->loaded()) {
    return out;
  }
  const auto& all = spaces_store->store().spaces;
  for (size_t i = 0; i < all.size(); ++i) {
    const spaces::Space& space = all[i];
    // A Space from before Spaces had icons shows a Lucide one all the same:
    // Home's house, then the grid's icons in order.
    std::string icon = space.icon;
    if (icon.empty()) {
      icon = space.name == "Home"
                 ? "house"
                 : std::string(spaces::kSpaceIcons[(i + 1) %
                                                   std::size(spaces::kSpaceIcons)]);
    }
    out.push_back({space.id, base::UTF8ToUTF16(space.name), std::move(icon),
                   space.id == spaces_store->store().active, space.light,
                   space.tabs.size(), space.developer});
  }
  return out;
}

void MoveSpace(BrowserWindowInterface* browser,
               const std::string& id,
               const std::string& before_id) {
  SpaceStore* store = SpaceStore::For(browser->GetProfile());
  if (store->loaded() && spaces::Move(store->store(), id, before_id)) {
    store->Changed();
  }
}

void RenameSpace(Profile* profile,
                 const std::string& id,
                 const std::u16string& name) {
  SpaceStore* store = SpaceStore::For(profile);
  if (store->loaded() &&
      spaces::Rename(store->store(), id, base::UTF16ToUTF8(name))) {
    store->Changed();
  }
}

void RenameSpace(BrowserWindowInterface* browser,
                 const std::string& id,
                 const std::u16string& name) {
  RenameSpace(browser->GetProfile(), id, name);
}

void SetSpaceIcon(Profile* profile,
                  const std::string& id,
                  const std::string& icon) {
  SpaceStore* store = SpaceStore::For(profile);
  spaces::Space* space =
      store->loaded() ? spaces::Find(store->store(), id) : nullptr;
  if (space && space->icon != icon && icon.size() <= 32) {
    space->icon = icon;
    store->Changed();
  }
}

void SetSpaceIcon(BrowserWindowInterface* browser,
                  const std::string& id,
                  const std::string& icon) {
  SetSpaceIcon(browser->GetProfile(), id, icon);
}

void SetSpaceLight(Profile* profile,
                   const std::string& id,
                   int light) {
  SpaceStore* store = SpaceStore::For(profile);
  spaces::Space* space =
      store->loaded() ? spaces::Find(store->store(), id) : nullptr;
  if (space && light >= -1 && light < spaces::kLightCount &&
      space->light != light) {
    space->light = light;
    store->Changed();
  }
}

void SetSpaceLight(BrowserWindowInterface* browser,
                   const std::string& id,
                   int light) {
  SetSpaceLight(browser->GetProfile(), id, light);
}

void SetSpaceDeveloper(Profile* profile,
                       const std::string& id,
                       bool developer) {
  SpaceStore* store = SpaceStore::For(profile);
  if (store->loaded() &&
      spaces::SetDeveloper(store->store(), id, developer)) {
    store->Changed();
  }
}

void SetSpaceDeveloper(BrowserWindowInterface* browser,
                       const std::string& id,
                       bool developer) {
  SetSpaceDeveloper(browser->GetProfile(), id, developer);
}

bool ShownSpaceIsDeveloper(BrowserWindowInterface* browser) {
  SpaceStore* store = SpaceStore::For(browser->GetProfile());
  return store->loaded() &&
         spaces::IsDeveloper(store->store(), ShownSpaceIdFor(browser));
}

std::string ShownSpaceId(Profile* profile) {
  SpaceStore* store = SpaceStore::For(profile);
  return store->loaded() ? store->store().active : std::string();
}

std::string ShownSpaceIdFor(BrowserWindowInterface* browser) {
  SpaceStore* store = SpaceStore::For(browser->GetProfile());
  if (!store->loaded()) {
    return std::string();
  }
  const std::string current = CurrentOf(browser, store->store());
  return current.empty() ? store->store().active : current;
}

std::vector<SpaceInfo> ListSpaces(BrowserWindowInterface* browser) {
  std::vector<SpaceInfo> spaces = ListSpaces(browser->GetProfile());
  const std::string shown = ShownSpaceIdFor(browser);
  for (SpaceInfo& info : spaces) {
    info.active = info.id == shown;
  }
  return spaces;
}

std::optional<std::pair<SkColor, SkColor>> ShownSpaceLight(
    BrowserWindowInterface* browser) {
  SpaceStore* store = SpaceStore::For(browser->GetProfile());
  if (!store->loaded()) {
    return std::nullopt;
  }
  const spaces::Space* space =
      spaces::Find(store->store(), ShownSpaceIdFor(browser));
  if (!space || space->light < 0 || space->light >= spaces::kLightCount) {
    return std::nullopt;
  }
  return kThemeGradients[space->light];
}

void EnsureWindowSpace(BrowserWindowInterface* browser,
                       const std::string& remembered) {
  if (!PerWindow(browser->GetProfile()) || WindowSpaces().contains(browser)) {
    return;
  }
  SpaceStore* spaces_store = SpaceStore::For(browser->GetProfile());
  if (!spaces_store->loaded()) {
    return;
  }
  spaces::Store& store = spaces_store->store();
  TabStripModel* model = browser->GetTabStripModel();
  bool only_new_tab_page = false;
  if (model->count() - model->IndexOfFirstNonPinnedTab() == 1) {
    content::WebContents* contents = model->GetWebContentsAt(model->count() - 1);
    only_new_tab_page =
        contents->GetVisibleURL() == GURL(chrome::kChromeUINewTabURL) ||
        contents->GetVisibleURL().spec().starts_with("chrome://newtab");
  }
  const spaces::WindowSpaceChoice choice = spaces::ChooseWindowSpace(
      store, ShownElsewhere(browser), remembered, only_new_tab_page);
  if (choice.id.empty()) {
    // Every Space is shown, or the window brought its own tabs: a new one.
    std::optional<std::string> id = spaces::Create(
        store, NewId(), spaces::UniqueName(store));
    if (!id) {
      ShowToast(browser, u"That's as many Spaces as Ramosus keeps");
      return;  // Shares the last shown Space, as before D-17.
    }
    SetWindowSpace(browser, store, *id);
    spaces_store->Changed();
    ShowToastWithAction(
        browser,
        u"This window has its own Space, “" +
            base::UTF8ToUTF16(spaces::Find(store, *id)->name) + u"”",
        "layers", u"Rename",
        base::BindOnce(
            [](base::WeakPtr<BrowserWindowInterface> weak, std::string id) {
              if (BrowserWindowInterface* browser = weak.get()) {
                PromptRenameSpace(browser, id);
              }
            },
            browser->GetWeakPtr(), *id));
    return;
  }
  if (choice.load_tabs) {
    Show(browser, spaces_store, choice.id);  // Replaces the new-tab page.
    return;
  }
  SetWindowSpace(browser, store, choice.id);
  spaces_store->Changed();
}

void SaveWindowSpaceOnClose(BrowserWindowInterface* browser) {
  if (!PerWindow(browser->GetProfile())) {
    return;
  }
  auto it = WindowSpaces().find(browser);
  SpaceStore* spaces_store = SpaceStore::For(browser->GetProfile());
  if (it == WindowSpaces().end() || !spaces_store->loaded()) {
    return;
  }
  if (spaces::Space* space = spaces::Find(spaces_store->store(), it->second)) {
    int selected = -1;
    space->tabs = Snapshot(browser->GetTabStripModel(), &selected);
    space->selected = selected;
    spaces_store->Changed();
  }
}

void ApplyRemoteSpaces(
    Profile* profile,
    const std::map<std::string, std::optional<base::Value>>& changes,
    const std::map<std::string, std::string>& adopt) {
  SpaceStore* spaces_store = SpaceStore::For(profile);
  if (!spaces_store->loaded()) {
    return;
  }
  spaces::Store& store = spaces_store->store();
  for (const auto& [from, to] : adopt) {
    spaces::Space* space = spaces::Find(store, from);
    if (!space || spaces::Find(store, to)) {
      continue;
    }
    space->id = to;
    if (store.active == from) {
      store.active = to;
    }
    for (auto& [window, shown] : WindowSpaces()) {
      if (window->GetProfile() == profile && shown == from) {
        SetWindowSpace(window, store, to);
      }
    }
  }
  std::map<std::string, std::string> received_prev;
  for (const auto& [id, value] : changes) {
    if (!value) {
      if (store.spaces.size() > 1 && !WindowShowing(profile, id, nullptr) &&
          spaces::Find(store, id)) {
        spaces::Remove(store, id);
      }
      continue;
    }
    const base::DictValue* dict = value->GetIfDict();
    const std::string* name = dict ? dict->FindString("name") : nullptr;
    if (!name) {
      continue;
    }
    spaces::Space* space = spaces::Find(store, id);
    if (!space) {
      if (!spaces::Create(store, id, *name)) {
        continue;  // At the limit.
      }
      space = spaces::Find(store, id);
    } else if (space->name != *name) {
      spaces::Rename(store, id, *name);
    }
    if (const std::string* icon = dict->FindString("icon")) {
      space->icon = *icon;
    }
    space->light = std::clamp(dict->FindInt("light").value_or(-1), -1,
                              spaces::kLightCount - 1);
    if (const std::string* prev = dict->FindString("prev")) {
      received_prev[id] = *prev;
    }
  }
  // Order: received links for remote records, the current order for the
  // rest (the same rebuild every device does).
  std::vector<std::pair<std::string, std::string>> links;
  std::string before;
  for (const spaces::Space& space : store.spaces) {
    auto it = received_prev.find(space.id);
    links.emplace_back(space.id, it != received_prev.end() ? it->second : before);
    before = space.id;
  }
  const std::vector<std::string> order = sync::OrderSiblings(links);
  std::vector<spaces::Space> sorted;
  for (const std::string& id : order) {
    if (spaces::Space* space = spaces::Find(store, id)) {
      sorted.push_back(std::move(*space));
    }
  }
  if (sorted.size() == store.spaces.size()) {
    store.spaces = std::move(sorted);
  }
  spaces_store->Changed();
}

void MoveSpaceHere(BrowserWindowInterface* target, const std::string& id) {
  Profile* profile = target->GetProfile();
  SpaceStore* spaces_store = SpaceStore::For(profile);
  BrowserWindowInterface* holder = WindowShowing(profile, id, target);
  if (!PerWindow(profile) || !spaces_store->loaded() || !holder) {
    return;
  }
  spaces::Store& store = spaces_store->store();
  TabStripModel* to = target->GetTabStripModel();
  TabStripModel* from = holder->GetTabStripModel();
  // 1. The target leaves its Space (saved, as a switch would).
  if (spaces::Space* leaving = spaces::Find(store, CurrentOf(target, store))) {
    int selected = -1;
    leaving->tabs = Snapshot(to, &selected);
    leaving->selected = selected;
  }
  std::vector<tabs::TabHandle> old_tabs;
  for (int i = to->IndexOfFirstNonPinnedTab(); i < to->count(); ++i) {
    old_tabs.push_back(to->GetTabAtIndex(i)->GetHandle());
  }
  // 2. The Space's live tabs, in order, without reloading. Splits are
  // undone first (a split moves as two tabs); the holder keeps a blank tab
  // so it stays open.
  std::vector<tabs::TabHandle> moving;
  tabs::TabInterface* was_active = from->GetActiveTab();
  for (int i = from->IndexOfFirstNonPinnedTab(); i < from->count(); ++i) {
    moving.push_back(from->GetTabAtIndex(i)->GetHandle());
  }
  for (const tabs::TabHandle& handle : moving) {
    if (tabs::TabInterface* tab = handle.Get()) {
      if (std::optional<split_tabs::SplitTabId> split = tab->GetSplit()) {
        from->RemoveSplit(*split);
      }
    }
  }
  chrome::AddTabAt(holder, GURL(), -1, /*foreground=*/true);
  SetWindowSpace(target, store, id);
  WindowSpaces().erase(holder);
  tabs::TabHandle select;
  for (const tabs::TabHandle& handle : moving) {
    tabs::TabInterface* tab = handle.Get();
    const int index = tab ? from->GetIndexOfTab(tab) : TabStripModel::kNoTab;
    if (index == TabStripModel::kNoTab) {
      continue;
    }
    const bool selected = tab == was_active;
    std::unique_ptr<tabs::TabModel> detached =
        from->DetachTabAtForInsertion(index);
    const int at = to->InsertDetachedTabAt(to->count(), std::move(detached),
                                           AddTabTypes::ADD_NONE);
    if (selected && at != TabStripModel::kNoTab) {
      select = to->GetTabAtIndex(at)->GetHandle();
    }
  }
  MoveOpenActivities(holder, target);
  if (tabs::TabInterface* tab = select.Get()) {
    to->ActivateTabAt(to->GetIndexOfTab(tab));
  } else if (to->count() > static_cast<int>(old_tabs.size())) {
    to->ActivateTabAt(to->count() - 1);
  }
  {
    // 3. The target's old tabs close; their pages stay in its old Space.
    ScopedKeepPagesOnClose keep(target);
    for (const tabs::TabHandle& handle : old_tabs) {
      tabs::TabInterface* tab = handle.Get();
      const int index = tab ? to->GetIndexOfTab(tab) : TabStripModel::kNoTab;
      if (index != TabStripModel::kNoTab) {
        keep.Close(to, index, TabCloseTypes::CLOSE_NONE);
      }
    }
  }
  spaces_store->Changed();
  // 4. The other window shows a free Space (or a new one).
  EnsureWindowSpace(holder, std::string());
}

std::optional<std::pair<SkColor, SkColor>> ShownSpaceLight(Profile* profile) {
  SpaceStore* store = SpaceStore::For(profile);
  if (!store->loaded()) {
    return std::nullopt;
  }
  const spaces::Space* space =
      spaces::Find(store->store(), store->store().active);
  if (!space || space->light < 0 || space->light >= spaces::kLightCount) {
    return std::nullopt;
  }
  return kThemeGradients[space->light];
}

namespace {

// The profiles CopySpacesFromOtherProfiles reads: listed in the picker, not
// locked (IsSigninRequired: reading would bypass the lock), not ephemeral,
// not `own`.
std::vector<ProfileAttributesEntry*> OtherProfiles(Profile* own) {
  std::vector<ProfileAttributesEntry*> out;
  ProfileManager* manager =
      g_browser_process ? g_browser_process->profile_manager() : nullptr;
  if (!manager || !own) {
    return out;
  }
  const base::FilePath own_path = own->GetOriginalProfile()->GetPath();
  for (ProfileAttributesEntry* entry :
       manager->GetProfileAttributesStorage().GetAllProfilesAttributes()) {
    if (entry && entry->GetPath() != own_path && !entry->IsOmitted() &&
        !entry->IsSigninRequired() && !entry->IsEphemeral()) {
      out.push_back(entry);
    }
  }
  return out;
}

// One run of CopySpacesFromOtherProfiles. Owns itself; ends when every
// other profile's Spaces file is read (or found missing).
class SpaceCopier {
 public:
  struct Source {
    base::FilePath path;
    std::string dir;
    std::string name;
  };

  static void Start(BrowserWindowInterface* browser,
                    std::vector<Source> sources) {
    auto* copier = new SpaceCopier(browser, std::move(sources));
    copier->CheckFiles();
  }

 private:
  SpaceCopier(BrowserWindowInterface* browser, std::vector<Source> sources)
      : browser_(browser->GetWeakPtr()),
        profile_path_(browser->GetProfile()->GetOriginalProfile()->GetPath()),
        sources_(std::move(sources)) {}

  // Only files that exist: reading a missing one would make SpaceStore write
  // a starter file into that profile's folder.
  void CheckFiles() {
    std::vector<base::FilePath> files;
    for (const Source& source : sources_) {
      files.push_back(source.path.AppendASCII("Ramosus Spaces.json"));
    }
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
        base::BindOnce(
            [](std::vector<base::FilePath> files) {
              std::vector<bool> exists;
              for (const base::FilePath& file : files) {
                exists.push_back(base::PathExists(file));
              }
              return exists;
            },
            std::move(files)),
        base::BindOnce(&SpaceCopier::OnFilesChecked, base::Unretained(this)));
  }

  void OnFilesChecked(std::vector<bool> exists) {
    for (size_t i = 0; i < sources_.size(); ++i) {
      if (i < exists.size() && exists[i]) {
        pending_.push_back(sources_[i]);
      }
    }
    BrowserWindowInterface* browser = browser_.get();
    if (!browser) {
      delete this;
      return;
    }
    WhenMoriSettingsLoaded(
        browser->GetProfile(),
        base::BindOnce(&SpaceCopier::Next, base::Unretained(this)));
  }

  void Next() {
    subscription_ = {};
    BrowserWindowInterface* browser = browser_.get();
    if (!browser) {
      delete this;
      return;
    }
    if (pending_.empty()) {
      Finish(browser);
      return;
    }
    SpaceStore* source = SpaceStore::ForPath(pending_.front().path);
    if (!source->loaded()) {
      subscription_ = source->AddObserver(base::BindRepeating(
          &SpaceCopier::OnSourceChanged, base::Unretained(this)));
      return;
    }
    CopyOne(browser, pending_.front(), *source);
    pending_.erase(pending_.begin());
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&SpaceCopier::Next, base::Unretained(this)));
  }

  void OnSourceChanged() {
    if (!pending_.empty() &&
        SpaceStore::ForPath(pending_.front().path)->loaded()) {
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(&SpaceCopier::Next, base::Unretained(this)));
    }
  }

  void CopyOne(BrowserWindowInterface* browser,
               const Source& source,
               SpaceStore& source_store) {
    SpaceStore* own = SpaceStore::For(browser->GetProfile());
    if (!own->loaded()) {
      return;
    }
    std::vector<spaces::Space> from = source_store.store().spaces;
    // A Space on screen in a window of that profile: the window has its
    // newest tabs (the file has them from when it was last left).
    if (GlobalBrowserCollection* browsers =
            GlobalBrowserCollection::GetInstance()) {
      browsers->ForEach([&](BrowserWindowInterface* window) {
        Profile* profile = window->GetProfile();
        if (window->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
            profile && profile->IsRegularProfile() &&
            profile->GetOriginalProfile()->GetPath() == source.path) {
          const std::string shown = ShownSpaceIdFor(window);
          for (spaces::Space& space : from) {
            if (space.id == shown) {
              int selected = -1;
              space.tabs = Snapshot(window->GetTabStripModel(), &selected);
              space.selected = selected;
            }
          }
        }
        return true;
      });
    }
    std::set<std::string> before;
    std::vector<std::string> ids;
    for (const spaces::Space& space : from) {
      if (WasSpaceCopied(browser->GetProfile(), source.dir, space.id)) {
        before.insert(space.id);
      }
      ids.push_back(NewId());
    }
    std::vector<std::string> copied;
    added_ += spaces::CopySpacesFrom(own->store(), from, source.name, ids,
                                     before, &copied);
    for (const std::string& id : copied) {
      MarkSpaceCopied(browser->GetProfile(), source.dir, id);
    }
    if (!copied.empty()) {
      own->Changed();
    }
  }

  void Finish(BrowserWindowInterface* browser) {
    if (added_ > 0) {
      ShowToast(browser,
                added_ == 1
                    ? u"1 Space came over from your other profiles"
                    : base::NumberToString16(added_) +
                          u" Spaces came over from your other profiles");
    } else {
      ShowToast(browser, u"No new Spaces in your other profiles");
    }
    delete this;
  }

  base::WeakPtr<BrowserWindowInterface> browser_;
  base::FilePath profile_path_;
  std::vector<Source> sources_;
  std::vector<Source> pending_;
  base::CallbackListSubscription subscription_;
  size_t added_ = 0;
};

}  // namespace

bool HasOtherProfiles(BrowserWindowInterface* browser) {
  Profile* profile = browser ? browser->GetProfile() : nullptr;
  return profile && profile->IsRegularProfile() &&
         !OtherProfiles(profile).empty();
}

void CopySpacesFromOtherProfiles(BrowserWindowInterface* browser) {
  if (!HasOtherProfiles(browser)) {
    if (browser) {
      ShowToast(browser, u"This is your only profile");
    }
    return;
  }
  std::vector<SpaceCopier::Source> sources;
  for (ProfileAttributesEntry* entry : OtherProfiles(browser->GetProfile())) {
    sources.push_back({entry->GetPath(),
                       entry->GetPath().BaseName().AsUTF8Unsafe(),
                       base::UTF16ToUTF8(entry->GetName())});
  }
  SpaceCopier::Start(browser, std::move(sources));
}

bool SpacesReady(Profile* profile) {
  return SpaceStore::For(profile)->loaded();
}

base::CallbackListSubscription AddSpacesChangedCallback(
    Profile* profile,
    base::RepeatingClosure callback) {
  return SpaceStore::For(profile)->AddObserver(std::move(callback));
}

void NewSpace(BrowserWindowInterface* browser, const std::u16string& name) {
  SpaceStore* spaces_store = SpaceStore::For(browser->GetProfile());
  if (!Ready(browser, spaces_store)) {
    return;
  }
  std::optional<std::string> id =
      spaces::Create(spaces_store->store(), NewId(), base::UTF16ToUTF8(name));
  if (!id) {
    ShowToast(browser, u"That's as many Spaces as Ramosus keeps");
    return;
  }
  spaces_store->Changed();
  Show(browser, spaces_store, *id);
}

std::u16string SuggestedSpaceName(Profile* profile) {
  SpaceStore* spaces_store = SpaceStore::For(profile);
  return spaces_store->loaded()
             ? base::UTF8ToUTF16(spaces::UniqueName(spaces_store->store()))
             : u"New Space";
}

std::optional<std::string> CreateSpaceWith(BrowserWindowInterface* browser,
                                           const std::u16string& name,
                                           const std::string& icon,
                                           int light,
                                           bool use_lone_space,
                                           bool developer) {
  SpaceStore* spaces_store = SpaceStore::For(browser->GetProfile());
  if (!Ready(browser, spaces_store)) {
    return std::nullopt;
  }
  spaces::Store& store = spaces_store->store();
  std::optional<std::string> id;
  if (use_lone_space && store.spaces.size() == 1) {
    id = store.spaces.front().id;
    spaces::Rename(store, *id, base::UTF16ToUTF8(name));
  } else {
    id = spaces::Create(store, NewId(), base::UTF16ToUTF8(name));
  }
  if (!id) {
    ShowToast(browser, u"That's as many Spaces as Ramosus keeps");
    return std::nullopt;
  }
  if (spaces::Space* space = spaces::Find(store, *id)) {
    if (icon.size() <= 32) {
      space->icon = icon;
    }
    if (light >= -1 && light < spaces::kLightCount) {
      space->light = light;
    }
    space->developer = developer;
  }
  spaces_store->Changed();
  Show(browser, spaces_store, *id);
  return id;
}

void SwitchSpace(BrowserWindowInterface* browser, const std::string& id) {
  SpaceStore* spaces_store = SpaceStore::For(browser->GetProfile());
  if (Ready(browser, spaces_store)) {
    Show(browser, spaces_store, id);
  }
}

void SwitchSpaceBy(BrowserWindowInterface* browser, int delta) {
  SpaceStore* spaces_store = SpaceStore::For(browser->GetProfile());
  if (!Ready(browser, spaces_store)) {
    return;
  }
  if (std::optional<std::string> id =
          spaces::NeighbourOf(spaces_store->store(),
                              CurrentOf(browser, spaces_store->store()),
                              delta)) {
    Show(browser, spaces_store, *id);
  }
}

void PromptForName(BrowserWindowInterface* browser,
                   std::u16string title,
                   std::u16string accept_label,
                   std::u16string initial,
                   base::OnceCallback<void(std::u16string)> accepted) {
  ShowDialog(browser, std::make_unique<NameDialog>(
                          std::move(title), std::move(accept_label),
                          std::move(initial), std::move(accepted)));
}

void PromptNewSpace(BrowserWindowInterface* browser) {
  // The Create Space sheet (ramosus_space_editor.cc).
  ShowCreateSpace(browser);
}

void PromptRenameSpace(BrowserWindowInterface* browser, const std::string& id) {
  SpaceStore* spaces_store = SpaceStore::For(browser->GetProfile());
  if (!Ready(browser, spaces_store)) {
    return;
  }
  const spaces::Space* space = spaces::Find(spaces_store->store(), id);
  if (!space) {
    return;
  }
  ShowDialog(browser,
             std::make_unique<NameDialog>(
                 u"Rename Space", u"Rename", base::UTF8ToUTF16(space->name),
                 base::BindOnce(
                     [](Profile* profile, std::string id, std::u16string name) {
                       SpaceStore* store = SpaceStore::For(profile);
                       if (spaces::Rename(store->store(), id,
                                          base::UTF16ToUTF8(name))) {
                         store->Changed();
                       }
                     },
                     browser->GetProfile(), id)));
}

void PromptDeleteSpace(BrowserWindowInterface* browser, const std::string& id) {
  SpaceStore* spaces_store = SpaceStore::For(browser->GetProfile());
  if (!Ready(browser, spaces_store)) {
    return;
  }
  const spaces::Store& store = spaces_store->store();
  const spaces::Space* space = spaces::Find(store, id);
  if (!space) {
    return;
  }
  if (store.spaces.size() <= 1) {
    ShowToast(browser, u"Ramosus keeps at least one Space");
    return;
  }
  ShowDialog(
      browser,
      std::make_unique<ConfirmDialog>(
          u"Delete “" + base::UTF8ToUTF16(space->name) + u"”?",
          u"Its tabs and folders are closed. Favorites stay. You can undo "
          u"this until you quit.",
          u"Delete Space",
          base::BindOnce(
              [](base::WeakPtr<BrowserWindowInterface> weak, std::string id) {
                BrowserWindowInterface* browser = weak.get();
                if (!browser) {
                  return;
                }
                SpaceStore* spaces_store =
                    SpaceStore::For(browser->GetProfile());
                spaces::Store& store = spaces_store->store();
                if (PerWindow(browser->GetProfile()) &&
                    WindowShowing(browser->GetProfile(), id, browser)) {
                  ShowToast(browser,
                            u"That Space is open in another window. Close "
                            u"it there first.");
                  return;
                }
                const bool was_active = CurrentOf(browser, store) == id;
                const auto position =
                    std::ranges::find(store.spaces, id, &spaces::Space::id);
                const size_t index =
                    static_cast<size_t>(position - store.spaces.begin());
                std::string neighbour;
                if (was_active) {
                  // Show a neighbour first, so the Space's tabs are saved and
                  // then the Space goes with them.
                  const std::optional<std::string> next =
                      PerWindow(browser->GetProfile())
                          ? spaces::FirstUnshown(store,
                                                 ShownElsewhere(browser), id)
                          : spaces::Neighbour(store, -1);
                  if (!next) {
                    return;
                  }
                  neighbour = *next;
                  Show(browser, spaces_store, neighbour);
                }
                if (std::optional<spaces::Space> removed =
                        spaces::Remove(store, id)) {
                  spaces_store->deleted =
                      std::make_pair(std::move(*removed), index);
                  spaces_store->Changed();
                  ShowToast(browser,
                            u"Space deleted. Undo Delete Space "
                            u"in the command bar brings it back");
                }
              },
              browser->GetWeakPtr(), id)));
}

bool CanUndoDeleteSpace(Profile* profile) {
  return SpaceStore::For(profile)->deleted.has_value();
}

void UndoDeleteSpace(BrowserWindowInterface* browser) {
  SpaceStore* spaces_store = SpaceStore::For(browser->GetProfile());
  if (!Ready(browser, spaces_store) || !spaces_store->deleted) {
    return;
  }
  auto [space, index] = std::move(*spaces_store->deleted);
  spaces_store->deleted.reset();
  const std::string id = space.id;
  if (!spaces::Restore(spaces_store->store(), std::move(space), index)) {
    ShowToast(browser, u"Couldn't restore that Space");
    return;
  }
  spaces_store->Changed();
  Show(browser, spaces_store, id);
}

void OrderSpacesFirst(BrowserWindowInterface* browser,
                      const std::vector<std::string>& names) {
  SpaceStore* spaces_store = SpaceStore::For(browser->GetProfile());
  if (!spaces_store->loaded()) {
    return;
  }
  spaces::Store& store = spaces_store->store();
  // Names as AddTabsToNamedSpace matched them: the first Space so named.
  std::vector<std::string> ids;
  for (const std::string& name : names) {
    const std::string clean = spaces::CleanName(name);
    for (const spaces::Space& space : store.spaces) {
      if (space.name == clean && std::ranges::find(ids, space.id) == ids.end()) {
        ids.push_back(space.id);
        break;
      }
    }
  }
  const std::vector<spaces::Space> before = store.spaces;
  spaces::OrderFirst(store, ids);
  bool moved = false;
  for (size_t i = 0; i < before.size(); ++i) {
    moved |= before[i].id != store.spaces[i].id;
  }
  if (moved) {
    spaces_store->Changed();
  }
}

std::vector<std::string> SpaceIds(BrowserWindowInterface* browser) {
  std::vector<std::string> ids;
  SpaceStore* spaces_store = SpaceStore::For(browser->GetProfile());
  if (spaces_store->loaded()) {
    for (const spaces::Space& space : spaces_store->store().spaces) {
      ids.push_back(space.id);
    }
  }
  return ids;
}

void RemoveStarterSpaces(BrowserWindowInterface* browser,
                         const std::vector<std::string>& candidates,
                         const std::vector<std::string>& keep) {
  SpaceStore* spaces_store = SpaceStore::For(browser->GetProfile());
  if (!spaces_store->loaded()) {
    return;
  }
  spaces::Store& store = spaces_store->store();
  // Nothing worth keeping: no tab but browser pages (a new tab, a start
  // page, about:blank). Web pages and files count.
  auto is_blank = [](const std::string& url) {
    const GURL gurl(url);
    return url.empty() || !gurl.is_valid() ||
           !(gurl.SchemeIsHTTPOrHTTPS() || gurl.SchemeIsFile());
  };
  bool changed = false;
  for (const std::string& id : candidates) {
    if (store.spaces.size() <= 1) {
      break;
    }
    const spaces::Space* space = spaces::Find(store, id);
    if (!space || std::ranges::contains(keep, space->name)) {
      continue;  // Gone, or the import added to it.
    }
    if (CurrentOf(browser, store) == id) {
      // Shown here: its tabs are the window's.
      TabStripModel* model = browser->GetTabStripModel();
      bool blank = true;
      for (int i = model->IndexOfFirstNonPinnedTab(); i < model->count(); ++i) {
        blank = blank &&
                is_blank(model->GetWebContentsAt(i)->GetVisibleURL().spec());
      }
      if (!blank) {
        continue;
      }
      // Show the first Space that stays (the import puts its own first).
      std::optional<std::string> next;
      for (const spaces::Space& other : store.spaces) {
        if (other.id != id && !std::ranges::contains(candidates, other.id)) {
          next = other.id;
          break;
        }
      }
      if (!next) {
        continue;
      }
      Show(browser, spaces_store, *next);
    } else if (!std::ranges::all_of(space->tabs,
                                    [&](const spaces::SavedTab& t) {
                                      return is_blank(t.url);
                                    })) {
      continue;
    }
    if (spaces::Remove(store, id)) {
      changed = true;
    }
  }
  if (changed) {
    spaces_store->Changed();
  }
}

void PromptDeleteSpaceIn(BrowserWindowInterface* host,
                         Profile* profile,
                         const std::string& id) {
  if (!host || !profile) {
    return;
  }
  profile = profile->GetOriginalProfile();
  if (host->GetProfile()->GetOriginalProfile() == profile) {
    PromptDeleteSpace(host, id);
    return;
  }
  SpaceStore* spaces_store = SpaceStore::For(profile);
  if (!Ready(host, spaces_store)) {
    return;
  }
  const spaces::Space* space = spaces::Find(spaces_store->store(), id);
  if (!space) {
    return;
  }
  if (spaces_store->store().spaces.size() <= 1) {
    ShowToast(host, u"Each profile keeps at least one Space");
    return;
  }
  ShowDialog(
      host,
      std::make_unique<ConfirmDialog>(
          u"Delete “" + base::UTF8ToUTF16(space->name) + u"”?",
          u"Its tabs and folders are closed. Favorites stay. You can undo "
          u"this until you quit.",
          u"Delete Space",
          base::BindOnce(
              [](base::WeakPtr<BrowserWindowInterface> weak,
                 base::FilePath path, std::string id) {
                BrowserWindowInterface* host = weak.get();
                ProfileManager* manager =
                    g_browser_process ? g_browser_process->profile_manager()
                                      : nullptr;
                Profile* profile =
                    manager ? manager->GetProfileByPath(path) : nullptr;
                if (!host || !profile) {
                  return;
                }
                SpaceStore* spaces_store = SpaceStore::For(profile);
                spaces::Store& store = spaces_store->store();
                if (!spaces_store->loaded() || !spaces::Find(store, id) ||
                    store.spaces.size() <= 1) {
                  return;
                }
                // A window of that profile showing it (one a handoff hid,
                // say) moves to a neighbour first, so its tabs are saved and
                // then go with the Space.
                std::vector<BrowserWindowInterface*> showing;
                if (GlobalBrowserCollection* browsers =
                        GlobalBrowserCollection::GetInstance()) {
                  browsers->ForEach(
                      [&](BrowserWindowInterface* window) {
                        if (window->GetProfile() == profile &&
                            window->GetType() ==
                                BrowserWindowInterface::TYPE_NORMAL &&
                            CurrentOf(window, store) == id) {
                          showing.push_back(window);
                        }
                        return true;
                      });
                }
                for (BrowserWindowInterface* window : showing) {
                  const std::optional<std::string> next =
                      PerWindow(profile)
                          ? spaces::FirstUnshown(store, ShownElsewhere(window),
                                                 id)
                          : spaces::NeighbourOf(store, id, -1);
                  if (!next) {
                    return;
                  }
                  Show(window, spaces_store, *next);
                }
                const auto position =
                    std::ranges::find(store.spaces, id, &spaces::Space::id);
                const size_t index =
                    static_cast<size_t>(position - store.spaces.begin());
                if (std::optional<spaces::Space> removed =
                        spaces::Remove(store, id)) {
                  spaces_store->deleted =
                      std::make_pair(std::move(*removed), index);
                  spaces_store->Changed();
                  ShowToast(host, u"Space deleted");
                }
              },
              host->GetWeakPtr(), profile->GetPath(), id)));
}

int AddTabsToNamedSpace(BrowserWindowInterface* browser,
                        const std::string& name,
                        std::vector<spaces::SavedTab> tabs) {
  SpaceStore* spaces_store = SpaceStore::For(browser->GetProfile());
  if (!spaces_store->loaded()) {
    return -1;
  }
  spaces::Store& store = spaces_store->store();
  const std::string clean = spaces::CleanName(name);
  spaces::Space* target = nullptr;
  for (spaces::Space& space : store.spaces) {
    if (space.name == clean) {
      target = &space;
      break;
    }
  }
  if (!target) {
    std::optional<std::string> id = spaces::Create(store, NewId(), name);
    if (!id) {
      return 0;  // At the Space limit.
    }
    target = spaces::Find(store, *id);
  }
  std::set<std::string> have;
  // The window showing the Space gets the tabs live (one Space per window:
  // maybe another window).
  BrowserWindowInterface* live_window =
      PerWindow(browser->GetProfile())
          ? WindowShowing(browser->GetProfile(), target->id, nullptr)
          : (target->id == store.active ? browser : nullptr);
  const bool live = live_window != nullptr;
  if (live) {
    TabStripModel* model = live_window->GetTabStripModel();
    for (int i = 0; i < model->count(); ++i) {
      have.insert(model->GetWebContentsAt(i)->GetLastCommittedURL().spec());
      have.insert(model->GetWebContentsAt(i)->GetVisibleURL().spec());
    }
  } else {
    for (const spaces::SavedTab& tab : target->tabs) {
      have.insert(GURL(tab.url).spec());
    }
  }
  int added = 0;
  for (spaces::SavedTab& tab : tabs) {
    if (!have.insert(GURL(tab.url).spec()).second) {
      continue;
    }
    if (live) {
      RestoreSavedTab(live_window, tab);
    } else if (target->tabs.size() < spaces::kMaxTabsPerSpace) {
      target->tabs.push_back(std::move(tab));
    } else {
      continue;
    }
    ++added;
  }
  spaces_store->Changed();
  return added;
}

void ShowConfirmDialog(BrowserWindowInterface* browser,
                       const std::u16string& title,
                       const std::u16string& message,
                       const std::u16string& accept_label,
                       base::OnceClosure accepted) {
  ShowDialog(browser, std::make_unique<ConfirmDialog>(
                          title, message, accept_label, std::move(accepted)));
}

void ShowMultiSelectionDialog(
    BrowserWindowInterface* browser,
    const std::u16string& title,
    const std::u16string& message,
    const std::vector<std::u16string>& choices,
    const std::u16string& accept_label,
    base::OnceCallback<void(std::vector<size_t>)> accepted) {
  if (choices.empty()) {
    return;
  }
  ShowDialog(browser,
             std::make_unique<MultiSelectionDialog>(
                 title, message, choices, accept_label, std::move(accepted)));
}

void ShowMessageDialog(BrowserWindowInterface* browser,
                       const std::u16string& title,
                       const std::u16string& message,
                       const std::u16string& dismiss_label) {
  ShowDialog(browser, std::make_unique<ConfirmDialog>(
                          title, message, dismiss_label, base::DoNothing(),
                          /*offer_cancel=*/false));
}

std::unique_ptr<views::View> CreateSpaceSwitcher(
    BrowserWindowInterface* browser) {
  return std::make_unique<SpaceSwitcher>(browser);
}

}  // namespace mori

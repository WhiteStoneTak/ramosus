#include "chrome/browser/ui/views/ramosus/ramosus_tab_list.h"
#include "chrome/browser/ui/views/ramosus/ramosus_native_hosts.h"

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "build/build_config.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "cc/paint/path_effect.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/views/ramosus/ramosus_film.h"
#include "chrome/browser/ui/views/ramosus/ramosus_folders.h"
#include "chrome/browser/ui/views/ramosus/ramosus_glass.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_library.h"
#include "chrome/browser/ui/views/ramosus/ramosus_little.h"
#include "chrome/browser/ui/views/ramosus/ramosus_new_tab.h"
#include "chrome/browser/ui/views/ramosus/ramosus_onboarding.h"
#include "chrome/browser/ui/views/ramosus/ramosus_sidebar.h"
#include "chrome/browser/ui/views/ramosus/ramosus_search_engines.h"
#include "chrome/browser/ui/views/ramosus/ramosus_settings.h"
#include "chrome/browser/ui/views/ramosus/ramosus_space_swipe.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "chrome/browser/ui/views/ramosus/ramosus_style.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio.h"
#include "chrome/browser/ui/views/ramosus/ramosus_sync.h"
#include "chrome/browser/ui/views/ramosus/ramosus_themes.h"
#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"
#include "chrome/browser/ui/views/ramosus/ramosus_typography.h"
#include "chrome/browser/ui/views/ramosus/ramosus_page_binding.h"
#include "chrome/browser/ui/views/ramosus/ramosus_activities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_auto_rules.h"
#include "chrome/browser/ui/views/ramosus/ramosus_share.h"
#include "chrome/browser/ui/views/ramosus/ramosus_updater.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
#include "chrome/common/webui_url_constants.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/insets_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_utils.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "url/gurl.h"

namespace mori {
namespace {

// The footer's inset from the sidebar's edges.
constexpr int kBarInset = 7;

// Sidebar rows (Chromium's vertical tabs are 36px, 8px corners).
constexpr int kRowHeight = 36;
constexpr float kRowRadius = kRadiusRow;
// Where a row's icon is centred, and where its text starts.
constexpr int kRowIconCenter = 15;
constexpr int kRowTextX = 32;

constexpr base::TimeDelta kArchiveCheckInterval = base::Minutes(10);

#if BUILDFLAG(IS_MAC)
constexpr char16_t kNewTabKeys[] = u"⌘T";
#else
constexpr char16_t kNewTabKeys[] = u"Ctrl+T";
#endif

bool Dark(const views::View* view) {
  return IsDark(view);
}

// A Lucide icon centred on `center`.
void PaintIcon(gfx::Canvas* canvas,
               std::string_view name,
               const gfx::Point& center,
               int size,
               SkColor color) {
  gfx::ScopedCanvas scoped(canvas);
  canvas->Translate(
      gfx::Vector2d(center.x() - size / 2, center.y() - size / 2));
  gfx::PaintVectorIcon(canvas, LucideIcon(name), size, color);
}

// The soft fill under a hovered or pressed row or button.
void PaintHover(gfx::Canvas* canvas,
                const views::View* view,
                const gfx::RectF& bounds,
                float radius,
                bool pressed) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  const bool dark = Dark(view);
  flags.setColor(dark ? SkColorSetA(SK_ColorWHITE, pressed ? 0x1A : 0x0F)
                      : SkColorSetA(SkColorSetRGB(0x1E, 0x19, 0x3C),
                                    pressed ? 0x14 : 0x0C));
  canvas->DrawRoundRect(bounds, radius, flags);
}

// --- The Space's name -------------------------------------------------------

// A small round button that shows only while its row is hovered: the
// Space's options.
class RowMenuButton : public views::Button {
  METADATA_HEADER(RowMenuButton, views::Button)

 public:
  RowMenuButton(PressedCallback callback, std::u16string name)
      : views::Button(std::move(callback)) {
    SetTooltipText(name);
    GetViewAccessibility().SetName(std::move(name));
    SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(), 6);
    views::FocusRing::Get(this)->SetOutsetFocusRingDisabled(true);
  }

  // Shown while its row is hovered (or it has focus); otherwise it stays in
  // place, reachable by keyboard and VoiceOver, but unpainted.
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
      PaintHover(canvas, this, gfx::RectF(GetLocalBounds()), 6,
                 GetState() == STATE_PRESSED);
    }
    PaintIcon(canvas, "ellipsis", GetLocalBounds().CenterPoint(), 14,
              Foreground(this, GetState() == STATE_NORMAL ? 0xA0 : 0xE6));
  }

  void StateChanged(ButtonState) override { SchedulePaint(); }
  void OnFocus() override {
    views::Button::OnFocus();
    SchedulePaint();
  }
  void OnBlur() override {
    views::Button::OnBlur();
    SchedulePaint();
  }

 private:
  bool shown_ = false;
};

BEGIN_METADATA(RowMenuButton)
END_METADATA

// The shown Space's icon and name above its saved tabs (Arc's and Zen's
// space title). Double-click renames it; its menu renames, adds or deletes.
class MoriSpaceHeader : public views::View, public ui::SimpleMenuModel::Delegate {
  METADATA_HEADER(MoriSpaceHeader, views::View)

 public:
  explicit MoriSpaceHeader(BrowserWindowInterface* browser)
      : browser_(browser), menu_model_(this) {
    SetNotifyEnterExitOnChild(true);
    GetViewAccessibility().SetRole(ax::mojom::Role::kHeading);
    menu_button_ = AddChildView(std::make_unique<RowMenuButton>(
        base::BindRepeating(&MoriSpaceHeader::ShowMenu, base::Unretained(this),
                            ui::mojom::MenuSourceType::kMouse),
        u"Space options"));
    subscription_ = AddSpacesChangedCallback(
        browser_->GetProfile(),
        base::BindRepeating(&MoriSpaceHeader::Update, base::Unretained(this)));
    theme_subscription_ = AddThemeObserver(
        browser_, base::BindRepeating(&MoriSpaceHeader::SchedulePaint,
                                      base::Unretained(this)));
    Update();
  }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    // Nothing until the Spaces are read.
    return gfx::Size(0, name_.empty() ? 0 : 30);
  }

  void Layout(PassKey) override {
    constexpr int kButton = 22;
    menu_button_->SetBounds(width() - kButton - 5, (height() - kButton) / 2,
                            kButton, kButton);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const bool hovered = hovered_ || menu_running_;
    const SkAlpha alpha = hovered ? 0xD0 : 0x96;
    const int center_y = height() / 2;
    if (IsLucideIcon(icon_)) {
      PaintIcon(canvas, icon_, gfx::Point(kRowIconCenter, center_y), 14,
                Foreground(this, alpha));
    } else if (!icon_.empty()) {
      // An emoji chosen in Mori.
      canvas->DrawStringRectWithFlags(
          base::UTF8ToUTF16(icon_), UiFont(),
          Foreground(this, alpha),
          gfx::Rect(kRowIconCenter - 10, 0, 20, height()),
          gfx::Canvas::TEXT_ALIGN_CENTER);
    }
    const int right = menu_button_->x() - 4;
    canvas->DrawStringRectWithFlags(
        name_, UiFont(gfx::Font::Weight::SEMIBOLD).DeriveWithSizeDelta(-1),
        Foreground(this, alpha),
        gfx::Rect(kRowTextX - 4, 0, std::max(0, right - kRowTextX + 4),
                  height()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

  void OnMouseEntered(const ui::MouseEvent&) override { SetHovered(true); }
  void OnMouseExited(const ui::MouseEvent&) override { SetHovered(false); }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (event.IsRightMouseButton()) {
      ShowMenu(ui::mojom::MenuSourceType::kMouse);
      return true;
    }
    if (event.IsOnlyLeftMouseButton() && event.GetClickCount() == 2 &&
        !space_id_.empty()) {
      ShowEditSpace(browser_, space_id_, this);
      return true;
    }
    return event.IsOnlyLeftMouseButton();
  }

  // ui::SimpleMenuModel::Delegate:
  void ExecuteCommand(int command_id, int event_flags) override {
    switch (command_id) {
      case kRename:
        ShowEditSpace(browser_, space_id_, this);
        break;
      case kNewSpace:
        PromptNewSpace(browser_);
        break;
      case kDelete:
        PromptDeleteSpace(browser_, space_id_);
        break;
    }
  }

 private:
  enum { kRename = 1, kNewSpace, kDelete };

  void Update() {
    name_.clear();
    icon_.clear();
    space_id_.clear();
    for (const SpaceInfo& space : ListSpaces(browser_->GetProfile())) {
      if (space.active) {
        name_ = space.name;
        icon_ = space.icon;
        space_id_ = space.id;
      }
    }
    GetViewAccessibility().SetName(name_.empty() ? u"Space" : name_);
    PreferredSizeChanged();
    SchedulePaint();
  }

  void SetHovered(bool hovered) {
    hovered_ = hovered;
    menu_button_->SetShown(hovered_ || menu_running_);
    SchedulePaint();
  }

  void ShowMenu(ui::mojom::MenuSourceType source) {
    if (space_id_.empty()) {
      return;
    }
    menu_model_.Clear();
    menu_model_.AddItemWithIcon(kRename, u"Edit Space…",
                                ui::ImageModel::FromVectorIcon(
                                    LucideIcon("pencil"), ui::kColorMenuIcon));
    menu_model_.AddItemWithIcon(kNewSpace, u"New Space…",
                                ui::ImageModel::FromVectorIcon(
                                    LucideIcon("layers"), ui::kColorMenuIcon));
    menu_model_.AddSeparator(ui::NORMAL_SEPARATOR);
    menu_model_.AddItemWithIcon(kDelete, u"Delete Space…",
                                ui::ImageModel::FromVectorIcon(
                                    LucideIcon("trash"), ui::kColorMenuIcon));
    menu_model_.SetEnabledAt(menu_model_.GetItemCount() - 1,
                             ListSpaces(browser_->GetProfile()).size() > 1);
    menu_running_ = true;
    runner_ = std::make_unique<views::MenuRunner>(
        &menu_model_, views::MenuRunner::HAS_MNEMONICS,
        base::BindRepeating(&MoriSpaceHeader::OnMenuClosed,
                            weak_factory_.GetWeakPtr()));
    runner_->RunMenuAt(GetWidget(), nullptr, menu_button_->GetBoundsInScreen(),
                       views::MenuAnchorPosition::kTopRight, source);
  }

  void OnMenuClosed() {
    menu_running_ = false;
    SetHovered(IsMouseHovered());
  }

  raw_ptr<BrowserWindowInterface> browser_;
  raw_ptr<RowMenuButton> menu_button_ = nullptr;
  std::u16string name_;
  std::string icon_;
  std::string space_id_;
  bool hovered_ = false;
  bool menu_running_ = false;
  ui::SimpleMenuModel menu_model_;
  std::unique_ptr<views::MenuRunner> runner_;
  base::CallbackListSubscription subscription_;
  base::CallbackListSubscription theme_subscription_;
  base::WeakPtrFactory<MoriSpaceHeader> weak_factory_{this};
};

BEGIN_METADATA(MoriSpaceHeader)
END_METADATA

// --- The divider, Clear and New Tab ----------------------------------------

// "↓ Clear" at the end of the divider: Arc's archive of today's tabs.
class ClearButton : public views::Button {
  METADATA_HEADER(ClearButton, views::Button)

 public:
  explicit ClearButton(PressedCallback callback)
      : views::Button(std::move(callback)) {
    SetTooltipText(u"Close today's tabs (they stay in History)");
    GetViewAccessibility().SetName(u"Clear");
    SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(), 5);
    views::FocusRing::Get(this)->SetOutsetFocusRingDisabled(true);
  }

  static gfx::FontList Font() {
    return UiCaptionFont(gfx::Font::Weight::MEDIUM);
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(gfx::GetStringWidth(u"Clear", Font()) + 11 + 4 + 10, 20);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool lit = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    const SkColor color = Foreground(this, lit ? 0xD8 : 0x78);
    PaintIcon(canvas, "arrow-down", gfx::Point(10, height() / 2), 11, color);
    canvas->DrawStringRectWithFlags(
        u"Clear", Font(), color, gfx::Rect(18, 0, width() - 18, height()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

  void StateChanged(ButtonState) override { SchedulePaint(); }
};

BEGIN_METADATA(ClearButton)
END_METADATA

// The hairline between the Space's saved tabs and today's, with Clear.
class Divider : public views::View {
  METADATA_HEADER(Divider, views::View)

 public:
  explicit Divider(views::Button::PressedCallback clear) {
    clear_ = AddChildView(std::make_unique<ClearButton>(std::move(clear)));
  }

  void SetCanClear(bool can_clear) {
    if (clear_->GetVisible() != can_clear) {
      clear_->SetVisible(can_clear);
      InvalidateLayout();
      SchedulePaint();
    }
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0, 22);
  }

  void Layout(PassKey) override {
    const gfx::Size size = clear_->GetPreferredSize();
    clear_->SetBounds(width() - size.width() - 2, (height() - size.height()) / 2,
                      size.width(), size.height());
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const int end = clear_->GetVisible() ? clear_->x() - 4 : width() - 10;
    cc::PaintFlags flags;
    flags.setColor(Dark(this) ? SkColorSetA(SK_ColorWHITE, 0x17)
                              : SkColorSetA(SkColorSetRGB(0x1E, 0x19, 0x3C),
                                            0x17));
    canvas->DrawRect(gfx::RectF(10, height() / 2.f, std::max(0, end - 10),
                                1.f / canvas->image_scale()),
                     flags);
  }

 private:
  raw_ptr<ClearButton> clear_ = nullptr;
};

BEGIN_METADATA(Divider)
END_METADATA

// "+ New Tab": opens the command bar, as Cmd+T does.
class NewTabRow : public views::Button {
  METADATA_HEADER(NewTabRow, views::Button)

 public:
  explicit NewTabRow(PressedCallback callback)
      : views::Button(std::move(callback)) {
    SetTooltipText(std::u16string(u"New Tab (") + kNewTabKeys + u")");
    GetViewAccessibility().SetName(u"New Tab");
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(),
                                                  kRowRadius);
    // Keep the ring inside the row so the narrow tab-strip clip cannot cut it.
    views::FocusRing::Get(this)->SetOutsetFocusRingDisabled(true);
    views::FocusRing::Get(this)->SetHaloInset(2);
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0, kRowHeight);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool lit = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (lit) {
      PaintHover(canvas, this, gfx::RectF(GetLocalBounds()), kRowRadius,
                 GetState() == STATE_PRESSED);
    }
    const SkColor color = Foreground(this, lit ? 0xE0 : 0x8C);
    PaintIcon(canvas, "plus", gfx::Point(kRowIconCenter + 1, height() / 2), 15,
              color);
    const gfx::FontList font = UiFont();
    canvas->DrawStringRectWithFlags(
        u"New Tab", font, color,
        gfx::Rect(kRowTextX, 0, std::max(0, width() - kRowTextX - 40),
                  height()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
    if (lit) {
      const gfx::FontList keys = UiCaptionFont(gfx::Font::Weight::MEDIUM);
      canvas->DrawStringRectWithFlags(
          kNewTabKeys, keys, Foreground(this, 0x70),
          gfx::Rect(0, 0, width() - 10, height()),
          gfx::Canvas::TEXT_ALIGN_RIGHT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    }
  }

  void StateChanged(ButtonState) override { SchedulePaint(); }
};

BEGIN_METADATA(NewTabRow)
END_METADATA

int ClearableTabs(BrowserWindowInterface* browser, TabStripModel* model) {
  int count = 0;
  for (int i = model->IndexOfFirstNonPinnedTab(); i < model->count(); ++i) {
    if (!GetTabFolder(model->GetTabAtIndex(i)) &&
        !ActivitySlotOf(browser, model->GetTabAtIndex(i))) {
      ++count;
    }
  }
  return count;
}

// The divider below the Space's saved tabs, and New Tab.
class MoriTabListHeader : public views::View, public TabStripModelObserver {
  METADATA_HEADER(MoriTabListHeader, views::View)

 public:
  explicit MoriTabListHeader(BrowserWindowInterface* browser)
      : browser_(browser), model_(browser->GetTabStripModel()) {
    SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 2));
    divider_ = AddChildView(std::make_unique<Divider>(base::BindRepeating(
        &MoriTabListHeader::Clear, base::Unretained(this))));
    AddChildView(std::make_unique<NewTabRow>(base::BindRepeating(
        [](BrowserWindowInterface* browser) {
          // Opens the command bar (see the IDC_NEW_TAB hook).
          chrome::ExecuteCommand(browser, IDC_NEW_TAB);
        },
        browser)));
    model_->AddObserver(this);
    folders_subscription_ = AddFoldersChangedCallback(base::BindRepeating(
        &MoriTabListHeader::Update, base::Unretained(this)));
    Update();
  }

  ~MoriTabListHeader() override {
    if (model_) {
      model_->RemoveObserver(this);
    }
  }

  // TabStripModelObserver:
  void OnTabStripModelDestroyed(TabStripModel* model) override {
    model_ = nullptr;
  }
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override {
    if (change.type() != TabStripModelChange::kSelectionOnly) {
      Update();
    }
  }
  void OnTabPinnedStateChanged(tabs::TabInterface* tab, int index) override {
    Update();
  }

 private:
  void Update() {
    if (!model_) {
      return;
    }
    // Clearing a lone new tab would only replace it.
    int clearable = 0;
    bool only_new_tabs = true;
    for (int i = model_->IndexOfFirstNonPinnedTab(); i < model_->count();
         ++i) {
      if (GetTabFolder(model_->GetTabAtIndex(i)) ||
          ActivitySlotOf(browser_, model_->GetTabAtIndex(i))) {
        continue;
      }
      ++clearable;
      content::WebContents* contents = model_->GetWebContentsAt(i);
      only_new_tabs &= contents && contents->GetVisibleURL() ==
                                       GURL(chrome::kChromeUINewTabURL);
    }
    divider_->SetCanClear(clearable > 0 && !only_new_tabs);
  }

  void Clear() {
    if (!model_) {
      return;
    }
    const int count = ClearableTabs(browser_, model_);
    const std::optional<tabs::TabHandle> blank = ArchiveUnpinnedTabs(browser_);
    if (count > 0) {
      // They are in the Library's Archive; Undo brings them straight back
      // and takes away the blank tab left in their place, if it is unused.
      ShowToastWithAction(
          browser_,
          count == 1 ? std::u16string(u"Cleared 1 tab")
                     : u"Cleared " + base::NumberToString16(count) + u" tabs",
          "archive", u"Undo",
          base::BindOnce(
              [](base::WeakPtr<BrowserWindowInterface> browser, int count,
                 std::optional<tabs::TabHandle> blank) {
                for (int i = 0; browser && i < count; ++i) {
                  chrome::ExecuteCommand(browser.get(), IDC_RESTORE_TAB);
                }
                tabs::TabInterface* tab = blank ? blank->Get() : nullptr;
                if (!browser || !tab || !tab->GetContents()) {
                  return;
                }
                content::WebContents* contents = tab->GetContents();
                TabStripModel* model = browser->GetTabStripModel();
                const int index = model->GetIndexOfTab(tab);
                if (index != TabStripModel::kNoTab && model->count() > 1 &&
                    contents->GetController().GetEntryCount() <= 1 &&
                    IsNewTabPage(contents->GetVisibleURL())) {
                  model->CloseWebContentsAt(index, TabCloseTypes::CLOSE_NONE);
                }
              },
              browser_->GetWeakPtr(), count, blank));
    }
  }

  raw_ptr<BrowserWindowInterface> browser_;
  raw_ptr<TabStripModel> model_ = nullptr;
  raw_ptr<Divider> divider_ = nullptr;
  base::CallbackListSubscription folders_subscription_;
};

BEGIN_METADATA(MoriTabListHeader)
END_METADATA

// --- Favorites, before there are any ------------------------------------------

// An empty well where favorites go: a dashed outline in the glass and a
// word on what dropping a tab there does.
class EmptyFavoritesHint : public views::View {
  METADATA_HEADER(EmptyFavoritesHint, views::View)

 public:
  EmptyFavoritesHint() {
    GetViewAccessibility().SetRole(ax::mojom::Role::kNote);
    GetViewAccessibility().SetName(kText);
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0, 36);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const bool dark = Dark(this);
    // The favorites' container runs to the sidebar's edge; the well ends
    // where the rows do.
    const int span = std::max(0, width() - kEndInset);
    gfx::RectF well(0, 0, span, height());
    well.Inset(gfx::InsetsF::VH(2, 1));
    cc::PaintFlags outline;
    outline.setAntiAlias(true);
    outline.setStyle(cc::PaintFlags::kStroke_Style);
    outline.setStrokeWidth(1);
    outline.setColor(dark ? SkColorSetA(SK_ColorWHITE, 0x24)
                          : SkColorSetA(SkColorSetRGB(0x1E, 0x19, 0x3C), 0x24));
    constexpr float kDash[] = {4, 3};
    outline.setPathEffect(cc::PathEffect::MakeDash(kDash, 2, 0));
    well.Inset(0.5f);
    canvas->DrawRoundRect(well, kRadiusRow + 2, outline);
    const gfx::FontList font = UiCaptionFont(gfx::Font::Weight::MEDIUM);
    const int text_width = gfx::GetStringWidth(kText, font);
    constexpr int kIcon = 12;
    constexpr int kGap = 6;
    const int start = (span - kIcon - kGap - text_width) / 2;
    const SkColor color = Foreground(this, 0x70);
    PaintIcon(canvas, "star", gfx::Point(start + kIcon / 2, height() / 2),
              kIcon, color);
    canvas->DrawStringRectWithFlags(
        kText, font, color,
        gfx::Rect(start + kIcon + kGap, 0, text_width + 2, height()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  static constexpr char16_t kText[] = u"Drag tabs here to favorite";
  // The sidebar's row inset (kVerticalTabStripHorizontalPadding).
  static constexpr int kEndInset = 7;
};

BEGIN_METADATA(EmptyFavoritesHint)
END_METADATA

// --- The footer --------------------------------------------------------------

class SidebarBar;

// Each window's footer, for ToggleSidebarLibrary.
std::map<BrowserWindowInterface*, SidebarBar*>& Bars() {
  static base::NoDestructor<std::map<BrowserWindowInterface*, SidebarBar*>>
      bars;
  return *bars;
}

class SidebarBar : public views::View, public ui::SimpleMenuModel::Delegate {
  METADATA_HEADER(SidebarBar, views::View)

 public:
  explicit SidebarBar(BrowserWindowInterface* browser)
      : browser_(browser), new_menu_model_(this) {
    Bars()[browser] = this;
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal,
        gfx::Insets::TLBR(4, kBarInset, 6, kBarInset), 0));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    // The library (history and bookmarks) at the start, like Arc's. Toolbar
    // buttons, so they match the toolbar's in size, colour and hover.
    auto library = std::make_unique<ToolbarButton>(base::BindRepeating(
        [](BrowserWindowInterface* browser) {
          chrome::ExecuteCommand(browser, IDC_SHOW_HISTORY);
        },
        browser_.get()));
    library->SetVectorIcon(LucideIcon("library-big"));
#if BUILDFLAG(IS_MAC)
    library->SetTooltipText(u"Library (⌘Y)");
#else
    library->SetTooltipText(u"Library (Ctrl+Y)");
#endif
    library->GetViewAccessibility().SetName(u"Library");
    AddChildView(std::move(library));
    // The Spaces, centred between the two buttons.
    layout->SetFlexForView(AddChildView(std::make_unique<views::View>()), 1);
    AddChildView(CreateSpaceSwitcher(browser_));
    layout->SetFlexForView(AddChildView(std::make_unique<views::View>()), 1);
    // New: a tab, a folder or a Space (Arc's "+").
    auto add = std::make_unique<ToolbarButton>(base::BindRepeating(
        &SidebarBar::ShowNewMenu, base::Unretained(this)));
    add->SetVectorIcon(LucideIcon("plus"));
    add->SetTooltipText(u"New…");
    add->GetViewAccessibility().SetName(u"New…");
    add_ = AddChildView(std::move(add));

    archive_timer_.Start(FROM_HERE, kArchiveCheckInterval, this,
                         &SidebarBar::ArchiveIdleTabs);
    if (auto* state = tabs::VerticalTabStripStateController::From(browser_)) {
      collapse_subscription_ =
          state->RegisterOnCollapseChanged(base::BindRepeating(
              &SidebarBar::OnCollapseChanged, base::Unretained(this)));
      // Chromium's icon-only collapsed sidebar isn't Ramosus's; a profile or
      // session that saved it opens expanded.
      if (state->IsCollapsed()) {
        state->RequestCollapse(false);
      }
    }
    // A new theme washes over the chrome, and so does moving to a Space with
    // its own light (the film cross-fades to the new palette).
    theme_subscription_ = AddThemeObserver(
        browser_, base::BindRepeating(&RepaintThemeWash, browser_.get()));
    spaces_subscription_ = AddSpacesChangedCallback(
        browser_->GetProfile(),
        base::BindRepeating(&RepaintThemeWash, browser_.get()));
    UpdateVisibility();
  }

  ~SidebarBar() override {
    auto it = Bars().find(browser_);
    if (it != Bars().end() && it->second == this) {
      Bars().erase(it);
    }
  }

  // The Library slides over the tabs, from the sidebar's top to this bar.
  void ToggleLibrary() {
    if (!parent()) {
      return;
    }
    if (!library_) {
      library_ = parent()->AddChildView(CreateLibraryPanel(
          browser_, base::BindRepeating(&SidebarBar::CloseLibrary,
                                        weak_factory_.GetWeakPtr())));
      library_->SetProperty(views::kViewIgnoredByLayoutKey, true);
    }
    if (library_open_) {
      CloseLibrary();
      return;
    }
    library_open_ = true;
    PlaceLibrary();
    OpenLibraryPanel(library_);
  }

  void CloseLibrary() {
    if (!library_ || !library_open_) {
      return;
    }
    library_open_ = false;
    CloseLibraryPanel(library_);
    if (content::WebContents* contents =
            browser_->GetTabStripModel()->GetActiveWebContents()) {
      contents->Focus();
    }
  }

  void OnBoundsChanged(const gfx::Rect& previous_bounds) override {
    PlaceLibrary();
  }

  void AddedToWidget() override {
    views::View::AddedToWidget();
    // Mori's new tab page, in this window (once the window is set up:
    // the sidebar joins it while the BrowserView is still being built).
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<BrowserWindowInterface> browser) {
                         if (browser) {
                           WatchNewTabPages(browser.get());
                           // Ramosus Studio's toolbar on dev-target tabs (if
                           // the feature is on); needs the BrowserView.
                           studio::AttachStudioWindow(browser.get());
#if !BUILDFLAG(IS_MAC)
                           // macOS gates BrowserView::Show/ShowInactive before
                           // the first browser frame. Other hosts retain the
                           // deferred integration: AddedToWidget runs while
                           // BrowserView is still being built.
                           MaybeShowOnboarding(browser.get());
#endif
                         }
                       },
                       browser_->GetWeakPtr()));
  }

  // ui::SimpleMenuModel::Delegate:
  void ExecuteCommand(int command_id, int event_flags) override {
    switch (command_id) {
      case kNewTab:
        chrome::ExecuteCommand(browser_, IDC_NEW_TAB);
        break;
      case kNewFolder:
        NewFolder(browser_);
        break;
      case kNewSpace:
        PromptNewSpace(browser_);
        break;
      case kNewActivity:
        PromptNewActivity(browser_);
        break;
      case kOpenScene:
        OpenSceneFile(browser_);
        break;
      default:
        if (command_id >= kRecipeBase) {
          const size_t index = static_cast<size_t>((command_id - kRecipeBase) / 4);
          const int action = (command_id - kRecipeBase) % 4;
          if (index >= recipes_.size()) {
            break;
          }
          const std::string& id = recipes_[index];
          if (action == 0) {
            NewActivityFromRecipe(browser_, id);
          } else if (action == 1) {
            ExportRecipe(browser_, id);
          } else if (action == 2) {
            PromptRenameRecipe(browser_, id);
          } else {
            RemoveRecipeWithUndo(browser_, id);
          }
        }
        break;
    }
  }

 private:
  enum {
    kNewTab = 1,
    kNewFolder,
    kNewSpace,
    kNewActivity,
    kOpenScene,
    kRecipeBase = 100,
  };

  void PlaceLibrary() {
    if (library_ && parent()) {
      library_->SetBounds(0, 0, parent()->width(), std::max(0, y()));
    }
  }

  void ShowNewMenu() {
    new_menu_model_.Clear();
    new_menu_model_.AddItemWithIcon(
        kNewTab, u"New Tab",
        ui::ImageModel::FromVectorIcon(LucideIcon("square-pen"),
                                       ui::kColorMenuIcon));
    new_menu_model_.AddItemWithIcon(
        kNewFolder, u"New Folder",
        ui::ImageModel::FromVectorIcon(LucideIcon("folder-plus"),
                                       ui::kColorMenuIcon));
    // Activities (NEXT_GEN_SPEC 6.1), while the workspace is on.
    if (WorkspaceService::IsEnabledFor(browser_->GetProfile())) {
      new_menu_model_.AddItemWithIcon(
          kNewActivity, u"New Activity…",
          ui::ImageModel::FromVectorIcon(LucideIcon("briefcase"),
                                         ui::kColorMenuIcon));
      // Recipes and shared Scenes (10.2, 10.3).
      recipes_.clear();
      recipe_menu_.reset();
      const auto recipes = RecipeNames(browser_);
      if (!recipes.empty()) {
        recipe_menu_ = std::make_unique<ui::SimpleMenuModel>(this);
        recipe_item_menus_.clear();
        for (size_t i = 0; i < recipes.size() && i < 30; ++i) {
          recipes_.push_back(recipes[i].first);
          // Each Recipe: start from it, export, rename, remove.
          auto item = std::make_unique<ui::SimpleMenuModel>(this);
          const int base_id = kRecipeBase + static_cast<int>(i) * 4;
          item->AddItem(base_id, u"New Activity");
          item->AddItem(base_id + 1, u"Export…");
          item->AddItem(base_id + 2, u"Rename…");
          item->AddItem(base_id + 3, u"Remove");
          recipe_menu_->AddSubMenu(0, recipes[i].second, item.get());
          recipe_item_menus_.push_back(std::move(item));
        }
        new_menu_model_.AddSubMenuWithIcon(
            0, u"From Recipe", recipe_menu_.get(),
            ui::ImageModel::FromVectorIcon(LucideIcon("bookmark"),
                                           ui::kColorMenuIcon));
      }
      new_menu_model_.AddItemWithIcon(
          kOpenScene, u"Open Scene File…",
          ui::ImageModel::FromVectorIcon(LucideIcon("layers"),
                                         ui::kColorMenuIcon));
    }
    new_menu_model_.AddItemWithIcon(
        kNewSpace, u"New Space…",
        ui::ImageModel::FromVectorIcon(LucideIcon("layers"),
                                       ui::kColorMenuIcon));
    new_menu_runner_ = std::make_unique<views::MenuRunner>(
        &new_menu_model_, views::MenuRunner::HAS_MNEMONICS);
    new_menu_runner_->RunMenuAt(GetWidget(), nullptr,
                                add_->GetBoundsInScreen(),
                                views::MenuAnchorPosition::kBubbleTopRight,
                                ui::mojom::MenuSourceType::kMouse);
  }

  // Collapsing (Chromium's button or shortcut) hides the sidebar the Arc
  // way instead, as Cmd+S does.
  void OnCollapseChanged(tabs::VerticalTabStripCollapseState state) {
    auto* controller = tabs::VerticalTabStripStateController::From(browser_);
    if (controller && controller->IsCollapsed()) {
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(
              [](base::WeakPtr<BrowserWindowInterface> browser) {
                auto* controller =
                    browser ? tabs::VerticalTabStripStateController::From(
                                  browser.get())
                            : nullptr;
                if (!controller || !controller->IsCollapsed()) {
                  return;
                }
                controller->RequestCollapse(false);
                if (!IsSidebarHiddenIn(browser.get())) {
                  ToggleSidebarHidden(browser.get());
                }
              },
              browser_->GetWeakPtr()));
    }
    UpdateVisibility();
  }

  void UpdateVisibility() {
    auto* state = tabs::VerticalTabStripStateController::From(browser_);
    SetVisible(!state || !state->IsCollapsed());
  }

  // Arc's auto-archive (Mori's default of 24 hours): tabs nobody looked
  // at for a day close. Favorites, folder tabs, sound and the active tab stay;
  // closed tabs stay in History and Reopen Closed Tab.
  void ArchiveIdleTabs() {
    TabStripModel* model = browser_->GetTabStripModel();
    const int hours = ArchiveAfterHours(browser_->GetProfile());
    if (hours <= 0) {
      return;
    }
    const base::Time cutoff = base::Time::Now() - base::Hours(hours);
    std::vector<tabs::TabHandle> idle;
    for (int i = 0; i < model->count(); ++i) {
      tabs::TabInterface* tab = model->GetTabAtIndex(i);
      content::WebContents* contents = tab->GetContents();
      if (i == model->active_index() || tab->IsPinned() || GetTabFolder(tab) ||
          ActivitySlotOf(browser_, tab) ||
          tab->IsSplit() || !contents || contents->IsCurrentlyAudible() ||
          !contents->GetLastCommittedURL().SchemeIsHTTPOrHTTPS() ||
          contents->GetLastActiveTime() > cutoff) {
        continue;
      }
      idle.push_back(tab->GetHandle());
    }
    // AU-05 (NEXT_GEN_SPEC 6.8): tabs opened in the background and never
    // looked at were meant for later. When the notice slot is taken they
    // wait for the next round instead of going to the Archive.
    if (AutoRuleOn(browser_->GetProfile(),
                   workspace::autorules::Rule::kLater)) {
      std::vector<tabs::TabInterface*> unread;
      std::erase_if(idle, [&](const tabs::TabHandle& handle) {
        tabs::TabInterface* tab = handle.Get();
        if (!tab || !NeverShownThisRun(tab->GetContents())) {
          return false;
        }
        unread.push_back(tab);
        return true;
      });
      if (!unread.empty() && TakeNoticeSlot(browser_)) {
        const size_t count = unread.size();
        SaveTabsForLater(
            browser_, unread,
            count == 1 ? std::u16string(u"Saved an unread tab for later")
                       : u"Saved " + base::NumberToString16(count) +
                             u" unread tabs for later");
      }
    }
    for (const tabs::TabHandle& handle : idle) {
      tabs::TabInterface* tab = handle.Get();
      const int index = tab ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
      if (index != TabStripModel::kNoTab) {
        // Recorded, so the Library's Archive lists it and it can come back.
        model->CloseWebContentsAt(index,
                                  TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
      }
    }
  }

  raw_ptr<BrowserWindowInterface> browser_;
  raw_ptr<views::View> add_ = nullptr;
  raw_ptr<views::View> library_ = nullptr;
  bool library_open_ = false;
  ui::SimpleMenuModel new_menu_model_;
  std::unique_ptr<ui::SimpleMenuModel> recipe_menu_;
  std::vector<std::unique_ptr<ui::SimpleMenuModel>> recipe_item_menus_;
  std::vector<std::string> recipes_;
  std::unique_ptr<views::MenuRunner> new_menu_runner_;
  base::RepeatingTimer archive_timer_;
  base::CallbackListSubscription theme_subscription_;
  base::CallbackListSubscription spaces_subscription_;
  base::CallbackListSubscription collapse_subscription_;
  base::WeakPtrFactory<SidebarBar> weak_factory_{this};
};

BEGIN_METADATA(SidebarBar)
END_METADATA

}  // namespace

int IndexForNewTab(BrowserWindowInterface* browser) {
  // Today starts after the folders and the window's Activities.
  return IndexAfterActivities(browser);
}

std::optional<tabs::TabHandle> ArchiveUnpinnedTabs(
    BrowserWindowInterface* browser) {
  TabStripModel* model = browser->GetTabStripModel();
  std::vector<tabs::TabHandle> old_tabs;
  for (int i = model->IndexOfFirstNonPinnedTab(); i < model->count(); ++i) {
    // Today only: folders and Activities keep their tabs (NEXT_GEN_SPEC 5.4).
    if (!GetTabFolder(model->GetTabAtIndex(i)) &&
        !ActivitySlotOf(browser, model->GetTabAtIndex(i))) {
      old_tabs.push_back(model->GetTabAtIndex(i)->GetHandle());
    }
  }
  if (old_tabs.empty()) {
    return std::nullopt;
  }
  // A new tab stays on screen, as in Arc.
  NavigateParams params(browser, GURL(chrome::kChromeUINewTabURL),
                        ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  // In Today, never inside a folder or an Activity.
  params.tabstrip_index = IndexForNewTab(browser);
  Navigate(&params);
  std::optional<tabs::TabHandle> blank;
  if (content::WebContents* contents =
          params.navigated_or_inserted_contents.get()) {
    if (tabs::TabInterface* tab =
            tabs::TabInterface::MaybeGetFromContents(contents)) {
      blank = tab->GetHandle();
    }
  }
  for (const tabs::TabHandle& handle : old_tabs) {
    tabs::TabInterface* tab = handle.Get();
    const int index = tab ? model->GetIndexOfTab(tab) : TabStripModel::kNoTab;
    if (index != TabStripModel::kNoTab) {
      // Recorded, so the Archive lists them and Undo can restore them.
      model->CloseWebContentsAt(
          index, TabCloseTypes::CLOSE_USER_GESTURE |
                     TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
    }
  }
  return blank;
}

std::unique_ptr<views::View> CreateTabListHeader(
    BrowserWindowInterface* browser) {
  return std::make_unique<MoriTabListHeader>(browser);
}

std::unique_ptr<views::View> CreateSpaceHeader(
    BrowserWindowInterface* browser) {
  return std::make_unique<MoriSpaceHeader>(browser);
}

void ToggleSidebarLibrary(BrowserWindowInterface* browser) {
  auto it = Bars().find(browser);
  if (it == Bars().end()) {
    return;
  }
  if (IsSidebarHiddenIn(browser)) {
    ToggleSidebarHidden(browser);
  }
  it->second->ToggleLibrary();
}

std::unique_ptr<views::View> CreateEmptyFavoritesHint() {
  return std::make_unique<EmptyFavoritesHint>();
}

std::unique_ptr<views::View> CreateSidebarBar(BrowserWindowInterface* browser) {
  // Every normal window builds this bar, so a profile's first window starts
  // its sync (if set up).
  StartSync(browser->GetProfile());
  // The next-gen workspace follows this window's tabs (if it is on).
  AttachWorkspaceWindow(browser);
  // In-app updates (once per launch; off unless the app names a feed).
  StartUpdater();
  // Hosts other apps install only for Chrome (iCloud Passwords; once).
  EnsureNativeMessagingHosts();
  // Tests only: --ramosus-open-settings=<category>.
  MaybeOpenSettingsFromCommandLine(browser);
  // Ramosus's search engines; Google the default on a new profile.
  SetUpSearchEngines(browser->GetProfile());
  auto bar = std::make_unique<SidebarBar>(browser);
  // Arc's two-finger swipe across the sidebar switches Spaces.
  AttachSpaceSwipe(bar.get(), browser);
  return bar;
}

}  // namespace mori

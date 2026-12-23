#include "chrome/browser/ui/views/ramosus/ramosus_settings.h"
#include "chrome/browser/ui/views/ramosus/ramosus_app_icon.h"
#include "chrome/browser/ui/views/ramosus/ramosus_command_bar.h"
#include "chrome/browser/ui/views/ramosus/ramosus_search_engines.h"
#include "chrome/browser/ui/views/ramosus/ramosus_typography.h"

#include "build/build_config.h"
#include "base/callback_list.h"
#include <algorithm>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/case_conversion.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "base/command_line.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_filter.h"
#include "cc/paint/paint_shader.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/shell_integration.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/profiles/profile_picker.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_updater.h"
#include "chrome/browser/ui/views/ramosus/ramosus_window_events.h"
#include "chrome/browser/ui/views/ramosus/ramosus_auto_rules.h"
#include "chrome/browser/ui/views/ramosus/ramosus_boosts.h"
#include "chrome/browser/ui/views/ramosus/ramosus_glass.h"
#include "chrome/browser/ui/views/ramosus/ramosus_film.h"
#include "chrome/browser/ui/views/ramosus/ramosus_corners.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identity_links.h"
#include "chrome/browser/ui/views/ramosus/ramosus_import.h"
#include "chrome/browser/ui/views/ramosus/ramosus_layout.h"
#include "chrome/browser/ui/views/ramosus/ramosus_little.h"
#include "chrome/browser/ui/views/ramosus/ramosus_picture_in_picture.h"
#include "chrome/browser/ui/views/ramosus/ramosus_overlay.h"
#include "chrome/browser/ui/views/ramosus/ramosus_sync.h"
#include "chrome/browser/ui/views/ramosus/ramosus_tab_list.h"
#include "base/i18n/case_conversion.h"
#include "base/scoped_observation.h"
#include "chrome/browser/extensions/extension_tab_util.h"
#include "extensions/browser/disable_reason.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_registry_observer.h"
#include "extensions/browser/extension_system.h"
#include "extensions/browser/image_loader.h"
#include "extensions/browser/management_policy.h"
#include "extensions/browser/ui_util.h"
#include "extensions/browser/uninstall_reason.h"
#include "extensions/common/extension.h"
#include "extensions/common/manifest_handlers/description_info.h"
#include "extensions/common/manifest_handlers/options_page_info.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/image/image.h"
#include "ui/views/controls/image_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_shields.h"
#include "chrome/browser/ui/views/ramosus/ramosus_shields_engine.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "chrome/browser/ui/views/ramosus/ramosus_trails.h"
#include "chrome/browser/ui/views/ramosus/ramosus_trails_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_themes.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "chrome/browser/ui/views/ramosus/ramosus_style.h"
#include "chrome/common/pref_names.h"
#include "components/component_updater/pref_names.h"
#include "components/content_settings/core/browser/cookie_settings.h"
#include "components/content_settings/core/common/pref_names.h"
#include "components/password_manager/core/common/password_manager_pref_names.h"
#include "components/performance_manager/public/user_tuning/prefs.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_data.h"
#include "components/search_engines/template_url_service.h"
#include "components/version_info/version_info.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkPoint.h"
#include "ui/base/class_property.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/l10n/time_format.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_provider.h"
#include "ui/events/event.h"
#include "ui/events/event_observer.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/event_monitor.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace mori {
namespace {

// Mori's sizes (settings.rs).
// Ramosus (Arc's model): a compact panel over the dimmed page, the
// categories as icon tabs across its top.
constexpr int kPanelMaxWidth = 600;
constexpr int kPanelMaxHeight = 680;
constexpr int kPanelMargin = 28;
constexpr int kTitleHeight = 34;
constexpr int kTabsHeight = 58;
constexpr int kHeaderHeight = kTitleHeight + kTabsHeight;
constexpr int kTabWidth = 56;
constexpr float kPanelRadius = 14;
constexpr int kContentMaxWidth = 540;
constexpr int kLabelWidth = 150;

// Spacing by meaning (4/8/12/16/24/32): the closer two things belong, the
// nearer they sit, and the gap between groups is clearly larger than any gap
// inside one.
constexpr int kSpaceTitleToCard = 8;    // A section's title belongs to it.
constexpr int kSpaceCardInset = 16;     // Card edge to its text.
constexpr int kSpaceLabelToControl = 16;
constexpr int kSpaceRowMinHeight = 44;  // Click target (Apple HIG).
constexpr int kSpaceRowInset = 6;
constexpr int kSpaceBetweenSections = 24;
constexpr int kSpaceColumnTop = 24;
constexpr int kSpaceColumnBottom = 32;
constexpr int kSpaceColumnSide = 24;
// A hint or a row of buttons explains the row above: no hairline between
// them, and it hugs that row rather than the next.
constexpr int kAttachedToRowAbove = 7101;
constexpr int kMaxSegments = 4;

enum class Category {
  kGeneral,
  kAppearance,
  kTabs,
  kProfiles,
  kSync,
  kSites,
  kPrivacy,
  kPasswords,
  kExtensions,
  kImport,
  kAbout,
};

struct CategoryInfo {
  Category category;
  const char16_t* label;
  const char* icon;
  // The name under its icon in the tab row, when shorter than `label`.
  const char16_t* tab = nullptr;
};

constexpr CategoryInfo kCategories[] = {
    {Category::kGeneral, u"General", "settings"},
    {Category::kAppearance, u"Appearance", "palette"},
    {Category::kTabs, u"Tabs", "app-window"},
    {Category::kProfiles, u"Profiles", "users"},
    {Category::kSync, u"Sync", "rotate-cw"},
    {Category::kSites, u"Sites", "globe"},
    {Category::kPrivacy, u"Privacy", "shield"},
    {Category::kPasswords, u"Passwords", "key-round"},
    {Category::kExtensions, u"Extensions", "puzzle"},
    {Category::kImport, u"Import", "import"},
    {Category::kAbout, u"About Ramosus", "info", u"About"},
};

// Mori's ARCHIVE_OPTIONS (hours).
constexpr std::pair<int, const char16_t*> kArchiveOptions[] = {
    {0, u"Never"},  {12, u"12 hr"},   {24, u"1 day"},
    {72, u"3 days"}, {168, u"1 week"}, {720, u"30 days"},
};

// A label whose colour follows the theme: foreground or muted.
class ThemedLabel : public views::Label {
  METADATA_HEADER(ThemedLabel, views::Label)

 public:
  ThemedLabel(const std::u16string& text,
              bool muted,
              gfx::Font::Weight weight = gfx::Font::Weight::NORMAL)
      : views::Label(text), muted_(muted) {
    SetFontList(UiFont(weight));
    SetHorizontalAlignment(gfx::ALIGN_LEFT);
    SetAutoColorReadabilityEnabled(false);
  }
  void OnThemeChanged() override {
    views::Label::OnThemeChanged();
    SetEnabledColor(muted_ ? Muted(this) : Foreground(this, 0xD9));
  }

 private:
  bool muted_;
};

BEGIN_METADATA(ThemedLabel)
END_METADATA

// A clickable surface painted by `paint` (choices, toggles, buttons).
class PaintedButton : public views::Button {
  METADATA_HEADER(PaintedButton, views::Button)

 public:
  using Painter =
      base::RepeatingCallback<void(views::Button*, gfx::Canvas*, bool hovered)>;

  PaintedButton(PressedCallback callback,
                gfx::Size size,
                Painter painter,
                const std::u16string& name)
      : views::Button(std::move(callback)), painter_(std::move(painter)) {
    SetPreferredSize(size);
    GetViewAccessibility().SetName(name);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    painter_.Run(this, canvas,
                 GetState() == STATE_HOVERED || GetState() == STATE_PRESSED);
  }
  void StateChanged(ButtonState old_state) override { SchedulePaint(); }

 private:
  Painter painter_;
};

BEGIN_METADATA(PaintedButton)
END_METADATA

int TextWidth(const std::u16string& text) {
  return gfx::GetStringWidth(text, UiFont());
}

// Lays its children out in rows, wrapping (the choice pills).
class FlowView : public views::View {
  METADATA_HEADER(FlowView, views::View)

 public:
  explicit FlowView(int gap) : gap_(gap) {}

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    const int width = available_size.width().is_bounded()
                          ? available_size.width().value()
                          : 100000;
    const gfx::Insets insets = GetInsets();
    return gfx::Size(std::min(width, NaturalWidth() + insets.width()),
                     Arrange(width - insets.width(), nullptr) + insets.height());
  }

  void Layout(PassKey) override { Arrange(width() - GetInsets().width(), this); }

  // A button shown or hidden later (Import's probe) changes the row's size.
  void ChildVisibilityChanged(views::View* child) override {
    PreferredSizeChanged();
  }

 private:
  int NaturalWidth() const {
    int width = 0;
    for (const views::View* child : children()) {
      if (!child->GetVisible()) {
        continue;
      }
      width += child->GetPreferredSize().width() + gap_;
    }
    return std::max(0, width - gap_);
  }

  // Returns the height; places the children when `self` is given.
  int Arrange(int width, FlowView* self) const {
    int x = 0;
    int y = 0;
    int row_height = 0;
    for (views::View* child : children()) {
      if (!child->GetVisible()) {
        continue;  // A hidden child takes no room and no gap.
      }
      const gfx::Size size = child->GetPreferredSize();
      if (x > 0 && x + size.width() > width) {
        x = 0;
        y += row_height + gap_;
        row_height = 0;
      }
      if (self) {
        child->SetBoundsRect(gfx::Rect(
            gfx::Point(x + GetInsets().left(), y + GetInsets().top()), size));
      }
      x += size.width() + gap_;
      row_height = std::max(row_height, size.height());
    }
    return y + row_height;
  }

  int gap_;
};

BEGIN_METADATA(FlowView)
END_METADATA

// Centres one child at up to kContentMaxWidth, with Mori's padding.
class CenterColumn : public views::View {
  METADATA_HEADER(CenterColumn, views::View)

 public:
  // The column was rebuilt.
  void ContentsChanged() { PreferredSizeChanged(); }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    const int width = available_size.width().is_bounded()
                          ? available_size.width().value()
                          : kContentMaxWidth + 2 * kSpaceColumnSide;
    return gfx::Size(width,
                     children().empty()
                         ? 0
                         : children()[0]->GetHeightForWidth(ColumnWidth(width)) +
                               kSpaceColumnTop + kSpaceColumnBottom);
  }

  void Layout(PassKey) override {
    if (children().empty()) {
      return;
    }
    const int column = ColumnWidth(width());
    children()[0]->SetBounds((width() - column) / 2, kSpaceColumnTop, column,
                             children()[0]->GetHeightForWidth(column));
  }

 private:
  static int ColumnWidth(int width) {
    return std::max(200, std::min(kContentMaxWidth, width - 2 * kSpaceColumnSide));
  }
};

BEGIN_METADATA(CenterColumn)
END_METADATA

// A settings card (Arc's group): rows of label and control on one glass
// slab, a hairline between rows.
class Card : public views::View {
  METADATA_HEADER(Card, views::View)

 public:
  Card() {
    SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical,
        gfx::Insets::VH(4, kSpaceCardInset), 0));
  }
  void OnPaintBackground(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    gfx::RectF bounds(GetLocalBounds());
    const bool dark = IsDark(this);
    flags.setColor(dark ? SkColorSetA(SK_ColorWHITE, 0x0B)
                        : SkColorSetA(SK_ColorWHITE, 0xE6));
    canvas->DrawRoundRect(bounds, 10, flags);
    PaintGlassRect(canvas, bounds, 10, Glass::kInset, dark);
    if (!dark) {
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(1);
      flags.setColor(SkColorSetA(SkColorSetRGB(0x1E, 0x19, 0x3C), 0x14));
      gfx::RectF edge = bounds;
      edge.Inset(0.5f);
      canvas->DrawRoundRect(edge, 9.5f, flags);
    }
    // Hairlines between the rows.
    const SkColor hairline = dark ? SkColorSetA(SK_ColorWHITE, 0x10)
                                  : SkColorSetA(SK_ColorBLACK, 0x0F);
    const auto& rows = children();
    for (size_t i = 1; i < rows.size(); ++i) {
      if (!rows[i]->GetVisible() || rows[i]->GetID() == kAttachedToRowAbove) {
        continue;
      }
      canvas->FillRect(gfx::Rect(kSpaceCardInset, rows[i]->y(),
                                 width() - 2 * kSpaceCardInset, 1),
                       hairline);
    }
  }
};

BEGIN_METADATA(Card)
END_METADATA

// The sheet over the page: header, rail, and the category's sections.
class SettingsSheet : public views::View {
  METADATA_HEADER(SettingsSheet, views::View)

 public:
  SettingsSheet(BrowserView* browser_view, base::RepeatingClosure close)
      : browser_view_(browser_view), close_(std::move(close)) {
    // The title row: close, the category's name (as Arc's window title).
    header_ = AddChildView(std::make_unique<views::BoxLayoutView>());
    header_->SetInsideBorderInsets(gfx::Insets::TLBR(6, 10, 0, 10));
    header_->SetBetweenChildSpacing(8);
    header_->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    header_->AddChildView(std::make_unique<PaintedButton>(
        close_, gfx::Size(22, 22),
        base::BindRepeating([](views::Button* b, gfx::Canvas* canvas,
                               bool hovered) {
          cc::PaintFlags flags;
          flags.setAntiAlias(true);
          flags.setColor(Foreground(b, hovered ? 0x24 : 0x12));
          canvas->DrawCircle(gfx::RectF(b->GetLocalBounds()).CenterPoint(), 9,
                             flags);
          const gfx::ImageSkia icon = gfx::CreateVectorIcon(
              LucideIcon("x"), 12, Foreground(b, hovered ? 0xF0 : 0x99));
          canvas->DrawImageInt(icon, (b->width() - icon.width()) / 2,
                               (b->height() - icon.height()) / 2);
        }),
        u"Close settings"));
    title_ = header_->AddChildView(std::make_unique<ThemedLabel>(
        u"Settings", false, gfx::Font::Weight::SEMIBOLD));
    title_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    header_->SetFlexForView(title_, 1);
    // Balances the close button so the title is centred.
    header_->AddChildView(std::make_unique<views::View>())
        ->SetPreferredSize(gfx::Size(22, 22));

    // The categories, as icon tabs (Arc's settings toolbar).
    rail_ = AddChildView(std::make_unique<views::BoxLayoutView>());
    rail_->SetOrientation(views::BoxLayout::Orientation::kHorizontal);
    rail_->SetInsideBorderInsets(gfx::Insets::VH(4, 6));
    rail_->SetBetweenChildSpacing(0);
    rail_->SetMainAxisAlignment(views::BoxLayout::MainAxisAlignment::kCenter);
    rail_->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);

    scroll_ = AddChildView(std::make_unique<views::ScrollView>());
    scroll_->SetBackgroundColor(std::nullopt);
    scroll_->SetHorizontalScrollBarMode(
        views::ScrollView::ScrollBarMode::kDisabled);
    scroll_->SetVerticalScrollBarMode(
        views::ScrollView::ScrollBarMode::kHiddenButEnabled);
    center_ = scroll_->SetContents(std::make_unique<CenterColumn>());
    // Sizes the column to the viewport's width and its own height.
    scroll_->ClipHeightTo(0, std::numeric_limits<int>::max());
  }

  void Open() {
    // The sheet is reused between opens. Recheck rather than retaining a
    // previous visit's result, and watch for asynchronous OS confirmation.
    CheckDefaultBrowser();
    default_browser_timer_.Start(
        FROM_HERE, base::Seconds(2), this, &SettingsSheet::RefreshDefaultBrowser);
    auto* engines = TemplateURLServiceFactory::GetForProfile(profile());
    if (engines && !engines->loaded()) {
      engines_loaded_ = engines->RegisterOnLoadedCallback(base::BindOnce(
          &SettingsSheet::SearchEnginesLoaded, weak_factory_.GetWeakPtr()));
      engines->Load();
    } else if (engines) {
      SetUpSearchEngines(profile());
    }
    sync_status_ = AddSyncStatusCallback(
        profile(), base::BindRepeating(&SettingsSheet::OnSyncStatus,
                                       weak_factory_.GetWeakPtr()));
    sync_key_shown_ = false;
    Rebuild();
    scroll_->ScrollToOffset(gfx::PointF());
  }

  void Close() {
    extensions_watcher_.Stop();
    default_browser_timer_.Stop();
    sync_status_ = {};
    sync_key_shown_ = false;
    identity_links_ = {};
    rule_form_open_ = false;
    rule_error_.clear();
  }

  // Opens on the Appearance category (the theme).
  void ShowAppearance() { Pick(Category::kAppearance); }
  // Opens on Extensions ("Manage extensions" in the toolbar's menu).
  void ShowExtensions() { Pick(Category::kExtensions); }

  void Layout(PassKey) override {
    const gfx::Rect panel = PanelBounds();
    header_->SetBounds(panel.x(), panel.y(), panel.width(), kTitleHeight);
    rail_->SetBounds(panel.x(), panel.y() + kTitleHeight, panel.width(),
                     kTabsHeight);
    scroll_->SetBounds(panel.x(), panel.y() + kHeaderHeight + 1, panel.width(),
                       std::max(0, panel.height() - kHeaderHeight - 1 - 8));
  }

  // The page dims under a compact panel of glass.
  void OnPaintBackground(gfx::Canvas* canvas) override {
    const bool dark = IsDark(this);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SkColorSetA(SK_ColorBLACK, dark ? 0x52 : 0x2E));
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kContentCardRadius,
                          flags);
    const gfx::RectF panel(PanelBounds());
    cc::PaintFlags shadow;
    shadow.setAntiAlias(true);
    shadow.setColor(SkColorSetA(SK_ColorBLACK, dark ? 0x80 : 0x30));
    shadow.setImageFilter(sk_make_sp<cc::BlurPaintFilter>(
        18, 18, SkTileMode::kDecal, nullptr));
    canvas->DrawRoundRect(panel + gfx::Vector2dF(0, 10), kPanelRadius, shadow);
    flags.setColor(dark ? SkColorSetRGB(0x14, 0x18, 0x29)
                        : SkColorSetRGB(0xF4, 0xF3, 0xF8));
    canvas->DrawRoundRect(panel, kPanelRadius, flags);
    PaintGlassRect(canvas, panel, kPanelRadius, Glass::kInset, dark);
    {
      gfx::ScopedCanvas scoped(canvas);
      const float scale = canvas->UndoDeviceScaleFactor();
      gfx::RectF pixels = panel;
      pixels.Scale(scale);
      film::PaintSpectralRim(
          canvas,
          SmoothRoundRectPath(gfx::RectFToSkRect(pixels), kPanelRadius * scale),
          dark, 0.6f);
    }
    canvas->FillRect(gfx::Rect(static_cast<int>(panel.x()) + 14,
                               static_cast<int>(panel.y()) + kHeaderHeight,
                               static_cast<int>(panel.width()) - 28, 1),
                     Foreground(this, 0x14));
  }

  // A press on the dimmed page outside the panel closes settings.
  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (!PanelBounds().Contains(event.location())) {
      close_.Run();
      return true;
    }
    return false;
  }

 private:
  gfx::Rect PanelBounds() const {
    const int width =
        std::min(kPanelMaxWidth, std::max(0, this->width() - 2 * kPanelMargin));
    const int height = std::min(kPanelMaxHeight,
                                std::max(0, this->height() - 2 * kPanelMargin));
    return gfx::Rect((this->width() - width) / 2, (this->height() - height) / 2,
                     width, height);
  }

  BrowserWindowInterface* browser() { return browser_view_->browser(); }
  Profile* profile() { return browser()->GetProfile(); }
  PrefService* prefs() { return profile()->GetPrefs(); }

  // Changing a setting rebuilds the page after the click that did it.
  base::RepeatingClosure Then(base::RepeatingClosure change) {
    return base::BindRepeating(
        [](base::WeakPtr<SettingsSheet> sheet, base::RepeatingClosure change) {
          change.Run();
          if (sheet) {
            sheet->PostRebuild();
          }
        },
        weak_factory_.GetWeakPtr(), std::move(change));
  }

  void PostRebuild() {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&SettingsSheet::Rebuild, weak_factory_.GetWeakPtr()));
  }

  void Rebuild() {
    BuildRail();
    center_->RemoveAllChildViews();
    // After the fields that use them are gone.
    field_controllers_.clear();
    auto* column = center_->AddChildView(std::make_unique<views::BoxLayoutView>());
    column->SetOrientation(views::BoxLayout::Orientation::kVertical);
    column->SetBetweenChildSpacing(kSpaceBetweenSections);
    column->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);

    switch (category_) {
      case Category::kGeneral:
        BuildGeneral(column);
        break;
      case Category::kAppearance:
        BuildAppearance(column);
        break;
      case Category::kTabs:
        BuildTabs(column);
        break;
      case Category::kProfiles:
        BuildProfiles(column);
        break;
      case Category::kSync:
        BuildSync(column);
        break;
      case Category::kSites:
        BuildSites(column);
        break;
      case Category::kPrivacy:
        BuildPrivacy(column);
        break;
      case Category::kPasswords:
        BuildPasswords(column);
        break;
      case Category::kExtensions:
        BuildExtensions(column);
        break;
      case Category::kImport:
        BuildImport(column);
        break;
      case Category::kAbout:
        BuildAbout(column);
        break;
    }
    // The scroll view sizes its contents from their preferred size.
    center_->ContentsChanged();
    scroll_->InvalidateLayout();
    SchedulePaint();
  }

  // The categories across the panel's top: an icon over its name; the
  // shown one a lens (Arc's settings toolbar).
  void BuildRail() {
    rail_->RemoveAllChildViews();
    // Each tab is as wide as its name needs, so none is cut short.
    const gfx::FontList tab_font = gfx::FontList().DeriveWithSizeDelta(-3)
                                       .DeriveWithWeight(gfx::Font::Weight::SEMIBOLD);
    for (const CategoryInfo& info : kCategories) {
      const bool active = info.category == category_;
      const std::u16string label = info.tab ? info.tab : info.label;
      const char* icon = info.icon;
      if (active) {
        title_->SetText(info.label);
      }
      // Eleven categories fit the 600-point panel: tight padding, no gaps.
      const int tab_width =
          std::max(kTabWidth - 16, gfx::GetStringWidth(label, tab_font) + 10);
      rail_->AddChildView(std::make_unique<PaintedButton>(
          base::BindRepeating(&SettingsSheet::Pick, base::Unretained(this),
                              info.category),
          gfx::Size(tab_width, 48),
          base::BindRepeating(
              [](bool active, std::u16string label, const char* icon,
                 views::Button* b, gfx::Canvas* canvas, bool hovered) {
                const gfx::RectF bounds(b->GetLocalBounds());
                if (active) {
                  PaintGlassRect(canvas, bounds, 9, Glass::kLens, IsDark(b));
                } else if (hovered) {
                  cc::PaintFlags flags;
                  flags.setAntiAlias(true);
                  flags.setColor(Foreground(b, 0x0F));
                  canvas->DrawRoundRect(bounds, 9, flags);
                }
                const SkColor color =
                    active ? Foreground(b) : Foreground(b, hovered ? 0xD0 : 0x99);
                const gfx::ImageSkia image =
                    gfx::CreateVectorIcon(LucideIcon(icon), 17, color);
                canvas->DrawImageInt(image, (b->width() - image.width()) / 2, 7);
                canvas->DrawStringRectWithFlags(
                    label,
                    gfx::FontList().DeriveWithSizeDelta(-3).DeriveWithWeight(
                        active ? gfx::Font::Weight::SEMIBOLD
                               : gfx::Font::Weight::MEDIUM),
                    color, gfx::Rect(0, 28, b->width(), 16),
                    gfx::Canvas::TEXT_ALIGN_CENTER |
                        gfx::Canvas::NO_SUBPIXEL_RENDERING);
              },
              active, label, icon),
          std::u16string(info.label)));
    }
  }

  void Pick(Category category) {
    category_ = category;
    PostRebuild();
    scroll_->ScrollToOffset(gfx::PointF());
  }

  // ---- Building blocks (Mori's section, card, field, hint, choice,
  // toggle, text_button).

  Card* Section(views::View* column, const std::u16string& title) {
    auto* section = column->AddChildView(std::make_unique<views::BoxLayoutView>());
    section->SetOrientation(views::BoxLayout::Orientation::kVertical);
    section->SetBetweenChildSpacing(kSpaceTitleToCard);
    section->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);
    if (!title.empty()) {
      auto* label = section->AddChildView(std::make_unique<ThemedLabel>(
          title, true, gfx::Font::Weight::SEMIBOLD));
      label->SetFontList(UiCaptionFont(gfx::Font::Weight::SEMIBOLD));
      // In line with the card's text.
      label->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(0, kSpaceCardInset)));
    }
    return section->AddChildView(std::make_unique<Card>());
  }

  void Field(views::View* card,
             const std::u16string& label,
             std::unique_ptr<views::View> control) {
    auto* row = card->AddChildView(std::make_unique<views::BoxLayoutView>());
    row->SetBetweenChildSpacing(kSpaceLabelToControl);
    row->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    row->SetMinimumCrossAxisSize(kSpaceRowMinHeight);
    row->SetInsideBorderInsets(gfx::Insets::VH(kSpaceRowInset, 0));
    auto* name = row->AddChildView(std::make_unique<ThemedLabel>(label, false));
    name->SetPreferredSize(gfx::Size(kLabelWidth, 20));
    name->SetElideBehavior(gfx::ELIDE_TAIL);
    auto* holder = row->AddChildView(std::make_unique<views::BoxLayoutView>());
    // Arc: the control sits at the row's end.
    holder->SetMainAxisAlignment(views::BoxLayout::MainAxisAlignment::kEnd);
    holder->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    row->SetFlexForView(holder, 1);
    views::View* added = holder->AddChildView(std::move(control));
    if (added->GetViewAccessibility().GetCachedRole() ==
        ax::mojom::Role::kSwitch) {
      added->GetViewAccessibility().SetName(label);
    }
    if (views::IsViewClass<FlowView>(added)) {
      holder->SetMainAxisAlignment(views::BoxLayout::MainAxisAlignment::kStart);
      holder->SetFlexForView(added, 1);
    }
  }

  void Hint(views::View* card, const std::u16string& text) {
    // First in its card it stands alone; after a row it explains that row.
    const bool alone = card->children().empty();
    auto* hint = card->AddChildView(std::make_unique<ThemedLabel>(text, true));
    hint->SetFontList(UiCaptionFont());
    hint->SetMultiLine(true);
    hint->SetBorder(views::CreateEmptyBorder(
        gfx::Insets::TLBR(alone ? 12 : 2, 0, alone ? 12 : 10, 0)));
    if (!alone) {
      hint->SetID(kAttachedToRowAbove);
    }
  }

  // A segmented control for a few options, wrapping pills for more.
  std::unique_ptr<views::View> Choice(
      std::vector<std::pair<std::u16string, base::RepeatingClosure>> options,
      int selected) {
    const bool segmented = options.size() <= kMaxSegments;
    std::unique_ptr<views::View> container;
    if (segmented) {
      auto box = std::make_unique<SegmentBox>();
      container = std::move(box);
    } else {
      container = std::make_unique<FlowView>(6);
    }
    for (size_t i = 0; i < options.size(); ++i) {
      const bool active = static_cast<int>(i) == selected;
      const std::u16string label = options[i].first;
      container->AddChildView(std::make_unique<PaintedButton>(
          Then(options[i].second),
          gfx::Size(TextWidth(label) + 24, 26),
          base::BindRepeating(
              [](bool active, bool segmented, std::u16string label,
                 views::Button* b, gfx::Canvas* canvas, bool hovered) {
                cc::PaintFlags flags;
                flags.setAntiAlias(true);
                gfx::RectF bounds(b->GetLocalBounds());
                if (active) {
                  flags.setColor(IsDark(b) ? SkColorSetA(SK_ColorWHITE, 0x29)
                                           : SK_ColorWHITE);
                  canvas->DrawRoundRect(bounds, kRadiusControl, flags);
                } else if (hovered) {
                  flags.setColor(Foreground(b, 0x12));
                  canvas->DrawRoundRect(bounds, kRadiusControl, flags);
                }
                if (!segmented && !active) {
                  flags.setStyle(cc::PaintFlags::kStroke_Style);
                  flags.setStrokeWidth(1);
                  flags.setColor(Foreground(b, 0x2A));
                  bounds.Inset(0.5f);
                  canvas->DrawRoundRect(bounds, kRadiusControl - 0.5f, flags);
                }
                canvas->DrawStringRectWithFlags(
                    label,
                    UiFont(active ? gfx::Font::Weight::MEDIUM
                                    : gfx::Font::Weight::NORMAL),
                    active ? Foreground(b) : Foreground(b, 0xBF),
                    b->GetLocalBounds(), gfx::Canvas::TEXT_ALIGN_CENTER);
              },
              active, segmented, label),
          label));
    }
    return container;
  }

  // The grey track a segmented control's options sit in.
  class SegmentBox : public views::BoxLayoutView {
   public:
    SegmentBox() {
      SetInsideBorderInsets(gfx::Insets(2));
      SetBetweenChildSpacing(2);
    }
    void OnPaintBackground(gfx::Canvas* canvas) override {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(Foreground(this, 0x0F));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 8, flags);
    }
  };

  // A switch: VoiceOver reads its name (the row's label, set in Field, or
  // `name`) and whether it is on.
  std::unique_ptr<views::View> Toggle(bool on,
                                      base::RepeatingCallback<void(bool)> set,
                                      const std::u16string& name = u"") {
    auto button = std::make_unique<PaintedButton>(
        Then(base::BindRepeating(set, !on)), gfx::Size(34, 20),
        base::BindRepeating(
            [](bool on, views::Button* b, gfx::Canvas* canvas, bool hovered) {
              cc::PaintFlags flags;
              flags.setAntiAlias(true);
              flags.setColor(on ? Primary(b)
                                : Foreground(b, IsDark(b) ? 0x2E : 0x33));
              canvas->DrawRoundRect(gfx::RectF(b->GetLocalBounds()), 10, flags);
              // The knob, with a little shadow.
              cc::PaintFlags knob;
              knob.setAntiAlias(true);
              knob.setColor(SkColorSetA(SK_ColorBLACK, 0x30));
              const gfx::PointF center(on ? 24 : 10, 10);
              canvas->DrawCircle(center + gfx::Vector2dF(0, 0.5f), 8, knob);
              knob.setColor(SK_ColorWHITE);
              canvas->DrawCircle(center, 8, knob);
            },
            on),
        name.empty() ? (on ? u"On" : u"Off") : name);
    button->GetViewAccessibility().SetRole(ax::mojom::Role::kSwitch);
    button->GetViewAccessibility().SetCheckedState(
        on ? ax::mojom::CheckedState::kTrue : ax::mojom::CheckedState::kFalse);
    return button;
  }

  std::unique_ptr<views::View> TextButton(const std::u16string& label,
                                          bool primary,
                                          base::RepeatingClosure run) {
    return std::make_unique<PaintedButton>(
        std::move(run), gfx::Size(TextWidth(label) + 24, 26),
        base::BindRepeating(
            [](bool primary, std::u16string label, views::Button* b,
               gfx::Canvas* canvas, bool hovered) {
              cc::PaintFlags flags;
              flags.setAntiAlias(true);
              flags.setColor(primary ? SkColorSetA(Primary(b), hovered ? 0xE6 : 0xFF)
                                     : Foreground(b, hovered ? 0x1F : 0x14));
              canvas->DrawRoundRect(gfx::RectF(b->GetLocalBounds()), 6, flags);
              canvas->DrawStringRectWithFlags(
                  label, UiFont(gfx::Font::Weight::MEDIUM),
                  primary ? SK_ColorWHITE : Foreground(b), b->GetLocalBounds(),
                  gfx::Canvas::TEXT_ALIGN_CENTER);
            },
            primary, label),
        label);
  }

  // Buttons in a row.
  std::unique_ptr<views::View> Buttons(
      std::vector<std::unique_ptr<views::View>> buttons) {
    auto row = std::make_unique<FlowView>(8);
    for (auto& button : buttons) {
      row->AddChildView(std::move(button));
    }
    // Room from the card's edge; part of the row or hint above it.
    row->SetBorder(views::CreateEmptyBorder(gfx::Insets::TLBR(4, 0, 12, 0)));
    row->SetID(kAttachedToRowAbove);
    return row;
  }

  // A row of a list (a route, a boost): text and a Remove button.
  void ListRow(views::View* card,
               const std::u16string& text,
               base::RepeatingClosure remove) {
    auto* row = card->AddChildView(std::make_unique<views::BoxLayoutView>());
    row->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    auto* label = row->AddChildView(std::make_unique<ThemedLabel>(text, false));
    label->SetElideBehavior(gfx::ELIDE_MIDDLE);
    row->SetFlexForView(label, 1);
    row->AddChildView(TextButton(u"Remove", false, Then(std::move(remove))));
  }

  void OpenPage(const GURL& url) {
    BrowserWindowInterface* b = browser();
    close_.Run();
    chrome::AddTabAt(b, url, IndexForNewTab(b), /*foreground=*/true);
  }

  void RunCommand(int command_id) {
    BrowserWindowInterface* b = browser();
    close_.Run();
    chrome::ExecuteCommand(b, command_id);
  }

  base::RepeatingClosure Open(const char* url) {
    return base::BindRepeating(&SettingsSheet::OpenPage,
                               base::Unretained(this), GURL(url));
  }

  base::RepeatingClosure Command(int command_id) {
    return base::BindRepeating(&SettingsSheet::RunCommand,
                               base::Unretained(this), command_id);
  }

  base::RepeatingCallback<void(bool)> BoolPref(const char* name) {
    return base::BindRepeating(
        [](PrefService* prefs, const char* name, bool on) {
          prefs->SetBoolean(name, on);
        },
        prefs(), name);
  }

  // ---- Categories.

  void SearchEnginesLoaded() {
    auto* engines = TemplateURLServiceFactory::GetForProfile(profile());
    if (engines && engines->loaded()) {
      SetUpSearchEngines(profile());
      PostRebuild();
    }
  }

  void BuildGeneral(views::View* column) {
    Card* startup = Section(column, u"Startup");
    const bool restore =
        SessionStartupPref::GetStartupPref(profile()).type ==
        SessionStartupPref::LAST;
    auto set_startup = [](Profile* p, SessionStartupPref::Type type) {
      SessionStartupPref::SetStartupPref(p, SessionStartupPref(type));
    };
    Field(startup, u"On startup",
          Choice({{u"Restore tabs",
                   base::BindRepeating(set_startup, profile(),
                                       SessionStartupPref::LAST)},
                  {u"New tab", base::BindRepeating(set_startup, profile(),
                                                   SessionStartupPref::DEFAULT)}},
                 restore ? 0 : 1));

    Card* search = Section(column, u"Search");
    TemplateURLService* engines =
        TemplateURLServiceFactory::GetForProfile(profile());
    std::u16string engine_name;
    if (engines) {
      engines->Load();
      const TemplateURL* current = engines->GetDefaultSearchProvider();
      engine_name = current ? current->short_name() : u"";
      // Ramosus's engines, in this order (ramosus_search_engines.h).
      std::vector<std::pair<std::u16string, base::RepeatingClosure>> options;
      int selected = -1;
      for (const SearchEngine& choice : kSearchEngines) {
        const std::u16string keyword(choice.keyword);
        TemplateURL* engine = engines->GetTemplateURLForKeyword(keyword);
        if (!engine || (engine != current && !engines->CanMakeDefault(engine))) {
          continue;
        }
        if (engine == current) {
          selected = options.size();
        }
        options.emplace_back(
            std::u16string(choice.label),
            base::BindRepeating(
                [](TemplateURLService* service, std::u16string keyword) {
                  if (TemplateURL* engine =
                          service->GetTemplateURLForKeyword(keyword);
                      engine && service->CanMakeDefault(engine)) {
                    service->SetUserSelectedDefaultSearchProvider(engine);
                  }
                },
                engines, keyword));
      }
      if (!options.empty()) {
        Field(search, u"Search engine", Choice(std::move(options), selected));
      }
    }
    Field(search, u"Search suggestions",
          Toggle(prefs()->GetBoolean(prefs::kSearchSuggestEnabled),
                 BoolPref(prefs::kSearchSuggestEnabled)));
    Hint(search, u"What you type in the command bar is sent to " +
                     (engine_name.empty() ? u"your search engine" : engine_name) +
                     u" for suggestions.");

    Card* browser_card = Section(column, u"Default browser");
    auto* status = browser_card->AddChildView(std::make_unique<views::BoxLayoutView>());
    status->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    status->SetBetweenChildSpacing(12);
    auto* status_label = status->AddChildView(std::make_unique<ThemedLabel>(
        default_browser_ == shell_integration::IS_DEFAULT
            ? u"Ramosus is your default browser."
            : default_browser_ == shell_integration::NOT_DEFAULT ||
                      default_browser_ == shell_integration::OTHER_MODE_IS_DEFAULT
                  ? u"Another browser opens links from other apps."
                  : u"Your desktop doesn't say which browser is the default.", false));
    status->SetFlexForView(status_label, 1);
    if (default_browser_ != shell_integration::IS_DEFAULT &&
        CanMakeDefault()) {
      auto* button = status->AddChildView(TextButton(
          setting_default_browser_ ? u"Setting…" : u"Make Default", true,
          base::BindRepeating(&SettingsSheet::MakeDefault,
                              weak_factory_.GetWeakPtr())));
      button->SetEnabled(!setting_default_browser_);
    }
    if (!CanMakeDefault()) {
      Hint(browser_card, u"Changing the default browser is disabled on this system.");
    } else if (default_browser_requested_ &&
               default_browser_ != shell_integration::IS_DEFAULT) {
      Hint(browser_card,
           u"Confirm the change in your system's dialog if prompted. "
           u"If Ramosus is not selected, try again or choose Ramosus in your system's "
           u"default browser settings.");
    }

    Card* links = Section(column, u"Links from other apps");
    const bool little = LinksOpenInLittle(profile());
    auto set_little = [](Profile* p, bool little) {
      SetLinksOpenInLittle(p, little);
    };
    Field(links, u"Open links in",
          Choice({{u"Little Ramosus",
                   base::BindRepeating(set_little, profile(), true)},
                  {u"A new tab",
                   base::BindRepeating(set_little, profile(), false)}},
                 little ? 0 : 1));
    Hint(links, little ? u"A link from another app opens in a small window; "
                         u"“Open in Ramosus” keeps it as a tab."
                       : u"A link from another app opens as a tab in the "
                         u"window you used last.");
  }

  bool CanMakeDefault() {
    const auto* policy = g_browser_process->local_state()->FindPreference(
        prefs::kDefaultBrowserSettingEnabled);
    return shell_integration::CanSetAsDefaultBrowser() &&
           !(policy && policy->IsManaged() && !policy->GetValue()->GetBool());
  }

  void RefreshDefaultBrowser() {
    if (category_ == Category::kGeneral) {
      CheckDefaultBrowser();
    }
  }

  void CheckDefaultBrowser() {
    if (checking_default_browser_ || setting_default_browser_) {
      return;
    }
    checking_default_browser_ = true;
    base::MakeRefCounted<shell_integration::DefaultBrowserWorker>()
        ->StartCheckIsDefault(base::BindOnce(
            &SettingsSheet::OnDefaultBrowser, weak_factory_.GetWeakPtr()));
  }

  void OnDefaultBrowser(shell_integration::DefaultWebClientState state) {
    checking_default_browser_ = false;
    if (default_browser_ == state) {
      return;
    }
    default_browser_ = state;
    if (category_ == Category::kGeneral) {
      PostRebuild();
    }
  }

  void MakeDefault() {
    if (setting_default_browser_ || !CanMakeDefault()) {
      return;
    }
    setting_default_browser_ = true;
    default_browser_requested_ = true;
    PostRebuild();
    base::MakeRefCounted<shell_integration::DefaultBrowserWorker>()
        ->StartSetAsDefault(base::BindOnce(
            &SettingsSheet::OnSetDefaultBrowser, weak_factory_.GetWeakPtr()));
  }

  void OnSetDefaultBrowser(shell_integration::DefaultWebClientState state) {
    setting_default_browser_ = false;
    default_browser_ = state;
    // A failed/cancelled attempt must re-enable the button too. On macOS
    // this callback can precede the user's answer; the timer rechecks it.
    if (category_ == Category::kGeneral) {
      PostRebuild();
    }
  }

  void BuildAppearance(views::View* column) {
    Card* window = Section(column, u"Window");
    ThemeService* themes = ThemeServiceFactory::GetForProfile(profile());
    const ThemeService::BrowserColorScheme scheme =
        themes->GetBrowserColorScheme();
    auto set_scheme = [](ThemeService* t, ThemeService::BrowserColorScheme s) {
      t->SetBrowserColorScheme(s);
    };
    Field(window, u"Appearance",
          Choice({{u"System",
                   base::BindRepeating(set_scheme, themes,
                                       ThemeService::BrowserColorScheme::kSystem)},
                  {u"Light",
                   base::BindRepeating(set_scheme, themes,
                                       ThemeService::BrowserColorScheme::kLight)},
                  {u"Dark",
                   base::BindRepeating(set_scheme, themes,
                                       ThemeService::BrowserColorScheme::kDark)}},
                 static_cast<int>(scheme)));

    Card* theme = Section(column, u"Theme");
    const ThemeColors current = GetTheme(browser());
    auto swatches = std::make_unique<FlowView>(6);
    auto add_swatch = [&](std::optional<std::pair<SkColor, SkColor>> colors) {
      const bool selected = current == colors;
      swatches->AddChildView(std::make_unique<PaintedButton>(
          Then(base::BindRepeating(
              [](BrowserWindowInterface* b, ThemeColors colors) {
                SetTheme(b, colors);
              },
              browser(), colors)),
          gfx::Size(30, 30),
          base::BindRepeating(
              [](std::optional<std::pair<SkColor, SkColor>> colors,
                 bool selected, views::Button* b, gfx::Canvas* canvas,
                 bool hovered) {
                cc::PaintFlags flags;
                flags.setAntiAlias(true);
                const gfx::PointF center =
                    gfx::RectF(b->GetLocalBounds()).CenterPoint();
                if (selected || hovered) {
                  flags.setColor(Foreground(b, selected ? 0x2A : 0x14));
                  canvas->DrawRoundRect(gfx::RectF(b->GetLocalBounds()), 8,
                                        flags);
                }
                if (!colors) {
                  flags.setStyle(cc::PaintFlags::kStroke_Style);
                  flags.setStrokeWidth(1.5f);
                  flags.setColor(Muted(b));
                  canvas->DrawCircle(center, 9, flags);
                  canvas->DrawLine(
                      gfx::PointF(center.x() - 6, center.y() + 6),
                      gfx::PointF(center.x() + 6, center.y() - 6), flags);
                  return;
                }
                const SkPoint points[2] = {
                    SkPoint::Make(center.x() - 9, center.y() - 9),
                    SkPoint::Make(center.x() + 9, center.y() + 9)};
                const SkColor4f stops[2] = {SkColor4f::FromColor(colors->first),
                                            SkColor4f::FromColor(colors->second)};
                flags.setColor(SK_ColorBLACK);
                flags.setShader(cc::PaintShader::MakeLinearGradient(
                    points, stops, nullptr, 2, SkTileMode::kClamp));
                canvas->DrawCircle(center, 10, flags);
              },
              colors, selected),
          colors ? u"Gradient" : u"No theme"));
    };
    add_swatch(std::nullopt);
    for (const auto& colors : kThemeGradients) {
      add_swatch(colors);
    }
    Field(theme, u"Wash", std::move(swatches));
    Hint(theme, u"A gradient over the sidebar and the window's edges.");
  }

  void BuildTabs(views::View* column) {
    Card* pip = Section(column, u"Picture in Picture");
    Field(pip, u"Enable PiP", Toggle(prefs()->GetBoolean(kPictureInPictureEnabled),
                                    BoolPref(kPictureInPictureEnabled)));
    Field(pip, u"Video hover button",
          Toggle(prefs()->GetBoolean(kPictureInPictureHover),
                 BoolPref(kPictureInPictureHover)));
    Field(pip, u"On tab switch", Toggle(prefs()->GetBoolean(kPictureInPictureAuto),
                                       BoolPref(kPictureInPictureAuto)));
    Hint(pip, u"Open a floating player when you leave a tab with a playing video.");
    Field(pip, u"Return to tab", Toggle(prefs()->GetBoolean(kPictureInPictureReturn),
                                       BoolPref(kPictureInPictureReturn)));
    Hint(pip, u"Close an automatically opened player when you return to its tab. "
               u"Use the video hover button or Ctrl+Shift+] to open PiP manually.");
    Card* idle = Section(column, u"Idle tabs");
    namespace tuning = performance_manager::user_tuning::prefs;
    // Memory Saver is a setting of the whole browser (local state).
    PrefService* local_state = g_browser_process->local_state();
    const bool sleep =
        local_state->GetInteger(tuning::kMemorySaverModeState) ==
        static_cast<int>(tuning::MemorySaverModeState::kEnabled);
    Field(idle, u"Sleep idle tabs",
          Toggle(sleep, base::BindRepeating(
                            [](PrefService* prefs, bool on) {
                              prefs->SetInteger(
                                  tuning::kMemorySaverModeState,
                                  static_cast<int>(
                                      on ? tuning::MemorySaverModeState::kEnabled
                                         : tuning::MemorySaverModeState::
                                               kDisabled));
                            },
                            local_state)));
    Hint(idle, u"Sleeping tabs stay in the sidebar but free their memory.");
    const int hours = ArchiveAfterHours(profile());
    std::vector<std::pair<std::u16string, base::RepeatingClosure>> options;
    int selected = -1;
    for (const auto& [value, label] : kArchiveOptions) {
      if (value == hours) {
        selected = options.size();
      }
      options.emplace_back(label,
                           base::BindRepeating(&SetArchiveAfterHours,
                                               profile(), value));
    }
    Field(idle, u"Archive idle tabs", Choice(std::move(options), selected));
    if (base::FeatureList::IsEnabled(kRamosusMoveToFront)) {
      const bool by_use = SortTodayByRecentUse(profile());
      std::vector<std::pair<std::u16string, base::RepeatingClosure>> sort;
      sort.emplace_back(u"Recently used",
                        base::BindRepeating(&SetSortTodayByRecentUse,
                                            profile(), true));
      sort.emplace_back(u"Newest first",
                        base::BindRepeating(&SetSortTodayByRecentUse,
                                            profile(), false));
      Field(idle, u"Sort Today by", Choice(std::move(sort), by_use ? 0 : 1));
    }
    Hint(idle, u"Tabs you haven't looked at close, and stay in the "
               u"library's Archive. Favorites and playing tabs stay.");
    if (base::FeatureList::IsEnabled(kRamosusAutoRules) &&
        WorkspaceService::IsEnabledFor(profile())) {
      // NEXT_GEN_SPEC 6.8, all rules.
      using workspace::autorules::Mode;
      using workspace::autorules::Rule;
      static constexpr std::pair<Rule, const char16_t*> kRules[] = {
          {Rule::kName, u"Name Activities"},
          {Rule::kPause, u"Pause idle Activities"},
          {Rule::kResume, u"Resume when I revisit"},
          {Rule::kLater, u"Save unread tabs for Later"},
          {Rule::kResting, u"Rest untouched Activities"},
          {Rule::kGroup, u"Group related tabs"},
          {Rule::kKeep, u"Keep pages I return to"},
          {Rule::kFocus, u"Focus automatically"},
          {Rule::kSideBySide, u"Side by side when comparing"},
          {Rule::kTidyToday, u"Suggest saving idle tabs"},
      };
      for (const auto& [rule, label] : kRules) {
        if (rule == Rule::kTidyToday &&
            !base::FeatureList::IsEnabled(kRamosusReflex)) {
          continue;
        }
        // Group, Resume and Side by side can also ask first (6.8.4).
        std::vector<Mode> choices;
        if (!workspace::autorules::SuggestOnly(rule)) {
          choices.push_back(Mode::kAuto);
        }
        if (workspace::autorules::Promotable(rule) ||
            workspace::autorules::SuggestOnly(rule)) {
          choices.push_back(Mode::kSuggest);
        }
        choices.push_back(Mode::kOff);
        const Mode current = AutoRuleMode(profile(), rule);
        std::vector<std::pair<std::u16string, base::RepeatingClosure>> modes;
        int chosen = 0;
        for (size_t i = 0; i < choices.size(); ++i) {
          if (choices[i] == current) {
            chosen = static_cast<int>(i);
          }
          modes.emplace_back(choices[i] == Mode::kAuto      ? u"Automatic"
                             : choices[i] == Mode::kSuggest ? u"Ask First"
                                                            : u"Off",
                             base::BindRepeating(&SetAutoRuleMode, profile(),
                                                 rule, choices[i]));
        }
        Field(idle, label, Choice(std::move(modes), chosen));
      }
      Hint(idle, u"Ramosus does these on its own and tells you each time, "
                 u"with Undo.");
    }
  }

  void BuildProfiles(views::View* column) {
    Card* profiles = Section(column, u"Profiles");
    if (IdentitiesEnabled()) {
      // Arc's model (PROFILES_SPEC.md): a profile is accounts, a Space is
      // what you do. Spaces of every profile share the bar.
      Hint(profiles, u"A profile is a set of accounts: sign-ins, history, "
                     u"passwords and extensions. Each Space uses one, and the "
                     u"Spaces of every profile share one bar.");
    } else {
      Hint(profiles, u"Each profile has its own tabs, history, passwords and "
                     u"extensions, in a window of its own.");
    }
    profiles->AddChildView(Buttons([&] {
      std::vector<std::unique_ptr<views::View>> buttons;
      if (IdentitiesEnabled() && SpaceSearchAvailable(browser())) {
        buttons.push_back(TextButton(
            u"All Spaces…", false,
            base::BindRepeating(
                [](base::WeakPtr<SettingsSheet> sheet) {
                  if (!sheet) {
                    return;
                  }
                  BrowserWindowInterface* browser = sheet->browser();
                  sheet->close_.Run();
                  ShowSpaceList(browser);
                },
                weak_factory_.GetWeakPtr())));
      }
      buttons.push_back(TextButton(
          u"Manage Profiles…", false,
          base::BindRepeating(
              [](base::WeakPtr<SettingsSheet> sheet) {
                if (sheet) {
                  sheet->close_.Run();
                }
                ProfilePicker::Show(ProfilePicker::Params::FromEntryPoint(
                    ProfilePicker::EntryPoint::kProfileMenuManageProfiles));
              },
              weak_factory_.GetWeakPtr())));
      return buttons;
    }()));
    if (IdentitiesEnabled()) {
      BuildIdentities(column);
    }
  }

  // ---- Identities P3 (PROFILES_SPEC 3.3, kRamosusIdentities): Favorites
  // sharing and the rules for links from other apps.

  static std::u16string IdentityName(
      const std::vector<IdentityChoice>& identities,
      const std::string& key) {
    for (const IdentityChoice& identity : identities) {
      if (identity.key == key) {
        return identity.name.empty() ? base::UTF8ToUTF16(identity.key)
                                     : identity.name;
      }
    }
    return u"A removed profile";
  }

  static std::u16string RuleText(const std::vector<IdentityChoice>& identities,
                                 const routing::Rule& rule) {
    std::u16string space = u"its current Space";
    if (!rule.destination.space_id.empty()) {
      space = u"a Space of it";
      for (const IdentityChoice& identity : identities) {
        if (identity.key != rule.destination.profile_key) {
          continue;
        }
        for (const auto& [id, name] : identity.spaces) {
          if (id == rule.destination.space_id) {
            space = name;
          }
        }
      }
    }
    std::u16string text =
        (rule.match_host.empty() ? u"Any site"
                                 : base::UTF8ToUTF16(rule.match_host)) +
        u" → " + IdentityName(identities, rule.destination.profile_key) +
        u" · " + space;
    if (rule.destination.little) {
      text += u", Little window";
    }
    if (!rule.source_app.empty()) {
      // Kept from the file; the sending app is not known yet (see the spec).
      text += u" (only from " + base::UTF8ToUTF16(rule.source_app) +
              u": not used yet)";
    }
    return text;
  }

  void OnIdentityLinksChanged() {
    // Not while a rule is being typed: rebuilding would take the focus.
    if (category_ == Category::kProfiles && !rule_form_open_) {
      PostRebuild();
    }
  }

  void OpenRuleForm(int index) {
    rule_form_open_ = true;
    rule_edit_index_ = index;
    rule_edit_original_.reset();
    rule_error_.clear();
    const std::vector<routing::Rule> rules = LinkRules();
    if (index >= 0 && static_cast<size_t>(index) < rules.size()) {
      const routing::Rule& rule = rules[index];
      // Saved only if the rule at `index` is still this one.
      rule_edit_original_ = rule;
      rule_host_ = base::UTF8ToUTF16(rule.match_host);
      rule_profile_ = rule.destination.profile_key;
      rule_space_ = rule.destination.space_id;
      rule_little_ = rule.destination.little;
    } else {
      rule_edit_index_ = -1;
      rule_host_.clear();
      rule_profile_ = IdentityKeyOf(profile());
      rule_space_.clear();
      rule_little_ = false;
    }
    PostRebuild();
  }

  void CloseRuleForm() {
    rule_form_open_ = false;
    rule_error_.clear();
    PostRebuild();
  }

  void SaveRule() {
    const std::optional<std::string> host =
        routing::NormalizeHostPattern(base::UTF16ToUTF8(rule_host_));
    if (!host) {
      rule_error_ = u"Type a site such as example.com or *.example.com, "
                    u"without https:// or a path.";
      PostRebuild();
      return;
    }
    const std::vector<IdentityChoice> identities = ListIdentityChoices();
    if (std::ranges::none_of(identities, [&](const IdentityChoice& identity) {
          return identity.key == rule_profile_;
        })) {
      rule_error_ = u"Choose a profile.";
      PostRebuild();
      return;
    }
    std::vector<routing::Rule> rules = LinkRules();
    routing::Rule rule;
    rule.match_host = *host;
    rule.destination = {rule_profile_, rule_space_, rule_little_};
    if (rule_edit_index_ >= 0) {
      // The rules may have changed since the form opened (Settings in
      // another window): never overwrite a different rule.
      if (static_cast<size_t>(rule_edit_index_) >= rules.size() ||
          !rule_edit_original_ ||
          rules[rule_edit_index_] != *rule_edit_original_) {
        rule_error_ = u"This rule was changed in another window. Cancel, "
                      u"then edit it again.";
        PostRebuild();
        return;
      }
      rule.source_app = rules[rule_edit_index_].source_app;
      rules[rule_edit_index_] = rule;
    } else if (rules.size() < routing::kMaxRules) {
      rules.push_back(rule);
    } else {
      rule_error_ = u"There are too many rules. Remove one first.";
      PostRebuild();
      return;
    }
    SetLinkRules(std::move(rules));
    CloseRuleForm();
  }

  // `expected` is the rule the row showed: nothing is removed if the rule at
  // `index` is another one by now (the rules changed in another window).
  void RemoveRule(size_t index, const routing::Rule& expected) {
    std::vector<routing::Rule> rules = LinkRules();
    if (index >= rules.size() || rules[index] != expected) {
      PostRebuild();
      return;
    }
    rules.erase(rules.begin() + index);
    SetLinkRules(std::move(rules));
    if (rule_form_open_ && rule_edit_index_ == static_cast<int>(index)) {
      rule_form_open_ = false;
    }
  }

  // A rule: its text, Edit and Remove.
  void RuleRow(views::View* card,
               const std::u16string& text,
               size_t index,
               const routing::Rule& rule) {
    auto* row = card->AddChildView(std::make_unique<views::BoxLayoutView>());
    row->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    row->SetMinimumCrossAxisSize(kSpaceRowMinHeight);
    // SPACING.md: label -> control 16; the two buttons sit 8 apart.
    row->SetBetweenChildSpacing(8);
    auto* label = row->AddChildView(std::make_unique<ThemedLabel>(text, false));
    label->SetElideBehavior(gfx::ELIDE_MIDDLE);
    label->SetTooltipText(text);
    label->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(0, 0, 0, 8));
    row->SetFlexForView(label, 1);
    row->AddChildView(TextButton(
        u"Edit", false,
        base::BindRepeating(&SettingsSheet::OpenRuleForm,
                            weak_factory_.GetWeakPtr(),
                            static_cast<int>(index))));
    row->AddChildView(TextButton(
        u"Remove", false,
        Then(base::BindRepeating(&SettingsSheet::RemoveRule,
                                 weak_factory_.GetWeakPtr(), index, rule))));
  }

  void RuleForm(views::View* card,
                const std::vector<IdentityChoice>& identities) {
    Field(card, u"Site", TextField(&rule_host_, u"example.com or *.example.com",
                                   u"Site"));
    auto set_profile = [](base::WeakPtr<SettingsSheet> sheet,
                          std::string key) {
      if (sheet && sheet->rule_profile_ != key) {
        sheet->rule_profile_ = std::move(key);
        sheet->rule_space_.clear();  // Spaces belong to one profile.
      }
    };
    std::vector<std::pair<std::u16string, base::RepeatingClosure>> profiles;
    int selected_profile = -1;
    const IdentityChoice* chosen = nullptr;
    for (const IdentityChoice& identity : identities) {
      if (identity.key == rule_profile_) {
        selected_profile = static_cast<int>(profiles.size());
        chosen = &identity;
      }
      profiles.emplace_back(
          IdentityName(identities, identity.key),
          base::BindRepeating(set_profile, weak_factory_.GetWeakPtr(),
                              identity.key));
    }
    Field(card, u"Open in profile",
          Choice(std::move(profiles), selected_profile));

    auto set_space = [](base::WeakPtr<SettingsSheet> sheet, std::string id) {
      if (sheet) {
        sheet->rule_space_ = std::move(id);
      }
    };
    std::vector<std::pair<std::u16string, base::RepeatingClosure>> spaces;
    int selected_space = 0;
    spaces.emplace_back(u"Current Space",
                        base::BindRepeating(set_space,
                                            weak_factory_.GetWeakPtr(),
                                            std::string()));
    bool space_known = rule_space_.empty();
    if (chosen) {
      for (const auto& [id, name] : chosen->spaces) {
        if (id == rule_space_) {
          selected_space = static_cast<int>(spaces.size());
          space_known = true;
        }
        spaces.emplace_back(name, base::BindRepeating(
                                      set_space, weak_factory_.GetWeakPtr(),
                                      id));
      }
    }
    if (!space_known) {
      // A Space of a profile that is not open: keep it as it is.
      selected_space = static_cast<int>(spaces.size());
      spaces.emplace_back(u"Saved Space",
                          base::BindRepeating(set_space,
                                              weak_factory_.GetWeakPtr(),
                                              rule_space_));
    }
    Field(card, u"Space", Choice(std::move(spaces), selected_space));
    if (chosen && !chosen->loaded) {
      Hint(card, u"Open a window of this profile to choose one of its Spaces.");
    }
    Field(card, u"Little window",
          Toggle(rule_little_,
                 base::BindRepeating(
                     [](base::WeakPtr<SettingsSheet> sheet, bool on) {
                       if (sheet) {
                         sheet->rule_little_ = on;
                       }
                     },
                     weak_factory_.GetWeakPtr())));
    if (!rule_error_.empty()) {
      Hint(card, rule_error_);
    }
    card->AddChildView(Buttons([&] {
      std::vector<std::unique_ptr<views::View>> buttons;
      buttons.push_back(TextButton(
          rule_edit_index_ >= 0 ? u"Save Rule" : u"Add Rule", true,
          base::BindRepeating(&SettingsSheet::SaveRule,
                              weak_factory_.GetWeakPtr())));
      buttons.push_back(TextButton(
          u"Cancel", false,
          base::BindRepeating(&SettingsSheet::CloseRuleForm,
                              weak_factory_.GetWeakPtr())));
      return buttons;
    }()));
  }

  void BuildIdentities(views::View* column) {
    if (!identity_links_) {
      identity_links_ = AddIdentityLinksCallback(
          base::BindRepeating(&SettingsSheet::OnIdentityLinksChanged,
                              weak_factory_.GetWeakPtr()));
    }
    if (!IdentityLinksReady()) {
      Card* loading = Section(column, u"Favorites");
      Hint(loading, u"Loading…");
      return;
    }
    const std::vector<IdentityChoice> identities = ListIdentityChoices();
    const std::string current = IdentityKeyOf(profile());

    Card* favorites = Section(column, u"Favorites");
    auto set_sharing = [](std::string key, routing::FavoritesSharing sharing) {
      SetFavoritesSharing(key, sharing);
    };
    for (const IdentityChoice& identity : identities) {
      const bool shared = FavoritesSharingOf(identity.key) ==
                          routing::FavoritesSharing::kShared;
      std::u16string name = IdentityName(identities, identity.key);
      if (identity.key == current) {
        name += u" · this window";
      }
      Field(favorites, name,
            Choice({{u"Own", base::BindRepeating(
                                 set_sharing, identity.key,
                                 routing::FavoritesSharing::kOwn)},
                    {u"Shared", base::BindRepeating(
                                    set_sharing, identity.key,
                                    routing::FavoritesSharing::kShared)}},
                   shared ? 1 : 0));
    }
    Hint(favorites,
         u"Profiles set to Shared give each other their Favorites (only the "
         u"address and title) when they open. Removing a favorite removes it "
         u"from that profile only. Sign-ins, cookies, history, passwords and "
         u"extensions always stay in their own profile.");

    Card* links = Section(column, u"Links from other apps");
    Hint(links, u"While Ramosus is open, a link from another app goes to the "
                u"first rule for its site. Other links open as set in "
                u"General.");
    const std::vector<routing::Rule> rules = LinkRules();
    for (size_t i = 0; i < rules.size(); ++i) {
      if (rule_form_open_ && rule_edit_index_ == static_cast<int>(i)) {
        RuleForm(links, identities);
        continue;
      }
      RuleRow(links, RuleText(identities, rules[i]), i, rules[i]);
    }
    if (rule_form_open_ &&
        (rule_edit_index_ < 0 ||
         static_cast<size_t>(rule_edit_index_) >= rules.size())) {
      RuleForm(links, identities);
    }
    if (!rule_form_open_) {
      links->AddChildView(Buttons([&] {
        std::vector<std::unique_ptr<views::View>> buttons;
        buttons.push_back(TextButton(
            u"Add Rule…", false,
            base::BindRepeating(&SettingsSheet::OpenRuleForm,
                                weak_factory_.GetWeakPtr(), -1)));
        return buttons;
      }()));
    }
  }

  void BuildSites(views::View* column) {
    Card* boosts = Section(column, u"Boosts");
    const std::vector<std::string> sites = ListBoostedSites(profile());
    for (const std::string& host : sites) {
      ListRow(boosts, base::UTF8ToUTF16(host),
              base::BindRepeating(&RemoveBoost, profile(), host));
    }
    if (sites.empty()) {
#if BUILDFLAG(IS_MAC)
      Hint(boosts, u"Boost a site from its tab's menu or with ⇧⌘B.");
#else
      Hint(boosts, u"Boost a site from its tab's menu or with Ctrl+Shift+B.");
#endif
    }

    Card* permissions = Section(column, u"Permissions");
    Hint(permissions, u"Camera, microphone, location, notifications and the "
                      u"rest, for each site.");
    permissions->AddChildView(Buttons([&] {
      std::vector<std::unique_ptr<views::View>> buttons;
      buttons.push_back(TextButton(u"Site Permissions…", false,
                                   Open("chrome://settings/content")));
      return buttons;
    }()));
  }

  void BuildPrivacy(views::View* column) {
    Card* shields = Section(column, u"Shields");
    Field(shields, u"Block ads and trackers",
          Toggle(prefs()->GetBoolean(kShieldsEnabled), BoolPref(kShieldsEnabled)));
    const std::string lists = shields::ShieldsEngine::Get().lists_version();
    Hint(shields, u"Filter lists from uBlock Origin, EasyList, EasyPrivacy and "
                  u"URLhaus, checked on this Mac and updated daily" +
                      (lists.empty() ? std::u16string()
                                     : u" (current: " +
                                           base::UTF8ToUTF16(lists.substr(0, 10)) +
                                           u")") +
                      u". Pages loaded before keep the old setting until "
                      u"reloaded.");
    const std::vector<std::string> off = ShieldsOffSites(profile());
    for (const std::string& site : off) {
      ListRow(shields, u"Off for " + base::UTF8ToUTF16(site),
              base::BindRepeating(&TurnShieldsBackOn,
                                  static_cast<content::BrowserContext*>(profile()),
                                  site));
    }
    if (off.empty()) {
      Hint(shields, u"If a site breaks, turn Shields off for it from its "
                    u"tab's menu or the command bar.");
    }

    Card* tracking = Section(column, u"Tracking");
    Field(tracking, u"Send Do Not Track",
          Toggle(prefs()->GetBoolean(prefs::kEnableDoNotTrack),
                 BoolPref(prefs::kEnableDoNotTrack)));
    Hint(tracking, u"Asks sites not to track you. Pages loaded before keep the "
                   u"old setting until reloaded.");
    const bool block =
        prefs()->GetInteger(prefs::kCookieControlsMode) ==
        static_cast<int>(content_settings::CookieControlsMode::kBlockThirdParty);
    auto set_cookies = [](PrefService* p, bool block) {
      p->SetInteger(
          prefs::kCookieControlsMode,
          static_cast<int>(
              block ? content_settings::CookieControlsMode::kBlockThirdParty
                    : content_settings::CookieControlsMode::kIncognitoOnly));
    };
    Field(tracking, u"Third-party cookies",
          Choice({{u"Allow", base::BindRepeating(set_cookies, prefs(), false)},
                  {u"Block", base::BindRepeating(set_cookies, prefs(), true)}},
                 block ? 1 : 0));
    Hint(tracking, u"Sites embedded in a page can't use their cookies. Some "
                   u"sign-in buttons and comment widgets may stop working.");
    Field(tracking, u"Secure connections",
          Toggle(prefs()->GetBoolean(prefs::kHttpsOnlyModeEnabled),
                 BoolPref(prefs::kHttpsOnlyModeEnabled)));
    Hint(tracking, u"Pages load over HTTPS, and Ramosus asks before opening a "
                   u"site that doesn't support it.");

    Card* components = Section(column, u"Browser components");
    // A setting of the whole browser (local state), as Memory Saver is.
    PrefService* local_state = g_browser_process->local_state();
    Field(components, u"Update from Google",
          Toggle(local_state->GetBoolean(
                     ::prefs::kComponentUpdatesEnabled),
                 base::BindRepeating(
                     [](PrefService* prefs, bool on) {
                       prefs->SetBoolean(::prefs::kComponentUpdatesEnabled, on);
                     },
                     local_state)));
    Hint(components, u"Revoked and trusted certificates, look-alike site "
                     u"warnings, and Widevine for protected video. Checked "
                     u"every few hours, with no ID of yours. Extensions "
                     u"update separately.");

    // D-06 (NEXT_GEN_SPEC 14.4): what Ramosus learns, on this Mac only.
    if ((base::FeatureList::IsEnabled(kRamosusTrails) ||
         base::FeatureList::IsEnabled(kRamosusAutoRules) ||
         base::FeatureList::IsEnabled(kRamosusReflex)) &&
        WorkspaceService::IsEnabledFor(profile())) {
      Card* learning = Section(column, u"Learning");
      const bool learns = LearnsFromUse(profile());
      std::vector<std::pair<std::u16string, base::RepeatingClosure>> on_off;
      on_off.emplace_back(
          u"On", base::BindRepeating(&SetLearnsFromUse, profile(), true));
      on_off.emplace_back(
          u"Off", base::BindRepeating(&SetLearnsFromUse, profile(), false));
      Field(learning, u"Learn from how I use Ramosus (on this Mac only)",
            Choice(std::move(on_off), learns ? 0 : 1));
      Hint(learning, u"Which pages you go between, and which suggestions you "
                     u"take, so it can offer the next step. Never sent "
                     u"anywhere. Not in private windows.");
      learning->AddChildView(Buttons([&] {
        std::vector<std::unique_ptr<views::View>> buttons;
        buttons.push_back(TextButton(
            u"Don't Learn From These Sites…", false,
            base::BindRepeating(
                [](BrowserWindowInterface* b) {
                  PromptForName(
                      b, u"Don't learn from these sites", u"Save",
                      base::UTF8ToUTF16(LearningExcludedSites(b->GetProfile())),
                      base::BindOnce(
                          [](Profile* profile, std::u16string text) {
                            const std::vector<std::string> sites =
                                workspace::ParseExcludedSites(
                                    base::UTF16ToUTF8(text));
                            SetLearningExcludedSites(
                                profile, base::JoinString(sites, ", "));
                          },
                          b->GetProfile()));
                },
                browser())));
        buttons.push_back(TextButton(
            u"Forget Learned Routes and Suggestions", false,
            base::BindRepeating(&ForgetLearning, browser())));
        return buttons;
      }()));
    }

    Card* clear = Section(column, u"Clear browsing data");
    Hint(clear, u"History, cookies, cached files and more, for a time range.");
    clear->AddChildView(Buttons([&] {
      std::vector<std::unique_ptr<views::View>> buttons;
      buttons.push_back(TextButton(u"Clear Browsing Data…", false,
                                   Command(IDC_CLEAR_BROWSING_DATA)));
      buttons.push_back(TextButton(u"More Privacy Settings…", false,
                                   Open("chrome://settings/privacy")));
      return buttons;
    }()));
  }

  // ---- Extensions (owner, 2026-12-15: in Ramosus's style, not Chromium's
  // page; the store one click away).

  // Rebuilds the page when an extension comes, goes or is switched.
  class ExtensionsWatcher : public extensions::ExtensionRegistryObserver {
   public:
    explicit ExtensionsWatcher(base::RepeatingClosure changed)
        : changed_(std::move(changed)) {}
    void Watch(Profile* profile) {
      observation_.Reset();
      observation_.Observe(extensions::ExtensionRegistry::Get(profile));
    }
    void Stop() { observation_.Reset(); }
    void OnExtensionLoaded(content::BrowserContext*,
                           const extensions::Extension*) override {
      changed_.Run();
    }
    void OnExtensionUnloaded(content::BrowserContext*,
                             const extensions::Extension*,
                             extensions::UnloadedExtensionReason) override {
      changed_.Run();
    }
    void OnExtensionUninstalled(content::BrowserContext*,
                                const extensions::Extension*,
                                extensions::UninstallReason) override {
      changed_.Run();
    }

   private:
    base::RepeatingClosure changed_;
    base::ScopedObservation<extensions::ExtensionRegistry,
                            extensions::ExtensionRegistryObserver>
        observation_{this};
  };

  void OnExtensionsChanged() {
    if (category_ == Category::kExtensions) {
      PostRebuild();
    }
  }

  void OnExtensionIcon(const std::string& id, const gfx::Image& image) {
    extension_icons_[id] = image.IsEmpty() ? gfx::ImageSkia()
                                           : *image.ToImageSkia();
    if (category_ == Category::kExtensions) {
      PostRebuild();
    }
  }

  void BuildExtensions(views::View* column) {
    extensions_watcher_.Watch(profile());
    extensions::ExtensionRegistry* registry =
        extensions::ExtensionRegistry::Get(profile());
    std::vector<scoped_refptr<const extensions::Extension>> list;
    for (const auto& extension : registry->GenerateInstalledExtensionsSet(
             extensions::ExtensionRegistry::ENABLED |
             extensions::ExtensionRegistry::DISABLED |
             extensions::ExtensionRegistry::TERMINATED)) {
      if (extensions::ui_util::ShouldDisplayInExtensionSettings(*extension)) {
        list.push_back(extension);
      }
    }
    std::ranges::sort(list, [](const auto& a, const auto& b) {
      return base::i18n::ToLower(base::UTF8ToUTF16(a->name())) <
             base::i18n::ToLower(base::UTF8ToUTF16(b->name()));
    });

    Card* card = Section(column, u"Your extensions");
    if (list.empty()) {
      Hint(card, u"No extensions yet. Ramosus adds them from the Chrome Web "
                 u"Store, as Chrome does.");
    }
    for (const auto& extension : list) {
      const std::string id = extension->id();
      if (!extension_icons_.contains(id)) {
        extension_icons_[id] = gfx::ImageSkia();  // Asked once.
        extensions::ImageLoader::Get(profile())
            ->LoadImageAtEveryScaleFactorAsync(
                extension.get(), gfx::Size(20, 20),
                base::BindOnce(&SettingsSheet::OnExtensionIcon,
                               weak_factory_.GetWeakPtr(), id));
      }
      ExtensionRow(card, *extension, registry->enabled_extensions().Contains(id));
    }
    card->AddChildView(Buttons([&] {
      std::vector<std::unique_ptr<views::View>> buttons;
      buttons.push_back(TextButton(
          u"Get Extensions", true,
          Open("https://chromewebstore.google.com/category/extensions")));
      buttons.push_back(TextButton(u"Advanced", false, Open("chrome://extensions")));
      return buttons;
    }()));
    Card* about = Section(column, u"");
    Hint(about, u"Extensions come from the Chrome Web Store: open it, choose "
                u"one and press Add. Each one sees only what it asks for when "
                u"you add it. Advanced has developer mode and site access.");
  }

  // One extension: its icon, name and what it does, on/off, Options, Remove.
  void ExtensionRow(views::View* card,
                    const extensions::Extension& extension,
                    bool enabled) {
    const std::string id = extension.id();
    auto* row = card->AddChildView(std::make_unique<views::BoxLayoutView>());
    row->SetBetweenChildSpacing(10);
    row->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    row->SetMinimumCrossAxisSize(kSpaceRowMinHeight + 8);
    row->SetInsideBorderInsets(gfx::Insets::VH(kSpaceRowInset, 0));

    auto* icon = row->AddChildView(std::make_unique<views::ImageView>());
    icon->SetImageSize(gfx::Size(20, 20));
    const gfx::ImageSkia& image = extension_icons_[id];
    if (!image.isNull()) {
      icon->SetImage(ui::ImageModel::FromImageSkia(image));
    } else {
      icon->SetImage(ui::ImageModel::FromVectorIcon(LucideIcon("puzzle"),
                                                    Muted(this), 18));
    }
    if (!enabled) {
      icon->SetPaintToLayer();
      icon->layer()->SetFillsBoundsOpaquely(false);
      icon->layer()->SetOpacity(0.45f);
    }

    auto* text = row->AddChildView(std::make_unique<views::BoxLayoutView>());
    text->SetOrientation(views::BoxLayout::Orientation::kVertical);
    text->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);
    row->SetFlexForView(text, 1);
    auto* name = text->AddChildView(std::make_unique<ThemedLabel>(
        base::UTF8ToUTF16(extension.name()), !enabled,
        gfx::Font::Weight::MEDIUM));
    name->SetElideBehavior(gfx::ELIDE_TAIL);
    const std::u16string description =
        base::UTF8ToUTF16(
            extensions::DescriptionInfo::GetDescription(extension));
    if (!description.empty()) {
      auto* what = text->AddChildView(
          std::make_unique<ThemedLabel>(description, true));
      what->SetFontList(UiCaptionFont());
      what->SetElideBehavior(gfx::ELIDE_TAIL);
      what->SetTooltipText(description);
    }

    const bool can_change = !extensions::ExtensionSystem::Get(profile())
                                 ->management_policy()
                                 ->MustRemainEnabled(&extension, nullptr);
    if (extensions::OptionsPageInfo::HasOptionsPage(&extension) && enabled) {
      row->AddChildView(TextButton(
          u"Options", false,
          base::BindRepeating(&SettingsSheet::OpenExtensionOptions,
                              base::Unretained(this), id)));
    }
    if (can_change) {
      row->AddChildView(TextButton(
          u"Remove", false,
          base::BindRepeating(&SettingsSheet::RemoveExtension,
                              base::Unretained(this), id)));
      row->AddChildView(Toggle(
          enabled,
          base::BindRepeating(&SettingsSheet::SetExtensionEnabled,
                              base::Unretained(this), id),
          base::UTF8ToUTF16(extension.name())));
    }
  }

  void SetExtensionEnabled(const std::string& id, bool on) {
    extensions::ExtensionRegistrar* registrar =
        extensions::ExtensionRegistrar::Get(profile());
    if (on) {
      registrar->EnableExtension(id);
    } else {
      registrar->DisableExtension(
          id, {extensions::disable_reason::DISABLE_USER_ACTION});
    }
    PostRebuild();
  }

  void OpenExtensionOptions(const std::string& id) {
    const extensions::Extension* extension =
        extensions::ExtensionRegistry::Get(profile())
            ->enabled_extensions()
            .GetByID(id);
    if (!extension) {
      return;
    }
    BrowserWindowInterface* b = browser();
    close_.Run();
    extensions::ExtensionTabUtil::OpenOptionsPage(extension, b);
  }

  void RemoveExtension(const std::string& id) {
    const extensions::Extension* extension =
        extensions::ExtensionRegistry::Get(profile())->GetInstalledExtension(id);
    if (!extension) {
      return;
    }
    ShowConfirmDialog(
        browser(), u"Remove “" + base::UTF8ToUTF16(extension->name()) + u"”?",
        u"It goes away with everything it kept in Ramosus. You can add it "
        u"again from the Chrome Web Store.",
        u"Remove",
        base::BindOnce(
            [](base::WeakPtr<SettingsSheet> sheet, std::string id) {
              if (!sheet) {
                return;
              }
              std::u16string error;
              extensions::ExtensionRegistrar::Get(sheet->profile())
                  ->UninstallExtension(
                      id, extensions::UNINSTALL_REASON_USER_INITIATED, &error);
              sheet->PostRebuild();
            },
            weak_factory_.GetWeakPtr(), id));
  }

  void BuildPasswords(views::View* column) {
    Card* passwords = Section(column, u"Passwords");
    Field(passwords, u"Offer to save",
          Toggle(prefs()->GetBoolean(
                     password_manager::prefs::kCredentialsEnableService),
                 BoolPref(password_manager::prefs::kCredentialsEnableService)));
    Hint(passwords, u"Ramosus offers to save the passwords you type, and fills "
                    u"them in next time.");
    passwords->AddChildView(Buttons([&] {
      std::vector<std::unique_ptr<views::View>> buttons;
      buttons.push_back(TextButton(u"Open Password Manager", false,
                                   Open("chrome://password-manager/passwords")));
      return buttons;
    }()));
  }

  // ---- Sync.

  // Passes a text field's edits on (the sheet is rebuilt often; what was
  // typed lives in the sheet).
  class FieldController : public views::TextfieldController {
   public:
    explicit FieldController(
        base::RepeatingCallback<void(const std::u16string&)> changed)
        : changed_(std::move(changed)) {}
    void ContentsChanged(views::Textfield* sender,
                         const std::u16string& new_contents) override {
      changed_.Run(new_contents);
    }

   private:
    base::RepeatingCallback<void(const std::u16string&)> changed_;
  };

  std::unique_ptr<views::Textfield> TextField(
      std::u16string* text,
      const std::u16string& placeholder,
      const std::u16string& name) {
    auto field = std::make_unique<views::Textfield>();
    field->SetText(*text);
    field->SetPlaceholderText(placeholder);
    field->SetFontList(UiFont());
    field->SetTextColorId(kColorOmniboxText);
    field->SetPlaceholderTextColorId(kColorOmniboxResultsTextDimmed);
    field->SetBorder(views::CreatePaddedBorder(
        views::CreateRoundedRectBorder(1, kRadiusControl,
                                       Foreground(this, 0x2A)),
        gfx::Insets::VH(3, 7)));
    field->SetBackground(views::CreateRoundedRectBackground(
        IsDark(this) ? SkColorSetA(SK_ColorWHITE, 0x0D) : SK_ColorWHITE,
        kRadiusControl));
    field->SetPreferredSize(gfx::Size(300, 28));
    field->GetViewAccessibility().SetName(name);
    field_controllers_.push_back(std::make_unique<FieldController>(
        base::BindRepeating(
            [](std::u16string* text, const std::u16string& contents) {
              *text = contents;
            },
            base::Unretained(text))));
    field->SetController(field_controllers_.back().get());
    return field;
  }

  void OnSyncStatus() {
    if (category_ == Category::kSync && !sync_busy_) {
      PostRebuild();
    }
  }

  void OnSyncSetUp(std::optional<std::u16string> error) {
    sync_busy_ = false;
    sync_error_ = error.value_or(std::u16string());
    if (!error) {
      sync_secret_.clear();
      // The key of a new server is what the next device needs.
      sync_key_shown_ = !sync_joining_;
    }
    PostRebuild();
  }

  void StartSyncSetup() {
    if (sync_busy_) {
      return;
    }
    sync_busy_ = true;
    sync_error_.clear();
    auto done = base::BindOnce(&SettingsSheet::OnSyncSetUp,
                               weak_factory_.GetWeakPtr());
    const std::string server = base::UTF16ToUTF8(sync_server_);
    const std::string secret = base::UTF16ToUTF8(sync_secret_);
    PostRebuild();
    if (sync_joining_) {
      JoinSync(profile(), server, secret, std::move(done));
    } else {
      SetUpSync(profile(), server, secret, std::move(done));
    }
  }

  static std::u16string SyncStateText(const SyncStatus& status) {
    switch (status.state) {
      case SyncStatus::State::kOff:
        return u"Off";
      case SyncStatus::State::kStarting:
        return u"Starting…";
      case SyncStatus::State::kSyncing:
        return u"Syncing…";
      case SyncStatus::State::kError:
        return status.error;
      case SyncStatus::State::kSynced: {
        // Refreshed at least every minute, as the server answers.
        const base::TimeDelta age = base::Time::Now() - status.last_synced;
        return status.last_synced.is_null() || age < base::Minutes(1)
                   ? u"Up to date"
                   : u"Up to date, synced " +
                         ui::TimeFormat::Simple(ui::TimeFormat::FORMAT_ELAPSED,
                                                ui::TimeFormat::LENGTH_SHORT,
                                                age);
      }
    }
    return std::u16string();
  }

  void BuildSync(views::View* column) {
    const SyncStatus status = GetSyncStatus(profile());
    if (status.state == SyncStatus::State::kOff) {
      Card* sync = Section(column, u"");
      Hint(sync, u"Keep bookmarks, boosts, the theme and these settings the "
                 u"same on your devices, through your own sync server on "
                 u"Tailscale. They are encrypted here first: the server can't "
                 u"read them.");
      Field(sync, u"Server",
            TextField(&sync_server_, u"myserver:8787", u"Sync server"));
      Field(sync, u"This server is",
            Choice({{u"New", base::BindRepeating(
                                 [](bool* joining) { *joining = false; },
                                 base::Unretained(&sync_joining_))},
                    {u"Already set up",
                     base::BindRepeating([](bool* joining) { *joining = true; },
                                         base::Unretained(&sync_joining_))}},
                   sync_joining_ ? 1 : 0));
      if (sync_joining_) {
        Field(sync, u"Sync key",
              TextField(&sync_secret_, u"From Settings > Sync on that device",
                        u"Sync key"));
      } else {
        Field(sync, u"Setup code",
              TextField(&sync_secret_, u"XXXX-XXXX-XXXX-XXXX", u"Setup code"));
        Hint(sync, u"The sync server prints its setup code when it starts, and keeps "
                   u"it in the file setup-code in its data folder.");
      }
      // StartSyncSetup ignores presses while it's connecting.
      sync->AddChildView(Buttons([&] {
        std::vector<std::unique_ptr<views::View>> buttons;
        buttons.push_back(TextButton(
            sync_busy_ ? u"Connecting…"
                       : (sync_joining_ ? u"Join" : u"Set Up Sync"),
            true,
            base::BindRepeating(&SettingsSheet::StartSyncSetup,
                                weak_factory_.GetWeakPtr())));
        return buttons;
      }()));
      if (!sync_error_.empty()) {
        Hint(sync, sync_error_);
      }
      return;
    }

    Card* sync = Section(column, u"");
    Field(sync, u"Server",
          std::make_unique<ThemedLabel>(base::UTF8ToUTF16(status.server),
                                        false));
    auto state = std::make_unique<ThemedLabel>(
        SyncStateText(status), status.state == SyncStatus::State::kSynced);
    state->SetMultiLine(true);
    Field(sync, u"Status", std::move(state));
    Hint(sync, u"Bookmarks, boosts, the theme, links from other apps and "
               u"tab archiving sync. Changes arrive within seconds while "
               u"both devices are on Tailscale.");
    sync->AddChildView(Buttons([&] {
      std::vector<std::unique_ptr<views::View>> buttons;
      buttons.push_back(TextButton(
          u"Sync Now", false,
          Then(base::BindRepeating(&SyncNow, profile()))));
      buttons.push_back(TextButton(
          u"Turn Off Sync", false,
          Then(base::BindRepeating(
              [](Profile* p, bool* shown) {
                *shown = false;
                TurnOffSync(p);
              },
              profile(), base::Unretained(&sync_key_shown_)))));
      return buttons;
    }()));
    Hint(sync, u"Turning sync off keeps your data, here and on the server.");

    // Workspace Sync (NEXT_GEN_SPEC 10.1): off until chosen; Evidence apart.
    if (base::FeatureList::IsEnabled(kRamosusWorkspaceSync) &&
        WorkspaceService::IsEnabledFor(profile())) {
      Card* workspace_sync = Section(column, u"Activities");
      auto toggle = [&](bool on, void (*set)(Profile*, bool)) {
        std::vector<std::pair<std::u16string, base::RepeatingClosure>> options;
        for (bool value : {true, false}) {
          options.emplace_back(
              value ? u"On" : u"Off",
              base::BindRepeating(
                  [](Profile* p, void (*set)(Profile*, bool), bool value) {
                    set(p, value);
                    ReloadSyncSources(p);
                  },
                  profile(), set, value));
        }
        return Choice(std::move(options), on ? 0 : 1);
      };
      Field(workspace_sync, u"Sync Activities, Later and Scenes",
            toggle(SyncsWorkspace(profile()), &SetSyncsWorkspace));
      if (SyncsWorkspace(profile())) {
        Field(workspace_sync, u"Include Evidence",
              toggle(SyncsEvidence(profile()), &SetSyncsEvidence));
      }
      Hint(workspace_sync,
           u"Spaces, Activities and their pages, Later and side-by-side "
           u"layouts, encrypted like everything else. Today, the Archive, "
           u"Rewind and what you learned stay on each device. Tabs open on a "
           u"device are never closed or moved by a change from another. The "
           u"server can see how many items there are, their sizes and when "
           u"they change, but not what they are.");
    }

    Card* device = Section(column, u"Add a device");
    Hint(device, u"On the other device, open Settings > Sync, choose "
                 u"“Already set up”, and enter this server and the sync key.");
    if (sync_key_shown_) {
      auto* key = device->AddChildView(std::make_unique<ThemedLabel>(
          base::UTF8ToUTF16(GetSyncKey(profile())), false,
          gfx::Font::Weight::MEDIUM));
      key->SetSelectable(true);
      key->SetMultiLine(true);
    }
    device->AddChildView(Buttons([&] {
      std::vector<std::unique_ptr<views::View>> buttons;
      buttons.push_back(TextButton(
          sync_key_shown_ ? u"Hide Sync Key" : u"Show Sync Key", false,
          Then(base::BindRepeating([](bool* shown) { *shown = !*shown; },
                                   base::Unretained(&sync_key_shown_)))));
      buttons.push_back(TextButton(
          u"Copy Sync Key", false,
          base::BindRepeating(
              [](Profile* p) {
                ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
                    .WriteText(base::UTF8ToUTF16(GetSyncKey(p)));
              },
              profile())));
      return buttons;
    }()));
    Hint(device, u"The key unlocks everything you sync. Keep it like a "
                 u"password; with it, a device on your tailnet can join.");
  }

  void BuildImport(views::View* column) {
    Card* import = Section(column, u"Import from another browser");
    auto import_from = [](base::WeakPtr<SettingsSheet> sheet,
                          BrowserWindowInterface* b, ImportSource source) {
      if (sheet) {
        sheet->close_.Run();
      }
      ImportTabs(b, source);
    };
    // Only browsers this Mac has are offered (the same probe as onboarding:
    // LaunchServices on macOS, so a leftover profile folder of an uninstalled
    // browser does not count). The buttons start hidden and appear once the
    // background probe answers. Chrome, Safari and the rest go through
    // Chromium's importer, which lists only what it finds.
    std::vector<std::pair<ImportSource, std::unique_ptr<views::ViewTracker>>>
        source_buttons;
    import->AddChildView(Buttons([&] {
      std::vector<std::unique_ptr<views::View>> buttons;
      for (const auto& [label, source] :
           {std::pair{u"Arc", ImportSource::kArc},
            std::pair{u"Zen", ImportSource::kZen},
            std::pair{u"Firefox", ImportSource::kFirefox}}) {
        auto button = TextButton(
            label, false,
            base::BindRepeating(import_from, weak_factory_.GetWeakPtr(),
                                browser(), source));
        button->SetVisible(false);
        source_buttons.emplace_back(
            source, std::make_unique<views::ViewTracker>(button.get()));
        buttons.push_back(std::move(button));
      }
      buttons.push_back(TextButton(u"Chrome and Others…", false,
                                   Command(IDC_IMPORT_SETTINGS)));
      return buttons;
    }()));
    Hint(import, u"Open tabs and the tabs of each Space or workspace join "
                 u"your Spaces; Arc favorites and Zen essentials become "
                 u"favorites. The other browser's files are only read.");
    ProbeImportSources(base::BindOnce(
        [](std::vector<std::pair<ImportSource,
                                 std::unique_ptr<views::ViewTracker>>> buttons,
           SourceStatuses statuses) {
          for (auto& [source, tracker] : buttons) {
            views::View* button = tracker->view();
            if (!button) {
              continue;  // The page was rebuilt or closed meanwhile.
            }
            const SourceStatus status =
                source == ImportSource::kArc   ? statuses.arc
                : source == ImportSource::kZen ? statuses.zen
                                               : statuses.firefox;
            // A blocked one is installed: its button explains how to allow
            // access (ImportTabs shows the Privacy & Security dialog).
            button->SetVisible(status != SourceStatus::kNotFound);
          }
        },
        std::move(source_buttons)));
  }

  void BuildAbout(views::View* column) {
    Card* about = Section(column, u"");
    auto* row = about->AddChildView(std::make_unique<views::BoxLayoutView>());
    row->SetBetweenChildSpacing(12);
    row->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    row->AddChildView(std::make_unique<PaintedButton>(
        views::Button::PressedCallback(), gfx::Size(28, 28),
        base::BindRepeating([](views::Button* b, gfx::Canvas* canvas,
                               bool hovered) {
          // The app's own icon, as in the Dock (ramosus_app_icon.h).
          const gfx::ImageSkia icon = AppIconImage(28);
          if (!icon.isNull()) {
            canvas->DrawImageInt(icon, 0, 0);
            return;
          }
          canvas->DrawImageInt(
              gfx::CreateVectorIcon(LucideIcon("trees"), 28, Primary(b)), 0, 0);
        }),
        u"Ramosus"));
    auto* text = row->AddChildView(std::make_unique<views::BoxLayoutView>());
    text->SetOrientation(views::BoxLayout::Orientation::kVertical);
    text->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStart);
    text->AddChildView(std::make_unique<ThemedLabel>(
        u"Ramosus", false, gfx::Font::Weight::SEMIBOLD));
    text->AddChildView(std::make_unique<ThemedLabel>(
        u"Built on Chromium " +
            base::UTF8ToUTF16(std::string(version_info::GetVersionNumber())), true));

    // In-app updates (ramosus_updater.h), when this build has a feed.
    if (UpdaterAvailable()) {
      Card* updates = Section(column, u"Updates");
      Field(updates, u"Check automatically",
            Toggle(UpdatesCheckedAutomatically(),
                   base::BindRepeating(&SetUpdatesCheckedAutomatically)));
      updates->AddChildView(Buttons([&] {
        std::vector<std::unique_ptr<views::View>> buttons;
        buttons.push_back(TextButton(u"Check for Updates…", false,
                                     base::BindRepeating(&CheckForUpdates)));
        return buttons;
      }()));
      Hint(updates, u"Updates come signed by Ramosus; each one is checked "
                    u"before it is installed.");
    }

    Card* more = Section(column, u"More settings");
    Hint(more, u"Everything Ramosus doesn't show here: languages, downloads, "
               u"accessibility, system and more.");
    more->AddChildView(Buttons([&] {
      std::vector<std::unique_ptr<views::View>> buttons;
      buttons.push_back(TextButton(u"All Settings…", false,
                                   Open("chrome://settings")));
      buttons.push_back(
          TextButton(u"Extensions…", false, Command(IDC_MANAGE_EXTENSIONS)));
      return buttons;
    }()));
  }

  raw_ptr<BrowserView> browser_view_;
  base::RepeatingClosure close_;
  Category category_ = Category::kGeneral;
  raw_ptr<views::BoxLayoutView> header_ = nullptr;
  raw_ptr<ThemedLabel> title_ = nullptr;
  raw_ptr<views::BoxLayoutView> rail_ = nullptr;
  raw_ptr<views::ScrollView> scroll_ = nullptr;
  raw_ptr<CenterColumn> center_ = nullptr;
  shell_integration::DefaultWebClientState default_browser_ =
      shell_integration::UNKNOWN_DEFAULT;
  bool checking_default_browser_ = false;
  bool setting_default_browser_ = false;
  bool default_browser_requested_ = false;
  base::RepeatingTimer default_browser_timer_;
  base::CallbackListSubscription engines_loaded_;
  // Sync's page: what was typed, and the setup in progress.
  std::u16string sync_server_;
  std::u16string sync_secret_;
  bool sync_joining_ = false;
  bool sync_busy_ = false;
  bool sync_key_shown_ = false;
  std::u16string sync_error_;
  std::vector<std::unique_ptr<FieldController>> field_controllers_;
  base::CallbackListSubscription sync_status_;
  // Profiles page (kRamosusIdentities): the rule being added or edited.
  base::CallbackListSubscription identity_links_;
  bool rule_form_open_ = false;
  int rule_edit_index_ = -1;
  std::optional<routing::Rule> rule_edit_original_;
  std::u16string rule_host_;
  std::string rule_profile_;
  std::string rule_space_;
  bool rule_little_ = false;
  std::u16string rule_error_;
  ExtensionsWatcher extensions_watcher_{base::BindRepeating(
      &SettingsSheet::OnExtensionsChanged, base::Unretained(this))};
  // Extension id -> its icon (empty while loading or without one).
  std::map<std::string, gfx::ImageSkia> extension_icons_;
  base::WeakPtrFactory<SettingsSheet> weak_factory_{this};
};

BEGIN_METADATA(SettingsSheet)
END_METADATA

// Keeps the sheet over the page card and closes it on Escape.
class Settings : public ui::EventObserver, public views::ViewObserver {
 public:
  explicit Settings(BrowserView* browser_view) : browser_view_(browser_view) {
    overlay_ = std::make_unique<Overlay>(
        browser_view,
        std::make_unique<SettingsSheet>(
            browser_view,
            base::BindRepeating(&Settings::PostClose, base::Unretained(this))),
        "MoriSettings", Overlay::Layer::kPageSheet);
  }

  // Which category to open on (kGeneral: wherever it was).
  void Show(Category open_on) {
    // One layer at a time: Settings replaces the command bar.
    HideCommandBar(browser_view_->browser());
    if (!open_) {
      open_ = true;
      static_cast<SettingsSheet*>(overlay_->contents())->Open();
      monitor_ = MonitorWindow(this, browser_view_->GetWidget(),
                               {ui::EventType::kKeyPressed});
      if (views::View* card = browser_view_->contents_container()) {
        observation_.AddObservation(card);
      }
      observation_.AddObservation(browser_view_.get());
    }
    if (open_on == Category::kAppearance) {
      static_cast<SettingsSheet*>(overlay_->contents())->ShowAppearance();
    } else if (open_on == Category::kExtensions) {
      static_cast<SettingsSheet*>(overlay_->contents())->ShowExtensions();
    }
    Place();
  }

  void Close() {
    if (!open_) {
      return;
    }
    open_ = false;
    monitor_.reset();
    observation_.RemoveAllObservations();
    static_cast<SettingsSheet*>(overlay_->contents())->Close();
    overlay_->Hide();
    if (content::WebContents* contents = browser_view_->browser()
                                             ->GetTabStripModel()
                                             ->GetActiveWebContents()) {
      contents->Focus();
    }
  }

  // ui::EventObserver:
  void OnEvent(const ui::Event& event) override {
    if (event.IsKeyEvent() &&
        event.AsKeyEvent()->key_code() == ui::VKEY_ESCAPE &&
        IsEventInWindow(event, browser_view_->GetWidget())) {
      PostClose();
    }
  }

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override { Place(); }
  // The card goes before the BrowserView's properties (this) when the
  // window closes.
  void OnViewIsDeleting(views::View* observed_view) override {
    observation_.RemoveObservation(observed_view);
  }

 private:
  // Exactly over the page card (Mori shows settings in the card).
  void Place() {
    views::View* card = browser_view_->contents_container();
    if (!open_ || !card) {
      return;
    }
    overlay_->Show(views::View::ConvertRectToTarget(card, browser_view_,
                                                    card->GetLocalBounds()));
  }

  void PostClose() {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&Settings::Close, weak_factory_.GetWeakPtr()));
  }

  raw_ptr<BrowserView> browser_view_;
  std::unique_ptr<Overlay> overlay_;
  std::unique_ptr<views::EventMonitor> monitor_;
  base::ScopedMultiSourceObservation<views::View, views::ViewObserver>
      observation_{this};
  bool open_ = false;
  base::WeakPtrFactory<Settings> weak_factory_{this};
};

}  // namespace
}  // namespace mori

DEFINE_UI_CLASS_PROPERTY_TYPE(mori::Settings*)

namespace mori {
namespace {
DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(Settings, kSettingsKey)
}  // namespace

namespace {

bool ShowSettingsSheet(BrowserWindowInterface* browser, Category open_on) {
  if (browser->GetType() != BrowserWindowInterface::TYPE_NORMAL) {
    return false;
  }
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  if (!browser_view || !browser_view->GetWidget() ||
      !browser_view->contents_container()) {
    return false;
  }
  Settings* settings = browser_view->GetProperty(kSettingsKey);
  if (!settings) {
    settings = browser_view->SetProperty(
        kSettingsKey, std::make_unique<Settings>(browser_view));
  }
  settings->Show(open_on);
  return true;
}

}  // namespace

bool ShowSettings(BrowserWindowInterface* browser) {
  return ShowSettingsSheet(browser, Category::kGeneral);
}

void ShowThemeSettings(BrowserWindowInterface* browser) {
  ShowSettingsSheet(browser, Category::kAppearance);
}

bool ShowExtensionsSettings(BrowserWindowInterface* browser) {
  return browser && ShowSettingsSheet(browser, Category::kExtensions);
}

void MaybeOpenSettingsFromCommandLine(BrowserWindowInterface* browser) {
  static bool done = false;
  const base::CommandLine* command_line =
      base::CommandLine::ForCurrentProcess();
  if (done || !browser || !command_line->HasSwitch("ramosus-open-settings")) {
    return;
  }
  done = true;
  const std::string category =
      command_line->GetSwitchValueASCII("ramosus-open-settings");
  // After the window is built and shown (this runs while its bar is made).
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> browser,
             std::string category) {
            if (!browser) {
              return;
            }
            ShowSettingsSheet(browser.get(), category == "extensions"
                                                 ? Category::kExtensions
                                                 : Category::kGeneral);
          },
          browser->GetWeakPtr(), category),
      base::Seconds(2));
}

void CloseSettings(BrowserWindowInterface* browser) {
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  if (Settings* settings =
          browser_view ? browser_view->GetProperty(kSettingsKey) : nullptr) {
    settings->Close();
  }
}

}  // namespace mori

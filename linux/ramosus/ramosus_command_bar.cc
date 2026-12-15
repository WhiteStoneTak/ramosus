// Mori's command bar. It lives in a child widget of the browser window (like
// Chromium's find bar), so it floats above the page, and asks Chromium's
// autocomplete for results: what was typed, history, bookmarks, search
// suggestions and open tabs.

#include "chrome/browser/ui/views/ramosus/ramosus_command_bar.h"
#include "chrome/browser/ui/views/ramosus/ramosus_typography.h"
#include "chrome/browser/ui/views/ramosus/ramosus_little.h"

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/no_destructor.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/autocomplete/chrome_autocomplete_provider_client.h"
#include "chrome/browser/autocomplete/chrome_autocomplete_scheme_classifier.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_commands.h"
#include "chrome/browser/ui/views/ramosus/ramosus_page_binding.h"
#include "chrome/browser/ui/views/ramosus/ramosus_trails.h"
#include "chrome/browser/ui/views/ramosus/ramosus_corners.h"
#include "chrome/browser/ui/views/ramosus/ramosus_film.h"
#include "chrome/browser/ui/views/ramosus/ramosus_glass.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_new_tab.h"
#include "chrome/browser/ui/views/ramosus/ramosus_overlay.h"
#include "chrome/browser/ui/views/ramosus/ramosus_settings.h"
#include "chrome/browser/ui/views/ramosus/ramosus_tab_list.h"
#include "chrome/browser/ui/views/ramosus/ramosus_style.h"
#include "chrome/browser/ui/views/theme_copying_widget.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/omnibox/browser/autocomplete_classifier.h"
#include "components/omnibox/browser/autocomplete_controller.h"
#include "components/omnibox/browser/autocomplete_input.h"
#include "components/omnibox/browser/autocomplete_match.h"
#include "components/omnibox/browser/autocomplete_match_type.h"
#include "components/omnibox/browser/autocomplete_result.h"
#include "components/omnibox/browser/favicon_cache.h"
#include "base/task/cancelable_task_tracker.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/class_property.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/text_elider.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/focus/focus_manager.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "components/vector_icons/vector_icons.h"
#include "cc/paint/paint_flags.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/shadow_value.h"
#include "ui/gfx/skia_paint_util.h"
#include "ui/views/layout/flex_layout.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace mori {
namespace {

// Resolve Mori's internal addresses before Chromium's scheme classifier,
// which otherwise treats the unregistered mori:// scheme as a search query.
GURL InternalAddress(std::u16string_view text) {
  text = base::TrimWhitespace(text, base::TRIM_ALL);
  if (!base::StartsWith(text, u"mori://",
                        base::CompareCase::INSENSITIVE_ASCII)) {
    return GURL();
  }
  GURL url("chrome://" + base::UTF16ToUTF8(text.substr(7)));
  return url.is_valid() && url.has_host() ? url : GURL();
}

// Mori's launcher, itself measured from
// Zen's.
constexpr size_t kMaxResults = 10;
constexpr size_t kMaxCommands = 3;
// kRamosusIdentities (PROFILES_SPEC P2b): "Go to" rows for Spaces of every
// loaded Identity, on top of the named commands.
constexpr size_t kMaxSpaceCommands = 3;
// Before anything is typed (Mori): the other tabs, most recent
// first, then pages from history.
constexpr size_t kIdleRows = 8;
constexpr size_t kIdleTabs = 5;
// Zen's floating URL bar.
constexpr float kPanelRadius = kRadiusLauncher;
constexpr int kInputRowHeight = 62;

base::RepeatingClosureList& VisibilityCallbacks() {
  static base::NoDestructor<base::RepeatingClosureList> callbacks;
  return *callbacks;
}
constexpr int kRowHeight = 45;
constexpr int kRowGap = 4;
constexpr int kIconSize = 16;
// Room around the panel for its shadow.
constexpr auto kShadowInsets = gfx::Insets::TLBR(32, 56, 88, 56);

struct BarColors {
  bool dark;
  SkColor panel;
  SkColor border;
  SkColor text;
  SkColor muted;
  SkColor highlight;
  SkColor highlight_text;
  SkColor hairline;
  SkColor chip;
  SkColor field_icon;
};

BarColors ColorsFor(const views::View* view) {
  const SkColor frame =
      view->GetColorProvider()->GetColor(ui::kColorFrameActive);
  const bool dark = color_utils::IsDark(frame);
  BarColors c;
  c.dark = dark;
  // Ramosus: a deep ink glass at night, pearl by day (the film's
  // surfaces); the chosen row is a lens, as the shown tab is.
  if (dark) {
    c.panel = SkColorSetRGB(0x12, 0x16, 0x26);
    c.border = SkColorSetRGB(0x2A, 0x31, 0x4A);
    c.text = SkColorSetRGB(0xF2, 0xF4, 0xF8);
    c.muted = SkColorSetRGB(0x9A, 0xA3, 0xB5);
    c.highlight = SkColorSetRGB(0x24, 0x2A, 0x40);
    c.highlight_text = c.text;
  } else {
    c.panel = SkColorSetRGB(0xFA, 0xFA, 0xFC);
    c.border = SkColorSetRGB(0xD9, 0xD8, 0xE2);
    c.text = SkColorSetRGB(0x1C, 0x1E, 0x24);
    c.muted = SkColorSetRGB(0x6A, 0x6E, 0x7A);
    c.highlight = SkColorSetRGB(0xEC, 0xEB, 0xF4);
    c.highlight_text = c.text;
  }
  c.hairline = color_utils::AlphaBlend(c.text, c.panel, dark ? 0.08f : 0.07f);
  c.chip = color_utils::AlphaBlend(c.text, c.panel, 0.08f);
  c.field_icon = color_utils::AlphaBlend(c.text, c.panel, 0.55f);
  return c;
}

bool IsTabMatch(const AutocompleteMatch& match) {
  return match.type == omnibox::AutocompleteMatchType::kOpenTab ||
         match.has_tab_match.value_or(false);
}

// One result: icon, title, " — source", and "Switch to Tab" for open tabs.
class ResultRow : public views::Button {
  METADATA_HEADER(ResultRow, views::Button)

 public:
  explicit ResultRow(PressedCallback callback)
      : views::Button(std::move(callback)) {
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(0, 12),
        12));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    icon_ = AddChildView(std::make_unique<views::ImageView>());
    icon_->SetImageSize(gfx::Size(kIconSize, kIconSize));

    auto* text = AddChildView(std::make_unique<views::View>());
    text->SetLayoutManager(std::make_unique<views::FlexLayout>())
        ->SetOrientation(views::LayoutOrientation::kHorizontal)
        .SetCrossAxisAlignment(views::LayoutAlignment::kCenter)
        .SetDefault(views::kMarginsKey, gfx::Insets::TLBR(0, 0, 0, 6));
    layout->SetFlexForView(text, 1);
    title_ = text->AddChildView(std::make_unique<views::Label>());
    title_->SetFontList(UiFont(gfx::Font::Weight::SEMIBOLD));
    title_->SetElideBehavior(gfx::ELIDE_TAIL);
    title_->SetProperty(
        views::kFlexBehaviorKey,
        views::FlexSpecification(views::MinimumFlexSizeRule::kScaleToZero,
                                 views::MaximumFlexSizeRule::kPreferred));
    dash_ = text->AddChildView(std::make_unique<views::Label>(u"\u2014"));
    dash_->SetFontList(UiFont(gfx::Font::Weight::NORMAL));
    source_ = text->AddChildView(std::make_unique<views::Label>());
    source_->SetFontList(UiFont(gfx::Font::Weight::NORMAL));
    source_->SetElideBehavior(gfx::ELIDE_TAIL);
    source_->SetMaximumWidthSingleLine(320);

    tab_ = AddChildView(std::make_unique<views::View>());
    auto* tab_layout = tab_->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 8));
    tab_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    tab_label_ = tab_->AddChildView(std::make_unique<views::Label>(u"Switch to Tab"));
    tab_label_->SetFontList(UiFont(gfx::Font::Weight::SEMIBOLD));
    tab_arrow_ = tab_->AddChildView(std::make_unique<views::ImageView>());
    tab_arrow_->SetPreferredSize(gfx::Size(20, 20));

    // A command's shortcut, as Mori's rows show it.
    shortcut_ = AddChildView(std::make_unique<views::Label>());
    shortcut_->SetFontList(UiFont(gfx::Font::Weight::NORMAL));

    SetPreferredSize(gfx::Size(0, kRowHeight));
    SetFocusBehavior(FocusBehavior::NEVER);
  }

  void SetContent(const ui::ImageModel& icon,
                  const std::u16string& title,
                  const std::u16string& source,
                  bool tab,
                  const std::u16string& shortcut,
                  bool accent_icon = false,
                  const std::u16string& address = std::u16string()) {
    SetTooltipText(address);
    icon_model_ = icon;
    accent_icon_ = accent_icon;
    shortcut_->SetText(shortcut);
    shortcut_->SetVisible(!shortcut.empty());
    title_->SetText(title);
    source_->SetText(source);
    dash_->SetVisible(!source.empty());
    source_->SetVisible(!source.empty());
    tab_->SetVisible(tab);
    SetAccessibleName(source.empty() ? title : title + u", " + source);
    ApplyColors();
  }

  void SetHighlighted(bool highlighted) {
    if (highlighted_ == highlighted) {
      return;
    }
    highlighted_ = highlighted;
    ApplyColors();
    SchedulePaint();
  }

  void OnThemeChanged() override {
    views::Button::OnThemeChanged();
    ApplyColors();
  }

  // Under the pointer: a quiet fill, lighter than the chosen row's lens, so a
  // row shows it can be clicked before it is (owner: hovering the ⌘T
  // suggestions showed nothing). The keyboard choice keeps the lens.
  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    ApplyColors();
    SchedulePaint();
  }

  void OnPaintBackground(gfx::Canvas* canvas) override {
    const BarColors c = ColorsFor(this);
    const gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (highlighted_) {
      flags.setColor(c.highlight);
      canvas->DrawRoundRect(bounds, 10, flags);
      PaintGlassRect(canvas, bounds, 10, Glass::kLens, c.dark);
      return;
    }
    if (Hovered()) {
      flags.setColor(HoverColor(c));
      canvas->DrawRoundRect(bounds, 10, flags);
    }
  }

 private:
  void ApplyColors() {
    if (!GetColorProvider()) {
      return;
    }
    const BarColors c = ColorsFor(this);
    const SkColor background =
        highlighted_ ? c.highlight : (Hovered() ? HoverColor(c) : c.panel);
    const SkColor title = highlighted_ ? c.highlight_text : c.text;
    const SkColor secondary =
        highlighted_ ? color_utils::AlphaBlend(c.highlight_text, c.highlight, 0.9f)
                     : c.muted;
    // Labels don't inherit our painted row background. Give readability
    // correction the actual surface, or it turns white selection text grey
    // because it assumes the row is still on the white panel.
    for (views::Label* label :
         {title_, dash_, source_, tab_label_, shortcut_}) {
      label->SetBackgroundColor(background);
    }
    title_->SetEnabledColor(title);
    dash_->SetEnabledColor(secondary);
    source_->SetEnabledColor(secondary);
    tab_label_->SetEnabledColor(secondary);
    shortcut_->SetEnabledColor(secondary);
    tab_arrow_->SetImage(ui::ImageModel::FromVectorIcon(
        vector_icons::kArrowForwardIcon, secondary, 12));
    const SkColor chip = highlighted_
                             ? color_utils::AlphaBlend(title, background, 0.12f)
                             : c.chip;
    tab_arrow_->SetBackground(views::CreateRoundedRectBackground(chip, 4));
    if (icon_model_.IsVectorIcon()) {
      // An accented row's icon is in the primary colour.
      const SkColor accent = c.dark ? kPrimaryDark : kPrimaryLight;
      icon_->SetImage(ui::ImageModel::FromVectorIcon(
          *icon_model_.GetVectorIcon().vector_icon(),
          accent_icon_ && !highlighted_ ? accent : title, kIconSize));
    } else {
      icon_->SetImage(icon_model_);
    }
  }

  bool Hovered() const {
    return GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
  }
  static SkColor HoverColor(const BarColors& c) {
    return color_utils::AlphaBlend(c.text, c.panel, c.dark ? 0.10f : 0.06f);
  }

  bool highlighted_ = false;
  bool accent_icon_ = false;
  ui::ImageModel icon_model_;
  raw_ptr<views::ImageView> icon_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Label> dash_ = nullptr;
  raw_ptr<views::Label> source_ = nullptr;
  raw_ptr<views::View> tab_ = nullptr;
  raw_ptr<views::Label> tab_label_ = nullptr;
  raw_ptr<views::ImageView> tab_arrow_ = nullptr;
  raw_ptr<views::Label> shortcut_ = nullptr;
};

BEGIN_METADATA(ResultRow)
END_METADATA

// The text field closes the bar when it loses focus, e.g. on a click into
// the page, and keeps Tab.
class CommandField : public views::Textfield {
  METADATA_HEADER(CommandField, views::Textfield)

 public:
  explicit CommandField(base::RepeatingClosure on_blur)
      : on_blur_(std::move(on_blur)) {}

  void OnBlur() override {
    views::Textfield::OnBlur();
    on_blur_.Run();
  }

  // Tab moves through the results instead of moving focus (which would
  // close the bar).
  bool SkipDefaultKeyEventProcessing(const ui::KeyEvent& event) override {
    return event.key_code() == ui::VKEY_TAB ||
           views::Textfield::SkipDefaultKeyEventProcessing(event);
  }

 private:
  base::RepeatingClosure on_blur_;
};

BEGIN_METADATA(CommandField)
END_METADATA

class CommandBar : public views::View,
                   public views::TextfieldController,
                   public views::ViewObserver,
                   public AutocompleteController::Observer {
  METADATA_HEADER(CommandBar, views::View)

 public:
  explicit CommandBar(BrowserView* browser_view)
      : browser_view_(browser_view),
        profile_(browser_view->browser()->GetProfile()),
        favicon_cache_(
            FaviconServiceFactory::GetForProfile(
                profile_, ServiceAccessType::EXPLICIT_ACCESS),
            HistoryServiceFactory::GetForProfile(
                profile_, ServiceAccessType::EXPLICIT_ACCESS)) {
    SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical));
    SetBorder(views::CreateEmptyBorder(kShadowInsets));

    // The search field: icon, 17px text.
    auto* input_row = AddChildView(std::make_unique<views::View>());
    auto* input_layout =
        input_row->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal,
            gfx::Insets::VH(0, 20), 14));
    input_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    input_row->SetPreferredSize(gfx::Size(0, kInputRowHeight));
    search_icon_ = input_row->AddChildView(std::make_unique<views::ImageView>());
    search_icon_->SetImageSize(gfx::Size(kIconSize, kIconSize));
    field_ = input_row->AddChildView(std::make_unique<CommandField>(
        base::BindRepeating(&CommandBar::OnFieldBlurred,
                            weak_factory_.GetWeakPtr())));
    input_layout->SetFlexForView(field_, 1);
    field_->SetController(this);
    field_->SetBackgroundEnabled(false);
    field_->SetBorder(nullptr);
    field_->SetPlaceholderText(u"Search or enter address");
    field_->SetFontList(UiFont(gfx::Font::Weight::NORMAL));
    field_->SetTextColorId(kColorOmniboxText);
    field_->SetPlaceholderTextColorId(kColorOmniboxResultsTextDimmed);
    field_->GetViewAccessibility().SetName(u"Command bar");


    // A hairline, then the results.
    hairline_ = AddChildView(std::make_unique<views::View>());
    hairline_->SetPreferredSize(gfx::Size(0, 1));
    results_ = AddChildView(std::make_unique<views::View>());
    results_->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(8), kRowGap));

    controller_ = std::make_unique<AutocompleteController>(
        std::make_unique<ChromeAutocompleteProviderClient>(profile_),
        AutocompleteControllerConfig{
            .provider_types = AutocompleteClassifier::DefaultOmniboxProviders(),
            .unscoped_open_tab_suggestions = true});
    controller_observation_.Observe(controller_.get());
    browser_view_observation_.Observe(browser_view_);
  }

  ~CommandBar() override = default;

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    const BarColors c = ColorsFor(this);
    search_icon_->SetImage(ui::ImageModel::FromVectorIcon(
        vector_icons::kSearchIcon, c.field_icon, kIconSize));
    hairline_->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(0, 10)));
    hairline_->SetBackground(views::CreateSolidBackground(c.hairline));
  }

  // The panel: #181818 (white in light mode) with a 1px edge and Mori's
  // two shadows, a wide soft one and a close one.
  void OnPaintBackground(gfx::Canvas* canvas) override {
    const BarColors c = ColorsFor(this);
    const gfx::RectF panel(GetContentsBounds());
    {
      cc::PaintFlags shadow;
      shadow.setAntiAlias(true);
      shadow.setColor(c.panel);
      shadow.setLooper(gfx::CreateShadowDrawLooper(
          {gfx::ShadowValue(gfx::Vector2d(0, 24), 110,
                            SkColorSetA(SK_ColorBLACK, c.dark ? 64 : 28)),
           gfx::ShadowValue(gfx::Vector2d(0, 4), 14,
                            SkColorSetA(SK_ColorBLACK, c.dark ? 77 : 26))}));
      canvas->DrawRoundRect(panel, kPanelRadius, shadow);
    }
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setColor(c.panel);
    canvas->DrawRoundRect(panel, kPanelRadius, fill);
    cc::PaintFlags edge;
    edge.setAntiAlias(true);
    edge.setStyle(cc::PaintFlags::kStroke_Style);
    edge.setStrokeWidth(1);
    edge.setColor(c.border);
    gfx::RectF edge_rect = panel;
    edge_rect.Inset(0.5f);
    canvas->DrawRoundRect(edge_rect, kPanelRadius - 0.5f, edge);
    // The launcher is a slab of the same glass: light along its top and the
    // colours where it turns.
    PaintGlassRect(canvas, panel, kPanelRadius, Glass::kInset, c.dark);
    {
      gfx::ScopedCanvas scoped(canvas);
      const float scale = canvas->UndoDeviceScaleFactor();
      gfx::RectF pixels = panel;
      pixels.Scale(scale);
      film::PaintSpectralRim(
          canvas,
          SmoothRoundRectPath(gfx::RectFToSkRect(pixels),
                              kPanelRadius * scale),
          c.dark, 0.7f);
    }
  }

  void Show(CommandBarMode mode) {
    mode_ = mode;
    std::u16string text;
    content::WebContents* contents =
        browser_view_->browser()->GetTabStripModel()->GetActiveWebContents();
    if (mode == CommandBarMode::kCurrentTab && contents &&
        !IsNewTabPage(contents->GetVisibleURL())) {
      text = base::UTF8ToUTF16(contents->GetVisibleURL().spec());
    }
    field_->SetText(text);
    field_->SelectAll(false);
    ShowIdle();
    GetWidget()->StackAtTop();
    VisibilityCallbacks().Notify();
    GetWidget()->Show();
    field_->RequestFocus();
  }

  void Hide() {
    if (!GetWidget()->IsVisible()) {
      return;
    }
    controller_->Stop(AutocompleteStopReason::kClobbered);
    GetWidget()->Hide();
    VisibilityCallbacks().Notify();
  }

  // views::TextfieldController:
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& new_contents) override {
    selected_ = 0;
    StartAutocomplete();
  }

  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& key_event) override {
    if (key_event.type() != ui::EventType::kKeyPressed) {
      return false;
    }
    switch (key_event.key_code()) {
      case ui::VKEY_ESCAPE:
        Hide();
        return true;
      case ui::VKEY_RETURN:
        OpenSelected();
        return true;
      case ui::VKEY_DOWN:
        MoveSelection(1);
        return true;
      case ui::VKEY_UP:
        MoveSelection(-1);
        return true;
      // Tab and Shift+Tab move through the results, like the arrows.
      case ui::VKEY_TAB:
        MoveSelection(key_event.IsShiftDown() ? -1 : 1);
        return true;
      default:
        return false;
    }
  }

  // AutocompleteController::Observer:
  void OnResultChanged(AutocompleteController* controller,
                       bool default_match_changed) override {
    RebuildMatches();
    selected_ = std::min(selected_, std::max<int>(0, VisibleMatches() - 1));
    UpdateResults();
    UpdateBounds();
  }

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override {
    if (GetWidget() && GetWidget()->IsVisible()) {
      UpdateBounds();
    }
  }

 private:
  void StartAutocomplete() {
    const std::u16string text(field_->GetText());
    if (InternalAddress(text).is_valid()) {
      controller_->Stop(AutocompleteStopReason::kClobbered);
      history_tracker_.TryCancelAll();
      idle_ = false;
      input_is_url_ = true;
      RebuildMatches();
      UpdateResults();
      UpdateBounds();
      return;
    }
    if (auto* service = TemplateURLServiceFactory::GetForProfile(profile_)) {
      if (const TemplateURL* engine = service->GetDefaultSearchProvider()) {
        engine_name_ = engine->short_name();
      }
    }
    if (text.empty()) {
      ShowIdle();
      return;
    }
    idle_ = false;
    AutocompleteInput input(text, text.size(),
                            metrics::OmniboxEventProto::OTHER,
                            ChromeAutocompleteSchemeClassifier(profile_));
    input.set_prevent_inline_autocomplete(true);
    content::WebContents* contents =
        browser_view_->browser()->GetTabStripModel()->GetActiveWebContents();
    if (mode_ == CommandBarMode::kCurrentTab && contents) {
      input.set_current_url(contents->GetVisibleURL());
    }
    input_is_url_ = input.type() == metrics::OmniboxInputType::URL;
    controller_->Start(input);
  }

  // Nothing typed yet: recent tabs and pages, none highlighted.
  void ShowIdle() {
    controller_->Stop(AutocompleteStopReason::kClobbered);
    history_tracker_.TryCancelAll();
    idle_ = true;
    selected_ = -1;
    commands_.clear();
    matches_.clear();
    BrowserWindowInterface* browser = browser_view_->browser();
    TabStripModel* model = browser->GetTabStripModel();
    std::vector<tabs::TabInterface*> tabs;
    for (int i = 0; i < model->count(); ++i) {
      tabs::TabInterface* tab = model->GetTabAtIndex(i);
      const GURL& url = tab->GetContents()->GetLastCommittedURL();
      if (tab != model->GetActiveTab() && url.SchemeIsHTTPOrHTTPS()) {
        tabs.push_back(tab);
      }
    }
    std::ranges::stable_sort(tabs, [](tabs::TabInterface* a,
                                      tabs::TabInterface* b) {
      return a->GetContents()->GetLastActiveTimeTicks() >
             b->GetContents()->GetLastActiveTimeTicks();
    });
    // Trails (NEXT_GEN_SPEC 9.3): where people go from here, first. One
    // saved for Later reopens with its history.
    trail_saved_.clear();
    if (tabs::TabInterface* active = model->GetActiveTab()) {
      for (const GURL& url : TrailSuggestions(
               browser, active->GetContents()->GetLastCommittedURL())) {
        if (std::optional<std::string> saved = SavedPageForTrail(browser, url)) {
          trail_saved_[url] = *saved;
        }
        std::u16string place =
            base::UTF8ToUTF16(std::string(url.host()) + std::string(url.path()));
        if (place.starts_with(u"www.")) {
          place = place.substr(4);
        }
        AddIdleMatch(omnibox::AutocompleteMatchType::kHistoryUrl, url, place);
      }
    }
    const size_t trail_rows = matches_.size();
    for (tabs::TabInterface* tab : tabs) {
      if (matches_.size() == kIdleTabs + trail_rows) {
        break;
      }
      content::WebContents* contents = tab->GetContents();
      AddIdleMatch(omnibox::AutocompleteMatchType::kOpenTab,
                   contents->GetLastCommittedURL(), contents->GetTitle());
    }
    UpdateResults();
    UpdateBounds();
    if (history::HistoryService* history = HistoryServiceFactory::GetForProfile(
            profile_, ServiceAccessType::EXPLICIT_ACCESS)) {
      history::QueryOptions options;
      options.max_count = kIdleRows * 2;
      options.duplicate_policy = history::QueryOptions::REMOVE_ALL_DUPLICATES;
      history->QueryHistory(u"", options,
                            base::BindOnce(&CommandBar::OnIdleHistory,
                                           weak_factory_.GetWeakPtr()),
                            &history_tracker_);
    }
  }

  void AddIdleMatch(omnibox::AutocompleteMatchType type,
                    const GURL& url,
                    const std::u16string& title) {
    AutocompleteMatch match(nullptr, 0, false, type);
    match.destination_url = url;
    match.contents = base::UTF8ToUTF16(url.spec());
    match.description = title;
    match.transition = ui::PAGE_TRANSITION_TYPED;
    matches_.push_back(std::move(match));
  }

  void OnIdleHistory(history::QueryResults results) {
    if (!idle_) {
      return;
    }
    for (const history::URLResult& result : results) {
      if (matches_.size() == kIdleRows) {
        break;
      }
      const GURL url = result.url();
      const bool listed = std::ranges::any_of(
          matches_, [&](const AutocompleteMatch& m) {
            return m.destination_url == url;
          });
      content::WebContents* contents =
          browser_view_->browser()->GetTabStripModel()->GetActiveWebContents();
      if (listed || !url.SchemeIsHTTPOrHTTPS() ||
          (contents && contents->GetLastCommittedURL() == url)) {
        continue;
      }
      AddIdleMatch(omnibox::AutocompleteMatchType::kHistoryUrl, url, result.title());
    }
    UpdateResults();
    UpdateBounds();
  }

  // Commands come first, then Chromium's suggestions.
  int VisibleMatches() const {
    return static_cast<int>(commands_.size() + matches_.size());
  }

  // The bar's results in display order. When the input looks like an
  // address, the address itself goes first, so Enter loads it rather than
  // searching for it or switching to an open tab on the same site.
  void RebuildMatches() {
    matches_.clear();
    commands_.clear();
    if (field_->GetText().empty()) {
      return;
    }
    const GURL internal_url = InternalAddress(field_->GetText());
    if (internal_url.is_valid()) {
      AutocompleteMatch match(nullptr, 0, true,
                              omnibox::AutocompleteMatchType::kUrlWhatYouTyped);
      match.destination_url = internal_url;
      match.contents = std::u16string(field_->GetText());
      match.description = internal_url.host() == "settings"
                              ? u"Ramosus Settings"
                              : base::UTF8ToUTF16(internal_url.host());
      match.transition = ui::PAGE_TRANSITION_TYPED;
      matches_.push_back(std::move(match));
      return;
    }
    const size_t max_results = kMaxResults;
    if (!input_is_url_) {
      commands_ = MatchCommands(browser_view_->browser(), field_->GetText(),
                                kMaxCommands);
      // Unchanged unless kRamosusIdentities is on.
      commands_ = WithSpaceMatches(browser_view_->browser(), field_->GetText(),
                                   std::move(commands_), kMaxSpaceCommands);
    }
    for (const AutocompleteMatch& match : controller_->result()) {
      if (matches_.size() + commands_.size() == max_results) {
        break;
      }
      if (match.destination_url.is_valid()) {
        matches_.push_back(match);
      }
    }
    // Otherwise Mori's order: the search for what was typed, the search
    // suggestions, then tabs, history and bookmarks.
    if (!input_is_url_) {
      std::ranges::stable_partition(matches_, [](const AutocompleteMatch& m) {
        return m.type == omnibox::AutocompleteMatchType::kSearchWhatYouTyped;
      });
      auto rest = std::ranges::find_if(matches_, [](const AutocompleteMatch& m) {
        return m.type != omnibox::AutocompleteMatchType::kSearchWhatYouTyped;
      });
      std::stable_partition(rest, matches_.end(),
                            [](const AutocompleteMatch& m) {
                              return AutocompleteMatch::IsSearchType(m.type);
                            });
    }
    if (input_is_url_ && !matches_.empty()) {
      auto address = std::ranges::find_if(matches_, [](const auto& m) {
        return m.type == omnibox::AutocompleteMatchType::kUrlWhatYouTyped;
      });
      if (address == matches_.end()) {
        address = std::ranges::find_if(matches_, [](const auto& m) {
          return !IsTabMatch(m) && !AutocompleteMatch::IsSearchType(m.type);
        });
      }
      if (address != matches_.end()) {
        std::rotate(matches_.begin(), address, address + 1);
      }
    }
  }

  void UpdateResults() {
    const int count = VisibleMatches();
    while (static_cast<int>(rows_.size()) < count) {
      const int index = rows_.size();
      rows_.push_back(results_->AddChildView(std::make_unique<ResultRow>(
          base::BindRepeating(&CommandBar::OpenMatch, base::Unretained(this),
                              index))));
    }
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
      ResultRow* row = rows_[i];
      row->SetVisible(i < count);
      if (i >= count) {
        continue;
      }
      row->SetHighlighted(i == selected_);
      if (i < static_cast<int>(commands_.size())) {
        const CommandItem& command = commands_[i];
        row->SetContent(ui::ImageModel::FromVectorIcon(*command.icon),
                        command.title, u"", false, command.shortcut);
        continue;
      }
      const AutocompleteMatch& match = matches_[i - commands_.size()];
      const bool search = AutocompleteMatch::IsSearchType(match.type);
      ui::ImageModel icon = ui::ImageModel::FromVectorIcon(
          match.GetVectorIcon(/*is_bookmark=*/false));
      if (!search) {
        const gfx::Image favicon = favicon_cache_.GetFaviconForPageUrl(
            match.destination_url,
            base::BindOnce(&CommandBar::OnFaviconFetched,
                           weak_factory_.GetWeakPtr()));
        if (!favicon.IsEmpty()) {
          icon = ui::ImageModel::FromImage(favicon);
        }
      }
      // As Mori: a search shows the query (and, for what was typed, the
      // engine); a page shows its title and host.
      std::u16string title;
      std::u16string source;
      if (search) {
        title = match.contents;
        if (match.type == omnibox::AutocompleteMatchType::kSearchWhatYouTyped &&
            !engine_name_.empty()) {
          source = u"Search with " + engine_name_;
        }
      } else {
        std::u16string host = base::UTF8ToUTF16(match.destination_url.host());
        if (host.starts_with(u"www.")) {
          host = host.substr(4);
        }
        title = match.description.empty() ? host : match.description;
        if (title != host) {
          source = host;
        }
      }
      // Hovering a page shows where it goes before it is opened.
      std::u16string address;
      if (!search && match.destination_url.is_valid()) {
        address = base::UTF8ToUTF16(match.destination_url.spec());
      }
      row->SetContent(icon, title, source, IsTabMatch(match), u"",
                      /*accent_icon=*/false, address);
    }
    const bool has_rows = count > 0;
    hairline_->SetVisible(has_rows);
    results_->SetVisible(has_rows);
  }

  void OnFaviconFetched(const gfx::Image& image) { UpdateResults(); }

  void MoveSelection(int delta) {
    const int count = VisibleMatches();
    if (count == 0) {
      return;
    }
    selected_ = selected_ < 0 ? (delta > 0 ? 0 : count - 1)
                              : (selected_ + delta + count) % count;
    UpdateResults();
  }

  void OpenSelected() {
    if (selected_ < 0) {
      Hide();
      return;
    }
    if (VisibleMatches() == 0) {
      if (field_->GetText().empty()) {
        Hide();
      }
      return;
    }
    OpenMatch(selected_);
  }

  void OpenMatch(int index) {
    if (index >= VisibleMatches()) {
      return;
    }
    if (index < static_cast<int>(commands_.size())) {
      base::RepeatingClosure run = commands_[index].run;
      Hide();
      run.Run();
      return;
    }
    AutocompleteMatch match = matches_[index - commands_.size()];
    if (!match.destination_url.is_valid()) {
      return;
    }
    BrowserWindowInterface* browser = browser_view_->browser();
    if (idle_) {
      if (auto saved = trail_saved_.find(match.destination_url);
          saved != trail_saved_.end()) {
        const std::string page_id = saved->second;
        Hide();
        OpenSavedPage(browser, page_id, /*foreground=*/true);
        return;
      }
    }
    const GURL internal_url = InternalAddress(field_->GetText());
    Hide();
    // The root settings address opens Mori's native sheet. Subpages and other
    // internal addresses retain Chromium's full WebUI (permissions, etc.).
    if (internal_url.is_valid() && internal_url.host() == "settings" &&
        internal_url.path() == "/" && !internal_url.has_query() &&
        !internal_url.has_ref() && ShowSettings(browser)) {
      return;
    }
    NavigateParams params(browser, match.destination_url, match.transition);
    const bool switch_to_tab = IsTabMatch(match) && !IsLittleWindow(browser);
    if (switch_to_tab) {
      params.disposition = WindowOpenDisposition::SWITCH_TO_TAB;
    } else if (mode_ == CommandBarMode::kNewTab) {
      params.disposition = WindowOpenDisposition::NEW_FOREGROUND_TAB;
      // New tabs go to the top of the tabs, under the favorites.
      params.tabstrip_index = IndexForNewTab(browser);
    } else {
      params.disposition = WindowOpenDisposition::CURRENT_TAB;
    }
    params.window_action = NavigateParams::WindowAction::kShowWindow;
    Navigate(&params);
  }

  void OnFieldBlurred() {
    // Hiding during a focus change re-enters the focus manager; do it after.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&CommandBar::HideIfUnfocused,
                                  weak_factory_.GetWeakPtr()));
  }

  // Closes the bar when focus moved elsewhere in the window, e.g. into the
  // page. When the window itself loses focus nothing is focused, and the bar
  // stays: the focus manager gives the field its focus back on return.
  void HideIfUnfocused() {
    views::FocusManager* focus_manager = GetFocusManager();
    if (focus_manager && focus_manager->GetFocusedView() &&
        !field_->HasFocus()) {
      Hide();
    }
  }

  void UpdateBounds() {
    if (!GetWidget()) {
      return;
    }
    const gfx::Rect input = CommandBarInputBounds(browser_view_);
    gfx::Rect bounds(input.x() - kShadowInsets.left(),
                     input.y() - kShadowInsets.top(),
                     input.width() + kShadowInsets.width(),
                     GetPreferredSize().height());
    PlaceChildWidget(browser_view_, GetWidget(), bounds);
  }

  raw_ptr<BrowserView> browser_view_;
  raw_ptr<Profile> profile_;
  CommandBarMode mode_ = CommandBarMode::kNewTab;
  FaviconCache favicon_cache_;
  std::unique_ptr<AutocompleteController> controller_;
  raw_ptr<views::ImageView> search_icon_ = nullptr;
  raw_ptr<CommandField> field_ = nullptr;
  raw_ptr<views::View> hairline_ = nullptr;
  raw_ptr<views::View> results_ = nullptr;
  std::u16string engine_name_;
  std::vector<raw_ptr<ResultRow>> rows_;
  std::vector<AutocompleteMatch> matches_;
  std::vector<CommandItem> commands_;
  bool input_is_url_ = false;
  // Nothing typed since the bar opened (or the field was cleared).
  bool idle_ = false;
  // Trail rows that are Later pages: reopened, not loaded again.
  std::map<GURL, std::string> trail_saved_;
  base::CancelableTaskTracker history_tracker_;
  int selected_ = 0;
  base::ScopedObservation<AutocompleteController,
                          AutocompleteController::Observer>
      controller_observation_{this};
  base::ScopedObservation<views::View, views::ViewObserver>
      browser_view_observation_{this};
  base::WeakPtrFactory<CommandBar> weak_factory_{this};
};

BEGIN_METADATA(CommandBar)
END_METADATA

// Owns the command bar's widget. Stored on the BrowserView, so it goes away
// with the window.
class CommandBarHost : public views::WidgetObserver {
 public:
  explicit CommandBarHost(BrowserView* browser_view) {
    views::Widget* parent = browser_view->GetWidget();
    widget_ = std::make_unique<ThemeCopyingWidget>(parent);
    views::Widget::InitParams params(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET,
        views::Widget::InitParams::TYPE_CONTROL);
    params.name = "MoriCommandBar";
    params.parent = parent->GetNativeView();
    params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
    // Like the find bar: the browser window stays active and its focus
    // manager routes keys to the bar. An activatable child takes activation
    // from the window, which clears focus and closes the bar at once.
    params.activatable = views::Widget::InitParams::Activatable::kNo;
    widget_->Init(std::move(params));
    bar_ = widget_->SetContentsView(std::make_unique<CommandBar>(browser_view));
    widget_observation_.Observe(widget_.get());
  }

  ~CommandBarHost() override = default;

  CommandBar* bar() { return bar_; }

  // views::WidgetObserver:
  void OnWidgetDestroying(views::Widget* widget) override {
    bar_ = nullptr;
    widget_observation_.Reset();
  }

 private:
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<CommandBar> bar_ = nullptr;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
};

}  // namespace
}  // namespace mori

DEFINE_UI_CLASS_PROPERTY_TYPE(mori::CommandBarHost*)

namespace mori {
namespace {
DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(CommandBarHost, kCommandBarHostKey)
}  // namespace

bool ShowCommandBar(BrowserWindowInterface* browser, CommandBarMode mode) {
  if (!browser || (browser->GetType() != BrowserWindowInterface::TYPE_NORMAL &&
                   !IsLittleWindow(browser))) {
    return false;
  }
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  if (!browser_view || !browser_view->GetWidget()) {
    return false;
  }
  CommandBarHost* host = browser_view->GetProperty(kCommandBarHostKey);
  if (!host || !host->bar()) {
    host = browser_view->SetProperty(
        kCommandBarHostKey, std::make_unique<CommandBarHost>(browser_view));
  }
  if (!host->bar()) {
    return false;
  }
  // One layer at a time: the bar replaces Settings.
  CloseSettings(browser);
  host->bar()->Show(IsLittleWindow(browser) ? CommandBarMode::kCurrentTab : mode);
  return true;
}

// As Mori: 63% of the window's width (560 to 910px), centred, its top 31.6%
// down the window (at most 296px).
gfx::Rect CommandBarInputBounds(BrowserView* browser_view) {
  gfx::Rect area = browser_view->GetLocalBounds();
  // Ramosus: centred over the page card, not the whole window (the sidebar
  // is beside it), when the card has room for the bar.
  if (views::View* page = browser_view->contents_container();
      page && page->GetVisible()) {
    const gfx::Rect card = views::View::ConvertRectToTarget(
        page, browser_view, page->GetLocalBounds());
    if (card.width() >= 600) {
      area = gfx::Rect(card.x(), area.y(), card.width(), area.height());
    }
  }
  const int width = std::min(
      std::clamp(static_cast<int>(area.width() * 0.63), 560, 910),
      area.width() - 32);
  const int top = std::clamp(static_cast<int>(area.height() * 0.316), 16, 296);
  return gfx::Rect(area.x() + (area.width() - width) / 2, area.y() + top,
                   width, kInputRowHeight);
}

bool IsCommandBarShowing(BrowserWindowInterface* browser) {
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  CommandBarHost* host =
      browser_view ? browser_view->GetProperty(kCommandBarHostKey) : nullptr;
  return host && host->bar() && host->bar()->GetWidget() &&
         host->bar()->GetWidget()->IsVisible();
}

void HideCommandBar(BrowserWindowInterface* browser) {
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  if (CommandBarHost* host =
          browser_view ? browser_view->GetProperty(kCommandBarHostKey)
                       : nullptr;
      host && host->bar()) {
    host->bar()->Hide();
  }
}

base::CallbackListSubscription AddCommandBarVisibilityCallback(
    base::RepeatingClosure callback) {
  return VisibilityCallbacks().Add(std::move(callback));
}

bool OpensCommandBarFromAddressField(BrowserWindowInterface* browser) {
  return browser && browser->GetType() == BrowserWindowInterface::TYPE_NORMAL;
}

}  // namespace mori

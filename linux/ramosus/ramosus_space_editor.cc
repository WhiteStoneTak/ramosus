// Edit Space (ramosus_spaces.h ShowEditSpace): a glass popover with the Space's
// name, a grid of Lucide icons, its light and, with RamosusStudio on, its
// Developer Mode. Every change applies at once.

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/profiles/profile.h"
#include "base/files/file_path.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_avatar_icon_util.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_window.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/ramosus/ramosus_overlay.h"
#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/border.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_film.h"
#include "chrome/browser/ui/views/ramosus/ramosus_glass.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio.h"
#include "chrome/browser/ui/views/ramosus/ramosus_style.h"
#include "chrome/browser/ui/views/ramosus/ramosus_themes.h"
#include "chrome/browser/ui/views/ramosus/ramosus_typography.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/class_property.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace mori {
namespace {

constexpr int kWidth = 300;
constexpr int kPadding = 14;
constexpr int kColumns = 8;
constexpr int kCell = 30;
constexpr int kSwatch = 24;

constexpr const char16_t* kLightNames[] = {u"Violet", u"Blue", u"Teal",
                                           u"Ember",  u"Rose", u"Fern",
                                           u"Amber",  u"Orchid"};
static_assert(std::size(kLightNames) == spaces::kLightCount);

// "graduation-cap" → "Graduation cap".
std::u16string IconLabel(std::string_view icon) {
  std::string label(icon);
  base::ReplaceChars(label, "-", " ", &label);
  if (!label.empty()) {
    label[0] = base::ToUpperASCII(label[0]);
  }
  return base::UTF8ToUTF16(label);
}

// One icon of the grid. The Space's icon sits in a lens.
class IconChoice : public views::Button {
  METADATA_HEADER(IconChoice, views::Button)

 public:
  IconChoice(PressedCallback callback, std::string icon)
      : views::Button(std::move(callback)), icon_(std::move(icon)) {
    SetPreferredSize(gfx::Size(kCell, kCell));
    SetTooltipText(IconLabel(icon_));
    GetViewAccessibility().SetRole(ax::mojom::Role::kRadioButton);
    GetViewAccessibility().SetName(IconLabel(icon_));
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(1), 8);
  }

  const std::string& icon() const { return icon_; }

  void SetSelected(bool selected) {
    selected_ = selected;
    GetViewAccessibility().SetCheckedState(
        selected ? ax::mojom::CheckedState::kTrue
                 : ax::mojom::CheckedState::kFalse);
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    gfx::RectF cell(GetLocalBounds());
    cell.Inset(1);
    const bool dark = IsDark(this);
    if (selected_) {
      PaintGlassRect(canvas, cell, 8, Glass::kLens, dark);
    } else if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(dark ? SkColorSetA(SK_ColorWHITE, 0x14)
                          : SkColorSetA(SK_ColorBLACK, 0x0C));
      canvas->DrawRoundRect(cell, 8, flags);
    }
    constexpr int kIcon = 16;
    gfx::ScopedCanvas scoped(canvas);
    canvas->Translate(
        gfx::Vector2d((width() - kIcon) / 2, (height() - kIcon) / 2));
    gfx::PaintVectorIcon(canvas, LucideIcon(icon_), kIcon,
                         Foreground(this, selected_ ? 0xF5 : 0xA8));
  }

  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  std::string icon_;
  bool selected_ = false;
};

BEGIN_METADATA(IconChoice)
END_METADATA

// One light: a disc of its film; the Space's light is ringed.
class LightSwatch : public views::Button {
  METADATA_HEADER(LightSwatch, views::Button)

 public:
  LightSwatch(PressedCallback callback,
              int light,
              std::u16string name,
              film::Palette palette)
      : views::Button(std::move(callback)),
        light_(light),
        palette_(palette) {
    SetPreferredSize(gfx::Size(kSwatch + 4, kSwatch + 4));
    SetTooltipText(name);
    GetViewAccessibility().SetRole(ax::mojom::Role::kRadioButton);
    GetViewAccessibility().SetName(std::move(name));
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallCircleHighlightPathGenerator(this);
  }

  int light() const { return light_; }

  void SetSelected(bool selected) {
    selected_ = selected;
    GetViewAccessibility().SetCheckedState(
        selected ? ax::mojom::CheckedState::kTrue
                 : ax::mojom::CheckedState::kFalse);
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const gfx::PointF center = gfx::RectF(GetLocalBounds()).CenterPoint();
    const float radius = kSwatch / 2.f - 3;
    const SkPoint points[] = {{center.x() - radius, center.y() - radius},
                              {center.x() + radius, center.y() + radius}};
    const SkColor4f colors[] = {palette_[0], palette_[1], palette_[2],
                                palette_[3]};
    cc::PaintFlags disc;
    disc.setAntiAlias(true);
    disc.setShader(cc::PaintShader::MakeLinearGradient(
        points, colors, nullptr, 4, SkTileMode::kClamp));
    canvas->DrawCircle(center, radius, disc);
    const bool lit =
        GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (selected_ || lit) {
      cc::PaintFlags ring;
      ring.setAntiAlias(true);
      ring.setStyle(cc::PaintFlags::kStroke_Style);
      ring.setStrokeWidth(selected_ ? 2 : 1);
      ring.setColor(Foreground(this, selected_ ? 0xE6 : 0x66));
      canvas->DrawCircle(center, radius + 3.5f, ring);
    }
  }

  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  const int light_;
  const film::Palette palette_;
  bool selected_ = false;
};

BEGIN_METADATA(LightSwatch)
END_METADATA

// ---- Developer Mode (PROFILES_SPEC 4) ---------------------------------------

constexpr char16_t kDeveloperModeTitle[] = u"Developer Mode";
constexpr char16_t kDeveloperModeHint[] =
    u"Shows Ramosus Studio on every site in this Space";
// The switch's track, as Settings draws it (ramosus_settings.cc Toggle).
constexpr int kSwitchWidth = 34;
constexpr int kSwitchHeight = 20;
// SPACING.md: a control is at least a 44pt target, whatever it draws.
constexpr int kSwitchTarget = 44;
// SPACING.md: a hint hugs its row (2 above); label → control 16.
constexpr int kHintGap = 2;
constexpr int kLabelToControl = 16;

// The switch: a 44pt target with Settings' 34x20 track centred in it.
class ModeSwitch : public views::Button {
  METADATA_HEADER(ModeSwitch, views::Button)

 public:
  explicit ModeSwitch(PressedCallback callback)
      : views::Button(std::move(callback)) {
    SetPreferredSize(gfx::Size(kSwitchTarget, kSwitchTarget));
    GetViewAccessibility().SetRole(ax::mojom::Role::kSwitch);
    GetViewAccessibility().SetName(std::u16string(kDeveloperModeTitle));
    GetViewAccessibility().SetDescription(std::u16string(kDeveloperModeHint));
    SetTooltipText(kDeveloperModeHint);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallRoundRectHighlightPathGenerator(
        this,
        gfx::Insets::VH((kSwitchTarget - kSwitchHeight) / 2,
                        (kSwitchTarget - kSwitchWidth) / 2),
        kSwitchHeight / 2);
    SetOn(false);
  }

  bool on() const { return on_; }

  void SetOn(bool on) {
    on_ = on;
    GetViewAccessibility().SetCheckedState(
        on ? ax::mojom::CheckedState::kTrue : ax::mojom::CheckedState::kFalse);
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const gfx::RectF track((width() - kSwitchWidth) / 2.f,
                           (height() - kSwitchHeight) / 2.f, kSwitchWidth,
                           kSwitchHeight);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(on_ ? Primary(this)
                       : Foreground(this, IsDark(this) ? 0x2E : 0x33));
    canvas->DrawRoundRect(track, kSwitchHeight / 2.f, flags);
    // The knob, with a little shadow.
    const gfx::PointF center(
        track.x() + (on_ ? kSwitchWidth - kSwitchHeight / 2.f
                         : kSwitchHeight / 2.f),
        track.y() + kSwitchHeight / 2.f);
    cc::PaintFlags knob;
    knob.setAntiAlias(true);
    knob.setColor(SkColorSetA(SK_ColorBLACK, 0x30));
    canvas->DrawCircle(center + gfx::Vector2dF(0, 0.5f), 8, knob);
    knob.setColor(SK_ColorWHITE);
    canvas->DrawCircle(center, 8, knob);
  }

  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  bool on_ = false;
};

BEGIN_METADATA(ModeSwitch)
END_METADATA

// "Developer Mode", its one-line hint under it, and the switch at the end.
// Shown only while RamosusStudio is on: no switch that does nothing.
class DeveloperModeRow : public views::View {
  METADATA_HEADER(DeveloperModeRow, views::View)

 public:
  explicit DeveloperModeRow(base::RepeatingCallback<void(bool)> changed)
      : changed_(std::move(changed)) {
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets(),
        kLabelToControl));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    auto* text = AddChildView(std::make_unique<views::View>());
    text->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), kHintGap));
    layout->SetFlexForView(text, 1);
    title_ = text->AddChildView(
        std::make_unique<views::Label>(std::u16string(kDeveloperModeTitle)));
    title_->SetFontList(UiFont(gfx::Font::Weight::MEDIUM));
    title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    hint_ = text->AddChildView(
        std::make_unique<views::Label>(std::u16string(kDeveloperModeHint)));
    hint_->SetFontList(UiCaptionFont());
    hint_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    hint_->SetMultiLine(true);
    // The switch carries the name and the hint for VoiceOver.
    title_->GetViewAccessibility().SetIsIgnored(true);
    hint_->GetViewAccessibility().SetIsIgnored(true);
    switch_ = AddChildView(std::make_unique<ModeSwitch>(base::BindRepeating(
        &DeveloperModeRow::Toggle, base::Unretained(this))));
  }

  void SetOn(bool on) { switch_->SetOn(on); }
  bool on() const { return switch_->on(); }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    title_->SetEnabledColor(Foreground(this));
    hint_->SetEnabledColor(Muted(this));
  }

 private:
  void Toggle() {
    switch_->SetOn(!switch_->on());
    changed_.Run(switch_->on());
  }

  base::RepeatingCallback<void(bool)> changed_;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Label> hint_ = nullptr;
  raw_ptr<ModeSwitch> switch_ = nullptr;
};

BEGIN_METADATA(DeveloperModeRow)
END_METADATA

views::Label* AddCaption(views::View* parent, std::u16string text) {
  auto* label = parent->AddChildView(std::make_unique<views::Label>(text));
  label->SetFontList(UiCaptionFont(gfx::Font::Weight::SEMIBOLD));
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  return label;
}

class SpaceEditorView : public views::View, public views::TextfieldController {
  METADATA_HEADER(SpaceEditorView, views::View)

 public:
  // `profile`: whose Space it is (another loaded profile's, from the Space
  // list or the merged bar); null for `browser`'s own.
  SpaceEditorView(BrowserWindowInterface* browser,
                  std::string id,
                  Profile* profile = nullptr)
      : browser_(browser),
        profile_(profile ? profile : browser->GetProfile()),
        id_(std::move(id)) {
    SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(kPadding), 10));
    title_ = AddChildView(std::make_unique<views::Label>(u"Edit Space"));
    title_->SetFontList(UiFont(gfx::Font::Weight::SEMIBOLD));
    title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    name_ = AddChildView(std::make_unique<views::Textfield>());
    name_->SetController(this);
    name_->GetViewAccessibility().SetName(u"Space name");
    name_->SetFontList(UiFont());

    icons_caption_ = AddCaption(this, u"Icon");
    auto* grid = AddChildView(std::make_unique<views::View>());
    grid->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 4));
    views::View* row = nullptr;
    for (size_t i = 0; i < std::size(spaces::kSpaceIcons); ++i) {
      if (i % kColumns == 0) {
        row = grid->AddChildView(std::make_unique<views::View>());
        row->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 3));
      }
      const std::string icon(spaces::kSpaceIcons[i]);
      icons_.push_back(row->AddChildView(std::make_unique<IconChoice>(
          base::BindRepeating(&SpaceEditorView::ChooseIcon,
                              base::Unretained(this), icon),
          icon)));
    }

    lights_caption_ = AddCaption(this, u"Light");
    auto* lights = AddChildView(std::make_unique<views::View>());
    lights->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 2));
    // The window's own light first, then the eight.
    swatches_.push_back(lights->AddChildView(std::make_unique<LightSwatch>(
        base::BindRepeating(&SpaceEditorView::ChooseLight,
                            base::Unretained(this), -1),
        -1, u"Window", film::PaletteForLight(GetTheme(browser_)))));
    for (int i = 0; i < spaces::kLightCount; ++i) {
      swatches_.push_back(lights->AddChildView(std::make_unique<LightSwatch>(
          base::BindRepeating(&SpaceEditorView::ChooseLight,
                              base::Unretained(this), i),
          i, kLightNames[i],
          film::PaletteForLight(kThemeGradients[i]))));
    }

    // Developer Mode, only where Studio exists and with kRamosusIdentities
    // (PROFILES_SPEC 4.1).
    if (studio::StudioEnabled() && IdentitiesEnabled()) {
      mode_caption_ = AddCaption(this, u"Mode");
      developer_ = AddChildView(std::make_unique<DeveloperModeRow>(
          base::BindRepeating(&SpaceEditorView::ChooseDeveloper,
                              base::Unretained(this))));
    }

    subscription_ = AddSpacesChangedCallback(
        profile_,
        base::BindRepeating(&SpaceEditorView::Update, base::Unretained(this)));
    Update();
    if (const SpaceInfo* space = Find()) {
      name_->SetText(space->name);
      name_->SelectAll(false);
    }
  }

  views::Textfield* name_field() { return name_; }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    const SkColor muted = Muted(this);
    icons_caption_->SetEnabledColor(muted);
    lights_caption_->SetEnabledColor(muted);
    if (mode_caption_) {
      mode_caption_->SetEnabledColor(muted);
    }
    title_->SetEnabledColor(Foreground(this));
  }

  // views::TextfieldController:
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& text) override {
    if (!base::TrimWhitespace(text, base::TRIM_ALL).empty()) {
      RenameSpace(profile_, id_, text);
    }
  }

 private:
  const SpaceInfo* Find() {
    spaces_ = ListSpaces(profile_);
    for (const SpaceInfo& space : spaces_) {
      if (space.id == id_) {
        return &space;
      }
    }
    return nullptr;
  }

  void Update() {
    const SpaceInfo* space = Find();
    if (!space) {
      // The Space went away (deleted elsewhere).
      if (GetWidget()) {
        GetWidget()->Close();
      }
      return;
    }
    for (IconChoice* choice : icons_) {
      choice->SetSelected(choice->icon() == space->icon);
    }
    for (LightSwatch* swatch : swatches_) {
      swatch->SetSelected(swatch->light() == space->light);
    }
    if (developer_) {
      developer_->SetOn(space->developer);
    }
  }

  void ChooseIcon(std::string icon) { SetSpaceIcon(profile_, id_, icon); }
  void ChooseLight(int light) { SetSpaceLight(profile_, id_, light); }
  void ChooseDeveloper(bool on) { SetSpaceDeveloper(profile_, id_, on); }

  raw_ptr<BrowserWindowInterface> browser_;
  raw_ptr<Profile> profile_;
  const std::string id_;
  std::vector<SpaceInfo> spaces_;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Textfield> name_ = nullptr;
  raw_ptr<views::Label> icons_caption_ = nullptr;
  raw_ptr<views::Label> lights_caption_ = nullptr;
  raw_ptr<views::Label> mode_caption_ = nullptr;
  raw_ptr<DeveloperModeRow> developer_ = nullptr;
  std::vector<raw_ptr<IconChoice>> icons_;
  std::vector<raw_ptr<LightSwatch>> swatches_;
  base::CallbackListSubscription subscription_;
};

BEGIN_METADATA(SpaceEditorView)
END_METADATA

// The open editor of a window: its delegate and widget (the client owns
// both, as Chromium asks of new bubbles).
class EditorHolder {
 public:
  void Open(std::unique_ptr<views::BubbleDialogDelegate> delegate) {
    Reset();
    delegate_ = std::move(delegate);
    widget_ = views::BubbleDialogDelegate::CreateBubble(
        delegate_.get(),
        base::BindOnce(&EditorHolder::OnClosed, weak_factory_.GetWeakPtr()));
    widget_->Show();
  }

 private:
  void OnClosed(views::Widget::ClosedReason reason) {
    // The widget is still closing; let it finish before letting go.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&EditorHolder::Reset, weak_factory_.GetWeakPtr()));
  }

  void Reset() {
    widget_.reset();
    delegate_.reset();
  }

  std::unique_ptr<views::BubbleDialogDelegate> delegate_;
  std::unique_ptr<views::Widget> widget_;
  base::WeakPtrFactory<EditorHolder> weak_factory_{this};
};

}  // namespace
}  // namespace mori

DEFINE_UI_CLASS_PROPERTY_TYPE(mori::EditorHolder*)

namespace mori {
namespace {
DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(EditorHolder, kEditorHolderKey)
}  // namespace

namespace {

// ---- Create Space (docs/ramosus/PROFILES_SPEC.md) --------------------------

constexpr int kSheetWidth = 420;
constexpr int kSheetPadding = 24;      // Panel edge to its contents.
constexpr int kSheetCaptionGap = 8;    // A caption belongs to its control.
constexpr int kSheetGroupGap = 24;     // Between name, icon, light, accounts.

// Where a new Space's sign-ins come from.
struct AccountsChoice {
  enum class Kind { kThisProfile, kOtherProfile, kNewProfile };
  Kind kind;
  std::u16string title;
  std::u16string detail;
  base::FilePath path;  // kOtherProfile.
};

// One row of the Accounts list: a radio, a title and what it means.
class AccountsRow : public views::Button {
  METADATA_HEADER(AccountsRow, views::Button)

 public:
  AccountsRow(PressedCallback callback, std::u16string title,
              std::u16string detail)
      : views::Button(std::move(callback)),
        title_(std::move(title)),
        detail_(std::move(detail)) {
    SetPreferredSize(gfx::Size(0, 48));
    GetViewAccessibility().SetRole(ax::mojom::Role::kRadioButton);
    GetViewAccessibility().SetName(title_);
    GetViewAccessibility().SetDescription(detail_);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(), 10);
  }

  void SetSelected(bool selected) {
    selected_ = selected;
    GetViewAccessibility().SetCheckedState(
        selected ? ax::mojom::CheckedState::kTrue
                 : ax::mojom::CheckedState::kFalse);
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDark(this);
    const gfx::RectF row(GetLocalBounds());
    if (selected_) {
      PaintGlassRect(canvas, row, 10, Glass::kLens, dark);
    } else if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(dark ? SkColorSetA(SK_ColorWHITE, 0x10)
                          : SkColorSetA(SK_ColorBLACK, 0x08));
      canvas->DrawRoundRect(row, 10, flags);
    }
    // The radio.
    const gfx::PointF dot(12 + 8, height() / 2.f);
    cc::PaintFlags ring;
    ring.setAntiAlias(true);
    ring.setStyle(cc::PaintFlags::kStroke_Style);
    ring.setStrokeWidth(1.5f);
    ring.setColor(Foreground(this, selected_ ? 0xE6 : 0x66));
    canvas->DrawCircle(dot, 7, ring);
    if (selected_) {
      cc::PaintFlags fill;
      fill.setAntiAlias(true);
      fill.setColor(Foreground(this, 0xE6));
      canvas->DrawCircle(dot, 3.5f, fill);
    }
    const int text_x = 12 + 16 + 12;
    const int text_w = std::max(0, width() - text_x - 12);
    canvas->DrawStringRect(title_, UiFont(gfx::Font::Weight::MEDIUM),
                           Foreground(this),
                           gfx::Rect(text_x, 7, text_w, 18));
    canvas->DrawStringRect(detail_, UiCaptionFont(), Muted(this),
                           gfx::Rect(text_x, 25, text_w, 16));
  }

  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  std::u16string title_;
  std::u16string detail_;
  bool selected_ = false;
};

BEGIN_METADATA(AccountsRow)
END_METADATA

// Cancel and Create.
class SheetButton : public views::Button {
  METADATA_HEADER(SheetButton, views::Button)

 public:
  SheetButton(PressedCallback callback, std::u16string label, bool primary)
      : views::Button(std::move(callback)),
        label_(std::move(label)),
        primary_(primary) {
    SetPreferredSize(gfx::Size(
        gfx::GetStringWidth(label_, UiFont(gfx::Font::Weight::MEDIUM)) + 32,
        32));
    GetViewAccessibility().SetName(label_);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(), 8);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool lit = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(primary_ ? Foreground(this, lit ? 0xE6 : 0xF5)
                            : Foreground(this, lit ? 0x1F : 0x12));
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 8, flags);
    const SkColor text =
        primary_ ? (IsDark(this) ? SK_ColorBLACK : SK_ColorWHITE)
                 : Foreground(this);
    canvas->DrawStringRectWithFlags(label_, UiFont(gfx::Font::Weight::MEDIUM),
                                    text, GetLocalBounds(),
                                    gfx::Canvas::TEXT_ALIGN_CENTER);
  }

  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  std::u16string label_;
  const bool primary_;
};

BEGIN_METADATA(SheetButton)
END_METADATA

// The new Space as its chip will look: its light and its icon.
class SpacePreview : public views::View {
  METADATA_HEADER(SpacePreview, views::View)

 public:
  explicit SpacePreview(BrowserWindowInterface* browser) : browser_(browser) {
    SetPreferredSize(gfx::Size(44, 44));
    GetViewAccessibility().SetIsIgnored(true);
  }

  void Set(std::string icon, int light) {
    icon_ = std::move(icon);
    light_ = light;
    SchedulePaint();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const film::Palette palette = film::PaletteForLight(
        light_ >= 0 ? ThemeColors(kThemeGradients[light_])
                    : GetTheme(browser_));
    const gfx::RectF tile(GetLocalBounds());
    const SkPoint points[] = {{0, 0}, {tile.width(), tile.height()}};
    const SkColor4f colors[] = {palette[0], palette[1], palette[2], palette[3]};
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setShader(cc::PaintShader::MakeLinearGradient(
        points, colors, nullptr, 4, SkTileMode::kClamp));
    canvas->DrawRoundRect(tile, 12, flags);
    constexpr int kIcon = 22;
    gfx::ScopedCanvas scoped(canvas);
    canvas->Translate(
        gfx::Vector2d((width() - kIcon) / 2, (height() - kIcon) / 2));
    gfx::PaintVectorIcon(canvas, LucideIcon(icon_), kIcon,
                         SkColorSetA(SK_ColorWHITE, 0xF2));
  }

 private:
  raw_ptr<BrowserWindowInterface> browser_;
  std::string icon_;
  int light_ = -1;
};

BEGIN_METADATA(SpacePreview)
END_METADATA

// Opens a Space in another profile's window: loads or makes the profile,
// opens its window, waits for its Spaces, then creates the Space there.
// Owns itself until done.
class SpaceInProfile {
 public:
  static void Start(std::u16string name, std::string icon, int light,
                    bool developer, std::optional<base::FilePath> path) {
    auto* self = new SpaceInProfile(std::move(name), std::move(icon), light,
                                    developer, !path.has_value());
    if (path) {
      if (!g_browser_process->profile_manager()->LoadProfileByPath(
              *path, /*incognito=*/false,
              base::BindOnce(&SpaceInProfile::OnProfile,
                             self->weak_factory_.GetWeakPtr()))) {
        delete self;
      }
      return;
    }
    ProfileManager::CreateMultiProfileAsync(
        self->name_, profiles::GetPlaceholderAvatarIndex(),
        /*is_hidden=*/false,
        base::BindOnce(&SpaceInProfile::OnProfile,
                       self->weak_factory_.GetWeakPtr()));
  }

 private:
  SpaceInProfile(std::u16string name, std::string icon, int light,
                 bool developer, bool new_profile)
      : name_(std::move(name)),
        icon_(std::move(icon)),
        light_(light),
        developer_(developer),
        new_profile_(new_profile) {}

  void OnProfile(Profile* profile) {
    if (!profile) {
      delete this;
      return;
    }
    profiles::OpenBrowserWindowForProfile(
        base::BindOnce(&SpaceInProfile::OnWindow,
                       weak_factory_.GetWeakPtr()),
        /*always_create=*/false, /*is_new_profile=*/false,
        /*open_command_line_urls=*/false, profile);
  }

  void OnWindow(BrowserWindowInterface* browser) {
    if (!browser) {
      delete this;
      return;
    }
    browser_ = browser->GetWeakPtr();
    if (SpacesReady(browser->GetProfile())) {
      Finish();
      return;
    }
    spaces_ = AddSpacesChangedCallback(
        browser->GetProfile(),
        base::BindRepeating(&SpaceInProfile::OnSpaces,
                            weak_factory_.GetWeakPtr()));
  }

  void OnSpaces() {
    if (browser_ && SpacesReady(browser_->GetProfile())) {
      // Not from inside the Spaces notification.
      spaces_ = {};
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(&SpaceInProfile::Finish, weak_factory_.GetWeakPtr()));
    } else if (!browser_) {
      delete this;
    }
  }

  void Finish() {
    if (BrowserWindowInterface* browser = browser_.get()) {
      CreateSpaceWith(browser, name_, icon_, light_,
                      /*use_lone_space=*/new_profile_, developer_);
    }
    delete this;
  }

  const std::u16string name_;
  const std::string icon_;
  const int light_;
  const bool developer_;
  const bool new_profile_;
  base::WeakPtr<BrowserWindowInterface> browser_;
  base::CallbackListSubscription spaces_;
  base::WeakPtrFactory<SpaceInProfile> weak_factory_{this};
};

// The sheet over the page: a faint scrim and, centred, the glass panel.
class CreateSpaceSheet : public views::View, public views::TextfieldController {
  METADATA_HEADER(CreateSpaceSheet, views::View)

 public:
  CreateSpaceSheet(BrowserWindowInterface* browser, base::OnceClosure close)
      : browser_(browser), close_(std::move(close)) {
    const std::vector<SpaceInfo> spaces = ListSpaces(browser_);
    icon_ = std::string(
        spaces::kSpaceIcons[spaces.size() % std::size(spaces::kSpaceIcons)]);
    BuildChoices();

    panel_ = AddChildView(std::make_unique<views::View>());
    auto* layout = panel_->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical,
        gfx::Insets(kSheetPadding), 0));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    title_ = panel_->AddChildView(std::make_unique<views::Label>(u"New Space"));
    title_->SetFontList(UiFont(gfx::Font::Weight::SEMIBOLD).DeriveWithSizeDelta(2));
    title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    Gap(16);

    // The chip as it will look, beside its name.
    auto* name_row = panel_->AddChildView(std::make_unique<views::View>());
    auto* row_layout =
        name_row->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 12));
    row_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    preview_ = name_row->AddChildView(std::make_unique<SpacePreview>(browser_));
    name_ = name_row->AddChildView(std::make_unique<views::Textfield>());
    row_layout->SetFlexForView(name_, 1);
    name_->SetController(this);
    name_->SetFontList(UiFont(gfx::Font::Weight::MEDIUM).DeriveWithSizeDelta(3));
    name_->SetPlaceholderText(u"Name");
    name_->GetViewAccessibility().SetName(u"Space name");
    name_->SetText(SuggestedSpaceName(browser_->GetProfile()));
    name_->SelectAll(false);
    name_->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(6, 8)));
    name_->SetBackgroundEnabled(false);
    Gap(kSheetGroupGap);

    captions_.push_back(AddCaption(panel_, u"Icon"));
    Gap(kSheetCaptionGap);
    auto* grid = panel_->AddChildView(std::make_unique<views::View>());
    grid->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 4));
    views::View* line = nullptr;
    for (size_t i = 0; i < std::size(spaces::kSpaceIcons); ++i) {
      if (i % kColumns == 0) {
        line = grid->AddChildView(std::make_unique<views::View>());
        line->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 4));
      }
      const std::string icon(spaces::kSpaceIcons[i]);
      icons_.push_back(line->AddChildView(std::make_unique<IconChoice>(
          base::BindRepeating(&CreateSpaceSheet::ChooseIcon,
                              base::Unretained(this), icon),
          icon)));
    }
    Gap(kSheetGroupGap - 8);

    captions_.push_back(AddCaption(panel_, u"Light"));
    Gap(kSheetCaptionGap);
    auto* lights = panel_->AddChildView(std::make_unique<views::View>());
    lights->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 4));
    swatches_.push_back(lights->AddChildView(std::make_unique<LightSwatch>(
        base::BindRepeating(&CreateSpaceSheet::ChooseLight,
                            base::Unretained(this), -1),
        -1, u"Window", film::PaletteForLight(GetTheme(browser_)))));
    for (int i = 0; i < spaces::kLightCount; ++i) {
      swatches_.push_back(lights->AddChildView(std::make_unique<LightSwatch>(
          base::BindRepeating(&CreateSpaceSheet::ChooseLight,
                              base::Unretained(this), i),
          i, kLightNames[i], film::PaletteForLight(kThemeGradients[i]))));
    }
    Gap(kSheetGroupGap);

    // Whose sign-ins, history and extensions the Space uses.
    captions_.push_back(AddCaption(panel_, u"Accounts"));
    Gap(kSheetCaptionGap);
    auto* list = panel_->AddChildView(std::make_unique<views::View>());
    list->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 2));
    for (size_t i = 0; i < choices_.size(); ++i) {
      rows_.push_back(list->AddChildView(std::make_unique<AccountsRow>(
          base::BindRepeating(&CreateSpaceSheet::ChooseAccounts,
                              base::Unretained(this), i),
          choices_[i].title, choices_[i].detail)));
    }
    Gap(kSheetGroupGap);

    // Developer Mode, only where Studio exists and with kRamosusIdentities
    // (PROFILES_SPEC 4.1).
    if (studio::StudioEnabled() && IdentitiesEnabled()) {
      captions_.push_back(AddCaption(panel_, u"Mode"));
      Gap(kSheetCaptionGap);
      developer_row_ = panel_->AddChildView(
          std::make_unique<DeveloperModeRow>(base::BindRepeating(
              &CreateSpaceSheet::ChooseDeveloper, base::Unretained(this))));
      Gap(kSheetGroupGap);
    }

    auto* footer = panel_->AddChildView(std::make_unique<views::View>());
    auto* footer_layout =
        footer->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 8));
    footer_layout->set_main_axis_alignment(
        views::BoxLayout::MainAxisAlignment::kEnd);
    footer->AddChildView(std::make_unique<SheetButton>(
        base::BindRepeating(&CreateSpaceSheet::Cancel, base::Unretained(this)),
        u"Cancel", /*primary=*/false));
    create_ = footer->AddChildView(std::make_unique<SheetButton>(
        base::BindRepeating(&CreateSpaceSheet::Create, base::Unretained(this)),
        u"Create Space", /*primary=*/true));

    AddAccelerator(ui::Accelerator(ui::VKEY_ESCAPE, ui::EF_NONE));
    Update();
  }

  views::Textfield* name_field() { return name_; }

  void Layout(PassKey) override {
    const gfx::Size size(
        std::min(kSheetWidth, std::max(0, width() - 32)),
        panel_->GetHeightForWidth(std::min(kSheetWidth, width() - 32)));
    panel_->SetBounds((width() - size.width()) / 2,
                      std::max(16, (height() - size.height()) / 2),
                      size.width(), size.height());
  }

  void OnPaint(gfx::Canvas* canvas) override {
    // A faint scrim over the page, then the panel's glass.
    canvas->FillRect(GetLocalBounds(),
                     SkColorSetA(SK_ColorBLACK, IsDark(this) ? 0x55 : 0x26));
    PaintPopover(this, canvas, panel_->bounds());
  }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    title_->SetEnabledColor(Foreground(this));
    for (views::Label* caption : captions_) {
      caption->SetEnabledColor(Muted(this));
    }
    name_->SetColor(Foreground(this));
  }

  bool AcceleratorPressed(const ui::Accelerator& accelerator) override {
    Cancel();
    return true;
  }

  // views::TextfieldController:
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& event) override {
    if (event.type() != ui::EventType::kKeyPressed) {
      return false;
    }
    if (event.key_code() == ui::VKEY_RETURN) {
      Create();
      return true;
    }
    if (event.key_code() == ui::VKEY_ESCAPE) {
      Cancel();
      return true;
    }
    return false;
  }
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& text) override {
    Update();
  }

 private:
  void Gap(int height) {
    auto* gap = panel_->AddChildView(std::make_unique<views::View>());
    gap->SetPreferredSize(gfx::Size(0, height));
  }

  void BuildChoices() {
    Profile* profile = browser_->GetProfile();
    ProfileAttributesStorage& storage =
        g_browser_process->profile_manager()->GetProfileAttributesStorage();
    std::u16string this_name = u"this profile";
    if (ProfileAttributesEntry* entry =
            storage.GetProfileAttributesWithPath(profile->GetPath())) {
      this_name = entry->GetName();
    }
    choices_.push_back({AccountsChoice::Kind::kThisProfile,
                        u"Same accounts as " + this_name,
                        u"Signed in as you are here; history and extensions "
                        u"shared",
                        {}});
    for (ProfileAttributesEntry* entry : storage.GetAllProfilesAttributes()) {
      if (entry->GetPath() == profile->GetPath() || entry->IsOmitted()) {
        continue;
      }
      choices_.push_back({AccountsChoice::Kind::kOtherProfile,
                          u"Accounts of " + entry->GetName(),
                          u"Opens in that profile's window",
                          entry->GetPath()});
    }
    choices_.push_back({AccountsChoice::Kind::kNewProfile,
                        u"Separate accounts",
                        u"A new profile: its own sign-ins, history, "
                        u"passwords and extensions",
                        {}});
  }

  void ChooseIcon(std::string icon) {
    icon_ = std::move(icon);
    Update();
  }
  void ChooseLight(int light) {
    light_ = light;
    Update();
  }
  void ChooseAccounts(size_t index) {
    accounts_ = index;
    Update();
  }
  void ChooseDeveloper(bool on) { developer_ = on; }

  void Update() {
    preview_->Set(icon_, light_);
    for (IconChoice* choice : icons_) {
      choice->SetSelected(choice->icon() == icon_);
    }
    for (LightSwatch* swatch : swatches_) {
      swatch->SetSelected(swatch->light() == light_);
    }
    for (size_t i = 0; i < rows_.size(); ++i) {
      rows_[i]->SetSelected(i == accounts_);
    }
    create_->SetEnabled(
        !base::TrimWhitespace(name_->GetText(), base::TRIM_ALL).empty());
  }

  void Create() {
    const std::u16string name(
        base::TrimWhitespace(name_->GetText(), base::TRIM_ALL));
    if (name.empty()) {
      return;
    }
    const AccountsChoice& choice = choices_[accounts_];
    switch (choice.kind) {
      case AccountsChoice::Kind::kThisProfile:
        CreateSpaceWith(browser_, name, icon_, light_,
                        /*use_lone_space=*/false, developer_);
        break;
      case AccountsChoice::Kind::kOtherProfile:
        ShowToast(browser_, u"Opening “" + name + u"” with " + choice.title);
        SpaceInProfile::Start(name, icon_, light_, developer_, choice.path);
        break;
      case AccountsChoice::Kind::kNewProfile:
        ShowToast(browser_, u"Making a profile for “" + name + u"”…");
        SpaceInProfile::Start(name, icon_, light_, developer_,
                              std::nullopt);
        break;
    }
    Cancel();
  }

  void Cancel() {
    if (close_) {
      std::move(close_).Run();
    }
  }

  raw_ptr<BrowserWindowInterface> browser_;
  base::OnceClosure close_;
  std::string icon_;
  int light_ = -1;
  size_t accounts_ = 0;
  // Developer Mode for the new Space (only offered with RamosusStudio on).
  bool developer_ = false;
  std::vector<AccountsChoice> choices_;
  raw_ptr<views::View> panel_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<SpacePreview> preview_ = nullptr;
  raw_ptr<views::Textfield> name_ = nullptr;
  raw_ptr<SheetButton> create_ = nullptr;
  raw_ptr<DeveloperModeRow> developer_row_ = nullptr;
  std::vector<raw_ptr<views::Label>> captions_;
  std::vector<raw_ptr<IconChoice>> icons_;
  std::vector<raw_ptr<LightSwatch>> swatches_;
  std::vector<raw_ptr<AccountsRow>> rows_;
};

BEGIN_METADATA(CreateSpaceSheet)
END_METADATA

// One open sheet per window, over its page card.
class CreateSpaceHost {
 public:
  explicit CreateSpaceHost(BrowserView* browser_view)
      : browser_view_(browser_view) {
    overlay_ = std::make_unique<Overlay>(
        browser_view,
        std::make_unique<CreateSpaceSheet>(
            browser_view->browser(),
            base::BindOnce(&CreateSpaceHost::PostClose,
                           weak_factory_.GetWeakPtr())),
        "RamosusCreateSpace", Overlay::Layer::kPageSheet);
  }

  void Show() {
    views::View* card = browser_view_->contents_container();
    if (!card) {
      return;
    }
    overlay_->Show(views::View::ConvertRectToTarget(card, browser_view_,
                                                    card->GetLocalBounds()));
    if (auto* sheet = static_cast<CreateSpaceSheet*>(overlay_->contents())) {
      sheet->name_field()->RequestFocus();
    }
  }

 private:
  void PostClose() {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&CreateSpaceHost::Close,
                                  weak_factory_.GetWeakPtr()));
  }
  void Close() {
    overlay_->Hide();
    if (content::WebContents* contents = browser_view_->browser()
                                             ->GetTabStripModel()
                                             ->GetActiveWebContents()) {
      contents->Focus();
    }
  }

  raw_ptr<BrowserView> browser_view_;
  std::unique_ptr<Overlay> overlay_;
  base::WeakPtrFactory<CreateSpaceHost> weak_factory_{this};
};

}  // namespace
}  // namespace mori

DEFINE_UI_CLASS_PROPERTY_TYPE(mori::CreateSpaceHost*)

namespace mori {
namespace {
DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(CreateSpaceHost, kCreateSpaceHostKey)
}  // namespace

void ShowCreateSpace(BrowserWindowInterface* browser) {
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  if (!browser_view || !browser_view->GetWidget() ||
      !SpacesReady(browser->GetProfile())) {
    return;
  }
  // A fresh sheet each time (its choices follow the profiles as they are).
  CreateSpaceHost* host = browser_view->SetProperty(
      kCreateSpaceHostKey, std::make_unique<CreateSpaceHost>(browser_view));
  host->Show();
}

void ShowEditSpace(BrowserWindowInterface* browser,
                   const std::string& id,
                   views::View* anchor,
                   Profile* profile) {
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  if (!browser_view || !anchor || !anchor->GetWidget()) {
    return;
  }
  auto delegate = std::make_unique<views::BubbleDialogDelegate>(
      anchor, views::BubbleBorder::LEFT_TOP, views::BubbleBorder::DIALOG_SHADOW,
      /*autosize=*/true);
  delegate->set_margins(gfx::Insets());
  delegate->set_fixed_width(kWidth);
  delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  delegate->SetTitle(u"Edit Space");
  delegate->SetShowTitle(false);
  auto* contents = delegate->SetContentsView(
      std::make_unique<SpaceEditorView>(browser, id, profile));
  delegate->SetInitiallyFocusedView(contents->name_field());
  EditorHolder* holder = browser_view->GetProperty(kEditorHolderKey);
  if (!holder) {
    holder = browser_view->SetProperty(kEditorHolderKey,
                                       std::make_unique<EditorHolder>());
  }
  holder->Open(std::move(delegate));
}

}  // namespace mori

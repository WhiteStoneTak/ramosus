// Edit Space (ramosus_spaces.h ShowEditSpace): a glass popover with the Space's
// name, a grid of Lucide icons and its light. Every change applies at once.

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
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_film.h"
#include "chrome/browser/ui/views/ramosus/ramosus_glass.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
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

views::Label* AddCaption(views::View* parent, std::u16string text) {
  auto* label = parent->AddChildView(std::make_unique<views::Label>(text));
  label->SetFontList(UiCaptionFont(gfx::Font::Weight::SEMIBOLD));
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  return label;
}

class SpaceEditorView : public views::View, public views::TextfieldController {
  METADATA_HEADER(SpaceEditorView, views::View)

 public:
  SpaceEditorView(BrowserWindowInterface* browser, std::string id)
      : browser_(browser), id_(std::move(id)) {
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

    subscription_ = AddSpacesChangedCallback(
        browser_->GetProfile(),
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
    title_->SetEnabledColor(Foreground(this));
  }

  // views::TextfieldController:
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& text) override {
    if (!base::TrimWhitespace(text, base::TRIM_ALL).empty()) {
      RenameSpace(browser_, id_, text);
    }
  }

 private:
  const SpaceInfo* Find() {
    spaces_ = ListSpaces(browser_);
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
  }

  void ChooseIcon(std::string icon) { SetSpaceIcon(browser_, id_, icon); }
  void ChooseLight(int light) { SetSpaceLight(browser_, id_, light); }

  raw_ptr<BrowserWindowInterface> browser_;
  const std::string id_;
  std::vector<SpaceInfo> spaces_;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Textfield> name_ = nullptr;
  raw_ptr<views::Label> icons_caption_ = nullptr;
  raw_ptr<views::Label> lights_caption_ = nullptr;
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

void ShowEditSpace(BrowserWindowInterface* browser,
                   const std::string& id,
                   views::View* anchor) {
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
      std::make_unique<SpaceEditorView>(browser, id));
  delegate->SetInitiallyFocusedView(contents->name_field());
  EditorHolder* holder = browser_view->GetProperty(kEditorHolderKey);
  if (!holder) {
    holder = browser_view->SetProperty(kEditorHolderKey,
                                       std::make_unique<EditorHolder>());
  }
  holder->Open(std::move(delegate));
}

}  // namespace mori

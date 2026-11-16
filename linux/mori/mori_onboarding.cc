#include "chrome/browser/ui/views/mori/mori_onboarding.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/first_run/first_run.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/mori/mori_icons.h"
#include "chrome/browser/ui/views/mori/mori_import.h"
#include "components/constrained_window/constrained_window_views.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkTileMode.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/base/mojom/ui_base_types.mojom.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animator.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/background.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/dialog_delegate.h"

// The welcome is built from layers (each moving part is a View that paints to
// its own layer) and animated with views::AnimationBuilder, so the compositor
// runs the motion: Chromium's docs/ui/animation_builder, ui/compositor
// LayerAnimator, and ui/views/examples/animation_example.cc show the pattern.

namespace mori {

namespace {

constexpr int kWidth = 760;
constexpr int kHeight = 540;
constexpr int kPad = 40;
constexpr int kHorizon = 340;  // where the sea starts, in the introduction

constexpr SkColor kInk = SkColorSetRGB(0x0B, 0x0B, 0x0D);
constexpr SkColor kText = SkColorSetRGB(0xF2, 0xF2, 0xF3);
constexpr SkColor kTextMuted = SkColorSetRGB(0x9A, 0x9B, 0xA0);
constexpr SkColor kGold = SkColorSetRGB(0xF4, 0xC4, 0x3D);

constexpr auto EASE_IN = gfx::Tween::EASE_IN;
constexpr auto EASE_IN_OUT = gfx::Tween::EASE_IN_OUT;
constexpr auto EASE_OUT = gfx::Tween::EASE_OUT;
constexpr auto EASE_OUT_3 = gfx::Tween::EASE_OUT_3;
constexpr auto EASE_OUT_4 = gfx::Tween::EASE_OUT_4;
constexpr auto LINEAR = gfx::Tween::LINEAR;

// `scale` and `degrees` about `center` (the layer's own coordinates), then
// moved by (dx, dy).
gfx::Transform About(const gfx::PointF& center,
                     float scale,
                     float degrees = 0,
                     float dx = 0,
                     float dy = 0) {
  gfx::Transform t;
  t.Translate(dx + center.x(), dy + center.y());
  t.Rotate(degrees);
  t.Scale(scale, scale);
  t.Translate(-center.x(), -center.y());
  return t;
}

// views::AnimationSequenceBlock::At/Then destroy the block they are called on
// and return the new one, so always continue from the returned block.
class Timeline {
 public:
  explicit Timeline(views::AnimationSequenceBlock& first) : block_(&first) {}
  views::AnimationSequenceBlock& At(base::TimeDelta t) {
    block_ = &block_->At(t);
    return *block_;
  }
  views::AnimationSequenceBlock& Then() {
    block_ = &block_->Then();
    return *block_;
  }
  views::AnimationSequenceBlock& First() { return *block_; }

 private:
  raw_ptr<views::AnimationSequenceBlock> block_;
};

// A View that paints to a layer of its own, so it can be animated.
template <typename T>
T* Layered(T* view) {
  view->SetPaintToLayer();
  view->layer()->SetFillsBoundsOpaquely(false);
  return view;
}

// ---- The moving parts of the introduction --------------------------------

// Vertical bands from `top` to `bottom`.
class Sky : public views::View {
  METADATA_HEADER(Sky, views::View)

 public:
  Sky(SkColor top, SkColor middle, SkColor bottom)
      : top_(top), middle_(middle), bottom_(bottom) {}

  void OnPaint(gfx::Canvas* canvas) override {
    auto lerp = [](SkColor a, SkColor b, float t) {
      auto mix = [t](int x, int y) { return static_cast<int>(x + (y - x) * t); };
      return SkColorSetRGB(mix(SkColorGetR(a), SkColorGetR(b)),
                           mix(SkColorGetG(a), SkColorGetG(b)),
                           mix(SkColorGetB(a), SkColorGetB(b)));
    };
    constexpr int kBands = 48;
    for (int i = 0; i < kBands; ++i) {
      const float f = static_cast<float>(i) / (kBands - 1);
      const SkColor c = f < 0.6f ? lerp(top_, middle_, f / 0.6f)
                                 : lerp(middle_, bottom_, (f - 0.6f) / 0.4f);
      const int y0 = height() * i / kBands;
      const int y1 = height() * (i + 1) / kBands + 1;
      canvas->FillRect(gfx::Rect(0, y0, width(), y1 - y0), c);
    }
  }

 private:
  SkColor top_;
  SkColor middle_;
  SkColor bottom_;
};

BEGIN_METADATA(Sky)
END_METADATA

// A disc, or a soft glow fading out from its centre.
class Disc : public views::View {
  METADATA_HEADER(Disc, views::View)

 public:
  Disc(SkColor color, bool glow) : color_(color), glow_(glow) {}

  void OnPaint(gfx::Canvas* canvas) override {
    const gfx::Rect bounds = GetLocalBounds();
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (glow_) {
      const SkColor4f colors[2] = {SkColor4f::FromColor(color_),
                                   SkColor4f::FromColor(SkColorSetA(color_, 0))};
      flags.setShader(cc::PaintShader::MakeRadialGradient(
          SkPoint::Make(bounds.width() / 2.0f, bounds.height() / 2.0f),
          bounds.width() / 2.0f, colors, nullptr, 2, SkTileMode::kClamp));
      canvas->DrawRect(bounds, flags);
    } else {
      flags.setColor(color_);
      canvas->DrawCircle(gfx::PointF(bounds.CenterPoint()),
                         bounds.width() / 2.0f, flags);
    }
  }

 private:
  SkColor color_;
  bool glow_;
};

BEGIN_METADATA(Disc)
END_METADATA

// A bar of one colour (the water's glints, the progress line).
class Bar : public views::View {
  METADATA_HEADER(Bar, views::View)

 public:
  explicit Bar(SkColor color, float radius = 0)
      : color_(color), radius_(radius) {}

  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(color_);
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), radius_, flags);
  }

 private:
  SkColor color_;
  float radius_;
};

BEGIN_METADATA(Bar)
END_METADATA

// A disc with an icon in it, orbiting.
class IconDisc : public views::View {
  METADATA_HEADER(IconDisc, views::View)

 public:
  explicit IconDisc(std::string icon) : icon_(std::move(icon)) {}

  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SkColorSetARGB(0xDD, 0x2A, 0x2C, 0x34));
    canvas->DrawCircle(gfx::PointF(width() / 2.0f, height() / 2.0f),
                       width() / 2.0f, flags);
    canvas->Save();
    canvas->Translate(gfx::Vector2d((width() - 20) / 2, (height() - 20) / 2));
    gfx::PaintVectorIcon(canvas, LucideIcon(icon_), 20, kText);
    canvas->Restore();
  }

 private:
  std::string icon_;
};

BEGIN_METADATA(IconDisc)
END_METADATA

// ---- The choices -----------------------------------------------------------

enum class Choice { kArc, kZen, kFirefox, kOthers };

// One place to bring your things from: a radio row.
class SourceRow : public views::Button {
  METADATA_HEADER(SourceRow, views::Button)

 public:
  SourceRow(PressedCallback callback,
            std::u16string name,
            std::u16string caption,
            std::string icon)
      : views::Button(std::move(callback)),
        name_(std::move(name)),
        caption_(std::move(caption)),
        icon_(std::move(icon)) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    GetViewAccessibility().SetRole(ax::mojom::Role::kRadioButton);
    UpdateAccessibility();
  }

  void SetSelected(bool selected) {
    selected_ = selected;
    UpdateAccessibility();
    SchedulePaint();
  }

  void SetCaption(std::u16string caption, bool muted) {
    caption_ = std::move(caption);
    muted_ = muted;
    UpdateAccessibility();
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setColor(selected_ ? SkColorSetARGB(0x2E, 0xFF, 0xFF, 0xFF)
                            : (GetState() == STATE_HOVERED
                                   ? SkColorSetARGB(0x1C, 0xFF, 0xFF, 0xFF)
                                   : SkColorSetARGB(0x0F, 0xFF, 0xFF, 0xFF)));
    canvas->DrawRoundRect(bounds, 12, fill);
    cc::PaintFlags line;
    line.setAntiAlias(true);
    line.setStyle(cc::PaintFlags::kStroke_Style);
    line.setStrokeWidth(1);
    line.setColor(selected_ ? SkColorSetARGB(0x99, 0xFF, 0xFF, 0xFF)
                            : SkColorSetARGB(0x26, 0xFF, 0xFF, 0xFF));
    canvas->DrawRoundRect(bounds, 12, line);

    canvas->Save();
    canvas->Translate(gfx::Vector2d(16, (height() - 20) / 2));
    gfx::PaintVectorIcon(canvas, LucideIcon(icon_), 20,
                         muted_ ? kTextMuted : kText);
    canvas->Restore();
    const gfx::FontList title = gfx::FontList().DeriveWithSizeDelta(2).Derive(
        0, gfx::Font::NORMAL, gfx::Font::Weight::SEMIBOLD);
    const gfx::FontList small = gfx::FontList().DeriveWithSizeDelta(-1);
    canvas->DrawStringRectWithFlags(
        name_, title, muted_ ? kTextMuted : kText,
        gfx::Rect(52, 8, width() - 100, 20), gfx::Canvas::TEXT_ALIGN_LEFT);
    canvas->DrawStringRectWithFlags(caption_, small, kTextMuted,
                                    gfx::Rect(52, 28, width() - 100, 16),
                                    gfx::Canvas::TEXT_ALIGN_LEFT);
    const gfx::PointF center(width() - 26.0f, height() / 2.0f);
    cc::PaintFlags ring;
    ring.setAntiAlias(true);
    ring.setStyle(cc::PaintFlags::kStroke_Style);
    ring.setStrokeWidth(1.5f);
    ring.setColor(selected_ ? kText : SkColorSetARGB(0x80, 0xFF, 0xFF, 0xFF));
    canvas->DrawCircle(center, 9, ring);
    if (selected_) {
      cc::PaintFlags dot;
      dot.setAntiAlias(true);
      dot.setColor(kText);
      canvas->DrawCircle(center, 5, dot);
    }
  }

 private:
  void UpdateAccessibility() {
    GetViewAccessibility().SetName(name_ + u", " + caption_);
    GetViewAccessibility().SetCheckedState(
        selected_ ? ax::mojom::CheckedState::kTrue
                  : ax::mojom::CheckedState::kFalse);
  }

  std::u16string name_;
  std::u16string caption_;
  std::string icon_;
  bool selected_ = false;
  bool muted_ = false;
};

BEGIN_METADATA(SourceRow)
END_METADATA

std::u16string CaptionFor(SourceStatus status, const char16_t* what) {
  switch (status) {
    case SourceStatus::kAvailable:
      return what;
    case SourceStatus::kBlocked:
      return u"Found. macOS will ask for your permission";
    case SourceStatus::kNotFound:
      return u"Not found on this Mac";
  }
  return what;
}

views::Label* MakeLabel(views::View* parent,
                        const std::u16string& text,
                        int size_delta,
                        gfx::Font::Weight weight,
                        SkColor color) {
  auto* label = parent->AddChildView(std::make_unique<views::Label>(text));
  label->SetFontList(gfx::FontList().DeriveWithSizeDelta(size_delta).Derive(
      0, gfx::Font::NORMAL, weight));
  label->SetEnabledColor(color);
  label->SetAutoColorReadabilityEnabled(false);
  label->SetSubpixelRenderingEnabled(false);
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  return label;
}

class OnboardingView : public views::View {
  METADATA_HEADER(OnboardingView, views::View)

 public:
  OnboardingView(base::WeakPtr<BrowserWindowInterface> browser, bool intro)
      : browser_(std::move(browser)) {
    SetPreferredSize(gfx::Size(kWidth, kHeight));
    SetFocusBehavior(FocusBehavior::ALWAYS);
    GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);
    GetViewAccessibility().SetName(u"Welcome to Ramosus");
    const bool still = gfx::Animation::PrefersReducedMotion();
    BuildChoices();
    if (intro && !still) {
      BuildIntro();
    }
    ProbeImportSources(base::BindOnce(&OnboardingView::GotStatuses,
                                      weak_factory_.GetWeakPtr()));
    if (intro_ && !still) {
      PlayIntro();
    } else {
      step_ = Step::kBring;
      if (!still) {
        PlayChoicesEntrance(/*delay=*/base::TimeDelta());
      }
      PlayOrbit();
    }
  }

  void AddedToWidget() override {
    views::View::AddedToWidget();
    AddAccelerator(ui::Accelerator(ui::VKEY_RETURN, ui::EF_NONE));
    AddAccelerator(ui::Accelerator(ui::VKEY_ESCAPE, ui::EF_NONE));
  }

  bool AcceleratorPressed(const ui::Accelerator& accelerator) override {
    if (accelerator.key_code() == ui::VKEY_ESCAPE) {
      StartFresh();
    } else if (step_ == Step::kIntro) {
      SkipIntro();
    } else {
      Continue();
    }
    return true;
  }

 private:
  enum class Step { kIntro, kBring };

  // ---- Building --------------------------------------------------------

  void BuildChoices() {
    choices_ = Layered(AddChildView(std::make_unique<views::View>()));
    choices_->SetBounds(0, 0, kWidth, kHeight);
    choices_->SetBackground(views::CreateSolidBackground(kInk));
    choices_->layer()->SetFillsBoundsOpaquely(true);

    progress_ = Layered(
        choices_->AddChildView(std::make_unique<Bar>(kGold, 2)));
    progress_->SetBounds(kPad, 34, 150, 4);

    title_ = MakeLabel(choices_, u"Bring your stuff with you", 12,
                       gfx::Font::Weight::MEDIUM, kText);
    title_->SetBounds(kPad, 56, 440, 40);
    Layered(title_.get());
    body_ = MakeLabel(
        choices_,
        u"Pick where you are coming from. Your tabs, Spaces and bookmarks "
        u"come with you; nothing in the old browser is changed.",
        1, gfx::Font::Weight::NORMAL, kTextMuted);
    body_->SetMultiLine(true);
    body_->SetBounds(kPad, 98, 420, 66);
    Layered(body_.get());

    struct Spec {
      Choice choice;
      const char16_t* name;
      const char16_t* caption;
      const char* icon;
    };
    const Spec specs[] = {
        {Choice::kArc, u"Arc", u"Looking...", "layers"},
        {Choice::kZen, u"Zen", u"Looking...", "layers"},
        {Choice::kFirefox, u"Firefox", u"Looking...", "layers"},
        {Choice::kOthers, u"Chrome, Safari and others",
         u"Bookmarks, history and passwords", "bookmark"},
    };
    int y = 184;
    for (const Spec& spec : specs) {
      auto* row = Layered(choices_->AddChildView(std::make_unique<SourceRow>(
          base::BindRepeating(&OnboardingView::SelectByUser,
                              base::Unretained(this), spec.choice),
          spec.name, spec.caption, spec.icon)));
      row->SetBounds(kPad, y, 410, 52);
      y += 62;
      rows_.push_back(row);
      choices_list_.push_back(spec.choice);
    }

    start_fresh_ = Layered(
        choices_->AddChildView(std::make_unique<views::MdTextButton>(
            base::BindRepeating(&OnboardingView::StartFresh,
                                base::Unretained(this)),
            u"Start Fresh")));
    start_fresh_->SetStyle(ui::ButtonStyle::kText);
    start_fresh_->SetFocusBehavior(FocusBehavior::ALWAYS);
    start_fresh_->SetBounds(kPad, kHeight - 74, 130, 40);
    continue_ = Layered(
        choices_->AddChildView(std::make_unique<views::MdTextButton>(
            base::BindRepeating(&OnboardingView::Continue,
                                base::Unretained(this)),
            u"Continue")));
    continue_->SetStyle(ui::ButtonStyle::kProminent);
    continue_->SetFocusBehavior(FocusBehavior::ALWAYS);
    continue_->SetBounds(kPad + 140, kHeight - 74, 270, 40);

    // The orbit: a glow, an orb and four things circling it.
    orbit_center_ = gfx::PointF(kWidth - 150.0f, kHeight / 2.0f - 10);
    orbit_ = Layered(choices_->AddChildView(std::make_unique<views::View>()));
    orbit_->SetBounds(static_cast<int>(orbit_center_.x()) - 130,
                      static_cast<int>(orbit_center_.y()) - 130, 260, 260);
    const gfx::PointF mid(130, 130);
    orb_glow_ = Layered(orbit_->AddChildView(
        std::make_unique<Disc>(SkColorSetARGB(0x70, 0xFF, 0xE4, 0xA8), true)));
    orb_glow_->SetBounds(0, 0, 260, 260);
    orb_ = Layered(orbit_->AddChildView(
        std::make_unique<Disc>(SkColorSetRGB(0xFF, 0xF4, 0xDC), false)));
    orb_->SetBounds(130 - 34, 130 - 34, 68, 68);
    discs_group_ = Layered(orbit_->AddChildView(std::make_unique<views::View>()));
    discs_group_->SetBounds(0, 0, 260, 260);
    const char* icons[] = {"bookmark", "clock", "puzzle", "folder"};
    for (int i = 0; i < 4; ++i) {
      const float angle = i * 1.5708f;
      auto* disc = Layered(
          discs_group_->AddChildView(std::make_unique<IconDisc>(icons[i])));
      disc->SetBounds(static_cast<int>(mid.x() + std::cos(angle) * 96) - 20,
                      static_cast<int>(mid.y() + std::sin(angle) * 96) - 20, 40,
                      40);
      discs_.push_back(disc);
    }
    Select(Choice::kOthers);
  }

  void BuildIntro() {
    intro_ = Layered(AddChildView(std::make_unique<views::View>()));
    intro_->SetBounds(0, 0, kWidth, kHeight);
    intro_->layer()->SetMasksToBounds(true);
    // Everything that moves with the camera is in `scene_`.
    scene_ = Layered(intro_->AddChildView(std::make_unique<views::View>()));
    scene_->SetBounds(-30, -20, kWidth + 60, kHeight + 40);
    scene_center_ = gfx::PointF(scene_->width() / 2.0f, scene_->height() / 2.0f);
    const int w = scene_->width();
    const int h = scene_->height();
    const int horizon = kHorizon + 20;

    night_ = Layered(scene_->AddChildView(std::make_unique<Sky>(
        SkColorSetRGB(0x04, 0x05, 0x0A), SkColorSetRGB(0x0A, 0x0D, 0x18),
        SkColorSetRGB(0x14, 0x16, 0x22))));
    night_->SetBounds(0, 0, w, horizon);
    dawn_ = Layered(scene_->AddChildView(std::make_unique<Sky>(
        SkColorSetRGB(0x16, 0x1E, 0x38), SkColorSetRGB(0x62, 0x72, 0x92),
        SkColorSetRGB(0xF6, 0xB0, 0x62))));
    dawn_->SetBounds(0, 0, w, horizon);
    dawn_->layer()->SetOpacity(0);
    // Stars: they twinkle, then the day takes them.
    stars_group_ = Layered(scene_->AddChildView(std::make_unique<views::View>()));
    stars_group_->SetBounds(0, 0, w, horizon);
    constexpr int kStars[][3] = {{80, 40, 3},  {180, 90, 2},  {260, 30, 2},
                                 {340, 70, 3}, {430, 36, 2},  {520, 100, 2},
                                 {610, 50, 3}, {690, 86, 2},  {120, 140, 2},
                                 {300, 150, 2}, {560, 160, 2}, {660, 28, 2}};
    for (const auto& s : kStars) {
      auto* star = Layered(stars_group_->AddChildView(
          std::make_unique<Disc>(SkColorSetRGB(0xFF, 0xFF, 0xFF), false)));
      star->SetBounds(s[0] + 30, s[1] + 20, s[2], s[2]);
      star->layer()->SetOpacity(0.2f);
      stars_.push_back(star);
    }
    // The sun: a wide glow and a disc, starting below the sea.
    sun_center_ = gfx::PointF(w / 2.0f, horizon - 44.0f);
    sun_glow_ = Layered(scene_->AddChildView(std::make_unique<Disc>(
        SkColorSetARGB(0xA0, 0xFF, 0xD9, 0x9A), true)));
    sun_glow_->SetBounds(static_cast<int>(sun_center_.x()) - 260,
                         static_cast<int>(sun_center_.y()) - 260, 520, 520);
    sun_ = Layered(scene_->AddChildView(
        std::make_unique<Disc>(SkColorSetRGB(0xFF, 0xF5, 0xDE), false)));
    sun_->SetBounds(static_cast<int>(sun_center_.x()) - 44,
                    static_cast<int>(sun_center_.y()) - 44, 88, 88);
    // Sea, drawn over the lower part of the sun.
    sea_ = Layered(scene_->AddChildView(std::make_unique<Sky>(
        SkColorSetRGB(0x16, 0x22, 0x3A), SkColorSetRGB(0x0C, 0x14, 0x26),
        SkColorSetRGB(0x06, 0x09, 0x12))));
    sea_->SetBounds(0, horizon, w, h - horizon);
    // Glints on the water.
    for (int i = 0; i < 7; ++i) {
      const int bar_w = 150 - i * 17;
      auto* glint = Layered(scene_->AddChildView(
          std::make_unique<Bar>(SkColorSetARGB(0xC0, 0xFF, 0xE4, 0xA8), 1.5f)));
      glint->SetBounds(static_cast<int>(sun_center_.x()) - bar_w / 2,
                       horizon + 10 + i * 14, bar_w, 3);
      glint->layer()->SetOpacity(0);
      glints_.push_back(glint);
    }
    // The name, over everything.
    intro_title_ = MakeLabel(intro_, u"Ramosus", 30, gfx::Font::Weight::LIGHT,
                             SK_ColorWHITE);
    intro_title_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    intro_title_->SetBounds(0, 70, kWidth, 52);
    Layered(intro_title_.get());
    intro_title_->layer()->SetOpacity(0);
    intro_sub_ = MakeLabel(intro_, u"A calmer way to browse", 2,
                           gfx::Font::Weight::NORMAL,
                           SkColorSetARGB(0xD2, 0xFF, 0xFF, 0xFF));
    intro_sub_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    intro_sub_->SetBounds(0, 126, kWidth, 24);
    Layered(intro_sub_.get());
    intro_sub_->layer()->SetOpacity(0);

    skip_ = intro_->AddChildView(std::make_unique<views::LabelButton>(
        base::BindRepeating(&OnboardingView::SkipIntro,
                            base::Unretained(this)),
        u"Skip Intro"));
    skip_->SetEnabledTextColors(SkColorSetARGB(0xCC, 0xFF, 0xFF, 0xFF));
    skip_->SetFocusBehavior(FocusBehavior::ALWAYS);
    skip_->SetBounds(kWidth - 150, kHeight - 52, 120, 32);

    // The choices wait behind it.
    choices_->layer()->SetOpacity(0);
    step_ = Step::kIntro;
  }

  // ---- Motion ------------------------------------------------------------

  void PlayIntro() {
    using base::Milliseconds;
    // The sun starts below the sea and climbs.
    const gfx::Transform below = About(gfx::PointF(), 1, 0, 0, 120);
    sun_->layer()->SetTransform(below);
    sun_glow_->layer()->SetTransform(
        About(gfx::PointF(260, 260), 0.5f, 0, 0, 120));
    sun_glow_->layer()->SetOpacity(0);
    scene_->layer()->SetTransform(About(scene_center_, 1.0f));
    for (views::View* label : {intro_title_.get(), intro_sub_.get()}) {
      label->layer()->SetTransform(About(gfx::PointF(), 1, 0, 0, 14));
    }

    views::AnimationBuilder builder;
    builder.OnEnded(base::BindOnce(&OnboardingView::IntroDone,
                                   weak_factory_.GetWeakPtr()));
    Timeline block(builder.Once());
    // The camera drifts closer for the whole introduction.
    block.First().SetDuration(Milliseconds(5600))
        .SetTransform(scene_, About(scene_center_, 1.07f), LINEAR);
    // Night gives way to dawn; the stars go.
    block.At(Milliseconds(300))
        .SetDuration(Milliseconds(3400))
        .SetOpacity(dawn_, 1.0f, EASE_IN_OUT);
    block.At(Milliseconds(500))
        .SetDuration(Milliseconds(2200))
        .SetOpacity(stars_group_.get(), 0.0f, EASE_IN);
    // The sun rises, its glow opens.
    block.At(Milliseconds(500))
        .SetDuration(Milliseconds(3400))
        .SetTransform(sun_, gfx::Transform(), EASE_OUT_3)
        .SetTransform(sun_glow_, gfx::Transform(), EASE_OUT_3)
        .SetOpacity(sun_glow_, 1.0f, EASE_OUT);
    // Glints light up one after another.
    for (size_t i = 0; i < glints_.size(); ++i) {
      block.At(Milliseconds(1800 + 130 * static_cast<int>(i)))
          .SetDuration(Milliseconds(900))
          .SetOpacity(glints_[i], 0.9f - 0.08f * static_cast<float>(i),
                      EASE_OUT);
    }
    // The name rises into place, then the line under it.
    block.At(Milliseconds(1700))
        .SetDuration(Milliseconds(1100))
        .SetOpacity(intro_title_, 1.0f, EASE_OUT)
        .SetTransform(intro_title_, gfx::Transform(), EASE_OUT_3);
    block.At(Milliseconds(2300))
        .SetDuration(Milliseconds(1000))
        .SetOpacity(intro_sub_, 1.0f, EASE_OUT)
        .SetTransform(intro_sub_, gfx::Transform(), EASE_OUT_3);
    // The scene lifts away and the choices come up in its place.
    block.At(Milliseconds(4700))
        .SetDuration(Milliseconds(900))
        .SetOpacity(intro_, 0.0f, EASE_IN)
        .SetTransform(scene_, About(scene_center_, 1.16f), EASE_IN)
        .SetOpacity(choices_, 1.0f, EASE_OUT);

    // Twinkling and a shimmer on the water carry on while it plays.
    views::AnimationBuilder twinkle;
    for (size_t i = 0; i < stars_.size(); ++i) {
      Timeline b(twinkle.Repeatedly());
      b.First()
          .SetDuration(Milliseconds(700 + 90 * static_cast<int>(i % 4)))
          .SetOpacity(stars_[i], 0.95f, EASE_IN_OUT)
          .Then()
          .SetDuration(Milliseconds(700 + 90 * static_cast<int>(i % 4)))
          .SetOpacity(stars_[i], 0.2f, EASE_IN_OUT);
    }
    // Entrance of the choices starts as the scene begins to go.
    PlayChoicesEntrance(Milliseconds(5000));
    PlayOrbit();
  }

  void IntroDone() {
    step_ = Step::kBring;
    if (intro_) {
      intro_->SetVisible(false);
    }
    if (continue_) {
      continue_->RequestFocus();
    }
  }

  void SkipIntro() {
    if (step_ != Step::kIntro || !intro_) {
      return;
    }
    step_ = Step::kBring;
    // Stop the show where it is and take it away quickly.
    for (views::View* view :
         {static_cast<views::View*>(scene_), static_cast<views::View*>(intro_),
          static_cast<views::View*>(choices_), static_cast<views::View*>(orbit_),
          static_cast<views::View*>(progress_), static_cast<views::View*>(title_),
          static_cast<views::View*>(body_),
          static_cast<views::View*>(start_fresh_),
          static_cast<views::View*>(continue_)}) {
      view->layer()->GetAnimator()->StopAnimating();
    }
    for (SourceRow* row : rows_) {
      row->layer()->GetAnimator()->StopAnimating();
    }
    views::AnimationBuilder()
        .OnEnded(base::BindOnce(&OnboardingView::IntroDone,
                                weak_factory_.GetWeakPtr()))
        .Once()
        .SetDuration(base::Milliseconds(300))
        .SetOpacity(intro_, 0.0f, EASE_IN)
        .SetOpacity(choices_, 1.0f, EASE_OUT);
    PlayChoicesEntrance(base::Milliseconds(100));
  }

  // The choices slide up and in, one after another.
  void PlayChoicesEntrance(base::TimeDelta delay) {
    const base::TimeDelta rise = base::Milliseconds(700);
    auto prepare = [](views::View* view, float dy) {
      view->layer()->SetOpacity(0);
      view->layer()->SetTransform(About(gfx::PointF(), 1, 0, 0, dy));
    };
    std::vector<views::View*> items = {progress_, title_, body_};
    for (SourceRow* row : rows_) {
      items.push_back(row);
    }
    items.push_back(start_fresh_);
    items.push_back(continue_);
    for (views::View* item : items) {
      prepare(item, 16);
    }
    orbit_->layer()->SetOpacity(0);
    orbit_->layer()->SetTransform(About(gfx::PointF(130, 130), 0.4f));

    views::AnimationBuilder builder;
    Timeline block(builder.Once());
    int index = 0;
    for (views::View* item : items) {
      block.At(delay + base::Milliseconds(90 * index))
          .SetDuration(rise)
          .SetOpacity(item, 1.0f, EASE_OUT)
          .SetTransform(item, gfx::Transform(), EASE_OUT_3);
      ++index;
    }
    // The orb swells in with a little overshoot.
    block.At(delay + base::Milliseconds(200))
        .SetDuration(base::Milliseconds(1100))
        .SetOpacity(orbit_, 1.0f, EASE_OUT)
        .SetTransform(orbit_, gfx::Transform(), EASE_OUT_4);
  }

  // The four things circle the orb for as long as the window is open, and
  // the orb breathes. Quarter turns, as a full turn would tween to nothing.
  void PlayOrbit() {
    if (gfx::Animation::PrefersReducedMotion()) {
      return;
    }
    using base::Seconds;
    const gfx::PointF mid(130, 130);
    {
      views::AnimationBuilder builder;
      Timeline block(builder.Repeatedly());
      const float turns[] = {90, 180, 270};
      auto set_step = [&](auto& b, float degrees, bool last) {
        b.SetDuration(Seconds(6));
        b.SetTransform(discs_group_.get(),
                       last ? gfx::Transform() : About(mid, 1, degrees), LINEAR);
        for (size_t i = 0; i < discs_.size(); ++i) {
          const gfx::PointF c(20, 20);
          b.SetTransform(discs_[i].get(),
                         last ? gfx::Transform() : About(c, 1, -degrees),
                         LINEAR);
        }
      };
      set_step(block.First(), turns[0], false);
      set_step(block.Then(), turns[1], false);
      set_step(block.Then(), turns[2], false);
      set_step(block.Then(), 0, true);
    }
    {
      views::AnimationBuilder builder;
      Timeline block(builder.Repeatedly());
      block.First()
          .SetDuration(Seconds(2.6))
          .SetTransform(orb_, About(gfx::PointF(34, 34), 1.08f), EASE_IN_OUT)
          .SetOpacity(orb_glow_, 0.65f, EASE_IN_OUT);
      block.Then()
          .SetDuration(Seconds(2.6))
          .SetTransform(orb_, gfx::Transform(), EASE_IN_OUT)
          .SetOpacity(orb_glow_, 1.0f, EASE_IN_OUT);
    }
  }

  // ---- Behaviour ---------------------------------------------------------

  void GotStatuses(SourceStatuses statuses) {
    auto set = [&](Choice choice, SourceStatus status, const char16_t* what) {
      for (size_t i = 0; i < rows_.size(); ++i) {
        if (choices_list_[i] == choice) {
          rows_[i]->SetCaption(CaptionFor(status, what),
                               status == SourceStatus::kNotFound);
        }
      }
    };
    set(Choice::kArc, statuses.arc, u"Spaces, folders, favorites and tabs");
    set(Choice::kZen, statuses.zen, u"Workspaces, folders and essentials");
    set(Choice::kFirefox, statuses.firefox, u"Windows and tabs");
    if (!chosen_by_user_) {
      if (statuses.arc != SourceStatus::kNotFound) {
        Select(Choice::kArc);
      } else if (statuses.zen == SourceStatus::kAvailable) {
        Select(Choice::kZen);
      } else if (statuses.firefox == SourceStatus::kAvailable) {
        Select(Choice::kFirefox);
      }
    }
  }

  void SelectByUser(Choice choice) {
    chosen_by_user_ = true;
    Select(choice);
  }

  void Select(Choice choice) {
    choice_ = choice;
    for (size_t i = 0; i < rows_.size(); ++i) {
      rows_[i]->SetSelected(choices_list_[i] == choice);
    }
  }

  void CloseThen(base::OnceClosure then) {
    if (views::Widget* widget = GetWidget()) {
      widget->Close();
    }
    if (then) {
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, std::move(then));
    }
  }

  void StartFresh() { CloseThen(base::OnceClosure()); }

  void Continue() {
    const Choice choice = choice_;
    CloseThen(base::BindOnce(
        [](base::WeakPtr<BrowserWindowInterface> browser, Choice choice) {
          if (!browser) {
            return;
          }
          switch (choice) {
            case Choice::kArc:
              ImportTabs(browser.get(), ImportSource::kArc);
              break;
            case Choice::kZen:
              ImportTabs(browser.get(), ImportSource::kZen);
              break;
            case Choice::kFirefox:
              ImportTabs(browser.get(), ImportSource::kFirefox);
              break;
            case Choice::kOthers:
              chrome::ExecuteCommand(browser.get(), IDC_IMPORT_SETTINGS);
              break;
          }
        },
        browser_, choice));
  }

  base::WeakPtr<BrowserWindowInterface> browser_;
  Step step_ = Step::kBring;
  Choice choice_ = Choice::kOthers;
  bool chosen_by_user_ = false;

  // The choices.
  raw_ptr<views::View> choices_ = nullptr;
  raw_ptr<views::View> progress_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Label> body_ = nullptr;
  std::vector<raw_ptr<SourceRow>> rows_;
  std::vector<Choice> choices_list_;
  raw_ptr<views::MdTextButton> start_fresh_ = nullptr;
  raw_ptr<views::MdTextButton> continue_ = nullptr;
  raw_ptr<views::View> orbit_ = nullptr;
  raw_ptr<views::View> orb_glow_ = nullptr;
  raw_ptr<views::View> orb_ = nullptr;
  std::vector<raw_ptr<views::View>> discs_;
  raw_ptr<views::View> discs_group_ = nullptr;
  gfx::PointF orbit_center_;

  // The introduction.
  raw_ptr<views::View> intro_ = nullptr;
  raw_ptr<views::View> scene_ = nullptr;
  gfx::PointF scene_center_;
  raw_ptr<views::View> night_ = nullptr;
  raw_ptr<views::View> dawn_ = nullptr;
  raw_ptr<views::View> stars_group_ = nullptr;
  std::vector<raw_ptr<views::View>> stars_;
  raw_ptr<views::View> sun_glow_ = nullptr;
  raw_ptr<views::View> sun_ = nullptr;
  gfx::PointF sun_center_;
  raw_ptr<views::View> sea_ = nullptr;
  std::vector<raw_ptr<views::View>> glints_;
  raw_ptr<views::Label> intro_title_ = nullptr;
  raw_ptr<views::Label> intro_sub_ = nullptr;
  raw_ptr<views::LabelButton> skip_ = nullptr;

  base::WeakPtrFactory<OnboardingView> weak_factory_{this};
};

BEGIN_METADATA(OnboardingView)
END_METADATA

class OnboardingDialog : public views::DialogDelegate {
 public:
  OnboardingDialog(base::WeakPtr<BrowserWindowInterface> browser, bool intro) {
    SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
    SetModalType(ui::mojom::ModalType::kWindow);
    SetShowCloseButton(false);
    SetShowTitle(false);
    SetTitle(u"Welcome to Ramosus");
    set_margins(gfx::Insets());
    SetContentsView(std::make_unique<OnboardingView>(std::move(browser), intro));
  }
};

bool g_shown_this_run = false;

void Show(BrowserWindowInterface* browser, bool intro) {
  BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser);
  if (!view || !view->GetWidget()) {
    return;
  }
  constrained_window::CreateBrowserModalDialogViews(
      std::make_unique<OnboardingDialog>(browser->GetWeakPtr(), intro),
      view->GetWidget()->GetNativeWindow())
      ->Show();
}

}  // namespace

void MaybeShowOnboarding(BrowserWindowInterface* browser) {
  if (g_shown_this_run || !browser->GetProfile()->IsRegularProfile() ||
      browser->GetType() != BrowserWindowInterface::TYPE_NORMAL) {
    return;
  }
  const bool forced = base::CommandLine::ForCurrentProcess()->HasSwitch(
      "ramosus-show-onboarding");
  if (!forced && !first_run::IsChromeFirstRun()) {
    return;
  }
  g_shown_this_run = true;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> browser) {
            if (browser) {
              Show(browser.get(), /*intro=*/true);
            }
          },
          browser->GetWeakPtr()),
      base::Milliseconds(600));
}

void ShowOnboarding(BrowserWindowInterface* browser) {
  Show(browser, /*intro=*/false);
}

}  // namespace mori

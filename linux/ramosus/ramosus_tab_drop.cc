#include "chrome/browser/ui/views/ramosus/ramosus_tab_drop.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "cc/paint/paint_filter.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_corners.h"
#include "chrome/browser/ui/views/ramosus/ramosus_film.h"
#include "chrome/browser/ui/views/ramosus/ramosus_folders.h"
#include "chrome/browser/ui/views/ramosus/ramosus_glass.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_layout.h"
#include "chrome/browser/ui/views/ramosus/ramosus_style.h"
#include "chrome/browser/ui/views/ramosus/ramosus_tab_names.h"
#include "chrome/browser/ui/views/ramosus/ramosus_typography.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkPath.h"
#include "ui/base/class_property.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_delegate.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/image/image.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/shadow_value.h"
#include "ui/gfx/skia_paint_util.h"
#include "ui/gfx/text_elider.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_tracker.h"

namespace mori {
namespace {

constexpr base::TimeDelta kPresenceDuration = base::Milliseconds(150);
constexpr base::TimeDelta kGlideDuration = base::Milliseconds(170);
constexpr base::TimeDelta kHalvesDuration = base::Milliseconds(220);

SkColor4f WithAlpha(SkColor4f color, float alpha) {
  color.fA = std::clamp(alpha, 0.f, 1.f);
  return color;
}

SkAlpha Alpha(float alpha) {
  return static_cast<SkAlpha>(std::clamp(alpha, 0.f, 1.f) * 255.f + 0.5f);
}

// A tab as the lights show it.
struct TabFace {
  std::u16string title;
  gfx::ImageSkia icon;
};

TabFace FaceOf(const tabs::TabInterface* tab) {
  TabFace face;
  if (!tab || !tab->GetContents()) {
    return face;
  }
  content::WebContents* contents = tab->GetContents();
  face.title = GetTabName(contents).value_or(contents->GetTitle());
  if (auto* driver =
          favicon::ContentFaviconDriver::FromWebContents(contents)) {
    const gfx::Image image = driver->GetFavicon();
    if (!image.IsEmpty()) {
      face.icon = image.AsImageSkia();
    }
  }
  return face;
}

// What the lights show, in the overlay's (the BrowserView's) coordinates.
struct Lights {
  SidebarDrop::Target target = SidebarDrop::Target::kNone;
  gfx::RectF target_bounds;
  // A folder the rows go into rather than one they are on: lit softly.
  bool soft = false;
  // Where the tabs will go: between favorites (vertical) or rows.
  std::optional<std::pair<gfx::PointF, gfx::PointF>> line;
  // Over the page: its two halves, the one the tab opens in, and the faces
  // of the tab and of the page it opens beside.
  bool halves = false;
  bool left = false;
  gfx::RectF page;
  TabFace dragged;
  TabFace base;
  size_t count = 1;
  // The glass ghost that follows the pointer while the rows wait in place.
  std::optional<gfx::PointF> ghost_at;
};

// The page frosts under the halves: its layer blurs the page behind it and
// tints it toward the window's ground.
class FrostView : public views::View {
  METADATA_HEADER(FrostView, views::View)

 public:
  FrostView() {
    SetProperty(views::kViewIgnoredByLayoutKey, true);
    SetCanProcessEventsWithinSubtree(false);
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    layer()->SetBackgroundBlur(16.f);
    layer()->SetRoundedCornerRadius(gfx::RoundedCornersF(kContentCardRadius));
    layer()->SetIsFastRoundedCorner(true);
    layer()->SetOpacity(0);
    SetVisible(false);
  }
  FrostView(const FrostView&) = delete;
  FrostView& operator=(const FrostView&) = delete;
  ~FrostView() override = default;

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    canvas->DrawColor(IsDark(this) ? SkColorSetARGB(0x6E, 0x05, 0x07, 0x10)
                                   : SkColorSetARGB(0x5C, 0xF3, 0xF2, 0xF8));
  }
};

BEGIN_METADATA(FrostView)
END_METADATA

// Paints the lights over the whole window, above everything in it.
class DropLightsView : public views::View, public gfx::AnimationDelegate {
  METADATA_HEADER(DropLightsView, views::View)

 public:
  explicit DropLightsView(BrowserWindowInterface* browser)
      : browser_(browser) {
    SetProperty(views::kViewIgnoredByLayoutKey, true);
    SetCanProcessEventsWithinSubtree(false);
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    layer()->SetOpacity(0);
    SetVisible(false);
    const auto setup = [](gfx::SlideAnimation& animation,
                          base::TimeDelta duration, gfx::Tween::Type tween) {
      animation.SetSlideDuration(gfx::Animation::RichAnimationDuration(duration));
      animation.SetTweenType(tween);
    };
    setup(presence_, kPresenceDuration, gfx::Tween::EASE_OUT);
    setup(glide_, kGlideDuration, gfx::Tween::EASE_OUT);
    setup(target_alpha_, kPresenceDuration, gfx::Tween::EASE_OUT);
    setup(halves_, kHalvesDuration, gfx::Tween::EASE_OUT);
    setup(side_, kGlideDuration, gfx::Tween::EASE_IN_OUT);
  }
  DropLightsView(const DropLightsView&) = delete;
  DropLightsView& operator=(const DropLightsView&) = delete;
  ~DropLightsView() override = default;

  // `frost` (a sibling) frosts the page under the halves.
  void SetFrost(views::View* frost) { frost_.SetView(frost); }

  void Update(Lights lights) {
    if (parent()) {
      SetBoundsRect(parent()->GetLocalBounds());
      // Above everything in the window, the frost just below the lights
      // (reordered only when something has been added above them).
      const auto& siblings = parent()->children();
      views::View* frost = frost_.view();
      const bool in_place =
          siblings.back() == this &&
          (!frost || (siblings.size() >= 2 &&
                      siblings[siblings.size() - 2] == frost));
      if (!in_place) {
        if (frost) {
          parent()->ReorderChildView(frost, siblings.size());
        }
        parent()->ReorderChildView(this, siblings.size());
      }
    }
    // The destination glides from where it was lit to where it is now.
    if (lights.target != SidebarDrop::Target::kNone) {
      if (target_alpha_.GetCurrentValue() == 0 ||
          target_ == SidebarDrop::Target::kNone) {
        from_ = to_ = lights.target_bounds;
        glide_.Reset(1);
      } else if (lights.target_bounds != to_) {
        from_ = TargetBounds();
        to_ = lights.target_bounds;
        glide_.Reset(0);
        glide_.Show();
      }
      target_ = lights.target;
      soft_ = lights.soft;
      target_alpha_.Show();
    } else {
      target_alpha_.Hide();
    }
    // The halves rise as they appear; the light moves between them.
    if (lights.halves) {
      if (halves_.GetCurrentValue() == 0) {
        side_.Reset(lights.left ? 0 : 1);
      } else if (lights.left) {
        side_.Hide();
      } else {
        side_.Show();
      }
      halves_lights_ = lights;
      if (views::View* frost = frost_.view()) {
        frost->SetBoundsRect(gfx::ToEnclosingRect(lights.page));
        frost->SetVisible(true);
      }
      halves_.Show();
    } else {
      halves_.Hide();
    }
    lights_ = std::move(lights);
    SetVisible(true);
    presence_.Show();
    SyncOpacity();
    SchedulePaint();
  }

  // The drag ended: everything fades where it is.
  void FadeOut() {
    presence_.Hide();
    SyncOpacity();
  }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    const bool dark = IsDark(this);
    const film::Palette palette = film::PaletteFor(browser_);
    if (halves_.GetCurrentValue() > 0) {
      PaintHalves(canvas, dark, palette);
    }
    if (target_alpha_.GetCurrentValue() > 0 &&
        target_ != SidebarDrop::Target::kNone) {
      PaintTarget(canvas, dark, palette);
    }
    if (lights_.line) {
      PaintLine(canvas, palette, lights_.line->first, lights_.line->second);
    }
    if (lights_.ghost_at) {
      PaintGhost(canvas, dark, *lights_.ghost_at);
    }
  }

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override {
    SyncOpacity();
    SchedulePaint();
  }
  void AnimationEnded(const gfx::Animation* animation) override {
    AnimationProgressed(animation);
  }

 private:
  void SyncOpacity() {
    layer()->SetOpacity(presence_.GetCurrentValue());
    if (views::View* frost = frost_.view()) {
      const float frost_opacity =
          presence_.GetCurrentValue() * halves_.GetCurrentValue();
      frost->layer()->SetOpacity(frost_opacity);
      if (frost_opacity == 0 && !halves_.is_animating()) {
        frost->SetVisible(false);
      }
    }
    if (presence_.GetCurrentValue() == 0 && !presence_.is_animating()) {
      // Gone: start the next drag from nothing.
      SetVisible(false);
      target_alpha_.Reset(0);
      halves_.Reset(0);
      target_ = SidebarDrop::Target::kNone;
      lights_ = Lights();
    }
  }

  gfx::RectF TargetBounds() const {
    return gfx::Tween::RectFValueBetween(glide_.GetCurrentValue(), from_, to_);
  }

  // A folder's header, the Space's name or the favorites: clear glass tinted
  // by the window's light, a halo of it around and the spectral rim.
  void PaintTarget(gfx::Canvas* canvas,
                   bool dark,
                   const film::Palette& palette) {
    const float alpha = target_alpha_.GetCurrentValue();
    const float strength = (soft_ ? 0.5f : 1.f) * alpha;
    gfx::RectF bounds = TargetBounds();
    bounds.Inset(-1.5f);
    const float radius = target_ == SidebarDrop::Target::kFavorites
                             ? kRadiusRow + 3.f
                             : kRadiusRow + 1.5f;
    const SkPath path =
        SmoothRoundRectPath(gfx::RectFToSkRect(bounds), radius);
    const SkColor4f cool = film::At(palette, 0.08f);
    const SkColor4f warm = film::At(palette, 0.46f);

    cc::PaintFlags halo;
    halo.setAntiAlias(true);
    halo.setStyle(cc::PaintFlags::kStroke_Style);
    halo.setStrokeWidth(3.f);
    halo.setColor(WithAlpha(cool, (dark ? 0.6f : 0.5f) * strength).toSkColor());
    halo.setImageFilter(sk_make_sp<cc::BlurPaintFilter>(
        5.f, 5.f, SkTileMode::kDecal, nullptr));
    canvas->DrawPath(path, halo);

    if (!soft_) {
      cc::PaintFlags fill;
      fill.setAntiAlias(true);
      const SkPoint points[2] = {{bounds.x(), bounds.y()},
                                 {bounds.right(), bounds.bottom()}};
      const SkColor4f colors[2] = {
          WithAlpha(cool, (dark ? 0.22f : 0.16f) * alpha),
          WithAlpha(warm, (dark ? 0.14f : 0.10f) * alpha)};
      const SkScalar positions[2] = {0.f, 1.f};
      fill.setShader(cc::PaintShader::MakeLinearGradient(
          points, colors, positions, 2, SkTileMode::kClamp));
      canvas->DrawPath(path, fill);
    }
    film::PaintSpectralRim(canvas, path, dark, 1.6f * strength);
    cc::PaintFlags ring;
    ring.setAntiAlias(true);
    ring.setStyle(cc::PaintFlags::kStroke_Style);
    ring.setStrokeWidth(1.f);
    ring.setColor(dark ? SkColorSetA(SK_ColorWHITE, Alpha(0.42f * strength))
                       : SkColorSetA(SkColorSetRGB(0x3A, 0x30, 0x6A),
                                     Alpha(0.34f * strength)));
    canvas->DrawPath(path, ring);
  }

  // Where the tabs will land: a line of the window's light, brightest where
  // it begins, with a small ring there (as Arc marks the start).
  void PaintLine(gfx::Canvas* canvas,
                 const film::Palette& palette,
                 const gfx::PointF& start,
                 const gfx::PointF& end) {
    const SkColor4f cool = film::At(palette, 0.08f);
    const SkColor4f warm = film::At(palette, 0.46f);
    cc::PaintFlags glow;
    glow.setAntiAlias(true);
    glow.setStyle(cc::PaintFlags::kStroke_Style);
    glow.setStrokeCap(cc::PaintFlags::kRound_Cap);
    glow.setStrokeWidth(5.f);
    glow.setColor(WithAlpha(cool, 0.55f).toSkColor());
    glow.setImageFilter(sk_make_sp<cc::BlurPaintFilter>(
        3.f, 3.f, SkTileMode::kDecal, nullptr));
    canvas->DrawLine(start, end, glow);

    cc::PaintFlags core;
    core.setAntiAlias(true);
    core.setStyle(cc::PaintFlags::kStroke_Style);
    core.setStrokeCap(cc::PaintFlags::kRound_Cap);
    core.setStrokeWidth(2.f);
    const SkPoint points[2] = {{start.x(), start.y()}, {end.x(), end.y()}};
    const SkColor4f colors[2] = {WithAlpha(cool, 1.f), WithAlpha(warm, 0.9f)};
    const SkScalar positions[2] = {0.f, 1.f};
    core.setShader(cc::PaintShader::MakeLinearGradient(
        points, colors, positions, 2, SkTileMode::kClamp));
    canvas->DrawLine(start, end, core);

    cc::PaintFlags ring;
    ring.setAntiAlias(true);
    ring.setStyle(cc::PaintFlags::kStroke_Style);
    ring.setStrokeWidth(1.75f);
    ring.setColor(WithAlpha(cool, 1.f).toSkColor());
    canvas->DrawCircle(start, 3.5f, ring);
  }

  // The page dims under two glass panes: the one the tab opens in holds the
  // light, the tab's face and "Opens here"; the other shows the page it
  // opens beside.
  void PaintHalves(gfx::Canvas* canvas,
                   bool dark,
                   const film::Palette& palette) {
    const float appear = halves_.GetCurrentValue();
    const float right_lit = side_.GetCurrentValue();
    const Lights& lights = halves_lights_;
    gfx::RectF inner = lights.page;
    inner.Inset(14.f);
    constexpr float kGap = 12.f;
    const float half = (inner.width() - kGap) / 2;
    const float rise = (1 - appear) * 12.f;
    gfx::RectF left(inner.x(), inner.y() + rise, half, inner.height() - rise);
    gfx::RectF right(inner.x() + half + kGap, inner.y() + rise, half,
                     inner.height() - rise);
    // The tab goes where the light is; the page it joins takes the other.
    const TabFace& left_face = lights.left ? lights.dragged : lights.base;
    const TabFace& right_face = lights.left ? lights.base : lights.dragged;
    PaintPane(canvas, left, 1 - right_lit, appear, dark, palette, left_face,
              lights.left);
    PaintPane(canvas, right, right_lit, appear, dark, palette, right_face,
              !lights.left);
  }

  void PaintPane(gfx::Canvas* canvas,
                 const gfx::RectF& bounds,
                 float lit,
                 float appear,
                 bool dark,
                 const film::Palette& palette,
                 const TabFace& face,
                 bool opens_here) {
    constexpr float kRadius = 14.f;
    const SkPath path = SmoothRoundRectPath(gfx::RectFToSkRect(bounds), kRadius);
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setColor(dark ? SkColorSetA(SK_ColorWHITE,
                                     Alpha((0.05f + 0.07f * lit) * appear))
                       : SkColorSetA(SK_ColorWHITE,
                                     Alpha((0.38f + 0.30f * lit) * appear)));
    canvas->DrawPath(path, fill);
    if (lit > 0) {
      const SkColor4f cool = film::At(palette, 0.08f);
      const SkColor4f warm = film::At(palette, 0.46f);
      cc::PaintFlags tint;
      tint.setAntiAlias(true);
      const SkPoint points[2] = {{bounds.x(), bounds.y()},
                                 {bounds.right(), bounds.bottom()}};
      const SkColor4f colors[2] = {
          WithAlpha(cool, (dark ? 0.20f : 0.16f) * lit * appear),
          WithAlpha(warm, (dark ? 0.12f : 0.10f) * lit * appear)};
      const SkScalar positions[2] = {0.f, 1.f};
      tint.setShader(cc::PaintShader::MakeLinearGradient(
          points, colors, positions, 2, SkTileMode::kClamp));
      canvas->DrawPath(path, tint);
      cc::PaintFlags halo;
      halo.setAntiAlias(true);
      halo.setStyle(cc::PaintFlags::kStroke_Style);
      halo.setStrokeWidth(3.f);
      halo.setColor(WithAlpha(cool, 0.55f * lit * appear).toSkColor());
      halo.setImageFilter(sk_make_sp<cc::BlurPaintFilter>(
          6.f, 6.f, SkTileMode::kDecal, nullptr));
      canvas->DrawPath(path, halo);
      film::PaintSpectralRim(canvas, path, dark, 1.8f * lit * appear);
    }
    cc::PaintFlags ring;
    ring.setAntiAlias(true);
    ring.setStyle(cc::PaintFlags::kStroke_Style);
    ring.setStrokeWidth(1.f);
    ring.setColor(dark ? SkColorSetA(SK_ColorWHITE,
                                     Alpha((0.14f + 0.22f * lit) * appear))
                       : SkColorSetA(SkColorSetRGB(0x3A, 0x30, 0x6A),
                                     Alpha((0.12f + 0.18f * lit) * appear)));
    canvas->DrawPath(path, ring);

    // The face on a card of glass: the tab's icon and title and what happens
    // there ("Opens here", or the page you were on).
    const gfx::FontList title_font =
        UiFont(gfx::Font::Weight::SEMIBOLD).DeriveWithSizeDelta(2);
    const gfx::FontList caption_font = UiCaptionFont().DeriveWithSizeDelta(1);
    constexpr int kIcon = 32;
    constexpr int kCardPad = 18;
    const std::u16string caption_text =
        opens_here ? u"Opens here" : u"The page you were on";
    const int max_text = std::max(60, static_cast<int>(bounds.width()) - 80);
    const std::u16string title =
        gfx::ElideText(face.title, title_font, max_text, gfx::ELIDE_TAIL);
    const int text_width =
        std::max(gfx::GetStringWidth(title, title_font),
                 gfx::GetStringWidth(caption_text, caption_font));
    const float card_width = std::min(bounds.width() - 32.f,
                                      std::max(200.f, text_width + 2.f * 28));
    const float card_height = kCardPad + kIcon + 12 + title_font.GetHeight() +
                              4 + caption_font.GetHeight() + kCardPad;
    gfx::RectF card(bounds.CenterPoint().x() - card_width / 2,
                    bounds.CenterPoint().y() - card_height / 2, card_width,
                    card_height);
    card.Offset(0, (1 - appear) * 6.f);
    cc::PaintFlags shadow;
    shadow.setAntiAlias(true);
    shadow.setColor(SkColorSetA(SK_ColorBLACK,
                                Alpha((dark ? 0.45f : 0.16f) * appear)));
    shadow.setImageFilter(sk_make_sp<cc::BlurPaintFilter>(
        14.f, 14.f, SkTileMode::kDecal, nullptr));
    gfx::RectF shade = card;
    shade.Offset(0, 8);
    canvas->DrawRoundRect(shade, 16.f, shadow);
    cc::PaintFlags card_fill;
    card_fill.setAntiAlias(true);
    card_fill.setColor(SkColorSetA(Surface(this),
                                   Alpha((0.80f + 0.12f * lit) * appear)));
    canvas->DrawRoundRect(card, 16.f, card_fill);
    PaintGlassRect(canvas, card, 16.f, lit > 0.5f ? Glass::kLens : Glass::kRaised,
                   dark);

    const SkColor text =
        SkColorSetA(Foreground(this), Alpha((0.62f + 0.38f * lit) * appear));
    const SkColor caption = SkColorSetA(
        opens_here ? Foreground(this) : Muted(this),
        Alpha((opens_here ? 0.55f + 0.2f * lit : 0.85f) * appear));
    const int center_x = static_cast<int>(card.CenterPoint().x());
    const gfx::Rect icon_rect(center_x - kIcon / 2,
                              static_cast<int>(card.y()) + kCardPad, kIcon,
                              kIcon);
    if (!face.icon.isNull()) {
      canvas->DrawImageInt(face.icon, 0, 0, face.icon.width(),
                           face.icon.height(), icon_rect.x(), icon_rect.y(),
                           kIcon, kIcon, /*filter=*/true);
    } else {
      canvas->DrawImageInt(
          gfx::CreateVectorIcon(LucideIcon("globe"), kIcon, text),
          icon_rect.x(), icon_rect.y());
    }
    const gfx::Rect title_rect(static_cast<int>(card.x()) + 12,
                               icon_rect.bottom() + 12,
                               static_cast<int>(card.width()) - 24,
                               title_font.GetHeight());
    canvas->DrawStringRectWithFlags(title, title_font, text, title_rect,
                                    gfx::Canvas::TEXT_ALIGN_CENTER);
    const gfx::Rect caption_rect(title_rect.x(), title_rect.bottom() + 4,
                                 title_rect.width(), caption_font.GetHeight());
    canvas->DrawStringRectWithFlags(caption_text, caption_font, caption,
                                    caption_rect,
                                    gfx::Canvas::TEXT_ALIGN_CENTER);
  }

  // A capsule of glass with the tab's icon and title, just past the pointer.
  void PaintGhost(gfx::Canvas* canvas, bool dark, const gfx::PointF& at) {
    const TabFace& face = lights_.dragged;
    const gfx::FontList font = UiFont(gfx::Font::Weight::MEDIUM);
    std::u16string title =
        gfx::ElideText(face.title, font, 200, gfx::ELIDE_TAIL);
    if (lights_.count > 1) {
      title += u"  +" + base::NumberToString16(lights_.count - 1);
    }
    constexpr float kHeight = 30.f;
    constexpr float kPad = 10.f;
    constexpr int kIcon = 16;
    constexpr float kIconGap = 8.f;
    const float text_width =
        static_cast<float>(gfx::GetStringWidth(title, font));
    gfx::RectF pill(at.x() + 14.f, at.y() + 10.f,
                    kPad + kIcon + kIconGap + text_width + kPad + 2.f, kHeight);
    pill.set_x(std::min(pill.x(), width() - pill.width() - 6.f));
    pill.set_y(std::min(pill.y(), height() - pill.height() - 6.f));

    cc::PaintFlags shadow;
    shadow.setAntiAlias(true);
    shadow.setColor(SkColorSetA(SK_ColorBLACK, dark ? 0x70 : 0x30));
    shadow.setImageFilter(sk_make_sp<cc::BlurPaintFilter>(
        10.f, 10.f, SkTileMode::kDecal, nullptr));
    gfx::RectF shade = pill;
    shade.Offset(0, 6);
    canvas->DrawRoundRect(shade, kHeight / 2, shadow);
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setColor(SkColorSetA(Surface(this), 0xEB));
    canvas->DrawRoundRect(pill, kHeight / 2, fill);
    PaintGlassRect(canvas, pill, kHeight / 2, Glass::kRaised, dark);

    const int icon_x = static_cast<int>(pill.x() + kPad);
    const int icon_y = static_cast<int>(pill.CenterPoint().y()) - kIcon / 2;
    if (!face.icon.isNull()) {
      canvas->DrawImageInt(face.icon, 0, 0, face.icon.width(),
                           face.icon.height(), icon_x, icon_y, kIcon, kIcon,
                           /*filter=*/true);
    } else {
      canvas->DrawImageInt(
          gfx::CreateVectorIcon(LucideIcon("globe"), kIcon, Foreground(this)),
          icon_x, icon_y);
    }
    const gfx::Rect text_rect(
        static_cast<int>(pill.x() + kPad + kIcon + kIconGap),
        static_cast<int>(pill.y()), static_cast<int>(text_width) + 2,
        static_cast<int>(kHeight));
    canvas->DrawStringRectWithFlags(title, font, Foreground(this), text_rect,
                                    gfx::Canvas::TEXT_ALIGN_LEFT);
  }

  raw_ptr<BrowserWindowInterface> browser_;
  Lights lights_;
  // The lit destination, kept while it fades.
  SidebarDrop::Target target_ = SidebarDrop::Target::kNone;
  bool soft_ = false;
  gfx::RectF from_;
  gfx::RectF to_;
  // The halves, kept while they fade, and the frost under them.
  Lights halves_lights_;
  views::ViewTracker frost_;
  gfx::SlideAnimation presence_{this};
  gfx::SlideAnimation glide_{this};
  gfx::SlideAnimation target_alpha_{this};
  gfx::SlideAnimation halves_{this};
  // 0: the left half is lit; 1: the right.
  gfx::SlideAnimation side_{this};
};

BEGIN_METADATA(DropLightsView)
END_METADATA

// One window's drag state and its lights.
class DropHost {
 public:
  explicit DropHost(BrowserView* browser_view) : browser_view_(browser_view) {}
  DropHost(const DropHost&) = delete;
  DropHost& operator=(const DropHost&) = delete;
  ~DropHost() = default;

  DropLightsView* lights() {
    if (!lights_.view()) {
      views::View* frost =
          browser_view_->AddChildView(std::make_unique<FrostView>());
      auto* lights = browser_view_->AddChildView(
          std::make_unique<DropLightsView>(browser_view_->browser()));
      lights->SetFrost(frost);
      lights_.SetView(lights);
    }
    return static_cast<DropLightsView*>(lights_.view());
  }
  DropLightsView* existing_lights() {
    return static_cast<DropLightsView*>(lights_.view());
  }

  // A new drag begins after the last one ended.
  void BeginIfNew() {
    if (!ended_) {
      return;
    }
    ended_ = false;
    base_.reset();
    base_known_ = false;
    previewed_ = false;
  }
  void End() { ended_ = true; }

  // The page shown before the drag: the tab most recently shown, other than
  // the dragged one (pressing a tab shows it at once).
  tabs::TabInterface* Base(const tabs::TabInterface* dragged) {
    if (!base_known_) {
      base_known_ = true;
      TabStripModel* model = browser_view_->browser()->GetTabStripModel();
      tabs::TabInterface* best = nullptr;
      base::TimeTicks best_time;
      for (int i = 0; i < model->count(); ++i) {
        tabs::TabInterface* tab = model->GetTabAtIndex(i);
        if (tab == dragged || !tab->GetContents()) {
          continue;
        }
        const base::TimeTicks shown = tab->GetContents()->GetLastActiveTimeTicks();
        if (!best || shown > best_time) {
          best = tab;
          best_time = shown;
        }
      }
      if (best) {
        base_ = best->GetHandle();
      }
    }
    return base_ ? base_->Get() : nullptr;
  }

  // While you choose a half the page shows the one the tab will join.
  void PreviewBase(tabs::TabInterface* base) {
    if (previewed_ || !base) {
      return;
    }
    previewed_ = true;
    TabStripModel* model = browser_view_->browser()->GetTabStripModel();
    const int index = model->GetIndexOfTab(base);
    if (index != TabStripModel::kNoTab && !base->IsActivated()) {
      model->ActivateTabAt(index);
    }
  }

 private:
  raw_ptr<BrowserView> browser_view_;
  views::ViewTracker lights_;
  bool ended_ = true;
  std::optional<tabs::TabHandle> base_;
  bool base_known_ = false;
  bool previewed_ = false;
};

}  // namespace
}  // namespace mori

DEFINE_UI_CLASS_PROPERTY_TYPE(mori::DropHost*)

namespace mori {
namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(DropHost, kDropHostKey)

DropHost* HostFor(BrowserView* browser_view) {
  DropHost* host = browser_view->GetProperty(kDropHostKey);
  if (!host) {
    host = browser_view->SetProperty(kDropHostKey,
                                     std::make_unique<DropHost>(browser_view));
  }
  return host;
}

VerticalTabStripRegionView* RegionOf(BrowserView* browser_view) {
  auto* region = views::AsViewClass<VerticalTabStripRegionView>(
      browser_view->tab_strip_view());
  return region && region->IsDrawn() ? region : nullptr;
}

bool InStrip(BrowserView* browser_view, const gfx::Point& point) {
  BaseTabStripRegionView* region = RegionOf(browser_view);
  return region && region->GetTabStripDraggableBounds().Contains(point);
}

// A screen rectangle in the lights' (the BrowserView's) coordinates.
gfx::RectF ToLights(BrowserView* browser_view, const gfx::Rect& screen) {
  gfx::Point origin = screen.origin();
  views::View::ConvertPointFromScreen(browser_view, &origin);
  return gfx::RectF(gfx::Rect(origin, screen.size()));
}

// The page card in screen coordinates (empty when it isn't shown).
gfx::Rect PageInScreen(BrowserView* browser_view) {
  views::View* card = browser_view->multi_contents_view();
  return card && card->IsDrawn() ? card->GetBoundsInScreen() : gfx::Rect();
}

// The half of the page `point` is over, if the dragged tab can open there:
// true for the left. Needs one dragged tab and a page to open beside that
// isn't already split.
std::optional<bool> SplitSideAt(BrowserView* browser_view,
                                DropHost* host,
                                const std::vector<tabs::TabHandle>& dragged,
                                const gfx::Point& point,
                                tabs::TabInterface** base_out) {
  if (dragged.size() != 1 || InStrip(browser_view, point)) {
    return std::nullopt;
  }
  const gfx::Rect page = PageInScreen(browser_view);
  if (!page.Contains(point)) {
    return std::nullopt;
  }
  tabs::TabInterface* tab = dragged.front().Get();
  if (!tab || tab->IsSplit()) {
    return std::nullopt;
  }
  tabs::TabInterface* base = host->Base(tab);
  if (!base || base->IsSplit()) {
    return std::nullopt;
  }
  if (base_out) {
    *base_out = base;
  }
  return point.x() < page.CenterPoint().x();
}

// Opens `dragged` in a split with `base`, on the left or the right.
void SplitBeside(base::WeakPtr<BrowserWindowInterface> browser,
                 tabs::TabHandle dragged,
                 tabs::TabHandle base,
                 bool left) {
  if (!browser) {
    return;
  }
  TabStripModel* model = browser->GetTabStripModel();
  tabs::TabInterface* tab = dragged.Get();
  tabs::TabInterface* page = base.Get();
  if (!tab || !page || tab == page ||
      model->GetIndexOfTab(tab) == TabStripModel::kNoTab ||
      model->GetIndexOfTab(page) == TabStripModel::kNoTab || tab->IsSplit() ||
      page->IsSplit()) {
    return;
  }
  // The tab joins the page's place: its favorites or its folder.
  if (tab->IsPinned() != page->IsPinned()) {
    model->SetTabPinned(model->GetIndexOfTab(tab), page->IsPinned());
  }
  const std::optional<FolderInfo> page_folder = GetTabFolder(page);
  const std::optional<FolderInfo> tab_folder = GetTabFolder(tab);
  if (page_folder && (!tab_folder || tab_folder->id != page_folder->id)) {
    AddTabToFolder(browser.get(), tab, page_folder->id);
  } else if (!page_folder && tab_folder) {
    RemoveTabFromFolder(browser.get(), tab);
  }
  // Beside it, on the side it was dropped: a split orders its tabs as the
  // strip does.
  const int from = model->GetIndexOfTab(tab);
  int to = model->GetIndexOfTab(page) + (left ? 0 : 1);
  if (from < to) {
    --to;
  }
  if (from != to) {
    model->MoveWebContentsAt(from, to, /*select_after_move=*/false);
  }
  model->ActivateTabAt(model->GetIndexOfTab(page));
  model->AddToNewSplit(
      {model->GetIndexOfTab(tab)},
      split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kDragAndDropTab);
  model->ActivateTabAt(model->GetIndexOfTab(tab));
}

}  // namespace

bool SidebarTabDragStaysInWindow(BrowserWindowInterface* browser) {
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  return browser_view &&
         browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
         RegionOf(browser_view);
}

SidebarTabDrag UpdateSidebarTabDrag(BrowserWindowInterface* browser,
                                    const std::vector<tabs::TabHandle>& tabs,
                                    const gfx::Point& point) {
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  if (!browser_view || !browser_view->GetWidget() || tabs.empty() ||
      !RegionOf(browser_view)) {
    return SidebarTabDrag::kStrip;
  }
  DropHost* host = HostFor(browser_view);
  host->BeginIfNew();
  if (!browser_view->GetBoundsInScreen().Contains(point)) {
    if (DropLightsView* lights = host->existing_lights()) {
      lights->FadeOut();
    }
    return SidebarTabDrag::kOutside;
  }

  Lights lights;
  lights.count = tabs.size();
  lights.dragged = FaceOf(tabs.front().Get());
  const bool pinned_drag = std::ranges::all_of(tabs, [](const auto& handle) {
    return handle.Get() && handle.Get()->IsPinned();
  });
  SidebarTabDrag result = SidebarTabDrag::kHeld;

  if (InStrip(browser_view, point)) {
    const std::optional<SidebarDrop> drop =
        ResolveSidebarDrop(browser, tabs, point);
    const bool on_header =
        drop && (drop->header_hit || drop->space_header_hit);
    if (!drop || (!pinned_drag && !drop->favorite && !on_header)) {
      // Chromium moves the rows; the folder they go into lights up softly.
      result = SidebarTabDrag::kStrip;
      if (drop && drop->target == SidebarDrop::Target::kFolder) {
        lights.target = drop->target;
        lights.target_bounds = ToLights(browser_view, drop->target_bounds);
        lights.soft = true;
      }
    } else if (pinned_drag && drop->favorite) {
      // Favorites rearrange among themselves.
      result = SidebarTabDrag::kStrip;
    } else {
      // The rows wait in place; the destination lights up.
      lights.target = drop->target;
      lights.target_bounds = ToLights(browser_view, drop->target_bounds);
      lights.ghost_at = gfx::PointF(
          ToLights(browser_view, gfx::Rect(point, gfx::Size())).origin());
      if (drop->anchor && !on_header) {
        const gfx::RectF anchor = ToLights(browser_view, drop->anchor_bounds);
        if (drop->favorite) {
          const float x = drop->after_anchor ? anchor.right() + 2.f
                                             : anchor.x() - 2.f;
          lights.line = {gfx::PointF(x, anchor.y() + 5.f),
                         gfx::PointF(x, anchor.bottom() - 5.f)};
        } else {
          const float y = drop->after_anchor ? anchor.bottom() : anchor.y();
          lights.line = {gfx::PointF(anchor.x() + drop->indent + 10.f, y),
                         gfx::PointF(anchor.right() - 10.f, y)};
          if (!drop->folder) {
            lights.target = SidebarDrop::Target::kNone;
          } else {
            lights.soft = true;
          }
        }
      }
    }
  } else {
    // Elsewhere in the window nothing tears off; the page offers its halves.
    lights.ghost_at = gfx::PointF(
        ToLights(browser_view, gfx::Rect(point, gfx::Size())).origin());
    tabs::TabInterface* base = nullptr;
    if (const std::optional<bool> left =
            SplitSideAt(browser_view, host, tabs, point, &base)) {
      host->PreviewBase(base);
      lights.halves = true;
      lights.left = *left;
      lights.page = ToLights(browser_view, PageInScreen(browser_view));
      lights.base = FaceOf(base);
      // Over the halves the panes show the tab; no ghost is needed.
      lights.ghost_at.reset();
    }
  }

  if (lights.target == SidebarDrop::Target::kNone && !lights.line &&
      !lights.halves && !lights.ghost_at) {
    if (DropLightsView* existing = host->existing_lights()) {
      existing->Update(std::move(lights));
    }
  } else {
    host->lights()->Update(std::move(lights));
  }
  return result;
}

void EndSidebarTabDrag(BrowserWindowInterface* browser) {
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  if (!browser_view) {
    return;
  }
  if (DropHost* host = browser_view->GetProperty(kDropHostKey)) {
    host->End();
    if (DropLightsView* lights = host->existing_lights()) {
      lights->FadeOut();
    }
  }
}

bool QueueSplitDrop(BrowserWindowInterface* browser,
                    const std::vector<tabs::TabHandle>& tabs,
                    const gfx::Point& point) {
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  if (!browser_view || tabs.empty()) {
    return false;
  }
  DropHost* host = browser_view->GetProperty(kDropHostKey);
  if (!host) {
    return false;
  }
  tabs::TabInterface* base = nullptr;
  const std::optional<bool> left =
      SplitSideAt(browser_view, host, tabs, point, &base);
  if (!left || !base) {
    return false;
  }
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&SplitBeside, browser->GetWeakPtr(),
                                tabs.front(), base->GetHandle(), *left));
  return true;
}

}  // namespace mori

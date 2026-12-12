#include "chrome/browser/ui/views/ramosus/ramosus_welcome_light.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "build/build_config.h"
#include "cc/paint/paint_canvas.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/views/ramosus/ramosus_welcome_shader.h"
#include "content/public/browser/gpu_data_manager.h"
#include "third_party/skia/include/core/SkM44.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/views/accessibility/view_accessibility.h"

namespace mori::welcome {

namespace {

SkColor4f Rgb(float r, float g, float b) {
  return SkColor4f{r, g, b, 1.0f};
}

SkColor4f Mix(const SkColor4f& a, const SkColor4f& b, float k) {
  return SkColor4f{a.fR + (b.fR - a.fR) * k, a.fG + (b.fG - a.fG) * k,
                   a.fB + (b.fB - a.fB) * k, 1.0f};
}

SkColor4f Scale(const SkColor4f& c, float k) {
  return SkColor4f{std::min(c.fR * k, 1.0f), std::min(c.fG * k, 1.0f),
                   std::min(c.fB * k, 1.0f), 1.0f};
}

SkV4 V4(const SkColor4f& c) {
  return SkV4{c.fR, c.fG, c.fB, 1.0f};
}

}  // namespace

Film DefaultFilm() {
  return Film{{Rgb(1.00f, 0.70f, 0.32f), Rgb(1.00f, 0.28f, 0.78f),
               Rgb(0.30f, 0.36f, 1.00f), Rgb(0.12f, 0.86f, 0.72f)}};
}

Film FilmFromPair(SkColor first, SkColor second) {
  const SkColor4f a = SkColor4f::FromColor(first);
  const SkColor4f b = SkColor4f::FromColor(second);
  // A pale, warm core; the theme's own two colours, brightened as light is
  // when it reflects; and a cool edge so the film still shimmers.
  return Film{{Mix(Scale(a, 1.3f), Rgb(1.0f, 0.93f, 0.82f), 0.55f),
               Scale(a, 1.35f), Scale(b, 1.30f),
               Mix(Scale(b, 1.2f), Rgb(0.55f, 0.86f, 1.0f), 0.45f)}};
}

float Segment(float t, float begin, float end, gfx::Tween::Type type) {
  if (t <= begin) {
    return 0;
  }
  if (t >= end) {
    return 1;
  }
  return static_cast<float>(
      gfx::Tween::CalculateValue(type, (t - begin) / (end - begin)));
}

#if !BUILDFLAG(IS_MAC)
gfx::FontList SerifFont(int size, gfx::Font::Weight weight) {
  return gfx::FontList(gfx::Font("Georgia", size)).DeriveWithWeight(weight);
}
#endif

LightView::LightView() {
  GetViewAccessibility().SetIsIgnored(true);
  SetCanProcessEventsWithinSubtree(false);
  content::GpuDataManager* gpu = content::GpuDataManager::GetInstance();
  gpu_ = gpu->IsGpuRasterizationForUIEnabled();
  gpu->AddObserver(this);
}

LightView::~LightView() {
  content::GpuDataManager::GetInstance()->RemoveObserver(this);
}

void LightView::OnGpuInfoUpdate() {
  // After a GPU process crash the UI may fall back to software raster; the
  // shader then stops being redrawn every frame.
  const bool gpu =
      content::GpuDataManager::GetInstance()->IsGpuRasterizationForUIEnabled();
  if (gpu != gpu_) {
    gpu_ = gpu;
    SchedulePaint();
  }
}

void LightView::SetState(const LightState& state, const gfx::Rect& dirty) {
  state_ = state;
  if (dirty.IsEmpty()) {
    SchedulePaint();
  } else {
    SchedulePaintInRect(dirty);
  }
}

void LightView::OnPaint(gfx::Canvas* canvas) {
  if (!gpu_) {
    PaintStill(canvas);
    return;
  }
  const LightState& s = state_;
  std::vector<cc::PaintShader::FloatUniform> floats = {
      {SkString("u_scale"), canvas->image_scale()},
      {SkString("u_time"), s.time},
      {SkString("u_dim"), s.dim},
      {SkString("u_spark"), s.spark},
      {SkString("u_line"), s.line},
      {SkString("u_branch"), s.branch},
      {SkString("u_flood"), s.flood},
      {SkString("u_card"), s.card},
      {SkString("u_radius"), s.radius},
      {SkString("u_glow"), s.glow},
      {SkString("u_day_a"), s.day_a},
      {SkString("u_day_b"), s.day_b},
      {SkString("u_motif"), s.motif},
      {SkString("u_exit"), s.exit},
  };
  std::vector<cc::PaintShader::Float2Uniform> float2s = {
      {SkString("u_res"),
       SkV2{static_cast<float>(width()), static_cast<float>(height())}},
      {SkString("u_pointer"), SkV2{s.pointer.x(), s.pointer.y()}},
      {SkString("u_focus"), SkV2{s.focus.x(), s.focus.y()}},
  };
  std::vector<cc::PaintShader::Float4Uniform> float4s = {
      {SkString("u_rect"),
       SkV4{s.rect.x(), s.rect.y(), s.rect.width(), s.rect.height()}},
      {SkString("u_ripple"), SkV4{s.ripple_center.x(), s.ripple_center.y(),
                                  s.ripple_radius, s.ripple_ring}},
      {SkString("u_a0"), V4(s.film_a.c[0])},
      {SkString("u_a1"), V4(s.film_a.c[1])},
      {SkString("u_a2"), V4(s.film_a.c[2])},
      {SkString("u_a3"), V4(s.film_a.c[3])},
      {SkString("u_b0"), V4(s.film_b.c[0])},
      {SkString("u_b1"), V4(s.film_b.c[1])},
      {SkString("u_b2"), V4(s.film_b.c[2])},
      {SkString("u_b3"), V4(s.film_b.c[3])},
  };
  sk_sp<cc::PaintShader> shader = cc::PaintShader::MakeSkSLCommand(
      kLightShader, std::move(floats), std::move(float2s), std::move(float4s),
      /*int_uniforms=*/{}, cached_);
  if (!shader) {
    // The SkSL failed to compile (logged by cc); never leave the stage
    // blank.
    gpu_ = false;
    PaintStill(canvas);
    return;
  }
  cached_ = shader;
  cc::PaintFlags flags;
  flags.setShader(std::move(shader));
  canvas->sk_canvas()->drawRect(
      SkRect::MakeWH(static_cast<float>(width()), static_cast<float>(height())),
      flags);
}

// Without GPU rasterisation: the desktop darkened, a quiet card of dark or
// pale glass, and its rim. No motion depends on it.
void LightView::PaintStill(gfx::Canvas* canvas) {
  const LightState& s = state_;
  const float day = s.day_b;
  const float fade = 1.0f - s.exit;
  cc::PaintFlags dim;
  dim.setColor(SkColorSetA(SK_ColorBLACK,
                           static_cast<U8CPU>(255 * 0.45f * s.dim * fade)));
  canvas->DrawRect(GetLocalBounds(), dim);
  if (s.card <= 0 || s.rect.IsEmpty()) {
    return;
  }
  const SkRRect card = SkRRect::MakeRectXY(gfx::RectFToSkRect(s.rect),
                                           s.radius, s.radius);
  const SkColor4f ink = Rgb(0.03f, 0.05f, 0.11f);
  const SkColor4f paper = Rgb(0.95f, 0.95f, 0.97f);
  const SkColor4f base = Mix(ink, paper, day);
  const SkColor4f accent =
      Mix(Mix(s.film_b.c[2], s.film_b.c[1], 0.5f), base, day > 0.5f ? 0.75f : 0.55f);
  const SkPoint points[2] = {
      SkPoint::Make(s.rect.x(), s.rect.y()),
      SkPoint::Make(s.rect.right(), s.rect.bottom())};
  SkColor4f colors[3] = {base, base, accent};
  const SkScalar stops[3] = {0, 0.45f, 1};
  for (SkColor4f& c : colors) {
    c.fA = s.card * fade;
  }
  cc::PaintFlags fill;
  fill.setAntiAlias(true);
  fill.setShader(cc::PaintShader::MakeLinearGradient(points, colors, stops, 3,
                                                     SkTileMode::kClamp));
  canvas->sk_canvas()->drawRRect(card, fill);
  cc::PaintFlags rim;
  rim.setAntiAlias(true);
  rim.setStyle(cc::PaintFlags::kStroke_Style);
  rim.setStrokeWidth(1);
  rim.setColor(SkColorSetA(day > 0.5f ? SK_ColorBLACK : SK_ColorWHITE,
                           static_cast<U8CPU>(60 * s.card * fade)));
  canvas->sk_canvas()->drawRRect(card, rim);
}

BEGIN_METADATA(LightView)
END_METADATA

}  // namespace mori::welcome

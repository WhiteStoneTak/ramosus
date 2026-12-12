// The welcome's light (see ramosus_welcome_shader.h): a View that draws the
// whole stage with one runtime shader, plus the small motion vocabulary the
// stage animates it with.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WELCOME_LIGHT_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WELCOME_LIGHT_H_

#include <algorithm>
#include <array>

#include "base/time/time.h"
#include "cc/paint/paint_shader.h"
#include "content/public/browser/gpu_data_manager_observer.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/font.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/views/view.h"

namespace mori::welcome {

// The four colours a thin film runs through as it tilts. The silk's
// highlights, the ribbons' edges and the card's rim all take their colour
// from it, so a theme recolours the whole stage at once.
struct Film {
  std::array<SkColor4f, 4> c;
  bool operator==(const Film&) const = default;
};

// Gold, magenta, blue-violet, teal: the night silk of the reference cloth.
Film DefaultFilm();

// A film built around a theme's two colours.
Film FilmFromPair(SkColor first, SkColor second);

// Everything the shader draws is a function of these numbers.
struct LightState {
  float time = 0;    // Seconds of slow flow.
  float dim = 0;     // Darkening of the desktop.
  float spark = 0;   // Intro: a point of light...
  float line = 0;    // ...stretches into a filament...
  float branch = 0;  // ...branches into glass ribbons...
  float flood = 0;   // ...silk opens from it...
  float card = 0;    // ...and condenses into the card.
  float glow = 0;    // Light the card spills onto the desktop.
  float exit = 0;    // Everything fades as the browser takes over.
  float motif = 0;   // Art in the card (0 ribbons .. 4 one line).
  gfx::RectF rect;   // The card.
  float radius = 28;
  gfx::PointF pointer;
  gfx::PointF focus;
  // A change spreads as a ripple from `ripple_center`: inside the radius the
  // "b" material and film are shown, outside it the "a" ones.
  float day_a = 0;
  float day_b = 0;
  gfx::PointF ripple_center;
  float ripple_radius = 1e5f;
  float ripple_ring = 0;
  Film film_a;
  Film film_b;
};

// Paints `LightState` over its bounds. Decorative: ignored by accessibility
// and transparent to events.
class LightView : public views::View, public content::GpuDataManagerObserver {
  METADATA_HEADER(LightView, views::View)

 public:
  LightView();
  LightView(const LightView&) = delete;
  LightView& operator=(const LightView&) = delete;
  ~LightView() override;

  // Repaints `dirty` (the whole view when empty): the stage repaints only
  // the card while nothing outside it is changing.
  void SetState(const LightState& state, const gfx::Rect& dirty = gfx::Rect());
  const LightState& state() const { return state_; }

  // False when the UI is not GPU-rasterised: the shader would then run on
  // the CPU every frame, so the stage keeps still and this paints a simple
  // approximation instead.
  bool animated() const { return gpu_; }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override;

  // content::GpuDataManagerObserver:
  void OnGpuInfoUpdate() override;

 private:
  void PaintStill(gfx::Canvas* canvas);

  LightState state_;
  sk_sp<cc::PaintShader> cached_;
  bool gpu_ = true;
};

// A value moving toward a target on an easing curve, stepped by the stage's
// frame clock (so it never runs on its own timer).
class Tweened {
 public:
  explicit Tweened(float value = 0) : from_(value), to_(value), value_(value) {}

  void Jump(float value) {
    from_ = to_ = value_ = value;
    running_ = false;
  }

  void To(float target,
          base::TimeDelta duration,
          gfx::Tween::Type type = gfx::Tween::EASE_IN_OUT,
          base::TimeDelta delay = base::TimeDelta()) {
    if (duration.is_zero() && delay.is_zero()) {
      Jump(target);
      return;
    }
    from_ = value_;
    to_ = target;
    start_ = base::TimeTicks::Now() + delay;
    duration_ = std::max(duration, base::Milliseconds(1));
    type_ = type;
    running_ = true;
  }

  // Returns whether it is still moving.
  bool Step(base::TimeTicks now) {
    if (!running_) {
      return false;
    }
    const double p = (now - start_) / duration_;
    if (p <= 0) {
      value_ = from_;
      return true;
    }
    if (p >= 1) {
      value_ = to_;
      running_ = false;
      return false;
    }
    value_ = gfx::Tween::FloatValueBetween(gfx::Tween::CalculateValue(type_, p),
                                           from_, to_);
    return true;
  }

  float value() const { return value_; }
  float target() const { return to_; }
  bool running() const { return running_; }

 private:
  float from_;
  float to_;
  float value_;
  base::TimeTicks start_;
  base::TimeDelta duration_;
  gfx::Tween::Type type_ = gfx::Tween::EASE_IN_OUT;
  bool running_ = false;
};

// Progress of `t` through [begin, end], eased.
float Segment(float t, float begin, float end, gfx::Tween::Type type);

// The welcome's display serif (New York on macOS; Georgia elsewhere), so
// the stage's large type reads as one voice with the material.
gfx::FontList SerifFont(int size, gfx::Font::Weight weight);

}  // namespace mori::welcome

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WELCOME_LIGHT_H_

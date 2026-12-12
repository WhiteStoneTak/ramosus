#include "chrome/browser/ui/views/ramosus/ramosus_film.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <memory>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "cc/paint/paint_filter.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_image.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_layout.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "chrome/browser/ui/views/ramosus/ramosus_themes.h"
#include "chrome/browser/ui/views/ramosus/ramosus_welcome_light.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkM44.h"
#include "third_party/skia/include/core/SkMatrix.h"
#include "third_party/skia/include/core/SkPath.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_delegate.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/insets_f.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/widget/widget.h"

namespace mori::film {
namespace {

// The sheet: one sample every kStep DIPs, smoothed up when drawn. It covers
// the sidebar and the window well past it; beyond, its edge colour goes on.
constexpr int kStep = 4;
constexpr int kSheetWidth = 1280 / kStep;
constexpr int kSheetHeight = 1600 / kStep;

// A new theme or appearance dissolves into the old one.
constexpr base::TimeDelta kFade = base::Milliseconds(520);

// Sheets kept for themes no window shows any more.
constexpr size_t kSpareSheets = 4;

struct Rgb {
  float r = 0, g = 0, b = 0;
};

Rgb operator+(Rgb a, Rgb b) {
  return {a.r + b.r, a.g + b.g, a.b + b.b};
}
Rgb operator*(Rgb a, float k) {
  return {a.r * k, a.g * k, a.b * k};
}
Rgb Mix(Rgb a, Rgb b, float k) {
  return a + (Rgb{b.r - a.r, b.g - a.g, b.b - a.b} * k);
}
Rgb ToRgb(const SkColor4f& c) {
  return {c.fR, c.fG, c.fB};
}

float SmoothStep(float edge0, float edge1, float x) {
  const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.f, 1.f);
  return t * t * (3 - 2 * t);
}

// --- The silk -------------------------------------------------------------
//
// Broad folds running down and across the sidebar, bent along their length,
// with two finer folds riding on them (the reference cloth). The height and
// its slope are analytic so the sheet can be lit without sampling twice.

struct Fold {
  float h;       // Height, about -1..1.
  float u;       // Distance along the folds.
  float dx, dy;  // Slope.
};

Fold Silk(float x, float y) {
  // The folds' direction (radians from the x axis).
  static const float ca = std::cos(1.02f);
  static const float sa = std::sin(1.02f);
  const float u = x * ca + y * sa;
  const float v = -x * sa + y * ca;
  const float a1 = u / 300 + 0.6f;
  const float a2 = u / 140 + 2.1f;
  const float a3 = u / 90 + v / 210;
  const float w =
      v + 70 * std::sin(a1) + 30 * std::sin(a2) + 16 * std::sin(a3);
  const float c3 = 16 * std::cos(a3);
  const float dw_du =
      70.f / 300 * std::cos(a1) + 30.f / 140 * std::cos(a2) + c3 / 90;
  const float dw_dv = 1 + c3 / 210;
  const float p1 = w / 112;
  const float p2 = w / 53 + 1.3f + u / 480;
  const float p3 = (0.6f * u + w) / 37 + 0.4f;
  const float h = 0.55f * std::sin(p1) + 0.30f * std::sin(p2) +
                  0.15f * std::sin(p3);
  const float k1 = 0.55f * std::cos(p1) / 112;
  const float k2 = 0.30f * std::cos(p2);
  const float k3 = 0.15f * std::cos(p3) / 37;
  const float dh_du =
      k1 * dw_du + k2 * (dw_du / 53 + 1.f / 480) + k3 * (0.6f + dw_du);
  const float dh_dv = k1 * dw_dv + k2 * dw_dv / 53 + k3 * dw_dv;
  return {h, u, dh_du * ca - dh_dv * sa, dh_du * sa + dh_dv * ca};
}

Rgb FilmColour(const Palette& palette, float t) {
  return ToRgb(At(palette, t));
}

// The ground at (x, y) DIPs from the window's top left.
Rgb GroundAt(const Palette& palette, bool dark, float x, float y) {
  // Light from the upper left, towards the viewer.
  static const auto kLight = [] {
    const float l[3] = {-0.50f, -0.78f, 0.62f};
    const float n = std::hypot(l[0], l[1], l[2]);
    return std::array<float, 3>{l[0] / n, l[1] / n, l[2] / n};
  }();
  static const auto kHalf = [] {
    const float h[3] = {kLight[0], kLight[1], kLight[2] + 1};
    const float n = std::hypot(h[0], h[1], h[2]);
    return std::array<float, 3>{h[0] / n, h[1] / n, h[2] / n};
  }();
  constexpr float kRelief = 120;
  const Fold fold = Silk(x, y);
  float n[3] = {-kRelief * fold.dx, -kRelief * fold.dy, 1};
  const float length = std::hypot(n[0], n[1], n[2]);
  for (float& c : n) {
    c /= length;
  }
  const float diffuse =
      std::max(0.f, n[0] * kLight[0] + n[1] * kLight[1] + n[2] * kLight[2]);
  const float spec = std::pow(
      std::max(0.f, n[0] * kHalf[0] + n[1] * kHalf[1] + n[2] * kHalf[2]), 14);
  // The film's colour shifts along each fold, as the cloth tilts.
  const float t = 0.24f * fold.h + fold.u / 900 + 0.1f;
  const Rgb crest = FilmColour(palette, t);
  const Rgb sheen = FilmColour(palette, t + 0.2f);
  // Brightest over the top of the sidebar, quieter across the window.
  const float fall = std::exp(-x / 640) * (0.60f + 0.40f * std::exp(-y / 700));
  const float depth = SmoothStep(0, 900, y);
  if (dark) {
    const Rgb base = Mix({0.032f, 0.040f, 0.078f}, {0.018f, 0.022f, 0.046f},
                         depth);
    const Rgb trough = Mix(base, ToRgb(palette[3]) * 0.12f, 0.35f * fall);
    const float d3 = diffuse * diffuse * diffuse;
    return Mix(base, trough, 1 - diffuse) +
           (crest * (d3 * 0.30f) + sheen * (spec * 0.90f)) * fall;
  }
  // Pearl: the folds' shade is faintly the film's, their highlights pastel
  // and white (the clear glass ribbon's light).
  const Rgb base =
      Mix({0.936f, 0.932f, 0.957f}, {0.905f, 0.902f, 0.935f}, depth);
  const Rgb tint = Mix(crest, {1, 1, 1}, 0.40f);
  const Rgb pastel = Mix(sheen, {1, 1, 1}, 0.55f);
  const float shade = (1 - diffuse) * 0.07f * fall;
  const float d2 = diffuse * diffuse;
  return {base.r - shade * (1.15f - tint.r * 0.6f) +
              (tint.r * 0.06f * d2 + pastel.r * 0.10f * spec) * fall,
          base.g - shade * (1.15f - tint.g * 0.6f) +
              (tint.g * 0.06f * d2 + pastel.g * 0.10f * spec) * fall,
          base.b - shade * (1.15f - tint.b * 0.6f) +
              (tint.b * 0.06f * d2 + pastel.b * 0.10f * spec) * fall};
}

U8CPU Byte(float v) {
  return static_cast<U8CPU>(std::lround(std::clamp(v, 0.f, 1.f) * 255));
}

// Runs on a worker: pure arithmetic into a new bitmap.
SkBitmap MakeSheet(Palette palette, bool dark) {
  SkBitmap bitmap;
  bitmap.allocN32Pixels(kSheetWidth, kSheetHeight, /*isOpaque=*/true);
  for (int j = 0; j < kSheetHeight; ++j) {
    for (int i = 0; i < kSheetWidth; ++i) {
      const Rgb c = GroundAt(palette, dark, i * kStep, j * kStep);
      *bitmap.getAddr32(i, j) =
          SkPreMultiplyARGB(255, Byte(c.r), Byte(c.g), Byte(c.b));
    }
  }
  bitmap.setImmutable();
  return bitmap;
}

using Key = std::array<float, 13>;

Key KeyOf(const Palette& palette, bool dark) {
  Key key;
  key[0] = dark ? 1 : 0;
  for (size_t i = 0; i < palette.size(); ++i) {
    key[1 + 3 * i] = palette[i].fR;
    key[2 + 3 * i] = palette[i].fG;
    key[3 + 3 * i] = palette[i].fB;
  }
  return key;
}

bool InUse(const Key& key);

// Finished sheets and the windows waiting for new ones.
class Sheets {
 public:
  static Sheets& Get() {
    static base::NoDestructor<Sheets> sheets;
    return *sheets;
  }

  const cc::PaintImage* Find(const Key& key) const {
    auto it = made_.find(key);
    return it == made_.end() ? nullptr : &it->second;
  }

  // Runs `ready` (always later, never during the paint that asked) once the
  // sheet for `key` exists.
  void Request(const Key& key,
               const Palette& palette,
               bool dark,
               base::OnceClosure ready) {
    if (Find(key)) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, std::move(ready));
      return;
    }
    std::vector<base::OnceClosure>& waiting = pending_[key];
    waiting.push_back(std::move(ready));
    if (waiting.size() > 1) {
      return;
    }
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE,
        {base::TaskPriority::USER_VISIBLE,
         base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
        base::BindOnce(&MakeSheet, palette, dark),
        base::BindOnce(&Sheets::OnMade, base::Unretained(this), key));
  }

 private:
  void OnMade(const Key& key, SkBitmap bitmap) {
    made_.insert_or_assign(key,
                           cc::PaintImage::CreateFromBitmap(std::move(bitmap)));
    order_.push_back(key);
    // Forget the oldest sheets no window shows.
    size_t spare = 0;
    for (const Key& made : order_) {
      spare += InUse(made) ? 0 : 1;
    }
    for (auto it = order_.begin(); spare > kSpareSheets && it != order_.end();) {
      if (!InUse(*it) && *it != key) {
        made_.erase(*it);
        it = order_.erase(it);
        --spare;
      } else {
        ++it;
      }
    }
    auto waiting = std::move(pending_[key]);
    pending_.erase(key);
    for (base::OnceClosure& closure : waiting) {
      std::move(closure).Run();
    }
  }

  std::map<Key, cc::PaintImage> made_;
  std::vector<Key> order_;
  std::map<Key, std::vector<base::OnceClosure>> pending_;
};

// Theme pixels are recorded in each view's local paint coordinates. Compositor
// transforms move those pixels afterwards, so they must not affect which part
// of the window's sheet is recorded (notably while the sidebar slides).
gfx::Vector2d LayoutOffset(const views::View* view) {
  gfx::Vector2d offset;
  for (; view; view = view->parent()) {
    offset += view->GetMirroredPosition().OffsetFromOrigin();
  }
  return offset;
}

void RepaintTree(views::View* view) {
  view->SchedulePaint();
  for (views::View* child : view->children()) {
    RepaintTree(child);
  }
}

// One window's ground: the sheet it shows and, while a new one fades in,
// the one before.
class GroundState : public gfx::AnimationDelegate, public views::ViewObserver {
 public:
  explicit GroundState(BrowserView* browser_view)
      : browser_view_(browser_view) {
    fade_.SetSlideDuration(kFade);
    fade_.SetTweenType(gfx::Tween::EASE_IN_OUT);
    observation_.Observe(browser_view);
  }

  bool Shows(const Key& key) const {
    return (has_shown_ && shown_ == key) || (has_previous_ && previous_ == key);
  }

  void Want(const Key& key, const Palette& palette, bool dark) {
    if (has_target_ && target_ == key) {
      return;
    }
    target_ = key;
    has_target_ = true;
    Sheets::Get().Request(key, palette, dark,
                          base::BindOnce(&GroundState::Arrived,
                                         weak_factory_.GetWeakPtr(), key));
  }

  void Paint(gfx::Canvas* canvas,
             const gfx::Rect& bounds,
             const gfx::Vector2d& origin) const {
    const float alpha = static_cast<float>(fade_.GetCurrentValue());
    if (has_previous_ && alpha < 1) {
      Draw(canvas, bounds, origin, previous_, 1);
    }
    if (has_shown_) {
      Draw(canvas, bounds, origin, shown_, alpha);
    }
  }

  // views::ViewObserver:
  void OnViewIsDeleting(views::View* observed) override;

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation*) override { Repaint(); }
  void AnimationEnded(const gfx::Animation*) override {
    has_previous_ = false;
    Repaint();
  }

 private:
  static void Draw(gfx::Canvas* canvas,
                   const gfx::Rect& bounds,
                   const gfx::Vector2d& origin,
                   const Key& key,
                   float alpha) {
    const cc::PaintImage* sheet = Sheets::Get().Find(key);
    if (!sheet || alpha <= 0) {
      return;
    }
    SkMatrix matrix = SkMatrix::Translate(origin.x(), origin.y());
    matrix.preScale(kStep, kStep);
    cc::PaintFlags flags;
    flags.setShader(cc::PaintShader::MakeImage(*sheet, SkTileMode::kClamp,
                                               SkTileMode::kClamp, &matrix));
    // Cubic resampling keeps the upscaled folds free of bilinear facets.
    flags.setFilterQuality(cc::PaintFlags::FilterQuality::kHigh);
    flags.setAlphaf(alpha);
    canvas->DrawRect(gfx::RectF(bounds), flags);
  }

  void Arrived(const Key& key) {
    if (!has_target_ || target_ != key) {
      return;
    }
    if (has_shown_ && shown_ == key) {
      return;
    }
    previous_ = shown_;
    has_previous_ = has_shown_;
    shown_ = key;
    has_shown_ = true;
    views::Widget* widget = browser_view_->GetWidget();
    if (gfx::Animation::PrefersReducedMotion() || !widget ||
        !widget->IsVisible()) {
      has_previous_ = false;
      fade_.Reset(1);
    } else {
      fade_.Reset(0);
      fade_.Show();
    }
    Repaint();
  }

  void Repaint() { RepaintTree(browser_view_); }

  raw_ptr<BrowserView> browser_view_;
  Key target_{};
  Key shown_{};
  Key previous_{};
  bool has_target_ = false;
  bool has_shown_ = false;
  bool has_previous_ = false;
  gfx::SlideAnimation fade_{this};
  base::ScopedObservation<views::View, views::ViewObserver> observation_{this};
  base::WeakPtrFactory<GroundState> weak_factory_{this};
};

std::map<const BrowserView*, std::unique_ptr<GroundState>>& States() {
  static base::NoDestructor<
      std::map<const BrowserView*, std::unique_ptr<GroundState>>>
      states;
  return *states;
}

void GroundState::OnViewIsDeleting(views::View* observed) {
  observation_.Reset();
  // Deletes this.
  States().erase(browser_view_);
}

bool InUse(const Key& key) {
  for (const auto& [view, state] : States()) {
    if (state->Shows(key)) {
      return true;
    }
  }
  return false;
}

GroundState& StateFor(BrowserView* browser_view) {
  std::unique_ptr<GroundState>& state = States()[browser_view];
  if (!state) {
    state = std::make_unique<GroundState>(browser_view);
  }
  return *state;
}

// The page card lifts off the ground on a soft shadow (only where the card
// is inset, so not in full screen).
void PaintCardShadow(gfx::Canvas* canvas,
                     const views::View* view,
                     BrowserView* browser_view,
                     bool dark) {
  const views::View* card = browser_view->multi_contents_view();
  if (!card || !card->GetVisible() || !card->parent()) {
    return;
  }
  gfx::Rect in_window = card->bounds();
  in_window.Offset(LayoutOffset(card->parent()) - LayoutOffset(browser_view));
  if (in_window.IsEmpty() ||
      in_window.right() > browser_view->width() - kContentCardMargin + 1 ||
      in_window.bottom() > browser_view->height() - kContentCardMargin + 1) {
    return;
  }
  gfx::Rect rect = card->bounds();
  rect.Offset(LayoutOffset(card->parent()) - LayoutOffset(view));
  gfx::Rect reach = rect;
  reach.Inset(-36);
  if (!reach.Intersects(view->GetLocalBounds())) {
    return;
  }
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(dark ? SkColorSetA(SK_ColorBLACK, 0x99)
                      : SkColorSetARGB(0x2E, 0x1E, 0x19, 0x3C));
  const float sigma = dark ? 12.f : 9.f;
  flags.setImageFilter(sk_make_sp<cc::BlurPaintFilter>(
      sigma, sigma, SkTileMode::kDecal, nullptr));
  gfx::RectF shadow(rect);
  shadow.Offset(0, dark ? 5 : 3);
  shadow.Inset(gfx::InsetsF::VH(0, 2));
  canvas->DrawRoundRect(shadow, kContentCardRadius, flags);
}

}  // namespace

ThemeColors LightFor(BrowserWindowInterface* browser) {
  if (!browser || !browser->GetProfile()) {
    return std::nullopt;
  }
  if (ThemeColors space = ShownSpaceLight(browser)) {
    return space;
  }
  return GetTheme(browser);
}

Palette PaletteFor(BrowserWindowInterface* browser) {
  if (browser && browser->GetProfile() &&
      browser->GetProfile()->IsOffTheRecord()) {
    // Private windows: the same silk, in silver.
    return {SkColor4f{0.80f, 0.80f, 0.86f, 1}, SkColor4f{0.56f, 0.57f, 0.66f, 1},
            SkColor4f{0.90f, 0.90f, 0.95f, 1}, SkColor4f{0.62f, 0.64f, 0.72f, 1}};
  }
  return PaletteForLight(LightFor(browser));
}

Palette PaletteForLight(const ThemeColors& theme) {
  const welcome::Film film =
      theme ? welcome::FilmFromPair(theme->first, theme->second)
            : welcome::DefaultFilm();
  Palette palette;
  for (size_t i = 0; i < palette.size(); ++i) {
    const SkColor4f& c = film.c[i];
    palette[i] = SkColor4f{std::clamp(c.fR, 0.f, 1.f),
                           std::clamp(c.fG, 0.f, 1.f),
                           std::clamp(c.fB, 0.f, 1.f), 1};
  }
  return palette;
}

SkColor4f At(const Palette& palette, float t) {
  t -= std::floor(t);
  const float s = t * palette.size();
  const size_t i = static_cast<size_t>(s) % palette.size();
  const float f = s - std::floor(s);
  const float k = f * f * (3 - 2 * f);
  const SkColor4f& a = palette[i];
  const SkColor4f& b = palette[(i + 1) % palette.size()];
  return SkColor4f{a.fR + (b.fR - a.fR) * k, a.fG + (b.fG - a.fG) * k,
                   a.fB + (b.fB - a.fB) * k, 1};
}

bool PaintGround(gfx::Canvas* canvas,
                 const views::View* view,
                 const BrowserView* browser_view) {
  if (!canvas || !view || !browser_view) {
    return false;
  }
  BrowserView* window = const_cast<BrowserView*>(browser_view);
  BrowserWindowInterface* browser = window->browser();
  const ui::ColorProvider* provider = view->GetColorProvider();
  if (!browser || !provider ||
      browser->GetType() != BrowserWindowInterface::TYPE_NORMAL) {
    return false;
  }
  const bool dark =
      color_utils::IsDark(provider->GetColor(ui::kColorFrameActive));
  const Palette palette = PaletteFor(browser);
  GroundState& state = StateFor(window);
  state.Want(KeyOf(palette, dark), palette, dark);
  const gfx::Vector2d origin =
      LayoutOffset(browser_view) - LayoutOffset(view);
  state.Paint(canvas, view->GetLocalBounds(), origin);
  PaintCardShadow(canvas, view, window, dark);
  return true;
}

void PaintSpectralRim(gfx::Canvas* canvas,
                      const SkPath& path,
                      bool dark,
                      float strength) {
  const SkRect bounds = path.getBounds();
  if (bounds.isEmpty() || strength <= 0) {
    return;
  }
  struct Stop {
    float at, r, g, b, a;
  };
  // Violet and cyan where the glass begins, rose and gold where it ends.
  static constexpr Stop kNight[] = {
      {0.00f, 0.55f, 0.45f, 1.00f, 0.60f}, {0.10f, 0.35f, 0.85f, 1.00f, 0.30f},
      {0.28f, 1.00f, 1.00f, 1.00f, 0.07f}, {0.72f, 1.00f, 1.00f, 1.00f, 0.07f},
      {0.90f, 1.00f, 0.45f, 0.80f, 0.30f}, {1.00f, 1.00f, 0.78f, 0.35f, 0.60f}};
  static constexpr Stop kDay[] = {
      {0.00f, 0.45f, 0.30f, 0.95f, 0.55f}, {0.10f, 0.15f, 0.65f, 0.95f, 0.28f},
      {0.28f, 0.00f, 0.00f, 0.00f, 0.05f}, {0.72f, 0.00f, 0.00f, 0.00f, 0.05f},
      {0.90f, 0.95f, 0.30f, 0.65f, 0.28f}, {1.00f, 0.95f, 0.62f, 0.15f, 0.55f}};
  const Stop* stops = dark ? kNight : kDay;
  SkColor4f colors[6];
  SkScalar positions[6];
  for (int i = 0; i < 6; ++i) {
    colors[i] = SkColor4f{stops[i].r, stops[i].g, stops[i].b,
                          std::clamp(stops[i].a * strength, 0.f, 1.f)};
    positions[i] = stops[i].at;
  }
  const SkPoint points[] = {{bounds.left(), bounds.top()},
                            {bounds.right(), bounds.top()}};
  // Path units per device pixel, so the line is as fine in a DIP canvas as
  // in a pixel one.
  const float scale = std::max(
      0.5f, std::abs(canvas->sk_canvas()->getLocalToDevice().rc(0, 0)));
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(3.f / scale);
  flags.setShader(cc::PaintShader::MakeLinearGradient(
      points, colors, positions, 6, SkTileMode::kClamp));
  gfx::ScopedCanvas scoped(canvas);
  canvas->ClipPath(path, /*do_anti_alias=*/true);
  canvas->DrawPath(path, flags);
}

}  // namespace mori::film

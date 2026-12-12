#include "chrome/browser/ui/views/ramosus/ramosus_onboarding.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "build/build_config.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/first_run/first_run.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/ramosus/ramosus_import.h"
#include "chrome/browser/ui/views/ramosus/ramosus_json_file.h"
#include "chrome/browser/ui/views/ramosus/ramosus_material.h"
#include "chrome/browser/ui/views/ramosus/ramosus_themes.h"
#include "chrome/browser/ui/views/ramosus/ramosus_welcome_light.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "third_party/skia/include/core/SkTileMode.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/base_window.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_provider_key.h"
#include "ui/compositor/compositor.h"
#include "ui/compositor/compositor_animation_observer.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animator.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "ui/events/event.h"
#include "ui/events/event_observer.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/insets_f.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/geometry/vector2d_f.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/animation/animation_sequence_block.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/label.h"
#include "ui/views/event_monitor.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"
#include "ui/views/widget/widget_observer.h"

// The welcome is a stage laid over the whole display, not a window with a
// frame: BrowserView::Show() asks MaybeShowOnboarding() first, so the browser
// stays hidden until the stage hands it back.
//
// The stage is one continuous piece of light (ramosus_welcome_shader.h): the
// desktop dims, a point of light stretches into a filament, the filament
// branches into glass ribbons ("ramosus": branching), silk opens from it and
// condenses into a card. The card is where the work happens - appearance and
// theme, the three ideas of the browser, what to bring from another browser -
// and every choice changes the material itself, spreading from the control
// that made it. At the end the card becomes the browser window: its glass
// moves to the window's bounds and the browser is shown beneath it as the
// light fades.
//
// All of it is uniforms stepped by the compositor's frame clock, so skipping,
// interruption and reduced motion are only different values; controls are
// real, focusable, accessible Views on top. Nothing is loaded from anywhere.

namespace mori {

namespace {

using welcome::Film;
using welcome::LightState;
using welcome::LightView;
using welcome::Segment;
using welcome::SerifFont;
using welcome::Tweened;

constexpr char kShowSwitch[] = "ramosus-show-onboarding";
constexpr base::FilePath::CharType kRecordFile[] =
    FILE_PATH_LITERAL("Ramosus Welcome.json");

enum class Step { kWelcome = 0, kLight, kTour, kBring, kReady };
constexpr int kStepCount = 5;

enum class Outcome { kFinished, kSkipped, kClosed, kBrowserClosed };

enum class Choice { kArc, kChrome, kSafari, kZen, kFirefox, kFresh };

enum class Concept { kSpaces = 0, kSidebar = 1, kPeek = 2 };

// The appearance choice; the browser's own color scheme setting.
enum class Mode { kNight = 0, kDay = 1, kSystem = 2 };

// The intro, in seconds. The card has formed by kIntroEnd.
constexpr float kIntroEnd = 6.8f;
// Skipping fast-forwards the same light, rather than cutting it.
constexpr float kSkipSpeed = 7.0f;

// ---- Small helpers ---------------------------------------------------------

gfx::FontList Font(int size, gfx::Font::Weight weight) {
  const gfx::FontList base;
  return base.DeriveWithSizeDelta(size - base.GetFontSize())
      .DeriveWithWeight(weight);
}

SkColor Alpha(SkColor color, float alpha) {
  return SkColorSetA(color, static_cast<U8CPU>(std::clamp(alpha, 0.0f, 1.0f) *
                                               SkColorGetA(color)));
}

SkColor Mix(SkColor a, SkColor b, float k) {
  return color_utils::AlphaBlend(b, a, std::clamp(k, 0.0f, 1.0f));
}

SkColor ToColor(const SkColor4f& c) {
  return c.toSkColor();
}

bool ReducedMotion() {
  return gfx::Animation::PrefersReducedMotion();
}

template <typename T>
T* Layered(T* view) {
  view->SetPaintToLayer();
  view->layer()->SetFillsBoundsOpaquely(false);
  return view;
}

// Letters set apart with thin spaces: small capitals for the eyebrows.
std::u16string Tracked(std::u16string_view text) {
  std::u16string out;
  for (size_t i = 0; i < text.size(); ++i) {
    if (i) {
      out += text[i] == u' ' || text[i - 1] == u' ' ? u"" : u" ";
    }
    out += text[i] == u' ' ? std::u16string(u" ") : std::u16string(1, text[i]);
  }
  return out;
}

// ---- Tone ------------------------------------------------------------------
//
// The card's words and controls sit on night silk or on day glass; `day`
// moves them between the two, in step with the material.

struct Tone {
  float day = 0;
  SkColor text;
  SkColor muted;
  SkColor faint;
  SkColor line;
  SkColor wash;
  SkColor primary;
  SkColor on_primary;
  std::array<SkColor, 3> accent;  // From the film: selection and progress.
};

Tone ToneFor(float day, const Film& film) {
  Tone t;
  t.day = day;
  t.text = Mix(material::kText, SkColorSetRGB(0x11, 0x14, 0x1D), day);
  t.muted = Mix(material::kMuted, SkColorSetRGB(0x56, 0x5C, 0x6C), day);
  t.faint = Mix(Alpha(SK_ColorWHITE, 0.40f), Alpha(SK_ColorBLACK, 0.38f), day);
  t.line = Mix(Alpha(SK_ColorWHITE, 0.14f), Alpha(SK_ColorBLACK, 0.12f), day);
  t.wash = Mix(Alpha(SK_ColorWHITE, 0.05f), Alpha(SK_ColorBLACK, 0.035f), day);
  t.primary = Mix(SkColorSetRGB(0xF4, 0xF6, 0xFA), SkColorSetRGB(0x11, 0x14, 0x1D), day);
  t.on_primary = Mix(material::kInk, SkColorSetRGB(0xF6, 0xF6, 0xF9), day);
  const float deepen = day * 0.35f;
  t.accent = {Mix(ToColor(film.c[3]), SK_ColorBLACK, deepen),
              Mix(ToColor(film.c[2]), SK_ColorBLACK, deepen),
              Mix(ToColor(film.c[1]), SK_ColorBLACK, deepen)};
  return t;
}

sk_sp<cc::PaintShader> AccentGradient(const Tone& tone,
                                      gfx::PointF a,
                                      gfx::PointF b) {
  const SkPoint points[2] = {gfx::PointFToSkPoint(a), gfx::PointFToSkPoint(b)};
  const SkColor4f colors[3] = {SkColor4f::FromColor(tone.accent[0]),
                               SkColor4f::FromColor(tone.accent[1]),
                               SkColor4f::FromColor(tone.accent[2])};
  const SkScalar stops[3] = {0, 0.55f, 1};
  return cc::PaintShader::MakeLinearGradient(points, colors, stops, 3,
                                             SkTileMode::kClamp);
}

// Every control below repaints itself in the stage's tone.
class Toned {
 public:
  virtual ~Toned() = default;
  virtual void SetTone(const Tone& tone) = 0;
};

// ---- Controls ----------------------------------------------------------------

// A pill: primary (filled), secondary (outlined) or quiet (words only). The
// primary one shows the Return key it answers to.
class PillButton : public views::Button, public Toned {
  METADATA_HEADER(PillButton, views::Button)

 public:
  enum class Kind { kPrimary, kSecondary, kQuiet };

  PillButton(PressedCallback callback,
             std::u16string text,
             Kind kind,
             bool show_return = false)
      : views::Button(std::move(callback)),
        text_(std::move(text)),
        kind_(kind),
        show_return_(show_return) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    GetViewAccessibility().SetName(text_);
    views::InstallPillHighlightPathGenerator(this);
  }

  void SetText(std::u16string text) {
    text_ = std::move(text);
    GetViewAccessibility().SetName(text_);
    PreferredSizeChanged();
    SchedulePaint();
  }
  const std::u16string& text() const { return text_; }

  void SetTone(const Tone& tone) override {
    tone_ = tone;
    SchedulePaint();
  }

  // Quiet pills over the bare (dark) stage, outside the card.
  void SetOnStage(bool on_stage) {
    on_stage_ = on_stage;
    SchedulePaint();
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    int width = gfx::GetStringWidth(text_, TextFont()) + 40;
    if (show_return_) {
      width += 22;
    }
    return gfx::Size(width, 44);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    gfx::RectF bounds(GetLocalBounds());
    const float radius = bounds.height() / 2;
    const bool hovered = GetState() == STATE_HOVERED;
    const bool pressed = GetState() == STATE_PRESSED;
    const SkColor ink = on_stage_ ? SkColorSetRGB(0xF4, 0xF6, 0xFA) : tone_.text;
    SkColor text = ink;
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    switch (kind_) {
      case Kind::kPrimary: {
        flags.setColor(tone_.primary);
        if (hovered) {
          flags.setColor(Mix(tone_.primary, tone_.accent[0], 0.18f));
        }
        if (pressed) {
          flags.setAlphaf(0.86f);
        }
        canvas->DrawRoundRect(bounds, radius, flags);
        text = tone_.on_primary;
        break;
      }
      case Kind::kSecondary:
        flags.setColor(Alpha(ink, hovered ? 0.12f : 0.05f));
        canvas->DrawRoundRect(bounds, radius, flags);
        flags.setStyle(cc::PaintFlags::kStroke_Style);
        flags.setStrokeWidth(1);
        flags.setColor(Alpha(ink, hovered ? 0.45f : 0.24f));
        bounds.Inset(0.5f);
        canvas->DrawRoundRect(bounds, radius, flags);
        break;
      case Kind::kQuiet:
        if (hovered || pressed) {
          flags.setColor(Alpha(ink, on_stage_ ? 0.14f : 0.08f));
          canvas->DrawRoundRect(bounds, radius, flags);
        } else if (on_stage_) {
          flags.setColor(Alpha(SK_ColorBLACK, 0.28f));
          canvas->DrawRoundRect(bounds, radius, flags);
          flags.setStyle(cc::PaintFlags::kStroke_Style);
          flags.setStrokeWidth(1);
          flags.setColor(Alpha(SK_ColorWHITE, 0.16f));
          bounds.Inset(0.5f);
          canvas->DrawRoundRect(bounds, radius, flags);
        }
        text = hovered ? ink : Alpha(ink, on_stage_ ? 0.85f : 0.72f);
        break;
    }
    const gfx::FontList font = TextFont();
    const int text_w = gfx::GetStringWidth(text_, font);
    const int glyph_w = show_return_ ? 22 : 0;
    const int x = (width() - text_w - glyph_w) / 2;
    canvas->DrawStringRectWithFlags(text_, font, text,
                                    gfx::Rect(x, 0, text_w + 2, height()),
                                    gfx::Canvas::TEXT_ALIGN_LEFT);
    if (show_return_) {
      canvas->DrawStringRectWithFlags(
          u"⏎", Font(13, gfx::Font::Weight::NORMAL), Alpha(text, 0.5f),
          gfx::Rect(x + text_w + 8, 1, 16, height()),
          gfx::Canvas::TEXT_ALIGN_LEFT);
    }
  }

 private:
  static gfx::FontList TextFont() {
    return Font(14, gfx::Font::Weight::SEMIBOLD);
  }

  std::u16string text_;
  Kind kind_;
  bool show_return_;
  bool on_stage_ = false;
  Tone tone_ = ToneFor(0, welcome::DefaultFilm());
};

BEGIN_METADATA(PillButton)
END_METADATA

// One of a group of choices: a radio button with an optional application
// icon, a title, a caption and, optionally, the keys that open it.
class OptionRow : public views::Button, public Toned {
  METADATA_HEADER(OptionRow, views::Button)

 public:
  OptionRow(PressedCallback callback,
            std::u16string title,
            std::u16string caption,
            gfx::ImageSkia icon = {},
            std::u16string keys = {})
      : views::Button(std::move(callback)),
        title_(std::move(title)),
        caption_(std::move(caption)),
        keys_(std::move(keys)),
        icon_(std::move(icon)) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    GetViewAccessibility().SetRole(ax::mojom::Role::kRadioButton);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(), 14);
    UpdateAccessibility();
  }

  void SetSelected(bool selected) {
    if (selected_ == selected) {
      return;
    }
    selected_ = selected;
    UpdateAccessibility();
    SchedulePaint();
  }
  bool selected() const { return selected_; }

  void SetTone(const Tone& tone) override {
    tone_ = tone;
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    gfx::RectF bounds(GetLocalBounds());
    const bool hovered = GetState() == STATE_HOVERED;
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setColor(selected_ ? Alpha(tone_.text, 0.09f)
                            : (hovered ? Alpha(tone_.text, 0.06f) : tone_.wash));
    canvas->DrawRoundRect(bounds, 14, fill);
    cc::PaintFlags line;
    line.setAntiAlias(true);
    line.setStyle(cc::PaintFlags::kStroke_Style);
    line.setStrokeWidth(selected_ ? 1.5f : 1);
    if (selected_) {
      line.setShader(AccentGradient(tone_, gfx::PointF(),
                                    gfx::PointF(bounds.width(), bounds.height())));
    } else {
      line.setColor(tone_.line);
    }
    bounds.Inset(0.75f);
    canvas->DrawRoundRect(bounds, 13.25f, line);

    int text_x = 18;
    if (!icon_.isNull()) {
      constexpr int kIcon = 30;
      canvas->DrawImageInt(icon_, 0, 0, icon_.width(), icon_.height(), 14,
                           (height() - kIcon) / 2, kIcon, kIcon,
                           /*filter=*/true);
      text_x = 56;
    }
    int right = width() - 44;
    if (!keys_.empty()) {
      const gfx::FontList key_font = Font(12, gfx::Font::Weight::MEDIUM);
      const int kw = gfx::GetStringWidth(keys_, key_font);
      canvas->DrawStringRectWithFlags(keys_, key_font, tone_.faint,
                                      gfx::Rect(right - kw - 4, 0, kw + 2, height()),
                                      gfx::Canvas::TEXT_ALIGN_LEFT);
      right -= kw + 14;
    }
    const int text_w = std::max(0, right - text_x);
    const bool compact = height() < 54;
    canvas->DrawStringRectWithFlags(
        title_, Font(14, gfx::Font::Weight::SEMIBOLD), tone_.text,
        gfx::Rect(text_x, compact ? 6 : 10, text_w, 20),
        gfx::Canvas::TEXT_ALIGN_LEFT);
    canvas->DrawStringRectWithFlags(
        caption_, Font(12, gfx::Font::Weight::NORMAL), tone_.muted,
        gfx::Rect(text_x, compact ? 26 : 31, text_w, 17),
        gfx::Canvas::TEXT_ALIGN_LEFT);

    const gfx::PointF center(width() - 24.0f, height() / 2.0f);
    cc::PaintFlags ring;
    ring.setAntiAlias(true);
    ring.setStyle(cc::PaintFlags::kStroke_Style);
    ring.setStrokeWidth(1.5f);
    ring.setColor(selected_ ? tone_.text : Alpha(tone_.text, 0.32f));
    canvas->DrawCircle(center, 8, ring);
    if (selected_) {
      cc::PaintFlags dot;
      dot.setAntiAlias(true);
      dot.setShader(AccentGradient(tone_, center - gfx::Vector2dF(5, 5),
                                   center + gfx::Vector2dF(5, 5)));
      canvas->DrawCircle(center, 4.5f, dot);
    }
  }

 private:
  void UpdateAccessibility() {
    GetViewAccessibility().SetName(title_);
    GetViewAccessibility().SetDescription(caption_);
    GetViewAccessibility().SetCheckedState(
        selected_ ? ax::mojom::CheckedState::kTrue
                  : ax::mojom::CheckedState::kFalse);
  }

  std::u16string title_;
  std::u16string caption_;
  std::u16string keys_;
  gfx::ImageSkia icon_;
  bool selected_ = false;
  Tone tone_ = ToneFor(0, welcome::DefaultFilm());
};

BEGIN_METADATA(OptionRow)
END_METADATA

// Night, Day or the system's choice: a tile with a small disc of the
// material it stands for.
class AppearanceTile : public views::Button, public Toned {
  METADATA_HEADER(AppearanceTile, views::Button)

 public:
  AppearanceTile(PressedCallback callback, Mode mode, std::u16string name)
      : views::Button(std::move(callback)), mode_(mode), name_(std::move(name)) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    GetViewAccessibility().SetRole(ax::mojom::Role::kRadioButton);
    GetViewAccessibility().SetName(name_);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(), 16);
    SetSelected(false);
  }

  Mode mode() const { return mode_; }

  void SetSelected(bool selected) {
    selected_ = selected;
    GetViewAccessibility().SetCheckedState(
        selected ? ax::mojom::CheckedState::kTrue
                 : ax::mojom::CheckedState::kFalse);
    SchedulePaint();
  }

  void SetTone(const Tone& tone) override {
    tone_ = tone;
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    gfx::RectF bounds(GetLocalBounds());
    const bool hovered = GetState() == STATE_HOVERED;
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setColor(selected_ ? Alpha(tone_.text, 0.09f)
                            : (hovered ? Alpha(tone_.text, 0.06f) : tone_.wash));
    canvas->DrawRoundRect(bounds, 16, fill);
    cc::PaintFlags line;
    line.setAntiAlias(true);
    line.setStyle(cc::PaintFlags::kStroke_Style);
    line.setStrokeWidth(selected_ ? 1.5f : 1);
    if (selected_) {
      line.setShader(AccentGradient(tone_, gfx::PointF(),
                                    gfx::PointF(bounds.width(), bounds.height())));
    } else {
      line.setColor(tone_.line);
    }
    bounds.Inset(0.75f);
    canvas->DrawRoundRect(bounds, 15.25f, line);

    // The disc: silk, glass, or both halves.
    const float r = 15;
    const gfx::PointF c(width() / 2.0f, 34);
    const SkRect disc = SkRect::MakeLTRB(c.x() - r, c.y() - r, c.x() + r, c.y() + r);
    auto paint_half = [&](bool night, float start, float sweep) {
      cc::PaintFlags f;
      f.setAntiAlias(true);
      const SkPoint pts[2] = {SkPoint::Make(c.x() - r, c.y() - r),
                              SkPoint::Make(c.x() + r, c.y() + r)};
      const SkColor4f night_colors[3] = {
          SkColor4f::FromColor(SkColorSetRGB(0x05, 0x0B, 0x1C)),
          SkColor4f::FromColor(tone_.accent[2]),
          SkColor4f::FromColor(tone_.accent[0])};
      const SkColor4f day_colors[3] = {
          SkColor4f::FromColor(SkColorSetRGB(0xF4, 0xF3, 0xF8)),
          SkColor4f::FromColor(SkColorSetRGB(0xDC, 0xDB, 0xE8)),
          SkColor4f::FromColor(Mix(SkColorSetRGB(0xF4, 0xF3, 0xF8),
                                   tone_.accent[0], 0.35f))};
      const SkScalar stops[3] = {0.1f, 0.62f, 1};
      f.setShader(cc::PaintShader::MakeLinearGradient(
          pts, night ? night_colors : day_colors, stops, 3, SkTileMode::kClamp));
      SkPathBuilder path;
      path.moveTo(c.x(), c.y());
      path.arcTo(disc, start, sweep, false);
      path.close();
      canvas->sk_canvas()->drawPath(path.detach(), f);
    };
    switch (mode_) {
      case Mode::kNight:
        paint_half(true, 0, 359.9f);
        break;
      case Mode::kDay:
        paint_half(false, 0, 359.9f);
        break;
      case Mode::kSystem:
        paint_half(false, 90, 180);
        paint_half(true, 270, 180);
        break;
    }
    cc::PaintFlags rim;
    rim.setAntiAlias(true);
    rim.setStyle(cc::PaintFlags::kStroke_Style);
    rim.setStrokeWidth(1);
    rim.setColor(Alpha(tone_.text, 0.22f));
    canvas->DrawCircle(c, r, rim);

    canvas->DrawStringRectWithFlags(
        name_, Font(13, gfx::Font::Weight::SEMIBOLD),
        selected_ ? tone_.text : tone_.muted, gfx::Rect(0, 60, width(), 20),
        gfx::Canvas::TEXT_ALIGN_CENTER);
  }

 private:
  Mode mode_;
  std::u16string name_;
  bool selected_ = false;
  Tone tone_ = ToneFor(0, welcome::DefaultFilm());
};

BEGIN_METADATA(AppearanceTile)
END_METADATA

// A theme to choose: its gradient as a round swatch, or "No theme".
class Swatch : public views::Button, public Toned {
  METADATA_HEADER(Swatch, views::Button)

 public:
  Swatch(PressedCallback callback, ThemeColors colors, std::u16string name)
      : views::Button(std::move(callback)), colors_(colors) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    GetViewAccessibility().SetRole(ax::mojom::Role::kRadioButton);
    GetViewAccessibility().SetName(std::move(name));
    views::InstallCircleHighlightPathGenerator(this);
    SetSelected(false);
  }

  const ThemeColors& colors() const { return colors_; }

  void SetSelected(bool selected) {
    selected_ = selected;
    GetViewAccessibility().SetCheckedState(
        selected ? ax::mojom::CheckedState::kTrue
                 : ax::mojom::CheckedState::kFalse);
    SchedulePaint();
  }

  void SetTone(const Tone& tone) override {
    tone_ = tone;
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const gfx::PointF center(width() / 2.0f, height() / 2.0f);
    const float radius = std::min(width(), height()) / 2.0f - 6;
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    if (colors_) {
      const SkPoint pts[2] = {SkPoint::Make(0, 0),
                              SkPoint::Make(width(), height())};
      const SkColor4f c[2] = {SkColor4f::FromColor(colors_->first),
                              SkColor4f::FromColor(colors_->second)};
      fill.setShader(cc::PaintShader::MakeLinearGradient(pts, c, nullptr, 2,
                                                         SkTileMode::kClamp));
    } else {
      const welcome::Film film = welcome::DefaultFilm();
      const SkPoint pts[2] = {SkPoint::Make(0, 0),
                              SkPoint::Make(width(), height())};
      fill.setShader(cc::PaintShader::MakeLinearGradient(
          pts, film.c.data(), nullptr, 4, SkTileMode::kClamp));
    }
    canvas->DrawCircle(center, radius, fill);
    cc::PaintFlags line;
    line.setAntiAlias(true);
    line.setStyle(cc::PaintFlags::kStroke_Style);
    line.setStrokeWidth(1);
    line.setColor(Alpha(tone_.text, 0.22f));
    canvas->DrawCircle(center, radius, line);
    if (selected_ || GetState() == STATE_HOVERED) {
      cc::PaintFlags ring;
      ring.setAntiAlias(true);
      ring.setStyle(cc::PaintFlags::kStroke_Style);
      ring.setStrokeWidth(selected_ ? 2 : 1);
      ring.setColor(selected_ ? tone_.text : Alpha(tone_.text, 0.45f));
      canvas->DrawCircle(center, radius + 3.5f, ring);
    }
  }

 private:
  ThemeColors colors_;
  bool selected_ = false;
  Tone tone_ = ToneFor(0, welcome::DefaultFilm());
};

BEGIN_METADATA(Swatch)
END_METADATA

// Arrow keys move the choice within a group of radio buttons, as native radio
// groups do; Tab moves out of it.
class RadioGroup : public views::View {
  METADATA_HEADER(RadioGroup, views::View)

 public:
  using SelectCallback = base::RepeatingCallback<void(size_t)>;

  RadioGroup(std::u16string name, SelectCallback select)
      : select_(std::move(select)) {
    GetViewAccessibility().SetRole(ax::mojom::Role::kRadioGroup);
    GetViewAccessibility().SetName(std::move(name));
  }

  bool OnKeyPressed(const ui::KeyEvent& event) override {
    int delta = 0;
    switch (event.key_code()) {
      case ui::VKEY_DOWN:
      case ui::VKEY_RIGHT:
        delta = 1;
        break;
      case ui::VKEY_UP:
      case ui::VKEY_LEFT:
        delta = -1;
        break;
      default:
        return false;
    }
    const auto& items = children();
    if (items.empty()) {
      return false;
    }
    size_t index = 0;
    for (size_t i = 0; i < items.size(); ++i) {
      if (items[i]->HasFocus()) {
        index = i;
      }
    }
    const size_t count = items.size();
    const size_t next = (index + count + delta) % count;
    items[next]->RequestFocus();
    select_.Run(next);
    return true;
  }

 private:
  SelectCallback select_;
};

BEGIN_METADATA(RadioGroup)
END_METADATA

// Where the welcome is: five short segments, the current one filling with
// the film's colours.
class ProgressView : public views::View, public Toned {
  METADATA_HEADER(ProgressView, views::View)

 public:
  ProgressView() {
    GetViewAccessibility().SetRole(ax::mojom::Role::kProgressIndicator);
    SetStep(0);
  }

  void SetStep(int step) {
    step_ = step;
    GetViewAccessibility().SetName(u"Step " +
                                   std::u16string(1, u'1' + step) + u" of " +
                                   std::u16string(1, u'0' + kStepCount));
    SchedulePaint();
  }

  void SetFill(float fill) {
    if (fill == fill_) {
      return;
    }
    fill_ = fill;
    SchedulePaint();
  }

  void SetTone(const Tone& tone) override {
    tone_ = tone;
    SchedulePaint();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    constexpr float kGap = 6;
    const float seg = (width() - kGap * (kStepCount - 1)) / kStepCount;
    for (int i = 0; i < kStepCount; ++i) {
      const gfx::RectF bar(i * (seg + kGap), (height() - 3) / 2.0f, seg, 3);
      cc::PaintFlags back;
      back.setAntiAlias(true);
      back.setColor(Alpha(tone_.text, 0.14f));
      canvas->DrawRoundRect(bar, 1.5f, back);
      const float amount = i < step_ ? 1.0f : (i == step_ ? fill_ : 0.0f);
      if (amount <= 0) {
        continue;
      }
      gfx::RectF lit = bar;
      lit.set_width(bar.width() * amount);
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setShader(AccentGradient(tone_, gfx::PointF(0, 0),
                                     gfx::PointF(width(), 0)));
      canvas->DrawRoundRect(lit, 1.5f, flags);
    }
  }

 private:
  int step_ = 0;
  float fill_ = 1;
  Tone tone_ = ToneFor(0, welcome::DefaultFilm());
};

BEGIN_METADATA(ProgressView)
END_METADATA

// "Ramosus", rising letter by letter out of the filament as out of a
// horizon, with a band of the film's light passing through it. Decorative:
// the card's heading carries the words for assistive technology.
class Wordmark : public views::View {
  METADATA_HEADER(Wordmark, views::View)

 public:
  Wordmark() {
    GetViewAccessibility().SetIsIgnored(true);
    SetCanProcessEventsWithinSubtree(false);
  }

  // `rise` 0..1 brings the letters up; `leave` 0..1 lets them go.
  void Set(float rise, float leave, float shimmer, const Film& film) {
    rise_ = rise;
    leave_ = leave;
    shimmer_ = shimmer;
    film_ = film;
    SchedulePaint();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    if (rise_ <= 0 || leave_ >= 1 || width() <= 0) {
      return;
    }
    static constexpr char16_t kText[] = u"Ramosus";
    const int size = std::clamp(static_cast<int>(height() * 0.80f), 48, 138);
    const gfx::FontList font = SerifFont(size, gfx::Font::Weight::NORMAL);
    const float tracking = size * (0.035f + 0.10f * leave_);
    std::vector<float> widths;
    float total = 0;
    for (const char16_t* c = kText; *c; ++c) {
      widths.push_back(gfx::GetStringWidthF(std::u16string(1, *c), font));
      total += widths.back();
    }
    total += tracking * (widths.size() - 1);
    const float line_h = font.GetHeight();
    const float base_y = height() - line_h + font.GetHeight() * 0.06f;

    const SkRect all = SkRect::MakeWH(width(), height());
    canvas->sk_canvas()->saveLayer(all, cc::PaintFlags());
    float x = (width() - total) / 2;
    const int count = static_cast<int>(widths.size());
    for (int i = 0; i < count; ++i) {
      // Each letter rises on its own beat, overshooting nothing.
      const float begin = 0.08f * i;
      const float p = std::clamp((rise_ * (1 + 0.08f * (count - 1)) - begin), 0.0f, 1.0f);
      const float eased = static_cast<float>(
          gfx::Tween::CalculateValue(gfx::Tween::ACCEL_LIN_DECEL_100_3, p));
      const float dy = (1 - eased) * line_h * 0.92f - leave_ * line_h * 0.18f;
      const float alpha = std::min(1.0f, p * 1.6f) * (1 - leave_);
      canvas->DrawStringRectWithFlags(
          std::u16string(1, kText[i]), font,
          Alpha(SK_ColorWHITE, alpha),
          gfx::Rect(static_cast<int>(std::floor(x)), static_cast<int>(base_y + dy),
                    static_cast<int>(std::ceil(widths[i])) + 2,
                    static_cast<int>(line_h) + 2),
          gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
      x += widths[i] + tracking;
    }
    // A band of film light travels through the letters.
    const float left = (width() - total) / 2;
    const float band = left + (shimmer_ * 1.6f - 0.3f) * total;
    const SkPoint pts[2] = {SkPoint::Make(band - total * 0.45f, 0),
                            SkPoint::Make(band + total * 0.45f, height() * 0.4f)};
    const SkColor4f white = SkColors::kWhite;
    const SkColor4f colors[6] = {white, white, film_.c[0], film_.c[1],
                                 film_.c[3], white};
    const SkScalar stops[6] = {0, 0.30f, 0.44f, 0.54f, 0.64f, 1};
    cc::PaintFlags in;
    in.setBlendMode(SkBlendMode::kSrcIn);
    in.setShader(cc::PaintShader::MakeLinearGradient(pts, colors, stops, 6,
                                                     SkTileMode::kClamp));
    canvas->sk_canvas()->drawRect(all, in);
    canvas->sk_canvas()->restore();
  }

 private:
  float rise_ = 0;
  float leave_ = 0;
  float shimmer_ = 0;
  Film film_ = welcome::DefaultFilm();
};

BEGIN_METADATA(Wordmark)
END_METADATA

// ---- The tour preview ----------------------------------------------------------
//
// A drawn miniature of a Ramosus window in glass, labelled "Preview": it
// shows what a feature looks like without opening or loading anything.

#if BUILDFLAG(IS_MAC)
constexpr char16_t kSpacesKeys[] = u"⌘⌥→";
constexpr char16_t kSidebarKeys[] = u"⌘S";
constexpr char16_t kPeekKeys[] = u"⌥-click";
#else
constexpr char16_t kSpacesKeys[] = u"Ctrl+Alt+Right";
constexpr char16_t kSidebarKeys[] = u"Ctrl+S";
constexpr char16_t kPeekKeys[] = u"Alt+click";
#endif

struct ConceptText {
  const char16_t* name;
  const char16_t* caption;
  const char16_t* body;
  const char16_t* keys;
};

ConceptText TextFor(Concept item) {
  switch (item) {
    case Concept::kSpaces:
      return {u"Spaces", u"Separate sets of tabs and folders",
              u"Each Space keeps its own tabs and folders, and one is shown at "
              u"a time. Favorites stay with you in every Space.",
              kSpacesKeys};
    case Concept::kSidebar:
      return {u"The sidebar", u"Tabs down the side, out of the way",
              u"Tabs, folders and favorites live in a sidebar. Hide it for a "
              u"full-width page; touch the window's left edge and it slides "
              u"back over the page.",
              kSidebarKeys};
    case Concept::kPeek:
      return {u"Peek", u"A link in a card, over the page",
              u"Peek opens a link in a large card over the page you are on. "
              u"Close it, or keep it as a tab or a split.",
              kPeekKeys};
  }
  return {u"", u"", u"", u""};
}

class PreviewView : public views::View, public Toned {
  METADATA_HEADER(PreviewView, views::View)

 public:
  PreviewView() {
    GetViewAccessibility().SetRole(ax::mojom::Role::kImage);
    UpdateAccessibility();
  }

  void Set(Concept item, ThemeColors theme) {
    if (item == concept_ && theme == theme_) {
      return;
    }
    concept_ = item;
    theme_ = theme;
    UpdateAccessibility();
    SchedulePaint();
  }

  void SetTone(const Tone& tone) override {
    tone_ = tone;
    SchedulePaint();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const gfx::RectF window(GetLocalBounds());
    if (window.IsEmpty()) {
      return;
    }
    const float day = tone_.day;
    const float r = 14;
    // Glass: the material shows through, tinted, under a fine rim.
    cc::PaintFlags glass;
    glass.setAntiAlias(true);
    glass.setColor(Mix(Alpha(SkColorSetRGB(0x0A, 0x12, 0x24), 0.62f),
                       Alpha(SK_ColorWHITE, 0.62f), day));
    canvas->DrawRoundRect(window, r, glass);
    if (theme_) {
      cc::PaintFlags wash;
      wash.setAntiAlias(true);
      const SkPoint pts[2] = {SkPoint::Make(0, 0),
                              SkPoint::Make(window.width(), window.height())};
      const SkColor4f c[2] = {SkColor4f::FromColor(Alpha(theme_->first, 0.30f)),
                              SkColor4f::FromColor(Alpha(theme_->second, 0.30f))};
      wash.setShader(cc::PaintShader::MakeLinearGradient(pts, c, nullptr, 2,
                                                         SkTileMode::kClamp));
      canvas->DrawRoundRect(window, r, wash);
    }
    cc::PaintFlags rim;
    rim.setAntiAlias(true);
    rim.setStyle(cc::PaintFlags::kStroke_Style);
    rim.setStrokeWidth(1);
    rim.setShader(AccentGradient(tone_, gfx::PointF(0, 0),
                                 gfx::PointF(window.width(), window.height())));
    gfx::RectF edge = window;
    edge.Inset(0.5f);
    canvas->DrawRoundRect(edge, r - 0.5f, rim);

    canvas->Save();
    canvas->ClipPath(SkPath::RRect(gfx::RectFToSkRect(window), r, r), true);
    const bool sidebar_hidden = concept_ == Concept::kSidebar;
    const float sidebar_w = window.width() * 0.26f;
    const float inset = 10;
    gfx::RectF page(window.x() + (sidebar_hidden ? inset : sidebar_w),
                    window.y() + inset, 0, 0);
    page.set_width(window.right() - inset - page.x());
    page.set_height(window.bottom() - inset - page.y());
    PaintPage(canvas, page);
    if (sidebar_hidden) {
      gfx::RectF floating(window.x() + inset, window.y() + inset,
                          sidebar_w - inset, window.height() - inset * 2);
      cc::PaintFlags card;
      card.setAntiAlias(true);
      card.setColor(Mix(SkColorSetARGB(0xF0, 0x12, 0x1C, 0x30),
                        SkColorSetARGB(0xF4, 0xFA, 0xFA, 0xFC), day));
      canvas->DrawRoundRect(floating, 10, card);
      cc::PaintFlags line;
      line.setAntiAlias(true);
      line.setStyle(cc::PaintFlags::kStroke_Style);
      line.setStrokeWidth(1);
      line.setColor(Alpha(tone_.accent[0], 0.8f));
      canvas->DrawRoundRect(floating, 10, line);
      PaintSidebar(canvas, floating, /*highlight_spaces=*/false);
      cc::PaintFlags pointer;
      pointer.setAntiAlias(true);
      pointer.setColor(tone_.accent[0]);
      canvas->DrawRoundRect(gfx::RectF(window.x() + 2,
                                       window.y() + window.height() * 0.36f, 3,
                                       window.height() * 0.28f),
                            1.5f, pointer);
    } else {
      PaintSidebar(canvas,
                   gfx::RectF(window.x(), window.y() + inset, sidebar_w,
                              window.height() - inset * 2),
                   concept_ == Concept::kSpaces);
    }
    if (concept_ == Concept::kPeek) {
      PaintPeek(canvas, page);
    }
    canvas->Restore();

    // The label: this is a picture, not a browser.
    const std::u16string label = u"PREVIEW";
    const gfx::FontList font = Font(10, gfx::Font::Weight::BOLD);
    const int label_w = gfx::GetStringWidth(label, font) + 18;
    const gfx::Rect pill(static_cast<int>(window.right()) - label_w - 12,
                         static_cast<int>(window.bottom()) - 32, label_w, 20);
    cc::PaintFlags pill_fill;
    pill_fill.setAntiAlias(true);
    pill_fill.setColor(Mix(Alpha(material::kInk, 0.85f),
                           Alpha(SK_ColorWHITE, 0.9f), day));
    canvas->DrawRoundRect(gfx::RectF(pill), 10, pill_fill);
    canvas->DrawStringRectWithFlags(label, font, tone_.muted, pill,
                                    gfx::Canvas::TEXT_ALIGN_CENTER);
  }

 private:
  void UpdateAccessibility() {
    GetViewAccessibility().SetName(std::u16string(u"Preview of ") +
                                   TextFor(concept_).name);
  }

  SkColor Ink(float alpha) const { return Alpha(tone_.text, alpha); }

  static void Bar(gfx::Canvas* canvas, float x, float y, float w, float h,
                  SkColor color) {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(color);
    canvas->DrawRoundRect(gfx::RectF(x, y, w, h), h / 2, flags);
  }

  void PaintPage(gfx::Canvas* canvas, const gfx::RectF& page) const {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(Mix(SkColorSetARGB(0xE6, 0x0B, 0x13, 0x25),
                       SkColorSetARGB(0xF2, 0xFF, 0xFF, 0xFF), tone_.day));
    canvas->DrawRoundRect(page, 10, flags);
    const float x = page.x() + page.width() * 0.08f;
    const float w = page.width() * 0.84f;
    float y = page.y() + page.height() * 0.10f;
    Bar(canvas, x, y, w * 0.55f, 10, Ink(0.55f));
    y += 24;
    cc::PaintFlags image;
    image.setAntiAlias(true);
    image.setShader(AccentGradient(tone_, gfx::PointF(x, y),
                                   gfx::PointF(x + w, y + page.height() * 0.3f)));
    image.setAlphaf(0.55f);
    canvas->DrawRoundRect(gfx::RectF(x, y, w, page.height() * 0.3f), 8, image);
    y += page.height() * 0.3f + 16;
    for (int i = 0; i < 5 && y < page.bottom() - 24; ++i, y += 14) {
      Bar(canvas, x, y, w * (i % 2 ? 0.74f : 0.92f), 6, Ink(0.20f));
    }
  }

  void PaintSidebar(gfx::Canvas* canvas,
                    const gfx::RectF& bar,
                    bool highlight_spaces) const {
    const float x = bar.x() + 10;
    const float w = bar.width() - 20;
    float y = bar.y() + 6;
    Bar(canvas, x, y, w, 16, Ink(0.10f));
    y += 28;
    const float tile = (w - 18) / 4;
    for (int i = 0; i < 4; ++i) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(Ink(0.12f));
      canvas->DrawRoundRect(
          gfx::RectF(x + i * (tile + 6), y, tile, tile * 0.8f), 5, flags);
    }
    y += tile * 0.8f + 14;
    for (int i = 0; i < 6 && y < bar.bottom() - 40; ++i, y += 18) {
      if (i == 1) {
        Bar(canvas, x - 4, y - 4, w + 8, 16, Ink(0.12f));
      }
      Bar(canvas, x, y, 8, 8, Alpha(tone_.accent[0], i == 1 ? 0.95f : 0.45f));
      Bar(canvas, x + 14, y + 1, w * (0.5f + 0.08f * (i % 3)), 6,
          Ink(i == 1 ? 0.6f : 0.28f));
    }
    const float foot = bar.bottom() - 18;
    float dot_x = x + w / 2 - 30;
    for (int i = 0; i < 3; ++i) {
      const float dw = i == 0 ? 22 : 8;
      Bar(canvas, dot_x, foot, dw, 8,
          i == 0 ? (highlight_spaces ? tone_.accent[0] : Ink(0.5f))
                 : Ink(0.22f));
      dot_x += dw + 8;
    }
    if (highlight_spaces) {
      cc::PaintFlags ring;
      ring.setAntiAlias(true);
      ring.setStyle(cc::PaintFlags::kStroke_Style);
      ring.setStrokeWidth(1.5f);
      ring.setColor(Alpha(tone_.accent[0], 0.8f));
      canvas->DrawRoundRect(gfx::RectF(x + w / 2 - 38, foot - 7, 76, 22), 11,
                            ring);
    }
  }

  void PaintPeek(gfx::Canvas* canvas, const gfx::RectF& page) const {
    cc::PaintFlags dim;
    dim.setAntiAlias(true);
    dim.setColor(Alpha(SK_ColorBLACK, 0.35f + 0.10f * (1 - tone_.day)));
    canvas->DrawRoundRect(page, 10, dim);
    gfx::RectF card = page;
    card.Inset(gfx::InsetsF::VH(page.height() * 0.08f, page.width() * 0.12f));
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setColor(Mix(SkColorSetRGB(0x16, 0x22, 0x38), SK_ColorWHITE, tone_.day));
    canvas->DrawRoundRect(card, 12, fill);
    cc::PaintFlags rim;
    rim.setAntiAlias(true);
    rim.setStyle(cc::PaintFlags::kStroke_Style);
    rim.setStrokeWidth(1);
    rim.setShader(AccentGradient(tone_, card.origin(), card.bottom_right()));
    canvas->DrawRoundRect(card, 12, rim);
    const float x = card.x() + 16;
    float y = card.y() + 20;
    Bar(canvas, x, y, card.width() * 0.5f, 9, Ink(0.6f));
    y += 22;
    for (int i = 0; i < 6 && y < card.bottom() - 16; ++i, y += 14) {
      Bar(canvas, x, y, (card.width() - 32) * (i % 2 ? 0.7f : 0.95f), 6,
          Ink(0.22f));
    }
    const float bx = card.right() + 14;
    for (int i = 0; i < 3; ++i) {
      cc::PaintFlags button;
      button.setAntiAlias(true);
      button.setColor(i == 0 ? Ink(0.85f) : Ink(0.4f));
      canvas->DrawCircle(gfx::PointF(bx, card.y() + 14 + i * 26), 9, button);
    }
  }

  Concept concept_ = Concept::kSpaces;
  ThemeColors theme_;
  Tone tone_ = ToneFor(0, welcome::DefaultFilm());
};

BEGIN_METADATA(PreviewView)
END_METADATA

// ---- Sources -------------------------------------------------------------------

struct SourceSpec {
  const char16_t* name;
  const char16_t* caption;
  const char16_t* bringing;
};

SourceSpec SourceFor(Choice choice) {
  switch (choice) {
    case Choice::kArc:
      return {u"Arc", u"Spaces, folders, favorites and tabs",
              u"Your Spaces, folders and tabs from Arc"};
    case Choice::kChrome:
      return {u"Chrome", u"Bookmarks from the most recently used profile",
              u"Your bookmarks from Chrome"};
    case Choice::kSafari:
      return {u"Safari", u"Bookmarks with Chromium's native importer",
              u"Your bookmarks from Safari"};
    case Choice::kZen:
      return {u"Zen", u"Workspaces, folders and essentials",
              u"Your workspaces and tabs from Zen"};
    case Choice::kFirefox:
      return {u"Firefox", u"Windows and tabs", u"Your windows and tabs from Firefox"};
    case Choice::kFresh:
      return {u"Start fresh", u"Nothing to bring for now", u"A fresh start"};
  }
  return {u"Start fresh", u"Nothing to bring for now", u"A fresh start"};
}

std::optional<ImportSource> ImportFor(Choice choice) {
  switch (choice) {
    case Choice::kArc:
      return ImportSource::kArc;
    case Choice::kChrome:
      return ImportSource::kChrome;
    case Choice::kSafari:
      return ImportSource::kSafari;
    case Choice::kZen:
      return ImportSource::kZen;
    case Choice::kFirefox:
      return ImportSource::kFirefox;
    case Choice::kFresh:
      return std::nullopt;
  }
  return std::nullopt;
}

SourceStatus StatusFor(Choice choice, const SourceStatuses& statuses) {
  switch (choice) {
    case Choice::kArc:
      return statuses.arc;
    case Choice::kChrome:
      return statuses.chrome;
    case Choice::kSafari:
      return statuses.safari;
    case Choice::kZen:
      return statuses.zen;
    case Choice::kFirefox:
      return statuses.firefox;
    case Choice::kFresh:
      return SourceStatus::kAvailable;
  }
  return SourceStatus::kNotFound;
}

std::u16string CaptionFor(SourceStatus status, const char16_t* what) {
  switch (status) {
    case SourceStatus::kAvailable:
      return what;
    case SourceStatus::kBlocked:
      return u"Found. Your system will ask for permission";
    case SourceStatus::kNotFound:
      return u"Not found on this computer";
  }
  return what;
}

const char* ChoiceKey(Choice choice) {
  switch (choice) {
    case Choice::kArc:
      return "arc";
    case Choice::kChrome:
      return "chrome";
    case Choice::kSafari:
      return "safari";
    case Choice::kZen:
      return "zen";
    case Choice::kFirefox:
      return "firefox";
    case Choice::kFresh:
      return "fresh";
  }
  return "fresh";
}

const char* ModeKey(Mode mode) {
  switch (mode) {
    case Mode::kNight:
      return "night";
    case Mode::kDay:
      return "day";
    case Mode::kSystem:
      return "system";
  }
  return "system";
}

const char16_t* const kThemeNames[] = {u"Violet", u"Blue", u"Teal",  u"Ember",
                                       u"Rose",   u"Fern", u"Amber", u"Orchid"};
static_assert(std::size(kThemeNames) == kThemeGradients.size());

std::u16string ThemeName(const ThemeColors& colors) {
  for (size_t i = 0; i < kThemeGradients.size(); ++i) {
    if (colors == kThemeGradients[i]) {
      return kThemeNames[i];
    }
  }
  return u"Prism";
}

Film FilmFor(const ThemeColors& colors) {
  return colors ? welcome::FilmFromPair(colors->first, colors->second)
                : welcome::DefaultFilm();
}

float MotifFor(Step step) {
  switch (step) {
    case Step::kWelcome:
      return 0;
    case Step::kLight:
      return 1;
    case Step::kTour:
      return 2;
    case Step::kBring:
      return 3;
    case Step::kReady:
      return 4;
  }
  return 0;
}

// ---- The stage -----------------------------------------------------------------

class StageView : public views::View,
                  public ui::CompositorAnimationObserver,
                  public ui::EventObserver {
  METADATA_HEADER(StageView, views::View)

 public:
  using FinishCallback = base::RepeatingCallback<void(Outcome, Choice)>;
  // Asks for the stage's window to cover `screen_bounds`.
  using ResizeCallback = base::RepeatingCallback<void(const gfx::Rect&)>;

  StageView(base::WeakPtr<BrowserWindowInterface> browser,
            const gfx::Rect& display,
            FinishCallback finish,
            ResizeCallback resize)
      : ui::CompositorAnimationObserver(FROM_HERE),
        browser_(std::move(browser)),
        finish_(std::move(finish)),
        resize_(std::move(resize)),
        display_(display),
        origin_(display.origin()),
        card_screen_(CardOnDisplay(display)) {
    set_check_active_duration(false);
    GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);
    GetViewAccessibility().SetName(u"Welcome to Ramosus");

    light_ = Layered(AddChildView(std::make_unique<LightView>()));
    wordmark_ = Layered(AddChildView(std::make_unique<Wordmark>()));
    skip_intro_ = Layered(AddChildView(std::make_unique<PillButton>(
        base::BindRepeating(&StageView::SkipIntro, base::Unretained(this)),
        u"Skip Intro", PillButton::Kind::kQuiet, /*show_return=*/true)));
    skip_intro_->SetOnStage(true);

    card_ = Layered(AddChildView(std::make_unique<views::View>()));
    card_->GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);
    card_->GetViewAccessibility().SetName(u"Welcome to Ramosus");
    BuildFrame();
    BuildWelcome();
    BuildLight();
    BuildTour();
    BuildBring();
    BuildReady();

    if (browser_) {
      theme_ = GetTheme(browser_.get());
      theme_subscription_ = AddThemeObserver(
          browser_.get(), base::BindRepeating(&StageView::OnBrowserThemeChanged,
                                              weak_factory_.GetWeakPtr()));
      if (ThemeService* themes = Themes()) {
        switch (themes->GetBrowserColorScheme()) {
          case ThemeService::BrowserColorScheme::kLight:
            mode_ = Mode::kDay;
            break;
          case ThemeService::BrowserColorScheme::kDark:
            mode_ = Mode::kNight;
            break;
          case ThemeService::BrowserColorScheme::kSystem:
            mode_ = Mode::kSystem;
            break;
        }
      }
    }
    // The intro is always night; the card then takes the browser's own
    // appearance (see EnterSteps).
    state_.film_a = state_.film_b = FilmFor(theme_);
    tone_ = ToneFor(0, state_.film_b);
    UpdateSelections();
    SelectConcept(Concept::kSpaces);
    Select(Choice::kFresh);
    ProbeImportSources(
        base::BindOnce(&StageView::GotStatuses, weak_factory_.GetWeakPtr()));
    ApplyTone();
    card_->SetVisible(false);
  }

  StageView(const StageView&) = delete;
  StageView& operator=(const StageView&) = delete;

  ~StageView() override { StopClock(); }

  views::View* initial_focus() { return skip_intro_; }

  // Where the window is about to be, in screen coordinates: the card stays
  // where it is on the display whatever the window's size.
  void SetScreenOrigin(const gfx::Point& origin) { origin_ = origin; }

  // The window has shrunk to the card (the desktop is the user's again).
  bool compact() const { return compact_; }
  const gfx::Rect& display() const { return display_; }

  // Starts the light once the stage is on screen.
  void Start() {
    still_ = ReducedMotion() || !light_->animated();
    if (still_) {
      // No intro: the card is simply there.
      intro_t_ = kIntroEnd;
      ApplyIntro(kIntroEnd);
      EnterSteps(/*animate=*/false);
    } else {
      intro_t_ = 0;
      ApplyIntro(0);
      phase_ = Phase::kIntro;
      // Skipping is offered once there is something to skip.
      skip_intro_->layer()->SetOpacity(0);
      views::AnimationBuilder()
          .Once()
          .At(base::Milliseconds(900))
          .SetDuration(base::Milliseconds(600))
          .SetOpacity(skip_intro_, 1.0f, gfx::Tween::LINEAR_OUT_SLOW_IN);
    }
    PushState();
    StartClock();
  }

  // The hand-over. `morph` sends the card's glass to `target` (the browser
  // window, in stage coordinates) before the light fades; `reveal` runs when
  // the browser should be shown beneath it, `done` when the stage is clear.
  void PlayExit(bool morph,
                gfx::RectF target,
                base::OnceClosure reveal,
                base::OnceClosure done) {
    phase_ = Phase::kExit;
    reveal_ = std::move(reveal);
    done_ = std::move(done);
    SetEnabled(false);
    if (still_) {
      RunReveal();
      RunDone();
      return;
    }
    // The words go first.
    views::AnimationBuilder()
        .Once()
        .SetDuration(base::Milliseconds(200))
        .SetOpacity(card_, 0.0f, gfx::Tween::FAST_OUT_LINEAR_IN)
        .SetOpacity(wordmark_, 0.0f)
        .SetOpacity(skip_intro_, 0.0f);
    intro_speed_ = 0;
    // Then the glass glides to where the window will be, and the light lets
    // go of it.
    const base::TimeDelta move = base::Milliseconds(morph ? 860 : 0);
    if (morph && !target.IsEmpty()) {
      const base::TimeDelta lead = base::Milliseconds(90);
      rect_x_.To(target.x(), move - lead, gfx::Tween::FAST_OUT_SLOW_IN, lead);
      rect_y_.To(target.y(), move - lead, gfx::Tween::FAST_OUT_SLOW_IN, lead);
      rect_w_.To(target.width(), move - lead, gfx::Tween::FAST_OUT_SLOW_IN, lead);
      rect_h_.To(target.height(), move - lead, gfx::Tween::FAST_OUT_SLOW_IN, lead);
      radius_.To(10, move, gfx::Tween::EASE_IN_OUT);
      motif_.To(4, move, gfx::Tween::EASE_IN_OUT);
    }
    glow_.To(0, move + base::Milliseconds(200), gfx::Tween::EASE_IN_OUT);
    dim_.To(0, move + base::Milliseconds(420), gfx::Tween::EASE_IN_OUT);
    exit_.To(1, base::Milliseconds(morph ? 480 : 420), gfx::Tween::EASE_IN_OUT,
             morph ? move - base::Milliseconds(80) : base::TimeDelta());
    reveal_at_ =
        base::TimeTicks::Now() + move - base::Milliseconds(morph ? 120 : 0);
    done_at_ =
        base::TimeTicks::Now() + move + base::Milliseconds(morph ? 520 : 460);
    StartClock();
  }

  // views::View:
  void AddedToWidget() override {
    views::View::AddedToWidget();
    AddAccelerator(ui::Accelerator(ui::VKEY_ESCAPE, ui::EF_NONE));
    AddAccelerator(ui::Accelerator(ui::VKEY_RETURN, ui::EF_NONE));
    event_monitor_ = views::EventMonitor::CreateWindowMonitor(
        this, GetWidget()->GetNativeWindow(),
        {ui::EventType::kMouseMoved, ui::EventType::kMousePressed,
         ui::EventType::kKeyPressed});
  }

  void RemovedFromWidget() override {
    event_monitor_.reset();
    StopClock();
    views::View::RemovedFromWidget();
  }

  bool AcceleratorPressed(const ui::Accelerator& accelerator) override {
    if (phase_ == Phase::kExit) {
      return true;
    }
    if (accelerator.key_code() == ui::VKEY_ESCAPE) {
      finish_.Run(Outcome::kSkipped, Choice::kFresh);
      return true;
    }
    if (accelerator.key_code() == ui::VKEY_RETURN) {
      if (phase_ == Phase::kIntro) {
        SkipIntro();
      } else {
        Next();
      }
      return true;
    }
    return false;
  }

  void Layout(PassKey) override {
    const int w = width();
    const int h = height();
    if (w <= 0 || h <= 0) {
      return;
    }
    light_->SetBounds(0, 0, w, h);
    const gfx::Rect card = CardBounds();
    if (phase_ != Phase::kExit) {
      rect_x_.Jump(card.x());
      rect_y_.Jump(card.y());
      rect_w_.Jump(card.width());
      rect_h_.Jump(card.height());
    }
    card_->SetBoundsRect(card);
    LayoutCard(card.width(), card.height());

    const int mark_h = std::clamp(static_cast<int>(h * 0.15f), 70, 172);
    wordmark_->SetBounds(0, h / 2 - mark_h - 6, w, mark_h);
    const gfx::Size skip = skip_intro_->GetPreferredSize();
    skip_intro_->SetBounds(w - skip.width() - 40, h - skip.height() - 40,
                           skip.width(), skip.height());
    UpdateFocus(/*animate=*/false);
    PushState();
  }

  // ui::CompositorAnimationObserver:
  void OnAnimationStep(base::TimeTicks now) override {
    const base::TimeDelta dt =
        last_frame_.is_null()
            ? base::TimeDelta()
            : std::min(now - last_frame_, base::Milliseconds(50));
    last_frame_ = now;
    const float dts = static_cast<float>(dt.InSecondsF());
    if (!still_) {
      flow_ += dts;
    }
    bool moving = !still_;
    if (phase_ == Phase::kIntro) {
      intro_t_ += dts * intro_speed_;
      ApplyIntro(intro_t_);
      if (intro_t_ >= kIntroEnd) {
        EnterSteps(/*animate=*/true);
      }
      moving = true;
    }
    bool tweening = false;
    for (Tweened* t : {&dim_, &glow_, &card_amount_, &motif_, &exit_, &radius_,
                       &rect_x_, &rect_y_, &rect_w_, &rect_h_, &ripple_radius_,
                       &ripple_ring_, &text_day_, &progress_fill_, &focus_x_,
                       &focus_y_}) {
      tweening |= t->Step(now);
    }
    moving |= tweening;
    if (release_pending_ && phase_ == Phase::kSteps && !dim_.running() &&
        !ripple_active_) {
      Release();
    }
    // With nobody about for a while the light rests; any input wakes it.
    if (phase_ == Phase::kSteps && !tweening && !ripple_active_ &&
        !last_input_.is_null() && now - last_input_ > base::Seconds(45)) {
      moving = false;
    } else if (phase_ == Phase::kSteps && last_input_.is_null()) {
      last_input_ = now;
    }
    if (ripple_active_ && !ripple_radius_.running()) {
      ripple_active_ = false;
      state_.film_a = state_.film_b;
      state_.day_a = state_.day_b;
      ripple_ring_.Jump(0);
      ripple_radius_.Jump(1e5f);
    }
    // The pointer's pull on the light follows it softly.
    const float k = std::min(1.0f, dts * 5.0f);
    pointer_ += gfx::ScaleVector2d(pointer_target_ - pointer_, k);
    if (text_day_.running() || std::fabs(tone_.day - text_day_.value()) > 1e-3f) {
      tone_ = ToneFor(text_day_.value(), state_.film_b);
      ApplyTone();
    }
    progress_->SetFill(progress_fill_.value());
    if (!light_->animated()) {
      still_ = true;
    }
    if (phase_ == Phase::kExit) {
      if (reveal_ && now >= reveal_at_) {
        RunReveal();
      }
      if (done_ && now >= done_at_) {
        RunDone();
        return;
      }
      moving = true;
    }
    // The material moves slowly: sixty frames a second is plenty, even on a
    // display that refreshes faster, and while only the cloth drifts (no
    // change, no recent input) thirty are.
    const bool settled = phase_ == Phase::kSteps && !tweening && !ripple_active_ &&
                         !last_input_.is_null() &&
                         now - last_input_ > base::Milliseconds(1500);
    const base::TimeDelta interval =
        base::Milliseconds(settled ? 30 : 14);
    if (!moving || last_push_.is_null() || now - last_push_ >= interval) {
      last_push_ = now;
      PushState();
    }
    if (!moving) {
      StopClock();
    }
  }

  void OnCompositingShuttingDown(ui::Compositor* compositor) override {
    StopClock();
  }

  // ui::EventObserver:
  using views::View::OnEvent;
  void OnEvent(const ui::Event& event) override {
    last_input_ = base::TimeTicks::Now();
    if (event.IsMouseEvent() && event.AsMouseEvent()->type() ==
                                    ui::EventType::kMouseMoved) {
      pointer_target_ = gfx::PointF(event.AsMouseEvent()->location());
    }
    if (!still_) {
      StartClock();
    }
  }

 private:
  enum class Phase { kIntro, kSteps, kExit };

  // ---- Geometry ------------------------------------------------------------

  static gfx::Rect CardOnDisplay(const gfx::Rect& display) {
    const int w = std::clamp(static_cast<int>(display.width() * 0.62f), 880, 1200);
    const int h = std::clamp(static_cast<int>(display.height() * 0.64f), 600, 730);
    const int cw = std::min(w, display.width() - 40);
    const int ch = std::min(h, display.height() - 80);
    return gfx::Rect(display.x() + (display.width() - cw) / 2,
                     display.y() + (display.height() - ch) / 2 - 8, cw, ch);
  }

  // The card in this view's coordinates.
  gfx::Rect CardBounds() const {
    return card_screen_ - origin_.OffsetFromOrigin();
  }

  // The window the card needs once the desktop is released: the card, its
  // rim, its soft shadow and the light it spills.
  gfx::Rect CompactBounds() const {
    gfx::Rect bounds = card_screen_;
    bounds.Inset(gfx::Insets::TLBR(-130, -130, -170, -130));
    bounds.Intersect(display_);
    return bounds;
  }

  // ---- Building --------------------------------------------------------------

  views::Label* AddLabel(views::View* parent,
                         std::u16string text,
                         const gfx::FontList& font,
                         bool heading = false) {
    auto* label = parent->AddChildView(std::make_unique<views::Label>(text));
    label->SetFontList(font);
    label->SetAutoColorReadabilityEnabled(false);
    label->SetSubpixelRenderingEnabled(false);
    label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    label->SetMultiLine(true);
    if (heading) {
      label->GetViewAccessibility().SetRole(ax::mojom::Role::kHeading);
      titles_.push_back(label);
    }
    return label;
  }

  struct Page {
    raw_ptr<views::View> root = nullptr;
    raw_ptr<views::Label> eyebrow = nullptr;
    raw_ptr<views::Label> title = nullptr;
    raw_ptr<views::Label> body = nullptr;
    std::u16string name;  // The title on one line, for announcements.
    std::vector<raw_ptr<views::View>> beats;  // Entrance order.
  };

  Page& AddPage(std::u16string eyebrow, std::u16string title, std::u16string body) {
    Page& page = pages_.emplace_back();
    page.root = Layered(card_->AddChildView(std::make_unique<views::View>()));
    page.eyebrow = Layered(AddLabel(page.root, Tracked(eyebrow),
                                    Font(11, gfx::Font::Weight::SEMIBOLD)));
    page.eyebrow->GetViewAccessibility().SetName(eyebrow);
    eyebrows_.push_back(page.eyebrow);
    const std::u16string accessible_title = [&] {
      std::u16string t = title;
      std::replace(t.begin(), t.end(), u'\n', u' ');
      return t;
    }();
    page.title = Layered(AddLabel(page.root, std::move(title),
                                  SerifFont(36, gfx::Font::Weight::NORMAL),
                                  /*heading=*/true));
    page.title->GetViewAccessibility().SetName(accessible_title);
    page.name = accessible_title;
    page.title->SetLineHeight(42);
    page.body = Layered(AddLabel(page.root, std::move(body),
                                 Font(14, gfx::Font::Weight::NORMAL)));
    page.body->SetLineHeight(22);
    bodies_.push_back(page.body);
    page.beats = {page.eyebrow, page.title, page.body};
    return page;
  }

  template <typename T>
  T* Track(T* view) {
    toned_.push_back(view);
    return view;
  }

  void BuildFrame() {
    progress_ = Layered(card_->AddChildView(std::make_unique<ProgressView>()));
    Track(progress_.get());
    skip_ = Layered(card_->AddChildView(std::make_unique<PillButton>(
        base::BindRepeating(&StageView::Skip, base::Unretained(this)), u"Skip",
        PillButton::Kind::kQuiet)));
    skip_->GetViewAccessibility().SetName(u"Skip Welcome");
    skip_->SetTooltipText(u"Skip the welcome (Esc)");
    Track(skip_.get());
    back_ = Layered(card_->AddChildView(std::make_unique<PillButton>(
        base::BindRepeating(&StageView::Back, base::Unretained(this)), u"Back",
        PillButton::Kind::kSecondary)));
    Track(back_.get());
    primary_ = Layered(card_->AddChildView(std::make_unique<PillButton>(
        base::BindRepeating(&StageView::Next, base::Unretained(this)),
        u"Get Started", PillButton::Kind::kPrimary, /*show_return=*/true)));
    Track(primary_.get());
  }

  void BuildWelcome() {
    Page& page = AddPage(
        u"WELCOME TO RAMOSUS", u"A browser that\nbranches with you.",
        u"Spaces for every part of your life, a sidebar that keeps tabs out "
        u"of the way, and Peek for a quick look at a link. A minute to make "
        u"it yours, or skip ahead: all of it is in Settings later.");
    page.title->SetFontList(SerifFont(42, gfx::Font::Weight::NORMAL));
    page.title->SetLineHeight(48);
  }

  void BuildLight() {
    Page& page = AddPage(u"MAKE IT YOURS", u"Choose your light.",
                         u"Night silk or day glass, and a colour of your own. "
                         u"The whole browser follows, right away.");
    modes_ = Layered(page.root->AddChildView(std::make_unique<RadioGroup>(
        u"Appearance", base::BindRepeating(
                           [](StageView* view, size_t index) {
                             view->ChooseMode(static_cast<Mode>(index),
                                              view->mode_tiles_[index]);
                           },
                           base::Unretained(this)))));
    const std::pair<Mode, const char16_t*> modes[] = {
        {Mode::kNight, u"Night"}, {Mode::kDay, u"Day"}, {Mode::kSystem, u"Auto"}};
    for (const auto& [mode, name] : modes) {
      AppearanceTile* tile = modes_->AddChildView(std::make_unique<AppearanceTile>(
          views::Button::PressedCallback(), mode, name));
      tile->SetCallback(base::BindRepeating(
          [](StageView* view, Mode m, AppearanceTile* t) { view->ChooseMode(m, t); },
          base::Unretained(this), mode, base::Unretained(tile)));
      mode_tiles_.push_back(Track(tile));
    }
    colour_label_ = Layered(AddLabel(page.root, u"Colour",
                                     Font(13, gfx::Font::Weight::SEMIBOLD)));
    swatches_ = Layered(page.root->AddChildView(std::make_unique<RadioGroup>(
        u"Theme", base::BindRepeating(
                      [](StageView* view, size_t index) {
                        view->ChooseTheme(view->swatch_rows_[index]->colors(),
                                          view->swatch_rows_[index]);
                      },
                      base::Unretained(this)))));
    auto add_swatch = [&](ThemeColors colors, std::u16string name) {
      Swatch* swatch = swatches_->AddChildView(std::make_unique<Swatch>(
          views::Button::PressedCallback(), colors, std::move(name)));
      swatch->SetCallback(base::BindRepeating(
          [](StageView* view, ThemeColors c, Swatch* s) { view->ChooseTheme(c, s); },
          base::Unretained(this), colors, base::Unretained(swatch)));
      swatch_rows_.push_back(Track(swatch));
    };
    add_swatch(std::nullopt, u"Prism (no theme)");
    for (size_t i = 0; i < kThemeGradients.size(); ++i) {
      add_swatch(kThemeGradients[i], kThemeNames[i]);
    }
    page.beats.insert(page.beats.end(), {modes_.get(), colour_label_.get(), swatches_.get()});
  }

  void BuildTour() {
    Page& page = AddPage(u"FIND YOUR WAY", u"Three ideas,\none calm window.", u"");
    concepts_ = Layered(page.root->AddChildView(std::make_unique<RadioGroup>(
        u"Features", base::BindRepeating(
                         [](StageView* view, size_t index) {
                           view->SelectConcept(static_cast<Concept>(index));
                         },
                         base::Unretained(this)))));
    for (int i = 0; i < 3; ++i) {
      const Concept item = static_cast<Concept>(i);
      const ConceptText text = TextFor(item);
      concept_rows_.push_back(Track(concepts_->AddChildView(
          std::make_unique<OptionRow>(
              base::BindRepeating(&StageView::SelectConcept,
                                  base::Unretained(this), item),
              text.name, text.caption, gfx::ImageSkia(), text.keys))));
    }
    preview_ = Layered(card_->AddChildView(std::make_unique<PreviewView>()));
    Track(preview_.get());
    page.beats.insert(page.beats.end(), {concepts_.get()});
    tour_page_ = page.root;
  }

  void BuildBring() {
    Page& page = AddPage(u"BRING YOUR THINGS", u"Bring your things.",
                         u"Tabs, Spaces and bookmarks come with you. Nothing "
                         u"leaves this computer, and nothing in the other "
                         u"browser changes.");
    sources_ = Layered(page.root->AddChildView(std::make_unique<RadioGroup>(
        u"Bring from", base::BindRepeating(
                           [](StageView* view, size_t index) {
                             if (index < view->source_choices_.size()) {
                               view->SelectByUser(view->source_choices_[index]);
                             }
                           },
                           base::Unretained(this)))));
    page.beats.insert(page.beats.end(), {sources_.get()});
    RebuildSourceRows({Choice::kFresh}, SourceStatuses());
  }

  void BuildReady() {
    Page& page = AddPage(u"ALL SET", u"Your window\nis ready.",
                         u"Ramosus opens with everything you chose. Change any "
                         u"of it later in Settings.");
    for (int i = 0; i < 2; ++i) {
      SummaryLine line;
      line.key = Layered(AddLabel(page.root, i == 0 ? u"Light" : u"Bringing",
                                  Font(12, gfx::Font::Weight::SEMIBOLD)));
      line.value = Layered(AddLabel(page.root, u"", Font(14, gfx::Font::Weight::NORMAL)));
      page.beats.insert(page.beats.end(), {line.key.get(), line.value.get()});
      summary_.push_back(line);
    }
  }

  void RebuildSourceRows(const std::vector<Choice>& choices,
                         const SourceStatuses& statuses) {
    source_choices_ = choices;
    for (OptionRow* row : source_rows_) {
      std::erase(toned_, static_cast<Toned*>(row));
    }
    source_rows_.clear();
    sources_->RemoveAllChildViews();
    for (Choice choice : source_choices_) {
      const SourceSpec spec = SourceFor(choice);
      const SourceStatus status = StatusFor(choice, statuses);
      const std::optional<ImportSource> import = ImportFor(choice);
      const gfx::ImageSkia icon =
          import ? ImportSourceIcon(*import) : gfx::ImageSkia();
      OptionRow* row = sources_->AddChildView(std::make_unique<OptionRow>(
          base::BindRepeating(&StageView::SelectByUser, base::Unretained(this),
                              choice),
          spec.name, CaptionFor(status, spec.caption), icon));
      row->SetTone(tone_);
      source_rows_.push_back(Track(row));
    }
    Select(choice_);
    InvalidateLayout();
  }

  // ---- Layout ----------------------------------------------------------------

  int Place(views::View* view, int x, int y, int width, int height = -1) {
    const int h = height >= 0 ? height : view->GetHeightForWidth(width);
    view->SetBounds(x, y, width, h);
    return y + h;
  }

  void LayoutCard(int w, int h) {
    constexpr int kPad = 52;
    const int column = std::min(static_cast<int>(w * 0.43f), 460);
    progress_->SetBounds(kPad, 36, std::min(column, 220), 8);
    const gfx::Size skip = skip_->GetPreferredSize();
    skip_->SetBounds(w - kPad + 16 - skip.width(), 22, skip.width(), 36);

    const int top = 76;
    const int footer_y = h - kPad - 44;
    for (Page& page : pages_) {
      page.root->SetBounds(kPad, top, column, footer_y - 18 - top);
      int y = 0;
      y = Place(page.eyebrow, 0, y, column) + 12;
      y = Place(page.title, 0, y, column) + 14;
      if (!page.body->GetText().empty()) {
        y = Place(page.body, 0, y, column) + 22;
      } else {
        page.body->SetBounds(0, y, column, 0);
        y += 10;
      }
      page_content_y_[&page - pages_.data()] = y;
    }
    // Light: three tiles, then the swatches.
    {
      int y = page_content_y_[static_cast<int>(Step::kLight)];
      constexpr int kTileGap = 10;
      const int tile_w = (column - kTileGap * 2) / 3;
      constexpr int kTileH = 92;
      modes_->SetBounds(0, y, column, kTileH);
      for (size_t i = 0; i < mode_tiles_.size(); ++i) {
        mode_tiles_[i]->SetBounds(static_cast<int>(i) * (tile_w + kTileGap), 0,
                                  tile_w, kTileH);
      }
      y += kTileH + 24;
      y = Place(colour_label_, 0, y, column) + 8;
      const int swatch = std::min(38, (column + 6) / static_cast<int>(swatch_rows_.size()));
      swatches_->SetBounds(-5, y, column + 10, swatch);
      for (size_t i = 0; i < swatch_rows_.size(); ++i) {
        swatch_rows_[i]->SetBounds(static_cast<int>(i) * (swatch + 2), 0, swatch,
                                   swatch);
      }
    }
    // Tour: the rows, with the preview in the art.
    {
      int y = page_content_y_[static_cast<int>(Step::kTour)];
      constexpr int kRow = 58;
      concepts_->SetBounds(0, y, column, kRow * 3 + 16);
      for (size_t i = 0; i < concept_rows_.size(); ++i) {
        concept_rows_[i]->SetBounds(0, static_cast<int>(i) * (kRow + 8), column,
                                    kRow);
      }
      const int art_x = static_cast<int>(w * 0.53f);
      const int pw = w - art_x - 44;
      const int ph = std::min(static_cast<int>(pw * 0.66f), h - 150);
      preview_->SetBounds(art_x, (h - ph) / 2, pw, ph);
    }
    // Bring: the installed browsers, then a fresh start.
    {
      Page& page = pages_[static_cast<int>(Step::kBring)];
      const int y = page_content_y_[static_cast<int>(Step::kBring)];
      const int count = static_cast<int>(source_rows_.size());
      constexpr int kGap = 6;
      const int room = page.root->height() - y;
      const int row_h = count ? std::clamp((room - (count - 1) * kGap) / count, 44, 56)
                              : 0;
      sources_->SetBounds(0, y, column, count * row_h + std::max(0, count - 1) * kGap);
      for (int i = 0; i < count; ++i) {
        source_rows_[i]->SetBounds(0, i * (row_h + kGap), column, row_h);
      }
    }
    // Ready: what was chosen.
    {
      int y = page_content_y_[static_cast<int>(Step::kReady)];
      for (SummaryLine& line : summary_) {
        y = Place(line.key, 0, y, column) + 2;
        y = Place(line.value, 0, y, column) + 14;
      }
    }

    const gfx::Size back = back_->GetPreferredSize();
    back_->SetBounds(kPad, footer_y, back.width(), 44);
    const bool has_back = step_ != Step::kWelcome;
    const int primary_x = has_back ? kPad + back.width() + 10 : kPad;
    primary_->SetBounds(primary_x, footer_y, kPad + column - primary_x, 44);
  }

  // ---- The light ---------------------------------------------------------------

  // The intro as a function of its own time: everything is a pure function
  // of `t`, so fast-forwarding is simply running `t` faster.
  void ApplyIntro(float t) {
    using T = gfx::Tween;
    float dim = 0.80f * Segment(t, 0.0f, 1.1f, T::SMOOTH_IN_OUT);
    dim += (0.62f - dim) * Segment(t, 5.6f, 6.9f, T::EASE_IN_OUT);
    dim_.Jump(dim);
    state_.spark = Segment(t, 0.45f, 1.35f, T::EASE_OUT);
    state_.line = Segment(t, 1.05f, 2.5f, T::EASE_IN_OUT);
    state_.branch = Segment(t, 2.15f, 4.0f, T::EASE_IN_OUT);
    state_.flood = Segment(t, 3.5f, 5.4f, T::SMOOTH_IN_OUT);
    card_amount_.Jump(Segment(t, 5.3f, 6.7f, T::EASE_IN_OUT));
    glow_.Jump(Segment(t, 6.0f, 6.8f, T::SMOOTH_IN_OUT));
    // The name rises out of the filament, and goes as the silk arrives.
    wordmark_->Set(Segment(t, 1.55f, 2.9f, T::LINEAR),
                   Segment(t, 3.7f, 4.6f, T::EASE_IN),
                   Segment(t, 2.2f, 3.7f, T::EASE_IN_OUT), state_.film_b);
  }

  void PushState() {
    state_.time = 9.0f + flow_ * 0.9f;
    state_.dim = dim_.value();
    state_.glow = glow_.value();
    state_.card = card_amount_.value();
    state_.motif = motif_.value();
    state_.exit = exit_.value();
    state_.radius = radius_.value();
    state_.rect = gfx::RectF(rect_x_.value(), rect_y_.value(), rect_w_.value(),
                             rect_h_.value());
    state_.pointer = gfx::PointF(pointer_.x(), pointer_.y());
    state_.ripple_center = ripple_center_;
    state_.ripple_radius = ripple_radius_.value();
    state_.ripple_ring = ripple_ring_.value();
    state_.focus = gfx::PointF(focus_x_.value(), focus_y_.value());
    light_->SetState(state_, DirtyRect());
  }

  // While only the card is alive (no intro, ripple, exit or change to the
  // dim around it), only the card and its rim need repainting.
  gfx::Rect DirtyRect() const {
    const bool whole = phase_ != Phase::kSteps || ripple_active_ ||
                       dim_.running() || glow_.running() ||
                       card_amount_.running() || exit_.running() ||
                       rect_x_.running() || rect_y_.running() ||
                       rect_w_.running() || rect_h_.running();
    if (whole || still_) {
      return gfx::Rect();
    }
    gfx::Rect card = gfx::ToEnclosingRect(state_.rect);
    card.Outset(8);
    return card;
  }

  void Release() {
    release_pending_ = false;
    if (compact_ || !resize_) {
      return;
    }
    compact_ = true;
    // Not from inside this frame's callback: resizing lays the view out.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<StageView> view) {
                         if (view && view->phase_ == Phase::kSteps) {
                           view->resize_.Run(view->CompactBounds());
                         }
                       },
                       weak_factory_.GetWeakPtr()));
  }

  void StartClock() {
    if (clock_on_ || !GetWidget()) {
      return;
    }
    ui::Compositor* compositor = GetWidget()->GetCompositor();
    if (!compositor) {
      return;
    }
    compositor_ = compositor;
    compositor_->AddAnimationObserver(this);
    clock_on_ = true;
    last_frame_ = base::TimeTicks();
  }

  void StopClock() {
    if (!clock_on_) {
      return;
    }
    if (compositor_) {
      compositor_->RemoveAnimationObserver(this);
    }
    compositor_ = nullptr;
    clock_on_ = false;
  }

  // ---- Steps -------------------------------------------------------------------

  void SkipIntro() {
    if (phase_ != Phase::kIntro) {
      return;
    }
    intro_speed_ = kSkipSpeed;
    StartClock();
  }

  void EnterSteps(bool animate) {
    phase_ = Phase::kSteps;
    // The desktop is given back: the shade lifts, and then the stage's
    // window shrinks to the card (see Release).
    dim_.Jump(0.62f);
    dim_.To(0, animate && !still_ ? base::Milliseconds(1100) : base::TimeDelta(),
            gfx::Tween::EASE_IN_OUT, base::Milliseconds(animate ? 250 : 0));
    release_pending_ = true;
    card_amount_.Jump(1);
    glow_.Jump(1);
    state_.spark = 0;
    state_.line = state_.branch = state_.flood = 1;
    wordmark_->Set(1, 1, 1, state_.film_b);
    wordmark_->SetVisible(false);
    skip_intro_->SetVisible(false);
    card_->SetVisible(true);
    card_->layer()->SetOpacity(1);
    ShowStep(Step::kWelcome, animate);
    primary_->RequestFocus();
    // The card takes the browser's own appearance: on a light system the
    // silk becomes glass, spreading from the middle of the card.
    const float day = DayFor(mode_);
    if (day != state_.day_b) {
      const gfx::Rect card = CardBounds();
      StartRipple(gfx::PointF(card.CenterPoint()), state_.film_b, day,
                  animate ? base::Milliseconds(500) : base::TimeDelta());
    }
  }

  void ShowStep(Step step, bool animate) {
    const Step from = step_;
    step_ = step;
    const bool crossfade = animate && !still_ && from != step;
    for (int i = 0; i < kStepCount; ++i) {
      views::View* root = pages_[i].root;
      root->layer()->GetAnimator()->StopAnimating();
      root->SetVisible(i == static_cast<int>(step) ||
                       (crossfade && i == static_cast<int>(from)));
      root->layer()->SetOpacity(1);
      root->layer()->SetTransform(gfx::Transform());
    }
    preview_->SetVisible(step == Step::kTour);
    const bool had_back = back_->GetVisible();
    back_->SetVisible(step != Step::kWelcome);
    primary_->SetText(PrimaryText());
    // The footer changes with the page rather than ahead of it.
    if (animate && !still_) {
      for (views::View* control : {static_cast<views::View*>(primary_.get()),
                                   static_cast<views::View*>(back_.get())}) {
        if (control == back_.get() && had_back) {
          continue;
        }
        control->layer()->GetAnimator()->StopAnimating();
        control->layer()->SetOpacity(0.0f);
        views::AnimationBuilder()
            .Once()
            .At(base::Milliseconds(160))
            .SetDuration(base::Milliseconds(320))
            .SetOpacity(control, 1.0f, gfx::Tween::LINEAR_OUT_SLOW_IN);
      }
    }
    if (step == Step::kReady) {
      UpdateSummary();
    }
    motif_.To(MotifFor(step), animate && !still_ ? base::Milliseconds(900)
                                                 : base::TimeDelta(),
              gfx::Tween::EASE_IN_OUT);
    progress_->SetStep(static_cast<int>(step));
    progress_fill_.Jump(0);
    progress_fill_.To(1, animate && !still_ ? base::Milliseconds(700)
                                            : base::TimeDelta(),
                      gfx::Tween::EASE_OUT_3, base::Milliseconds(120));
    InvalidateLayout();
    if (GetWidget()) {
      GetWidget()->LayoutRootViewIfNecessary();
      UpdateFocus(/*animate=*/false);
      GetViewAccessibility().AnnouncePolitely(
          pages_[static_cast<int>(step)].name +
          u", step " + std::u16string(1, u'1' + static_cast<int>(step)) +
          u" of 5");
    }
    StartClock();
    if (!animate || still_) {
      return;
    }
    const float dir = static_cast<int>(step) >= static_cast<int>(from) ? 1.0f : -1.0f;
    if (crossfade) {
      views::View* outgoing = pages_[static_cast<int>(from)].root;
      views::AnimationBuilder()
          .OnEnded(base::BindOnce(
              [](base::WeakPtr<StageView> stage, Step outgoing_step, Step expected) {
                if (!stage || stage->step_ != expected) {
                  return;
                }
                views::View* old = stage->pages_[static_cast<int>(outgoing_step)].root;
                old->SetVisible(false);
                old->layer()->SetOpacity(1);
                old->layer()->SetTransform(gfx::Transform());
              },
              weak_factory_.GetWeakPtr(), from, step))
          .Once()
          .SetDuration(base::Milliseconds(220))
          .SetOpacity(outgoing, 0.0f, gfx::Tween::FAST_OUT_LINEAR_IN)
          .SetTransform(outgoing,
                        gfx::Transform::MakeTranslation(-18 * dir, -6),
                        gfx::Tween::FAST_OUT_LINEAR_IN);
    }
    // The incoming page arrives beat by beat, a little after the outgoing
    // one has gone.
    std::vector<views::View*> beats;
    for (views::View* beat : pages_[static_cast<int>(step)].beats) {
      beats.push_back(beat);
    }
    if (step == Step::kTour) {
      beats.push_back(preview_);
    }
    views::AnimationBuilder builder;
    views::AnimationSequenceBlock* block = &builder.Once();
    const base::TimeDelta lead = crossfade ? base::Milliseconds(160) : base::TimeDelta();
    for (size_t i = 0; i < beats.size(); ++i) {
      views::View* view = beats[i];
      if (!view || !view->layer()) {
        continue;
      }
      view->layer()->GetAnimator()->StopAnimating();
      view->layer()->SetOpacity(0);
      view->layer()->SetTransform(
          gfx::Transform::MakeTranslation(22 * dir, 10 + 2 * static_cast<int>(i)));
      block = &block->At(lead + material::kMotionStagger * static_cast<int>(i) * 0.75)
                   .SetDuration(material::kMotionScene)
                   .SetOpacity(view, 1.0f, gfx::Tween::LINEAR_OUT_SLOW_IN)
                   .SetTransform(view, gfx::Transform(),
                                 gfx::Tween::ACCEL_LIN_DECEL_100_3);
    }
  }

  std::u16string PrimaryText() const {
    switch (step_) {
      case Step::kWelcome:
        return u"Get Started";
      case Step::kLight:
      case Step::kTour:
      case Step::kBring:
        return u"Continue";
      case Step::kReady:
        return u"Open Ramosus";
    }
    return u"Continue";
  }

  void Next() {
    if (phase_ != Phase::kSteps) {
      return;
    }
    switch (step_) {
      case Step::kWelcome:
        ShowStep(Step::kLight, /*animate=*/true);
        mode_tiles_[static_cast<int>(mode_)]->RequestFocus();
        break;
      case Step::kLight:
        ShowStep(Step::kTour, /*animate=*/true);
        concept_rows_[static_cast<int>(concept_)]->RequestFocus();
        break;
      case Step::kTour:
        ShowStep(Step::kBring, /*animate=*/true);
        primary_->RequestFocus();
        break;
      case Step::kBring:
        ShowStep(Step::kReady, /*animate=*/true);
        primary_->RequestFocus();
        break;
      case Step::kReady:
        finish_.Run(Outcome::kFinished, choice_);
        break;
    }
  }

  void Back() {
    if (phase_ != Phase::kSteps || step_ == Step::kWelcome) {
      return;
    }
    ShowStep(static_cast<Step>(static_cast<int>(step_) - 1), /*animate=*/true);
    primary_->RequestFocus();
  }

  void Skip() { finish_.Run(Outcome::kSkipped, Choice::kFresh); }

  void UpdateSummary() {
    const std::u16string light =
        std::u16string(mode_ == Mode::kNight ? u"Night silk"
                       : mode_ == Mode::kDay ? u"Day glass"
                                             : u"Follows your Mac") +
        u" · " + ThemeName(theme_);
    summary_[0].value->SetText(light);
    std::u16string bring = SourceFor(choice_).bringing;
    if (choice_ != Choice::kFresh) {
      bring += u". You will see a preview before anything is added.";
    }
    summary_[1].value->SetText(bring);
  }

  // ---- Choices -------------------------------------------------------------------

  ThemeService* Themes() const {
    return browser_ ? ThemeServiceFactory::GetForProfile(browser_->GetProfile())
                    : nullptr;
  }

  float DayFor(Mode mode) const {
    switch (mode) {
      case Mode::kNight:
        return 0;
      case Mode::kDay:
        return 1;
      case Mode::kSystem:
        if (ThemeService* themes = Themes()) {
          return themes->BrowserUsesDarkColors() ? 0 : 1;
        }
        return 0;
    }
    return 0;
  }

  gfx::PointF CenterOf(const views::View* view) const {
    gfx::Point center = view->GetLocalBounds().CenterPoint();
    views::View::ConvertPointToTarget(view, this, &center);
    return gfx::PointF(center);
  }

  void ChooseMode(Mode mode, const views::View* origin) {
    mode_ = mode;
    if (ThemeService* themes = Themes()) {
      themes->SetBrowserColorScheme(
          mode == Mode::kNight  ? ThemeService::BrowserColorScheme::kDark
          : mode == Mode::kDay ? ThemeService::BrowserColorScheme::kLight
                               : ThemeService::BrowserColorScheme::kSystem);
    }
    UpdateSelections();
    FocusChosen(origin);
    StartRipple(CenterOf(origin), FilmFor(theme_), DayFor(mode), base::TimeDelta());
  }

  // A choice made with the pointer also moves keyboard focus to it, so the
  // focus ring never sits on a different option than the selection.
  void FocusChosen(const views::View* origin) {
    if (origin && !origin->HasFocus()) {
      const_cast<views::View*>(origin)->RequestFocus();
    }
  }

  void ChooseTheme(ThemeColors colors, const views::View* origin) {
    theme_ = colors;
    if (browser_) {
      // The real theme: the browser window behind will open in it.
      SetTheme(browser_.get(), colors);
    }
    UpdateSelections();
    FocusChosen(origin);
    preview_->Set(concept_, theme_);
    StartRipple(CenterOf(origin), FilmFor(colors), state_.day_b, base::TimeDelta());
  }

  // The change spreads from `origin` over the whole stage.
  void StartRipple(gfx::PointF origin,
                   const Film& film,
                   float day,
                   base::TimeDelta delay) {
    state_.film_a = state_.film_b;
    state_.day_a = state_.day_b;
    state_.film_b = film;
    state_.day_b = day;
    ripple_center_ = origin;
    if (still_) {
      state_.film_a = film;
      state_.day_a = day;
      ripple_active_ = false;
      ripple_radius_.Jump(1e5f);
      ripple_ring_.Jump(0);
      text_day_.Jump(day);
      tone_ = ToneFor(day, film);
      ApplyTone();
      PushState();
      return;
    }
    const float reach = std::hypot(static_cast<float>(width()),
                                   static_cast<float>(height())) * 1.05f;
    ripple_active_ = true;
    ripple_radius_.Jump(0);
    ripple_radius_.To(reach, base::Milliseconds(1350), gfx::Tween::EASE_OUT_3, delay);
    ripple_ring_.Jump(1);
    ripple_ring_.To(0, base::Milliseconds(1350), gfx::Tween::EASE_IN, delay);
    text_day_.To(day, base::Milliseconds(360), gfx::Tween::EASE_IN_OUT,
                 delay + base::Milliseconds(110));
    tone_ = ToneFor(tone_.day, film);
    ApplyTone();
    if (GetWidget()) {
      GetWidget()->SetColorModeOverride(
          day > 0.5f ? ui::ColorProviderKey::ColorMode::kLight
                     : ui::ColorProviderKey::ColorMode::kDark);
    }
    StartClock();
  }

  void UpdateSelections() {
    for (AppearanceTile* tile : mode_tiles_) {
      tile->SetSelected(tile->mode() == mode_);
    }
    for (Swatch* swatch : swatch_rows_) {
      swatch->SetSelected(swatch->colors() == theme_);
    }
  }

  void OnBrowserThemeChanged() {
    if (!browser_) {
      return;
    }
    const ThemeColors current = GetTheme(browser_.get());
    if (current == theme_) {
      return;
    }
    theme_ = current;
    UpdateSelections();
    preview_->Set(concept_, theme_);
    StartRipple(gfx::PointF(CardBounds().CenterPoint()), FilmFor(theme_),
                state_.day_b, base::TimeDelta());
  }

  void ApplyTone() {
    for (Toned* view : toned_) {
      view->SetTone(tone_);
    }
    for (views::Label* label : titles_) {
      label->SetEnabledColor(tone_.text);
    }
    for (views::Label* label : bodies_) {
      label->SetEnabledColor(tone_.muted);
    }
    for (views::Label* label : eyebrows_) {
      label->SetEnabledColor(tone_.faint);
    }
    if (colour_label_) {
      colour_label_->SetEnabledColor(tone_.text);
    }
    for (SummaryLine& line : summary_) {
      line.key->SetEnabledColor(tone_.faint);
      line.value->SetEnabledColor(tone_.text);
    }
  }

  void SelectConcept(Concept item) {
    concept_ = item;
    for (size_t i = 0; i < concept_rows_.size(); ++i) {
      concept_rows_[i]->SetSelected(static_cast<int>(i) == static_cast<int>(item));
    }
    Page& tour = pages_[static_cast<int>(Step::kTour)];
    tour.body->SetText(TextFor(item).body);
    preview_->Set(item, theme_);
    InvalidateLayout();
    if (GetWidget() && !still_ && preview_->layer() && preview_->GetVisible()) {
      preview_->layer()->GetAnimator()->StopAnimating();
      preview_->layer()->SetOpacity(0.3f);
      gfx::Transform from;
      from.Translate(preview_->width() * 0.03f, 0);
      from.Scale(0.97f, 0.97f);
      preview_->layer()->SetTransform(from);
      views::AnimationBuilder()
          .Once()
          .SetDuration(material::kMotionScene)
          .SetOpacity(preview_, 1.0f, gfx::Tween::LINEAR_OUT_SLOW_IN)
          .SetTransform(preview_, gfx::Transform(), gfx::Tween::ACCEL_LIN_DECEL_100_3);
    }
  }

  void GotStatuses(SourceStatuses statuses) {
    std::vector<Choice> installed;
    for (Choice choice : {Choice::kArc, Choice::kChrome, Choice::kSafari,
                          Choice::kZen, Choice::kFirefox}) {
      if (StatusFor(choice, statuses) != SourceStatus::kNotFound) {
        installed.push_back(choice);
      }
    }
    installed.push_back(Choice::kFresh);
    RebuildSourceRows(installed, statuses);
    if (!chosen_by_user_) {
      Select(installed.front());
    } else if (std::ranges::find(installed, choice_) == installed.end()) {
      Select(Choice::kFresh);
    }
  }

  void SelectByUser(Choice choice) {
    chosen_by_user_ = true;
    Select(choice);
  }

  void Select(Choice choice) {
    choice_ = choice;
    for (size_t i = 0; i < source_rows_.size(); ++i) {
      source_rows_[i]->SetSelected(source_choices_[i] == choice);
    }
    UpdateFocus(/*animate=*/true);
  }

  // Where the Bring step's thread of light starts: the chosen row's edge.
  void UpdateFocus(bool animate) {
    if (step_ != Step::kBring || !GetWidget()) {
      return;
    }
    for (size_t i = 0; i < source_rows_.size(); ++i) {
      if (source_choices_[i] != choice_ || source_rows_[i]->bounds().IsEmpty()) {
        continue;
      }
      gfx::Point edge(source_rows_[i]->width() + 4, source_rows_[i]->height() / 2);
      views::View::ConvertPointToTarget(source_rows_[i], this, &edge);
      const bool first = focus_x_.value() <= 0;
      const base::TimeDelta d =
          animate && !still_ && !first ? base::Milliseconds(420) : base::TimeDelta();
      focus_x_.To(edge.x(), d, gfx::Tween::EASE_IN_OUT);
      focus_y_.To(edge.y(), d, gfx::Tween::EASE_IN_OUT);
      StartClock();
      PushState();
      return;
    }
  }

  void RunReveal() {
    if (reveal_) {
      std::move(reveal_).Run();
    }
  }

  void RunDone() {
    RunReveal();
    StopClock();
    if (done_) {
      std::move(done_).Run();
    }
  }

  // ---- State -----------------------------------------------------------------

  base::WeakPtr<BrowserWindowInterface> browser_;
  FinishCallback finish_;
  ResizeCallback resize_;
  const gfx::Rect display_;
  gfx::Point origin_;
  const gfx::Rect card_screen_;
  bool compact_ = false;
  bool release_pending_ = false;
  base::TimeTicks last_input_;

  Phase phase_ = Phase::kIntro;
  Step step_ = Step::kWelcome;
  Mode mode_ = Mode::kSystem;
  Concept concept_ = Concept::kSpaces;
  Choice choice_ = Choice::kFresh;
  bool chosen_by_user_ = false;
  ThemeColors theme_;
  base::CallbackListSubscription theme_subscription_;

  // The light and its motion.
  LightState state_;
  bool still_ = false;
  bool clock_on_ = false;
  raw_ptr<ui::Compositor> compositor_ = nullptr;
  base::TimeTicks last_frame_;
  base::TimeTicks last_push_;
  float flow_ = 0;
  float intro_t_ = 0;
  float intro_speed_ = 1;
  Tweened dim_;
  Tweened glow_;
  Tweened card_amount_;
  Tweened motif_;
  Tweened exit_;
  Tweened radius_{28};
  Tweened rect_x_;
  Tweened rect_y_;
  Tweened rect_w_;
  Tweened rect_h_;
  Tweened ripple_radius_{1e5f};
  Tweened ripple_ring_;
  Tweened text_day_;
  Tweened progress_fill_{1};
  Tweened focus_x_;
  Tweened focus_y_;
  bool ripple_active_ = false;
  gfx::PointF ripple_center_;
  gfx::PointF pointer_;
  gfx::PointF pointer_target_;
  Tone tone_;
  base::OnceClosure reveal_;
  base::OnceClosure done_;
  base::TimeTicks reveal_at_;
  base::TimeTicks done_at_;

  // Views.
  raw_ptr<LightView> light_ = nullptr;
  raw_ptr<Wordmark> wordmark_ = nullptr;
  raw_ptr<PillButton> skip_intro_ = nullptr;
  raw_ptr<views::View> card_ = nullptr;
  raw_ptr<ProgressView> progress_ = nullptr;
  raw_ptr<PillButton> skip_ = nullptr;
  raw_ptr<PillButton> back_ = nullptr;
  raw_ptr<PillButton> primary_ = nullptr;
  std::vector<Page> pages_;
  std::array<int, kStepCount> page_content_y_ = {};
  std::vector<raw_ptr<views::Label>> titles_;
  std::vector<raw_ptr<views::Label>> bodies_;
  std::vector<raw_ptr<views::Label>> eyebrows_;
  std::vector<raw_ptr<Toned>> toned_;

  raw_ptr<RadioGroup> modes_ = nullptr;
  std::vector<raw_ptr<AppearanceTile>> mode_tiles_;
  raw_ptr<views::Label> colour_label_ = nullptr;
  raw_ptr<RadioGroup> swatches_ = nullptr;
  std::vector<raw_ptr<Swatch>> swatch_rows_;

  raw_ptr<views::View> tour_page_ = nullptr;
  raw_ptr<RadioGroup> concepts_ = nullptr;
  std::vector<raw_ptr<OptionRow>> concept_rows_;
  raw_ptr<PreviewView> preview_ = nullptr;

  raw_ptr<RadioGroup> sources_ = nullptr;
  std::vector<Choice> source_choices_;
  std::vector<raw_ptr<OptionRow>> source_rows_;

  struct SummaryLine {
    raw_ptr<views::Label> key = nullptr;
    raw_ptr<views::Label> value = nullptr;
  };
  std::vector<SummaryLine> summary_;

  std::unique_ptr<views::EventMonitor> event_monitor_;
  base::WeakPtrFactory<StageView> weak_factory_{this};
};

BEGIN_METADATA(StageView)
END_METADATA

// ---- The window ------------------------------------------------------------------

const char* OutcomeKey(Outcome outcome) {
  switch (outcome) {
    case Outcome::kFinished:
      return "finished";
    case Outcome::kSkipped:
      return "skipped";
    case Outcome::kClosed:
      return "closed";
    case Outcome::kBrowserClosed:
      return "browser-closed";
  }
  return "closed";
}

// Owns the stage and holds back its browser window while it is up. One at a
// time; deleted (from a posted task, never from inside its own views'
// callbacks) once it has handed the browser back.
class Stage : public views::WidgetObserver {
 public:
  static Stage* current() { return current_; }

  static Stage* Open(BrowserWindowInterface* browser) {
    if (current_) {
      return nullptr;
    }
    auto stage = std::unique_ptr<Stage>(new Stage(browser));
    if (!stage->widget_) {
      return nullptr;
    }
    current_ = stage.release();
    current_->Present();
    return current_;
  }

  Stage(const Stage&) = delete;
  Stage& operator=(const Stage&) = delete;

  ~Stage() override {
    weak_factory_.InvalidateWeakPtrs();
    if (current_ == this) {
      current_ = nullptr;
    }
    widget_observation_.Reset();
    browser_closed_subscription_ = {};
    view_ = nullptr;
    widget_.reset();
    delegate_.reset();
  }

  // Whether this stage is holding back `browser`'s presentation.
  bool Owns(const BrowserWindowInterface* browser) const {
    return owning_ && browser_.get() == browser;
  }

  void Focus() {
    if (!finishing_ && widget_ && !widget_->IsClosed()) {
      widget_->Show();
      widget_->Activate();
    }
  }

  // views::WidgetObserver: when someone switches to another application,
  // the stage steps back to an ordinary window level so it never covers that
  // application's windows; it rises again when Ramosus is active.
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override {
    if (finishing_ || widget != widget_.get()) {
      return;
    }
    // A deactivation in the first moments is the system settling a launch,
    // not someone leaving.
    if (!active && base::TimeTicks::Now() - presented_at_ < base::Seconds(1.5)) {
      return;
    }
    widget_->SetZOrderLevel(active ? ui::ZOrderLevel::kFloatingWindow
                                   : ui::ZOrderLevel::kNormal);
  }

 private:
  explicit Stage(BrowserWindowInterface* browser)
      : browser_(browser->GetWeakPtr()),
        profile_path_(browser->GetProfile()->GetOriginalProfile()->GetPath()) {
    browser_closed_subscription_ =
        browser->RegisterBrowserDidClose(base::BindRepeating(
            [](base::WeakPtr<Stage> stage, BrowserWindowInterface*) {
              if (stage) {
                stage->Finish(Outcome::kBrowserClosed, Choice::kFresh);
              }
            },
            weak_factory_.GetWeakPtr()));

    delegate_ = std::make_unique<views::WidgetDelegate>();
    delegate_->SetTitle(u"Welcome to Ramosus");
    delegate_->SetAccessibleTitle(u"Welcome to Ramosus");
    delegate_->SetShowTitle(false);
    delegate_->SetCanActivate(true);
    delegate_->SetHasWindowSizeControls(false);
    display_ = DisplayBounds(browser);
    auto* view = delegate_->SetContentsView(std::make_unique<StageView>(
        browser_, display_,
        base::BindRepeating(&Stage::Finish, weak_factory_.GetWeakPtr()),
        base::BindRepeating(&Stage::Resize, weak_factory_.GetWeakPtr())));
    view_ = view;
    delegate_->SetInitiallyFocusedView(view->initial_focus());

    views::Widget::InitParams params(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET,
        views::Widget::InitParams::TYPE_WINDOW_FRAMELESS);
    params.delegate = delegate_.get();
    params.name = "RamosusWelcome";
    params.bounds = display_;
    params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
    params.z_order = ui::ZOrderLevel::kFloatingWindow;
    params.activatable = views::Widget::InitParams::Activatable::kYes;
    params.shadow_type = views::Widget::InitParams::ShadowType::kNone;
    widget_ = std::make_unique<views::Widget>();
    widget_->Init(std::move(params));
    widget_->SetColorModeOverride(ui::ColorProviderKey::ColorMode::kDark);
    widget_observation_.Observe(widget_.get());
    // Cmd+W and the system closing the window end up here, rather than
    // closing the window behind our back.
    widget_->MakeCloseSynchronous(base::BindOnce(
        [](base::WeakPtr<Stage> stage, views::Widget::ClosedReason) {
          if (stage) {
            stage->Finish(Outcome::kClosed, Choice::kFresh);
          }
        },
        weak_factory_.GetWeakPtr()));
  }

  // The whole display the browser would open on: the stage dims it, and
  // the menu bar and Dock stay above it.
  static gfx::Rect DisplayBounds(BrowserWindowInterface* browser) {
    gfx::Rect anchor;
    if (ui::BaseWindow* window = browser->GetWindow()) {
      anchor = window->GetRestoredBounds();
    }
    display::Screen* screen = display::Screen::Get();
    const display::Display display = anchor.IsEmpty()
                                         ? screen->GetPrimaryDisplay()
                                         : screen->GetDisplayMatching(anchor);
    return display.bounds();
  }

  void Present() {
    // A replay from the command bar: the browser is already on screen, so it
    // steps aside until the welcome is done.
    if (browser_ && browser_->GetWindow() &&
        browser_->GetWindow()->IsVisible()) {
      browser_->GetWindow()->Hide();
    }
    presented_at_ = base::TimeTicks::Now();
    widget_->Show();
    widget_->Activate();
    widget_->LayoutRootViewIfNecessary();
    if (view_) {
      view_->Start();
    }
  }

  void Finish(Outcome outcome, Choice choice) {
    if (finishing_) {
      return;
    }
    finishing_ = true;
    // From here on BrowserView::Show() goes ahead, including the call below.
    owning_ = false;
    if (g_browser_process && g_browser_process->IsShuttingDown()) {
      outcome = Outcome::kBrowserClosed;
    }
    if (outcome != Outcome::kBrowserClosed) {
      Record(outcome, choice);
    }
    outcome_ = outcome;
    choice_ = choice;

    if (outcome == Outcome::kBrowserClosed || !view_ || !widget_ ||
        widget_->IsClosed()) {
      Done();
      return;
    }
    // The card's glass goes to where the browser window will be: the stage
    // covers the display again for that (transparent where the desktop is,
    // so nothing visibly changes).
    gfx::RectF target;
    const bool morph = outcome == Outcome::kFinished;
    if (morph && view_->compact()) {
      Resize(display_);
    }
    if (morph && browser_ && browser_->GetWindow()) {
      gfx::Rect bounds = browser_->GetWindow()->GetBounds();
      if (browser_->GetWindow()->IsMaximized() ||
          browser_->GetWindow()->IsFullscreen() || bounds.IsEmpty()) {
        bounds = gfx::Rect();
      }
      bounds.Offset(-display_.OffsetFromOrigin());
      target = gfx::RectF(bounds);
    }
    view_->PlayExit(morph, target,
                    base::BindOnce(&Stage::ShowBrowser, weak_factory_.GetWeakPtr()),
                    base::BindOnce(&Stage::Done, weak_factory_.GetWeakPtr()));
    // However the light ends, the browser is never left hidden.
    safety_.Start(FROM_HERE, base::Seconds(3),
                  base::BindOnce(&Stage::Done, weak_factory_.GetWeakPtr()));
  }

  void Resize(const gfx::Rect& bounds) {
    if (!widget_ || widget_->IsClosed() || !view_) {
      return;
    }
    view_->SetScreenOrigin(bounds.origin());
    widget_->SetBounds(bounds);
    // Lay out now, so the card's place in the new coordinates is known
    // before anything animates from it.
    widget_->LayoutRootViewIfNecessary();
  }

  void ShowBrowser() {
    if (shown_browser_) {
      return;
    }
    shown_browser_ = true;
    base::WeakPtr<BrowserWindowInterface> browser = browser_;
    if (browser && outcome_ != Outcome::kBrowserClosed &&
        !browser->IsDeleteScheduled() && browser->GetWindow()) {
      browser->GetWindow()->Show();
      if (outcome_ == Outcome::kFinished && choice_ != Choice::kFresh) {
        base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(&Stage::Bring, browser, choice_));
      }
    }
  }

  void Done() {
    if (done_) {
      return;
    }
    done_ = true;
    safety_.Stop();
    ShowBrowser();
    view_ = nullptr;
    if (widget_ && !widget_->IsClosed()) {
      widget_->Hide();
    }
    // Not now: this may be running inside one of the stage's own callbacks.
    base::SingleThreadTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE,
                                                                  this);
  }

  static void Bring(base::WeakPtr<BrowserWindowInterface> browser,
                    Choice choice) {
    if (!browser) {
      return;
    }
    if (const std::optional<ImportSource> source = ImportFor(choice)) {
      ImportTabs(browser.get(), *source);
    }
  }

  // "Ramosus Welcome.json": how the welcome ended, for this profile.
  void Record(Outcome outcome, Choice choice) {
    base::DictValue record;
    record.Set("version", 2);
    record.Set("outcome", OutcomeKey(outcome));
    record.Set("completed", outcome == Outcome::kFinished);
    if (outcome == Outcome::kFinished) {
      record.Set("bring", ChoiceKey(choice));
    }
    if (browser_) {
      if (ThemeService* themes =
              ThemeServiceFactory::GetForProfile(browser_->GetProfile())) {
        const ThemeService::BrowserColorScheme scheme =
            themes->GetBrowserColorScheme();
        record.Set("appearance",
                   ModeKey(scheme == ThemeService::BrowserColorScheme::kDark
                               ? Mode::kNight
                           : scheme == ThemeService::BrowserColorScheme::kLight
                               ? Mode::kDay
                               : Mode::kSystem));
      }
    }
    record.Set("time", base::Time::Now().InSecondsFSinceUnixEpoch());
    // JsonFile writes on its own sequence, after its (ignored) read, and the
    // write outlives the JsonFile.
    JsonFile file(profile_path_.Append(kRecordFile), base::DoNothing());
    file.Write(base::Value(std::move(record)));
  }

  static inline Stage* current_ = nullptr;

  base::WeakPtr<BrowserWindowInterface> browser_;
  const base::FilePath profile_path_;
  gfx::Rect display_;
  bool owning_ = true;
  bool finishing_ = false;
  bool shown_browser_ = false;
  bool done_ = false;
  base::TimeTicks presented_at_;
  Outcome outcome_ = Outcome::kClosed;
  Choice choice_ = Choice::kFresh;
  base::OneShotTimer safety_;
  base::CallbackListSubscription browser_closed_subscription_;
  std::unique_ptr<views::WidgetDelegate> delegate_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<StageView> view_ = nullptr;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::WeakPtrFactory<Stage> weak_factory_{this};
};

bool g_shown_this_run = false;

bool Eligible(BrowserWindowInterface* browser) {
  return browser && browser->GetProfile() &&
         browser->GetProfile()->IsRegularProfile() &&
         browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
         !browser->IsDeleteScheduled() &&
         !(g_browser_process && g_browser_process->IsShuttingDown());
}

}  // namespace

bool MaybeShowOnboarding(BrowserWindowInterface* browser) {
  if (Stage* stage = Stage::current()) {
    return stage->Owns(browser);
  }
  if (g_shown_this_run || !Eligible(browser)) {
    return false;
  }
  const bool forced =
      base::CommandLine::ForCurrentProcess()->HasSwitch(kShowSwitch);
  if (!forced && !first_run::IsChromeFirstRun()) {
    return false;
  }
  g_shown_this_run = true;
  Stage* stage = Stage::Open(browser);
  return stage && stage->Owns(browser);
}

void ShowOnboarding(BrowserWindowInterface* browser) {
  if (Stage* stage = Stage::current()) {
    stage->Focus();
    return;
  }
  if (!Eligible(browser)) {
    return;
  }
  g_shown_this_run = true;
  Stage::Open(browser);
}

}  // namespace mori

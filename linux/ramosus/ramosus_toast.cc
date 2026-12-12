#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/timer/timer.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_film.h"
#include "chrome/browser/ui/views/ramosus/ramosus_glass.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_overlay.h"
#include "chrome/browser/ui/views/ramosus/ramosus_typography.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPoint.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/class_property.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/shadow_value.h"
#include "ui/gfx/skia_paint_util.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/view.h"

namespace mori {
namespace {

constexpr base::TimeDelta kShowFor = base::Milliseconds(3200);
// Arrives with a short glide down from the top of the page.
constexpr base::TimeDelta kArrive = base::Milliseconds(260);
constexpr int kGlide = 10;
// A pill of glass at the top right of the page.
constexpr int kHeight = 36;
constexpr int kPadding = 14;
constexpr int kIconSize = 15;
constexpr int kIconGap = 8;
constexpr float kRadius = 12;
constexpr int kInset = 10;
// Room around the pill for its shadow.
constexpr int kShadow = 18;

// The toast's action ("Undo"): a real button, so the keyboard and VoiceOver
// reach it; the toast paints its text.
class ToastAction : public views::Button {
  METADATA_HEADER(ToastAction, views::Button)

 public:
  explicit ToastAction(PressedCallback callback)
      : views::Button(std::move(callback)) {
    SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
  }
  void StateChanged(ButtonState) override {
    if (parent()) {
      parent()->SchedulePaint();
    }
  }
};

BEGIN_METADATA(ToastAction)
END_METADATA

class ToastView : public views::View, public gfx::AnimationDelegate {
  METADATA_HEADER(ToastView, views::View)

 public:
  explicit ToastView(base::RepeatingClosure dismiss)
      : dismiss_(std::move(dismiss)) {
    GetViewAccessibility().SetRole(ax::mojom::Role::kAlert);
    action_button_ = AddChildView(std::make_unique<ToastAction>(
        base::BindRepeating(&ToastView::RunAction, base::Unretained(this))));
    action_button_->SetVisible(false);
    arrive_.SetSlideDuration(kArrive);
    arrive_.SetTweenType(gfx::Tween::FAST_OUT_SLOW_IN);
  }

  void SetContent(std::u16string text,
                  std::string icon,
                  std::u16string action = std::u16string(),
                  base::OnceClosure on_action = base::OnceClosure()) {
    text_ = std::move(text);
    icon_ = std::move(icon);
    action_ = std::move(action);
    on_action_ = std::move(on_action);
    GetViewAccessibility().SetName(action_.empty() ? text_
                                                   : text_ + u", " + action_);
    action_button_->SetVisible(!action_.empty());
    action_button_->GetViewAccessibility().SetName(action_);
    InvalidateLayout();
    if (gfx::Animation::PrefersReducedMotion()) {
      arrive_.Reset(1);
    } else {
      arrive_.Reset(0);
      arrive_.Show();
    }
    SchedulePaint();
  }

  static gfx::FontList Font() { return UiFont(gfx::Font::Weight::MEDIUM); }

  gfx::Size PillSize() const {
    const int icon = icon_.empty() ? 0 : kIconSize + kIconGap;
    return gfx::Size(gfx::GetStringWidth(text_, Font()) + icon + ActionWidth() +
                         2 * kPadding,
                     kHeight);
  }

  bool has_action() const { return !action_.empty(); }

  void OnPaint(gfx::Canvas* canvas) override {
    const bool dark = color_utils::IsDark(
        GetColorProvider()->GetColor(ui::kColorFrameActive));
    const float t = static_cast<float>(arrive_.GetCurrentValue());
    gfx::RectF pill(GetLocalBounds());
    pill.Inset(kShadow);
    pill.Offset(0, -kGlide * (1 - t));
    canvas->SaveLayerAlpha(static_cast<uint8_t>(255 * t));
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    // Glass over the page: a dense tint (the page shows only faintly), a
    // soft shadow, the rim and its colours, light along the top.
    const SkColor fill = dark ? SkColorSetARGB(0xF2, 0x15, 0x19, 0x2A)
                              : SkColorSetARGB(0xF5, 0xFF, 0xFF, 0xFF);
    flags.setColor(fill);
    flags.setLooper(gfx::CreateShadowDrawLooper(
        {gfx::ShadowValue(gfx::Vector2d(0, 6), 26,
                          SkColorSetA(SK_ColorBLACK, dark ? 0x70 : 0x24))}));
    canvas->DrawRoundRect(pill, kRadius, flags);
    flags.setLooper(nullptr);
    const SkPath path =
        SkPath::RRect(gfx::RectFToSkRect(pill), kRadius, kRadius);
    PaintGlass(canvas, path, Glass::kInset, dark);
    film::PaintSpectralRim(canvas, path, dark, 0.8f);
    const SkColor text_color = dark ? SkColorSetRGB(0xF2, 0xF4, 0xF8)
                                    : SkColorSetRGB(0x1C, 0x1E, 0x24);
    float x = pill.x() + kPadding;
    if (!icon_.empty()) {
      gfx::ScopedCanvas scoped(canvas);
      canvas->Translate(gfx::Vector2d(
          static_cast<int>(x),
          static_cast<int>(pill.CenterPoint().y() - kIconSize / 2.f)));
      gfx::PaintVectorIcon(canvas, LucideIcon(icon_), kIconSize,
                           SkColorSetA(text_color, 0xC8));
      x += kIconSize + kIconGap;
    }
    canvas->DrawStringRectWithFlags(
        text_, Font(), text_color,
        gfx::Rect(static_cast<int>(x), static_cast<int>(pill.y()),
                  static_cast<int>(pill.right() - x - ActionWidth()),
                  static_cast<int>(pill.height())),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
    if (!action_.empty()) {
      // The action, after a hairline, in the film's light.
      const gfx::RectF action = ActionBounds(pill);
      canvas->FillRect(gfx::Rect(static_cast<int>(action.x()),
                                 static_cast<int>(pill.y()) + 9, 1,
                                 kHeight - 18),
                       SkColorSetA(text_color, 0x24));
      canvas->DrawStringRectWithFlags(
          action_, UiFont(gfx::Font::Weight::SEMIBOLD),
          dark ? SkColorSetRGB(0x8E, 0xC8, 0xFF) : SkColorSetRGB(0x2B, 0x6C, 0xD8),
          gfx::ToEnclosingRect(action), gfx::Canvas::TEXT_ALIGN_CENTER |
                                            gfx::Canvas::NO_SUBPIXEL_RENDERING);
    }
    canvas->Restore();
  }

  void Layout(PassKey) override {
    gfx::RectF pill(GetLocalBounds());
    pill.Inset(kShadow);
    action_button_->SetBoundsRect(gfx::ToEnclosingRect(ActionBounds(pill)));
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    dismiss_.Run();
    return true;
  }

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation*) override { SchedulePaint(); }

 private:
  void RunAction() {
    if (on_action_) {
      std::move(on_action_).Run();
    }
    dismiss_.Run();
  }

  int ActionWidth() const {
    return action_.empty()
               ? 0
               : gfx::GetStringWidth(action_,
                                     UiFont(gfx::Font::Weight::SEMIBOLD)) +
                     28;
  }

  gfx::RectF ActionBounds(const gfx::RectF& pill) const {
    const float width = ActionWidth();
    return gfx::RectF(pill.right() - kPadding / 2.f - width, pill.y(), width,
                      pill.height());
  }

  std::u16string text_;
  std::string icon_;
  std::u16string action_;
  base::OnceClosure on_action_;
  base::RepeatingClosure dismiss_;
  raw_ptr<ToastAction> action_button_ = nullptr;
  gfx::SlideAnimation arrive_{this};
};

BEGIN_METADATA(ToastView)
END_METADATA

class Toast {
 public:
  explicit Toast(BrowserView* browser_view) : browser_view_(browser_view) {
    overlay_ = std::make_unique<Overlay>(
        browser_view,
        std::make_unique<ToastView>(
            base::BindRepeating(&Toast::Hide, base::Unretained(this))),
        "MoriToast");
  }

  void Show(const std::u16string& text,
            std::string icon,
            std::u16string action = std::u16string(),
            base::OnceClosure on_action = base::OnceClosure()) {
    auto* view = static_cast<ToastView*>(overlay_->contents());
    views::View* area = browser_view_->contents_container();
    if (!view || !area) {
      return;
    }
    view->SetContent(text, std::move(icon), std::move(action),
                     std::move(on_action));
    const gfx::Size pill = view->PillSize();
    const gfx::Rect page = views::View::ConvertRectToTarget(
        area, browser_view_, area->GetLocalBounds());
    overlay_->Show(gfx::Rect(page.right() - kInset - pill.width() - kShadow,
                             page.y() + kInset - kShadow,
                             pill.width() + 2 * kShadow,
                             pill.height() + 2 * kShadow));
    timer_.Start(FROM_HERE,
                 view->has_action() ? kShowFor + base::Seconds(3) : kShowFor,
                 base::BindOnce(&Toast::Hide, base::Unretained(this)));
  }

  void Hide() {
    timer_.Stop();
    overlay_->Hide();
  }

 private:
  raw_ptr<BrowserView> browser_view_;
  std::unique_ptr<Overlay> overlay_;
  base::OneShotTimer timer_;
};

}  // namespace
}  // namespace mori

DEFINE_UI_CLASS_PROPERTY_TYPE(mori::Toast*)

namespace mori {
namespace {
DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(Toast, kToastKey)
}  // namespace

Toast* ToastFor(BrowserWindowInterface* browser) {
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  if (!browser_view || !browser_view->GetWidget()) {
    return nullptr;
  }
  Toast* toast = browser_view->GetProperty(kToastKey);
  if (!toast) {
    toast = browser_view->SetProperty(kToastKey,
                                      std::make_unique<Toast>(browser_view));
  }
  return toast;
}

void ShowToast(BrowserWindowInterface* browser,
               const std::u16string& text,
               std::string_view icon) {
  if (Toast* toast = ToastFor(browser)) {
    toast->Show(text, std::string(icon));
  }
}

void ShowToastWithAction(BrowserWindowInterface* browser,
                         const std::u16string& text,
                         std::string_view icon,
                         const std::u16string& action,
                         base::OnceClosure on_action) {
  if (Toast* toast = ToastFor(browser)) {
    toast->Show(text, std::string(icon), action, std::move(on_action));
  }
}

}  // namespace mori

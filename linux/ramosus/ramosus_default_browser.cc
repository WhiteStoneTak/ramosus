// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_default_browser.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/single_thread_task_runner.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/shell_integration.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/startup/default_browser_prompt/default_browser_prompt_manager.h"
#include "chrome/browser/ui/startup/default_browser_prompt/default_browser_prompt_prefs.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_film.h"
#include "chrome/browser/ui/views/ramosus/ramosus_glass.h"
#include "chrome/browser/ui/views/ramosus/ramosus_import.h"
#include "chrome/browser/ui/views/ramosus/ramosus_overlay.h"
#include "chrome/browser/ui/views/ramosus/ramosus_style.h"
#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"
#include "chrome/browser/ui/views/ramosus/ramosus_typography.h"
#include "third_party/skia/include/core/SkPath.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/image/image_skia_operations.h"
#include "ui/gfx/shadow_value.h"
#include "ui/gfx/skia_paint_util.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"

namespace mori {
namespace {

constexpr int kShadow = 22;   // Room around the card for its shadow.
constexpr int kWidth = 360;   // The card itself.
constexpr int kPadding = 18;
constexpr int kIcon = 44;
constexpr int kButtonHeight = 30;
constexpr float kRadius = 16;
constexpr int kInset = 14;    // From the page's corner.
constexpr int kGlide = 12;

constexpr char16_t kTitle[] = u"Make Ramosus your browser";
constexpr char16_t kBody[] =
    u"Links from Mail, Messages and your other apps open here, in your "
    u"Spaces.";

// A button of the card, drawn like the import sheet's: the primary one filled
// with the foreground, the other a quiet tint.
class CardButton : public views::Button {
  METADATA_HEADER(CardButton, views::Button)

 public:
  CardButton(PressedCallback callback, std::u16string label, bool primary)
      : views::Button(std::move(callback)),
        label_(std::move(label)),
        primary_(primary) {
    GetViewAccessibility().SetName(label_);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(), 8);
    views::FocusRing::Install(this);
    SetFocusBehavior(FocusBehavior::ALWAYS);
  }

  int PreferredWidth() const {
    return std::max(72, gfx::Canvas::GetStringWidth(label_, Font()) + 28);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool lit = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    SkColor text = Foreground(this);
    if (primary_) {
      flags.setColor(Foreground(this, lit ? 0xE6 : 0xF5));
      text = IsDark(this) ? SK_ColorBLACK : SK_ColorWHITE;
    } else {
      flags.setColor(Foreground(this, lit ? 0x1F : 0x10));
    }
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 8, flags);
    canvas->DrawStringRectWithFlags(label_, Font(), text, GetLocalBounds(),
                                    gfx::Canvas::TEXT_ALIGN_CENTER);
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  static gfx::FontList Font() { return UiFont(gfx::Font::Weight::MEDIUM); }

  std::u16string label_;
  const bool primary_;
};

BEGIN_METADATA(CardButton)
END_METADATA

class DefaultBrowserCardView : public views::View,
                               public gfx::AnimationDelegate {
  METADATA_HEADER(DefaultBrowserCardView, views::View)

 public:
  DefaultBrowserCardView(base::RepeatingClosure accept,
                         base::RepeatingClosure dismiss) {
    GetViewAccessibility().SetRole(ax::mojom::Role::kAlertDialog);
    GetViewAccessibility().SetName(std::u16string(kTitle));
    GetViewAccessibility().SetDescription(std::u16string(kBody));
    later_ = AddChildView(std::make_unique<CardButton>(std::move(dismiss),
                                                       u"Not Now", false));
    make_ = AddChildView(std::make_unique<CardButton>(std::move(accept),
                                                      u"Make Default", true));
    icon_ = RamosusAppIcon();
    arrive_.SetSlideDuration(base::Milliseconds(320));
    arrive_.SetTweenType(gfx::Tween::FAST_OUT_SLOW_IN);
    if (gfx::Animation::PrefersReducedMotion()) {
      arrive_.Reset(1);
    } else {
      arrive_.Show();
    }
  }

  // The card's height for kWidth (the body may wrap to two lines).
  int CardHeight() const {
    return kPadding + std::max(kIcon, TextHeight()) + 14 + kButtonHeight +
           kPadding;
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const bool dark = IsDark(this);
    const float t = static_cast<float>(arrive_.GetCurrentValue());
    gfx::RectF card = Card();
    card.Offset(0, kGlide * (1 - t));
    canvas->SaveLayerAlpha(static_cast<uint8_t>(255 * t));
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    // The toast's glass: a dense tint, a soft shadow, the rim, light on top.
    flags.setColor(dark ? SkColorSetARGB(0xF4, 0x15, 0x19, 0x2A)
                        : SkColorSetARGB(0xF7, 0xFF, 0xFF, 0xFF));
    flags.setLooper(gfx::CreateShadowDrawLooper(
        {gfx::ShadowValue(gfx::Vector2d(0, 10), 34,
                          SkColorSetA(SK_ColorBLACK, dark ? 0x80 : 0x2C))}));
    canvas->DrawRoundRect(card, kRadius, flags);
    flags.setLooper(nullptr);
    const SkPath path =
        SkPath::RRect(gfx::RectFToSkRect(card), kRadius, kRadius);
    PaintGlass(canvas, path, Glass::kInset, dark);
    film::PaintSpectralRim(canvas, path, dark, 0.9f);

    // The app's own icon.
    const gfx::Rect icon(static_cast<int>(card.x()) + kPadding,
                         static_cast<int>(card.y()) + kPadding, kIcon, kIcon);
    if (!icon_.isNull()) {
      canvas->DrawImageInt(gfx::ImageSkiaOperations::CreateResizedImage(
                               icon_, skia::ImageOperations::RESIZE_BEST,
                               icon.size()),
                           icon.x(), icon.y());
    } else {
      flags.setColor(Foreground(this, 0x1F));
      canvas->DrawRoundRect(gfx::RectF(icon), 10, flags);
    }
    const int text_x = icon.right() + 14;
    const int text_width = static_cast<int>(card.right()) - kPadding - text_x;
    const gfx::FontList title_font = UiFont(gfx::Font::Weight::SEMIBOLD).DeriveWithSizeDelta(1);
    canvas->DrawStringRectWithFlags(
        kTitle, title_font, Foreground(this),
        gfx::Rect(text_x, icon.y() + 1, text_width, title_font.GetHeight()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
    canvas->DrawStringRectWithFlags(
        kBody, BodyFont(), Muted(this),
        gfx::Rect(text_x, icon.y() + title_font.GetHeight() + 4, text_width,
                  BodyHeight()),
        gfx::Canvas::MULTI_LINE | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    canvas->Restore();
  }

  void Layout(PassKey) override {
    const gfx::RectF card = Card();
    const int y = static_cast<int>(card.bottom()) - kPadding - kButtonHeight;
    int x = static_cast<int>(card.right()) - kPadding;
    x -= make_->PreferredWidth();
    make_->SetBounds(x, y, make_->PreferredWidth(), kButtonHeight);
    x -= 8 + later_->PreferredWidth();
    later_->SetBounds(x, y, later_->PreferredWidth(), kButtonHeight);
  }

  void FocusDefault() { make_->RequestFocus(); }

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation*) override { SchedulePaint(); }

 private:
  gfx::RectF Card() const {
    gfx::RectF card(GetLocalBounds());
    card.Inset(kShadow);
    return card;
  }
  static gfx::FontList BodyFont() {
    return UiFont(gfx::Font::Weight::NORMAL);
  }
  static int TextWidth() { return kWidth - 2 * kPadding - kIcon - 14; }
  static int BodyHeight() {
    int width = TextWidth();
    int height = 0;
    gfx::Canvas::SizeStringInt(std::u16string(kBody), BodyFont(), &width,
                               &height, 0, gfx::Canvas::MULTI_LINE);
    return height;
  }
  static int TextHeight() {
    return UiFont(gfx::Font::Weight::SEMIBOLD).DeriveWithSizeDelta(1).GetHeight() + 4 +
           BodyHeight();
  }

  gfx::ImageSkia icon_;
  raw_ptr<CardButton> later_ = nullptr;
  raw_ptr<CardButton> make_ = nullptr;
  gfx::SlideAnimation arrive_{this};
};

BEGIN_METADATA(DefaultBrowserCardView)
END_METADATA

// One card on screen at a time. Owns itself until a choice is made or its
// window goes away.
class DefaultBrowserCard : public views::ViewObserver {
 public:
  static DefaultBrowserCard*& Current() {
    static DefaultBrowserCard* current = nullptr;
    return current;
  }

  static bool Show(BrowserWindowInterface* browser) {
    BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
    if (!browser_view || !browser_view->GetWidget() ||
        !browser_view->contents_container()) {
      return false;
    }
    if (Current()) {
      return true;  // Already asking.
    }
    Current() = new DefaultBrowserCard(browser, browser_view);
    return true;
  }

  ~DefaultBrowserCard() override {
    if (Current() == this) {
      Current() = nullptr;
    }
  }

 private:
  DefaultBrowserCard(BrowserWindowInterface* browser, BrowserView* browser_view)
      : browser_(browser->GetWeakPtr()), profile_(browser->GetProfile()) {
    auto view = std::make_unique<DefaultBrowserCardView>(
        base::BindRepeating(&DefaultBrowserCard::Accept,
                            weak_factory_.GetWeakPtr()),
        base::BindRepeating(&DefaultBrowserCard::Dismiss,
                            weak_factory_.GetWeakPtr()));
    height_ = view->CardHeight();
    browser_view_ = browser_view;
    overlay_ = std::make_unique<Overlay>(browser_view, std::move(view),
                                         "RamosusDefaultBrowser");
    area_.Observe(browser_view->contents_container());
    Place();
  }

  // Bottom right of the page: out of the way of the page's own top bar and
  // of the toasts (top right). Follows the page when the window is resized.
  void Place() {
    views::View* area = browser_view_->contents_container();
    const gfx::Rect page = views::View::ConvertRectToTarget(
        area, browser_view_.get(), area->GetLocalBounds());
    overlay_->Show(gfx::Rect(page.right() - kInset - kWidth - kShadow,
                             page.bottom() - kInset - height_ - kShadow,
                             kWidth + 2 * kShadow, height_ + 2 * kShadow));
  }

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override {
    if (!closing_) {
      Place();
    }
  }
  void OnViewIsDeleting(views::View* observed_view) override {
    area_.Reset();
    if (!closing_) {
      Close();
    }
  }

  void Accept() {
    // Like the info bar's button: asked once, and the app menu's "Set as
    // default" goes away (DefaultBrowserPromptManager::CloseAllPrompts).
    if (profile_) {
      chrome::startup::default_prompt::UpdatePrefsForDismissedPrompt(profile_);
    }
    DefaultBrowserPromptManager::GetInstance()->CloseAllPrompts(
        DefaultBrowserPromptManager::CloseReason::kAccept);
    // macOS asks the user to confirm ("Use Ramosus" / "Keep …").
    base::MakeRefCounted<shell_integration::DefaultBrowserWorker>()
        ->StartSetAsDefault(base::BindOnce(
            [](base::WeakPtr<BrowserWindowInterface> browser,
               shell_integration::DefaultWebClientState state) {
              if (browser && state == shell_integration::IS_DEFAULT) {
                ShowToast(browser.get(), u"Ramosus is your browser now",
                          "check");
              }
            },
            browser_));
    Close();
  }

  void Dismiss() {
    // Counted like closing the info bar: Chromium waits longer each time
    // before asking again.
    if (profile_) {
      chrome::startup::default_prompt::UpdatePrefsForDismissedPrompt(profile_);
    }
    DefaultBrowserPromptManager::GetInstance()->CloseAllPrompts(
        DefaultBrowserPromptManager::CloseReason::kDismiss);
    Close();
  }

  void Close() {
    closing_ = true;
    area_.Reset();
    overlay_->Hide();
    base::SingleThreadTaskRunner::GetCurrentDefault()->DeleteSoon(FROM_HERE,
                                                                  this);
  }

  base::WeakPtr<BrowserWindowInterface> browser_;
  raw_ptr<Profile> profile_;
  raw_ptr<BrowserView> browser_view_;
  int height_ = 0;
  bool closing_ = false;
  std::unique_ptr<Overlay> overlay_;
  base::ScopedObservation<views::View, views::ViewObserver> area_{this};
  base::WeakPtrFactory<DefaultBrowserCard> weak_factory_{this};
};

}  // namespace

bool ShowDefaultBrowserCard() {
  BrowserWindowInterface* target = nullptr;
  if (GlobalBrowserCollection* browsers =
          GlobalBrowserCollection::GetInstance()) {
    browsers->ForEach(
        [&](BrowserWindowInterface* browser) {
          if (browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
              !browser->IsDeleteScheduled()) {
            target = browser;
            return false;
          }
          return true;
        },
        BrowserCollection::Order::kActivation);
  }
  return target && DefaultBrowserCard::Show(target);
}

}  // namespace mori

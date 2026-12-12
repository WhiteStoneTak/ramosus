#include "chrome/browser/ui/views/ramosus/ramosus_sidebar.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <memory>
#include <string_view>
#include <vector>

#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/task/single_thread_task_runner.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "base/timer/timer.h"
#include "cc/paint/paint_filter.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/themed_background.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_film.h"
#include "chrome/browser/ui/views/ramosus/ramosus_glass.h"
#include "chrome/browser/ui/views/ramosus/ramosus_layout.h"
#include "chrome/browser/ui/views/ramosus/ramosus_material.h"
#include "chrome/browser/ui/views/ramosus/ramosus_themes.h"
#include "chrome/browser/ui/views/ramosus/ramosus_window_events.h"
#include "ui/accessibility/ax_action_data.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/class_property.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/event_observer.h"
#include "ui/gfx/animation/linear_animation.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/cubic_bezier.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/views/animation/animation_delegate_views.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/resize_area.h"
#include "ui/views/controls/resize_area_delegate.h"
#include "ui/views/event_monitor.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_observer.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"

namespace mori {
namespace {

// The floating sidebar follows Zen Browser's compact mode
// (ZenCompactMode.mjs, zen-compact-mode.css, and Zen's default prefs).
//
// The edge that reveals the sidebar: Zen leaves a few pixels of the hidden
// sidebar at the window's edge. Here it's 6px from the window's edge, and
// the page starts about 7px outside the visible window, past the frame's
// shadow inset.
constexpr int kRevealEdge = 13;
// The hover area reaches past the card by Zen's padding around it
// (--zen-compact-float, the element separation).
constexpr int kHoverPadding = 8;
// How long the sidebar stays after the pointer leaves it
// (zen.view.compact.sidebar-keep-hover.duration).
constexpr base::TimeDelta kKeepHover = base::Milliseconds(150);
// Leaving the window this close to an edge counts as crossing it
// (_getCrossedEdge), along the sidebar give or take this much
// (_positionInBounds).
constexpr int kCrossedEdgeDistance = 10;
constexpr int kCrossedEdgeError = 7;
// Crossing the sidebar's edge shows it this long, as Zen does where it
// can't follow the pointer outside the window (Linux)
// (zen.view.compact.toolbar-hide-after-hover.duration).
constexpr base::TimeDelta kShowAfterLeaving = base::Milliseconds(1000);
// The slide in, on Zen's spring (--zen-compact-mode-func), and out, on CSS
// `ease`.
constexpr base::TimeDelta kSlideIn = material::kMotionPanel;
constexpr base::TimeDelta kSlideOut = material::kMotionQuick;
// --zen-compact-mode-func every 5%: a spring that overshoots by 1%.
constexpr float kSpring[] = {
    0.f,       0.058151f, 0.188662f, 0.344288f, 0.497f,    0.632052f,
    0.743381f, 0.830233f, 0.894782f, 0.940547f, 0.971397f, 0.990984f,
    1.002456f, 1.008359f, 1.010649f, 1.010757f, 1.009681f, 1.008083f,
    1.006372f, 1.004782f, 1.003423f};
// Mori's floating sidebar corners (metrics::RADIUS).
constexpr float kFloatingRadius = 10;

double Spring(double t) {
  const double at = std::clamp(t, 0.0, 1.0) * (std::size(kSpring) - 1);
  const size_t i = std::min(static_cast<size_t>(at), std::size(kSpring) - 2);
  return kSpring[i] + (kSpring[i + 1] - kSpring[i]) * (at - i);
}

// Check both: on Windows ShouldRenderRichAnimation consults the native setting
// directly, while PrefersReducedMotion also honors the command-line override.
bool ShouldAnimateSidebar() {
  return !gfx::Animation::PrefersReducedMotion() &&
         gfx::Animation::ShouldRenderRichAnimation();
}

enum class Edge { kNone, kTop, kBottom, kLeft, kRight };

class SidebarState : public ui::EventObserver,
                     public views::AnimationDelegateViews {
 public:
  explicit SidebarState(BrowserView* browser_view)
      : views::AnimationDelegateViews(browser_view),
        browser_view_(browser_view),
        slide_(this) {}

  bool hidden() const { return hidden_; }
  bool peeking() const { return peeking_; }

  // Ctrl+S and the sidebar toggle. The sidebar slides: hiding, the page
  // takes the window at once and the sidebar glides out over it; docking,
  // it glides in first and the page makes room at the end.
  void Toggle() {
    const bool animate = ShouldAnimateSidebar() && browser_view_->GetWidget() &&
                         browser_view_->GetWidget()->IsVisible();
    if (docking_) {
      // Toggled again while sliding in to dock: slide back out.
      docking_ = false;
      suppress_reveal_ = true;
      showing_ = false;
      StartSlide();
      return;
    }
    if (!hidden_) {
      SetHidden(true, animate ? 1 : 0);
      // Also suppress immediate re-reveal with reduced motion enabled.
      suppress_reveal_ = true;
      if (animate) {
        // The pointer is likely on the sidebar (its toggle): don't let it
        // bring the sidebar straight back.
        showing_ = false;
        StartSlide();
      }
      return;
    }
    if (animate && shown_ < 1) {
      keep_timer_.Stop();
      show_timer_.Stop();
      leaving_window_ = false;
      docking_ = true;
      showing_ = true;
      SetWindowButtonsVisible(browser_view_->GetWidget(), true);
      StartSlide();
      return;
    }
    SetHidden(false, 1);
  }

  // Docks or hides the sidebar at once, with a hidden one `shown` in.
  void SetHidden(bool hidden, double shown) {
    hidden_ = hidden;
    // As in Zen, a hidden sidebar stays in the layout, floating over the page
    // and translated out of sight. Showing and hiding it only moves it; it
    // never relayouts the window. Docked, it sits where the layout puts it.
    peeking_ = hidden_;
    showing_ = hidden_ && shown > 0;
    docking_ = false;
    suppress_reveal_ = false;
    leaving_window_ = false;
    keep_timer_.Stop();
    show_timer_.Stop();
    slide_.Stop();
    shown_ = hidden_ ? shown : 1;
    if (hidden_ && browser_view_->GetWidget()) {
      monitor_ = MonitorWindow(
          this, browser_view_->GetWidget(),
          {ui::EventType::kMouseMoved, ui::EventType::kMouseDragged,
           ui::EventType::kMouseExited});
    } else {
      monitor_.reset();
    }
    Relayout();
    ApplySlide();
  }

  // ui::EventObserver:
  void OnEvent(const ui::Event& event) override {
    if (!hidden_ || docking_) {
      return;
    }
    if (!event.IsLocatedEvent()) {
      return;
    }
    // Only this window's events; their root location is in its coordinates.
    if (!IsEventInWindow(event, browser_view_->GetWidget())) {
      return;
    }
    const bool exited = event.type() == ui::EventType::kMouseExited;
    // Aura sends synthesized exits as the pointer crosses between the
    // window's own parts (the page, the floating sidebar); only an exit
    // from the compositor means it left the window.
    if (exited && (event.flags() & ui::EF_IS_SYNTHESIZED)) {
      return;
    }
    gfx::Point point =
        gfx::ToFlooredPoint(event.AsLocatedEvent()->root_location_f());
    views::View::ConvertPointFromWidget(browser_view_, &point);
    if (exited) {
      OnLeftWindow(point);
      return;
    }
    const bool over = point.x() <= kRevealEdge || IsOverSidebar(point);
    // Just hidden from the sidebar itself: it only comes back once the
    // pointer has been somewhere else.
    if (suppress_reveal_) {
      if (over) {
        return;
      }
      suppress_reveal_ = false;
    }
    // Back in the window after crossing the sidebar's edge: the first move
    // anywhere else closes it at once.
    if (leaving_window_) {
      leaving_window_ = false;
      if (!over) {
        Hide();
        return;
      }
    }
    if (over) {
      Show();
    } else if (showing_ && !keep_timer_.IsRunning() &&
               !show_timer_.IsRunning()) {
      keep_timer_.Start(FROM_HERE, kKeepHover, this, &SidebarState::Hide);
    }
  }

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override {
    if (!ShouldAnimateSidebar()) {
      slide_.Stop();
      FinishSlide();
      return;
    }
    const double t = slide_.GetCurrentValue();
    const double curve = showing_ ? Spring(t) : ease_.Solve(t);
    shown_ = slide_from_ + ((showing_ ? 1 : 0) - slide_from_) * curve;
    ApplySlide();
  }
  void AnimationEnded(const gfx::Animation* animation) override {
    FinishSlide();
  }
  void AnimationCanceled(const gfx::Animation* animation) override {}

 private:
  // AnimationDelegateViews owns a separate ViewObserver for its animation
  // runner. Keep geometry/lifetime observation separate from that observer.
  class GeometryObserver : public views::ViewObserver {
   public:
    explicit GeometryObserver(SidebarState* state) : state_(state) {}

    void Observe(views::View* view) { observations_.AddObservation(view); }

    void OnViewBoundsChanged(views::View* view) override {
      if (view != state_->backdrop_) {
        state_->UpdateBackdropBounds();
      }
    }

    void OnViewVisibilityChanged(views::View* view,
                                 views::View* starting_from,
                                 bool is_visible) override {
      if (view != state_->backdrop_) {
        state_->UpdateBackdropBounds();
      }
    }

    void OnViewIsDeleting(views::View* view) override {
      observations_.RemoveObservation(view);
      if (view == state_->backdrop_) {
        state_->backdrop_ = nullptr;
      }
    }

   private:
    const raw_ptr<SidebarState> state_;
    base::ScopedMultiSourceObservation<views::View, views::ViewObserver>
        observations_{this};
  };

  int SidebarWidth() const {
    auto* state =
        tabs::VerticalTabStripStateController::From(browser_view_->browser());
    return state ? state->GetUncollapsedWidth() : 186;
  }

  // Wayland gives no position for the exit: `point` is where the pointer
  // was last seen inside the window.
  void OnLeftWindow(const gfx::Point& point) {
    const gfx::Rect card = CardBounds();
    if (CrossedEdge(point) == Edge::kLeft &&
        card.y() - kCrossedEdgeError < point.y() &&
        point.y() < card.bottom() + kCrossedEdgeError) {
      Show();
      leaving_window_ = true;
      show_timer_.Start(FROM_HERE, kShowAfterLeaving, this,
                        &SidebarState::Hide);
      return;
    }
    if (!showing_) {
      return;
    }
    if (IsOverSidebar(point)) {
      // Into a menu opened from the sidebar: it stays.
      keep_timer_.Stop();
    } else if (!keep_timer_.IsRunning() && !show_timer_.IsRunning()) {
      keep_timer_.Start(FROM_HERE, kKeepHover, this, &SidebarState::Hide);
    }
  }

  // The window edge within kCrossedEdgeDistance of `point`, checked in
  // Zen's order.
  Edge CrossedEdge(const gfx::Point& point) const {
    const gfx::Rect bounds = browser_view_->GetLocalBounds();
    const int x = std::clamp(point.x(), bounds.x(), bounds.right());
    const int y = std::clamp(point.y(), bounds.y(), bounds.bottom());
    if (std::abs(y - bounds.y()) <= kCrossedEdgeDistance) {
      return Edge::kTop;
    }
    if (std::abs(y - bounds.bottom()) <= kCrossedEdgeDistance) {
      return Edge::kBottom;
    }
    if (std::abs(x - bounds.x()) <= kCrossedEdgeDistance) {
      return Edge::kLeft;
    }
    if (std::abs(x - bounds.right()) <= kCrossedEdgeDistance) {
      return Edge::kRight;
    }
    return Edge::kNone;
  }

  // The floating card, where the layout puts it once it's in.
  gfx::Rect CardBounds() const {
    gfx::Rect card;
    if (peeking_) {
      for (views::View* view : PeekViews()) {
        card.Union(view->bounds());
      }
    }
    if (card.IsEmpty()) {
      const gfx::Rect bounds = browser_view_->GetLocalBounds();
      card = gfx::Rect(bounds.x() + kSidebarPeekInset,
                       bounds.y() + kSidebarPeekInset, SidebarWidth(),
                       bounds.height() - 2 * kSidebarPeekInset);
    }
    return card;
  }

  // Whether `point` is on the card (with Zen's padding), where it is now.
  bool IsOverSidebar(const gfx::Point& point) const {
    if (!peeking_) {
      return false;
    }
    gfx::Rect area = CardBounds();
    area.Inset(gfx::Insets::TLBR(0, 0, 0, -kHoverPadding));
    area.Offset(SlideOffset(), 0);
    return point.x() < area.right() && area.y() <= point.y() &&
           point.y() < area.bottom();
  }

  // Slide the floating sidebar in, from wherever it is.
  void Show() {
    keep_timer_.Stop();
    show_timer_.Stop();
    if (!showing_) {
      showing_ = true;
      SetWindowButtonsVisible(browser_view_->GetWidget(), true);
      StartSlide();
    }
  }

  // Whether a bubble or popup (page info, an extension's popup, ...) is
  // open from the floating sidebar. It would be left pointing at nothing.
  bool HasOpenAnchoredUi() const {
    if (!browser_view_->GetWidget()) {
      return false;
    }
    const std::vector<views::View*> peek_views = PeekViews();
    for (views::Widget* widget : views::Widget::GetAllOwnedWidgets(
             browser_view_->GetWidget()->GetNativeView())) {
      if (!widget->IsVisible() || !widget->widget_delegate()) {
        continue;
      }
      const views::BubbleDialogDelegate* bubble =
          widget->widget_delegate()->AsBubbleDialogDelegate();
      const views::View* anchor = bubble ? bubble->GetAnchorView() : nullptr;
      if (anchor && std::ranges::any_of(peek_views, [anchor](views::View* v) {
            return v->Contains(anchor);
          })) {
        return true;
      }
    }
    return false;
  }

  // Slide the floating sidebar back out of sight.
  void Hide() {
    keep_timer_.Stop();
    show_timer_.Stop();
    if (!showing_ || docking_) {
      return;
    }
    const views::FocusManager* focus = browser_view_->GetFocusManager();
    const views::View* focused = focus ? focus->GetFocusedView() : nullptr;
    const auto peek_views = PeekViews();
    const bool contains_focus =
        focused &&
        std::ranges::any_of(peek_views, [focused](views::View* view) {
          return view->Contains(focused);
        });
    if (HasOpenAnchoredUi() || contains_focus) {
      // Do not slide a keyboard-focused tab, Space or address field offscreen.
      // Try again once the popup closes or focus leaves the sidebar.
      keep_timer_.Start(FROM_HERE, kKeepHover, this, &SidebarState::Hide);
      return;
    }
    showing_ = false;
    StartSlide();
  }

  // A slide that reverses halfway carries on from where the card is, as a
  // CSS transition does.
  void StartSlide() {
    slide_.Stop();
    slide_from_ = shown_;
    const double distance = std::abs((showing_ ? 1 : 0) - shown_);
    // Every path comes through here, including pointer hover and reversals.
    // Do not start a zero-duration LinearAnimation: settle synchronously.
    if (!ShouldAnimateSidebar() || distance < 0.01) {
      FinishSlide();
      return;
    }
    slide_.SetDuration((showing_ ? kSlideIn : kSlideOut) * distance);
    slide_.Start();
  }

  void FinishSlide() {
    if (docking_ && showing_) {
      // In: now the page makes room for it.
      SetHidden(false, 1);
      return;
    }
    shown_ = showing_ ? 1 : 0;
    ApplySlide();
    // macOS: the traffic lights go with the sidebar, as in Arc.
    SetWindowButtonsVisible(browser_view_->GetWidget(), !hidden_ || showing_);
  }

  // How far left of its place the card is now.
  int SlideOffset() const {
    return std::lround(-(SidebarWidth() + 2 * kSidebarPeekInset) *
                       (1 - shown_));
  }

  void ApplySlide() {
    gfx::Transform transform;
    transform.Translate(SlideOffset(), 0);
    for (views::View* view : PeekViews()) {
      if (view->layer()) {
        view->layer()->SetTransform(transform);
      }
    }
    if (backdrop_ && backdrop_->layer()) {
      backdrop_->layer()->SetTransform(transform);
    }
  }

  void UpdateBackdropBounds() {
    if (!backdrop_) {
      return;
    }
    views::View* tabs = TabsRegion();
    const bool visible =
        peeking_ && tabs && tabs->GetVisible() && !tabs->bounds().IsEmpty();
    backdrop_->SetVisible(visible);
    if (visible) {
      const gfx::Rect bounds = CardBounds();
      if (backdrop_->bounds() != bounds) {
        backdrop_->SetBoundsRect(bounds);
        backdrop_->SchedulePaint();
      }
    }
  }

  views::View* TabsRegion() const {
    for (views::View* child : browser_view_->children()) {
      if (std::string_view(child->GetClassName()) ==
          "VerticalTabStripRegionView") {
        return child;
      }
    }
    return nullptr;
  }

  // The views that make up the floating sidebar: the toolbar's container
  // and the tab list.
  std::vector<views::View*> PeekViews() const {
    std::vector<views::View*> views;
    views::View* top = browser_view_->top_container();
    for (views::View* view : {top, TabsRegion()}) {
      if (view) {
        views.push_back(view);
      }
    }
    return views;
  }

  void Relayout() {
    // Peeking, the toolbar's container floats over the page with the tab
    // list (which already paints to its own layer). It needs a layer of its
    // own, above the page's. Together they make Mori's floating card, with
    // its rounded corners.
    views::View* top = browser_view_->top_container();
    views::View* tabs = TabsRegion();
    if (peeking_) {
      if (!backdrop_) {
        // One continuous surface underneath both pieces of the floating card.
        // Their window-corner cutouts and translucent backgrounds must never
        // expose the page or give the toolbar a different tint from the tabs.
        auto backdrop = std::make_unique<views::View>();
        backdrop->SetProperty(views::kViewIgnoredByLayoutKey, true);
        backdrop->SetCanProcessEventsWithinSubtree(false);
        backdrop->SetBackground(std::make_unique<ThemedBackground>(
            browser_view_, ThemedBackground::kFrameTheme));
        backdrop->SetPaintToLayer();
        backdrop->layer()->SetFillsBoundsOpaquely(false);
        backdrop->layer()->SetRoundedCornerRadius(
            gfx::RoundedCornersF(kFloatingRadius));
        backdrop_ = browser_view_->AddChildView(std::move(backdrop));
        geometry_observer_.Observe(backdrop_);
        for (views::View* view : PeekViews()) {
          geometry_observer_.Observe(view);
        }
      }
      UpdateBackdropBounds();
      browser_view_->ReorderChildView(backdrop_,
                                      browser_view_->children().size());
      if (tabs && tabs->parent() == browser_view_) {
        browser_view_->ReorderChildView(tabs, browser_view_->children().size());
      }
      if (top && !top->layer()) {
        top->SetPaintToLayer();
        top->layer()->SetFillsBoundsOpaquely(false);
      }
      if (top && top->parent() == browser_view_) {
        browser_view_->ReorderChildView(top, browser_view_->children().size());
      }
    }
    if (backdrop_ && !peeking_) {
      backdrop_->SetVisible(false);
    }
    const float radius = peeking_ ? kFloatingRadius : 0;
    if (top && top->layer()) {
      top->layer()->SetRoundedCornerRadius(
          gfx::RoundedCornersF(radius, radius, 0, 0));
    }
    if (tabs && tabs->layer()) {
      tabs->layer()->SetRoundedCornerRadius(
          gfx::RoundedCornersF(0, 0, radius, radius));
    }
    SetWindowButtonsVisible(browser_view_->GetWidget(), !hidden_ || showing_);
    browser_view_->InvalidateLayout();
    // Moving a view without resizing it can reuse its old backing. Repaint the
    // layered descendants too so the toolbar and tabs sample the wash at their
    // new layout positions when switching between docked and floating modes.
    RepaintThemeWash(browser_view_->browser());
  }

  raw_ptr<BrowserView> browser_view_;
  raw_ptr<views::View> backdrop_ = nullptr;
  GeometryObserver geometry_observer_{this};
  bool hidden_ = false;
  bool peeking_ = false;
  // Sliding in to dock (Ctrl+S on a hidden sidebar).
  bool docking_ = false;
  // Hidden from the sidebar: the pointer on it doesn't reveal it until it
  // has left it.
  bool suppress_reveal_ = false;
  // Peeking, whether it's (sliding) in, and how far in it is (0 to 1).
  bool showing_ = false;
  double shown_ = 1;
  double slide_from_ = 0;
  // The pointer left the window across the sidebar's edge.
  bool leaving_window_ = false;
  std::unique_ptr<views::EventMonitor> monitor_;
  base::OneShotTimer keep_timer_;
  base::OneShotTimer show_timer_;
  gfx::LinearAnimation slide_;
  const gfx::CubicBezier ease_{0.25, 0.1, 0.25, 1};
};

}  // namespace
}  // namespace mori

DEFINE_UI_CLASS_PROPERTY_TYPE(mori::SidebarState*)

namespace mori {
namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(SidebarState, kSidebarStateKey)

const SidebarState* StateOf(const views::View* browser_view) {
  return browser_view ? browser_view->GetProperty(kSidebarStateKey) : nullptr;
}

}  // namespace

void ToggleSidebarHidden(BrowserWindowInterface* browser) {
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  if (!browser_view) {
    return;
  }
  SidebarState* state = browser_view->GetProperty(kSidebarStateKey);
  if (!state) {
    state = browser_view->SetProperty(
        kSidebarStateKey, std::make_unique<SidebarState>(browser_view));
  }
  state->Toggle();
}

bool IsSidebarHiddenIn(BrowserWindowInterface* browser) {
  return IsSidebarHidden(BrowserView::GetBrowserViewForBrowser(browser));
}

bool IsSidebarHidden(const views::View* browser_view) {
  const SidebarState* state = StateOf(browser_view);
  return state && state->hidden();
}

bool IsSidebarPeeking(const views::View* browser_view) {
  const SidebarState* state = StateOf(browser_view);
  return state && state->hidden() && state->peeking();
}

namespace {

// The sidebar's resize handle (Chromium's ResizeArea) with Arc's line of
// light: resting on the edge shows it, dragging brightens it, and it fades
// once the pointer leaves.
class SidebarEdge : public views::ResizeArea, public gfx::AnimationDelegate {
  METADATA_HEADER(SidebarEdge, views::ResizeArea)

 public:
  SidebarEdge(views::ResizeAreaDelegate* delegate,
              BrowserWindowInterface* browser)
      : views::ResizeArea(delegate), delegate_(delegate), browser_(browser) {
    shown_.SetSlideDuration(material::kMotionQuick);
    shown_.SetTweenType(gfx::Tween::EASE_OUT);
    lit_.SetSlideDuration(material::kMotionQuick);
    lit_.SetTweenType(gfx::Tween::EASE_OUT);
  }

  // views::View:
  void OnMouseEntered(const ui::MouseEvent& event) override {
    hovered_ = true;
    Update();
  }
  void OnMouseExited(const ui::MouseEvent& event) override {
    hovered_ = false;
    Update();
  }
  bool OnMousePressed(const ui::MouseEvent& event) override {
    const bool handled = views::ResizeArea::OnMousePressed(event);
    dragging_ = handled;
    if (handled) {
      press_x_ = ScreenX(event);
      press_width_ = parent() ? parent()->width() : 0;
    }
    Update();
    return handled;
  }
  void OnMouseReleased(const ui::MouseEvent& event) override {
    views::ResizeArea::OnMouseReleased(event);
    if (dragging_) {
      CollapseOrExpandAfterDrag(ScreenX(event) - press_x_);
    }
    dragging_ = false;
    hovered_ = IsMouseHovered();
    Update();
  }
  void OnMouseCaptureLost() override {
    views::ResizeArea::OnMouseCaptureLost();
    dragging_ = false;
    hovered_ = false;
    Update();
  }

  // VoiceOver's increment and decrement on the handle (a slider) widen and
  // narrow the sidebar a step at a time, through the same resize as a drag.
  bool HandleAccessibleAction(const ui::AXActionData& data) override {
    if (data.action == ax::mojom::Action::kIncrement ||
        data.action == ax::mojom::Action::kDecrement) {
      constexpr int kStep = 50;
      int amount = data.action == ax::mojom::Action::kIncrement ? kStep : -kStep;
      if (base::i18n::IsRTL()) {
        amount = -amount;
      }
      delegate_->OnResize(amount, /*done_resizing=*/true);
      return true;
    }
    return views::ResizeArea::HandleAccessibleAction(data);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const float shown = static_cast<float>(shown_.GetCurrentValue());
    if (shown <= 0) {
      return;
    }
    const float lit = static_cast<float>(lit_.GetCurrentValue());
    const bool dark = IsDarkChrome(this);
    // The line runs down the sidebar's edge, beside the page card, inset as
    // the card is from the window's top and bottom.
    constexpr float kWidth = 2;
    const float x = width() - 2.5f;
    const float top = kContentCardMargin + 6;
    const float bottom = height() - kContentCardMargin - 6;
    if (bottom <= top) {
      return;
    }
    const film::Palette palette = film::PaletteFor(browser_);
    auto tint = [&](int i, float alpha) {
      const SkColor4f c = palette[i];
      const float k = dark ? 0.45f : 0.15f;
      const SkColor4f white = dark ? SkColor4f{1, 1, 1, 1}
                                   : SkColor4f{0.25f, 0.22f, 0.40f, 1};
      return SkColor4f{c.fR + (white.fR - c.fR) * k,
                       c.fG + (white.fG - c.fG) * k,
                       c.fB + (white.fB - c.fB) * k, alpha};
    };
    const float alpha = shown * (0.55f + 0.40f * lit);
    const SkColor4f colors[] = {tint(1, 0), tint(2, alpha), tint(3, alpha),
                                tint(0, alpha), tint(0, 0)};
    const SkScalar positions[] = {0, 0.08f, 0.5f, 0.92f, 1};
    const SkPoint points[] = {{x, top}, {x, bottom}};
    const gfx::RectF line(x - kWidth / 2, top, kWidth, bottom - top);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setShader(cc::PaintShader::MakeLinearGradient(
        points, colors, positions, 5, SkTileMode::kClamp));
    // A soft glow under the line while it's held.
    if (lit > 0) {
      cc::PaintFlags glow = flags;
      glow.setAlphaf(0.6f * lit);
      glow.setImageFilter(sk_make_sp<cc::BlurPaintFilter>(
          2.5f, 2.5f, SkTileMode::kDecal, nullptr));
      canvas->DrawRoundRect(line, kWidth / 2, glow);
    }
    canvas->DrawRoundRect(line, kWidth / 2, flags);
  }

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation*) override { SchedulePaint(); }
  void AnimationEnded(const gfx::Animation*) override { SchedulePaint(); }

 private:
  void Update() {
    const bool show = hovered_ || dragging_ || is_resizing();
    const bool reduced = gfx::Animation::PrefersReducedMotion();
    if (reduced) {
      shown_.Reset(show ? 1 : 0);
      lit_.Reset(dragging_ ? 1 : 0);
    } else {
      show ? shown_.Show() : shown_.Hide();
      dragging_ ? lit_.Show() : lit_.Hide();
    }
    SchedulePaint();
  }

  int ScreenX(const ui::MouseEvent& event) const {
    gfx::Point point = event.location();
    views::View::ConvertPointToScreen(this, &point);
    return point.x();
  }

  // Dragged well past the narrowest width, the sidebar hides; dragged out
  // from its hidden (peeking) state, it comes back. Decided on release and
  // posted: collapsing mid-drag tore the drag down (patch 0005).
  void CollapseOrExpandAfterDrag(int moved) {
    if (base::i18n::IsRTL()) {
      moved = -moved;
    }
    const bool hidden = IsSidebarHiddenIn(browser_);
    const bool toggle =
        hidden ? moved >= kExpandAfterDrag
               : press_width_ + moved < kCollapseBelowWidth;
    if (!toggle) {
      return;
    }
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&SidebarEdge::ToggleAfterDrag,
                                  weak_factory_.GetWeakPtr(), hidden));
  }

  void ToggleAfterDrag(bool was_hidden) {
    if (IsSidebarHiddenIn(browser_) != was_hidden) {
      return;
    }
    ToggleSidebarHidden(browser_);
    // The drag stopped at the narrowest width and saved it; the sidebar
    // comes back at the width it had before.
    if (!was_hidden && parent() && press_width_ > parent()->width()) {
      delegate_->OnResize(press_width_ - parent()->width(),
                          /*done_resizing=*/true);
    }
  }

  // The narrowest sidebar is 190px (patch 0005): 70px past it hides it.
  static constexpr int kCollapseBelowWidth = 120;
  static constexpr int kExpandAfterDrag = 60;

  raw_ptr<views::ResizeAreaDelegate> delegate_;
  raw_ptr<BrowserWindowInterface> browser_;
  bool hovered_ = false;
  bool dragging_ = false;
  int press_x_ = 0;
  int press_width_ = 0;
  gfx::SlideAnimation shown_{this};
  gfx::SlideAnimation lit_{this};
  base::WeakPtrFactory<SidebarEdge> weak_factory_{this};
};

BEGIN_METADATA(SidebarEdge)
END_METADATA

}  // namespace

std::unique_ptr<views::ResizeArea> CreateSidebarResizeArea(
    views::ResizeAreaDelegate* delegate,
    BrowserWindowInterface* browser) {
  return std::make_unique<SidebarEdge>(delegate, browser);
}

}  // namespace mori

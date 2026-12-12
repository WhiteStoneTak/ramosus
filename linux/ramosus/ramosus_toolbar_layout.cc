#include "chrome/browser/ui/views/ramosus/ramosus_toolbar_layout.h"

#include "build/build_config.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <string_view>
#include <vector>

#include "base/functional/bind.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "base/memory/weak_ptr.h"
#include "base/task/single_thread_task_runner.h"
#include "base/timer/timer.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_sidebar.h"
#include "chrome/browser/ui/views/ramosus/ramosus_style.h"
#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"
#include "chrome/browser/ui/views/toolbar/reload_button.h"
#include "chrome/browser/ui/views/extensions/extensions_toolbar_desktop.h"
#include "chrome/browser/ui/views/ramosus/ramosus_window_events.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_action_view.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/common/webui_url_constants.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/compositor/layer.h"
#include "ui/display/screen.h"
#include "ui/events/event.h"
#include "ui/events/event_observer.h"
#include "ui/gfx/animation/animation_delegate.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/geometry/point_conversions.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/layout/flex_layout.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/event_monitor.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/widget/widget.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_observer.h"

DEFINE_UI_CLASS_PROPERTY_KEY(int, kMoriSidebarToolbarLeadingInset, -1)
DEFINE_UI_CLASS_PROPERTY_KEY(int, kMoriLocationBarTrailingInset, 0)

namespace mori {

const ui::ClassProperty<int>* const kSidebarToolbarLeadingInsetKey =
    kMoriSidebarToolbarLeadingInset;
const ui::ClassProperty<int>* const kLocationBarTrailingInsetKey =
    kMoriLocationBarTrailingInset;

namespace {

// Mori's sidebar inset.
constexpr int kHorizontalPadding = 7;
constexpr int kTopPadding = 4;
constexpr int kRowGap = 2;
constexpr int kBottomPadding = 3;
constexpr int kButtonGap = 2;
// Between the address field's last page action and the first extension icon,
// as between the page actions themselves.
constexpr int kPillItemGap = 2;
// The address field's hover controls fade in and out like Zen's.
constexpr base::TimeDelta kRevealDuration = base::Milliseconds(150);
// Used when the toolbar is asked for its preferred width.
constexpr int kDefaultWidth = 240;

enum class Slot {
  // The menu, downloads and other pinned browser actions: first row,
  // from the start (Mori has its "..." menu there).
  kLeading,
  // Back, forward and reload: first row, at the end.
  kNavigation,
  // The address field: the whole second row.
  kAddress,
  // Extension actions and their pinning menu: inside the address pill.
  kExtensions,
  // Copy link: the last thing inside the address pill (Arc's link icon).
  kCopyLink,
  // Everything else (profile button, home, overflow, ...) is hidden.
  kHidden,
};

Slot SlotFor(const ToolbarView* toolbar, const views::View* child) {
  if (child == toolbar->location_bar_view()) {
    return Slot::kAddress;
  }
  // Most of these members are private to ToolbarView; match them by class.
  const std::string_view name = child->GetClassName();
  if (name == "BackForwardButton" || child == toolbar->reload_button()) {
    return Slot::kNavigation;
  }
  if (name == "ExtensionsToolbarDesktop") {
    return Slot::kExtensions;
  }
  if (name == "MoriCopyLinkButton") {
    return Slot::kCopyLink;
  }
  if (name == "PinnedToolbarActionsContainer" || name == "BrowserAppMenuButton" ||
      name == "MoriSidebarToggle") {
    return Slot::kLeading;
  }
  return Slot::kHidden;
}

ExtensionsToolbarDesktop* ExtensionsFor(ToolbarView* toolbar) {
  for (views::View* child : toolbar->children()) {
    if (auto* extensions = views::AsViewClass<ExtensionsToolbarDesktop>(child)) {
      return extensions;
    }
  }
  return nullptr;
}

int ExtensionWidth(int toolbar_width, int preferred_width) {
  // Leave at least half of the address field for the URL and page actions.
  // The native extension layout keeps its menu when pinned icons overflow.
  return std::min(preferred_width,
                  std::max(0, (toolbar_width - 2 * kHorizontalPadding) / 2));
}

class SidebarToolbarLayout : public views::FlexLayout {
 public:
  explicit SidebarToolbarLayout(ToolbarView* toolbar) : toolbar_(toolbar) {}

  // The first row is the least the sidebar toolbar needs. The frame sizes
  // the window buttons from this, which keeps them in the first row.
  gfx::Size GetMinimumSize(const views::View* host) const override {
    if (toolbar_->GetProperty(kSidebarToolbarLeadingInsetKey) < 0) {
      return views::FlexLayout::GetMinimumSize(host);
    }
    return gfx::Size(0, kTopPadding + kSidebarToolbarRowHeight);
  }

 protected:
  views::ProposedLayout CalculateProposedLayout(
      const views::SizeBounds& size_bounds) const override {
    const int leading_inset =
        toolbar_->GetProperty(kSidebarToolbarLeadingInsetKey);
    if (leading_inset < 0) {
      return views::FlexLayout::CalculateProposedLayout(size_bounds);
    }

    const int width = size_bounds.width().is_bounded()
                          ? size_bounds.width().value()
                          : kDefaultWidth;
    const int first_row_y = kTopPadding;
    const int second_row_y = first_row_y + kSidebarToolbarRowHeight + kRowGap;
    views::ProposedLayout layout;
    layout.host_size = gfx::Size(
        width, second_row_y + kSidebarToolbarRowHeight + kBottomPadding);

    std::vector<views::View*> leading;
    std::vector<views::View*> navigation;
    views::View* extensions = nullptr;
    views::View* copy_link = nullptr;
    for (views::View* child : host_view()->children()) {
      if (!IsChildIncludedInLayout(child)) {
        continue;
      }
      switch (SlotFor(toolbar_, child)) {
        case Slot::kNavigation:
          navigation.push_back(child);
          break;
        case Slot::kLeading:
          leading.push_back(child);
          break;
        case Slot::kExtensions:
          extensions = child;
          break;
        case Slot::kCopyLink:
          copy_link = child;
          break;
        case Slot::kAddress: {
          const int height = std::min(kSidebarToolbarRowHeight,
                                      child->GetPreferredSize().height());
          layout.child_layouts.push_back(
              {child, true,
               gfx::Rect(kHorizontalPadding,
                         second_row_y + (kSidebarToolbarRowHeight - height) / 2,
                         std::max(0, width - 2 * kHorizontalPadding), height),
               views::SizeBounds(width, kSidebarToolbarRowHeight)});
          break;
        }
        case Slot::kHidden:
          layout.child_layouts.push_back({child, false});
          break;
      }
    }

    // Navigation buttons at the end of the first row.
    int right = width - kHorizontalPadding;
    for (auto it = navigation.rbegin(); it != navigation.rend(); ++it) {
      views::View* child = *it;
      const gfx::Size size = child->GetPreferredSize();
      right -= size.width();
      layout.child_layouts.push_back({child, true,
                                      RowRect(right, first_row_y, size),
                                      views::SizeBounds(size)});
      right -= kButtonGap;
    }

    // The menu and friends from the start, as long as they fit.
    int x = kHorizontalPadding + leading_inset;
    // Ramosus's order (Arc's): the sidebar toggle beside the window buttons,
    // then the menu, then the rest.
    std::ranges::stable_sort(leading, {}, [](const views::View* v) {
      const std::string_view name = v->GetClassName();
      return name == "MoriSidebarToggle"      ? 0
             : name == "BrowserAppMenuButton" ? 1
                                              : 2;
    });
    for (views::View* child : leading) {
      const gfx::Size size = child->GetPreferredSize();
      const bool fits = x + size.width() <= right;
      layout.child_layouts.push_back(
          {child, fits && size.width() > 0, RowRect(x, first_row_y, size),
           views::SizeBounds(size)});
      if (fits) {
        x += size.width() + kButtonGap;
      }
    }
    // Copy link at the field's end, as far from it as its page actions are.
    const int edge_padding = GetLayoutConstant(
        LayoutConstant::kLocationBarTrailingDecorationEdgePadding);
    int pill_end = width - kHorizontalPadding - edge_padding;
    if (copy_link) {
      const gfx::Size size = copy_link->GetPreferredSize();
      layout.child_layouts.push_back(
          {copy_link, true, RowRect(pill_end - size.width(), second_row_y, size),
           views::SizeBounds(size)});
      pill_end -= size.width() + kPillItemGap;
    }
    if (extensions) {
      const int available_width = ExtensionWidth(width, width);
      const gfx::Size preferred = extensions->GetPreferredSize();
      const gfx::Size size(std::min(available_width, preferred.width()),
                           std::min(kSidebarToolbarRowHeight,
                                    preferred.height()));
      // Before Copy link, as far from the field's end as its page actions are.
      const int extension_x = pill_end - size.width();
      // A toolbar sibling drawn over the field keeps Chromium's native
      // extension ownership, pinning, drag-and-drop and popup anchors intact.
      // Advertise the full capacity, not the current animated width, so
      // pinning an extension can grow the container to the left of its menu.
      layout.child_layouts.push_back(
          {extensions, !size.IsEmpty(), RowRect(extension_x, second_row_y, size),
           views::SizeBounds(available_width, kSidebarToolbarRowHeight)});
    }
    return layout;
  }

 private:
  static gfx::Rect RowRect(int x, int row_y, const gfx::Size& size) {
    const int height = std::min(kSidebarToolbarRowHeight, size.height());
    return gfx::Rect(x, row_y + (kSidebarToolbarRowHeight - height) / 2,
                     size.width(), height);
  }

  raw_ptr<ToolbarView> toolbar_;
};

class MoriSidebarToggle : public ToolbarButton {
  METADATA_HEADER(MoriSidebarToggle, ToolbarButton)

 public:
  explicit MoriSidebarToggle(BrowserWindowInterface* browser)
      : ToolbarButton(base::BindRepeating(
            [](BrowserWindowInterface* browser) {
              // Hides the sidebar (Ctrl+S), as in Mori and Arc.
              chrome::ExecuteCommand(browser, IDC_TOGGLE_VERTICAL_TABS);
            },
            browser)),
        browser_(browser) {
    SetVectorIcon(kLeftPanelCloseFlippableIcon);
    GetViewAccessibility().SetName(u"Toggle sidebar");
  }

  // The button is also on the floating sidebar, where it docks it again.
  std::u16string GetRenderedTooltipText(const gfx::Point& p) const override {
#if BUILDFLAG(IS_MAC)
    constexpr std::u16string_view kShortcut = u" (⌘S)";
#else
    constexpr std::u16string_view kShortcut = u" (Ctrl+S)";
#endif
    return std::u16string(IsSidebarHiddenIn(browser_) ? u"Keep sidebar open"
                                                      : u"Hide sidebar") +
           std::u16string(kShortcut);
  }

 private:
  raw_ptr<BrowserWindowInterface> browser_;
};

BEGIN_METADATA(MoriSidebarToggle)
END_METADATA

// Arc's link icon at the end of the address field: copies the page's address
// (as Shift+Cmd+C does), turns into a check for a moment and says so.
// views::Button is the morph's animation delegate (it repaints on progress).
class MoriCopyLinkButton : public views::Button {
  METADATA_HEADER(MoriCopyLinkButton, views::Button)

 public:
  explicit MoriCopyLinkButton(BrowserWindowInterface* browser)
      : views::Button(base::BindRepeating(&MoriCopyLinkButton::Copy,
                                          base::Unretained(this))),
        browser_(browser) {
#if BUILDFLAG(IS_MAC)
    SetTooltipText(
        u"Copy link (⇧⌘C)\n⌥-click: as a Markdown link · ⇧-click: with its "
        u"title");
#else
    SetTooltipText(
        u"Copy link (Ctrl+Shift+C)\nAlt-click: as a Markdown link · "
        u"Shift-click: with its title");
#endif
    GetViewAccessibility().SetName(u"Copy link");
    SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(), 7);
    views::FocusRing::Get(this)->SetOutsetFocusRingDisabled(true);
    morph_.SetSlideDuration(base::Milliseconds(240));
    morph_.SetTweenType(gfx::Tween::FAST_OUT_SLOW_IN);
  }

  // Whether the page on screen has an address worth copying.
  bool HasLink() const {
    content::WebContents* contents =
        browser_->GetTabStripModel()->GetActiveWebContents();
    if (!contents) {
      return false;
    }
    const GURL& url = contents->GetVisibleURL();
    return url.is_valid() && !url.is_empty() && !url.IsAboutBlank() &&
           url != GURL(chrome::kChromeUINewTabURL);
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(26, 26);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDark(this);
    if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      const bool pressed = GetState() == STATE_PRESSED;
      flags.setColor(dark ? SkColorSetA(SK_ColorWHITE, pressed ? 0x22 : 0x14)
                          : SkColorSetA(SkColorSetRGB(0x1E, 0x19, 0x3C),
                                        pressed ? 0x16 : 0x0C));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 7, flags);
    }
    const bool lit = GetState() != STATE_NORMAL;
    const SkColor color = Foreground(this, lit ? 0xF0 : 0xA8);
    const float p = static_cast<float>(morph_.GetCurrentValue());
    // The link folds away as the check grows in its place.
    PaintMorphIcon(canvas, "link", 1 - 0.3f * p, 1 - p, color);
    PaintMorphIcon(canvas, "check", 0.7f + 0.3f * p, p, color);
  }

  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  void PaintMorphIcon(gfx::Canvas* canvas,
                      std::string_view icon,
                      float scale,
                      float alpha,
                      SkColor color) {
    if (alpha <= 0.01f) {
      return;
    }
    constexpr int kIcon = 15;
    gfx::ScopedCanvas scoped(canvas);
    const gfx::PointF center = gfx::RectF(GetLocalBounds()).CenterPoint();
    canvas->sk_canvas()->translate(center.x(), center.y());
    canvas->sk_canvas()->scale(scale, scale);
    canvas->sk_canvas()->translate(-kIcon / 2.f, -kIcon / 2.f);
    gfx::PaintVectorIcon(
        canvas, LucideIcon(icon), kIcon,
        SkColorSetA(color, static_cast<U8CPU>(SkColorGetA(color) * alpha)));
  }

  // Copy as…: the address; with Option, a Markdown link; with Shift, the
  // title and the address.
  void Copy(const ui::Event& event) {
    content::WebContents* contents =
        browser_->GetTabStripModel()->GetActiveWebContents();
    if (!contents || !HasLink()) {
      return;
    }
    const std::u16string url = base::UTF8ToUTF16(contents->GetVisibleURL().spec());
    std::u16string title = contents->GetTitle();
    if (title.empty()) {
      title = url;
    }
    std::u16string text = url;
    std::u16string said = u"Copied current URL";
    if (event.IsAltDown()) {
      // Brackets in the title would end the link text early.
      std::u16string safe = title;
      base::ReplaceChars(safe, u"[", u"(", &safe);
      base::ReplaceChars(safe, u"]", u")", &safe);
      text = u"[" + safe + u"](" + url + u")";
      said = u"Copied as a Markdown link";
    } else if (event.IsShiftDown()) {
      text = title + u" — " + url;
      said = u"Copied title and URL";
    }
    ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste).WriteText(text);
    ShowToast(browser_, said, "link");
    GetViewAccessibility().AnnounceText(said);
    if (gfx::Animation::PrefersReducedMotion()) {
      morph_.Reset(1);
    } else {
      morph_.Show();
    }
    SchedulePaint();
    revert_.Start(FROM_HERE, base::Milliseconds(1500),
                  base::BindOnce(
                      [](MoriCopyLinkButton* button) {
                        if (gfx::Animation::PrefersReducedMotion()) {
                          button->morph_.Reset(0);
                          button->SchedulePaint();
                        } else {
                          button->morph_.Hide();
                        }
                      },
                      base::Unretained(this)));
  }

  raw_ptr<BrowserWindowInterface> browser_;
  gfx::SlideAnimation morph_{this};
  base::OneShotTimer revert_;
};

BEGIN_METADATA(MoriCopyLinkButton)
END_METADATA

// Observes toolbar input and focus to reveal address-field actions. The top
// row uses bare buttons, with no shared background around either group.
//
// At rest the pill shows its page actions and pinned extension icons, all
// 5px from its end. Hovering it fades in the extensions menu (and the other
// hover-only controls): the extension container slides left by their width
// while they fade in, and the URL and page actions make room in step.
class MoriToolbarController : public views::View,
                              public views::ViewObserver,
                              public ui::EventObserver,
                              public views::FocusChangeListener,
                              public gfx::AnimationDelegate {
  METADATA_HEADER(MoriToolbarController, views::View)

 public:
  using views::View::OnEvent;

  explicit MoriToolbarController(ToolbarView* toolbar) : toolbar_(toolbar) {
    SetProperty(views::kViewIgnoredByLayoutKey, true);
    SetCanProcessEventsWithinSubtree(false);
    action_animation_.SetSlideDuration(kRevealDuration);
    action_animation_.SetTweenType(gfx::Tween::EASE_IN_OUT);
    observation_.AddObservation(toolbar);
    // Copy link joins the toolbar beside the address field (laid out inside
    // its pill); only normal windows have one.
    if (toolbar->browser() &&
        toolbar->browser()->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
      copy_link_ = toolbar->AddChildView(
          std::make_unique<MoriCopyLinkButton>(toolbar->browser()));
      copy_link_->SetVisible(false);
      observation_.AddObservation(copy_link_);
    }
    StartMonitoring();
  }

  ~MoriToolbarController() override { StopMonitoring(); }

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed) override {
    if (observed == toolbar_) {
      SetBoundsRect(gfx::Rect(observed->size()));
    }
    // The extension container also changes size when an extension is
    // pinned or unpinned; the address field's room follows it.
    UpdateAddressActions();
  }
  void OnViewAddedToWidget(views::View* observed) override {
    if (observed == toolbar_) {
      StartMonitoring();
    }
  }
  void OnViewRemovedFromWidget(views::View* observed) override {
    if (observed == toolbar_) {
      StopMonitoring();
    }
  }
  void OnViewPropertyChanged(views::View* observed,
                             const void* key,
                             int64_t) override {
    if (observed == toolbar_ && key == kSidebarToolbarLeadingInsetKey) {
      UpdateAddressActions();
    }
  }
  void OnViewIsDeleting(views::View* observed) override {
    if (observed == observed_extensions_) {
      observed_extensions_ = nullptr;
      observation_.RemoveObservation(observed);
      return;
    }
    if (observed == copy_link_) {
      copy_link_ = nullptr;
      observation_.RemoveObservation(observed);
      return;
    }
    if (observed == observed_address_) {
      observed_address_ = nullptr;
      observation_.RemoveObservation(observed);
      return;
    }
    StopMonitoring();
    observed_extensions_ = nullptr;
    observed_address_ = nullptr;
    copy_link_ = nullptr;
    observation_.RemoveAllObservations();
  }

  // The address field updates (and lays out) on every navigation and tab
  // switch: Copy link follows whether there is a link to copy.
  void OnViewLayoutInvalidated(views::View* observed) override {
    if (observed == observed_address_) {
      UpdateCopyLink();
    }
  }

  // Observe the whole native window so leaving the sibling extensions view
  // hides the controls too, rather than leaving them stuck after a hover.
  void OnEvent(const ui::Event& event) override {
    if (!IsEventInWindow(event, toolbar_->GetWidget())) {
      // The pointer is over a menu, a bubble or another window, so it is not
      // over the address field, even where they overlap it.
      if (event.IsLocatedEvent() && !pointer_exited_) {
        pointer_exited_ = true;
        UpdateAddressActions();
      }
      return;
    }
    if (event.IsLocatedEvent()) {
      if (event.type() == ui::EventType::kMouseExited) {
        // Child-view exits can be synthesized while crossing the pill.
        if (!(event.flags() & ui::EF_IS_SYNTHESIZED)) {
          pointer_exited_ = true;
        }
      } else {
        pointer_in_widget_ =
            gfx::ToFlooredPoint(event.AsLocatedEvent()->root_location_f());
        pointer_exited_ = false;
      }
    }
    UpdateAddressActions();
    // Button actions and focus changes run after input observers.
    if (event.type() != ui::EventType::kMouseMoved &&
        event.type() != ui::EventType::kMouseDragged) {
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(&MoriToolbarController::UpdateAddressActions,
                         weak_factory_.GetWeakPtr()));
    }
  }
  void OnDidChangeFocus(views::View*, views::View*) override {
    UpdateAddressActions();
  }

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation*) override {
    ApplyAddressActions();
  }
  void AnimationEnded(const gfx::Animation*) override {
    ApplyAddressActions();
  }

 private:
  void StartMonitoring() {
    if (!toolbar_->GetWidget() || monitor_) {
      return;
    }
    monitor_ = MonitorWindow(
        this, toolbar_->GetWidget(),
        {ui::EventType::kMouseMoved, ui::EventType::kMouseDragged,
         ui::EventType::kMouseExited, ui::EventType::kMousePressed,
         ui::EventType::kMouseReleased, ui::EventType::kKeyPressed});
    focus_manager_ = toolbar_->GetFocusManager();
    if (focus_manager_) {
      focus_manager_->AddFocusChangeListener(this);
    }
    UpdateAddressActions();
  }

  void StopMonitoring() {
    weak_factory_.InvalidateWeakPtrs();
    popup_timer_.Stop();
    action_animation_.Reset(action_animation_.GetCurrentValue());
    pointer_in_widget_.reset();
    pointer_exited_ = false;
    monitor_.reset();
    if (focus_manager_) {
      focus_manager_->RemoveFocusChangeListener(this);
      focus_manager_ = nullptr;
    }
  }

  // Whether the pointer is over `address`.
  bool PointerOver(views::View* address) const {
#if BUILDFLAG(IS_LINUX) || BUILDFLAG(IS_CHROMEOS)
    // Wayland has no global pointer position: GetCursorScreenPoint() is
    // local to whichever surface has the pointer, menus included. Use the
    // position of the window's own last event instead.
    if (!pointer_in_widget_ || pointer_exited_) {
      return false;
    }
    gfx::Point point = *pointer_in_widget_;
    views::View::ConvertPointFromWidget(address, &point);
    return address->GetLocalBounds().Contains(point);
#else
    display::Screen* screen = display::Screen::Get();
    return screen && address->GetBoundsInScreen().Contains(
                         screen->GetCursorScreenPoint());
#endif
  }

  void UpdateAddressActions() {
    if (!observation_.IsObservingSource(toolbar_.get()) ||
        !toolbar_->GetWidget()) {
      return;
    }
    auto* extensions = ExtensionsFor(toolbar_);
    LocationBarView* address = toolbar_->location_bar_view();
    if (!extensions || !address) {
      return;
    }
    if (observed_address_ != address) {
      if (observed_address_) {
        observation_.RemoveObservation(observed_address_);
      }
      observed_address_ = address;
      observation_.AddObservation(address);
    }
    UpdateCopyLink();
    if (observed_extensions_ != extensions) {
      if (observed_extensions_) {
        observation_.RemoveObservation(observed_extensions_);
      }
      observed_extensions_ = extensions;
      observation_.AddObservation(extensions);
    }
    const bool sidebar = toolbar_->GetProperty(kSidebarToolbarLeadingInsetKey) >= 0;
    const bool popup = extensions->HasActivePopup();
    const views::View* focused = focus_manager_
                                    ? focus_manager_->GetFocusedView() : nullptr;
    const bool keyboard_focus = toolbar_->GetWidget()->IsActive() && focused &&
        (address->Contains(focused) || extensions->Contains(focused));
    // Hover follows the pointer whether or not the window has focus, as in
    // Zen: pointer events only reach the window under it.
    const bool hover = toolbar_->IsDrawn() && PointerOver(address);
    // One hover state for the whole pill, icons included: Chromium's own
    // turns the fill off over the icons, which are not its children.
    address->SetMoriHover(sidebar ? std::optional<bool>(hover)
                                  : std::nullopt);
    const bool reveal = !sidebar || hover || keyboard_focus || popup;
    // Reverse from the current value when the pointer crosses the edge again.
    // Native menus keep their anchor fully visible, and reduced motion skips
    // the transition.
    revealed_ = reveal;
    if (!sidebar || popup || !gfx::Animation::ShouldRenderRichAnimation()) {
      action_animation_.Reset(reveal ? 1.0 : 0.0);
    } else if (reveal) {
      action_animation_.Show();
    } else {
      action_animation_.Hide();
    }
    ApplyAddressActions();
    // Native popups and window edges can stop delivering pointer events.
    // Recheck while revealed so stale hover cannot leave controls visible.
    if (sidebar && reveal && !popup_timer_.IsRunning()) {
      popup_timer_.Start(FROM_HERE, base::Milliseconds(100), this,
                         &MoriToolbarController::UpdateAddressActions);
    } else if (!sidebar || !reveal) {
      popup_timer_.Stop();
    }
  }

  void UpdateCopyLink() {
    if (!copy_link_) {
      return;
    }
    const bool sidebar =
        toolbar_->GetProperty(kSidebarToolbarLeadingInsetKey) >= 0;
    const bool visible =
        sidebar && static_cast<MoriCopyLinkButton*>(copy_link_.get())->HasLink();
    if (copy_link_->GetVisible() != visible) {
      copy_link_->SetVisible(visible);
      toolbar_->InvalidateLayout();
      ApplyAddressActions();
    }
  }

  static void SetLayerOpacity(views::View* view, float opacity) {
    if (!view->layer()) {
      view->SetPaintToLayer();
      view->layer()->SetFillsBoundsOpaquely(false);
    }
    // Setting even an unchanged opacity schedules a frame.
    if (view->layer()->opacity() != opacity) {
      view->layer()->SetOpacity(opacity);
    }
  }

  void ApplyAddressActions() {
    if (!observation_.IsObservingSource(toolbar_.get()) ||
        !toolbar_->GetWidget()) {
      return;
    }
    auto* extensions = ExtensionsFor(toolbar_);
    views::View* address = toolbar_->location_bar_view();
    if (!extensions || !address) {
      return;
    }
    const bool sidebar =
        toolbar_->GetProperty(kSidebarToolbarLeadingInsetKey) >= 0;
    const double progress = action_animation_.GetCurrentValue();
    SetLayerOpacity(extensions, 1.0f);
    // The pinned icons come first in the container; the hover-only controls
    // (menu, access requests, ...) follow them.
    int actions_end = 0;
    for (views::View* child : extensions->children()) {
      // Native action visibility already reflects pinning and popup ownership.
      // Keep these icons available even when the address field is not hovered.
      if (views::IsViewClass<ToolbarActionView>(child)) {
        if (child->GetVisible()) {
          actions_end = std::max(actions_end, child->bounds().right());
        }
        continue;
      }
      SetLayerOpacity(child, static_cast<float>(progress));
      if (child->GetCanProcessEventsWithinSubtree() != revealed_) {
        child->SetCanProcessEventsWithinSubtree(revealed_);
      }
    }
    const int full = sidebar && extensions->GetVisible() ? extensions->width()
                                                          : 0;
    const int pinned = std::min(actions_end, full);
    const int hidden = full - pinned;
    // At rest the hover-only controls take no room: the container sits
    // their width further right, where they are clipped at the field's end,
    // and slides back as they fade in.
    const int dx =
        static_cast<int>(std::lround(hidden * (1.0 - progress)));
    gfx::Transform transform;
    transform.Translate(dx, 0);
    if (extensions->GetTransform() != transform) {
      extensions->SetTransform(transform);
    }
    const gfx::Rect clip =
        dx ? gfx::Rect(0, 0, std::max(0, extensions->width() - dx),
                       extensions->height())
           : gfx::Rect();
    if (extensions->layer()->clip_rect() != clip) {
      extensions->layer()->SetClipRect(clip);
    }
    const bool takes_events = !sidebar || revealed_ || pinned > 0;
    if (extensions->GetCanProcessEventsWithinSubtree() != takes_events) {
      extensions->SetCanProcessEventsWithinSubtree(takes_events);
    }
    // The URL and the page actions end where the visible icons begin.
    const int span = full - dx;
    const int copy =
        sidebar && copy_link_ && copy_link_->GetVisible()
            ? copy_link_->GetPreferredSize().width() + kPillItemGap
            : 0;
    const int inset = (span > 0 ? span + kPillItemGap : 0) + copy;
    if (address->GetProperty(kLocationBarTrailingInsetKey) != inset) {
      address->SetProperty(kLocationBarTrailingInsetKey, inset);
      address->InvalidateLayout();
    }
  }

  raw_ptr<ToolbarView> toolbar_;
  raw_ptr<views::View> observed_extensions_ = nullptr;
  raw_ptr<views::View> observed_address_ = nullptr;
  raw_ptr<views::View> copy_link_ = nullptr;
  raw_ptr<views::FocusManager> focus_manager_ = nullptr;
  std::unique_ptr<views::EventMonitor> monitor_;
  base::RepeatingTimer popup_timer_;
  bool revealed_ = false;
  bool pointer_exited_ = false;
  std::optional<gfx::Point> pointer_in_widget_;
  gfx::SlideAnimation action_animation_{this};
  base::ScopedMultiSourceObservation<views::View, views::ViewObserver>
      observation_{this};
  base::WeakPtrFactory<MoriToolbarController> weak_factory_{this};
};

BEGIN_METADATA(MoriToolbarController)
END_METADATA

}  // namespace

std::unique_ptr<views::View> CreateSidebarToggle(
    BrowserWindowInterface* browser) {
  return std::make_unique<MoriSidebarToggle>(browser);
}

std::unique_ptr<views::View> CreateToolbarController(ToolbarView* toolbar) {
  return std::make_unique<MoriToolbarController>(toolbar);
}

std::unique_ptr<views::FlexLayout> CreateToolbarLayout(ToolbarView* toolbar) {
  return std::make_unique<SidebarToolbarLayout>(toolbar);
}

}  // namespace mori

// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The Space list (docs/ramosus/PROFILES_SPEC.md P2b, kRamosusIdentities): a
// glass sheet over the page with every Space of every loaded Identity as a
// tile in its own light, grouped by Identity, under a search field. Arc's
// problem with many Spaces is that icons stop being findable; names, colour
// and search fix that. (Owner: the plain list of rows was "ugly"; this is the
// gallery that replaced it.)
//
// Keyboard: typing filters (identity::BuildSpaceList), the arrow keys move
// the selection through the grid (Left/Right in order with
// identity::StepSelection, Up/Down to the nearest tile in the row above or
// below), Return opens the selected Space, Esc closes. A click outside the
// panel closes too. Opening a Space goes through SwitchToIdentitySpaceSoon:
// this window's own Spaces switch in place and another Identity's Space
// performs the P2a window handoff. Nothing here reads or writes another
// profile's data; the names, icons and lights come from SpaceCatalogFor
// (Ramosus Spaces stores of the loaded profiles).
//
// Spacing (docs/ramosus/SPACING.md): panel edge to contents 24; title to
// field 16; field to the grid 24; a group's caption to its tiles 8; tiles 12
// apart; between groups 24. Tiles are at least 104 high (the 44 point target
// with room for the icon, name and tab count).
//
// Motion: the tiles settle in one after another when the sheet opens, unless
// Reduce Motion is on.

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/hash/hash.h"
#include "base/memory/raw_ptr.h"
#include "base/numerics/safe_conversions.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "cc/paint/path_effect.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_film.h"
#include "chrome/browser/ui/views/ramosus/ramosus_glass.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identity_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_overlay.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "chrome/browser/ui/views/ramosus/ramosus_style.h"
#include "chrome/browser/ui/views/ramosus/ramosus_themes.h"
#include "chrome/browser/ui/views/ramosus/ramosus_typography.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/class_property.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_elider.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/view.h"

namespace mori {
namespace {

constexpr int kListWidth = 760;
constexpr int kListMaxHeight = 660;
constexpr int kPanelPadding = 24;   // Panel edge to its contents.
constexpr int kTitleGap = 16;       // Title to the search field.
constexpr int kFieldGap = 24;       // Search field to the grid.
constexpr int kCaptionGap = 8;      // A group's caption belongs to its tiles.
constexpr int kRowGap = 12;         // Between tiles (SPACING.md scale).
constexpr int kGroupGap = 24;       // Between Identities.
constexpr int kRowHeight = 104;     // A tile: icon, name, tab count.
constexpr int kRowInset = 12;       // Tile edge to its contents.
constexpr int kTileMinWidth = 156;
constexpr int kTileRadius = 16;
constexpr int kIconWell = 34;
constexpr int kIconSize = 18;
constexpr int kMarkDot = 14;
constexpr int kTitleHeight = 28;
constexpr int kFieldHeight = 48;
constexpr int kCaptionHeight = 20;
constexpr int kHintHeight = 36;     // The keyboard hints under the grid.
constexpr int kMoreSize = 24;       // A tile's "…" (Edit, Delete).

bool ReduceMotion() {
  return gfx::Animation::PrefersReducedMotion();
}

SkColor4f Color4(SkColor c) {
  return SkColor4f::FromColor(c);
}

// A Space's two colours: its light, else a tint from its name (stable, so a
// Space without a light still always looks the same).
std::pair<SkColor, SkColor> SpaceColors(const identity::SpaceRef& space) {
  if (space.light >= 0 &&
      static_cast<size_t>(space.light) < kThemeGradients.size()) {
    return kThemeGradients[space.light];
  }
  const uint32_t h = base::PersistentHash(base::UTF16ToUTF8(space.name));
  const SkScalar a[3] = {static_cast<SkScalar>(h % 360), 0.42f, 0.70f};
  const SkScalar b[3] = {static_cast<SkScalar>((h % 360 + 40) % 360), 0.50f,
                         0.58f};
  return {SkHSVToColor(0xFF, a), SkHSVToColor(0xFF, b)};
}

// The Identity's mark, as the Spaces bar draws it on another Identity's chip:
// one letter on a dot tinted by identity::MarkHue.
void PaintMarkDot(gfx::Canvas* canvas,
                  const gfx::RectF& dot,
                  const identity::IdentityMark& mark) {
  const SkScalar hsv[3] = {static_cast<SkScalar>(mark.hue), 0.55f, 0.80f};
  cc::PaintFlags fill;
  fill.setAntiAlias(true);
  fill.setColor(SkHSVToColor(0xFF, hsv));
  canvas->DrawRoundRect(dot, dot.width() / 2, fill);
  canvas->DrawStringRectWithFlags(
      mark.letter,
      gfx::FontList()
          .DeriveWithWeight(gfx::Font::Weight::BOLD)
          .DeriveWithSizeDelta(-4),
      SK_ColorWHITE, gfx::ToEnclosingRect(dot),
      gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
}

void PaintSpaceIcon(gfx::Canvas* canvas,
                    const gfx::Rect& box,
                    const std::string& icon,
                    SkColor color) {
  if (IsLucideIcon(icon)) {
    gfx::ScopedCanvas scoped(canvas);
    canvas->Translate(box.OffsetFromOrigin());
    gfx::PaintVectorIcon(canvas, LucideIcon(icon), box.width(), color);
  } else if (!icon.empty()) {
    // An emoji, as the Spaces bar draws it.
    canvas->DrawStringRectWithFlags(
        base::UTF8ToUTF16(icon),
        gfx::FontList().DeriveWithSizeDelta(box.height() - 4 -
                                            gfx::FontList().GetFontSize()),
        color, box, gfx::Canvas::TEXT_ALIGN_CENTER);
  } else {
    gfx::ScopedCanvas scoped(canvas);
    canvas->Translate(box.OffsetFromOrigin());
    gfx::PaintVectorIcon(canvas, LucideIcon("layers"), box.width(), color);
  }
}

// One Identity's caption: its mark (another Identity) or the window's light
// (this one), its name, and "This window" as a quiet pill.
class GroupCaption : public views::View {
  METADATA_HEADER(GroupCaption, views::View)

 public:
  GroupCaption(std::u16string text,
               bool current,
               std::optional<identity::IdentityMark> mark,
               std::pair<SkColor, SkColor> light,
               size_t count)
      : text_(std::move(text)),
        current_(current),
        mark_(std::move(mark)),
        light_(light),
        count_(count) {
    GetViewAccessibility().SetRole(ax::mojom::Role::kHeading);
    GetViewAccessibility().SetName(current_ ? text_ + u", this window" : text_);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const gfx::RectF dot(0, (height() - kMarkDot) / 2.f, kMarkDot, kMarkDot);
    if (mark_) {
      PaintMarkDot(canvas, dot, *mark_);
    } else {
      const SkPoint points[] = {{dot.x(), dot.y()},
                                {dot.right(), dot.bottom()}};
      const SkColor4f colors[] = {Color4(light_.first), Color4(light_.second)};
      cc::PaintFlags fill;
      fill.setAntiAlias(true);
      fill.setShader(cc::PaintShader::MakeLinearGradient(
          points, colors, nullptr, 2, SkTileMode::kClamp));
      canvas->DrawRoundRect(dot, kMarkDot / 2.f, fill);
    }
    const gfx::FontList font = UiFont(gfx::Font::Weight::SEMIBOLD);
    int x = kMarkDot + 8;
    const std::u16string name = text_.empty() ? u"This profile" : text_;
    const int name_w = std::min(gfx::Canvas::GetStringWidth(name, font),
                                std::max(0, width() - x - 140));
    canvas->DrawStringRect(gfx::ElideText(name, font, name_w, gfx::ELIDE_TAIL),
                           font, Foreground(this),
                           gfx::Rect(x, 0, name_w, height()));
    x += name_w + 8;
    if (current_) {
      const std::u16string here = u"This window";
      const gfx::FontList small = UiCaptionFont(gfx::Font::Weight::SEMIBOLD);
      const int w = gfx::Canvas::GetStringWidth(here, small) + 14;
      const gfx::RectF pill(x, (height() - 18) / 2.f, w, 18);
      cc::PaintFlags fill;
      fill.setAntiAlias(true);
      fill.setColor(Foreground(this, IsDark(this) ? 0x1A : 0x10));
      canvas->DrawRoundRect(pill, 9, fill);
      canvas->DrawStringRectWithFlags(here, small, Muted(this),
                                      gfx::ToEnclosingRect(pill),
                                      gfx::Canvas::TEXT_ALIGN_CENTER);
      x += w + 8;
    }
    const std::u16string count =
        base::NumberToString16(count_) + (count_ == 1 ? u" Space" : u" Spaces");
    canvas->DrawStringRect(count, UiCaptionFont(), Muted(this),
                           gfx::Rect(x, 0, std::max(0, width() - x), height()));
  }

 private:
  std::u16string text_;
  const bool current_;
  std::optional<identity::IdentityMark> mark_;
  std::pair<SkColor, SkColor> light_;
  const size_t count_;
};

BEGIN_METADATA(GroupCaption)
END_METADATA

// A tile's "…": a frosted circle that opens the Space's menu (Open, Edit
// Space…, Delete Space…). Quiet until the pointer is over it.
class MoreButton : public views::Button {
  METADATA_HEADER(MoreButton, views::Button)

 public:
  explicit MoreButton(PressedCallback callback)
      : views::Button(std::move(callback)) {
    GetViewAccessibility().SetName(u"Space options");
    SetTooltipText(u"Space options");
    views::InstallCircleHighlightPathGenerator(this);
    views::FocusRing::Install(this);
    SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool hot = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setColor(SkColorSetA(SK_ColorBLACK, hot ? 0x55 : 0x26));
    canvas->DrawCircle(gfx::PointF(width() / 2.f, height() / 2.f),
                       width() / 2.f, fill);
    const int icon = 14;
    gfx::ScopedCanvas scoped(canvas);
    canvas->Translate(gfx::Vector2d((width() - icon) / 2, (height() - icon) / 2));
    gfx::PaintVectorIcon(canvas, LucideIcon("ellipsis"), icon,
                         SkColorSetA(SK_ColorWHITE, hot ? 0xFF : 0xC8));
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }
};

BEGIN_METADATA(MoreButton)
END_METADATA

class SpaceListSheet;

// One Space as a tile in its light: its icon in a frosted well, its name and
// how many tabs it keeps; "Here" on the Space this window shows, another
// Identity's mark on its Spaces. Read aloud as "<Space>, <Identity>".
class SpaceRow : public views::Button {
  METADATA_HEADER(SpaceRow, views::Button)

 public:
  SpaceRow(PressedCallback callback,
           PressedCallback more,
           const identity::SearchResult& result,
           std::optional<identity::IdentityMark> mark,
           bool shown_here,
           size_t order,
           const SpaceListSheet* sheet);

  void SetHighlighted(bool highlighted) {
    if (highlighted_ == highlighted) {
      return;
    }
    highlighted_ = highlighted;
    SchedulePaint();
  }
  views::View* more() { return more_; }

  void Layout(PassKey) override {
    more_->SetBounds(width() - kRowInset - kMoreSize, kRowInset + 3, kMoreSize,
                     kMoreSize);
  }
  void PaintButtonContents(gfx::Canvas* canvas) override;
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  raw_ptr<views::Button> more_ = nullptr;
  const identity::SpaceRef space_;
  std::optional<identity::IdentityMark> mark_;
  const bool shown_here_;
  const size_t order_;
  raw_ptr<const SpaceListSheet> sheet_;
  bool highlighted_ = false;
};

BEGIN_METADATA(SpaceRow)
END_METADATA

// "New Space" at the end of this window's group: a dashed outline.
class NewSpaceTile : public views::Button {
  METADATA_HEADER(NewSpaceTile, views::Button)

 public:
  explicit NewSpaceTile(PressedCallback callback)
      : views::Button(std::move(callback)) {
    GetViewAccessibility().SetName(u"New Space");
    SetTooltipText(u"New Space");
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(),
                                                  kTileRadius);
    views::FocusRing::Install(this);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    gfx::RectF r(GetLocalBounds());
    r.Inset(1.5f);
    const bool hot = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (hot) {
      PaintGlassRect(canvas, r, kTileRadius, Glass::kRaised, IsDark(this));
    }
    cc::PaintFlags outline;
    outline.setAntiAlias(true);
    outline.setStyle(cc::PaintFlags::kStroke_Style);
    outline.setStrokeWidth(1.5f);
    outline.setColor(Foreground(this, hot ? 0x80 : 0x40));
    const SkScalar dashes[] = {6, 5};
    outline.setPathEffect(cc::PathEffect::MakeDash(dashes, 2, 0));
    canvas->DrawRoundRect(r, kTileRadius, outline);
    const int icon = 20;
    PaintSpaceIcon(canvas,
                   gfx::Rect((width() - icon) / 2, height() / 2 - icon - 2,
                             icon, icon),
                   "plus", Foreground(this, hot ? 0xE0 : 0x99));
    canvas->DrawStringRectWithFlags(
        u"New Space", UiFont(gfx::Font::Weight::MEDIUM),
        Foreground(this, hot ? 0xE0 : 0x99),
        gfx::Rect(0, height() / 2 + 4, width(), 20),
        gfx::Canvas::TEXT_ALIGN_CENTER);
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }
};

BEGIN_METADATA(NewSpaceTile)
END_METADATA

// The grid: captions across the full width, tiles in columns under them.
class SpaceGrid : public views::View {
  METADATA_HEADER(SpaceGrid, views::View)

 public:
  struct Group {
    raw_ptr<views::View> caption;
    std::vector<raw_ptr<views::View>> tiles;
  };

  void Clear() {
    groups_.clear();
    RemoveAllChildViews();
  }
  void AddGroup(std::unique_ptr<views::View> caption) {
    groups_.push_back({AddChildView(std::move(caption)), {}});
  }
  template <typename T>
  T* AddTile(std::unique_ptr<T> tile) {
    T* raw = AddChildView(std::move(tile));
    groups_.back().tiles.push_back(raw);
    return raw;
  }
  // A message where the tiles would be (nothing matches).
  void SetEmpty(std::unique_ptr<views::View> empty) {
    empty_ = AddChildView(std::move(empty));
  }

  static int Columns(int width) {
    return std::max(2, (width + kRowGap) / (kTileMinWidth + kRowGap));
  }

  int HeightFor(int width) const {
    if (groups_.empty()) {
      return empty_ ? kRowHeight : 0;
    }
    const int columns = Columns(width);
    int h = 0;
    for (size_t g = 0; g < groups_.size(); ++g) {
      if (g > 0) {
        h += kGroupGap;
      }
      const int rows =
          (static_cast<int>(groups_[g].tiles.size()) + columns - 1) / columns;
      h += kCaptionHeight + kCaptionGap + rows * kRowHeight +
           std::max(0, rows - 1) * kRowGap;
    }
    return h;
  }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    const int w = available_size.width().is_bounded()
                      ? available_size.width().value()
                      : (width() > 0 ? width() : kListWidth - 2 * kPanelPadding);
    return gfx::Size(w, HeightFor(w));
  }

  void Layout(PassKey) override {
    if (empty_ && groups_.empty()) {
      empty_->SetBounds(0, 0, width(), kRowHeight);
      return;
    }
    const int columns = Columns(width());
    const int tile_w = (width() - (columns - 1) * kRowGap) / columns;
    int y = 0;
    for (size_t g = 0; g < groups_.size(); ++g) {
      if (g > 0) {
        y += kGroupGap;
      }
      groups_[g].caption->SetBounds(0, y, width(), kCaptionHeight);
      y += kCaptionHeight + kCaptionGap;
      const auto& tiles = groups_[g].tiles;
      for (size_t i = 0; i < tiles.size(); ++i) {
        const int col = static_cast<int>(i) % columns;
        const int row = static_cast<int>(i) / columns;
        tiles[i]->SetBounds(col * (tile_w + kRowGap),
                            y + row * (kRowHeight + kRowGap), tile_w,
                            kRowHeight);
      }
      const int rows = (static_cast<int>(tiles.size()) + columns - 1) / columns;
      y += rows * kRowHeight + std::max(0, rows - 1) * kRowGap;
    }
  }

 private:
  std::vector<Group> groups_;
  raw_ptr<views::View> empty_ = nullptr;
};

BEGIN_METADATA(SpaceGrid)
END_METADATA

// The sheet over the page: a faint scrim and, centred, the glass panel.
class SpaceListSheet : public views::View,
                       public views::TextfieldController,
                       public views::ContextMenuController,
                       public ui::SimpleMenuModel::Delegate {
  METADATA_HEADER(SpaceListSheet, views::View)

 public:
  SpaceListSheet(BrowserWindowInterface* browser, base::OnceClosure close)
      : browser_(browser),
        close_(std::move(close)),
        opened_(base::TimeTicks::Now()),
        menu_model_(this) {
    GetViewAccessibility().SetRole(ax::mojom::Role::kDialog);
    GetViewAccessibility().SetName(u"All Spaces");
    const film::Palette palette = film::PaletteFor(browser_);
    light_ = {palette[1].toSkColor(), palette[3].toSkColor()};

    field_ = AddChildView(std::make_unique<views::Textfield>());
    field_->SetController(this);
    field_->SetFontList(UiFont().DeriveWithSizeDelta(3));
    field_->SetPlaceholderText(u"Go to a Space");
    field_->GetViewAccessibility().SetName(u"Find a Space");
    field_->SetBorder(views::CreateEmptyBorder(gfx::Insets()));
    field_->SetBackgroundEnabled(false);

    scroll_ = AddChildView(std::make_unique<views::ScrollView>());
    scroll_->SetBackgroundColor(std::nullopt);
    scroll_->SetHorizontalScrollBarMode(
        views::ScrollView::ScrollBarMode::kDisabled);
    scroll_->SetDrawOverflowIndicator(false);
    grid_ = scroll_->SetContents(std::make_unique<SpaceGrid>());
    grid_->GetViewAccessibility().SetRole(ax::mojom::Role::kList);
    grid_->GetViewAccessibility().SetName(u"Spaces");

    AddAccelerator(ui::Accelerator(ui::VKEY_ESCAPE, ui::EF_NONE));
    // Identities load, unload and rename while the sheet is open.
    subscription_ = AddIdentityBarCallback(base::BindRepeating(
        &SpaceListSheet::Rebuild, base::Unretained(this), false));
    Rebuild(/*reset_selection=*/true);
    if (!ReduceMotion()) {
      timer_.Start(FROM_HERE, base::Hertz(60), this, &SpaceListSheet::Tick);
    }
  }

  views::Textfield* field() { return field_; }

  // 0..1: how far tile `order` has settled in (1 with Reduce Motion).
  float Settle(size_t order) const {
    if (ReduceMotion()) {
      return 1;
    }
    const double ms = (base::TimeTicks::Now() - opened_).InMillisecondsF() -
                      60.0 - 22.0 * std::min<size_t>(order, 18);
    const float t = std::clamp(static_cast<float>(ms / 260.0), 0.f, 1.f);
    return 1 - std::pow(1 - t, 3);
  }

  void Layout(PassKey) override {
    const int w = std::min(kListWidth, std::max(0, width() - 32));
    const int inner = std::max(0, w - 2 * kPanelPadding);
    const int top = kPanelPadding + kTitleHeight + kTitleGap + kFieldHeight +
                    kFieldGap;
    const int bottom = kRowInset + kHintHeight;
    const int max_panel = std::max(0, std::min(kListMaxHeight, height() - 32));
    const int grid_h = grid_->HeightFor(inner);
    const int list_max = std::max(kRowHeight, max_panel - top - bottom);
    const int shown = std::min(grid_h, list_max);
    if (list_max != clip_height_) {
      clip_height_ = list_max;
      scroll_->ClipHeightTo(0, list_max);
    }
    const int h = top + std::max(shown, kRowHeight) + bottom;
    const float appear = Settle(0);
    const int rise = static_cast<int>((1 - std::min(1.f, appear * 1.6f)) * 12);
    panel_ = gfx::Rect((width() - w) / 2,
                       std::max(16, (height() - h) / 2) + rise, w, h);
    field_well_ = gfx::Rect(panel_.x() + kPanelPadding,
                            panel_.y() + kPanelPadding + kTitleHeight +
                                kTitleGap,
                            inner, kFieldHeight);
    field_->SetBounds(field_well_.x() + 44, field_well_.y() + 6,
                      std::max(0, inner - 44 - 16), kFieldHeight - 12);
    scroll_->SetBounds(panel_.x() + kPanelPadding, panel_.y() + top, inner,
                       std::max(shown, kRowHeight));
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const bool dark = IsDark(this);
    const float appear = std::min(1.f, Settle(0) * 1.6f);
    canvas->FillRect(GetLocalBounds(),
                     SkColorSetA(SK_ColorBLACK,
                                 static_cast<SkAlpha>((dark ? 0x60 : 0x2C) *
                                                      appear)));
    PaintPopover(this, canvas, panel_);
    // The window's light washes in from the top corner.
    {
      gfx::ScopedCanvas scoped(canvas);
      const SkPath clip = SkPath::RRect(gfx::RectToSkRect(panel_),
                                        kRadiusPopover, kRadiusPopover);
      canvas->ClipPath(clip, true);
      const SkColor4f colors[] = {
          Color4(SkColorSetA(light_.first, dark ? 0x38 : 0x26)),
          Color4(SkColorSetA(light_.second, 0x00))};
      cc::PaintFlags wash;
      wash.setShader(cc::PaintShader::MakeRadialGradient(
          SkPoint::Make(panel_.x() + panel_.width() * 0.15f, panel_.y()),
          panel_.width() * 0.7f, colors, nullptr, 2, SkTileMode::kClamp));
      canvas->DrawRect(gfx::RectF(panel_), wash);
    }
    // Title and how many there are.
    const int x = panel_.x() + kPanelPadding;
    const int inner = panel_.width() - 2 * kPanelPadding;
    const gfx::Rect title_box(x, panel_.y() + kPanelPadding, inner,
                              kTitleHeight);
    canvas->DrawStringRect(
        u"Spaces", UiFont(gfx::Font::Weight::BOLD).DeriveWithSizeDelta(8),
        Foreground(this), title_box);
    canvas->DrawStringRectWithFlags(summary_, UiFont(), Muted(this), title_box,
                                    gfx::Canvas::TEXT_ALIGN_RIGHT);
    // The search well with its magnifier.
    PaintGlassRect(canvas, gfx::RectF(field_well_), kFieldHeight / 2.f,
                   Glass::kInset, dark);
    if (field_->HasFocus()) {
      const SkPath rim = SkPath::RRect(gfx::RectToSkRect(field_well_),
                                       kFieldHeight / 2.f, kFieldHeight / 2.f);
      film::PaintSpectralRim(canvas, rim, dark, 0.8f);
    }
    PaintSpaceIcon(canvas,
                   gfx::Rect(field_well_.x() + 16,
                             field_well_.y() + (kFieldHeight - 18) / 2, 18, 18),
                   "search", Muted(this));
    if (!empty_text_.empty()) {
      canvas->DrawStringRectWithFlags(
          empty_text_, UiFont(gfx::Font::Weight::MEDIUM), Muted(this),
          scroll_->bounds(), gfx::Canvas::TEXT_ALIGN_CENTER);
    }
    // Keyboard hints.
    PaintHints(canvas, gfx::Rect(x, panel_.bottom() - kHintHeight, inner,
                                 kHintHeight - 6));
  }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    field_->SetColor(Foreground(this));
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    // A click on the scrim, outside the panel, closes the sheet.
    if (!panel_.Contains(event.location())) {
      Close();
    }
    return true;
  }

  bool AcceleratorPressed(const ui::Accelerator& accelerator) override {
    Close();
    return true;
  }

  // views::TextfieldController:
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& event) override {
    if (event.type() != ui::EventType::kKeyPressed) {
      return false;
    }
    switch (event.key_code()) {
      case ui::VKEY_DOWN:
        Select(Vertical(+1));
        return true;
      case ui::VKEY_UP:
        Select(Vertical(-1));
        return true;
      case ui::VKEY_RIGHT:
        if (sender->GetText().empty() ||
            sender->GetCursorPosition() == sender->GetText().size()) {
          Select(identity::StepSelection(selected_, 1, rows_.size()));
          return true;
        }
        return false;
      case ui::VKEY_LEFT:
        if (sender->GetText().empty()) {
          Select(identity::StepSelection(selected_, -1, rows_.size()));
          return true;
        }
        return false;
      case ui::VKEY_TAB:
        Select(identity::StepSelection(
            selected_, event.IsShiftDown() ? -1 : 1, rows_.size()));
        return true;
      case ui::VKEY_RETURN:
        if (selected_ >= 0) {
          Open(static_cast<size_t>(selected_));
        }
        return true;
      case ui::VKEY_BACK:
        // ⌘⌫ deletes the selected Space (asks first).
        if (event.IsCommandDown() && selected_ >= 0) {
          Delete(static_cast<size_t>(selected_));
          return true;
        }
        return false;
      case ui::VKEY_ESCAPE:
        Close();
        return true;
      default:
        return false;
    }
  }
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& text) override {
    Rebuild(/*reset_selection=*/true);
  }

 private:
  struct Target {
    std::string profile_key;
    std::string space_id;
  };

  void PaintHints(gfx::Canvas* canvas, const gfx::Rect& box) {
    const gfx::FontList key_font = UiCaptionFont(gfx::Font::Weight::SEMIBOLD);
    const gfx::FontList font = UiCaptionFont();
    const std::pair<std::u16string, std::u16string> hints[] = {
        {u"← → ↑ ↓", u"Move"}, {u"↩", u"Open"}, {u"⌘⌫", u"Delete"},
        {u"esc", u"Close"}};
    int total = 0;
    for (const auto& [key, label] : hints) {
      total += gfx::Canvas::GetStringWidth(key, key_font) + 2 * kKeyCapPaddingH +
               6 + gfx::Canvas::GetStringWidth(label, font) + 20;
    }
    int x = box.x() + (box.width() - total) / 2;
    const int cap_h = 18;
    const int y = box.y() + (box.height() - cap_h) / 2;
    for (const auto& [key, label] : hints) {
      const int kw =
          gfx::Canvas::GetStringWidth(key, key_font) + 2 * kKeyCapPaddingH;
      const gfx::RectF cap(x, y, kw, cap_h);
      PaintGlassRect(canvas, cap, kRadiusChip, Glass::kRaised, IsDark(this));
      canvas->DrawStringRectWithFlags(key, key_font, Muted(this),
                                      gfx::ToEnclosingRect(cap),
                                      gfx::Canvas::TEXT_ALIGN_CENTER);
      x += kw + 6;
      const int lw = gfx::Canvas::GetStringWidth(label, font);
      canvas->DrawStringRect(label, font, Muted(this),
                             gfx::Rect(x, y, lw, cap_h));
      x += lw + 20;
    }
  }

  void Tick() {
    if (Settle(std::min<size_t>(rows_.size(), 18)) >= 1) {
      timer_.Stop();
    }
    InvalidateLayout();
    SchedulePaint();
    for (SpaceRow* row : rows_) {
      row->SchedulePaint();
    }
  }

  // Up/Down: the tile in the next row above or below whose centre is nearest
  // horizontally; past either end, wraps like StepSelection.
  int Vertical(int direction) const {
    if (rows_.empty()) {
      return -1;
    }
    if (selected_ < 0 || static_cast<size_t>(selected_) >= rows_.size()) {
      return identity::StepSelection(selected_, direction, rows_.size());
    }
    const gfx::Rect from = rows_[selected_]->bounds();
    int best = -1;
    int best_dy = 0;
    int best_dx = 0;
    for (size_t i = 0; i < rows_.size(); ++i) {
      const gfx::Rect to = rows_[i]->bounds();
      const int dy = (to.y() - from.y()) * direction;
      if (dy <= 0) {
        continue;
      }
      const int dx = std::abs(to.CenterPoint().x() - from.CenterPoint().x());
      if (best < 0 || dy < best_dy || (dy == best_dy && dx < best_dx)) {
        best = static_cast<int>(i);
        best_dy = dy;
        best_dx = dx;
      }
    }
    // Nothing further that way: wrap to the first or last tile.
    return best >= 0 ? best
                     : identity::StepSelection(-1, direction, rows_.size());
  }

  // Rebuilds the tiles for the field's text. A fresh search selects the
  // first tile that is not the Space already shown here (Return then goes
  // somewhere); a refresh from outside keeps the selected Space if it is
  // still listed.
  void Rebuild(bool reset_selection) {
    std::string keep;
    if (!reset_selection && selected_ >= 0 &&
        static_cast<size_t>(selected_) < targets_.size()) {
      keep = identity::BarKey(targets_[selected_].profile_key,
                              targets_[selected_].space_id);
    }
    grid_->Clear();
    rows_.clear();
    targets_.clear();
    selected_ = -1;

    const SpaceCatalog catalog = SpaceCatalogFor(browser_);
    const std::vector<identity::ListGroup> groups = identity::BuildSpaceList(
        field_->GetText(), catalog.items, catalog.current_key);
    size_t profiles = 0;
    std::vector<std::string> seen_profiles;
    for (const identity::SearchItem& item : catalog.items) {
      if (std::ranges::find(seen_profiles, item.space.profile_key) ==
          seen_profiles.end()) {
        seen_profiles.push_back(item.space.profile_key);
      }
    }
    profiles = seen_profiles.size();
    space_counts_.clear();
    for (const identity::SearchItem& item : catalog.items) {
      ++space_counts_[item.space.profile_key];
    }
    summary_ = base::NumberToString16(catalog.items.size()) +
               (catalog.items.size() == 1 ? u" Space" : u" Spaces");
    if (profiles > 1) {
      summary_ += u" in " + base::NumberToString16(profiles) + u" profiles";
    }

    int first_elsewhere = -1;
    int kept = -1;
    for (const identity::ListGroup& group : groups) {
      std::optional<identity::IdentityMark> mark;
      if (!group.current) {
        mark = identity::MarkFor(
            {group.profile_key, group.identity_name, /*is_current=*/false});
      }
      grid_->AddGroup(std::make_unique<GroupCaption>(
          group.identity_name, group.current, mark, light_, group.rows.size()));
      for (const identity::SearchResult& result : group.rows) {
        const std::string key = identity::BarKey(result.space);
        const bool shown_here = key == catalog.shown_key;
        const size_t index = rows_.size();
        rows_.push_back(grid_->AddTile(std::make_unique<SpaceRow>(
            base::BindRepeating(&SpaceListSheet::Open, base::Unretained(this),
                                index),
            base::BindRepeating(&SpaceListSheet::ShowMenuForMore,
                                base::Unretained(this), index),
            result, mark, shown_here, index, this)));
        rows_.back()->set_context_menu_controller(this);
        targets_.push_back({result.space.profile_key, result.space.space_id});
        if (!shown_here && first_elsewhere < 0) {
          first_elsewhere = static_cast<int>(index);
        }
        if (key == keep) {
          kept = static_cast<int>(index);
        }
      }
      if (group.current && field_->GetText().empty()) {
        grid_->AddTile(std::make_unique<NewSpaceTile>(base::BindRepeating(
            &SpaceListSheet::NewSpace, base::Unretained(this))));
      }
    }
    if (rows_.empty()) {
      auto empty = std::make_unique<views::View>();
      empty->GetViewAccessibility().SetRole(ax::mojom::Role::kStaticText);
      empty_text_ =
          field_->GetText().empty() ? u"No Spaces yet" : u"No Spaces match";
      empty->GetViewAccessibility().SetName(empty_text_);
      grid_->SetEmpty(std::move(empty));
    } else {
      empty_text_.clear();
    }
    Select(kept >= 0 ? kept
                     : first_elsewhere >= 0 ? first_elsewhere
                                            : (rows_.empty() ? -1 : 0));
    grid_->InvalidateLayout();
    InvalidateLayout();
    SchedulePaint();
  }

  void Select(int index) {
    selected_ = index;
    for (size_t i = 0; i < rows_.size(); ++i) {
      rows_[i]->SetHighlighted(static_cast<int>(i) == selected_);
    }
    if (selected_ >= 0 && static_cast<size_t>(selected_) < rows_.size()) {
      rows_[selected_]->ScrollViewToVisible();
      // Screen readers follow the highlight while focus stays in the field.
      if (GetWidget()) {
        rows_[selected_]->NotifyAccessibilityEventDeprecated(
            ax::mojom::Event::kSelection, true);
      }
    }
  }

  void Open(size_t index) {
    if (index >= targets_.size()) {
      return;
    }
    const Target target = targets_[index];
    // Close first (posted), then switch (posted after it): the sheet is gone
    // before a handoff orders this window out.
    BrowserWindowInterface* browser = browser_;
    Close();
    SwitchToIdentitySpaceSoon(browser, target.profile_key, target.space_id);
  }

  // views::ContextMenuController: a right-click on a tile.
  void ShowContextMenuForViewImpl(views::View* source,
                                  const gfx::Point& point,
                                  ui::mojom::MenuSourceType type) override {
    for (size_t i = 0; i < rows_.size(); ++i) {
      if (rows_[i] == source) {
        ShowMenu(i, gfx::Rect(point, gfx::Size()), type);
        return;
      }
    }
  }

  // ui::SimpleMenuModel::Delegate:
  void ExecuteCommand(int command_id, int event_flags) override {
    if (menu_index_ >= targets_.size()) {
      return;
    }
    switch (command_id) {
      case kOpenCommand:
        Open(menu_index_);
        return;
      case kEditCommand:
        Edit(menu_index_);
        return;
      case kDeleteCommand:
        Delete(menu_index_);
        return;
    }
  }

  void ShowMenuForMore(size_t index) {
    if (index < rows_.size()) {
      ShowMenu(index, rows_[index]->more()->GetBoundsInScreen(),
               ui::mojom::MenuSourceType::kMouse);
    }
  }

  void ShowMenu(size_t index,
                const gfx::Rect& anchor,
                ui::mojom::MenuSourceType type) {
    if (index >= targets_.size()) {
      return;
    }
    menu_index_ = index;
    Select(static_cast<int>(index));
    menu_model_.Clear();
    menu_model_.AddItem(kOpenCommand, u"Open");
    menu_model_.AddItem(kEditCommand, u"Edit Space…");
    menu_model_.AddSeparator(ui::NORMAL_SEPARATOR);
    menu_model_.AddItem(kDeleteCommand, u"Delete Space…");
    // Every profile keeps at least one Space.
    menu_model_.SetEnabledAt(
        menu_model_.GetIndexOfCommandId(kDeleteCommand).value(),
        space_counts_[targets_[index].profile_key] > 1);
    menu_runner_ = std::make_unique<views::MenuRunner>(
        &menu_model_,
        views::MenuRunner::HAS_MNEMONICS | views::MenuRunner::CONTEXT_MENU);
    menu_runner_->RunMenuAt(GetWidget(), nullptr, anchor,
                            views::MenuAnchorPosition::kTopLeft, type);
  }

  // Edit Space for any profile's Space, in a popover on its tile; the sheet
  // stays open and shows the edits as they are made.
  void Edit(size_t index) {
    const Target target = targets_[index];
    Profile* profile = IdentityProfileForKey(browser_, target.profile_key);
    if (!profile) {
      return;
    }
    ShowEditSpace(browser_, target.space_id, rows_[index], profile);
  }

  // Delete Space for any profile's Space; asks first.
  void Delete(size_t index) {
    if (index >= targets_.size() ||
        space_counts_[targets_[index].profile_key] <= 1) {
      return;
    }
    const Target target = targets_[index];
    if (Profile* profile =
            IdentityProfileForKey(browser_, target.profile_key)) {
      PromptDeleteSpaceIn(browser_, profile, target.space_id);
    }
  }

  void NewSpace() {
    base::WeakPtr<BrowserWindowInterface> browser = browser_->GetWeakPtr();
    Close();
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<BrowserWindowInterface> browser) {
                         if (browser) {
                           ShowCreateSpace(browser.get());
                         }
                       },
                       browser));
  }

  void Close() {
    timer_.Stop();
    if (close_) {
      std::move(close_).Run();
    }
  }

  raw_ptr<BrowserWindowInterface> browser_;
  base::OnceClosure close_;
  const base::TimeTicks opened_;
  base::CallbackListSubscription subscription_;
  raw_ptr<views::Textfield> field_ = nullptr;
  raw_ptr<views::ScrollView> scroll_ = nullptr;
  raw_ptr<SpaceGrid> grid_ = nullptr;
  std::vector<raw_ptr<SpaceRow>> rows_;
  std::vector<Target> targets_;
  std::pair<SkColor, SkColor> light_;
  std::u16string summary_;
  std::u16string empty_text_;
  gfx::Rect panel_;
  gfx::Rect field_well_;
  int selected_ = -1;
  int clip_height_ = -1;
  base::RepeatingTimer timer_;
  // The Space menu (right-click or "…").
  enum { kOpenCommand = 1, kEditCommand, kDeleteCommand };
  ui::SimpleMenuModel menu_model_;
  std::unique_ptr<views::MenuRunner> menu_runner_;
  size_t menu_index_ = 0;
  std::map<std::string, size_t> space_counts_;
};

BEGIN_METADATA(SpaceListSheet)
END_METADATA

SpaceRow::SpaceRow(PressedCallback callback,
                   PressedCallback more,
                   const identity::SearchResult& result,
                   std::optional<identity::IdentityMark> mark,
                   bool shown_here,
                   size_t order,
                   const SpaceListSheet* sheet)
    : views::Button(std::move(callback)),
      space_(result.space),
      mark_(std::move(mark)),
      shown_here_(shown_here),
      order_(order),
      sheet_(sheet) {
  GetViewAccessibility().SetName(
      identity::RowAccessibleName(result.space.name, result.identity_name));
  if (shown_here_) {
    GetViewAccessibility().SetDescription(u"Shown in this window");
  }
  SetTooltipText(
      identity::RowAccessibleName(result.space.name, result.identity_name));
  // The search field keeps focus; the arrow keys move the highlight. Tab
  // still reaches the tiles for people who move by focus.
  SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
  views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(),
                                                kTileRadius);
  more_ = AddChildView(std::make_unique<MoreButton>(std::move(more)));
}

void SpaceRow::PaintButtonContents(gfx::Canvas* canvas) {
  const bool dark = IsDark(this);
  const bool hot = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
  const float settle = sheet_->Settle(order_);
  if (settle <= 0) {
    return;
  }
  gfx::ScopedCanvas scoped(canvas);
  if (settle < 1) {
    canvas->SaveLayerAlpha(static_cast<uint8_t>(255 * settle));
    canvas->Translate(gfx::Vector2d(0, static_cast<int>((1 - settle) * 10)));
  }
  gfx::RectF r(GetLocalBounds());
  // Lifted when chosen or under the pointer; resting tiles sit a little in.
  if (!highlighted_ && !hot) {
    r.Inset(2);
  }
  const SkPath shape = SkPath::RRect(gfx::RectFToSkRect(r), kTileRadius,
                                     kTileRadius);

  // The Space's light, a sheen across the top, a shade under the text.
  const auto [a, b] = SpaceColors(space_);
  {
    const SkPoint points[] = {{r.x(), r.y()}, {r.right(), r.bottom()}};
    const SkColor4f colors[] = {Color4(a), Color4(b)};
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setShader(cc::PaintShader::MakeLinearGradient(
        points, colors, nullptr, 2, SkTileMode::kClamp));
    canvas->DrawPath(shape, fill);
  }
  {
    gfx::ScopedCanvas clip(canvas);
    canvas->ClipPath(shape, true);
    const SkPoint points[] = {{0, r.y()}, {0, r.bottom()}};
    const SkColor4f colors[] = {Color4(SkColorSetA(SK_ColorWHITE, 0x30)),
                                Color4(SkColorSetA(SK_ColorWHITE, 0x00)),
                                Color4(SkColorSetA(SK_ColorBLACK, 0x00)),
                                Color4(SkColorSetA(SK_ColorBLACK, 0x55))};
    const SkScalar stops[] = {0, 0.42f, 0.5f, 1};
    cc::PaintFlags shade;
    shade.setShader(cc::PaintShader::MakeLinearGradient(
        points, colors, stops, 4, SkTileMode::kClamp));
    canvas->DrawRect(r, shade);
  }
  if (highlighted_ || hot || shown_here_) {
    film::PaintSpectralRim(canvas, shape, dark,
                           highlighted_ ? 1.6f : (hot ? 1.0f : 0.7f));
  }
  if (highlighted_) {
    // The keyboard's choice: a clear ring just outside the tile.
    cc::PaintFlags ring;
    ring.setAntiAlias(true);
    ring.setStyle(cc::PaintFlags::kStroke_Style);
    ring.setStrokeWidth(2);
    ring.setColor(SkColorSetA(SK_ColorWHITE, 0xE6));
    gfx::RectF inner = r;
    inner.Inset(1);
    canvas->DrawRoundRect(inner, kTileRadius - 1, ring);
  }

  // The icon in a frosted well.
  const gfx::RectF well(r.x() + kRowInset, r.y() + kRowInset, kIconWell,
                        kIconWell);
  cc::PaintFlags frost;
  frost.setAntiAlias(true);
  frost.setColor(SkColorSetA(SK_ColorWHITE, 0x38));
  canvas->DrawRoundRect(well, kIconWell / 2.f, frost);
  PaintSpaceIcon(canvas,
                 gfx::Rect(base::ClampRound(well.x() + (kIconWell - kIconSize) / 2.f),
                           base::ClampRound(well.y() + (kIconWell - kIconSize) / 2.f),
                           kIconSize, kIconSize),
                 space_.icon, SK_ColorWHITE);

  // "Here" on the Space this window shows; another Identity's mark.
  if (shown_here_) {
    const std::u16string here = u"Here";
    const gfx::FontList font = UiCaptionFont(gfx::Font::Weight::BOLD);
    const int w = gfx::Canvas::GetStringWidth(here, font) + 16;
    const gfx::RectF pill(r.right() - kRowInset - kMoreSize - 6 - w,
                          r.y() + kRowInset + 5, w, 20);
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setColor(SkColorSetA(SK_ColorWHITE, 0xEE));
    canvas->DrawRoundRect(pill, 10, fill);
    canvas->DrawStringRectWithFlags(here, font, a, gfx::ToEnclosingRect(pill),
                                    gfx::Canvas::TEXT_ALIGN_CENTER);
  } else if (mark_) {
    PaintMarkDot(canvas,
                 gfx::RectF(r.right() - kRowInset - kMoreSize - 6 - kMarkDot - 2,
                            r.y() + kRowInset + 7, kMarkDot + 2, kMarkDot + 2),
                 *mark_);
  }

  // Name and tab count, white on the shade.
  const int text_x = base::ClampRound(r.x()) + kRowInset + 2;
  const int text_w = std::max(0, base::ClampRound(r.width()) - 2 * kRowInset);
  const gfx::FontList name_font =
      UiFont(gfx::Font::Weight::SEMIBOLD).DeriveWithSizeDelta(1);
  canvas->DrawStringRect(
      gfx::ElideText(space_.name, name_font, text_w, gfx::ELIDE_TAIL),
      name_font, SK_ColorWHITE,
      gfx::Rect(text_x, base::ClampRound(r.bottom()) - kRowInset - 36, text_w,
                20));
  const std::u16string tabs =
      space_.tab_count == 0
          ? std::u16string(u"No tabs")
          : base::NumberToString16(space_.tab_count) +
                (space_.tab_count == 1 ? u" tab" : u" tabs");
  canvas->DrawStringRect(tabs, UiCaptionFont(gfx::Font::Weight::MEDIUM),
                         SkColorSetA(SK_ColorWHITE, 0xC0),
                         gfx::Rect(text_x,
                                   base::ClampRound(r.bottom()) - kRowInset - 16,
                                   text_w, 14));
}

// One open list per window, over its page card (as CreateSpaceHost).
class SpaceListHost {
 public:
  explicit SpaceListHost(BrowserView* browser_view)
      : browser_view_(browser_view) {
    overlay_ = std::make_unique<Overlay>(
        browser_view,
        std::make_unique<SpaceListSheet>(
            browser_view->browser(),
            base::BindOnce(&SpaceListHost::PostClose,
                           weak_factory_.GetWeakPtr())),
        "RamosusSpaceList", Overlay::Layer::kPageSheet);
  }

  void Show() {
    views::View* card = browser_view_->contents_container();
    if (!card) {
      return;
    }
    overlay_->Show(views::View::ConvertRectToTarget(card, browser_view_,
                                                    card->GetLocalBounds()));
    if (auto* sheet = static_cast<SpaceListSheet*>(overlay_->contents())) {
      sheet->field()->RequestFocus();
    }
  }

 private:
  void PostClose() {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&SpaceListHost::Close, weak_factory_.GetWeakPtr()));
  }
  void Close() {
    overlay_->Hide();
    if (content::WebContents* contents = browser_view_->browser()
                                             ->GetTabStripModel()
                                             ->GetActiveWebContents()) {
      contents->Focus();
    }
  }

  raw_ptr<BrowserView> browser_view_;
  std::unique_ptr<Overlay> overlay_;
  base::WeakPtrFactory<SpaceListHost> weak_factory_{this};
};

}  // namespace
}  // namespace mori

DEFINE_UI_CLASS_PROPERTY_TYPE(mori::SpaceListHost*)

namespace mori {
namespace {
DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(SpaceListHost, kSpaceListHostKey)
}  // namespace

void ShowSpaceList(BrowserWindowInterface* browser) {
  if (!SpaceSearchAvailable(browser)) {
    return;
  }
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  if (!browser_view || !browser_view->GetWidget()) {
    return;
  }
  // A fresh sheet each time (it lists the Identities loaded right now).
  SpaceListHost* host = browser_view->SetProperty(
      kSpaceListHostKey, std::make_unique<SpaceListHost>(browser_view));
  host->Show();
}

}  // namespace mori

// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The import sheet (ramosus_import_sheet.h). Everything is drawn here, on
// the glass of the Space list and the Create Space sheet: a header where the
// source's icon hands its light to Ramosus's, one card per source profile
// with its Spaces as tinted chips, and a footer. While the import runs the
// cards show their progress; when it is over the header settles into a check.
//
// Motion follows Reduce Motion: with it on nothing moves (the frames are the
// still ones).
//
// Spacing (docs/ramosus/SPACING.md): panel edge 28; icons 56; icons to title
// 20; title to subtitle 8; subtitle to cards 24; cards 12 apart; cards to
// footer 24; card padding 20.

#include "chrome/browser/ui/views/ramosus/ramosus_import_sheet.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/hash/hash.h"
#include "base/memory/raw_ptr.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_film.h"
#include "chrome/browser/ui/views/ramosus/ramosus_glass.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_import.h"
#include "chrome/browser/ui/views/ramosus/ramosus_overlay.h"
#include "chrome/browser/ui/views/ramosus/ramosus_style.h"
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
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_elider.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"

namespace mori {
namespace {

constexpr int kPanelWidth = 600;
constexpr int kPanelMaxHeight = 720;
constexpr int kPad = 28;
constexpr int kIconSize = 56;
constexpr int kIconsToTitle = 20;
constexpr int kTitleHeight = 30;
constexpr int kTitleToSubtitle = 8;
constexpr int kSubtitleLine = 19;
constexpr int kSubtitleToCards = 24;
constexpr int kCardGap = 12;
constexpr int kCardsToFooter = 24;
constexpr int kFooterHeight = 40;
constexpr int kCardPad = 20;
constexpr int kCardRadius = 16;
constexpr int kCheck = 24;
constexpr int kChipHeight = 28;
constexpr int kChipDot = 20;

bool ReduceMotion() {
  return gfx::Animation::PrefersReducedMotion();
}

SkColor Rgb(uint32_t rgb) {
  return SkColorSetRGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}

// A Space's two colours: its own, else a tint from its name (stable).
std::pair<SkColor, SkColor> SpaceTint(const ImportSheetSpace& space) {
  if (space.colors.size() >= 2) {
    return {Rgb(space.colors[0]), Rgb(space.colors[1])};
  }
  if (space.colors.size() == 1) {
    const SkColor base = Rgb(space.colors[0]);
    SkScalar hsv[3];
    SkColorToHSV(base, hsv);
    hsv[0] = std::fmod(hsv[0] + 28, 360);
    return {base, SkHSVToColor(0xFF, hsv)};
  }
  const uint32_t h = base::PersistentHash(base::UTF16ToUTF8(space.name));
  const SkScalar a[3] = {static_cast<SkScalar>(h % 360), 0.55f, 0.86f};
  const SkScalar b[3] = {static_cast<SkScalar>((h % 360 + 36) % 360), 0.60f,
                         0.78f};
  return {SkHSVToColor(0xFF, a), SkHSVToColor(0xFF, b)};
}

SkColor4f Color4(SkColor c) {
  return SkColor4f::FromColor(c);
}

void FillGradientRound(gfx::Canvas* canvas,
                       const gfx::RectF& rect,
                       float radius,
                       SkColor a,
                       SkColor b) {
  const SkPoint points[] = {{rect.x(), rect.y()},
                            {rect.right(), rect.bottom()}};
  const SkColor4f colors[] = {Color4(a), Color4(b)};
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setShader(cc::PaintShader::MakeLinearGradient(
      points, colors, nullptr, 2, SkTileMode::kClamp));
  canvas->DrawRoundRect(rect, radius, flags);
}

// The palette of the window, as SkColors (the film's four).
std::array<SkColor, 4> PaletteColors(BrowserWindowInterface* browser) {
  const film::Palette palette = film::PaletteFor(browser);
  return {palette[0].toSkColor(), palette[1].toSkColor(),
          palette[2].toSkColor(), palette[3].toSkColor()};
}

// An icon of an app (Arc, Ramosus), or, when there is none to read, a glass
// tile with the name's first letter.
void PaintAppIcon(gfx::Canvas* canvas,
                  const gfx::RectF& box,
                  const gfx::ImageSkia& icon,
                  const std::u16string& fallback,
                  SkColor a,
                  SkColor b,
                  bool dark) {
  if (!icon.isNull()) {
    canvas->DrawImageInt(icon, 0, 0, icon.width(), icon.height(),
                         base::ClampRound(box.x()), base::ClampRound(box.y()),
                         base::ClampRound(box.width()),
                         base::ClampRound(box.height()), true);
    return;
  }
  const float r = box.width() * 0.2237f;  // macOS icon squircle-ish.
  FillGradientRound(canvas, box, r, a, b);
  const SkPath rim = SkPath::RRect(gfx::RectFToSkRect(box), r, r);
  film::PaintSpectralRim(canvas, rim, dark, 1.0f);
  canvas->DrawStringRectWithFlags(
      fallback.substr(0, 1),
      gfx::FontList()
          .DeriveWithWeight(gfx::Font::Weight::BOLD)
          .DeriveWithSizeDelta(static_cast<int>(box.height() * 0.42f) -
                               gfx::FontList().GetFontSize()),
      SK_ColorWHITE, gfx::ToEnclosingRect(box),
      gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
}

void PaintCheckMark(gfx::Canvas* canvas,
                    const gfx::RectF& box,
                    SkColor color,
                    float width,
                    float progress = 1) {
  // A tick drawn left to right; `progress` 0..1 draws part of it.
  const SkPoint p0 = {box.x() + box.width() * 0.27f,
                      box.y() + box.height() * 0.53f};
  const SkPoint p1 = {box.x() + box.width() * 0.44f,
                      box.y() + box.height() * 0.69f};
  const SkPoint p2 = {box.x() + box.width() * 0.74f,
                      box.y() + box.height() * 0.35f};
  const float l1 = SkPoint::Distance(p0, p1);
  const float l2 = SkPoint::Distance(p1, p2);
  float remaining = std::clamp(progress, 0.f, 1.f) * (l1 + l2);
  SkPathBuilder path;
  path.moveTo(p0);
  if (remaining <= l1) {
    const float t = l1 > 0 ? remaining / l1 : 1;
    path.lineTo(p0.fX + (p1.fX - p0.fX) * t, p0.fY + (p1.fY - p0.fY) * t);
  } else {
    path.lineTo(p1);
    remaining -= l1;
    const float t = l2 > 0 ? remaining / l2 : 1;
    path.lineTo(p1.fX + (p2.fX - p1.fX) * t, p1.fY + (p2.fY - p1.fY) * t);
  }
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(width);
  flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
  flags.setStrokeJoin(cc::PaintFlags::kRound_Join);
  flags.setColor(color);
  canvas->DrawPath(path.detach(), flags);
}

void PaintCross(gfx::Canvas* canvas, const gfx::RectF& box, SkColor color) {
  SkPathBuilder path;
  const float i = box.width() * 0.32f;
  path.moveTo(box.x() + i, box.y() + i);
  path.lineTo(box.right() - i, box.bottom() - i);
  path.moveTo(box.right() - i, box.y() + i);
  path.lineTo(box.x() + i, box.bottom() - i);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(2);
  flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
  flags.setColor(color);
  canvas->DrawPath(path.detach(), flags);
}

// An arc of a ring: a spinner while working, the drawn ring when finished.
void PaintArc(gfx::Canvas* canvas,
              const gfx::RectF& box,
              float start_degrees,
              float sweep_degrees,
              float width,
              SkColor a,
              SkColor b) {
  SkPathBuilder path;
  path.addArc(gfx::RectFToSkRect(box), start_degrees, sweep_degrees);
  const SkPoint points[] = {{box.x(), box.y()}, {box.right(), box.bottom()}};
  const SkColor4f colors[] = {Color4(a), Color4(b)};
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(width);
  flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
  flags.setShader(cc::PaintShader::MakeLinearGradient(
      points, colors, nullptr, 2, SkTileMode::kClamp));
  canvas->DrawPath(path.detach(), flags);
}

std::u16string Count(size_t n, const char16_t* one, const char16_t* many) {
  return base::NumberToString16(n) + u" " + (n == 1 ? one : many);
}

std::u16string Summary(const ImportSheetCard& card) {
  std::u16string out = Count(card.spaces.size(), u"Space", u"Spaces") +
                       u"  ·  " + Count(card.tabs, u"tab", u"tabs");
  if (card.folders) {
    out += u"  ·  " + Count(card.folders, u"folder", u"folders");
  }
  if (card.favorites) {
    out += u"  ·  " + Count(card.favorites, u"favorite", u"favorites");
  }
  return out;
}

std::u16string DestinationText(const ImportSheetCard& card) {
  switch (card.destination) {
    case ImportSheetCard::Destination::kCurrent:
      return card.destination_name.empty()
                 ? std::u16string(u"This profile")
                 : u"This profile · " + card.destination_name;
    case ImportSheetCard::Destination::kExisting:
      return card.destination_name;
    case ImportSheetCard::Destination::kNew:
      return u"New profile";
  }
  return {};
}

// ---------------------------------------------------------------------------

class ImportSheetView;

// One source profile. A toggle while choosing (when there is a choice), a
// status row while working.
class ImportCard : public views::Button {
  METADATA_HEADER(ImportCard, views::Button)

 public:
  ImportCard(ImportSheetView* sheet,
             size_t index,
             ImportSheetCard card,
             bool toggles);

  bool selected() const { return selected_; }
  ImportCardState state() const { return state_; }
  void SetChoosing(bool choosing) {
    choosing_ = choosing;
    SetEnabled(choosing && toggles_);
    UpdateAccessibility();
    SchedulePaint();
  }
  void SetState(ImportCardState state, const std::u16string& detail) {
    if (state != state_) {
      state_since_ = base::TimeTicks::Now();
    }
    state_ = state;
    detail_ = detail;
    UpdateAccessibility();
    SchedulePaint();
  }
  bool animating() const { return state_ == ImportCardState::kWorking; }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0, card_.spaces.empty() ? 88 : 128);
  }
  void PaintButtonContents(gfx::Canvas* canvas) override;
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  void Toggle();
  void UpdateAccessibility() {
    GetViewAccessibility().SetName(card_.title + u", " + DestinationText(card_) +
                                   u", " + Summary(card_));
    if (toggles_ && choosing_) {
      GetViewAccessibility().SetRole(ax::mojom::Role::kCheckBox);
      GetViewAccessibility().SetCheckedState(
          selected_ ? ax::mojom::CheckedState::kTrue
                    : ax::mojom::CheckedState::kFalse);
    } else {
      GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);
    }
    if (!detail_.empty()) {
      GetViewAccessibility().SetDescription(detail_);
    }
  }

  raw_ptr<ImportSheetView> sheet_;
  const ImportSheetCard card_;
  const bool toggles_;
  bool selected_ = true;
  bool choosing_ = true;
  ImportCardState state_ = ImportCardState::kWaiting;
  std::u16string detail_;
  base::TimeTicks state_since_ = base::TimeTicks::Now();
};

BEGIN_METADATA(ImportCard)
END_METADATA

// The footer's buttons: primary (the film's light) or quiet glass.
class SheetButton : public views::Button {
  METADATA_HEADER(SheetButton, views::Button)

 public:
  SheetButton(PressedCallback callback, std::u16string label, bool primary)
      : views::Button(std::move(callback)),
        label_(std::move(label)),
        primary_(primary) {
    GetViewAccessibility().SetName(label_);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(),
                                                  kFooterHeight / 2.f);
    views::FocusRing::Install(this);
    SetFocusBehavior(FocusBehavior::ALWAYS);
  }

  void SetLabel(std::u16string label) {
    label_ = std::move(label);
    GetViewAccessibility().SetName(label_);
    PreferredSizeChanged();
    SchedulePaint();
  }
  void SetPalette(std::array<SkColor, 4> palette) { palette_ = palette; }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(
        gfx::Canvas::GetStringWidth(label_, Font()) + 2 * 22, kFooterHeight);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const gfx::RectF r(GetLocalBounds());
    const bool dark = IsDark(this);
    const bool hot = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    SkColor text = Foreground(this);
    if (primary_) {
      if (GetEnabled()) {
        FillGradientRound(canvas, r, r.height() / 2, palette_[1], palette_[2]);
        if (hot) {
          cc::PaintFlags glow;
          glow.setAntiAlias(true);
          glow.setColor(SkColorSetA(SK_ColorWHITE, 0x22));
          canvas->DrawRoundRect(r, r.height() / 2, glow);
        }
        const SkPath rim = SkPath::RRect(gfx::RectFToSkRect(r), r.height() / 2,
                                         r.height() / 2);
        film::PaintSpectralRim(canvas, rim, dark, 0.9f);
        text = SK_ColorWHITE;
      } else {
        PaintGlassRect(canvas, r, r.height() / 2, Glass::kInset, dark);
        text = Muted(this);
      }
    } else {
      PaintGlassRect(canvas, r, r.height() / 2,
                     hot ? Glass::kLens : Glass::kRaised, dark);
    }
    canvas->DrawStringRectWithFlags(label_, Font(), text,
                                    gfx::ToEnclosingRect(r),
                                    gfx::Canvas::TEXT_ALIGN_CENTER);
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  static gfx::FontList Font() { return UiFont(gfx::Font::Weight::SEMIBOLD); }

  std::u16string label_;
  const bool primary_;
  std::array<SkColor, 4> palette_ = {kPrimaryLight, kPrimaryLight,
                                     kPrimaryDark, kPrimaryDark};
};

BEGIN_METADATA(SheetButton)
END_METADATA

// ---------------------------------------------------------------------------

class ImportSheetView : public views::View, public ImportSheetController {
  METADATA_HEADER(ImportSheetView, views::View)

 public:
  enum class Phase { kChoosing, kWorking, kFinished };

  ImportSheetView(
      BrowserWindowInterface* browser,
      ImportSheetSpec spec,
      base::OnceCallback<void(std::vector<size_t>,
                              base::WeakPtr<ImportSheetController>)> start,
      base::OnceClosure close)
      : browser_(browser),
        spec_(std::move(spec)),
        start_(std::move(start)),
        close_(std::move(close)),
        opened_(base::TimeTicks::Now()) {
    GetViewAccessibility().SetRole(ax::mojom::Role::kDialog);
    GetViewAccessibility().SetName(spec_.title);
    palette_ = PaletteColors(browser_);
    ramosus_icon_ = RamosusAppIcon();
    title_ = spec_.title;
    subtitle_ = spec_.subtitle;

    scroll_ = AddChildView(std::make_unique<views::ScrollView>());
    scroll_->SetBackgroundColor(std::nullopt);
    scroll_->SetHorizontalScrollBarMode(
        views::ScrollView::ScrollBarMode::kDisabled);
    scroll_->SetDrawOverflowIndicator(false);
    list_ = scroll_->SetContents(std::make_unique<views::View>());
    list_->SetLayoutManager(std::make_unique<views::BoxLayout>(
                                views::BoxLayout::Orientation::kVertical,
                                gfx::Insets(), kCardGap))
        ->set_cross_axis_alignment(
            views::BoxLayout::CrossAxisAlignment::kStretch);
    const bool toggles = spec_.cards.size() > 1;
    for (size_t i = 0; i < spec_.cards.size(); ++i) {
      cards_.push_back(list_->AddChildView(
          std::make_unique<ImportCard>(this, i, spec_.cards[i], toggles)));
    }

    cancel_ = AddChildView(std::make_unique<SheetButton>(
        base::BindRepeating(&ImportSheetView::Cancel, base::Unretained(this)),
        u"Cancel", /*primary=*/false));
    secondary_ = AddChildView(std::make_unique<SheetButton>(
        base::BindRepeating(&ImportSheetView::ShowSpaces,
                            base::Unretained(this)),
        u"Show All Spaces", /*primary=*/false));
    secondary_->SetVisible(false);
    primary_ = AddChildView(std::make_unique<SheetButton>(
        base::BindRepeating(&ImportSheetView::Primary, base::Unretained(this)),
        StartLabel(), /*primary=*/true));
    primary_->SetPalette(palette_);

    AddAccelerator(ui::Accelerator(ui::VKEY_ESCAPE, ui::EF_NONE));
    AddAccelerator(ui::Accelerator(ui::VKEY_RETURN, ui::EF_NONE));
    if (!ReduceMotion()) {
      timer_.Start(FROM_HERE, base::Hertz(60), this, &ImportSheetView::Tick);
    }
  }

  ~ImportSheetView() override = default;

  views::View* initial_focus() { return primary_; }

  void SelectionChanged() {
    primary_->SetLabel(StartLabel());
    primary_->SetEnabled(SelectedCount() > 0);
  }

  float Time() const {
    return ReduceMotion() ? 0.f
                          : (base::TimeTicks::Now() - opened_).InSecondsF();
  }
  const std::array<SkColor, 4>& palette() const { return palette_; }

  // ImportSheetController:
  void SetCardState(size_t index,
                    ImportCardState state,
                    const std::u16string& detail) override {
    if (index < cards_.size()) {
      cards_[index]->SetState(state, detail);
      if (state == ImportCardState::kWorking) {
        cards_[index]->ScrollViewToVisible();
      }
    }
  }
  void ShowFinished(const std::u16string& title,
                    const std::u16string& message,
                    bool success,
                    bool show_spaces) override {
    phase_ = Phase::kFinished;
    success_ = success;
    finished_at_ = base::TimeTicks::Now();
    title_ = title;
    subtitle_ = message;
    GetViewAccessibility().SetName(title_);
    primary_->SetLabel(u"Done");
    primary_->SetEnabled(true);
    cancel_->SetVisible(false);
    secondary_->SetVisible(show_spaces);
    // Read out the result (an alert event on a dialog role is not allowed).
    GetViewAccessibility().AnnouncePolitely(title_ + u". " + subtitle_);
    InvalidateLayout();
    SchedulePaint();
    primary_->RequestFocus();
  }
  base::WeakPtr<ImportSheetController> AsWeakPtr() override {
    return weak_factory_.GetWeakPtr();
  }

  // views::View:
  void Layout(PassKey) override {
    const int w = std::min(kPanelWidth, std::max(0, width() - 32));
    const int inner = std::max(0, w - 2 * kPad);
    const int subtitle_lines = SubtitleLines(inner);
    const int header = kPad + kIconSize + kIconsToTitle + kTitleHeight +
                       kTitleToSubtitle + subtitle_lines * kSubtitleLine +
                       kSubtitleToCards;
    const int footer = kCardsToFooter + kFooterHeight + kPad;
    const int max_panel = std::max(0, std::min(kPanelMaxHeight, height() - 32));
    const int list_height = list_->GetHeightForWidth(inner);
    const int list_max = std::max(96, max_panel - header - footer);
    const int shown_list = std::min(list_height, list_max);
    scroll_->ClipHeightTo(0, list_max);
    const int h = header + shown_list + footer;
    // A short rise as the sheet appears.
    const float appear = Appear();
    const int rise = static_cast<int>((1 - appear) * 14);
    panel_ = gfx::Rect((width() - w) / 2,
                       std::max(16, (height() - h) / 2) + rise, w, h);
    header_height_ = header;
    scroll_->SetBounds(panel_.x() + kPad, panel_.y() + header, inner,
                       shown_list);
    const int footer_y = panel_.bottom() - kPad - kFooterHeight;
    int right = panel_.right() - kPad;
    for (SheetButton* button : {primary_.get(), secondary_.get(),
                                cancel_.get()}) {
      if (!button->GetVisible()) {
        continue;
      }
      const int bw = button->GetPreferredSize().width();
      button->SetBounds(right - bw, footer_y, bw, kFooterHeight);
      right -= bw + 10;
    }
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const bool dark = IsDark(this);
    const float appear = Appear();
    canvas->FillRect(GetLocalBounds(),
                     SkColorSetA(SK_ColorBLACK,
                                 static_cast<SkAlpha>((dark ? 0x66 : 0x30) *
                                                      appear)));
    PaintPopover(this, canvas, panel_);
    // A wash of the window's light behind the header.
    {
      gfx::ScopedCanvas scoped(canvas);
      const SkPath clip = SkPath::RRect(gfx::RectToSkRect(panel_),
                                        kRadiusPopover, kRadiusPopover);
      canvas->ClipPath(clip, true);
      const gfx::PointF c(panel_.CenterPoint().x(), panel_.y() + 30);
      const float radius = panel_.width() * 0.62f;
      const float t = Time();
      const SkColor4f colors[] = {
          Color4(SkColorSetA(palette_[1], dark ? 0x40 : 0x30)),
          Color4(SkColorSetA(palette_[2], dark ? 0x22 : 0x18)),
          Color4(SkColorSetA(palette_[3], 0x00))};
      const SkScalar stops[] = {0, 0.45f + 0.04f * std::sin(t * 1.3f), 1};
      cc::PaintFlags wash;
      wash.setAntiAlias(true);
      wash.setShader(cc::PaintShader::MakeRadialGradient(
          SkPoint::Make(c.x(), c.y()), radius, colors, stops, 3,
          SkTileMode::kClamp));
      canvas->DrawRect(gfx::RectF(panel_), wash);
    }
    PaintHeader(canvas, dark);
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (!panel_.Contains(event.location()) && phase_ != Phase::kWorking) {
      Close();
    }
    return true;
  }

  bool AcceleratorPressed(const ui::Accelerator& accelerator) override {
    if (accelerator.key_code() == ui::VKEY_ESCAPE) {
      if (phase_ != Phase::kWorking) {
        Close();
      }
      return true;
    }
    // Return: the primary button, whatever has focus (a card toggles with
    // Space).
    if (primary_->GetEnabled() && phase_ != Phase::kWorking) {
      Primary();
    }
    return true;
  }

 private:
  size_t SelectedCount() const {
    return std::ranges::count_if(
        cards_, [](const ImportCard* card) { return card->selected(); });
  }

  std::u16string StartLabel() const {
    const size_t n = SelectedCount();
    if (cards_.size() <= 1) {
      return spec_.start_label;
    }
    return spec_.start_label + u" " + base::NumberToString16(n) +
           (n == 1 ? u" profile" : u" profiles");
  }

  int SubtitleLines(int width) const {
    std::vector<std::u16string> lines;
    gfx::ElideRectangleText(subtitle_, UiFont(), width, kSubtitleLine * 6,
                            gfx::WRAP_LONG_WORDS, &lines);
    return std::max<int>(1, lines.size());
  }

  float Appear() const {
    if (ReduceMotion()) {
      return 1;
    }
    const float t = std::clamp(
        static_cast<float>((base::TimeTicks::Now() - opened_).InMillisecondsF() /
                           260.0),
        0.f, 1.f);
    return 1 - std::pow(1 - t, 3);
  }

  void PaintHeader(gfx::Canvas* canvas, bool dark) {
    const float cx = panel_.CenterPoint().x();
    const float top = panel_.y() + kPad;
    const float t = Time();
    if (phase_ == Phase::kFinished) {
      // The check: a ring of the light drawn round, then the tick.
      const float since =
          ReduceMotion() ? 10.f
                         : (base::TimeTicks::Now() - finished_at_).InSecondsF();
      const float ring = std::clamp(since / 0.55f, 0.f, 1.f);
      const float tick = std::clamp((since - 0.35f) / 0.35f, 0.f, 1.f);
      const gfx::RectF box(cx - kIconSize / 2.f, top, kIconSize, kIconSize);
      cc::PaintFlags halo;
      halo.setAntiAlias(true);
      halo.setColor(SkColorSetA(success_ ? palette_[2] : SK_ColorRED, 0x22));
      canvas->DrawCircle(box.CenterPoint(), kIconSize / 2.f + 6, halo);
      const SkColor a = success_ ? palette_[1] : SkColorSetRGB(0xE5, 0x48, 0x4D);
      const SkColor b = success_ ? palette_[3] : SkColorSetRGB(0xC9, 0x2A, 0x6B);
      gfx::RectF inset = box;
      inset.Inset(2);
      PaintArc(canvas, inset, -90, 360 * ring, 3.5f, a, b);
      if (success_) {
        PaintCheckMark(canvas, box, Foreground(this), 4, tick);
      } else if (tick > 0) {
        gfx::RectF cross = box;
        cross.Inset(8);
        PaintCross(canvas, cross, Foreground(this));
      }
    } else {
      // Source → Ramosus: the source's icon, a stream of the light, ours.
      const float gap = 64;
      const gfx::RectF from(cx - gap - kIconSize, top, kIconSize, kIconSize);
      const gfx::RectF to(cx + gap, top, kIconSize, kIconSize);
      PaintAppIcon(canvas, from, spec_.source_icon, spec_.source_name,
                   palette_[0], palette_[1], dark);
      PaintAppIcon(canvas, to, ramosus_icon_, u"R", palette_[2], palette_[3],
                   dark);
      const float y = top + kIconSize / 2.f;
      const float x0 = from.right() + 10;
      const float x1 = to.x() - 10;
      const int dots = 7;
      const float speed = phase_ == Phase::kWorking ? 1.1f : 0.45f;
      for (int i = 0; i < dots; ++i) {
        float u = (i + std::fmod(t * speed * dots, 1.0f)) / dots;
        if (ReduceMotion()) {
          u = (i + 0.5f) / dots;
        }
        const float x = x0 + (x1 - x0) * u;
        const float lift = -std::sin(u * 3.14159265f) * 6;
        const float fade = std::sin(u * 3.14159265f);
        const SkColor4f c = film::At(film::PaletteFor(browser_), u * 0.75f);
        cc::PaintFlags dot;
        dot.setAntiAlias(true);
        dot.setColor(SkColorSetA(c.toSkColor(),
                                 static_cast<SkAlpha>(40 + 215 * fade)));
        canvas->DrawCircle(gfx::PointF(x, y + lift), 2.2f + 1.6f * fade, dot);
      }
    }
    // Title and subtitle, centred.
    const int text_x = panel_.x() + kPad;
    const int text_w = panel_.width() - 2 * kPad;
    int y = static_cast<int>(top) + kIconSize + kIconsToTitle;
    canvas->DrawStringRectWithFlags(
        title_, UiFont(gfx::Font::Weight::SEMIBOLD).DeriveWithSizeDelta(9),
        Foreground(this), gfx::Rect(text_x, y, text_w, kTitleHeight),
        gfx::Canvas::TEXT_ALIGN_CENTER);
    y += kTitleHeight + kTitleToSubtitle;
    std::vector<std::u16string> lines;
    gfx::ElideRectangleText(subtitle_, UiFont(), text_w, kSubtitleLine * 6,
                            gfx::WRAP_LONG_WORDS, &lines);
    for (const std::u16string& line : lines) {
      canvas->DrawStringRectWithFlags(
          line, UiFont(), Muted(this), gfx::Rect(text_x, y, text_w, kSubtitleLine),
          gfx::Canvas::TEXT_ALIGN_CENTER);
      y += kSubtitleLine;
    }
  }

  void Tick() {
    // Repaint what moves: the header always (its stream and wash), and the
    // working cards. Settles to a slow pace once nothing works.
    SchedulePaint();
    for (ImportCard* card : cards_) {
      if (card->animating()) {
        card->SchedulePaint();
      }
    }
    if (Appear() < 1) {
      InvalidateLayout();
    }
  }

  void Primary() {
    switch (phase_) {
      case Phase::kChoosing: {
        std::vector<size_t> selected;
        for (size_t i = 0; i < cards_.size(); ++i) {
          if (cards_[i]->selected()) {
            selected.push_back(i);
          } else {
            cards_[i]->SetVisible(false);  // Only what comes over stays.
          }
        }
        if (selected.empty() || !start_) {
          return;
        }
        phase_ = Phase::kWorking;
        title_ = u"Bringing " + spec_.source_name + u" over…";
        subtitle_ = u"Keep this window open. " + spec_.source_name +
                    u" itself is only read, never changed.";
        GetViewAccessibility().SetName(title_);
        for (ImportCard* card : cards_) {
          card->SetChoosing(false);
        }
        primary_->SetEnabled(false);
        primary_->SetLabel(u"Importing…");
        cancel_->SetVisible(false);
        list_->InvalidateLayout();
        InvalidateLayout();
        std::move(start_).Run(std::move(selected), weak_factory_.GetWeakPtr());
        return;
      }
      case Phase::kWorking:
        return;
      case Phase::kFinished:
        Close();
        return;
    }
  }

  void Cancel() { Close(); }

  void ShowSpaces() {
    BrowserWindowInterface* browser = browser_;
    Close();
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<BrowserWindowInterface> browser) {
                         if (browser) {
                           ShowSpaceList(browser.get());
                         }
                       },
                       browser->GetWeakPtr()));
  }

  void Close() {
    timer_.Stop();
    if (close_) {
      std::move(close_).Run();
    }
  }

  raw_ptr<BrowserWindowInterface> browser_;
  ImportSheetSpec spec_;
  base::OnceCallback<void(std::vector<size_t>,
                          base::WeakPtr<ImportSheetController>)>
      start_;
  base::OnceClosure close_;
  const base::TimeTicks opened_;
  base::TimeTicks finished_at_;
  Phase phase_ = Phase::kChoosing;
  bool success_ = true;
  std::u16string title_;
  std::u16string subtitle_;
  std::array<SkColor, 4> palette_;
  gfx::ImageSkia ramosus_icon_;
  gfx::Rect panel_;
  int header_height_ = 0;
  raw_ptr<views::ScrollView> scroll_ = nullptr;
  raw_ptr<views::View> list_ = nullptr;
  std::vector<raw_ptr<ImportCard>> cards_;
  raw_ptr<SheetButton> cancel_ = nullptr;
  raw_ptr<SheetButton> secondary_ = nullptr;
  raw_ptr<SheetButton> primary_ = nullptr;
  base::RepeatingTimer timer_;
  base::WeakPtrFactory<ImportSheetView> weak_factory_{this};
};

BEGIN_METADATA(ImportSheetView)
END_METADATA

ImportCard::ImportCard(ImportSheetView* sheet,
                       size_t index,
                       ImportSheetCard card,
                       bool toggles)
    : views::Button(
          base::BindRepeating(&ImportCard::Toggle, base::Unretained(this))),
      sheet_(sheet),
      card_(std::move(card)),
      toggles_(toggles) {
  views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(),
                                                kCardRadius);
  views::FocusRing::Install(this);
  SetFocusBehavior(toggles_ ? FocusBehavior::ALWAYS : FocusBehavior::NEVER);
  SetEnabled(toggles_);
  UpdateAccessibility();
}

void ImportCard::Toggle() {
  if (!toggles_ || !choosing_) {
    return;
  }
  selected_ = !selected_;
  UpdateAccessibility();
  NotifyAccessibilityEventDeprecated(ax::mojom::Event::kCheckedStateChanged,
                                     true);
  sheet_->SelectionChanged();
  SchedulePaint();
}

void ImportCard::PaintButtonContents(gfx::Canvas* canvas) {
  const bool dark = IsDark(this);
  const gfx::RectF r(GetLocalBounds());
  const auto& palette = sheet_->palette();
  const bool hot = choosing_ && toggles_ &&
                   (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED);
  const bool lit = choosing_ ? selected_
                             : state_ == ImportCardState::kWorking ||
                                   state_ == ImportCardState::kDone;
  const float t = sheet_->Time();

  // The glass, lifted when chosen, with the light running round its rim.
  PaintGlassRect(canvas, r, kCardRadius,
                 lit || hot ? Glass::kLens : Glass::kRaised, dark);
  if (!choosing_ && state_ == ImportCardState::kWaiting) {
    cc::PaintFlags veil;
    veil.setAntiAlias(true);
    veil.setColor(SkColorSetA(dark ? SK_ColorBLACK : SK_ColorWHITE, 0x40));
    canvas->DrawRoundRect(r, kCardRadius, veil);
  }
  if (lit) {
    const SkPath rim = SkPath::RRect(gfx::RectFToSkRect(r), kCardRadius,
                                     kCardRadius);
    film::PaintSpectralRim(canvas, rim, dark,
                           state_ == ImportCardState::kDone ? 1.2f : 0.8f);
  }
  // Working: a band of the light sweeps across the card.
  if (state_ == ImportCardState::kWorking && !ReduceMotion()) {
    gfx::ScopedCanvas scoped(canvas);
    const SkPath clip = SkPath::RRect(gfx::RectFToSkRect(r), kCardRadius,
                                      kCardRadius);
    canvas->ClipPath(clip, true);
    const float phase = std::fmod(t * 0.7f, 1.0f);
    const float x = -r.width() * 0.4f + phase * r.width() * 1.8f;
    const SkPoint points[] = {{x, 0}, {x + r.width() * 0.4f, 0}};
    const SkColor4f colors[] = {Color4(SkColorSetA(palette[1], 0x00)),
                                Color4(SkColorSetA(palette[2], 0x2C)),
                                Color4(SkColorSetA(palette[3], 0x00))};
    cc::PaintFlags band;
    band.setShader(cc::PaintShader::MakeLinearGradient(
        points, colors, nullptr, 3, SkTileMode::kClamp));
    canvas->DrawRect(r, band);
  }

  // The leading mark: a check box while choosing, the status after.
  const gfx::RectF mark(kCardPad, kCardPad, kCheck, kCheck);
  if (choosing_) {
    if (toggles_) {
      if (selected_) {
        FillGradientRound(canvas, mark, kCheck / 2.f, palette[1], palette[2]);
        PaintCheckMark(canvas, mark, SK_ColorWHITE, 2.4f);
      } else {
        cc::PaintFlags ring;
        ring.setAntiAlias(true);
        ring.setStyle(cc::PaintFlags::kStroke_Style);
        ring.setStrokeWidth(1.5f);
        ring.setColor(Foreground(this, 0x55));
        gfx::RectF inset = mark;
        inset.Inset(0.75f);
        canvas->DrawRoundRect(inset, kCheck / 2.f, ring);
      }
    } else {
      FillGradientRound(canvas, mark, kCheck / 2.f, palette[1], palette[2]);
      gfx::ScopedCanvas scoped(canvas);
      canvas->Translate(gfx::Vector2d(kCardPad + 4, kCardPad + 4));
      gfx::PaintVectorIcon(canvas, LucideIcon("download"), kCheck - 8,
                           SK_ColorWHITE);
    }
  } else {
    switch (state_) {
      case ImportCardState::kWaiting: {
        cc::PaintFlags ring;
        ring.setAntiAlias(true);
        ring.setStyle(cc::PaintFlags::kStroke_Style);
        ring.setStrokeWidth(1.5f);
        ring.setColor(Foreground(this, 0x40));
        gfx::RectF inset = mark;
        inset.Inset(0.75f);
        canvas->DrawRoundRect(inset, kCheck / 2.f, ring);
        break;
      }
      case ImportCardState::kWorking: {
        gfx::RectF inset = mark;
        inset.Inset(1.5f);
        const float spin = ReduceMotion() ? 0 : std::fmod(t * 360.f, 360.f);
        PaintArc(canvas, inset, spin, 260, 2.5f, palette[1], palette[3]);
        break;
      }
      case ImportCardState::kDone: {
        const float since = ReduceMotion()
                                ? 1.f
                                : (base::TimeTicks::Now() - state_since_)
                                          .InSecondsF() /
                                      0.35f;
        FillGradientRound(canvas, mark, kCheck / 2.f, palette[1], palette[3]);
        PaintCheckMark(canvas, mark, SK_ColorWHITE, 2.4f, since);
        if (since < 1) {
          SchedulePaint();
        }
        break;
      }
      case ImportCardState::kFailed:
        FillGradientRound(canvas, mark, kCheck / 2.f,
                          SkColorSetRGB(0xE5, 0x48, 0x4D),
                          SkColorSetRGB(0xC9, 0x2A, 0x6B));
        PaintCross(canvas, mark, SK_ColorWHITE);
        break;
    }
  }

  // Title, then where it goes as a pill.
  const int text_x = kCardPad + kCheck + 14;
  const int right = width() - kCardPad;
  const gfx::FontList title_font =
      UiFont(gfx::Font::Weight::SEMIBOLD).DeriveWithSizeDelta(2);
  const gfx::FontList pill_font = UiCaptionFont(gfx::Font::Weight::SEMIBOLD);
  const std::u16string destination = DestinationText(card_);
  const std::u16string arrow = u"→  " + destination;
  const int pill_w =
      std::min(gfx::Canvas::GetStringWidth(arrow, pill_font) + 20,
               std::max(0, (right - text_x) / 2));
  const int title_w = std::max(
      0, std::min(gfx::Canvas::GetStringWidth(card_.title, title_font),
                  right - text_x - pill_w - 10));
  canvas->DrawStringRect(
      gfx::ElideText(card_.title, title_font, title_w, gfx::ELIDE_TAIL),
      title_font, Foreground(this),
      gfx::Rect(text_x, kCardPad - 1, title_w, kCheck + 2));
  {
    const gfx::RectF pill(text_x + title_w + 10, kCardPad + 1, pill_w, 22);
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    const bool is_new =
        card_.destination == ImportSheetCard::Destination::kNew;
    fill.setColor(is_new ? SkColorSetA(palette[2], dark ? 0x55 : 0x33)
                         : Foreground(this, dark ? 0x1A : 0x10));
    canvas->DrawRoundRect(pill, 11, fill);
    canvas->DrawStringRectWithFlags(
        gfx::ElideText(arrow, pill_font, pill_w - 16, gfx::ELIDE_TAIL),
        pill_font, Foreground(this, 0xD8), gfx::ToEnclosingRect(pill),
        gfx::Canvas::TEXT_ALIGN_CENTER);
  }

  // What it holds, or how it is going.
  const std::u16string meta =
      !choosing_ && !detail_.empty() ? detail_ : Summary(card_);
  canvas->DrawStringRect(
      gfx::ElideText(meta, UiFont(), right - text_x, gfx::ELIDE_TAIL), UiFont(),
      Muted(this), gfx::Rect(text_x, kCardPad + kCheck + 6, right - text_x, 18));

  // Its Spaces as tinted chips, as many as fit, then "+N".
  if (card_.spaces.empty()) {
    return;
  }
  const int chip_y = height() - kCardPad - kChipHeight;
  int x = text_x;
  const gfx::FontList chip_font = UiFont(gfx::Font::Weight::MEDIUM);
  for (size_t i = 0; i < card_.spaces.size(); ++i) {
    const ImportSheetSpace& space = card_.spaces[i];
    const int name_w =
        std::min(gfx::Canvas::GetStringWidth(space.name, chip_font), 120);
    const int chip_w = 4 + kChipDot + 6 + name_w + 12;
    const size_t left_after = card_.spaces.size() - i - 1;
    const int more_w = left_after ? 44 : 0;
    if (x + chip_w + more_w > right && i > 0) {
      const std::u16string more =
          u"+" + base::NumberToString16(card_.spaces.size() - i);
      const gfx::RectF pill(x, chip_y, 40, kChipHeight);
      PaintGlassRect(canvas, pill, kChipHeight / 2.f, Glass::kInset, dark);
      canvas->DrawStringRectWithFlags(more, UiCaptionFont(
                                                gfx::Font::Weight::SEMIBOLD),
                                      Muted(this), gfx::ToEnclosingRect(pill),
                                      gfx::Canvas::TEXT_ALIGN_CENTER);
      break;
    }
    const gfx::RectF chip(x, chip_y, chip_w, kChipHeight);
    PaintGlassRect(canvas, chip, kChipHeight / 2.f, Glass::kInset, dark);
    const auto [a, b] = SpaceTint(space);
    const gfx::RectF dot(x + 4, chip_y + (kChipHeight - kChipDot) / 2.f,
                         kChipDot, kChipDot);
    FillGradientRound(canvas, dot, kChipDot / 2.f, a, b);
    if (IsLucideIcon(space.icon)) {
      gfx::ScopedCanvas scoped(canvas);
      canvas->Translate(gfx::Vector2d(dot.x() + 4, dot.y() + 4));
      gfx::PaintVectorIcon(canvas, LucideIcon(space.icon), kChipDot - 8,
                           SK_ColorWHITE);
    } else if (!space.icon.empty() && !base::IsStringASCII(space.icon)) {
      canvas->DrawStringRectWithFlags(base::UTF8ToUTF16(space.icon),
                                      UiCaptionFont(), SK_ColorWHITE,
                                      gfx::ToEnclosingRect(dot),
                                      gfx::Canvas::TEXT_ALIGN_CENTER);
    } else {
      canvas->DrawStringRectWithFlags(
          space.name.substr(0, 1), UiCaptionFont(gfx::Font::Weight::BOLD),
          SK_ColorWHITE, gfx::ToEnclosingRect(dot),
          gfx::Canvas::TEXT_ALIGN_CENTER);
    }
    canvas->DrawStringRect(
        gfx::ElideText(space.name, chip_font, name_w, gfx::ELIDE_TAIL),
        chip_font, Foreground(this, 0xE6),
        gfx::Rect(dot.right() + 6, chip_y, name_w, kChipHeight));
    x += chip_w + 6;
  }
}

// One sheet per window, over its page card.
class ImportSheetHost {
 public:
  ImportSheetHost(
      BrowserView* browser_view,
      ImportSheetSpec spec,
      base::OnceCallback<void(std::vector<size_t>,
                              base::WeakPtr<ImportSheetController>)> start)
      : browser_view_(browser_view) {
    auto sheet = std::make_unique<ImportSheetView>(
        browser_view->browser(), std::move(spec), std::move(start),
        base::BindOnce(&ImportSheetHost::PostClose,
                       weak_factory_.GetWeakPtr()));
    overlay_ = std::make_unique<Overlay>(browser_view, std::move(sheet),
                                         "RamosusImportSheet",
                                         Overlay::Layer::kPageSheet);
  }

  void Show() {
    views::View* card = browser_view_->contents_container();
    if (!card) {
      return;
    }
    overlay_->Show(views::View::ConvertRectToTarget(card, browser_view_,
                                                    card->GetLocalBounds()));
    if (auto* sheet = static_cast<ImportSheetView*>(overlay_->contents())) {
      sheet->SelectionChanged();
      sheet->initial_focus()->RequestFocus();
    }
  }

 private:
  void PostClose() {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&ImportSheetHost::Close, weak_factory_.GetWeakPtr()));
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
  base::WeakPtrFactory<ImportSheetHost> weak_factory_{this};
};

}  // namespace
}  // namespace mori

DEFINE_UI_CLASS_PROPERTY_TYPE(mori::ImportSheetHost*)

namespace mori {
namespace {
DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(ImportSheetHost, kImportSheetHostKey)
}  // namespace

void ShowImportSheet(
    BrowserWindowInterface* browser,
    ImportSheetSpec spec,
    base::OnceCallback<void(std::vector<size_t>,
                            base::WeakPtr<ImportSheetController>)> start) {
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  if (!browser_view || !browser_view->GetWidget()) {
    return;
  }
  ImportSheetHost* host = browser_view->SetProperty(
      kImportSheetHostKey,
      std::make_unique<ImportSheetHost>(browser_view, std::move(spec),
                                        std::move(start)));
  host->Show();
}

}  // namespace mori

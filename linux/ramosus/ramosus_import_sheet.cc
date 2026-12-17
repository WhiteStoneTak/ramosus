// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The import sheet (ramosus_import_sheet.h), in the same language as
// Settings and the Create Space sheet: a popover panel, a small left-aligned
// title, a muted caption over one grouped list, hairlines between its rows,
// monochrome check boxes and buttons. Colour comes only from what is being
// imported (each Space's own light) and from the small stream of light that
// runs from the source's icon to Ramosus's while it works. (Owner: the first
// version, with gradient buttons and glowing cards, looked "AI-made" and did
// not belong to the rest of the app; the stream stayed.)
//
// Motion follows Reduce Motion: with it on nothing moves.
//
// Spacing (docs/ramosus/SPACING.md): panel edge 20; icons 28; icons to title
// 12; title to subtitle 4; subtitle to the caption 16; caption to the list 8;
// list to the footer 20; rows padded 12, hairlines inset to the text.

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

constexpr int kPanelWidth = 520;
constexpr int kPanelMaxHeight = 640;
constexpr int kPad = 20;
constexpr int kIconSize = 28;
constexpr int kIconsToTitle = 12;
constexpr int kTitleHeight = 20;
constexpr int kTitleToSubtitle = 4;
constexpr int kSubtitleLine = 17;
constexpr int kSubtitleToCaption = 16;
constexpr int kCaptionHeight = 14;
constexpr int kCaptionToList = 8;
constexpr int kListToFooter = 20;
constexpr int kFooterHeight = 32;
constexpr int kGroupRadius = 10;
constexpr int kRowPad = 12;
constexpr int kCheck = 16;
constexpr int kTextX = kRowPad + kCheck + 12;  // 40
constexpr int kSpaceIcon = 14;

bool ReduceMotion() {
  return gfx::Animation::PrefersReducedMotion();
}

SkColor Rgb(uint32_t rgb) {
  return SkColorSetRGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}

SkColor4f Color4(SkColor c) {
  return SkColor4f::FromColor(c);
}

// The system's red, for a profile that could not be imported.
SkColor Danger(bool dark) {
  return dark ? SkColorSetRGB(0xFF, 0x45, 0x3A) : SkColorSetRGB(0xFF, 0x3B, 0x30);
}

// A Space's colours: its own, else a quiet tint from its name (stable).
std::pair<SkColor, SkColor> SpaceTint(const ImportSheetSpace& space) {
  if (space.colors.size() >= 2) {
    return {Rgb(space.colors[0]), Rgb(space.colors[1])};
  }
  if (space.colors.size() == 1) {
    return {Rgb(space.colors[0]), Rgb(space.colors[0])};
  }
  const uint32_t h = base::PersistentHash(base::UTF16ToUTF8(space.name));
  const SkScalar a[3] = {static_cast<SkScalar>(h % 360), 0.40f, 0.72f};
  const SkScalar b[3] = {static_cast<SkScalar>((h % 360 + 30) % 360), 0.45f,
                         0.62f};
  return {SkHSVToColor(0xFF, a), SkHSVToColor(0xFF, b)};
}

// The group behind the rows, as Settings draws its sections.
void PaintGroup(gfx::Canvas* canvas, const gfx::RectF& rect, bool dark) {
  cc::PaintFlags fill;
  fill.setAntiAlias(true);
  fill.setColor(dark ? SkColorSetA(SK_ColorWHITE, 0x0A)
                     : SkColorSetA(SK_ColorBLACK, 0x05));
  canvas->DrawRoundRect(rect, kGroupRadius, fill);
  cc::PaintFlags edge;
  edge.setAntiAlias(true);
  edge.setStyle(cc::PaintFlags::kStroke_Style);
  edge.setStrokeWidth(1);
  edge.setColor(dark ? SkColorSetA(SK_ColorWHITE, 0x12)
                     : SkColorSetA(SK_ColorBLACK, 0x0F));
  gfx::RectF inset = rect;
  inset.Inset(0.5f);
  canvas->DrawRoundRect(inset, kGroupRadius - 0.5f, edge);
}

// An app's icon, or a plain tile with its first letter when there is none.
void PaintAppIcon(gfx::Canvas* canvas,
                  const gfx::RectF& box,
                  const gfx::ImageSkia& icon,
                  const std::u16string& fallback,
                  SkColor tile,
                  SkColor text) {
  if (!icon.isNull()) {
    canvas->DrawImageInt(icon, 0, 0, icon.width(), icon.height(),
                         base::ClampRound(box.x()), base::ClampRound(box.y()),
                         base::ClampRound(box.width()),
                         base::ClampRound(box.height()), true);
    return;
  }
  cc::PaintFlags fill;
  fill.setAntiAlias(true);
  fill.setColor(tile);
  canvas->DrawRoundRect(box, box.width() * 0.2237f, fill);
  canvas->DrawStringRectWithFlags(
      fallback.substr(0, 1), UiFont(gfx::Font::Weight::BOLD), text,
      gfx::ToEnclosingRect(box),
      gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
}

void PaintCheckMark(gfx::Canvas* canvas,
                    const gfx::RectF& box,
                    SkColor color,
                    float width,
                    float progress = 1) {
  // A tick drawn left to right; `progress` 0..1 draws part of it.
  const SkPoint p0 = {box.x() + box.width() * 0.26f,
                      box.y() + box.height() * 0.52f};
  const SkPoint p1 = {box.x() + box.width() * 0.43f,
                      box.y() + box.height() * 0.68f};
  const SkPoint p2 = {box.x() + box.width() * 0.75f,
                      box.y() + box.height() * 0.34f};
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
  const float i = box.width() * 0.3f;
  path.moveTo(box.x() + i, box.y() + i);
  path.lineTo(box.right() - i, box.bottom() - i);
  path.moveTo(box.right() - i, box.y() + i);
  path.lineTo(box.x() + i, box.bottom() - i);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(1.75f);
  flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
  flags.setColor(color);
  canvas->DrawPath(path.detach(), flags);
}

void PaintArc(gfx::Canvas* canvas,
              const gfx::RectF& box,
              float start_degrees,
              float sweep_degrees,
              float width,
              SkColor color) {
  SkPathBuilder path;
  path.addArc(gfx::RectFToSkRect(box), start_degrees, sweep_degrees);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(width);
  flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
  flags.setColor(color);
  canvas->DrawPath(path.detach(), flags);
}

std::u16string Count(size_t n, const char16_t* one, const char16_t* many) {
  return base::NumberToString16(n) + u" " + (n == 1 ? one : many);
}

std::u16string Summary(const ImportSheetCard& card) {
  std::u16string out =
      card.spaces.empty() && card.bookmarks
          ? Count(card.bookmarks, u"bookmark", u"bookmarks")
          : Count(card.spaces.size(), u"Space", u"Spaces") + u" · " +
                Count(card.tabs, u"tab", u"tabs");
  if (card.folders) {
    out += u" · " + Count(card.folders, u"folder", u"folders");
  }
  if (card.favorites) {
    out += u" · " + Count(card.favorites, u"favorite", u"favorites");
  }
  return out;
}

std::u16string DestinationText(const ImportSheetCard& card) {
  switch (card.destination) {
    case ImportSheetCard::Destination::kCurrent:
      return u"This profile";
    case ImportSheetCard::Destination::kExisting:
      return card.destination_name;
    case ImportSheetCard::Destination::kNew:
      return u"New profile";
  }
  return {};
}

// ---------------------------------------------------------------------------

class ImportSheetView;

// One source profile: a row of the group. A check box while choosing (when
// there is a choice), its status after.
class ImportCard : public views::Button {
  METADATA_HEADER(ImportCard, views::Button)

 public:
  ImportCard(ImportSheetView* sheet,
             size_t index,
             ImportSheetCard card,
             bool toggles);

  bool selected() const { return selected_; }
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
  bool animating() const {
    return state_ == ImportCardState::kWorking ||
           (state_ == ImportCardState::kDone &&
            base::TimeTicks::Now() - state_since_ < base::Milliseconds(400));
  }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0, card_.spaces.empty() ? 56 : 80);
  }
  void PaintButtonContents(gfx::Canvas* canvas) override;
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  void Toggle();
  void UpdateAccessibility() {
    // The Space chips are drawn, not views: their names go in the card's.
    std::u16string name = card_.title + u", " + DestinationText(card_) +
                          u", " + Summary(card_);
    for (size_t i = 0; i < card_.spaces.size(); ++i) {
      name += (i == 0 ? u": " : u", ") + card_.spaces[i].name;
    }
    GetViewAccessibility().SetName(name);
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

// The footer's buttons, as the Create Space sheet's: the default one filled
// with the text colour, the other a quiet fill.
class SheetButton : public views::Button {
  METADATA_HEADER(SheetButton, views::Button)

 public:
  SheetButton(PressedCallback callback, std::u16string label, bool primary)
      : views::Button(std::move(callback)),
        label_(std::move(label)),
        primary_(primary) {
    GetViewAccessibility().SetName(label_);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(), 8);
    views::FocusRing::Install(this);
    SetFocusBehavior(FocusBehavior::ALWAYS);
  }

  void SetLabel(std::u16string label) {
    label_ = std::move(label);
    GetViewAccessibility().SetName(label_);
    PreferredSizeChanged();
    SchedulePaint();
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(
        std::max(76, gfx::Canvas::GetStringWidth(label_, Font()) + 32),
        kFooterHeight);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool lit = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    const bool dark = IsDark(this);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    SkColor text = Foreground(this);
    if (primary_ && GetEnabled()) {
      flags.setColor(Foreground(this, lit ? 0xE6 : 0xF5));
      text = dark ? SK_ColorBLACK : SK_ColorWHITE;
    } else if (primary_) {
      flags.setColor(Foreground(this, 0x1F));
      text = Muted(this);
    } else {
      flags.setColor(Foreground(this, lit ? 0x1F : 0x12));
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
    // The explanation under the title is painted; VoiceOver reads it here.
    if (!spec_.subtitle.empty()) {
      GetViewAccessibility().SetDescription(spec_.subtitle);
    }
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
                                views::BoxLayout::Orientation::kVertical))
        ->set_cross_axis_alignment(
            views::BoxLayout::CrossAxisAlignment::kStretch);
    const bool toggles = spec_.cards.size() > 1;
    for (size_t i = 0; i < spec_.cards.size(); ++i) {
      cards_.push_back(list_->AddChildView(
          std::make_unique<ImportCard>(this, i, spec_.cards[i], toggles)));
    }

    cancel_ = AddChildView(std::make_unique<SheetButton>(
        base::BindRepeating(&ImportSheetView::Close, base::Unretained(this)),
        u"Cancel", /*primary=*/false));
    secondary_ = AddChildView(std::make_unique<SheetButton>(
        base::BindRepeating(&ImportSheetView::ShowSpaces,
                            base::Unretained(this)),
        u"Show All Spaces", /*primary=*/false));
    secondary_->SetVisible(false);
    primary_ = AddChildView(std::make_unique<SheetButton>(
        base::BindRepeating(&ImportSheetView::Primary, base::Unretained(this)),
        StartLabel(), /*primary=*/true));

    AddAccelerator(ui::Accelerator(ui::VKEY_ESCAPE, ui::EF_NONE));
    AddAccelerator(ui::Accelerator(ui::VKEY_RETURN, ui::EF_NONE));
    if (!ReduceMotion()) {
      timer_.Start(FROM_HERE, base::Hertz(60), this, &ImportSheetView::Tick);
    }
  }

  ~ImportSheetView() override = default;

  views::View* initial_focus() { return primary_; }
  Phase phase() const { return phase_; }

  void SelectionChanged() {
    primary_->SetLabel(StartLabel());
    primary_->SetEnabled(SelectedCount() > 0);
    for (ImportCard* card : cards_) {
      card->SchedulePaint();  // Hairlines follow the visible rows.
    }
  }

  float Time() const {
    return ReduceMotion() ? 0.f
                          : (base::TimeTicks::Now() - opened_).InSecondsF();
  }

  // Whether `card` is the first row the list shows (no hairline above it).
  bool FirstVisible(const ImportCard* card) const {
    for (const ImportCard* other : cards_) {
      if (other->GetVisible()) {
        return other == card;
      }
    }
    return false;
  }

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
    GetViewAccessibility().SetDescription(subtitle_);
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
    const int header = kPad + kIconSize + kIconsToTitle + kTitleHeight +
                       kTitleToSubtitle + SubtitleLines(inner) * kSubtitleLine +
                       kSubtitleToCaption + kCaptionHeight + kCaptionToList;
    const int footer = kListToFooter + kFooterHeight + kPad;
    const int max_panel = std::max(0, std::min(kPanelMaxHeight, height() - 32));
    const int list_height = list_->GetHeightForWidth(inner);
    const int list_max = std::max(80, max_panel - header - footer);
    const int shown_list = std::min(list_height, list_max);
    scroll_->ClipHeightTo(0, list_max);
    const int h = header + shown_list + footer;
    const int rise = static_cast<int>((1 - Appear()) * 8);
    panel_ = gfx::Rect((width() - w) / 2,
                       std::max(16, (height() - h) / 2) + rise, w, h);
    scroll_->SetBounds(panel_.x() + kPad, panel_.y() + header, inner,
                       shown_list);
    const int footer_y = panel_.bottom() - kPad - kFooterHeight;
    int right = panel_.right() - kPad;
    for (SheetButton* button :
         {primary_.get(), secondary_.get(), cancel_.get()}) {
      if (!button->GetVisible()) {
        continue;
      }
      const int bw = button->GetPreferredSize().width();
      button->SetBounds(right - bw, footer_y, bw, kFooterHeight);
      right -= bw + 8;
    }
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const bool dark = IsDark(this);
    canvas->FillRect(
        GetLocalBounds(),
        SkColorSetA(SK_ColorBLACK,
                    static_cast<SkAlpha>((dark ? 0x55 : 0x26) * Appear())));
    PaintPopover(this, canvas, panel_);
    PaintHeader(canvas, dark);
    // The group behind the rows.
    PaintGroup(canvas, gfx::RectF(scroll_->bounds()), dark);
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
    gfx::ElideRectangleText(subtitle_, UiCaptionFont().DeriveWithSizeDelta(1),
                            width, kSubtitleLine * 6, gfx::WRAP_LONG_WORDS,
                            &lines);
    return std::max<int>(1, lines.size());
  }

  float Appear() const {
    if (ReduceMotion()) {
      return 1;
    }
    const float t = std::clamp(
        static_cast<float>(
            (base::TimeTicks::Now() - opened_).InMillisecondsF() / 200.0),
        0.f, 1.f);
    return 1 - std::pow(1 - t, 3);
  }

  void PaintHeader(gfx::Canvas* canvas, bool dark) {
    const float left = panel_.x() + kPad;
    const float top = panel_.y() + kPad;
    const float t = Time();
    if (phase_ == Phase::kFinished) {
      // A check drawn in a ring of the text colour (red cross on failure).
      const float since =
          ReduceMotion() ? 10.f
                         : (base::TimeTicks::Now() - finished_at_).InSecondsF();
      const float ring = std::clamp(since / 0.45f, 0.f, 1.f);
      const float mark = std::clamp((since - 0.25f) / 0.3f, 0.f, 1.f);
      const gfx::RectF box(left, top, kIconSize, kIconSize);
      const SkColor color = success_ ? Foreground(this) : Danger(dark);
      gfx::RectF inset = box;
      inset.Inset(1.5f);
      PaintArc(canvas, inset, -90, 360 * ring, 1.75f, color);
      if (success_) {
        PaintCheckMark(canvas, box, color, 2, mark);
      } else if (mark > 0) {
        gfx::RectF cross = box;
        cross.Inset(4);
        PaintCross(canvas, cross, color);
      }
    } else {
      // The source's icon, the stream of light, Ramosus's icon.
      const gfx::RectF from(left, top, kIconSize, kIconSize);
      const float stream = 56;
      const gfx::RectF to(from.right() + stream, top, kIconSize, kIconSize);
      PaintAppIcon(canvas, from, spec_.source_icon, spec_.source_name,
                   Foreground(this, 0x1F), Foreground(this));
      PaintAppIcon(canvas, to, ramosus_icon_, u"R", Foreground(this, 0x1F),
                   Foreground(this));
      const float y = top + kIconSize / 2.f;
      const float x0 = from.right() + 6;
      const float x1 = to.x() - 6;
      const int dots = 5;
      const float speed = phase_ == Phase::kWorking ? 1.2f : 0.5f;
      const film::Palette palette = film::PaletteFor(browser_);
      for (int i = 0; i < dots; ++i) {
        float u = (i + std::fmod(t * speed * dots, 1.0f)) / dots;
        if (ReduceMotion()) {
          u = (i + 0.5f) / dots;
        }
        const float fade = std::sin(u * 3.14159265f);
        const SkColor4f c = film::At(palette, u * 0.75f);
        cc::PaintFlags dot;
        dot.setAntiAlias(true);
        dot.setColor(SkColorSetA(c.toSkColor(),
                                 static_cast<SkAlpha>(30 + 225 * fade)));
        canvas->DrawCircle(gfx::PointF(x0 + (x1 - x0) * u, y),
                           1.4f + 1.2f * fade, dot);
      }
    }
    // Title and subtitle, left-aligned as Settings' titles.
    const int text_x = panel_.x() + kPad;
    const int text_w = panel_.width() - 2 * kPad;
    int y = static_cast<int>(top) + kIconSize + kIconsToTitle;
    canvas->DrawStringRect(
        title_, UiFont(gfx::Font::Weight::SEMIBOLD).DeriveWithSizeDelta(2),
        Foreground(this), gfx::Rect(text_x, y, text_w, kTitleHeight));
    y += kTitleHeight + kTitleToSubtitle;
    const gfx::FontList small = UiCaptionFont().DeriveWithSizeDelta(1);
    std::vector<std::u16string> lines;
    gfx::ElideRectangleText(subtitle_, small, text_w, kSubtitleLine * 6,
                            gfx::WRAP_LONG_WORDS, &lines);
    for (const std::u16string& line : lines) {
      canvas->DrawStringRect(line, small, Muted(this),
                             gfx::Rect(text_x, y, text_w, kSubtitleLine));
      y += kSubtitleLine;
    }
    // The list's caption, as Settings' section captions.
    y += kSubtitleToCaption;
    const std::u16string caption =
        cards_.size() > 1 ? spec_.source_name + u" profiles"
                          : u"From " + spec_.source_name;
    canvas->DrawStringRect(caption, UiCaptionFont(gfx::Font::Weight::SEMIBOLD),
                           Muted(this),
                           gfx::Rect(text_x, y, text_w, kCaptionHeight));
  }

  void Tick() {
    // What moves: the stream (while choosing or working), a working row's
    // spinner, the finishing check. Stops once everything is still.
    const bool header_moves =
        phase_ != Phase::kFinished ||
        base::TimeTicks::Now() - finished_at_ < base::Milliseconds(700);
    if (header_moves || Appear() < 1) {
      SchedulePaint();
    }
    bool rows = false;
    for (ImportCard* card : cards_) {
      if (card->animating()) {
        card->SchedulePaint();
        rows = true;
      }
    }
    if (Appear() < 1) {
      InvalidateLayout();
    }
    if (!header_moves && !rows && Appear() >= 1) {
      timer_.Stop();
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
        title_ = u"Importing from " + spec_.source_name + u"…";
        subtitle_ = u"Keep this window open. " + spec_.source_name +
                    u" is only read, never changed.";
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

  void ShowSpaces() {
    base::WeakPtr<BrowserWindowInterface> browser = browser_->GetWeakPtr();
    Close();
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<BrowserWindowInterface> browser) {
                         if (browser) {
                           ShowSpaceList(browser.get());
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
  gfx::ImageSkia ramosus_icon_;
  gfx::Rect panel_;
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
                                                kGroupRadius);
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
  const float t = sheet_->Time();
  const bool hot = choosing_ && toggles_ &&
                   (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED);
  const bool dim = (choosing_ && toggles_ && !selected_) ||
                   (!choosing_ && state_ == ImportCardState::kWaiting);

  // Hover, as a Settings row; a hairline above every row but the first.
  if (hot) {
    cc::PaintFlags fill;
    fill.setColor(Foreground(this, dark ? 0x0A : 0x06));
    canvas->DrawRect(gfx::RectF(GetLocalBounds()), fill);
  }
  if (!sheet_->FirstVisible(this)) {
    cc::PaintFlags line;
    line.setColor(Foreground(this, dark ? 0x14 : 0x10));
    canvas->DrawRect(gfx::RectF(kTextX, 0, width() - kTextX, 1), line);
  }

  // The leading mark.
  const gfx::RectF mark(kRowPad, kRowPad + 1, kCheck, kCheck);
  if (choosing_) {
    if (toggles_) {
      cc::PaintFlags box;
      box.setAntiAlias(true);
      if (selected_) {
        box.setColor(Foreground(this, 0xF0));
        canvas->DrawRoundRect(mark, 4, box);
        PaintCheckMark(canvas, mark, dark ? SK_ColorBLACK : SK_ColorWHITE,
                       1.75f);
      } else {
        box.setStyle(cc::PaintFlags::kStroke_Style);
        box.setStrokeWidth(1);
        box.setColor(Foreground(this, 0x60));
        gfx::RectF inset = mark;
        inset.Inset(0.5f);
        canvas->DrawRoundRect(inset, 3.5f, box);
      }
    } else {
      gfx::ScopedCanvas scoped(canvas);
      canvas->Translate(gfx::Vector2d(kRowPad, kRowPad + 1));
      gfx::PaintVectorIcon(canvas, LucideIcon("download"), kCheck,
                           Foreground(this, 0xB0));
    }
  } else {
    switch (state_) {
      case ImportCardState::kWaiting: {
        cc::PaintFlags ring;
        ring.setAntiAlias(true);
        ring.setStyle(cc::PaintFlags::kStroke_Style);
        ring.setStrokeWidth(1);
        ring.setColor(Foreground(this, 0x40));
        canvas->DrawCircle(mark.CenterPoint(), kCheck / 2.f - 1, ring);
        break;
      }
      case ImportCardState::kWorking: {
        gfx::RectF inset = mark;
        inset.Inset(1.5f);
        const float spin = ReduceMotion() ? 0 : std::fmod(t * 300.f, 360.f);
        PaintArc(canvas, inset, spin, 270, 1.75f, Foreground(this, 0xC8));
        break;
      }
      case ImportCardState::kDone: {
        const float drawn =
            ReduceMotion()
                ? 1.f
                : static_cast<float>(
                      (base::TimeTicks::Now() - state_since_).InSecondsF() /
                      0.3);
        PaintCheckMark(canvas, mark, Foreground(this), 2, drawn);
        break;
      }
      case ImportCardState::kFailed:
        PaintCross(canvas, mark, Danger(dark));
        break;
    }
  }

  // Name, and where it goes on the right (as a Settings value).
  const int right = width() - kRowPad;
  const SkColor text = Foreground(this, dim ? 0x80 : 0xFF);
  const gfx::FontList name_font = UiFont(gfx::Font::Weight::MEDIUM);
  const gfx::FontList value_font = UiFont();
  const std::u16string destination = DestinationText(card_);
  const int value_w = std::min(gfx::Canvas::GetStringWidth(destination, value_font),
                               (right - kTextX) / 2);
  canvas->DrawStringRectWithFlags(
      gfx::ElideText(destination, value_font, value_w, gfx::ELIDE_TAIL),
      value_font, Muted(this),
      gfx::Rect(right - value_w, kRowPad, value_w, 18),
      gfx::Canvas::TEXT_ALIGN_RIGHT);
  const int name_w = std::max(0, right - value_w - 12 - kTextX);
  canvas->DrawStringRect(
      gfx::ElideText(card_.title, name_font, name_w, gfx::ELIDE_TAIL),
      name_font, text, gfx::Rect(kTextX, kRowPad, name_w, 18));

  // What it holds, or how it is going.
  const std::u16string meta =
      !choosing_ && !detail_.empty() ? detail_ : Summary(card_);
  const gfx::FontList small = UiCaptionFont().DeriveWithSizeDelta(1);
  canvas->DrawStringRect(
      gfx::ElideText(meta, small, right - kTextX, gfx::ELIDE_TAIL), small,
      state_ == ImportCardState::kFailed && !choosing_ ? Danger(dark)
                                                       : Muted(this),
      gfx::Rect(kTextX, kRowPad + 20, right - kTextX, 16));

  // Its Spaces: each with its icon on its own light, as many as fit.
  if (card_.spaces.empty()) {
    return;
  }
  const int y = height() - kRowPad - 16;
  int x = kTextX;
  for (size_t i = 0; i < card_.spaces.size(); ++i) {
    const ImportSheetSpace& space = card_.spaces[i];
    const int name_w2 =
        std::min(gfx::Canvas::GetStringWidth(space.name, small), 110);
    const int item_w = kSpaceIcon + 5 + name_w2;
    const bool last = i + 1 == card_.spaces.size();
    if (x + item_w + (last ? 0 : 34) > right && i > 0) {
      canvas->DrawStringRect(
          u"+" + base::NumberToString16(card_.spaces.size() - i), small,
          Muted(this), gfx::Rect(x, y, 40, 16));
      break;
    }
    const gfx::RectF tile(x, y + 1, kSpaceIcon, kSpaceIcon);
    const auto [a, b] = SpaceTint(space);
    {
      const SkPoint points[] = {{tile.x(), tile.y()},
                                {tile.right(), tile.bottom()}};
      const SkColor4f colors[] = {Color4(a), Color4(b)};
      cc::PaintFlags fill;
      fill.setAntiAlias(true);
      fill.setShader(cc::PaintShader::MakeLinearGradient(
          points, colors, nullptr, 2, SkTileMode::kClamp));
      if (dim) {
        fill.setAlphaf(0.5f);
      }
      canvas->DrawRoundRect(tile, 4, fill);
    }
    if (IsLucideIcon(space.icon)) {
      gfx::ScopedCanvas scoped(canvas);
      canvas->Translate(gfx::Vector2d(x + 2, y + 3));
      gfx::PaintVectorIcon(canvas, LucideIcon(space.icon), kSpaceIcon - 4,
                           SK_ColorWHITE);
    } else if (!space.icon.empty() && !base::IsStringASCII(space.icon)) {
      canvas->DrawStringRectWithFlags(
          base::UTF8ToUTF16(space.icon), UiCaptionFont().DeriveWithSizeDelta(-2),
          SK_ColorWHITE, gfx::ToEnclosingRect(tile),
          gfx::Canvas::TEXT_ALIGN_CENTER);
    }
    canvas->DrawStringRect(
        gfx::ElideText(space.name, small, name_w2, gfx::ELIDE_TAIL), small,
        Foreground(this, dim ? 0x70 : 0xC8),
        gfx::Rect(x + kSpaceIcon + 5, y, name_w2, 16));
    x += item_w + 14;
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

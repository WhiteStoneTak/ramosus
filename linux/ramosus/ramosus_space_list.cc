// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The Space list (docs/ramosus/PROFILES_SPEC.md P2b, kRamosusIdentities):
// a glass sheet over the page, as the Create Space sheet
// (ramosus_space_editor.cc), that lists every Space of every loaded Identity
// by name, grouped by Identity, with a search field on top. Arc's problem
// with many Spaces is that icons stop being findable; names and search fix
// that.
//
// Keyboard: typing filters (identity::BuildSpaceList), Up/Down move the
// selection (identity::StepSelection), Return opens the selected Space,
// Esc closes. A click outside the panel closes too. Opening a Space goes
// through SwitchToIdentitySpaceSoon: this window's own Spaces switch in place
// and another Identity's Space performs the P2a window handoff. Nothing here
// reads or writes another profile's data; the names come from
// SpaceCatalogFor (Ramosus Spaces stores of profiles Chromium already
// loaded).
//
// Spacing (docs/ramosus/SPACING.md): panel edge to contents 24; title to
// field 16; field to the list 24; a group's caption to its rows 8; rows 44
// high with 2 between them; between groups 24.

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_glass.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identity_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_overlay.h"
#include "chrome/browser/ui/views/ramosus/ramosus_style.h"
#include "chrome/browser/ui/views/ramosus/ramosus_typography.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/class_property.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"

namespace mori {
namespace {

constexpr int kListWidth = 420;
constexpr int kListMaxHeight = 560;
constexpr int kPanelPadding = 24;   // Panel edge to its contents.
constexpr int kTitleGap = 16;       // Title to the search field.
constexpr int kFieldGap = 24;       // Search field to the list.
constexpr int kCaptionGap = 8;      // A group's caption belongs to its rows.
constexpr int kRowGap = 4;          // Rows of one group (SPACING.md scale).
constexpr int kGroupGap = 24;       // Between Identities.
constexpr int kRowHeight = 44;      // Apple HIG minimum target.
constexpr int kRowInset = 12;       // Row edge to its icon.
constexpr int kIconSize = 16;
constexpr int kTextX = kRowInset + kIconSize + kRowInset;  // 40
constexpr int kMarkDot = 12;        // As the Spaces bar's mark.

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
          .DeriveWithSizeDelta(-5),
      SK_ColorWHITE, gfx::ToEnclosingRect(dot),
      gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
}

// One Identity's caption: its name (and, for another Identity, its mark in
// the icon column), its text where the rows' text starts.
class GroupCaption : public views::View {
  METADATA_HEADER(GroupCaption, views::View)

 public:
  GroupCaption(std::u16string text, std::optional<identity::IdentityMark> mark)
      : text_(std::move(text)), mark_(std::move(mark)) {
    SetPreferredSize(gfx::Size(0, 16));
    GetViewAccessibility().SetRole(ax::mojom::Role::kHeading);
    GetViewAccessibility().SetName(text_);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    if (mark_) {
      PaintMarkDot(canvas,
                   gfx::RectF(kRowInset + (kIconSize - kMarkDot) / 2.f,
                              (height() - kMarkDot) / 2.f, kMarkDot, kMarkDot),
                   *mark_);
    }
    canvas->DrawStringRect(
        text_, UiCaptionFont(gfx::Font::Weight::SEMIBOLD), Muted(this),
        gfx::Rect(kTextX, 0, std::max(0, width() - kTextX), height()));
  }

 private:
  std::u16string text_;
  std::optional<identity::IdentityMark> mark_;
};

BEGIN_METADATA(GroupCaption)
END_METADATA

// One Space: its icon, its name and, for the Space this window shows,
// "Current" at the end. Read aloud as "<Space>, <Identity>".
class SpaceRow : public views::Button {
  METADATA_HEADER(SpaceRow, views::Button)

 public:
  SpaceRow(PressedCallback callback,
           const identity::SearchResult& result,
           bool shown_here)
      : views::Button(std::move(callback)),
        name_(result.space.name),
        icon_(result.space.icon),
        shown_here_(shown_here) {
    SetPreferredSize(gfx::Size(0, kRowHeight));
    GetViewAccessibility().SetName(
        identity::RowAccessibleName(result.space.name, result.identity_name));
    if (shown_here_) {
      GetViewAccessibility().SetDescription(u"Shown in this window");
    }
    SetTooltipText(
        identity::RowAccessibleName(result.space.name, result.identity_name));
    // The search field keeps focus; Up/Down move the highlight. Tab still
    // reaches the rows for people who move by focus.
    SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(), 10);
  }

  void SetHighlighted(bool highlighted) {
    if (highlighted_ == highlighted) {
      return;
    }
    highlighted_ = highlighted;
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDark(this);
    const gfx::RectF row(GetLocalBounds());
    if (highlighted_) {
      PaintGlassRect(canvas, row, 10, Glass::kLens, dark);
    } else if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(dark ? SkColorSetA(SK_ColorWHITE, 0x10)
                          : SkColorSetA(SK_ColorBLACK, 0x08));
      canvas->DrawRoundRect(row, 10, flags);
    }
    const SkColor icon_color = Foreground(this, highlighted_ ? 0xF5 : 0xA8);
    const gfx::Rect icon_box(kRowInset, (height() - kIconSize) / 2, kIconSize,
                             kIconSize);
    if (IsLucideIcon(icon_)) {
      gfx::ScopedCanvas scoped(canvas);
      canvas->Translate(icon_box.OffsetFromOrigin());
      gfx::PaintVectorIcon(canvas, LucideIcon(icon_), kIconSize, icon_color);
    } else if (!icon_.empty()) {
      // An emoji chosen in Mori, as the Spaces bar draws it.
      canvas->DrawStringRectWithFlags(base::UTF8ToUTF16(icon_), gfx::FontList(),
                                      icon_color, icon_box,
                                      gfx::Canvas::TEXT_ALIGN_CENTER);
    } else {
      gfx::ScopedCanvas scoped(canvas);
      canvas->Translate(icon_box.OffsetFromOrigin());
      gfx::PaintVectorIcon(canvas, LucideIcon("layers"), kIconSize, icon_color);
    }
    int right = width() - kRowInset;
    if (shown_here_) {
      const std::u16string current = u"Current";
      const gfx::FontList& font = UiCaptionFont();
      const int w = gfx::Canvas::GetStringWidth(current, font);
      canvas->DrawStringRect(current, font, Muted(this),
                             gfx::Rect(right - w, 0, w, height()));
      right -= w + kRowInset;
    }
    canvas->DrawStringRect(
        name_, UiFont(gfx::Font::Weight::MEDIUM), Foreground(this),
        gfx::Rect(kTextX, 0, std::max(0, right - kTextX), height()));
  }

  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  std::u16string name_;
  std::string icon_;
  const bool shown_here_;
  bool highlighted_ = false;
};

BEGIN_METADATA(SpaceRow)
END_METADATA

// The sheet over the page: a faint scrim and, centred, the glass panel.
class SpaceListSheet : public views::View, public views::TextfieldController {
  METADATA_HEADER(SpaceListSheet, views::View)

 public:
  SpaceListSheet(BrowserWindowInterface* browser, base::OnceClosure close)
      : browser_(browser), close_(std::move(close)) {
    GetViewAccessibility().SetRole(ax::mojom::Role::kDialog);
    GetViewAccessibility().SetName(u"All Spaces");

    panel_ = AddChildView(std::make_unique<views::View>());
    auto* layout = panel_->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(kPanelPadding),
        0));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    title_ = panel_->AddChildView(std::make_unique<views::Label>(u"Spaces"));
    title_->SetFontList(
        UiFont(gfx::Font::Weight::SEMIBOLD).DeriveWithSizeDelta(2));
    title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    Gap(panel_, kTitleGap);

    field_ = panel_->AddChildView(std::make_unique<views::Textfield>());
    field_->SetController(this);
    field_->SetFontList(UiFont());
    field_->SetPlaceholderText(u"Find a Space");
    field_->GetViewAccessibility().SetName(u"Find a Space");
    field_->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(8, kRowInset)));
    field_->SetBackgroundEnabled(false);
    Gap(panel_, kFieldGap);

    scroll_ = panel_->AddChildView(std::make_unique<views::ScrollView>());
    scroll_->SetBackgroundColor(std::nullopt);
    scroll_->SetHorizontalScrollBarMode(
        views::ScrollView::ScrollBarMode::kDisabled);
    scroll_->SetDrawOverflowIndicator(false);
    list_ = scroll_->SetContents(std::make_unique<views::View>());
    list_->SetLayoutManager(std::make_unique<views::BoxLayout>(
                                views::BoxLayout::Orientation::kVertical))
        ->set_cross_axis_alignment(
            views::BoxLayout::CrossAxisAlignment::kStretch);
    list_->GetViewAccessibility().SetRole(ax::mojom::Role::kList);
    list_->GetViewAccessibility().SetName(u"Spaces");

    AddAccelerator(ui::Accelerator(ui::VKEY_ESCAPE, ui::EF_NONE));
    // Identities load, unload and rename while the sheet is open.
    subscription_ = AddIdentityBarCallback(base::BindRepeating(
        &SpaceListSheet::Rebuild, base::Unretained(this), false));
    Rebuild(/*reset_selection=*/true);
  }

  views::Textfield* field() { return field_; }

  void Layout(PassKey) override {
    const int w = std::min(kListWidth, std::max(0, width() - 32));
    const int max_panel = std::max(0, std::min(kListMaxHeight, height() - 32));
    // The list scrolls inside whatever the title and field leave.
    const int fixed =
        panel_->GetHeightForWidth(w) - scroll_->GetHeightForWidth(w);
    const int list_max = std::max(kRowHeight, max_panel - fixed);
    if (list_max != clip_height_) {
      clip_height_ = list_max;
      scroll_->ClipHeightTo(0, list_max);
    }
    const int h = panel_->GetHeightForWidth(w);
    panel_->SetBounds((width() - w) / 2, std::max(16, (height() - h) / 2), w,
                      h);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    canvas->FillRect(GetLocalBounds(),
                     SkColorSetA(SK_ColorBLACK, IsDark(this) ? 0x55 : 0x26));
    PaintPopover(this, canvas, panel_->bounds());
    // The field sits in a shallow well, so it reads as a place to type.
    gfx::RectF well(views::View::ConvertRectToTarget(
        field_->parent(), this, gfx::RectF(field_->bounds())));
    PaintGlassRect(canvas, well, 10, Glass::kInset, IsDark(this));
  }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    title_->SetEnabledColor(Foreground(this));
    field_->SetColor(Foreground(this));
    if (empty_) {
      empty_->SetEnabledColor(Muted(this));
    }
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    // A click on the scrim, outside the panel, closes the sheet.
    if (!panel_->bounds().Contains(event.location())) {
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
        Select(identity::StepSelection(selected_, 1, rows_.size()));
        return true;
      case ui::VKEY_UP:
        Select(identity::StepSelection(selected_, -1, rows_.size()));
        return true;
      case ui::VKEY_RETURN:
        if (selected_ >= 0) {
          Open(static_cast<size_t>(selected_));
        }
        return true;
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

  static void Gap(views::View* parent, int height) {
    auto* gap = parent->AddChildView(std::make_unique<views::View>());
    gap->SetPreferredSize(gfx::Size(0, height));
  }

  // Rebuilds the rows for the field's text. A fresh search selects the first
  // row that is not the Space already shown here (Return then goes
  // somewhere); a refresh from outside keeps the selected Space if it is
  // still listed.
  void Rebuild(bool reset_selection) {
    std::string keep;
    if (!reset_selection && selected_ >= 0 &&
        static_cast<size_t>(selected_) < targets_.size()) {
      keep = identity::BarKey(targets_[selected_].profile_key,
                              targets_[selected_].space_id);
    }
    list_->RemoveAllChildViews();
    rows_.clear();
    targets_.clear();
    empty_ = nullptr;
    selected_ = -1;

    const SpaceCatalog catalog = SpaceCatalogFor(browser_);
    const std::vector<identity::ListGroup> groups = identity::BuildSpaceList(
        field_->GetText(), catalog.items, catalog.current_key);
    int first_elsewhere = -1;
    int kept = -1;
    for (size_t g = 0; g < groups.size(); ++g) {
      const identity::ListGroup& group = groups[g];
      if (g > 0) {
        Gap(list_, kGroupGap);
      }
      std::u16string caption = group.identity_name;
      if (group.current) {
        caption = caption.empty() ? u"This window"
                                  : caption + u" · this window";
      }
      std::optional<identity::IdentityMark> mark;
      if (!group.current) {
        mark = identity::MarkFor(
            {group.profile_key, group.identity_name, /*is_current=*/false});
      }
      list_->AddChildView(
          std::make_unique<GroupCaption>(std::move(caption), std::move(mark)));
      Gap(list_, kCaptionGap);
      for (size_t r = 0; r < group.rows.size(); ++r) {
        const identity::SearchResult& result = group.rows[r];
        if (r > 0) {
          Gap(list_, kRowGap);
        }
        const std::string key = identity::BarKey(result.space);
        const bool shown_here = key == catalog.shown_key;
        const size_t index = rows_.size();
        rows_.push_back(list_->AddChildView(std::make_unique<SpaceRow>(
            base::BindRepeating(&SpaceListSheet::Open, base::Unretained(this),
                                index),
            result, shown_here)));
        targets_.push_back({result.space.profile_key, result.space.space_id});
        if (!shown_here && first_elsewhere < 0) {
          first_elsewhere = static_cast<int>(index);
        }
        if (key == keep) {
          kept = static_cast<int>(index);
        }
      }
    }
    if (rows_.empty()) {
      empty_ = list_->AddChildView(std::make_unique<views::Label>(
          field_->GetText().empty() ? u"No Spaces yet"
                                    : u"No Spaces match"));
      empty_->SetFontList(UiFont());
      empty_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      empty_->SetBorder(views::CreateEmptyBorder(gfx::Insets::TLBR(
          (kRowHeight - 16) / 2, kTextX, (kRowHeight - 16) / 2, 0)));
      if (GetWidget()) {
        empty_->SetEnabledColor(Muted(this));
      }
    }
    Select(kept >= 0 ? kept
                     : first_elsewhere >= 0 ? first_elsewhere
                                            : (rows_.empty() ? -1 : 0));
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

  void Close() {
    if (close_) {
      std::move(close_).Run();
    }
  }

  raw_ptr<BrowserWindowInterface> browser_;
  base::OnceClosure close_;
  base::CallbackListSubscription subscription_;
  raw_ptr<views::View> panel_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Textfield> field_ = nullptr;
  raw_ptr<views::ScrollView> scroll_ = nullptr;
  raw_ptr<views::View> list_ = nullptr;
  raw_ptr<views::Label> empty_ = nullptr;
  std::vector<raw_ptr<SpaceRow>> rows_;
  std::vector<Target> targets_;
  int selected_ = -1;
  int clip_height_ = -1;
};

BEGIN_METADATA(SpaceListSheet)
END_METADATA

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

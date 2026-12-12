#include "chrome/browser/ui/views/ramosus/ramosus_library.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/byte_size.h"
#include "base/functional/bind.h"
#include "base/i18n/case_conversion.h"
#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_film.h"
#include "chrome/browser/ui/views/ramosus/ramosus_glass.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_page_binding.h"
#include "chrome/browser/ui/views/ramosus/ramosus_rewind.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "chrome/browser/ui/views/ramosus/ramosus_style.h"
#include "chrome/browser/ui/views/ramosus/ramosus_tab_list.h"
#include "chrome/browser/ui/views/ramosus/ramosus_themes.h"
#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"
#include "chrome/browser/ui/views/ramosus/ramosus_typography.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/browser/bookmark_node.h"
#include "components/bookmarks/browser/bookmark_utils.h"
#include "components/download/public/common/download_item.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/sessions/core/tab_restore_types.h"
#include "content/public/browser/download_manager.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/text/bytes_formatting.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animation_observer.h"
#include "ui/compositor/scoped_layer_animation_settings.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "url/gurl.h"

namespace mori {
namespace {

constexpr int kInset = 7;  // The sidebar's row inset.
constexpr int kRowHeight = 34;
constexpr float kRowRadius = kRadiusRow;
constexpr int kMaxRows = 200;
constexpr base::TimeDelta kSlide = base::Milliseconds(200);
// Mori's destructive colour.
constexpr SkColor kDestructive = SkColorSetRGB(0xE5, 0x48, 0x4D);

// kLater and kRewind are listed only while the workspace is on (NEXT_GEN_SPEC 5.3).
enum class Section {
  kSpaces,
  kDownloads,
  kHistory,
  kBookmarks,
  kLater,
  kArchive,
  kRewind
};

struct SectionInfo {
  Section section;
  const char16_t* name;
  const char* icon;
  const char16_t* search;
  const char16_t* empty;
};

constexpr SectionInfo kSections[] = {
    {Section::kSpaces, u"Spaces", "layers", u"Search Spaces",
     u"No Spaces yet"},
    {Section::kDownloads, u"Downloads", "download", u"Search downloads",
     u"Nothing downloaded yet"},
    {Section::kHistory, u"History", "history", u"Search history",
     u"No history yet"},
    {Section::kBookmarks, u"Bookmarks", "bookmark", u"Search bookmarks",
     u"No bookmarks yet"},
    {Section::kLater, u"Later", "clock", u"Search Later",
     u"Pages you save for later come here"},
    {Section::kArchive, u"Archive", "archive", u"Search the archive",
     u"Closed and cleared tabs come here"},
    {Section::kRewind, u"Rewind", "rotate-ccw", u"Search Rewind",
     u"Rewind points appear as you browse"},
};

const SectionInfo& InfoOf(Section section) {
  return kSections[static_cast<size_t>(section)];
}

// Mori's relative_time: "just now", "5m ago", "3h ago", "2d ago".
std::u16string RelativeTime(base::Time time) {
  if (time.is_null()) {
    return u"";
  }
  const base::TimeDelta age = base::Time::Now() - time;
  if (age < base::Minutes(1)) {
    return u"just now";
  }
  auto ago = [](int64_t n, std::u16string_view unit) {
    return base::NumberToString16(n) + std::u16string(unit) + u" ago";
  };
  if (age < base::Hours(1)) {
    return ago(age.InMinutes(), u"m");
  }
  if (age < base::Days(1)) {
    return ago(age.InHours(), u"h");
  }
  if (age < base::Days(30)) {
    return ago(age.InDays(), u"d");
  }
  return ago(age.InDays() / 30, u"mo");
}

std::u16string Bytes(int64_t bytes) {
  return ui::FormatBytes(base::ByteSize(static_cast<uint64_t>(
      std::max<int64_t>(0, bytes))));
}

bool Matches(const std::u16string& query,
             const std::u16string& title,
             const std::u16string& more = std::u16string()) {
  if (query.empty()) {
    return true;
  }
  const std::u16string q = base::i18n::ToLower(query);
  return base::i18n::ToLower(title).find(q) != std::u16string::npos ||
         base::i18n::ToLower(more).find(q) != std::u16string::npos;
}

void PaintRowIcon(gfx::Canvas* canvas,
                  std::string_view name,
                  const gfx::Point& center,
                  int size,
                  SkColor color) {
  gfx::ScopedCanvas scoped(canvas);
  canvas->Translate(
      gfx::Vector2d(center.x() - size / 2, center.y() - size / 2));
  gfx::PaintVectorIcon(canvas, LucideIcon(name), size, color);
}

// One thing in the Library.
struct Entry {
  std::u16string title;
  std::u16string meta;
  std::u16string ax_name;  // Overrides "title, meta" for assistive tech.
  GURL url;                // A page (for its favicon), if any.
  std::string icon;        // A Lucide icon otherwise.
  int light = -2;          // A Space's light bead (-1 window, 0-7), -2 none.
  bool current = false;    // The shown Space: a lens.
  base::RepeatingClosure open;
  base::RepeatingClosure trailing;  // Remove, or show in Finder.
  std::string trailing_icon;
  std::u16string trailing_name;
  // A heading row instead of a page ("Today"), with an optional button.
  std::u16string heading;
  std::u16string action;
  base::RepeatingClosure action_run;
};

// The small button at a row's end, shown while the row is hovered.
class TrailingButton : public views::Button {
  METADATA_HEADER(TrailingButton, views::Button)

 public:
  TrailingButton(PressedCallback callback, std::string icon, std::u16string name)
      : views::Button(std::move(callback)), icon_(std::move(icon)) {
    SetTooltipText(name);
    GetViewAccessibility().SetName(std::move(name));
    SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(), 6);
  }

  void SetShown(bool shown) {
    shown_ = shown;
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    if (!shown_ && !HasFocus()) {
      return;
    }
    const bool lit = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (lit) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(IsDark(this) ? SkColorSetA(SK_ColorWHITE, 0x18)
                                  : SkColorSetA(SK_ColorBLACK, 0x0E));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 6, flags);
    }
    PaintRowIcon(canvas, icon_, GetLocalBounds().CenterPoint(), 13,
                 Foreground(this, lit ? 0xE6 : 0x99));
  }

  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  std::string icon_;
  bool shown_ = false;
};

BEGIN_METADATA(TrailingButton)
END_METADATA

class LibraryRow : public views::Button {
  METADATA_HEADER(LibraryRow, views::Button)

 public:
  explicit LibraryRow(const Entry& entry)
      : views::Button(entry.open),
        title_(entry.title),
        meta_(entry.meta),
        icon_(entry.icon),
        light_(entry.light),
        current_(entry.current) {
    SetNotifyEnterExitOnChild(true);
    GetViewAccessibility().SetName(
        !entry.ax_name.empty()
            ? entry.ax_name
            : entry.meta.empty() ? entry.title
                                 : entry.title + u", " + entry.meta);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(),
                                                  kRowRadius);
    views::FocusRing::Get(this)->SetOutsetFocusRingDisabled(true);
    if (entry.trailing) {
      trailing_ = AddChildView(std::make_unique<TrailingButton>(
          entry.trailing, entry.trailing_icon, entry.trailing_name));
    }
  }

  void SetFavicon(const gfx::ImageSkia& favicon) {
    favicon_ = favicon;
    SchedulePaint();
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0, kRowHeight);
  }

  void Layout(PassKey) override {
    if (trailing_) {
      constexpr int kButton = 22;
      trailing_->SetBounds(width() - kButton - 6, (height() - kButton) / 2,
                           kButton, kButton);
    }
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const gfx::RectF bounds(GetLocalBounds());
    const bool dark = IsDark(this);
    if (current_) {
      PaintGlassRect(canvas, bounds, kRowRadius, Glass::kLens, dark);
    } else if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED ||
               hovered_) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(dark ? SkColorSetA(SK_ColorWHITE, 0x0F)
                          : SkColorSetA(SkColorSetRGB(0x1E, 0x19, 0x3C), 0x0C));
      canvas->DrawRoundRect(bounds, kRowRadius, flags);
    }
    const int center_y = height() / 2;
    constexpr int kIconCenter = 16;
    if (!favicon_.isNull()) {
      canvas->DrawImageInt(favicon_, 0, 0, favicon_.width(), favicon_.height(),
                           kIconCenter - 8, center_y - 8, 16, 16, true);
    } else if (!icon_.empty() && IsLucideIcon(icon_)) {
      PaintRowIcon(canvas, icon_, gfx::Point(kIconCenter, center_y), 15,
                   Foreground(this, 0xC8));
    } else if (!icon_.empty()) {
      canvas->DrawStringRectWithFlags(base::UTF8ToUTF16(icon_), UiFont(),
                                      Foreground(this),
                                      gfx::Rect(kIconCenter - 10, 0, 20,
                                                height()),
                                      gfx::Canvas::TEXT_ALIGN_CENTER);
    }
    int right = width() - 10;
    if (trailing_ && (hovered_ || trailing_->HasFocus())) {
      right = trailing_->x() - 6;
    } else if (!meta_.empty()) {
      const gfx::FontList meta_font = UiCaptionFont();
      const int meta_width = std::min(gfx::GetStringWidth(meta_, meta_font),
                                      width() / 2);
      canvas->DrawStringRectWithFlags(
          meta_, meta_font, Foreground(this, 0x80),
          gfx::Rect(right - meta_width, 0, meta_width, height()),
          gfx::Canvas::TEXT_ALIGN_RIGHT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
      right -= meta_width + 8;
    }
    if (light_ > -2) {
      // The Space's light.
      const film::Palette palette = film::PaletteForLight(
          light_ >= 0 ? ThemeColors(kThemeGradients[light_]) : std::nullopt);
      const gfx::PointF bead_center(right - 4, center_y);
      const SkPoint points[] = {{bead_center.x() - 4, 0},
                                {bead_center.x() + 4, 0}};
      const SkColor4f colors[] = {palette[1], palette[2], palette[3]};
      cc::PaintFlags bead;
      bead.setAntiAlias(true);
      bead.setShader(cc::PaintShader::MakeLinearGradient(
          points, colors, nullptr, 3, SkTileMode::kClamp));
      canvas->DrawCircle(bead_center, 3.5f, bead);
      right -= 16;
    }
    constexpr int kTextX = 32;
    canvas->DrawStringRectWithFlags(
        title_, UiFont(current_ ? gfx::Font::Weight::MEDIUM
                                : gfx::Font::Weight::NORMAL),
        Foreground(this, 0xEB),
        gfx::Rect(kTextX, 0, std::max(0, right - kTextX), height()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

  void OnMouseEntered(const ui::MouseEvent& event) override {
    SetHovered(true);
  }
  void OnMouseExited(const ui::MouseEvent& event) override {
    SetHovered(false);
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  void SetHovered(bool hovered) {
    hovered_ = hovered;
    if (trailing_) {
      trailing_->SetShown(hovered);
    }
    SchedulePaint();
  }

  std::u16string title_;
  std::u16string meta_;
  std::string icon_;
  int light_;
  bool current_;
  bool hovered_ = false;
  gfx::ImageSkia favicon_;
  raw_ptr<TrailingButton> trailing_ = nullptr;
};

BEGIN_METADATA(LibraryRow)
END_METADATA

// The small text button at a heading's end ("Archive All").
class ActionLink : public views::Button {
  METADATA_HEADER(ActionLink, views::Button)

 public:
  ActionLink(PressedCallback callback, std::u16string text)
      : views::Button(std::move(callback)), text_(std::move(text)) {
    GetViewAccessibility().SetName(text_);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(), 6);
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(
        gfx::GetStringWidth(text_, UiCaptionFont(gfx::Font::Weight::MEDIUM)) +
            12,
        22);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool lit = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    canvas->DrawStringRectWithFlags(
        text_, UiCaptionFont(gfx::Font::Weight::MEDIUM),
        Foreground(this, lit ? 0xF0 : 0xA0), GetLocalBounds(),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  std::u16string text_;
};

BEGIN_METADATA(ActionLink)
END_METADATA

// A full-width button in a Rewind point's preview: the primary one is filled.
class PreviewButton : public views::Button {
  METADATA_HEADER(PreviewButton, views::Button)

 public:
  PreviewButton(PressedCallback callback, std::u16string text, bool primary)
      : views::Button(std::move(callback)),
        text_(std::move(text)),
        primary_(primary) {
    GetViewAccessibility().SetName(text_);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(),
                                                  kRadiusControl);
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0, 30);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool lit = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    const gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (primary_) {
      flags.setColor(SkColorSetA(Primary(this), lit ? 0xFF : 0xEB));
    } else {
      flags.setColor(IsDark(this) ? SkColorSetA(SK_ColorWHITE, lit ? 0x1E : 0x12)
                                  : SkColorSetA(SK_ColorBLACK, lit ? 0x12 : 0x0A));
    }
    canvas->DrawRoundRect(bounds, kRadiusControl, flags);
    canvas->DrawStringRectWithFlags(
        text_, UiCaptionFont(gfx::Font::Weight::MEDIUM),
        primary_ ? SK_ColorWHITE : Foreground(this, 0xE6), GetLocalBounds(),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  std::u16string text_;
  bool primary_;
};

BEGIN_METADATA(PreviewButton)
END_METADATA

// A day's heading in Later and the Archive.
class HeadingRow : public views::View {
  METADATA_HEADER(HeadingRow, views::View)

 public:
  HeadingRow(std::u16string text,
             std::u16string action,
             base::RepeatingClosure run) {
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal,
        gfx::Insets::TLBR(8, 10, 2, 4), 6));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    label_ = AddChildView(std::make_unique<views::Label>(std::move(text)));
    label_->SetFontList(UiCaptionFont(gfx::Font::Weight::MEDIUM));
    label_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    layout->SetFlexForView(label_, 1);
    if (!action.empty()) {
      AddChildView(std::make_unique<ActionLink>(std::move(run),
                                                std::move(action)));
    }
  }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    label_->SetEnabledColor(Muted(this));
  }

 private:
  raw_ptr<views::Label> label_ = nullptr;
};

BEGIN_METADATA(HeadingRow)
END_METADATA

// A section's icon in the row under the title; the open one is a lens.
class SectionButton : public views::Button {
  METADATA_HEADER(SectionButton, views::Button)

 public:
  SectionButton(PressedCallback callback, const SectionInfo& info)
      : views::Button(std::move(callback)), icon_(info.icon) {
    SetTooltipText(info.name);
    GetViewAccessibility().SetRole(ax::mojom::Role::kTab);
    GetViewAccessibility().SetName(info.name);
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(), 8);
    views::FocusRing::Get(this)->SetOutsetFocusRingDisabled(true);
  }

  void SetSelected(bool selected) {
    selected_ = selected;
    GetViewAccessibility().SetIsSelected(selected);
    SchedulePaint();
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(32, 30);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const gfx::RectF bounds(GetLocalBounds());
    const bool lit = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (selected_) {
      PaintGlassRect(canvas, bounds, 8, Glass::kLens, IsDark(this));
    } else if (lit) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(IsDark(this) ? SkColorSetA(SK_ColorWHITE, 0x0F)
                                  : SkColorSetA(SK_ColorBLACK, 0x0A));
      canvas->DrawRoundRect(bounds, 8, flags);
    }
    PaintRowIcon(canvas, icon_, GetLocalBounds().CenterPoint(), 16,
                 Foreground(this, selected_ ? 0xF5 : lit ? 0xC8 : 0x80));
  }

  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  std::string icon_;
  bool selected_ = false;
};

BEGIN_METADATA(SectionButton)
END_METADATA

// ← at the Library's top.
class BackButton : public views::Button {
  METADATA_HEADER(BackButton, views::Button)

 public:
  explicit BackButton(PressedCallback callback)
      : views::Button(std::move(callback)) {
    SetTooltipText(u"Back to tabs");
    GetViewAccessibility().SetName(u"Back to tabs");
    SetFocusBehavior(FocusBehavior::ALWAYS);
    views::InstallRoundRectHighlightPathGenerator(this, gfx::Insets(), 6);
    views::FocusRing::Get(this)->SetOutsetFocusRingDisabled(true);
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(26, 26);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool lit = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (lit) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(IsDark(this) ? SkColorSetA(SK_ColorWHITE, 0x14)
                                  : SkColorSetA(SK_ColorBLACK, 0x0C));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 6, flags);
    }
    PaintRowIcon(canvas, "arrow-left", GetLocalBounds().CenterPoint(), 16,
                 Foreground(this, lit ? 0xF0 : 0xB0));
  }

  void StateChanged(ButtonState) override { SchedulePaint(); }
};

BEGIN_METADATA(BackButton)
END_METADATA

// "Clear browsing history" under History.
class TextLink : public views::Button {
  METADATA_HEADER(TextLink, views::Button)

 public:
  TextLink(PressedCallback callback, std::u16string text)
      : views::Button(std::move(callback)), text_(std::move(text)) {
    GetViewAccessibility().SetName(text_);
    SetFocusBehavior(FocusBehavior::ALWAYS);
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0, 28);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool lit = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    canvas->DrawStringRectWithFlags(
        text_, UiCaptionFont(gfx::Font::Weight::MEDIUM),
        SkColorSetA(kDestructive, lit ? 0xFF : 0xC0),
        gfx::Rect(10, 0, width() - 10, height()),
        gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  std::u16string text_;
};

BEGIN_METADATA(TextLink)
END_METADATA

class SearchField : public views::Textfield {
  METADATA_HEADER(SearchField, views::Textfield)

 public:
  SearchField() {
    SetBackgroundEnabled(false);
    SetBorder(nullptr);
    SetFontList(UiFont());
    // The chrome's text colours (ramosus_color_mixer.cc).
    SetTextColorId(kColorOmniboxText);
    SetPlaceholderTextColorId(kColorOmniboxResultsTextDimmed);
    GetViewAccessibility().SetName(u"Search the Library");
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(0, 32);
  }

  void OnPaintBackground(gfx::Canvas* canvas) override {
    const bool dark = IsDark(this);
    gfx::RectF field(GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(dark ? SkColorSetA(SK_ColorWHITE, 0x13)
                        : SkColorSetA(SK_ColorWHITE, 0x8C));
    canvas->DrawRoundRect(field, 9, flags);
    PaintGlassRect(canvas, field, 9, Glass::kInset, dark);
    PaintRowIcon(canvas, "search", gfx::Point(16, height() / 2), 14,
                 Foreground(this, 0x80));
  }

  void OnThemeChanged() override {
    views::Textfield::OnThemeChanged();
    // Room for the magnifier.
    SetBorder(views::CreateEmptyBorder(gfx::Insets::TLBR(0, 30, 0, 8)));
  }
};

BEGIN_METADATA(SearchField)
END_METADATA

class LibraryPanel;

// Each window's Library, and the section ShowLibrarySection wants it to open
// at (the panel is made lazily, by the sidebar's toggle).
std::map<BrowserWindowInterface*, LibraryPanel*>& Panels() {
  static base::NoDestructor<std::map<BrowserWindowInterface*, LibraryPanel*>>
      panels;
  return *panels;
}
std::map<BrowserWindowInterface*, Section>& PendingSections() {
  static base::NoDestructor<std::map<BrowserWindowInterface*, Section>> pending;
  return *pending;
}

// The workspace, once it has loaded; null (the Library as before) otherwise.
WorkspaceService* LoadedWorkspace(Profile* profile) {
  WorkspaceService* service = WorkspaceService::For(profile);
  return service && service->loaded() ? service : nullptr;
}

base::Time PageTime(int64_t microseconds) {
  return base::Time::FromDeltaSinceWindowsEpoch(
      base::Microseconds(microseconds));
}

// "21:40".
std::u16string ClockText(base::Time time) {
  base::Time::Exploded parts;
  time.LocalExplode(&parts);
  return base::UTF8ToUTF16(base::StringPrintf("%02d:%02d", parts.hour,
                                              parts.minute));
}

// "Today", "Yesterday", or "Mar 4" (with the year when it is not this one).
std::u16string DayName(base::Time time) {
  const base::Time today = base::Time::Now().LocalMidnight();
  const base::Time day = time.LocalMidnight();
  if (day == today) {
    return u"Today";
  }
  if (day == (today - base::Hours(12)).LocalMidnight()) {
    return u"Yesterday";
  }
  static constexpr const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr",
                                            "May", "Jun", "Jul", "Aug",
                                            "Sep", "Oct", "Nov", "Dec"};
  base::Time::Exploded parts;
  day.LocalExplode(&parts);
  base::Time::Exploded now;
  today.LocalExplode(&now);
  std::string text = base::StringPrintf(
      "%s %d", kMonths[std::clamp(parts.month, 1, 12) - 1], parts.day_of_month);
  if (parts.year != now.year) {
    text += base::StringPrintf(", %d", parts.year);
  }
  return base::UTF8ToUTF16(text);
}

class LibraryPanel : public views::View,
                     public views::TextfieldController,
                     public ui::ImplicitAnimationObserver {
  METADATA_HEADER(LibraryPanel, views::View)

 public:
  LibraryPanel(BrowserWindowInterface* browser, base::RepeatingClosure close)
      : browser_(browser), close_(std::move(close)) {
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);
    GetViewAccessibility().SetName(u"Library");
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical,
        gfx::Insets::TLBR(6, kInset, 6, kInset), 6));

    auto* header = AddChildView(std::make_unique<views::View>());
    auto* header_layout =
        header->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 6));
    header_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    header->AddChildView(std::make_unique<BackButton>(close_));
    title_ = header->AddChildView(std::make_unique<views::Label>(u"Library"));
    title_->SetFontList(UiFont(gfx::Font::Weight::SEMIBOLD));
    title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    header_layout->SetFlexForView(title_, 1);

    auto* sections = AddChildView(std::make_unique<views::View>());
    auto* sections_layout =
        sections->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 4));
    sections_layout->set_main_axis_alignment(
        views::BoxLayout::MainAxisAlignment::kCenter);
    for (const SectionInfo& info : kSections) {
      section_buttons_.push_back(
          sections->AddChildView(std::make_unique<SectionButton>(
              base::BindRepeating(&LibraryPanel::Show, base::Unretained(this),
                                  info.section),
              info)));
    }

    search_ = AddChildView(std::make_unique<SearchField>());
    search_->SetController(this);

    scroll_ = AddChildView(std::make_unique<views::ScrollView>());
    scroll_->SetBackgroundColor(std::nullopt);
    scroll_->SetHorizontalScrollBarMode(
        views::ScrollView::ScrollBarMode::kDisabled);
    scroll_->SetVerticalScrollBarMode(
        views::ScrollView::ScrollBarMode::kHiddenButEnabled);
    list_ = scroll_->SetContents(std::make_unique<views::View>());
    list_->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 2));
    layout->SetFlexForView(scroll_, 1);

    // Rewind's promise (NG-RWD-04): under the list, always.
    promise_ = AddChildView(std::make_unique<views::Label>(kRewindPromise));
    promise_->SetFontList(UiCaptionFont());
    promise_->SetMultiLine(true);
    promise_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    promise_->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(4, 10)));
    promise_->SetVisible(false);

    clear_ = AddChildView(std::make_unique<TextLink>(
        base::BindRepeating(&LibraryPanel::ClearHistory,
                            base::Unretained(this)),
        u"Clear browsing history"));
    SetVisible(false);

    Panels()[browser_] = this;
    if (WorkspaceService* workspace = WorkspaceService::For(profile())) {
      workspace_subscription_ = workspace->AddChangedCallback(
          base::BindRepeating(&LibraryPanel::OnWorkspaceChanged,
                              base::Unretained(this)));
    }
    UpdateSectionButtons();
  }

  ~LibraryPanel() override {
    auto it = Panels().find(browser_);
    if (it != Panels().end() && it->second == this) {
      Panels().erase(it);
    }
  }

  bool is_open() const { return open_; }

  // Shows `section` in the open Library.
  void Reveal(Section section) { Show(section); }

  // Shows the Library, sliding up into place.
  void Open() {
    open_ = true;
    if (auto it = PendingSections().find(browser_);
        it != PendingSections().end()) {
      section_ = it->second;
      PendingSections().erase(it);
    }
    search_->SetText(u"");
    Show(section_);
    SetVisible(true);
    layer()->GetAnimator()->StopAnimating();
    if (!gfx::Animation::PrefersReducedMotion()) {
      gfx::Transform from;
      from.Translate(0, 10);
      layer()->SetTransform(from);
      layer()->SetOpacity(0);
      ui::ScopedLayerAnimationSettings settings(layer()->GetAnimator());
      settings.SetTransitionDuration(kSlide);
      settings.SetTweenType(gfx::Tween::FAST_OUT_SLOW_IN);
      layer()->SetTransform(gfx::Transform());
      layer()->SetOpacity(1);
    } else {
      layer()->SetTransform(gfx::Transform());
      layer()->SetOpacity(1);
    }
    search_->RequestFocus();
  }

  void Close() {
    open_ = false;
    if (!GetVisible()) {
      return;
    }
    refresh_.Stop();
    if (gfx::Animation::PrefersReducedMotion()) {
      SetVisible(false);
      return;
    }
    ui::ScopedLayerAnimationSettings settings(layer()->GetAnimator());
    settings.SetTransitionDuration(kSlide);
    settings.SetTweenType(gfx::Tween::FAST_OUT_LINEAR_IN);
    settings.AddObserver(this);
    gfx::Transform to;
    to.Translate(0, 10);
    layer()->SetTransform(to);
    layer()->SetOpacity(0);
  }

  // ui::ImplicitAnimationObserver:
  void OnImplicitAnimationsCompleted() override {
    if (layer()->opacity() == 0) {
      SetVisible(false);
    }
  }

  // views::View: the sidebar's own film under the Library, so it covers the
  // tabs as part of the same sheet.
  void OnPaintBackground(gfx::Canvas* canvas) override {
    canvas->DrawColor(GetColorProvider()->GetColor(ui::kColorFrameActive));
    if (BrowserView* browser_view =
            BrowserView::GetBrowserViewForBrowser(browser_)) {
      PaintThemeWash(canvas, this, browser_view);
    }
  }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    title_->SetEnabledColor(Foreground(this));
    promise_->SetEnabledColor(Muted(this));
  }

  // views::TextfieldController:
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& contents) override {
    Reload();
  }

  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& event) override {
    if (event.type() != ui::EventType::kKeyPressed) {
      return false;
    }
    if (event.key_code() == ui::VKEY_ESCAPE) {
      close_.Run();
      return true;
    }
    if (event.key_code() == ui::VKEY_RETURN) {
      for (const Entry& entry : entries_) {
        if (entry.open) {
          entry.open.Run();
          return true;
        }
      }
    }
    return false;
  }

 private:
  Profile* profile() { return browser_->GetProfile(); }

  // Later and Rewind are there only while the workspace is.
  void UpdateSectionButtons() {
    const bool workspace = LoadedWorkspace(profile()) != nullptr;
    section_buttons_[static_cast<size_t>(Section::kLater)]->SetVisible(
        workspace);
    section_buttons_[static_cast<size_t>(Section::kRewind)]->SetVisible(
        workspace);
  }

  void OnWorkspaceChanged(const workspace::ChangeSet& changes) {
    UpdateSectionButtons();
    if (!open_ || changes.pages.empty() ||
        (section_ != Section::kLater && section_ != Section::kArchive)) {
      return;
    }
    // Tabs retitle all the time; only a change to this list redraws it.
    std::vector<std::string> now;
    for (const workspace::Page& page : PagesIn(
             browser_, section_ == Section::kLater
                           ? workspace::Container::kLater
                           : workspace::Container::kArchive)) {
      now.push_back(page.id);
    }
    if (now != shown_page_ids_) {
      PostReload();
    }
  }

  void Show(Section section) {
    UpdateSectionButtons();
    if ((section == Section::kLater || section == Section::kRewind) &&
        !LoadedWorkspace(profile())) {
      section = Section::kHistory;
    }
    section_ = section;
    // Choosing Rewind again returns from a point's preview to the list.
    selected_point_.reset();
    preview_.reset();
    for (size_t i = 0; i < section_buttons_.size(); ++i) {
      section_buttons_[i]->SetSelected(i == static_cast<size_t>(section));
    }
    title_->SetText(std::u16string(u"Library · ") + InfoOf(section).name);
    search_->SetPlaceholderText(InfoOf(section).search);
    clear_->SetVisible(section == Section::kHistory);
    search_->SetVisible(section != Section::kRewind);
    promise_->SetVisible(section == Section::kRewind);
    Reload();
  }

  void Reload() {
    tracker_.TryCancelAll();
    const std::u16string query(search_->GetText());
    switch (section_) {
      case Section::kSpaces:
        Populate(Spaces(query));
        return;
      case Section::kDownloads:
        Populate(Downloads(query));
        return;
      case Section::kHistory: {
        history::HistoryService* history =
            HistoryServiceFactory::GetForProfile(
                profile(), ServiceAccessType::EXPLICIT_ACCESS);
        if (!history) {
          Populate({});
          return;
        }
        history::QueryOptions options;
        options.max_count = kMaxRows;
        options.duplicate_policy = history::QueryOptions::REMOVE_ALL_DUPLICATES;
        history->QueryHistory(
            query, options,
            base::BindOnce(&LibraryPanel::OnHistory,
                           weak_factory_.GetWeakPtr()),
            &tracker_);
        return;
      }
      case Section::kBookmarks:
        Populate(Bookmarks(query));
        return;
      case Section::kLater:
        Populate(SavedPages(workspace::Container::kLater, query));
        return;
      case Section::kArchive:
        // The workspace's Archive when it is on, Chromium's closed tabs
        // otherwise.
        Populate(LoadedWorkspace(profile())
                     ? SavedPages(workspace::Container::kArchive, query)
                     : Archive(query));
        return;
      case Section::kRewind:
        ReloadRewind();
        return;
    }
  }

  // Rewind (NEXT_GEN_SPEC 8.3-8.5): the window's points by day, then one
  // point's preview in place of the list.
  void ReloadRewind() {
    ++rewind_generation_;
    if (!LoadedWorkspace(profile())) {
      Populate({});
      return;
    }
    if (selected_point_ && preview_) {
      ShowRewindPreview();
      return;
    }
    ListRewindPoints(browser_,
                     base::BindOnce(&LibraryPanel::OnRewindPoints,
                                    weak_factory_.GetWeakPtr(),
                                    rewind_generation_));
  }

  void OnRewindPoints(uint64_t generation, std::vector<RewindPoint> points) {
    if (generation != rewind_generation_ || section_ != Section::kRewind ||
        selected_point_) {
      return;
    }
    std::vector<Entry> entries;
    std::u16string day;
    for (const RewindPoint& point : points) {
      const base::Time time = PageTime(point.at);
      const std::u16string name = DayName(time);
      if (name != day) {
        day = name;
        Entry heading;
        heading.heading = name;
        entries.push_back(std::move(heading));
      }
      const std::u16string clock = ClockText(time);
      const std::u16string label =
          point.label.empty() ? u"Checkpoint" : base::UTF8ToUTF16(point.label);
      Entry entry;
      entry.title = clock + u"  " + label;
      entry.ax_name = clock + u", " + label + (point.keep ? u", kept" : u"");
      entry.icon = "rotate-ccw";
      entry.meta = point.keep ? u"Kept" : u"";
      entry.open = base::BindRepeating(&LibraryPanel::SelectRewindPoint,
                                       weak_factory_.GetWeakPtr(), point);
      entries.push_back(std::move(entry));
    }
    Populate(std::move(entries));
  }

  // Reads the point's preview, then shows it.
  void SelectRewindPoint(const RewindPoint& point) {
    const uint64_t generation = ++rewind_generation_;
    PreviewRewindPoint(
        browser_, point,
        base::BindOnce(&LibraryPanel::OnRewindPreview,
                       weak_factory_.GetWeakPtr(), generation, point));
  }

  void OnRewindPreview(uint64_t generation,
                       RewindPoint point,
                       std::optional<RewindPreview> preview) {
    if (generation != rewind_generation_ || section_ != Section::kRewind) {
      return;
    }
    if (!preview) {
      ShowToast(browser_, u"Couldn't read that Rewind point", "rotate-ccw");
      return;
    }
    selected_point_ = std::move(point);
    preview_ = std::move(*preview);
    ShowRewindPreview();
  }

  void ShowRewindPreview() {
    const RewindPoint& point = *selected_point_;
    const RewindPreview& preview = *preview_;
    const base::Time time = PageTime(point.at);
    const std::u16string label =
        point.label.empty() ? u"Checkpoint" : base::UTF8ToUTF16(point.label);

    auto header = std::make_unique<views::View>();
    auto* layout = header->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets::TLBR(0, 0, 4, 0),
        6));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    auto* back_row = header->AddChildView(std::make_unique<views::View>());
    back_row->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets()));
    back_row->AddChildView(std::make_unique<ActionLink>(
        base::BindRepeating(&LibraryPanel::BackToRewindPoints,
                            base::Unretained(this)),
        u"All Points"));

    auto* name = header->AddChildView(std::make_unique<views::Label>(
        DayName(time) + u", " + ClockText(time) + u" · " + label));
    name->SetFontList(UiFont(gfx::Font::Weight::MEDIUM));
    name->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    name->SetMultiLine(true);
    name->SetEnabledColor(Foreground(this));
    name->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(0, 10)));

    header->AddChildView(std::make_unique<PreviewButton>(
        base::BindRepeating(&LibraryPanel::OpenPointAsActivity,
                            base::Unretained(this)),
        u"Open as New Activity", /*primary=*/true));
    header->AddChildView(std::make_unique<PreviewButton>(
        base::BindRepeating(&LibraryPanel::RestorePointHere,
                            base::Unretained(this)),
        u"Restore Here…", /*primary=*/false));
    if (!preview.gone.empty()) {
      header->AddChildView(std::make_unique<PreviewButton>(
          base::BindRepeating(&LibraryPanel::BringBackGonePages,
                              base::Unretained(this)),
          u"Bring Back Gone Pages", /*primary=*/false));
    }
    header->AddChildView(std::make_unique<PreviewButton>(
        base::BindRepeating(&LibraryPanel::ToggleKeepPoint,
                            base::Unretained(this)),
        point.keep ? u"Don't Keep" : u"Keep This Point", /*primary=*/false));

    std::vector<Entry> entries;
    auto add_group = [&](const char16_t* heading,
                         const std::vector<RewindPage>& pages) {
      if (pages.empty()) {
        return;
      }
      Entry group;
      group.heading = std::u16string(heading) + u" (" +
                      base::NumberToString16(pages.size()) + u")";
      entries.push_back(std::move(group));
      for (const RewindPage& page : pages) {
        const std::u16string url_text = base::UTF8ToUTF16(page.url);
        Entry entry;
        entry.title =
            page.title.empty() ? url_text : base::UTF8ToUTF16(page.title);
        entry.url = GURL(page.url);
        entry.meta = base::UTF8ToUTF16(page.where);
        entries.push_back(std::move(entry));
      }
    };
    add_group(u"Gone since", preview.gone);
    add_group(u"Added since", preview.added);
    add_group(u"Moved since", preview.moved);
    if (entries.empty()) {
      Entry none;
      none.heading = u"No changes since then";
      entries.push_back(std::move(none));
    }
    Populate(std::move(entries), std::move(header));
  }

  void BackToRewindPoints() {
    selected_point_.reset();
    preview_.reset();
    Reload();
  }

  void OpenPointAsActivity() {
    if (!selected_point_) {
      return;
    }
    BrowserWindowInterface* browser = browser_;
    const RewindPoint point = *selected_point_;
    OpenRewindPointAsActivity(browser, point);
    close_.Run();
  }

  void RestorePointHere() {
    if (selected_point_) {
      PromptRestoreRewindPointHere(browser_, *selected_point_);
    }
  }

  void BringBackGonePages() {
    if (!selected_point_ || !preview_) {
      return;
    }
    std::vector<std::string> ids;
    for (const RewindPage& page : preview_->gone) {
      ids.push_back(page.id);
    }
    const RewindPoint point = *selected_point_;
    RestoreRewindPages(browser_, point, ids);
    // What came back is no longer gone: read the preview again.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&LibraryPanel::SelectRewindPoint,
                                  weak_factory_.GetWeakPtr(), point));
  }

  void ToggleKeepPoint() {
    if (!selected_point_) {
      return;
    }
    const bool keep = !selected_point_->keep;
    KeepRewindPoint(browser_, *selected_point_, keep);
    selected_point_->keep = keep;
    // Rebuilding the preview destroys the button that was pressed.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&LibraryPanel::RefreshRewindPreview,
                                  weak_factory_.GetWeakPtr()));
  }

  void RefreshRewindPreview() {
    if (selected_point_ && preview_ && section_ == Section::kRewind) {
      ShowRewindPreview();
    }
  }

  std::vector<Entry> Spaces(const std::u16string& query) {
    std::vector<Entry> entries;
    for (const SpaceInfo& space : ListSpaces(profile())) {
      if (!Matches(query, space.name)) {
        continue;
      }
      Entry entry;
      entry.title = space.name;
      entry.icon = space.icon;
      entry.light = space.light;
      entry.current = space.active;
      entry.meta = space.active
                       ? u"Here"
                       : (space.tab_count == 1
                              ? u"1 tab"
                              : base::NumberToString16(space.tab_count) +
                                    u" tabs");
      entry.open = base::BindRepeating(&LibraryPanel::SwitchTo,
                                       weak_factory_.GetWeakPtr(), space.id);
      entry.trailing = base::BindRepeating(&LibraryPanel::EditSpace,
                                           weak_factory_.GetWeakPtr(), space.id);
      entry.trailing_icon = "pencil";
      entry.trailing_name = u"Edit Space";
      entries.push_back(std::move(entry));
    }
    if (query.empty()) {
      Entry add;
      add.title = u"New Space…";
      add.icon = "plus";
      add.open = base::BindRepeating(&PromptNewSpace, browser_.get());
      entries.push_back(std::move(add));
    }
    return entries;
  }

  std::vector<Entry> Downloads(const std::u16string& query) {
    std::vector<Entry> entries;
    content::DownloadManager* manager = profile()->GetDownloadManager();
    if (!manager) {
      return entries;
    }
    download::SimpleDownloadManager::DownloadVector items;
    manager->GetAllDownloads(&items);
    std::vector<download::DownloadItem*> shown;
    for (download::DownloadItem* item : items) {
      if (!item->IsTemporary() && !item->IsTransient()) {
        shown.push_back(item);
      }
    }
    std::ranges::sort(shown, [](const download::DownloadItem* a,
                                const download::DownloadItem* b) {
      return a->GetStartTime() > b->GetStartTime();
    });
    bool in_progress = false;
    for (download::DownloadItem* item : shown) {
      const std::u16string name =
          item->GetFileNameToReportUser().LossyDisplayName();
      if (!Matches(query, name) || entries.size() == kMaxRows) {
        continue;
      }
      Entry entry;
      entry.title = name;
      entry.icon = "file-down";
      switch (item->GetState()) {
        case download::DownloadItem::IN_PROGRESS: {
          in_progress = true;
          const int percent = item->PercentComplete();
          entry.meta = percent >= 0
                           ? base::NumberToString16(percent) + u"% · " +
                                 Bytes(item->GetReceivedBytes())
                           : Bytes(item->GetReceivedBytes());
          break;
        }
        case download::DownloadItem::COMPLETE:
          entry.meta = item->GetFileExternallyRemoved()
                           ? u"Removed"
                           : Bytes(item->GetTotalBytes()) + u" · " +
                                 RelativeTime(item->GetStartTime());
          break;
        case download::DownloadItem::CANCELLED:
          entry.meta = u"Cancelled";
          break;
        case download::DownloadItem::INTERRUPTED:
          entry.meta = u"Failed";
          break;
        default:
          break;
      }
      const std::string guid = item->GetGuid();
      entry.open = base::BindRepeating(&LibraryPanel::OpenDownload,
                                       weak_factory_.GetWeakPtr(), guid);
      entry.trailing = base::BindRepeating(&LibraryPanel::ShowDownload,
                                           weak_factory_.GetWeakPtr(), guid);
      entry.trailing_icon = "folder-open";
      entry.trailing_name = u"Show in Finder";
      entries.push_back(std::move(entry));
    }
    // Progress moves on its own.
    if (in_progress && !refresh_.IsRunning()) {
      refresh_.Start(FROM_HERE, base::Seconds(1), this, &LibraryPanel::Reload);
    } else if (!in_progress) {
      refresh_.Stop();
    }
    return entries;
  }

  void OnHistory(history::QueryResults results) {
    std::vector<Entry> entries;
    for (const history::URLResult& result : results) {
      Entry entry;
      entry.title = result.title().empty()
                        ? base::UTF8ToUTF16(result.url().spec())
                        : result.title();
      entry.url = result.url();
      entry.meta = RelativeTime(result.visit_time());
      entry.open = base::BindRepeating(&LibraryPanel::OpenUrl,
                                       weak_factory_.GetWeakPtr(), entry.url);
      entry.trailing = base::BindRepeating(&LibraryPanel::RemoveHistory,
                                           weak_factory_.GetWeakPtr(),
                                           entry.url);
      entry.trailing_icon = "x";
      entry.trailing_name = u"Remove from History";
      entries.push_back(std::move(entry));
    }
    Populate(std::move(entries));
  }

  std::vector<Entry> Bookmarks(const std::u16string& query) {
    std::vector<Entry> entries;
    bookmarks::BookmarkModel* model =
        BookmarkModelFactory::GetForBrowserContext(profile());
    if (!model || !model->loaded()) {
      return entries;
    }
    std::vector<const bookmarks::BookmarkNode*> nodes;
    std::vector<const bookmarks::BookmarkNode*> stack = {model->root_node()};
    while (!stack.empty()) {
      const bookmarks::BookmarkNode* node = stack.back();
      stack.pop_back();
      if (node->is_url()) {
        if (Matches(query, node->GetTitle(),
                    base::UTF8ToUTF16(node->url().spec()))) {
          nodes.push_back(node);
        }
        continue;
      }
      for (const auto& child : node->children()) {
        stack.push_back(child.get());
      }
    }
    std::ranges::sort(nodes, [](const bookmarks::BookmarkNode* a,
                                const bookmarks::BookmarkNode* b) {
      return a->date_added() > b->date_added();
    });
    for (const bookmarks::BookmarkNode* node : nodes) {
      if (entries.size() == kMaxRows) {
        break;
      }
      Entry entry;
      entry.title = node->GetTitle();
      entry.url = node->url();
      entry.open = base::BindRepeating(&LibraryPanel::OpenUrl,
                                       weak_factory_.GetWeakPtr(), entry.url);
      entry.trailing = base::BindRepeating(&LibraryPanel::RemoveBookmark,
                                           weak_factory_.GetWeakPtr(),
                                           entry.url);
      entry.trailing_icon = "x";
      entry.trailing_name = u"Remove bookmark";
      entries.push_back(std::move(entry));
    }
    return entries;
  }

  // Later and the workspace's Archive (5.3, 5.4): pages grouped by the day
  // they were saved or archived, newest first.
  std::vector<Entry> SavedPages(workspace::Container container,
                                const std::u16string& query) {
    const bool later = container == workspace::Container::kLater;
    shown_page_ids_.clear();
    const base::Time now = base::Time::Now();
    const base::Time today = now.LocalMidnight();
    const base::Time yesterday = (today - base::Hours(12)).LocalMidnight();
    const base::Time week =
        (today - base::Days(6) - base::Hours(12)).LocalMidnight();
    const base::Time month = now - base::Days(30);

    enum Bucket { kToday, kYesterday, kThisWeek, kEarlier, kOlder, kBuckets };
    static constexpr const char16_t* kNames[kBuckets] = {
        u"Today", u"Yesterday", u"This Week", u"Earlier", u"Older than 30 days"};
    std::vector<Entry> groups[kBuckets];
    std::vector<std::string> older_ids;
    int shown = 0;
    for (const workspace::Page& page : PagesIn(browser_, container)) {
      shown_page_ids_.push_back(page.id);
      const GURL url(page.url);
      const std::u16string url_text = base::UTF8ToUTF16(page.url);
      const std::u16string title_text = base::UTF8ToUTF16(page.title);
      if (!Matches(query, title_text, url_text)) {
        continue;
      }
      const base::Time time = PageTime(
          later ? page.updated : page.archived.value_or(page.updated));
      Bucket bucket = time >= today       ? kToday
                      : time >= yesterday ? kYesterday
                      : time >= week      ? kThisWeek
                                          : kEarlier;
      if (later && time < month) {
        bucket = kOlder;
        older_ids.push_back(page.id);
      }
      if (++shown > kMaxRows) {
        continue;
      }
      Entry entry;
      entry.title = title_text.empty() ? url_text : title_text;
      entry.url = url;
      std::string domain(url.host());
      if (domain.starts_with("www.")) {
        domain.erase(0, 4);
      }
      entry.meta = (domain.empty() ? std::u16string()
                                   : base::UTF8ToUTF16(domain) + u" · ") +
                   RelativeTime(time);
      entry.open = base::BindRepeating(&LibraryPanel::OpenSaved,
                                       weak_factory_.GetWeakPtr(), page.id);
      entry.trailing = base::BindRepeating(&LibraryPanel::RemoveSaved,
                                           weak_factory_.GetWeakPtr(), page.id);
      entry.trailing_icon = later ? "x" : "trash";
      entry.trailing_name = later ? u"Remove" : u"Delete";
      groups[bucket].push_back(std::move(entry));
    }

    std::vector<Entry> entries;
    for (int bucket = 0; bucket < kBuckets; ++bucket) {
      if (groups[bucket].empty() && !(bucket == kOlder && !older_ids.empty())) {
        continue;
      }
      Entry heading;
      heading.heading = kNames[bucket];
      if (bucket == kOlder) {
        heading.heading += u" (" + base::NumberToString16(older_ids.size()) +
                           u")";
        heading.action = u"Archive All";
        heading.action_run = base::BindRepeating(
            &LibraryPanel::ArchiveAll, weak_factory_.GetWeakPtr(), older_ids);
      }
      entries.push_back(std::move(heading));
      std::ranges::move(groups[bucket], std::back_inserter(entries));
    }
    return entries;
  }

  // Arc's archive: the tabs closed lately (by hand, Clear or auto-archive).
  std::vector<Entry> Archive(const std::u16string& query) {
    std::vector<Entry> entries;
    sessions::TabRestoreService* service =
        TabRestoreServiceFactory::GetForProfile(profile());
    if (!service) {
      return entries;
    }
    for (const auto& item : service->entries()) {
      if (item->type != sessions::tab_restore::TAB) {
        continue;
      }
      const auto& tab = static_cast<const sessions::tab_restore::Tab&>(*item);
      if (tab.navigations.empty()) {
        continue;
      }
      const sessions::SerializedNavigationEntry& nav =
          tab.navigations[tab.normalized_navigation_index()];
      if (!nav.virtual_url().SchemeIsHTTPOrHTTPS() ||
          !Matches(query, nav.title(),
                   base::UTF8ToUTF16(nav.virtual_url().spec()))) {
        continue;
      }
      Entry entry;
      entry.title = nav.title().empty()
                        ? base::UTF8ToUTF16(nav.virtual_url().spec())
                        : nav.title();
      entry.url = nav.virtual_url();
      entry.meta = RelativeTime(tab.timestamp);
      entry.open = base::BindRepeating(&LibraryPanel::Unarchive,
                                       weak_factory_.GetWeakPtr(), item->id,
                                       entry.url);
      entry.trailing = base::BindRepeating(&LibraryPanel::RemoveArchived,
                                           weak_factory_.GetWeakPtr(),
                                           item->id);
      entry.trailing_icon = "x";
      entry.trailing_name = u"Forget";
      entries.push_back(std::move(entry));
    }
    return entries;
  }

  void Populate(std::vector<Entry> entries,
                std::unique_ptr<views::View> header = nullptr) {
    entries_ = std::move(entries);
    list_->RemoveAllChildViews();
    rows_.clear();
    favicon_tracker_.TryCancelAll();
    const bool has_header = header != nullptr;
    if (header) {
      list_->AddChildView(std::move(header));
    }
    if (entries_.empty() && !has_header) {
      auto* empty = list_->AddChildView(
          std::make_unique<views::Label>(InfoOf(section_).empty));
      empty->SetFontList(UiCaptionFont());
      empty->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(12, 10)));
      empty->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      empty->SetEnabledColor(Muted(this));
      empty->SetMultiLine(true);
    }
    favicon::FaviconService* favicons = FaviconServiceFactory::GetForProfile(
        profile(), ServiceAccessType::EXPLICIT_ACCESS);
    for (const Entry& entry : entries_) {
      if (!entry.heading.empty()) {
        list_->AddChildView(std::make_unique<HeadingRow>(
            entry.heading, entry.action, entry.action_run));
        continue;
      }
      LibraryRow* row = list_->AddChildView(std::make_unique<LibraryRow>(entry));
      rows_.push_back(row);
      if (favicons && entry.url.is_valid()) {
        favicons->GetFaviconImageForPageURL(
            entry.url,
            base::BindOnce(&LibraryPanel::OnFavicon,
                           weak_factory_.GetWeakPtr(), rows_.size() - 1),
            &favicon_tracker_);
      }
    }
    list_->InvalidateLayout();
    InvalidateLayout();
    SchedulePaint();
  }

  void OnFavicon(size_t index, const favicon_base::FaviconImageResult& result) {
    if (index < rows_.size() && !result.image.IsEmpty()) {
      rows_[index]->SetFavicon(*result.image.ToImageSkia());
    }
  }

  // Opening anything returns to the tabs.
  void OpenUrl(const GURL& url) {
    BrowserWindowInterface* browser = browser_;
    close_.Run();
    if (url.is_valid()) {
      chrome::AddTabAt(browser, url, IndexForNewTab(browser),
                       /*foreground=*/true);
    }
  }

  // A saved page opens as a tab, back in Recent.
  void OpenSaved(const std::string& page_id) {
    BrowserWindowInterface* browser = browser_;
    close_.Run();
    OpenSavedPage(browser, page_id, /*foreground=*/true);
  }

  // Later: to the Archive. Archive: for good.
  void RemoveSaved(const std::string& page_id) {
    RemoveSavedPage(browser_, page_id);
    PostReload();
  }

  void ArchiveAll(const std::vector<std::string>& page_ids) {
    for (const std::string& id : page_ids) {
      RemoveSavedPage(browser_, id);
    }
    PostReload();
  }

  void Unarchive(SessionID id, const GURL& url) {
    if (sessions::TabRestoreService* service =
            TabRestoreServiceFactory::GetForProfile(profile())) {
      service->RemoveEntryById(id);
    }
    OpenUrl(url);
  }

  void SwitchTo(const std::string& id) {
    BrowserWindowInterface* browser = browser_;
    close_.Run();
    SwitchSpace(browser, id);
  }

  void EditSpace(const std::string& id) { ShowEditSpace(browser_, id, this); }

  download::DownloadItem* DownloadFor(const std::string& guid) {
    content::DownloadManager* manager = profile()->GetDownloadManager();
    return manager ? manager->GetDownloadByGuid(guid) : nullptr;
  }

  void OpenDownload(const std::string& guid) {
    download::DownloadItem* item = DownloadFor(guid);
    if (item && item->GetState() == download::DownloadItem::COMPLETE &&
        !item->GetFileExternallyRemoved()) {
      item->OpenDownload();
    }
  }

  void ShowDownload(const std::string& guid) {
    if (download::DownloadItem* item = DownloadFor(guid)) {
      item->ShowDownloadInShell();
    }
  }

  void RemoveHistory(const GURL& url) {
    if (history::HistoryService* history =
            HistoryServiceFactory::GetForProfile(
                profile(), ServiceAccessType::EXPLICIT_ACCESS)) {
      history->DeleteURLs({url});
    }
    PostReload();
  }

  void RemoveBookmark(const GURL& url) {
    if (bookmarks::BookmarkModel* model =
            BookmarkModelFactory::GetForBrowserContext(profile())) {
      bookmarks::RemoveAllBookmarks(model, url, FROM_HERE);
    }
    PostReload();
  }

  void RemoveArchived(SessionID id) {
    if (sessions::TabRestoreService* service =
            TabRestoreServiceFactory::GetForProfile(profile())) {
      service->RemoveEntryById(id);
    }
    PostReload();
  }

  void ClearHistory() {
    history::HistoryService* history = HistoryServiceFactory::GetForProfile(
        profile(), ServiceAccessType::EXPLICIT_ACCESS);
    if (!history) {
      return;
    }
    history->ExpireHistoryBetween(
        {}, std::nullopt, base::Time(), base::Time::Max(),
        /*user_initiated=*/true,
        base::BindOnce(&LibraryPanel::Reload, weak_factory_.GetWeakPtr()),
        &tracker_);
    ShowToast(browser_, u"Cleared browsing history", "history");
  }

  // The row asking is still on the stack.
  void PostReload() {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&LibraryPanel::Reload, weak_factory_.GetWeakPtr()));
  }

  raw_ptr<BrowserWindowInterface> browser_;
  base::RepeatingClosure close_;
  Section section_ = Section::kHistory;
  bool open_ = false;
  std::vector<std::string> shown_page_ids_;  // Later or Archive, as listed.
  base::CallbackListSubscription workspace_subscription_;
  raw_ptr<views::Label> title_ = nullptr;
  std::vector<raw_ptr<SectionButton>> section_buttons_;
  raw_ptr<SearchField> search_ = nullptr;
  raw_ptr<views::ScrollView> scroll_ = nullptr;
  raw_ptr<views::View> list_ = nullptr;
  raw_ptr<views::Label> promise_ = nullptr;
  uint64_t rewind_generation_ = 0;
  std::optional<RewindPoint> selected_point_;
  std::optional<RewindPreview> preview_;
  raw_ptr<TextLink> clear_ = nullptr;
  std::vector<Entry> entries_;
  std::vector<raw_ptr<LibraryRow>> rows_;
  base::RepeatingTimer refresh_;
  base::CancelableTaskTracker tracker_;
  base::CancelableTaskTracker favicon_tracker_;
  base::WeakPtrFactory<LibraryPanel> weak_factory_{this};
};

BEGIN_METADATA(LibraryPanel)
END_METADATA

}  // namespace

std::unique_ptr<views::View> CreateLibraryPanel(BrowserWindowInterface* browser,
                                                base::RepeatingClosure close) {
  return std::make_unique<LibraryPanel>(browser, std::move(close));
}

void OpenLibraryPanel(views::View* panel) {
  if (auto* library = views::AsViewClass<LibraryPanel>(panel)) {
    library->Open();
  }
}

void CloseLibraryPanel(views::View* panel) {
  if (auto* library = views::AsViewClass<LibraryPanel>(panel)) {
    library->Close();
  }
}

void ToggleLibrary(BrowserWindowInterface* browser) {
  ToggleSidebarLibrary(browser);
}

void ShowLibrarySection(BrowserWindowInterface* browser,
                        std::string_view section) {
  static constexpr std::pair<std::string_view, Section> kNamed[] = {
      {"spaces", Section::kSpaces},       {"downloads", Section::kDownloads},
      {"history", Section::kHistory},     {"bookmarks", Section::kBookmarks},
      {"later", Section::kLater},         {"archive", Section::kArchive},
      {"rewind", Section::kRewind}};
  const auto named = std::ranges::find(kNamed, section, &std::pair<std::string_view, Section>::first);
  if (named == std::end(kNamed)) {
    return;
  }
  // Open already: switch it. Otherwise the panel takes the section when the
  // sidebar's toggle opens it.
  auto panel = Panels().find(browser);
  if (panel != Panels().end() && panel->second->is_open()) {
    panel->second->Reveal(named->second);
    return;
  }
  PendingSections()[browser] = named->second;
  ToggleSidebarLibrary(browser);
  PendingSections().erase(browser);
}

}  // namespace mori

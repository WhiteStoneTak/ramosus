// Restrained navy chrome with translucent controls and cyan focus accents.
// Light mode retains Mori's original neutral palette.

#include "chrome/browser/ui/views/mori/mori_color_mixer.h"
#include "chrome/browser/ui/views/mori/mori_style.h"

#include "chrome/browser/ui/color/chrome_color_id.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/color/color_id.h"
#include "ui/color/color_mixer.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_recipe.h"

namespace mori {
namespace {

// The sidebar's surfaces are translucent, as in Mori, so the theme's
// gradient wash shows through them; over the plain window they come out as
// the greys Zen uses.
struct Palette {
  SkColor window;    // Sidebar, toolbar and the margin around the page.
  SkColor selected;  // The active tab.
  SkColor hover;     // A hovered tab.
  SkColor tile;      // A favorite at rest.
  SkColor field;     // The address field.
  SkColor field_hover;
  SkColor popover;  // Command bar and suggestion lists.
  SkColor card;     // An empty page (the new tab page).
  SkColor foreground;
  SkColor foreground_dim;
  SkColor menu;  // Menus (Zen's #1f1f1f / #f4f4f4).
  SkColor menu_border;
  SkColor menu_hover;
  SkColor menu_separator;
  SkColor menu_icon;
  SkColor menu_secondary;
};

constexpr Palette kDark = {
    .window = material::kInk,
    // Mori: white at 17% (selected), 7% (hover), 12% (pill and tiles).
    .selected = SkColorSetA(SK_ColorWHITE, 0x2B),
    .hover = SkColorSetA(SK_ColorWHITE, 0x12),
    .tile = SkColorSetA(SK_ColorWHITE, 0x1F),
    .field = SkColorSetA(SK_ColorWHITE, 0x1F),
    .field_hover = SkColorSetA(SK_ColorWHITE, 0x2B),
    .popover = material::kSurface,
    .card = material::kSurface,
    .foreground = material::kText,
    .foreground_dim = material::kMuted,
    .menu = material::kSurface,
    .menu_border = kSurfaceEdgeDark,
    .menu_hover = SkColorSetRGB(0x27, 0x34, 0x49),
    .menu_separator = SkColorSetRGB(0x2B, 0x38, 0x4D),
    .menu_icon = material::kMuted,
    .menu_secondary = material::kMuted,
};

constexpr Palette kLight = {
    .window = SkColorSetRGB(0xE9, 0xE9, 0xE9),
    // Mori: white at 72% (selected), black at 5% (hover), 7% (pill and
    // tiles).
    .selected = SkColorSetA(SK_ColorWHITE, 0xB8),
    .hover = SkColorSetA(SK_ColorBLACK, 0x0D),
    .tile = SkColorSetA(SK_ColorBLACK, 0x12),
    .field = SkColorSetA(SK_ColorBLACK, 0x12),
    .field_hover = SkColorSetA(SK_ColorBLACK, 0x1A),
    .popover = SkColorSetRGB(0xFB, 0xFB, 0xFB),
    .card = SkColorSetRGB(0xFB, 0xFB, 0xFB),
    .foreground = SkColorSetRGB(0x1D, 0x1F, 0x22),
    .foreground_dim = SkColorSetRGB(0x5A, 0x5C, 0x5E),
    .menu = SkColorSetRGB(0xF4, 0xF4, 0xF4),
    .menu_border = SkColorSetRGB(0xC5, 0xC5, 0xC6),
    .menu_hover = SkColorSetRGB(0xE3, 0xE3, 0xE3),
    .menu_separator = SkColorSetRGB(0xE0, 0xE0, 0xE0),
    .menu_icon = SkColorSetRGB(0x76, 0x77, 0x79),
    .menu_secondary = SkColorSetRGB(0x6B, 0x6D, 0x6F),
};

}  // namespace

void AddMoriColorMixer(ui::ColorProvider* provider,
                       const ui::ColorProviderKey& key) {
  if (key.custom_theme || key.system_theme != ui::SystemTheme::kDefault) {
    return;
  }
  const bool dark = key.color_mode == ui::ColorProviderKey::ColorMode::kDark;
  const Palette& p = dark ? kDark : kLight;
  ui::ColorMixer& mixer = provider->AddMixer();

  // One surface for the window chrome.
  mixer[ui::kColorFrameActive] = {p.window};
  mixer[ui::kColorFrameInactive] = {p.window};
  mixer[kColorToolbar] = {p.window};
  mixer[kColorToolbarContentAreaSeparator] = {SK_ColorTRANSPARENT};
  mixer[kColorToolbarSeparator] = {SK_ColorTRANSPARENT};
  mixer[kColorTabDividerFrameActive] = {SK_ColorTRANSPARENT};
  mixer[kColorTabDividerFrameInactive] = {SK_ColorTRANSPARENT};
  // The sidebar's trailing outline.
  mixer[kColorVerticalTabStripShadow] = {SK_ColorTRANSPARENT};

  // Menus.
  mixer[ui::kColorMenuBackground] = {p.menu};
  mixer[ui::kColorMenuBorder] = {p.menu_border};
  mixer[ui::kColorMenuItemBackgroundSelected] = {p.menu_hover};
  mixer[ui::kColorMenuItemBackgroundHighlighted] = {p.menu_hover};
  mixer[ui::kColorMenuSelectionBackground] = {p.menu_hover};
  mixer[ui::kColorMenuItemForeground] = {p.foreground};
  mixer[ui::kColorMenuItemForegroundSelected] = {p.foreground};
  mixer[ui::kColorMenuItemForegroundHighlighted] = {p.foreground};
  mixer[ui::kColorMenuItemForegroundSecondary] = {p.menu_secondary};
  mixer[ui::kColorMenuSeparator] = {p.menu_separator};
  // Separators elsewhere too (Chromium tints them with the accent).
  mixer[ui::kColorSeparator] = {p.menu_separator};
  mixer[ui::kColorMenuIcon] = {p.menu_icon};

  // Chrome sits on the tinted wash, not just p.window. Use the text
  // foreground for enabled icons. Disabled ones are the foreground at 40%
  // (Zen and Firefox's disabled opacity): visible on any wash, yet clearly
  // apart from enabled ones. Unfocused windows dim theirs less.
  mixer[kColorToolbarButtonIcon] = {p.foreground};
  mixer[kColorToolbarButtonIconDefault] = {p.foreground};
  mixer[kColorToolbarButtonIconHovered] = {p.foreground};
  mixer[kColorToolbarButtonIconPressed] = {p.foreground};
  mixer[kColorToolbarButtonIconInactive] = {p.foreground_dim};
  mixer[kColorToolbarButtonIconDisabled] = {SkColorSetA(p.foreground, 0x66)};

  // Tabs. Like Arc, only the active and hovered tabs get a fill.
  mixer[kColorTabBackgroundInactiveFrameActive] = {p.tile};
  mixer[kColorTabBackgroundInactiveFrameInactive] = {p.tile};
  mixer[kColorTabBackgroundSelectedFrameActive] = {p.hover};
  mixer[kColorTabBackgroundSelectedFrameInactive] = {p.hover};
  mixer[kColorTabBackgroundSelectedHoverFrameActive] = {p.hover};
  mixer[kColorTabBackgroundSelectedHoverFrameInactive] = {p.hover};
  mixer[kColorNewTabButtonCRBackgroundFrameActive] = {p.window};
  mixer[kColorNewTabButtonCRBackgroundFrameInactive] = {p.window};
  mixer[kColorTabBackgroundActiveFrameActive] = {p.selected};
  mixer[kColorTabBackgroundActiveFrameInactive] = {p.selected};
  mixer[kColorTabBackgroundInactiveHoverFrameActive] = {p.hover};
  mixer[kColorTabBackgroundInactiveHoverFrameInactive] = {p.hover};
  mixer[kColorTabForegroundActiveFrameActive] = {p.foreground};
  mixer[kColorTabForegroundActiveFrameInactive] = {p.foreground};
  mixer[kColorTabForegroundInactiveFrameActive] = {p.foreground};
  mixer[kColorTabForegroundInactiveFrameInactive] = {p.foreground};

  mixer[kColorNewTabPageBackground] = {p.card};

  // Chromium's bubbles and dialogs (permission prompts, "Restore pages?")
  // on Mori's menu surface, with Mori's blue for the main button, links
  // and focus.
  const SkColor primary = dark ? kPrimaryDark : kPrimaryLight;
  mixer[ui::kColorAccent] = {primary};
  mixer[ui::kColorBubbleBackground] = {p.menu};
  mixer[ui::kColorBubbleBorder] = {p.menu_border};
  mixer[ui::kColorDialogBackground] = {p.menu};
  mixer[ui::kColorButtonBackgroundProminent] = {primary};
  mixer[ui::kColorButtonBackgroundProminentFocused] = {primary};
  mixer[ui::kColorButtonForegroundProminent] = {SK_ColorWHITE};
  mixer[ui::kColorButtonBackgroundTonal] = {p.field};
  mixer[ui::kColorButtonForegroundTonal] = {p.foreground};
  mixer[ui::kColorButtonBorder] = {p.menu_border};
  const SkColor accent = dark ? material::kCyan : primary;
  mixer[ui::kColorFocusableBorderFocused] = {accent};
  mixer[ui::kColorLinkForeground] = {accent};

  // Infobars ("Klein started debugging this browser") are part of the
  // window above the page card, not a white band across it.
  mixer[kColorInfoBarBackground] = {SK_ColorTRANSPARENT};
  mixer[kColorInfoBarForeground] = {p.foreground};
  mixer[kColorInfoBarButtonIcon] = {p.menu_icon};
  mixer[kColorInfoBarButtonIconHovered] = {p.foreground};
  mixer[kColorInfoBarButtonIconDisabled] = {SkColorSetA(p.foreground, 0x66)};

  // Address field and suggestions.
  // The site icon sits in the pill without Chromium's round chip.
  // The chip sits on the field, which is translucent; a second coat of it
  // would show.
  mixer[kColorOmniboxIconBackground] = {SK_ColorTRANSPARENT};
  mixer[kColorOmniboxIconBackgroundTonal] = {SK_ColorTRANSPARENT};
  mixer[kColorOmniboxIconForeground] = {p.foreground};
  mixer[kColorOmniboxIconForegroundTonal] = {p.foreground};
  mixer[kColorLocationBarBackground] = {p.field};
  mixer[kColorLocationBarBackgroundHovered] = {p.field_hover};
  mixer[kColorOmniboxResultsBackground] = {p.popover};
  mixer[kColorOmniboxResultsBackgroundSelected] = {p.selected};
  mixer[kColorOmniboxText] = {p.foreground};
  mixer[kColorOmniboxResultsTextDimmed] = {p.foreground_dim};
}

}  // namespace mori

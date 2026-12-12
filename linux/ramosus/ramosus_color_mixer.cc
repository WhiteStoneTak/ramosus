// Restrained navy chrome with translucent controls and cyan focus accents.
// Light mode retains Mori's original neutral palette.

#include "chrome/browser/ui/views/ramosus/ramosus_color_mixer.h"
#include "chrome/browser/ui/views/ramosus/ramosus_style.h"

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
    // The film's ground where its silk is quiet (ramosus_film.cc); the silk
    // itself is painted over it.
    .window = SkColorSetRGB(0x07, 0x0A, 0x14),
    // Glass on the film: white at 15% for the lens's fallback, 6% hovered,
    // 6.5% for favorites at rest and 7.5% for the address field.
    .selected = SkColorSetA(SK_ColorWHITE, 0x27),
    .hover = SkColorSetA(SK_ColorWHITE, 0x0F),
    .tile = SkColorSetA(SK_ColorWHITE, 0x11),
    .field = SkColorSetA(SK_ColorWHITE, 0x13),
    .field_hover = SkColorSetA(SK_ColorWHITE, 0x1D),
    .popover = SkColorSetRGB(0x11, 0x15, 0x24),
    .card = SkColorSetRGB(0x11, 0x15, 0x24),
    .foreground = SkColorSetRGB(0xF2, 0xF4, 0xF8),
    .foreground_dim = SkColorSetRGB(0x9A, 0xA3, 0xB5),
    .menu = SkColorSetRGB(0x13, 0x17, 0x27),
    .menu_border = SkColorSetRGB(0x2A, 0x31, 0x4A),
    .menu_hover = SkColorSetRGB(0x22, 0x28, 0x3D),
    .menu_separator = SkColorSetRGB(0x23, 0x29, 0x3E),
    .menu_icon = SkColorSetRGB(0x9A, 0xA3, 0xB5),
    .menu_secondary = SkColorSetRGB(0x9A, 0xA3, 0xB5),
};

constexpr Palette kLight = {
    // Pearl: the day film's ground.
    .window = SkColorSetRGB(0xEB, 0xEA, 0xF1),
    // Clear glass on pearl: white at 92% for the lens's fallback, a faint
    // shade hovered, half-clear white for favorites and the field.
    .selected = SkColorSetA(SK_ColorWHITE, 0xEB),
    .hover = SkColorSetA(SkColorSetRGB(0x1E, 0x19, 0x3C), 0x0C),
    .tile = SkColorSetA(SK_ColorWHITE, 0x80),
    .field = SkColorSetA(SK_ColorWHITE, 0x8C),
    .field_hover = SkColorSetA(SK_ColorWHITE, 0xB8),
    .popover = SkColorSetRGB(0xFB, 0xFB, 0xFD),
    .card = SkColorSetRGB(0xFB, 0xFB, 0xFD),
    .foreground = SkColorSetRGB(0x1C, 0x1E, 0x24),
    .foreground_dim = SkColorSetRGB(0x6A, 0x6E, 0x7A),
    .menu = SkColorSetRGB(0xFA, 0xFA, 0xFC),
    .menu_border = SkColorSetRGB(0xD9, 0xD8, 0xE2),
    .menu_hover = SkColorSetRGB(0xEC, 0xEB, 0xF3),
    .menu_separator = SkColorSetRGB(0xE4, 0xE3, 0xEC),
    .menu_icon = SkColorSetRGB(0x70, 0x73, 0x80),
    .menu_secondary = SkColorSetRGB(0x6A, 0x6E, 0x7A),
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

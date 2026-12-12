// Mori's shared look for its own panels (command bar, assistant, library,
// settings, cheatsheet, popovers): text and accent colours for the current
// theme, and the corner radii every surface picks from.
//
// The colours match Mori's palette in ramosus_color_mixer.cc.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STYLE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STYLE_H_

#include "chrome/browser/ui/views/ramosus/ramosus_material.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/color_utils.h"
#include "ui/views/view.h"

namespace mori {

// Filled controls retain their blue: existing panels use white labels on it.
// The lighter cyan accent is reserved for focus, links and outlines.
inline constexpr SkColor kPrimaryLight = SkColorSetRGB(0x29, 0x8E, 0xCD);
inline constexpr SkColor kPrimaryDark = SkColorSetRGB(0x48, 0x95, 0xCA);
inline constexpr SkColor kSurfaceEdgeDark = SkColorSetRGB(0x2A, 0x31, 0x4A);

// Corner radii, smallest to largest.
// Key caps, chips and small badges.
inline constexpr float kRadiusChip = 4;
// Buttons, segmented controls, menu items (Zen's toolbar buttons).
inline constexpr float kRadiusControl = 6;
// Sidebar rows, list rows and tiles.
inline constexpr float kRadiusRow = 8;
// Menus, popovers, the tab switcher and the library.
inline constexpr float kRadiusPopover = 12;
// The command bar, Zen's floating URL bar.
inline constexpr float kRadiusLauncher = 15;

// Whether `view` is drawn in Mori's dark theme.
inline bool IsDark(const views::View* view) {
  return view->GetColorProvider() &&
         color_utils::IsDark(
             view->GetColorProvider()->GetColor(ui::kColorFrameActive));
}

// Text and icons.
inline SkColor Foreground(const views::View* view, SkAlpha alpha = 0xFF) {
  return SkColorSetA(
      IsDark(view) ? material::kText : SkColorSetRGB(0x1C, 0x1E, 0x24), alpha);
}

// Secondary text.
inline SkColor Muted(const views::View* view) {
  return IsDark(view) ? SkColorSetRGB(0x9A, 0xA3, 0xB5)
                      : SkColorSetRGB(0x6A, 0x6E, 0x7A);
}

// Floating surfaces: the chrome's menus and popovers (ramosus_color_mixer.cc).
inline SkColor Surface(const views::View* view) {
  return IsDark(view) ? SkColorSetRGB(0x13, 0x17, 0x27)
                      : SkColorSetRGB(0xFA, 0xFA, 0xFC);
}

inline SkColor SurfaceEdge(const views::View* view) {
  return IsDark(view) ? kSurfaceEdgeDark : SkColorSetRGB(0xD9, 0xD8, 0xE2);
}

// Selection, switches and primary buttons.
inline SkColor Primary(const views::View* view) {
  return IsDark(view) ? kPrimaryDark : kPrimaryLight;
}

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STYLE_H_

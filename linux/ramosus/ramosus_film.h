// The film: Ramosus's chrome material, continuous with the welcome.
//
// The window's ground (the sidebar, its toolbar and the margin around the
// page) is one sheet of silk lit from the upper left: dark holographic silk at
// night, pearl by day, coloured by the same thin-film palette as the welcome,
// so a theme recolours both. Everything set into it is glass
// (ramosus_glass.h), which bends light into a spectral rim where it turns.
//
// The silk is computed once per palette and appearance, off the UI thread,
// into a small bitmap that is smoothed up over the window; a new theme or
// appearance cross-fades into place.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_FILM_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_FILM_H_

#include <array>

#include "chrome/browser/ui/views/ramosus/ramosus_themes.h"
#include "third_party/skia/include/core/SkColor.h"

class BrowserView;
class BrowserWindowInterface;
class SkPath;

namespace gfx {
class Canvas;
}

namespace views {
class View;
}

namespace mori::film {

// The four colours a thin film runs through (the welcome's Film).
using Palette = std::array<SkColor4f, 4>;

// The light `browser`'s window is in: the shown Space's own, else the
// profile's theme, else none (the default film).
ThemeColors LightFor(BrowserWindowInterface* browser);

// `browser`'s palette: its light's, else the welcome's default film.
Palette PaletteFor(BrowserWindowInterface* browser);

// The palette of a theme gradient (none: the default film).
Palette PaletteForLight(const ThemeColors& light);

// The film's colour at `t` (cyclic, one turn per unit).
SkColor4f At(const Palette& palette, float t);

// Paints the ground under `view`, aligned to `browser_view` so every chrome
// surface shows one continuous sheet, and the page card's soft shadow.
// Returns false (painting nothing) when the window isn't a normal browser
// window; the caller then keeps Chromium's own background.
bool PaintGround(gfx::Canvas* canvas,
                 const views::View* view,
                 const BrowserView* browser_view);

// Light dispersed along the inside of `path`'s edge: cool where the shape
// begins, warm where it ends and nearly clear between, as at the turning
// edges of the glass ribbon. Works in pixel or DIP canvases; the line is
// about 1.5 device pixels wide. `strength` scales its opacity.
void PaintSpectralRim(gfx::Canvas* canvas,
                      const SkPath& path,
                      bool dark,
                      float strength);

}  // namespace mori::film

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_FILM_H_

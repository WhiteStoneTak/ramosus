// Glass on the film (ramosus_film.h): a clear fill, a fine rim where the glass
// meets the film, light along its top and, where the glass turns, the
// colours of the light it bends (the reference glass ribbon). Three
// materials:
//
// - kRaised: a capsule of glass standing on the sidebar (popover chips);
// - kInset: a control set into the sidebar (the address field, favorites),
//   whose fill its owner paints; only the rim and light are added;
// - kLens: the selected tab (and the shown Space), a lens of clearer glass
//   with a spectral rim.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_GLASS_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_GLASS_H_

class SkPath;

namespace gfx {
class RectF;
}

namespace gfx {
class Canvas;
}

namespace views {
class View;
}

namespace mori {

enum class Glass { kRaised, kInset, kLens };

// Paints `glass` in `path`, which is in `canvas`'s current coordinates.
// `dark` picks the dark-mode values.
void PaintGlass(gfx::Canvas* canvas, const SkPath& path, Glass glass,
                bool dark);

// PaintGlass for a rounded rect in `canvas`'s DIPs (Zen's smooth corners),
// drawn in device pixels so its rims are as fine as the tab rows'.
void PaintGlassRect(gfx::Canvas* canvas,
                    const gfx::RectF& bounds,
                    float radius,
                    Glass glass,
                    bool dark);

// Whether `view` is drawn in dark mode (Mori's palette: light text).
bool IsDarkChrome(const views::View* view);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_GLASS_H_

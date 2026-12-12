// Original Ramosus material palette. Dramatic in welcome; restrained in chrome.
#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_MATERIAL_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_MATERIAL_H_

#include "base/time/time.h"
#include "third_party/skia/include/core/SkColor.h"

namespace mori::material {
inline constexpr SkColor kInk = SkColorSetRGB(0x08, 0x0F, 0x20);
inline constexpr SkColor kSurface = SkColorSetRGB(0x13, 0x1E, 0x32);
inline constexpr SkColor kText = SkColorSetRGB(0xF2, 0xF5, 0xFA);
inline constexpr SkColor kMuted = SkColorSetRGB(0xA4, 0xB3, 0xC8);
inline constexpr SkColor kCyan = SkColorSetRGB(0x73, 0xE2, 0xDB);
inline constexpr SkColor kViolet = SkColorSetRGB(0x84, 0x79, 0xDF);
inline constexpr SkColor kPink = SkColorSetRGB(0xD8, 0x7F, 0xAF);
inline constexpr SkColor kGold = SkColorSetRGB(0xEF, 0xC9, 0x95);
inline constexpr auto kMotionQuick = base::Milliseconds(140);
inline constexpr auto kMotionPanel = base::Milliseconds(240);
inline constexpr auto kMotionScene = base::Milliseconds(680);
inline constexpr auto kMotionStagger = base::Milliseconds(72);
inline constexpr auto kMotionAmbient = base::Seconds(9);
}  // namespace mori::material

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_MATERIAL_H_

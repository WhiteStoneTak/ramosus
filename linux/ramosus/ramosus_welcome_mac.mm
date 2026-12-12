// The welcome's display serif on macOS: the system's own serif design
// (New York), reached through NSFontDescriptor because it has no public
// family name.

#include "chrome/browser/ui/views/ramosus/ramosus_welcome_light.h"

#import <AppKit/AppKit.h>

#include "base/apple/bridging.h"

namespace mori::welcome {

namespace {

NSFontWeight NativeWeight(gfx::Font::Weight weight) {
  switch (weight) {
    case gfx::Font::Weight::THIN:
      return NSFontWeightThin;
    case gfx::Font::Weight::EXTRA_LIGHT:
      return NSFontWeightUltraLight;
    case gfx::Font::Weight::LIGHT:
      return NSFontWeightLight;
    case gfx::Font::Weight::MEDIUM:
      return NSFontWeightMedium;
    case gfx::Font::Weight::SEMIBOLD:
      return NSFontWeightSemibold;
    case gfx::Font::Weight::BOLD:
      return NSFontWeightBold;
    case gfx::Font::Weight::EXTRA_BOLD:
      return NSFontWeightHeavy;
    case gfx::Font::Weight::BLACK:
      return NSFontWeightBlack;
    default:
      return NSFontWeightRegular;
  }
}

}  // namespace

gfx::FontList SerifFont(int size, gfx::Font::Weight weight) {
  NSFont* system = [NSFont systemFontOfSize:size weight:NativeWeight(weight)];
  NSFontDescriptor* serif = [system.fontDescriptor
      fontDescriptorWithDesign:NSFontDescriptorSystemDesignSerif];
  NSFont* font = serif ? [NSFont fontWithDescriptor:serif size:size] : nil;
  if (!font) {
    return gfx::FontList(gfx::Font("Georgia", size)).DeriveWithWeight(weight);
  }
  return gfx::FontList(gfx::Font(base::apple::NSToCFPtrCast(font)));
}

}  // namespace mori::welcome

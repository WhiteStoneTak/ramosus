// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_app_icon.h"

#import <AppKit/AppKit.h>

#include "ui/gfx/image/image_skia_util_mac.h"

namespace mori {

// NSApp's icon is the bundle's (RamosusMaterial, set by mac/brand-app.sh).
gfx::ImageSkia AppIconImage(int size) {
  NSImage* icon = NSApp.applicationIconImage;
  if (!icon) {
    return gfx::ImageSkia();
  }
  return gfx::ImageSkiaFromResizedNSImage(icon, NSMakeSize(size, size));
}

}  // namespace mori

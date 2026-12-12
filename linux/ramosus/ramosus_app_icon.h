// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The app's own icon, for places that show Ramosus itself (Settings > About,
// the empty window), so they always match the Dock and Finder.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_APP_ICON_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_APP_ICON_H_

#include "ui/gfx/image/image_skia.h"

namespace mori {

// At `size` DIP square; empty where the platform has no app icon to give
// (callers draw their fallback).
gfx::ImageSkia AppIconImage(int size);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_APP_ICON_H_

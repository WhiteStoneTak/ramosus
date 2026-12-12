// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// No in-app updater outside macOS yet (ramosus_updater_mac.mm).

#include "chrome/browser/ui/views/ramosus/ramosus_updater.h"

namespace mori {

bool UpdaterAvailable() {
  return false;
}

void StartUpdater() {}

void CheckForUpdates() {}

bool UpdatesCheckedAutomatically() {
  return false;
}

void SetUpdatesCheckedAutomatically(bool on) {}

}  // namespace mori

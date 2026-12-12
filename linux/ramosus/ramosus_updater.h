// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// In-app updates (docs/ramosus/UPDATER.md). On macOS, Sparkle: embedded in
// the app by the packaging step and loaded at run time, so the browser does
// not link it. Off unless the app's Info.plist names a feed (SUFeedURL) and
// the key that signs its updates (SUPublicEDKey); elsewhere, always off.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_UPDATER_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_UPDATER_H_

namespace mori {

// The feed and key are configured and Sparkle loaded.
bool UpdaterAvailable();

// Once per launch (later calls do nothing): starts Sparkle, which checks on
// its own schedule when automatic checks are on, and adds "Check for
// Updates…" to the app menu.
void StartUpdater();

// Checks now and shows Sparkle's window with the result.
void CheckForUpdates();

bool UpdatesCheckedAutomatically();
void SetUpdatesCheckedAutomatically(bool on);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_UPDATER_H_

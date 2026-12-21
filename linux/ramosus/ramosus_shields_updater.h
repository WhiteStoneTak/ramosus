// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHIELDS_UPDATER_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHIELDS_UPDATER_H_

namespace mori {

// Keeps Shields' filter lists current (docs/ramosus/SHIELDS_PLAN.md, S3).
// Once per process, a couple of minutes after the first tab and then daily:
// each list is downloaded again from the address in its manifest (no
// cookies, HTTPS only, at most 16 MB, conditional requests where the list is
// one file) and checked (ramosus_shields_core.h CheckDownloadedList); lists
// that fail keep their previous text. The new set is staged, an engine is
// compiled from it and must still block a known ad and pass a first-party
// script, and only then does it replace the current set, which is kept as
// the one to go back to if the new one does not see two start-ups through
// (ShieldsEngine::ConfirmLists). Off while Shields is off.
void StartShieldsListUpdates();

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHIELDS_UPDATER_H_

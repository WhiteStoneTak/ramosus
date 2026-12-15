// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The "make Ramosus your default browser" question, in Ramosus's own glass
// card instead of Chromium's info bar (owner, 2026-12-15: the prompts "look
// too much like official Chromium"). Chromium still decides when to ask
// (DefaultBrowserPromptManager: not default, not declined too often, no
// policy); patch 0017 hands the asking to ShowDefaultBrowserCard().

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_DEFAULT_BROWSER_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_DEFAULT_BROWSER_H_

namespace mori {

// Shows the card in the most recently active normal window. False when there
// is no such window (Chromium's own surfaces are used then).
bool ShowDefaultBrowserCard();

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_DEFAULT_BROWSER_H_

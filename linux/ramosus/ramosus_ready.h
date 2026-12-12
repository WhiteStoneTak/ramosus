// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_READY_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_READY_H_

#include <string>
#include <vector>

#include "chrome/browser/ui/views/ramosus/ramosus_workspace_core.h"

class BrowserWindowInterface;
class Profile;

// Ready (docs/ramosus/NEXT_GEN_SPEC.md 11.2, RamosusReflex, no language
// model): pauses and resumes are noted on this Mac (while learning is on),
// and the Resume shelf follows the Ready order once replaying them shows it
// is right clearly more often than "most recently paused".
namespace mori {

bool ReflexOn(Profile* profile);
void NoteActivityPaused(BrowserWindowInterface* browser,
                        const std::string& activity_id);
void NoteActivityResumed(BrowserWindowInterface* browser,
                         const std::string& activity_id);
// The shelf's Activities, reordered by Ready when it has earned it.
std::vector<workspace::Activity> OrderForShelf(
    BrowserWindowInterface* browser,
    std::vector<workspace::Activity> paused);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_READY_H_

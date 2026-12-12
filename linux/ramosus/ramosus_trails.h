// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_TRAILS_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_TRAILS_H_

#include <optional>
#include <string>
#include <vector>

#include "url/gurl.h"

class BrowserWindowInterface;
class Profile;

namespace content {
class WebContents;
}

// Trails (docs/ramosus/NEXT_GEN_SPEC.md 9.3, experiment RamosusTrails):
// pages used one after another in a window strengthen a way between them;
// the command bar offers the strongest ways from the current page. Learned
// on this Mac only, and only while "Learn from how I use Ramosus" is on.
namespace mori {

bool TrailsOn(Profile* profile);
// A tab stayed selected for a second (page binding's dwell).
void NoteTrailUse(BrowserWindowInterface* browser,
                  content::WebContents* contents);
// Up to three places people go from `current`, strongest first.
std::vector<GURL> TrailSuggestions(BrowserWindowInterface* browser,
                                   const GURL& current);
// The Later page (with no tab) that a trail suggestion leads to, so the
// command bar reopens it with its history instead of loading the address.
std::optional<std::string> SavedPageForTrail(BrowserWindowInterface* browser,
                                             const GURL& url);
// "Forget Learned Routes and Suggestions": trails, suggestion counts and
// Keep days (D-06).
void ForgetLearning(BrowserWindowInterface* browser);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_TRAILS_H_

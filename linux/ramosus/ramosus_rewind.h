// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_REWIND_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_REWIND_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"

class BrowserWindowInterface;

// Rewind (docs/ramosus/NEXT_GEN_SPEC.md 8): the window's Space as it was at
// a checkpoint, compared with now, and three ways back. None of them closes
// a tab the person has open. The UI (the Library's Rewind section) calls
// these.
namespace mori {

struct RewindPoint {
  std::string id;
  int64_t at = 0;  // microseconds since the Windows epoch
  int reason = 0;
  std::string label;
  bool keep = false;
  std::string body_hash;
};

// The window's Space's checkpoints, newest first.
void ListRewindPoints(
    BrowserWindowInterface* browser,
    base::OnceCallback<void(std::vector<RewindPoint>)> done);

struct RewindPage {
  std::string id;
  std::string title;
  std::string url;
  std::string where;  // "Today", "Later", an Activity's name, …
};
struct RewindPreview {
  std::vector<RewindPage> gone;   // then, not now
  std::vector<RewindPage> added;  // now, not then
  std::vector<RewindPage> moved;  // in another place now
};
void PreviewRewindPoint(
    BrowserWindowInterface* browser,
    const RewindPoint& point,
    base::OnceCallback<void(std::optional<RewindPreview>)> done);

// The default: the point's pages (only `activity_id`'s when given) become a
// new Activity, which opens. The current structure is left as it is.
void OpenRewindPointAsActivity(BrowserWindowInterface* browser,
                               const RewindPoint& point,
                               const std::string& activity_id = {});
// After a confirmation and a before_restore checkpoint: Activities, Today
// and Later go back to the point. Open tabs stay open (in Today); pages
// with no tab that the point did not have go to the Archive.
void PromptRestoreRewindPointHere(BrowserWindowInterface* browser,
                                  const RewindPoint& point);
// Only these pages (ids from the preview's `gone`) come back.
void RestoreRewindPages(BrowserWindowInterface* browser,
                        const RewindPoint& point,
                        const std::vector<std::string>& page_ids);
void KeepRewindPoint(BrowserWindowInterface* browser,
                     const RewindPoint& point,
                     bool keep);

// NG-RWD-04: always shown under the list.
inline constexpr char16_t kRewindPromise[] =
    u"Rewind brings back pages, their back and forward history, Activities, "
    u"folders' places and layouts. It can't bring back what you typed into "
    u"a page, or where a video or a page's own state was.";

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_REWIND_H_

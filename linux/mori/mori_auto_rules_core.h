// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Automatic rules (docs/ramosus/NEXT_GEN_SPEC.md 6.8): the decisions, as pure
// functions of the workspace model and the time, so each rule is unit tested
// (tests/mori_auto_rules_test.cc). The browser side (mori_auto_rules.cc)
// gathers the inputs, applies the result and shows it with an Undo.
//
// Times are int64 microseconds, as in mori_workspace_core.h.

#ifndef CHROME_BROWSER_UI_VIEWS_MORI_MORI_AUTO_RULES_CORE_H_
#define CHROME_BROWSER_UI_VIEWS_MORI_MORI_AUTO_RULES_CORE_H_

#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/ui/views/mori/mori_workspace_core.h"
#include "url/gurl.h"

namespace mori::workspace::autorules {

// ---- Rules and modes (6.8.2, 6.8.4) ----------------------------------------

enum class Rule {
  kGroup,       // AU-01
  kName,        // AU-02
  kPause,       // AU-03
  kResume,      // AU-04
  kLater,       // AU-05
  kKeep,        // AU-06
  kFocus,       // AU-07
  kSideBySide,  // AU-08
  kResting,     // AU-09
};

inline constexpr Rule kAllRules[] = {
    Rule::kGroup, Rule::kName,  Rule::kPause,      Rule::kResume,
    Rule::kLater, Rule::kKeep,  Rule::kFocus,      Rule::kSideBySide,
    Rule::kResting};

// The key in Ramosus settings ("auto_rules": {key: mode}).
inline std::string_view KeyOf(Rule rule) {
  switch (rule) {
    case Rule::kGroup:
      return "group";
    case Rule::kName:
      return "name";
    case Rule::kPause:
      return "pause_idle";
    case Rule::kResume:
      return "resume_on_revisit";
    case Rule::kLater:
      return "later_unread";
    case Rule::kKeep:
      return "keep_returning";
    case Rule::kFocus:
      return "focus";
    case Rule::kSideBySide:
      return "side_by_side";
    case Rule::kResting:
      return "resting";
  }
  return "";
}

enum class Mode { kOff, kSuggest, kAuto };

inline std::string_view ModeName(Mode mode) {
  switch (mode) {
    case Mode::kOff:
      return "off";
    case Mode::kSuggest:
      return "suggest";
    case Mode::kAuto:
      return "auto";
  }
  return "";
}

inline std::optional<Mode> ParseMode(std::string_view name) {
  for (Mode mode : {Mode::kOff, Mode::kSuggest, Mode::kAuto}) {
    if (ModeName(mode) == name) {
      return mode;
    }
  }
  return std::nullopt;
}

// The "Default" column of 6.8.2.
inline Mode DefaultMode(Rule rule) {
  return rule == Rule::kSideBySide ? Mode::kSuggest : Mode::kAuto;
}

// ---- AU-02 Name ------------------------------------------------------------

inline constexpr size_t kMaxNameChars = 40;
inline constexpr char16_t kUntitled[] = u"Untitled Activity";

// One line, trimmed, at most kMaxNameChars UTF-16 units (never splitting a
// surrogate pair), with an ellipsis when cut.
inline std::u16string ShortName(std::u16string_view text) {
  std::u16string line;
  bool space = false;
  for (char16_t c : text) {
    if (c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' || c == 0xA0) {
      space = !line.empty();
      continue;
    }
    if (space) {
      line.push_back(u' ');
      space = false;
    }
    line.push_back(c);
  }
  if (line.size() <= kMaxNameChars) {
    return line;
  }
  size_t cut = kMaxNameChars - 1;
  if (cut > 0 && line[cut - 1] >= 0xD800 && line[cut - 1] <= 0xDBFF) {
    --cut;
  }
  line.resize(cut);
  while (!line.empty() && line.back() == u' ') {
    line.pop_back();
  }
  return line + u"…";
}

// A host shown as a name: without "www.".
inline std::u16string HostName(std::string_view host) {
  if (base::StartsWith(host, "www.")) {
    host.remove_prefix(4);
  }
  return base::UTF8ToUTF16(host);
}

struct NameInput {
  // Search terms of the opener (or of the page itself) when it is a results
  // page of the default search engine; empty otherwise.
  std::u16string search_terms;
  std::u16string opener_title;
  std::vector<std::u16string> page_titles;
  // Registrable domain (or host) of each page.
  std::vector<std::string> hosts;
};

// 6.8.2 AU-02: search terms, the opener's title, a single page's title, the
// one domain all pages share, else "Untitled Activity".
inline std::u16string NameForActivity(const NameInput& in) {
  auto usable = [](const std::u16string& text) {
    return !ShortName(text).empty();
  };
  if (usable(in.search_terms)) {
    return ShortName(in.search_terms);
  }
  if (usable(in.opener_title)) {
    return ShortName(in.opener_title);
  }
  if (in.page_titles.size() == 1 && usable(in.page_titles.front())) {
    return ShortName(in.page_titles.front());
  }
  if (!in.hosts.empty() && !in.hosts.front().empty() &&
      std::ranges::all_of(in.hosts, [&](const std::string& host) {
        return host == in.hosts.front();
      })) {
    return ShortName(HostName(in.hosts.front()));
  }
  return kUntitled;
}

// ---- AU-03 Pause idle Activities -------------------------------------------

inline constexpr int64_t kHour = int64_t{3600} * 1000 * 1000;
inline constexpr int64_t kDay = 24 * kHour;
inline constexpr int64_t kPauseAfter = 4 * kHour;
inline constexpr int64_t kRestAfter = 14 * kDay;

// When the Activity was last worked in: opened, or one of its pages used.
inline int64_t LastWorked(const Model& model, const std::string& activity_id) {
  int64_t last = 0;
  if (auto it = model.activities.find(activity_id);
      it != model.activities.end()) {
    last = std::max({it->second.last_open.value_or(0), it->second.created,
                     it->second.last_pause.value_or(0)});
  }
  for (const auto& [id, page] : model.pages) {
    if (page.container == Container::kActivity &&
        page.activity_id == activity_id) {
      last = std::max(last, page.last_active);
    }
  }
  return last;
}

// The Activities open in a window (`open`, sidebar order) that nobody has
// worked in for `after`, except the one holding the selected tab.
inline std::vector<std::string> IdleActivities(
    const Model& model,
    const std::vector<std::string>& open,
    const std::string& selected_activity,
    int64_t now,
    int64_t after = kPauseAfter) {
  std::vector<std::string> idle;
  for (const std::string& id : open) {
    if (id == selected_activity || !model.activities.contains(id)) {
      continue;
    }
    if (now - LastWorked(model, id) >= after) {
      idle.push_back(id);
    }
  }
  return idle;
}

// ---- AU-04 Resume on revisit -----------------------------------------------

// The parts of a URL that make it "the same page", following Chromium's
// switch-to-tab match (AutocompleteMatch::GURLToStrippedGURL via
// GetIndexOfExistingTabMatchingURL): no fragment, "www." dropped from the
// host, http and https alike. Path and query must match exactly.
inline std::string PageKey(const GURL& url) {
  if (!url.is_valid() || !(url.SchemeIsHTTPOrHTTPS() || url.SchemeIsFile())) {
    return std::string();
  }
  GURL::Replacements replacements;
  replacements.ClearRef();
  std::string host(url.host());
  if (base::StartsWith(host, "www.")) {
    host.erase(0, 4);
    replacements.SetHostStr(host);
  }
  if (url.SchemeIs("https")) {
    replacements.SetSchemeStr("http");
  }
  return url.ReplaceComponents(replacements).spec();
}

// Only web and file pages count.
inline bool SamePage(const GURL& a, const GURL& b) {
  const std::string key = PageKey(a);
  return !key.empty() && key == PageKey(b);
}

struct PausedMatch {
  std::string activity, page;
  bool operator==(const PausedMatch&) const = default;
};

// A paused (not open anywhere, not done) Activity of `space_id` that holds
// a page at `url`; the most recently paused one wins.
inline std::optional<PausedMatch> MatchPausedPage(
    const Model& model,
    const GURL& url,
    const std::string& space_id,
    const std::set<std::string>& open_anywhere) {
  std::optional<PausedMatch> best;
  int64_t best_pause = -1;
  for (const auto& [id, page] : model.pages) {
    if (page.container != Container::kActivity ||
        open_anywhere.contains(page.activity_id)) {
      continue;
    }
    auto activity = model.activities.find(page.activity_id);
    if (activity == model.activities.end() || activity->second.done ||
        activity->second.space_id != space_id ||
        activity->second.current_path_id != page.path_id ||
        !SamePage(GURL(page.url), url)) {
      continue;
    }
    const int64_t paused = activity->second.last_pause.value_or(0);
    if (paused > best_pause) {
      best_pause = paused;
      best = PausedMatch{page.activity_id, id};
    }
  }
  return best;
}

// ---- AU-09 Resting ---------------------------------------------------------

// Paused, not-done Activities of `space_id` nobody has worked in for
// `after`: the Resume shelf leaves them out (display only).
inline std::set<std::string> RestingActivities(
    const Model& model,
    const std::string& space_id,
    const std::set<std::string>& open_anywhere,
    int64_t now,
    int64_t after = kRestAfter) {
  std::set<std::string> resting;
  for (const auto& [id, activity] : model.activities) {
    if (activity.space_id != space_id || activity.done ||
        open_anywhere.contains(id)) {
      continue;
    }
    if (now - LastWorked(model, id) >= after) {
      resting.insert(id);
    }
  }
  return resting;
}

// ---- Notices (6.8.3) -------------------------------------------------------

inline constexpr int64_t kNoticeGap = 3 * 60 * int64_t{1000} * 1000;

// At most one automatic structural change per kNoticeGap; a rule that hits
// the limit waits for its next chance instead of acting silently.
inline bool MayNotify(std::optional<int64_t> last_notice, int64_t now) {
  return !last_notice || now - *last_notice >= kNoticeGap;
}

}  // namespace mori::workspace::autorules

#endif  // CHROME_BROWSER_UI_VIEWS_MORI_MORI_AUTO_RULES_CORE_H_

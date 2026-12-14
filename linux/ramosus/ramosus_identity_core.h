// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Identities (docs/ramosus/PROFILES_SPEC.md, P2 "one window"): pure logic for
//   1. the Spaces bar that lists every Identity's Spaces (bar order and the
//      small Identity mark on another Identity's chips),
//   2. the window handoff plan (show the other profile's window where this
//      one is, then hide this one),
//   3. the Space list search (P2 "Space list and search").
// Unit tested in tests/ramosus_identity_test.cc.
//
// An Identity is a Chromium profile. This file never touches a profile, a
// window or a pref: the runtime (behind kRamosusIdentities, default off)
// gathers plain facts (profile path basenames, display names, Space ids and
// names, window frames) and asks these functions what to do. Nothing here
// reads cookies, history, passwords or extensions, and nothing here crosses a
// profile boundary; the bar only shows names that the Ramosus Spaces store of
// each profile already holds. No network, no LLM.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_IDENTITY_CORE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_IDENTITY_CORE_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "base/hash/hash.h"
#include "base/strings/string_util.h"

namespace mori::identity {

// ---------------------------------------------------------------------------
// 1. Identity directory and Spaces bar order
// ---------------------------------------------------------------------------

// One Chromium profile as the bar sees it. `profile_key` is the basename of
// the profile directory ("Default", "Profile 1"): stable across runs and
// renames, and never containing '/'. `name` is the display name
// (ProfileAttributesEntry::GetName).
struct IdentityInfo {
  std::string profile_key;
  std::u16string name;
  bool is_current = false;
};

// One Space of one Identity. Space ids are only unique inside one profile's
// store, so a Space is identified by (profile_key, space_id).
struct SpaceRef {
  std::string profile_key;
  std::string space_id;
  std::u16string name;
  std::string icon;
  bool active = false;
  // Index into kThemeGradients, or -1 for the window's theme (the Space
  // list paints each Space in its light).
  int light = -1;
  size_t tab_count = 0;

  friend bool operator==(const SpaceRef&, const SpaceRef&) = default;
};

// The small mark drawn on another Identity's chips: one letter on a tinted
// dot. `hue` is in degrees, 0-359.
struct IdentityMark {
  std::u16string letter;
  int hue = 0;

  friend bool operator==(const IdentityMark&, const IdentityMark&) = default;
};

// One chip of the merged bar. `mark` is empty for the current Identity's
// Spaces: the window you are in needs no badge.
struct BarEntry {
  SpaceRef space;
  std::optional<IdentityMark> mark;
};

// The key a stored bar order uses: "profile_key/space_id". The profile key is
// a directory basename and has no '/', so the first '/' always splits it.
inline std::string BarKey(std::string_view profile_key,
                          std::string_view space_id) {
  std::string key(profile_key);
  key += '/';
  key += space_id;
  return key;
}
inline std::string BarKey(const SpaceRef& space) {
  return BarKey(space.profile_key, space.space_id);
}

// Number of distinct hues the marks use. Twelve steps of 30 degrees keep
// neighbouring Identities visibly different on a small dot; a finer wheel
// would give more unique values but colours people cannot tell apart.
inline constexpr int kMarkHueSteps = 12;

// A hue chosen from `profile_key` alone, so it is the same on every launch
// and every machine. base::PersistentHash is documented as never changing
// (base/hash/hash.h); std::hash and base::FastHash may change, so they are
// not used.
inline int MarkHue(std::string_view profile_key) {
  const uint32_t hash = base::PersistentHash(profile_key);
  return static_cast<int>(hash % kMarkHueSteps) * (360 / kMarkHueSteps);
}

namespace internal {

inline bool IsLeadSurrogate(char16_t c) {
  return c >= 0xD800 && c <= 0xDBFF;
}
inline bool IsTrailSurrogate(char16_t c) {
  return c >= 0xDC00 && c <= 0xDFFF;
}

// Length in UTF-16 code units of the code point at `i` (1 or 2). A lone
// surrogate counts as one unit so malformed names never read past the end.
inline size_t CodePointLength(std::u16string_view text, size_t i) {
  if (i + 1 < text.size() && IsLeadSurrogate(text[i]) &&
      IsTrailSurrogate(text[i + 1])) {
    return 2;
  }
  return 1;
}

// ASCII whitespace plus U+3000 (ideographic space), which Japanese input
// produces when the user types a space in full-width mode.
inline bool IsSpace(char16_t c) {
  return base::IsAsciiWhitespace(c) || c == 0x3000;
}

}  // namespace internal

// The first code point of `name` that is not whitespace, upper-cased when it
// is an ASCII letter. A surrogate pair (an emoji, a rare kanji) is kept whole
// rather than cut in half. Non-ASCII letters are kept as they are: case
// mapping them correctly needs ICU, which this file does not depend on.
// Falls back to the profile key, then to "?".
inline std::u16string MarkLetter(std::u16string_view name,
                                 std::string_view profile_key) {
  for (size_t i = 0; i < name.size(); ++i) {
    if (internal::IsSpace(name[i])) {
      continue;
    }
    const size_t length = internal::CodePointLength(name, i);
    std::u16string letter(name.substr(i, length));
    if (length == 1) {
      letter[0] = base::ToUpperASCII(letter[0]);
    }
    return letter;
  }
  for (char c : profile_key) {
    if (base::IsAsciiAlphaNumeric(c)) {
      return std::u16string(1, base::ToUpperASCII(static_cast<char16_t>(c)));
    }
  }
  return u"?";
}

inline IdentityMark MarkFor(const IdentityInfo& identity) {
  return {MarkLetter(identity.name, identity.profile_key),
          MarkHue(identity.profile_key)};
}

// Profile keys in the order the profiles were made: "Default" first, then
// "Profile N" by N, then anything else by key. Display names are not used:
// they change, and the bar must not move when one does.
inline bool ProfileKeyLess(std::string_view a, std::string_view b) {
  auto rank = [](std::string_view key) -> std::pair<int, uint64_t> {
    if (key == "Default") {
      return {0, 0};
    }
    constexpr std::string_view kPrefix = "Profile ";
    if (key.starts_with(kPrefix) && key.size() > kPrefix.size() &&
        key.size() - kPrefix.size() <= 18) {
      uint64_t n = 0;
      for (char c : key.substr(kPrefix.size())) {
        if (c < '0' || c > '9') {
          return {2, 0};
        }
        n = n * 10 + static_cast<uint64_t>(c - '0');
      }
      return {1, n};
    }
    return {2, 0};
  };
  return std::make_tuple(rank(a), a) < std::make_tuple(rank(b), b);
}

// The merged Spaces bar.
//
// `spaces` lists each Identity's Spaces in that Identity's own order (the
// order of its Ramosus Spaces store); Identities may be interleaved, only the
// relative order inside one Identity matters.
//
// Default order: every Identity as a group in ProfileKeyLess order, each
// group in its own order. It is the same in every window: which Identity is
// current only decides which chips carry a mark, never where a chip goes, so
// handing a window off to another Identity does not reorder the bar.
//
// When `stored_order` (keys from BarKey, saved after the user dragged chips
// across Identities) is not empty it wins: its entries come first in its
// order, entries that no longer exist (deleted Space, removed profile) are
// dropped, repeats are ignored, and Spaces it does not know yet are appended
// in default order.
//
// A Space whose profile_key is not in `identities` is dropped: the bar cannot
// name or open a profile it was not told about. A repeated
// (profile_key, space_id) keeps its first occurrence. The same space_id in
// two profiles is two different Spaces. If no Identity is current every group
// is "other" and gets a mark; if several claim to be current the first one
// is.
inline std::vector<BarEntry> MergeBarOrder(
    const std::vector<IdentityInfo>& identities,
    const std::vector<SpaceRef>& spaces,
    const std::vector<std::string>& stored_order = {}) {
  // Identities by key (first occurrence wins) and which one is current.
  std::vector<const IdentityInfo*> unique;
  std::string current_key;
  bool have_current = false;
  for (const IdentityInfo& identity : identities) {
    const bool seen = std::any_of(
        unique.begin(), unique.end(), [&](const IdentityInfo* other) {
          return other->profile_key == identity.profile_key;
        });
    if (seen) {
      continue;
    }
    unique.push_back(&identity);
    if (identity.is_current && !have_current) {
      have_current = true;
      current_key = identity.profile_key;
    }
  }
  auto find_identity = [&](std::string_view key) -> const IdentityInfo* {
    for (const IdentityInfo* identity : unique) {
      if (identity->profile_key == key) {
        return identity;
      }
    }
    return nullptr;
  };

  // Group order: by profile key only, the same whichever window asks.
  std::vector<const IdentityInfo*> groups = unique;
  std::stable_sort(groups.begin(), groups.end(),
                   [](const IdentityInfo* a, const IdentityInfo* b) {
                     return ProfileKeyLess(a->profile_key, b->profile_key);
                   });

  auto make_entry = [&](const SpaceRef& space) {
    BarEntry entry{space, std::nullopt};
    if (!have_current || space.profile_key != current_key) {
      entry.mark = MarkFor(*find_identity(space.profile_key));
    }
    return entry;
  };

  // Default order, de-duplicated.
  std::vector<const SpaceRef*> ordered;
  std::set<std::string> seen_keys;
  for (const IdentityInfo* group : groups) {
    for (const SpaceRef& space : spaces) {
      if (space.profile_key != group->profile_key) {
        continue;
      }
      if (seen_keys.insert(BarKey(space)).second) {
        ordered.push_back(&space);
      }
    }
  }

  std::vector<BarEntry> result;
  result.reserve(ordered.size());
  if (stored_order.empty()) {
    for (const SpaceRef* space : ordered) {
      result.push_back(make_entry(*space));
    }
    return result;
  }

  std::set<std::string> placed;
  for (const std::string& key : stored_order) {
    if (placed.contains(key)) {
      continue;
    }
    for (const SpaceRef* space : ordered) {
      if (BarKey(*space) == key) {
        placed.insert(key);
        result.push_back(make_entry(*space));
        break;
      }
    }
  }
  for (const SpaceRef* space : ordered) {
    if (!placed.contains(BarKey(*space))) {
      result.push_back(make_entry(*space));
    }
  }
  return result;
}

// Which chips a bar of `count` Spaces shows when only `max_chips` fit (one
// of them then being "…"): fixed pages of max_chips - 1 in bar order, the
// page holding the active Space. Every chip of that page stays where it is
// when another one on it is chosen; the Spaces never trade places (owner
// report: with more Spaces than fit, the chosen one used to replace the last
// chip, so the bar reordered on every click). [first, last) indices.
inline std::pair<size_t, size_t> ChipPage(size_t count,
                                          std::optional<size_t> active,
                                          size_t max_chips) {
  if (count <= max_chips) {
    return {0, count};
  }
  if (max_chips < 2) {
    return {0, max_chips};  // No room for "…" and a chip: show what fits.
  }
  const size_t per_page = max_chips - 1;
  const size_t page = active && *active < count ? *active / per_page : 0;
  const size_t first = page * per_page;
  return {first, std::min(count, first + per_page)};
}

// The keys to store after the user reorders the merged bar.
inline std::vector<std::string> BarOrderKeys(const std::vector<BarEntry>& bar) {
  std::vector<std::string> keys;
  keys.reserve(bar.size());
  for (const BarEntry& entry : bar) {
    keys.push_back(BarKey(entry.space));
  }
  return keys;
}

// ---------------------------------------------------------------------------
// 2. Window handoff plan
// ---------------------------------------------------------------------------
//
// Chromium never changes a window's profile, so "switch to another
// Identity's Space in this window" is staged: the other profile's window is
// shown exactly where this one is, then this one is hidden. Done in that
// order (show, then hide) the app never has zero visible windows, so macOS
// does not move focus to another app between the two steps.
//
// The plan only says whether to hide the current window. The runtime
// (ramosus_identities.cc, P2a) orders it out (views::Widget::Hide ->
// -orderOut:); why not minimise or close is explained there and in
// PROFILES_SPEC 3.1. What the Dock and the app switcher show is not verified
// without the real app.

// A window frame in screen coordinates, as 4 ints (gfx::Rect at the caller).
struct Frame {
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;

  bool IsUsable() const { return width > 0 && height > 0; }
  friend bool operator==(const Frame&, const Frame&) = default;
};

struct CurrentWindowState {
  // For a minimised window pass its restored (normal) bounds.
  Frame frame;
  bool is_fullscreen = false;
  bool is_minimized = false;
  int64_t display_id = 0;
};

struct TargetWindowState {
  bool exists = false;
  Frame frame;
  bool is_fullscreen = false;
};

enum class ShowAction {
  kOpenNewWindow,  // The target profile has no window yet: open one.
  kRaiseExisting,  // Bring the target profile's window to the front.
};

// Why the plan is not the plain handoff, for logs and tests.
enum class HandoffReason {
  kHandoff,            // Copy the frame, show the target, hide the current.
  kCurrentFullscreen,  // Fallback: open/raise normally, do not hide.
  kTargetFullscreen,   // Fallback: raise the target as it is, do not hide.
  kCurrentMinimized,   // Copy the restored frame; nothing to hide.
  kNoUsableFrame,      // Empty frame: open/raise normally, do not hide.
};

struct HandoffPlan {
  ShowAction show = ShowAction::kOpenNewWindow;
  // The frame to give the target before showing it; empty means "leave the
  // target's own frame alone" (or the default frame for a new window).
  std::optional<Frame> frame;
  // The display the copied frame belongs to, so the caller can check the
  // display still exists; empty when `frame` is empty.
  std::optional<int64_t> display_id;
  // Hide the current window after the target is shown.
  bool hide_current = false;
  // True when the handoff illusion cannot hold and the switch is a normal
  // window switch (the fullscreen and empty-frame cases).
  bool fallback = false;
  HandoffReason reason = HandoffReason::kHandoff;
};

inline HandoffPlan PlanHandoff(const CurrentWindowState& current,
                               const TargetWindowState& target) {
  HandoffPlan plan;
  plan.show =
      target.exists ? ShowAction::kRaiseExisting : ShowAction::kOpenNewWindow;

  // Current window fullscreen: it lives on its own macOS Space and its frame
  // is the whole screen. Copying that frame would give the target a
  // screen-sized but non-fullscreen window, and hiding the current window
  // leaves an empty fullscreen Space behind. So: do not copy, do not hide;
  // open or raise the target the normal way (macOS switches Spaces).
  if (current.is_fullscreen) {
    plan.fallback = true;
    plan.reason = HandoffReason::kCurrentFullscreen;
    return plan;
  }

  // Target fullscreen: setting a frame would first have to take it out of
  // fullscreen, which the user did not ask for. Raise it as it is (macOS
  // switches to its Space) and keep the current window, because the target
  // is not in its place and hiding would leave this desktop empty.
  if (target.exists && target.is_fullscreen) {
    plan.fallback = true;
    plan.reason = HandoffReason::kTargetFullscreen;
    return plan;
  }

  // A zero or negative frame (window not laid out yet, bad restore data)
  // cannot place the target; a normal switch is better than a 0x0 window.
  if (!current.frame.IsUsable()) {
    plan.fallback = true;
    plan.reason = HandoffReason::kNoUsableFrame;
    return plan;
  }

  plan.frame = current.frame;
  plan.display_id = current.display_id;

  // A minimised window is already off screen (the switch came from the Dock
  // menu or ⌘K of another window). Put the target where the window would be
  // restored to, and leave the minimised one in the Dock.
  if (current.is_minimized) {
    plan.reason = HandoffReason::kCurrentMinimized;
    plan.hide_current = false;
    return plan;
  }

  plan.reason = HandoffReason::kHandoff;
  plan.hide_current = true;
  return plan;
}

// ---------------------------------------------------------------------------
// 3. Space search (P2 "Space list and search", ⌘K and the vertical list)
// ---------------------------------------------------------------------------
//
// Text is std::u16string. Case folding is ASCII only ("Work" matches "work",
// "Ｗork" with a full-width W does not match "work", and "Ä" does not match
// "ä"): proper Unicode case folding needs ICU, which this pure file does not
// pull in. Non-ASCII text still matches itself exactly, and kana or kanji
// names (no spaces between words) are reachable through subsequence
// matching. Surrogate pairs are compared whole.

// Better matches have larger values.
enum class MatchKind {
  kNone = 0,
  kSubsequence = 1,  // Every query code point appears in order.
  kWordStart = 2,    // The query starts at the start of a later word.
  kPrefix = 3,       // The text starts with the query.
};

namespace internal {

inline char16_t Fold(char16_t c) {
  return base::ToLowerASCII(c);
}

// True when `query` occurs in `text` at `pos`, folding ASCII case.
inline bool MatchesAt(std::u16string_view text,
                      size_t pos,
                      std::u16string_view query) {
  if (pos > text.size() || text.size() - pos < query.size()) {
    return false;
  }
  for (size_t i = 0; i < query.size(); ++i) {
    if (Fold(text[pos + i]) != Fold(query[i])) {
      return false;
    }
  }
  return true;
}

inline bool IsWordChar(char16_t c) {
  // Non-ASCII code units (including surrogates) count as word characters,
  // except U+3000: without ICU we cannot tell CJK word boundaries.
  if (IsSpace(c)) {
    return false;
  }
  return c >= 0x80 || base::IsAsciiAlphaNumeric(c);
}

// A word starts at the beginning, after a separator (whitespace, U+3000, or
// ASCII punctuation such as "-", "_", ".", "/"), or at a lower-to-upper ASCII
// change ("myWork" has a word "Work"). Never inside a surrogate pair.
inline bool IsWordStart(std::u16string_view text, size_t pos) {
  if (pos >= text.size()) {
    return false;
  }
  const char16_t here = text[pos];
  if (!IsWordChar(here) || IsTrailSurrogate(here)) {
    return false;
  }
  if (pos == 0) {
    return true;
  }
  const char16_t before = text[pos - 1];
  if (!IsWordChar(before)) {
    return true;
  }
  return base::IsAsciiLower(before) && base::IsAsciiUpper(here);
}

inline bool IsSubsequence(std::u16string_view text, std::u16string_view query) {
  size_t t = 0;
  size_t q = 0;
  while (q < query.size()) {
    const size_t q_len = CodePointLength(query, q);
    bool found = false;
    while (t < text.size()) {
      const size_t t_len = CodePointLength(text, t);
      const bool same =
          t_len == q_len && MatchesAt(text, t, query.substr(q, q_len));
      t += t_len;
      if (same) {
        found = true;
        break;
      }
    }
    if (!found) {
      return false;
    }
    q += q_len;
  }
  return true;
}

inline std::u16string_view TrimSpaces(std::u16string_view text) {
  while (!text.empty() && IsSpace(text.front())) {
    text.remove_prefix(1);
  }
  while (!text.empty() && IsSpace(text.back())) {
    text.remove_suffix(1);
  }
  return text;
}

}  // namespace internal

// How `query` matches `text`. The caller trims the query; an empty query is
// kNone here (SearchSpaces handles "no query" itself).
inline MatchKind MatchText(std::u16string_view query,
                           std::u16string_view text) {
  if (query.empty() || text.empty()) {
    return MatchKind::kNone;
  }
  if (internal::MatchesAt(text, 0, query)) {
    return MatchKind::kPrefix;
  }
  for (size_t pos = 1; pos < text.size(); ++pos) {
    if (internal::IsWordStart(text, pos) &&
        internal::MatchesAt(text, pos, query)) {
      return MatchKind::kWordStart;
    }
  }
  if (internal::IsSubsequence(text, query)) {
    return MatchKind::kSubsequence;
  }
  return MatchKind::kNone;
}

// The score of one Space. A match on the Space's own name always beats a
// match on its Identity's name (you are looking for a Space; the Identity
// name helps narrow "all my Work Spaces"). Identity names only count for
// prefix and word-start matches: a subsequence of "Personal" would match
// almost any short query and flood the list.
//
//   6 Space name prefix      3 Identity name prefix
//   5 Space name word start  2 Identity name word start
//   4 Space name subsequence 0 no match (left out)
inline int Score(std::u16string_view query,
                 std::u16string_view space_name,
                 std::u16string_view identity_name) {
  query = internal::TrimSpaces(query);
  const MatchKind space_match = MatchText(query, space_name);
  if (space_match != MatchKind::kNone) {
    return 3 + static_cast<int>(space_match);
  }
  const MatchKind identity_match = MatchText(query, identity_name);
  if (identity_match == MatchKind::kPrefix ||
      identity_match == MatchKind::kWordStart) {
    return static_cast<int>(identity_match);  // 3 or 2.
  }
  return 0;
}

struct SearchItem {
  SpaceRef space;
  std::u16string identity_name;
  // 0 is the most recently used Space; larger is older. Ties keep the bar
  // key order so equal ranks still sort the same on every run.
  int recency_rank = 0;
};

struct SearchResult {
  SpaceRef space;
  std::u16string identity_name;
  int score = 0;
  int recency_rank = 0;
};

// Matching Spaces, best first: by score, then by recency (lower rank first),
// then by bar key. An empty or all-whitespace query lists every Space in
// recency order (each with score 0), which is the list ⌘K shows before the
// user types.
inline std::vector<SearchResult> SearchSpaces(
    std::u16string_view query,
    const std::vector<SearchItem>& items) {
  const std::u16string_view trimmed = internal::TrimSpaces(query);
  std::vector<SearchResult> results;
  results.reserve(items.size());
  for (const SearchItem& item : items) {
    const int score = trimmed.empty()
                          ? 0
                          : Score(trimmed, item.space.name, item.identity_name);
    if (!trimmed.empty() && score == 0) {
      continue;
    }
    results.push_back(
        {item.space, item.identity_name, score, item.recency_rank});
  }
  std::stable_sort(results.begin(), results.end(),
                   [](const SearchResult& a, const SearchResult& b) {
                     if (a.score != b.score) {
                       return a.score > b.score;
                     }
                     if (a.recency_rank != b.recency_rank) {
                       return a.recency_rank < b.recency_rank;
                     }
                     return BarKey(a.space) < BarKey(b.space);
                   });
  return results;
}


// ---------------------------------------------------------------------------
// 4. Runtime bookkeeping (P2a): bar drags, the stored order, and which window
//    a handoff raises. Still pure; the runtime in ramosus_identities.cc
//    gathers the facts.
// ---------------------------------------------------------------------------

// Caps for the stored cross-Identity order ("identity_bar_order" in the
// current profile's Ramosus Settings). A Spaces store holds at most a few
// hundred Spaces per profile; 1000 keys of up to 512 bytes bounds a damaged
// file without ever dropping a real entry.
inline constexpr size_t kMaxStoredBarKeys = 1000;
inline constexpr size_t kMaxBarKeyLength = 512;

// Whether `key` can be a stored bar key: "profile_key/space_id", both parts
// non-empty, no control characters, at most kMaxBarKeyLength bytes.
inline bool IsStorableBarKey(std::string_view key) {
  if (key.empty() || key.size() > kMaxBarKeyLength) {
    return false;
  }
  const size_t slash = key.find('/');
  if (slash == std::string_view::npos || slash == 0 ||
      slash + 1 == key.size()) {
    return false;
  }
  return std::none_of(key.begin(), key.end(), [](char c) {
    return static_cast<unsigned char>(c) < 0x20 || c == 0x7F;
  });
}

// Keeps the storable keys, first occurrence only, at most kMaxStoredBarKeys.
inline std::vector<std::string> SanitizeBarKeys(
    const std::vector<std::string>& keys) {
  std::vector<std::string> out;
  std::set<std::string> seen;
  for (const std::string& key : keys) {
    if (out.size() >= kMaxStoredBarKeys) {
      break;
    }
    if (IsStorableBarKey(key) && seen.insert(key).second) {
      out.push_back(key);
    }
  }
  return out;
}

// The bar order after the chip `dragged` is dropped just before `before`
// (an empty `before`, or one not in `keys`, means the end). Dropping a chip
// before itself changes nothing. An unknown `dragged` changes nothing.
inline std::vector<std::string> MoveBarKey(const std::vector<std::string>& keys,
                                           std::string_view dragged,
                                           std::string_view before) {
  if (std::find(keys.begin(), keys.end(), dragged) == keys.end() ||
      dragged == before) {
    return keys;
  }
  std::vector<std::string> out;
  out.reserve(keys.size());
  for (const std::string& key : keys) {
    if (key != dragged) {
      out.push_back(key);
    }
  }
  auto at = std::find(out.begin(), out.end(), before);
  out.insert(at, std::string(dragged));
  return out;
}

// After a drag, the current Identity's own Spaces store is kept in the same
// relative order as the bar (so ⌘1-9 and "next Space" follow what the user
// sees). Returns the space id of the first current-Identity Space after
// `dragged` in `keys`, "" when none follows (move to the end), or nullopt
// when `dragged` is not one of the current Identity's Spaces (another
// Identity's store is never edited from this window).
inline std::optional<std::string> OwnSpaceAfter(
    const std::vector<std::string>& keys,
    std::string_view dragged,
    std::string_view current_profile_key) {
  const std::string prefix = std::string(current_profile_key) + "/";
  auto is_own = [&](std::string_view key) {
    return key.size() > prefix.size() &&
           key.substr(0, prefix.size()) == prefix;
  };
  if (!is_own(dragged)) {
    return std::nullopt;
  }
  auto it = std::find(keys.begin(), keys.end(), dragged);
  if (it == keys.end()) {
    return std::nullopt;
  }
  for (++it; it != keys.end(); ++it) {
    if (is_own(*it)) {
      return it->substr(prefix.size());
    }
  }
  return std::string();
}

// One window of the target profile, as the handoff sees it, listed most
// recently active first.
struct WindowCandidate {
  // The window shows the Space being switched to.
  bool shows_space = false;
  // Ramosus hid this window in an earlier handoff (it is ordered out).
  bool hidden_by_handoff = false;
};

// Which window a handoff raises: the one already showing the Space (so the
// Space is not opened twice, and a window hidden earlier comes back), then
// the most recently hidden-by-handoff one (it stands in for "this Identity's
// window"), then the most recently active. -1 when there is none: the caller
// opens a new window.
inline int PickTargetWindow(const std::vector<WindowCandidate>& windows) {
  for (size_t i = 0; i < windows.size(); ++i) {
    if (windows[i].shows_space) {
      return static_cast<int>(i);
    }
  }
  for (size_t i = 0; i < windows.size(); ++i) {
    if (windows[i].hidden_by_handoff) {
      return static_cast<int>(i);
    }
  }
  return windows.empty() ? -1 : 0;
}

// After a browser window closed: show one hidden-by-handoff window again when
// nothing else of the app is reachable (no visible or minimised normal
// window), so the user is never left with only ordered-out windows and no
// way back to them. Never while the app is quitting: session restore keeps
// those windows.
inline bool ShouldReshowHidden(int reachable_windows,
                               int hidden_windows,
                               bool quitting) {
  return !quitting && reachable_windows == 0 && hidden_windows > 0;
}

// ---------------------------------------------------------------------------
// 5. Space list and command bar search (P2b). Pure; the runtime
//    (ramosus_identities.cc, ramosus_commands.cc, ramosus_space_list.cc)
//    gathers the facts.
// ---------------------------------------------------------------------------

// How many recently shown Spaces the runtime remembers (in memory only, never
// stored). More than any bar shows; old keys simply fall off.
inline constexpr size_t kMaxRecentSpaces = 200;

// `recent` (most recent first) after the Space `key` was shown: `key` moves to
// the front, repeats are dropped, the list keeps at most kMaxRecentSpaces.
// A key that is not storable (IsStorableBarKey) leaves the list as it was.
inline std::vector<std::string> NoteRecent(
    const std::vector<std::string>& recent,
    std::string_view key) {
  if (!IsStorableBarKey(key)) {
    return recent;
  }
  std::vector<std::string> out;
  out.reserve(std::min(recent.size() + 1, kMaxRecentSpaces));
  out.emplace_back(key);
  for (const std::string& old : recent) {
    if (out.size() >= kMaxRecentSpaces) {
      break;
    }
    if (old != key) {
      out.push_back(old);
    }
  }
  return out;
}

// One recency rank per bar entry, for SearchItem::recency_rank. `recent`
// lists bar keys most recent first (it may hold keys of Spaces that are gone,
// and repeats). A Space's rank is its position among the distinct keys of
// `recent` that are in the bar; Spaces never seen rank after every seen one,
// in bar order. So the ranks are 0..n-1, each used once.
inline std::vector<int> RecencyRanks(const std::vector<std::string>& bar_keys,
                                     const std::vector<std::string>& recent) {
  std::map<std::string, size_t> position;
  for (size_t i = 0; i < bar_keys.size(); ++i) {
    position.emplace(bar_keys[i], i);
  }
  std::vector<int> ranks(bar_keys.size(), -1);
  int next = 0;
  for (const std::string& key : recent) {
    auto it = position.find(key);
    if (it != position.end() && ranks[it->second] < 0) {
      ranks[it->second] = next++;
    }
  }
  for (int& rank : ranks) {
    if (rank < 0) {
      rank = next++;
    }
  }
  return ranks;
}

// The search items for the merged bar `bar` (bar order), naming each Space's
// Identity from `names` and ranking it by `recent`.
inline std::vector<SearchItem> SearchItemsFor(
    const std::vector<BarEntry>& bar,
    const std::map<std::string, std::u16string>& names,
    const std::vector<std::string>& recent) {
  std::vector<std::string> keys;
  keys.reserve(bar.size());
  for (const BarEntry& entry : bar) {
    keys.push_back(BarKey(entry.space));
  }
  const std::vector<int> ranks = RecencyRanks(keys, recent);
  std::vector<SearchItem> items;
  items.reserve(bar.size());
  for (size_t i = 0; i < bar.size(); ++i) {
    auto it = names.find(bar[i].space.profile_key);
    items.push_back({bar[i].space,
                     it == names.end() ? std::u16string() : it->second,
                     ranks[i]});
  }
  return items;
}

// A Space-name prefix or word-start match (Score 6 or 5). In the command bar
// these rank above the named commands; weaker matches go below them.
inline constexpr int kStrongSpaceScore = 5;

// The command bar row: "Go to Work — Client" for another Identity's Space,
// "Go to Work" for one of this window's Identity (or an Identity with no
// name).
inline std::u16string GoToTitle(std::u16string_view space_name,
                                std::u16string_view identity_name,
                                bool current_identity) {
  std::u16string title = u"Go to ";
  title += space_name;
  if (!current_identity && !identity_name.empty()) {
    title += u" — ";
    title += identity_name;
  }
  return title;
}

// A Space list row's accessible name: "Work, Client". Without an Identity
// name, just the Space name.
inline std::u16string RowAccessibleName(std::u16string_view space_name,
                                        std::u16string_view identity_name) {
  std::u16string name(space_name);
  if (!identity_name.empty()) {
    name += u", ";
    name += identity_name;
  }
  return name;
}

// The Space list, grouped by Identity.
struct ListGroup {
  std::string profile_key;
  std::u16string identity_name;
  bool current = false;
  std::vector<SearchResult> rows;
};

// The Space list for `query`. `items` come in bar order. With an empty query
// every Space is listed in bar order; otherwise only matches, best first
// (SearchSpaces). Either way rows are grouped by Identity, groups in
// ProfileKeyLess order (as the bar), so groups never jump around while the
// user types or move when the window changes Identity. Groups with no rows
// are left out.
inline std::vector<ListGroup> BuildSpaceList(
    std::u16string_view query,
    const std::vector<SearchItem>& items,
    std::string_view current_key) {
  std::vector<SearchResult> results;
  if (internal::TrimSpaces(query).empty()) {
    for (const SearchItem& item : items) {
      results.push_back({item.space, item.identity_name, 0, item.recency_rank});
    }
  } else {
    results = SearchSpaces(query, items);
  }
  std::vector<ListGroup> groups;
  for (const SearchResult& result : results) {
    auto it = std::find_if(groups.begin(), groups.end(),
                           [&](const ListGroup& group) {
                             return group.profile_key ==
                                    result.space.profile_key;
                           });
    if (it == groups.end()) {
      groups.push_back({result.space.profile_key, result.identity_name,
                        result.space.profile_key == current_key,
                        {}});
      it = groups.end() - 1;
    }
    it->rows.push_back(result);
  }
  std::stable_sort(groups.begin(), groups.end(),
                   [](const ListGroup& a, const ListGroup& b) {
                     return ProfileKeyLess(a.profile_key, b.profile_key);
                   });
  return groups;
}

// Keyboard selection in a list of `count` rows: Down (+1) from nothing picks
// the first row, Up (-1) from nothing the last; past either end it wraps.
// -1 when the list is empty.
inline int StepSelection(int selected, int delta, int count) {
  if (count <= 0) {
    return -1;
  }
  if (selected < 0 || selected >= count) {
    return delta >= 0 ? 0 : count - 1;
  }
  return ((selected + delta) % count + count) % count;
}

}  // namespace mori::identity

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_IDENTITY_CORE_H_

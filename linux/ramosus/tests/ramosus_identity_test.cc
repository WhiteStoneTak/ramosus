// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Identities core (PROFILES_SPEC P2): the merged Spaces bar order and marks,
// the window handoff plan, and the Space search. Synthetic data only: the
// profile keys and names below are made up, no real profile is read.

#include <initializer_list>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/check_op.h"
#include "base/hash/hash.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identity_core.h"

namespace {
using namespace mori::identity;

SpaceRef S(std::string key, std::string id, std::u16string name) {
  SpaceRef space;
  space.profile_key = std::move(key);
  space.space_id = std::move(id);
  space.name = std::move(name);
  return space;
}

std::vector<std::string> Keys(const std::vector<BarEntry>& bar) {
  return BarOrderKeys(bar);
}

using Strings = std::vector<std::string>;

std::vector<IdentityInfo> Identities() {
  return {
      {"Profile 2", u"Work", false},
      {"Default", u"Personal", true},
      {"Profile 1", u"Client", false},
  };
}

std::vector<SpaceRef> Spaces() {
  return {
      S("Profile 2", "w1", u"Mail"), S("Default", "h", u"Home"),
      S("Profile 1", "c1", u"Acme"), S("Profile 2", "w2", u"Docs"),
      S("Default", "r", u"Reading"), S("Profile 1", "c2", u"Billing"),
  };
}

void BarDefaultOrder() {
  const auto identities = Identities();
  const auto spaces = Spaces();
  const auto bar = MergeBarOrder(identities, spaces);
  // Groups by profile key (Default, Profile 1, Profile 2), each in its own
  // order; display names and which Identity is current do not matter.
  CHECK(Keys(bar) == (Strings{"Default/h", "Default/r", "Profile 1/c1",
                              "Profile 1/c2", "Profile 2/w1", "Profile 2/w2"}));
  // The current Identity has no mark, the others do.
  CHECK(!bar[0].mark.has_value());
  CHECK(!bar[1].mark.has_value());
  CHECK(bar[2].mark.has_value());
  CHECK(bar[2].mark->letter == u"C");
  CHECK(bar[4].mark->letter == u"W");
  CHECK(bar[2].mark == bar[3].mark);  // Same Identity, same mark.
  CHECK(bar[0].space.name == u"Home");
  // Input order of the identities does not change the result.
  std::vector<IdentityInfo> reversed(identities.rbegin(), identities.rend());
  CHECK(Keys(MergeBarOrder(reversed, spaces)) == Keys(bar));
  // A handoff makes another Identity current: the chips stay where they
  // are, only the marks move (owner report: the bar reordered on every
  // click of another profile's Space).
  std::vector<IdentityInfo> handed = identities;
  for (auto& identity : handed) {
    identity.is_current = identity.profile_key == "Profile 2";
  }
  const auto after = MergeBarOrder(handed, spaces);
  CHECK(Keys(after) == Keys(bar));
  CHECK(after[0].mark.has_value());   // Default is now another Identity.
  CHECK(!after[4].mark.has_value());  // Profile 2 is current.
  // Profile keys sort by the number, not as text.
  CHECK(ProfileKeyLess("Default", "Profile 1"));
  CHECK(ProfileKeyLess("Profile 2", "Profile 10"));
  CHECK(!ProfileKeyLess("Profile 10", "Profile 2"));
  CHECK(ProfileKeyLess("Profile 10", "Guest Profile"));
  CHECK(!ProfileKeyLess("Default", "Default"));
}

void BarEdgeCases() {
  const auto identities = Identities();
  const auto spaces = Spaces();
  // Empty inputs.
  CHECK(MergeBarOrder({}, {}).empty());
  CHECK(MergeBarOrder(identities, {}).empty());
  CHECK(MergeBarOrder({}, spaces).empty());  // Unknown profiles dropped.
  CHECK(MergeBarOrder(identities, {}, {"Default/h"}).empty());

  // The same space_id in two profiles is two Spaces; an exact repeat is one.
  const std::vector<SpaceRef> dup = {S("Default", "x", u"A"),
                                     S("Profile 1", "x", u"B"),
                                     S("Default", "x", u"A again")};
  const auto bar = MergeBarOrder(identities, dup);
  CHECK(Keys(bar) == (Strings{"Default/x", "Profile 1/x"}));
  CHECK(bar[0].space.name == u"A");

  // Spaces of a profile that is not listed are dropped.
  const auto orphan = MergeBarOrder(
      identities, {S("Default", "h", u"Home"), S("Gone", "g", u"Old")});
  CHECK(Keys(orphan) == (Strings{"Default/h"}));

  // Same display name: ordered by profile key, stable across input order.
  const std::vector<IdentityInfo> twins = {{"Profile 9", u"Work", false},
                                           {"Profile 3", u"Work", false},
                                           {"Default", u"Me", true}};
  const std::vector<SpaceRef> twin_spaces = {S("Profile 9", "a", u"A"),
                                             S("Profile 3", "b", u"B"),
                                             S("Default", "c", u"C")};
  CHECK(Keys(MergeBarOrder(twins, twin_spaces)) ==
        (Strings{"Default/c", "Profile 3/b", "Profile 9/a"}));

  // No current Identity: everything is grouped by name and marked.
  std::vector<IdentityInfo> none = identities;
  for (auto& identity : none) {
    identity.is_current = false;
  }
  const auto unmarked = MergeBarOrder(none, spaces);
  CHECK(Keys(unmarked).front() == "Default/h");  // Key order, not names.
  for (const auto& entry : unmarked) {
    CHECK(entry.mark.has_value());
  }

  // Two "current" claims: the first one listed wins.
  std::vector<IdentityInfo> two = identities;
  two[0].is_current = true;  // Profile 2 (Work) listed first.
  const auto first_wins = MergeBarOrder(two, spaces);
  CHECK(Keys(first_wins).front() == "Default/h");
  CHECK(first_wins.front().mark.has_value());
  CHECK(!first_wins.back().mark.has_value());  // Profile 2/w2, current.

  // A repeated identity entry keeps the first.
  std::vector<IdentityInfo> repeated = identities;
  repeated.push_back({"Default", u"Impostor", false});
  CHECK(Keys(MergeBarOrder(repeated, spaces)) ==
        Keys(MergeBarOrder(identities, spaces)));

  // Active flag and icon pass through untouched.
  SpaceRef active = S("Default", "h", u"Home");
  active.active = true;
  active.icon = "house";
  const auto passed = MergeBarOrder(identities, {active});
  CHECK(passed[0].space == active);
}

void BarStoredOrder() {
  const auto identities = Identities();
  const auto spaces = Spaces();
  // The stored order wins; stale entries go; repeats are ignored; new Spaces
  // are appended in default order.
  const Strings stored = {"Profile 2/w2", "Gone/zz",     "Default/r",
                          "Profile 2/w2", "Default/old", "Profile 1/c2"};
  const auto bar = MergeBarOrder(identities, spaces, stored);
  CHECK(Keys(bar) == (Strings{"Profile 2/w2", "Default/r", "Profile 1/c2",
                              "Default/h", "Profile 1/c1", "Profile 2/w1"}));
  // Marks follow the Identity, not the position.
  CHECK(bar[0].mark.has_value());
  CHECK(!bar[1].mark.has_value());
  // Storing the result and merging again is a fixed point.
  CHECK(Keys(MergeBarOrder(identities, spaces, Keys(bar))) == Keys(bar));
  // An entirely stale stored order falls back to the default order.
  CHECK(Keys(MergeBarOrder(identities, spaces, {"Gone/a", "x"})) ==
        Keys(MergeBarOrder(identities, spaces)));
  // A key without '/' or with the wrong profile never matches.
  CHECK(Keys(MergeBarOrder(identities, spaces, {"w2", "Default/w2"})) ==
        Keys(MergeBarOrder(identities, spaces)));
  CHECK(BarKey("Profile 1", "c1") == "Profile 1/c1");
  // A Space id containing '/' still round-trips (profile keys have none).
  const auto slash = MergeBarOrder(
      identities, {S("Default", "a/b", u"X"), S("Default", "c", u"Y")},
      {"Default/c", "Default/a/b"});
  CHECK(Keys(slash) == (Strings{"Default/c", "Default/a/b"}));
}

void Marks() {
  // Hue: deterministic, from the key only, on the 30-degree wheel.
  CHECK_EQ(MarkHue("Default"), MarkHue("Default"));
  CHECK_EQ(MarkHue("Profile 1"),
           static_cast<int>(base::PersistentHash("Profile 1") % 12) * 30);
  for (const char* key : {"", "Default", "Profile 1", "Profile 2", "x"}) {
    const int hue = MarkHue(key);
    CHECK_GE(hue, 0);
    CHECK_LT(hue, 360);
    CHECK_EQ(hue % 30, 0);
  }
  // Pinned so an accidental change of hash (which would recolour every
  // user's marks) fails here. base::PersistentHash is documented as stable.
  CHECK_EQ(MarkHue("Default"),
           static_cast<int>(base::PersistentHash("Default") % 12) * 30);
  // The name does not affect the hue; renaming keeps the colour.
  CHECK_EQ(MarkFor({"Profile 1", u"Client", false}).hue,
           MarkFor({"Profile 1", u"Renamed", false}).hue);

  // Letter: first non-space code point, ASCII upper-cased.
  CHECK(MarkLetter(u"work", "Profile 2") == u"W");
  CHECK(MarkLetter(u"  \tclient", "") == u"C");
  CHECK(MarkLetter(u"\u3000仕事", "") == u"仕");  // Ideographic space skipped.
  CHECK(MarkLetter(u"\u00e9cole", "") == u"\u00e9");  // Non-ASCII kept as is.
  CHECK(MarkLetter(u"9to5", "") == u"9");
  // A surrogate pair (U+1F600) stays whole.
  const std::u16string emoji = u"\U0001F600 Fun";
  CHECK_EQ(emoji[0], 0xD83D);
  CHECK(MarkLetter(emoji, "") == emoji.substr(0, 2));
  CHECK_EQ(MarkLetter(emoji, "").size(), 2u);
  // A lone surrogate is one unit, never a read past the end.
  const std::u16string lone(1, static_cast<char16_t>(0xD83D));
  CHECK_EQ(MarkLetter(lone, "").size(), 1u);
  // Fallbacks: the profile key, then "?".
  CHECK(MarkLetter(u"", "profile 3") == u"P");
  CHECK(MarkLetter(u"   ", " 7") == u"7");
  CHECK(MarkLetter(u"", "") == u"?");
  CHECK(MarkLetter(u"", "  ") == u"?");
}

void Handoff() {
  const Frame frame{100, 80, 1280, 800};
  const CurrentWindowState normal{frame, false, false, 42};

  // Plain handoff to an existing window: copy frame, raise, hide current.
  TargetWindowState target{true, Frame{0, 0, 900, 600}, false};
  HandoffPlan plan = PlanHandoff(normal, target);
  CHECK(plan.show == ShowAction::kRaiseExisting);
  CHECK(plan.frame == frame);
  CHECK(plan.display_id == 42);
  CHECK(plan.hide_current);
  CHECK(!plan.fallback);
  CHECK(plan.reason == HandoffReason::kHandoff);

  // No window yet: open one, same frame, hide current.
  plan = PlanHandoff(normal, TargetWindowState{});
  CHECK(plan.show == ShowAction::kOpenNewWindow);
  CHECK(plan.frame == frame);
  CHECK(plan.hide_current);

  // Current fullscreen: no frame copy, no hide, normal open/raise.
  const CurrentWindowState full{Frame{0, 0, 1728, 1117}, true, false, 1};
  plan = PlanHandoff(full, target);
  CHECK(plan.show == ShowAction::kRaiseExisting);
  CHECK(!plan.frame.has_value());
  CHECK(!plan.display_id.has_value());
  CHECK(!plan.hide_current);
  CHECK(plan.fallback);
  CHECK(plan.reason == HandoffReason::kCurrentFullscreen);
  plan = PlanHandoff(full, TargetWindowState{});
  CHECK(plan.show == ShowAction::kOpenNewWindow);
  CHECK(!plan.frame.has_value());
  CHECK(!plan.hide_current);
  // Fullscreen wins over minimised (both flags set by a confused caller).
  plan = PlanHandoff(CurrentWindowState{frame, true, true, 1}, target);
  CHECK(plan.reason == HandoffReason::kCurrentFullscreen);

  // Target fullscreen: raise as is, keep current.
  plan = PlanHandoff(normal, TargetWindowState{true, frame, true});
  CHECK(plan.show == ShowAction::kRaiseExisting);
  CHECK(!plan.frame.has_value());
  CHECK(!plan.hide_current);
  CHECK(plan.fallback);
  CHECK(plan.reason == HandoffReason::kTargetFullscreen);
  // A non-existent target's fullscreen flag is meaningless and ignored.
  plan = PlanHandoff(normal, TargetWindowState{false, frame, true});
  CHECK(plan.reason == HandoffReason::kHandoff);
  CHECK(plan.show == ShowAction::kOpenNewWindow);

  // Minimised: copy its restored frame, nothing to hide.
  plan = PlanHandoff(CurrentWindowState{frame, false, true, 7}, target);
  CHECK(plan.frame == frame);
  CHECK(plan.display_id == 7);
  CHECK(!plan.hide_current);
  CHECK(!plan.fallback);
  CHECK(plan.reason == HandoffReason::kCurrentMinimized);

  // Empty or negative frames never reach the target.
  for (const Frame& bad :
       {Frame{}, Frame{10, 10, 0, 500}, Frame{10, 10, 500, -1}}) {
    plan = PlanHandoff(CurrentWindowState{bad, false, false, 3}, target);
    CHECK(!plan.frame.has_value());
    CHECK(!plan.hide_current);
    CHECK(plan.fallback);
    CHECK(plan.reason == HandoffReason::kNoUsableFrame);
  }
  // Negative origins (a display left of the main one) are fine.
  const Frame left{-1440, -200, 1200, 760};
  plan = PlanHandoff(CurrentWindowState{left, false, false, 9}, target);
  CHECK(plan.frame == left);
  CHECK(plan.hide_current);
}

void Matching() {
  CHECK(MatchText(u"wor", u"Work") == MatchKind::kPrefix);
  CHECK(MatchText(u"WORK", u"work") == MatchKind::kPrefix);
  CHECK(MatchText(u"work", u"Work") == MatchKind::kPrefix);  // Exact.
  CHECK(MatchText(u"not", u"Side notes") == MatchKind::kWordStart);
  CHECK(MatchText(u"notes", u"side-notes") == MatchKind::kWordStart);
  CHECK(MatchText(u"pr", u"my_project") == MatchKind::kWordStart);
  CHECK(MatchText(u"work", u"myWork") == MatchKind::kWordStart);  // camel
  CHECK(MatchText(u"ork", u"Work") == MatchKind::kSubsequence);
  CHECK(MatchText(u"wk", u"Work") == MatchKind::kSubsequence);
  CHECK(MatchText(u"kw", u"Work") == MatchKind::kNone);
  CHECK(MatchText(u"workk", u"Work") == MatchKind::kNone);
  CHECK(MatchText(u"", u"Work") == MatchKind::kNone);
  CHECK(MatchText(u"w", u"") == MatchKind::kNone);
  // Word start wins over an earlier subsequence-only hit.
  CHECK(MatchText(u"ma", u"Team mail") == MatchKind::kWordStart);
  // ASCII-only folding (documented): full-width and accented letters do not
  // fold, but match themselves.
  CHECK(MatchText(u"work", u"\uFF37ork") == MatchKind::kNone);
  CHECK(MatchText(u"ork", u"\uFF37ork") == MatchKind::kSubsequence);
  CHECK(MatchText(u"\u00e4", u"\u00c4rger") == MatchKind::kNone);
  CHECK(MatchText(u"\u00c4r", u"\u00c4rger") == MatchKind::kPrefix);
  // Japanese: prefix, ideographic-space word start, subsequence.
  CHECK(MatchText(u"仕事", u"仕事用") == MatchKind::kPrefix);
  CHECK(MatchText(u"調査", u"仕事\u3000調査") == MatchKind::kWordStart);
  CHECK(MatchText(u"仕用", u"仕事用") == MatchKind::kSubsequence);
  // Surrogate pairs match whole: the trail of one emoji is not the start of
  // another, and a subsequence never pairs halves of different emoji.
  const std::u16string grin = u"\U0001F600";    // D83D DE00
  const std::u16string rocket = u"\U0001F680";  // D83D DE80
  CHECK(MatchText(grin, grin + u" party") == MatchKind::kPrefix);
  CHECK(MatchText(u"p", grin + u" party") == MatchKind::kWordStart);
  // "grin" query against "rocket x grin-trail-only" style text: build a text
  // with the lead of rocket followed later by the trail of grin as part of
  // another pair. Subsequence must not match grin.
  CHECK(MatchText(grin, rocket + u"a" + rocket) == MatchKind::kNone);
  CHECK(MatchText(grin, rocket + u"a" + grin) == MatchKind::kSubsequence);
}

void Scoring() {
  CHECK_EQ(Score(u"mai", u"Mail", u"Work"), 6);
  CHECK_EQ(Score(u"mai", u"Team mail", u"Work"), 5);
  CHECK_EQ(Score(u"ml", u"Mail", u"Work"), 4);
  CHECK_EQ(Score(u"wor", u"Mail", u"Work"), 3);
  CHECK_EQ(Score(u"acc", u"Mail", u"Client Accounts"), 2);
  CHECK_EQ(Score(u"wk", u"Mail", u"Work"), 0);  // Identity subsequence off.
  CHECK_EQ(Score(u"zzz", u"Mail", u"Work"), 0);
  CHECK_EQ(Score(u"  mai ", u"Mail", u"Work"), 6);  // Query trimmed.
  CHECK_EQ(Score(u"", u"Mail", u"Work"), 0);
  // Space name beats identity name at every level.
  CHECK_GT(Score(u"wk", u"Work log", u""), Score(u"work", u"Mail", u"Work"));
}

std::vector<SearchItem> Items() {
  return {
      {S("Default", "h", u"Home"), u"Personal", 2},
      {S("Profile 2", "w1", u"Mail"), u"Work", 0},
      {S("Profile 2", "w2", u"Team mail"), u"Work", 3},
      {S("Profile 1", "c1", u"Mailing lists"), u"Client", 1},
      {S("Profile 1", "c2", u"Billing"), u"Client", 4},
      {S("Default", "x", u"Mail"), u"Personal", 5},  // Same name, other ID.
  };
}

std::vector<std::string> ResultKeys(const std::vector<SearchResult>& r) {
  std::vector<std::string> keys;
  for (const auto& result : r) {
    keys.push_back(BarKey(result.space));
  }
  return keys;
}

void Search() {
  // Empty query: everything in recency order.
  CHECK(ResultKeys(SearchSpaces(u"", Items())) ==
        (Strings{"Profile 2/w1", "Profile 1/c1", "Default/h", "Profile 2/w2",
                 "Profile 1/c2", "Default/x"}));
  CHECK(ResultKeys(SearchSpaces(u" \u3000 ", Items())) ==
        ResultKeys(SearchSpaces(u"", Items())));
  for (const auto& result : SearchSpaces(u"", Items())) {
    CHECK_EQ(result.score, 0);
  }
  CHECK(SearchSpaces(u"", {}).empty());
  CHECK(SearchSpaces(u"mail", {}).empty());

  // "mail": prefixes by recency (w1 rank 0, c1 rank 1, x rank 5), then the
  // word start (w2).
  const auto mail = SearchSpaces(u"MAIL", Items());
  CHECK(ResultKeys(mail) ==
        (Strings{"Profile 2/w1", "Profile 1/c1", "Default/x", "Profile 2/w2"}));
  CHECK_EQ(mail[0].score, 6);
  CHECK_EQ(mail[3].score, 5);
  CHECK(mail[0].identity_name == u"Work");
  CHECK_EQ(mail[2].recency_rank, 5);

  // Identity name: "client" lists both Client Spaces, by recency.
  CHECK(ResultKeys(SearchSpaces(u"client", Items())) ==
        (Strings{"Profile 1/c1", "Profile 1/c2"}));
  // No match at all.
  CHECK(SearchSpaces(u"qqq", Items()).empty());

  // Equal score and equal rank: bar key decides, independent of input order.
  std::vector<SearchItem> tie = {{S("Profile 2", "b", u"Notes"), u"W", 1},
                                 {S("Default", "a", u"Notes"), u"P", 1}};
  CHECK(ResultKeys(SearchSpaces(u"no", tie)) ==
        (Strings{"Default/a", "Profile 2/b"}));
  std::swap(tie[0], tie[1]);
  CHECK(ResultKeys(SearchSpaces(u"no", tie)) ==
        (Strings{"Default/a", "Profile 2/b"}));
}


void RuntimeBookkeeping() {
  // Storable keys.
  CHECK(IsStorableBarKey("Default/a"));
  CHECK(IsStorableBarKey("Profile 2/9f1c-uuid"));
  CHECK(!IsStorableBarKey(""));
  CHECK(!IsStorableBarKey("Default"));
  CHECK(!IsStorableBarKey("/a"));
  CHECK(!IsStorableBarKey("Default/"));
  CHECK(!IsStorableBarKey("Default/a\nb"));
  CHECK(!IsStorableBarKey(std::string(kMaxBarKeyLength, 'x') + "/a"));
  CHECK(IsStorableBarKey("D/" + std::string(kMaxBarKeyLength - 2, 'x')));

  // Sanitize: bad and repeated keys dropped, order kept, capped.
  CHECK(SanitizeBarKeys({"Default/a", "bad", "Profile 2/b", "Default/a"}) ==
        (Strings{"Default/a", "Profile 2/b"}));
  Strings many;
  for (size_t i = 0; i < kMaxStoredBarKeys + 10; ++i) {
    many.push_back("Default/" + std::to_string(i));
  }
  CHECK_EQ(SanitizeBarKeys(many).size(), kMaxStoredBarKeys);
  CHECK_EQ(SanitizeBarKeys(many).back(),
           "Default/" + std::to_string(kMaxStoredBarKeys - 1));

  // Moving a chip.
  const Strings bar = {"Default/a", "Profile 2/x", "Default/b", "Profile 2/y"};
  CHECK(MoveBarKey(bar, "Profile 2/y", "Default/a") ==
        (Strings{"Profile 2/y", "Default/a", "Profile 2/x", "Default/b"}));
  CHECK(MoveBarKey(bar, "Default/a", "") ==
        (Strings{"Profile 2/x", "Default/b", "Profile 2/y", "Default/a"}));
  CHECK(MoveBarKey(bar, "Default/a", "Gone/zz") ==
        (Strings{"Profile 2/x", "Default/b", "Profile 2/y", "Default/a"}));
  CHECK(MoveBarKey(bar, "Default/b", "Default/b") == bar);
  CHECK(MoveBarKey(bar, "Gone/zz", "Default/a") == bar);
  // Dropped just after itself: same order.
  CHECK(MoveBarKey(bar, "Profile 2/x", "Default/b") == bar);

  // The own store follows the bar; another Identity's store is never edited.
  const Strings moved =
      MoveBarKey(bar, "Default/b", "Default/a");  // b, a, x, y
  CHECK(OwnSpaceAfter(moved, "Default/b", "Default") ==
        std::optional<std::string>("a"));
  CHECK(OwnSpaceAfter(moved, "Default/a", "Default") ==
        std::optional<std::string>(""));
  CHECK(!OwnSpaceAfter(moved, "Profile 2/x", "Default").has_value());
  CHECK(!OwnSpaceAfter(moved, "Default/zz", "Default").has_value());
  // A profile key that is a prefix of another is not confused with it.
  CHECK(OwnSpaceAfter({"Default/a", "Default 2/b", "Default/c"}, "Default/a",
                      "Default") == std::optional<std::string>("c"));
  CHECK(!OwnSpaceAfter({"Default 2/b"}, "Default 2/b", "Default").has_value());

  // Which window a handoff raises.
  CHECK_EQ(PickTargetWindow({}), -1);
  CHECK_EQ(PickTargetWindow({{false, false}, {false, false}}), 0);
  CHECK_EQ(PickTargetWindow({{false, false}, {false, true}}), 1);
  CHECK_EQ(PickTargetWindow({{false, true}, {true, false}}), 1);
  CHECK_EQ(PickTargetWindow({{false, false}, {true, true}, {true, false}}), 1);

  // Never left with only hidden windows; never re-shown while quitting.
  CHECK(ShouldReshowHidden(0, 1, false));
  CHECK(!ShouldReshowHidden(1, 1, false));
  CHECK(!ShouldReshowHidden(0, 0, false));
  CHECK(!ShouldReshowHidden(0, 2, true));
}

// P2b: recency, the command bar titles and the grouped Space list.
void SpaceListAndCommands() {
  // NoteRecent: front, no repeats, capped, bad keys ignored.
  std::vector<std::string> recent;
  recent = NoteRecent(recent, "Default/a");
  recent = NoteRecent(recent, "Profile 1/b");
  recent = NoteRecent(recent, "Default/a");
  CHECK(recent == (std::vector<std::string>{"Default/a", "Profile 1/b"}));
  CHECK(NoteRecent(recent, "no-slash") == recent);
  CHECK(NoteRecent(recent, "") == recent);
  for (int i = 0; i < 500; ++i) {
    recent = NoteRecent(recent, "Default/s" + std::to_string(i));
  }
  CHECK_EQ(recent.size(), kMaxRecentSpaces);
  CHECK_EQ(recent.front(), "Default/s499");

  // RecencyRanks: seen first in recency order, unseen after in bar order,
  // gone keys and repeats ignored.
  CHECK(RecencyRanks({"D/a", "D/b", "P/c", "P/d"},
                     {"P/c", "X/gone", "D/b", "P/c"}) ==
        (std::vector<int>{2, 1, 0, 3}));
  CHECK(RecencyRanks({"D/a", "D/b"}, {}) == (std::vector<int>{0, 1}));
  CHECK(RecencyRanks({}, {"D/a"}).empty());

  // SearchItemsFor names the Identity and ranks by recency.
  std::vector<BarEntry> bar;
  bar.push_back({S("Default", "a", u"Home"), std::nullopt});
  bar.push_back({S("Default", "b", u"Work"), std::nullopt});
  bar.push_back({S("Profile 1", "c", u"Work"), IdentityMark{u"C", 30}});
  bar.push_back({S("Profile 2", "d", u"Games"), IdentityMark{u"A", 60}});
  const std::map<std::string, std::u16string> names = {
      {"Default", u"Personal"}, {"Profile 1", u"Client"}, {"Profile 2", u"Alt"}};
  const std::vector<SearchItem> items =
      SearchItemsFor(bar, names, {"Profile 1/c", "Default/a"});
  CHECK_EQ(items.size(), 4u);
  CHECK(items[2].identity_name == u"Client");
  CHECK_EQ(items[2].recency_rank, 0);
  CHECK_EQ(items[0].recency_rank, 1);
  CHECK_EQ(items[1].recency_rank, 2);
  CHECK_EQ(items[3].recency_rank, 3);
  // An Identity missing from `names` gets an empty name, not a crash.
  CHECK(SearchItemsFor(bar, {}, {})[0].identity_name.empty());

  // "work": both Work Spaces are strong matches, the recent one first.
  const std::vector<SearchResult> work = SearchSpaces(u"work", items);
  CHECK_EQ(work.size(), 2u);
  CHECK_EQ(BarKey(work[0].space), "Profile 1/c");
  CHECK_GE(work[0].score, kStrongSpaceScore);
  CHECK_GE(work[1].score, kStrongSpaceScore);
  // An Identity-name match is weak.
  const std::vector<SearchResult> client = SearchSpaces(u"client", items);
  CHECK_EQ(client.size(), 1u);
  CHECK_LT(client[0].score, kStrongSpaceScore);
  // A subsequence of a Space name is weak too.
  const std::vector<SearchResult> gms = SearchSpaces(u"gms", items);
  CHECK_EQ(gms.size(), 1u);
  CHECK_LT(gms[0].score, kStrongSpaceScore);

  // Titles and accessible names.
  CHECK(GoToTitle(u"Work", u"Client", false) == u"Go to Work — Client");
  CHECK(GoToTitle(u"Work", u"Personal", true) == u"Go to Work");
  CHECK(GoToTitle(u"Work", u"", false) == u"Go to Work");
  CHECK(RowAccessibleName(u"Work", u"Client") == u"Work, Client");
  CHECK(RowAccessibleName(u"Work", u"") == u"Work");

  // The list without a query: every Space, groups in profile-key order (as
  // the bar), rows in bar order.
  std::vector<ListGroup> groups = BuildSpaceList(u"  ", items, "Default");
  CHECK_EQ(groups.size(), 3u);
  CHECK_EQ(groups[0].profile_key, "Default");
  CHECK(groups[0].current);
  CHECK_EQ(groups[0].rows.size(), 2u);
  CHECK_EQ(groups[0].rows[0].space.space_id, "a");
  CHECK_EQ(groups[1].profile_key, "Profile 1");
  CHECK(!groups[1].current);
  CHECK(groups[1].identity_name == u"Client");
  CHECK_EQ(groups[2].profile_key, "Profile 2");
  // With a query: only matches; empty groups dropped; group order stays.
  groups = BuildSpaceList(u"wo", items, "Default");
  CHECK_EQ(groups.size(), 2u);
  CHECK_EQ(groups[0].profile_key, "Default");
  CHECK_EQ(groups[0].rows[0].space.space_id, "b");
  CHECK_EQ(groups[1].profile_key, "Profile 1");
  CHECK(BuildSpaceList(u"zzz", items, "Default").empty());
  // Another window's Identity: the same group order.
  groups = BuildSpaceList(u"", items, "Profile 2");
  CHECK_EQ(groups.size(), 3u);
  CHECK_EQ(groups[0].profile_key, "Default");
  CHECK_EQ(groups[1].profile_key, "Profile 1");
  CHECK_EQ(groups[2].profile_key, "Profile 2");
  CHECK(groups[2].current);

  // Keyboard selection wraps; nothing selected starts at an end.
  CHECK_EQ(StepSelection(-1, 1, 3), 0);
  CHECK_EQ(StepSelection(-1, -1, 3), 2);
  CHECK_EQ(StepSelection(2, 1, 3), 0);
  CHECK_EQ(StepSelection(0, -1, 3), 2);
  CHECK_EQ(StepSelection(1, 1, 3), 2);
  CHECK_EQ(StepSelection(5, 1, 3), 0);
  CHECK_EQ(StepSelection(0, 1, 0), -1);
}

}  // namespace

void ChipPages() {
  using Range = std::pair<size_t, size_t>;
  // Everything fits: all of it, whatever is active.
  CHECK(ChipPage(5, 4, 5) == (Range{0, 5}));
  CHECK(ChipPage(0, std::nullopt, 5) == (Range{0, 0}));
  // Twelve Spaces, five slots: pages of four plus "…".
  CHECK(ChipPage(12, std::nullopt, 5) == (Range{0, 4}));
  CHECK(ChipPage(12, 0, 5) == (Range{0, 4}));
  CHECK(ChipPage(12, 3, 5) == (Range{0, 4}));
  CHECK(ChipPage(12, 4, 5) == (Range{4, 8}));
  CHECK(ChipPage(12, 7, 5) == (Range{4, 8}));
  CHECK(ChipPage(10, 9, 5) == (Range{8, 10}));  // A short last page.
  // Choosing any chip of the page shown keeps the same page: nothing moves.
  for (size_t active = 4; active < 8; ++active) {
    CHECK(ChipPage(12, active, 5) == ChipPage(12, 4, 5));
  }
  CHECK(ChipPage(12, 99, 5) == (Range{0, 4}));  // Out of range: first page.
  CHECK(ChipPage(3, 2, 1) == (Range{0, 1}));
}

int main() {
  BarDefaultOrder();
  BarEdgeCases();
  BarStoredOrder();
  ChipPages();
  Marks();
  Handoff();
  Matching();
  Scoring();
  Search();
  RuntimeBookkeeping();
  SpaceListAndCommands();
  std::cout << "Identity core regressions passed\n";
}

// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Decisions of the automatic rules (NEXT_GEN_SPEC 6.8), stage 1.

#include "chrome/browser/ui/views/mori/mori_auto_rules_core.h"

#include <iostream>

#include "base/check.h"
#include "base/check_op.h"

namespace {
using namespace mori::workspace;
using namespace mori::workspace::autorules;

constexpr int64_t kNow = 100 * kDay;

Activity MakeActivity(std::string id,
                      std::string space,
                      std::optional<int64_t> last_open,
                      std::optional<int64_t> last_pause) {
  Activity activity;
  activity.id = id;
  activity.space_id = space;
  activity.title = id;
  activity.current_path_id = id + ".main";
  activity.created = 0;
  activity.last_open = last_open;
  activity.last_pause = last_pause;
  return activity;
}

Page MakePage(std::string id,
              std::string activity,
              std::string url,
              int64_t last_active = 0) {
  Page page;
  page.id = id;
  page.container = Container::kActivity;
  page.activity_id = activity;
  page.path_id = activity + ".main";
  page.url = url;
  page.last_active = last_active;
  return page;
}

void Modes() {
  for (Rule rule : kAllRules) {
    CHECK(!KeyOf(rule).empty());
    for (Rule other : kAllRules) {
      CHECK(rule == other || KeyOf(rule) != KeyOf(other));
    }
  }
  CHECK(DefaultMode(Rule::kSideBySide) == Mode::kSuggest);
  CHECK(DefaultMode(Rule::kName) == Mode::kAuto);
  CHECK(ParseMode("off") == Mode::kOff);
  CHECK(ParseMode("auto") == Mode::kAuto);
  CHECK(!ParseMode("on"));
}

void Names() {
  // Collapsed whitespace, cut at 40 with an ellipsis.
  CHECK(ShortName(u"  a \n b  ") == u"a b");
  const std::u16string long_text(60, u'x');
  CHECK_EQ(ShortName(long_text).size(), kMaxNameChars);
  CHECK(ShortName(long_text).back() == u'…');
  // A surrogate pair is not split at the cut.
  std::u16string emoji(38, u'a');
  emoji += u"\U0001F600\U0001F600";
  const std::u16string cut = ShortName(emoji);
  CHECK(cut[cut.size() - 2] != 0xD83D);

  NameInput in;
  in.search_terms = u"kyoto ryokan";
  in.opener_title = u"Search results";
  CHECK(NameForActivity(in) == u"kyoto ryokan");
  in.search_terms = u"   ";
  CHECK(NameForActivity(in) == u"Search results");
  in.opener_title.clear();
  in.page_titles = {u"One page"};
  CHECK(NameForActivity(in) == u"One page");
  in.page_titles = {u"A", u"B"};
  in.hosts = {"www.example.com", "www.example.com"};
  CHECK(NameForActivity(in) == u"example.com");
  in.hosts = {"example.com", "other.org"};
  CHECK(NameForActivity(in) == kUntitled);
  CHECK(NameForActivity(NameInput()) == kUntitled);
}

void Idle() {
  Model model;
  model.activities["a"] = MakeActivity("a", "s", kNow - 5 * kHour, {});
  model.activities["b"] = MakeActivity("b", "s", kNow - 5 * kHour, {});
  model.activities["c"] = MakeActivity("c", "s", kNow - 5 * kHour, {});
  // b's page was used an hour ago: not idle.
  model.pages["p"] = MakePage("p", "b", "https://b/", kNow - kHour);
  std::vector<std::string> idle =
      IdleActivities(model, {"a", "b", "c", "gone"}, "c", kNow);
  CHECK_EQ(idle.size(), 1u);
  CHECK_EQ(idle[0], "a");
  // Exactly at the limit counts as idle; just under does not.
  model.activities["a"].last_open = kNow - kPauseAfter + 1;
  CHECK(IdleActivities(model, {"a"}, "", kNow).empty());
  model.activities["a"].last_open = kNow - kPauseAfter;
  CHECK_EQ(IdleActivities(model, {"a"}, "", kNow).size(), 1u);
}

void Revisit() {
  Model model;
  model.activities["x"] = MakeActivity("x", "s", kNow - 3 * kDay, kNow - 2 * kDay);
  model.activities["y"] = MakeActivity("y", "s", kNow - 3 * kDay, kNow - kDay);
  model.activities["done"] = MakeActivity("done", "s", {}, kNow);
  model.activities["done"].done = true;
  model.activities["other"] = MakeActivity("other", "s2", {}, kNow);
  model.pages["x1"] = MakePage("x1", "x", "https://ex.com/a#top");
  model.pages["y1"] = MakePage("y1", "y", "https://ex.com/a");
  model.pages["d1"] = MakePage("d1", "done", "https://ex.com/a");
  model.pages["o1"] = MakePage("o1", "other", "https://ex.com/a");

  // Fragment ignored; the most recently paused Activity wins.
  std::optional<PausedMatch> match =
      MatchPausedPage(model, GURL("https://ex.com/a#part"), "s", {});
  CHECK(match);
  CHECK(*match == (PausedMatch{"y", "y1"}));
  // Open somewhere: not paused, so x is next.
  match = MatchPausedPage(model, GURL("https://ex.com/a"), "s", {"y"});
  CHECK(match && match->activity == "x");
  // Different page, query or Space: no match.
  CHECK(!MatchPausedPage(model, GURL("https://ex.com/b"), "s", {}));
  CHECK(!MatchPausedPage(model, GURL("https://ex.com/a?q=1"), "s", {}));
  CHECK(!MatchPausedPage(model, GURL("https://ex.com/a"), "s3", {}));
  // A page on another path of the Activity does not count.
  model.pages["y1"].path_id = "y.side";
  model.pages["x1"].path_id = "x.side";
  CHECK(!MatchPausedPage(model, GURL("https://ex.com/a"), "s", {}));
  // Non-web pages never match.
  CHECK(!SamePage(GURL("chrome://newtab/"), GURL("chrome://newtab/")));
  // The switch-to-tab rule: www., http/https and the fragment don't matter;
  // the path (with or without its trailing slash) and query do.
  CHECK(SamePage(GURL("https://www.ex.com/a#x"), GURL("http://ex.com/a")));
  CHECK(SamePage(GURL("https://ex.com"), GURL("https://ex.com/")));
  CHECK(!SamePage(GURL("https://ex.com/a"), GURL("https://ex.com/a/")));
  CHECK(!SamePage(GURL("https://ex.com/a?b=1"), GURL("https://ex.com/a?b=2")));
  CHECK(!SamePage(GURL("https://wwwex.com/"), GURL("https://ex.com/")));
  CHECK(SamePage(GURL("file:///tmp/a.html"), GURL("file:///tmp/a.html#t")));
}

void Resting() {
  Model model;
  model.activities["old"] = MakeActivity("old", "s", {}, kNow - 15 * kDay);
  model.activities["new"] = MakeActivity("new", "s", {}, kNow - 2 * kDay);
  model.activities["open"] = MakeActivity("open", "s", {}, kNow - 30 * kDay);
  model.activities["done"] = MakeActivity("done", "s", {}, kNow - 30 * kDay);
  model.activities["done"].done = true;
  model.activities["away"] = MakeActivity("away", "s2", {}, kNow - 30 * kDay);
  std::set<std::string> resting =
      RestingActivities(model, "s", {"open"}, kNow);
  CHECK_EQ(resting.size(), 1u);
  CHECK(resting.contains("old"));
  // A page used recently wakes it.
  model.pages["p"] = MakePage("p", "old", "https://a/", kNow - kDay);
  CHECK(RestingActivities(model, "s", {"open"}, kNow).empty());
}

void Notices() {
  CHECK(MayNotify(std::nullopt, kNow));
  CHECK(!MayNotify(kNow - kNoticeGap + 1, kNow));
  CHECK(MayNotify(kNow - kNoticeGap, kNow));
}

}  // namespace

int main() {
  Modes();
  Names();
  Idle();
  Revisit();
  Resting();
  Notices();
  std::cout << "Auto rules regressions passed\n";
}

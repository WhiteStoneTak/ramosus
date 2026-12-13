// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Identity routing decisions (PROFILES_SPEC P3 and section 4): link routing,
// Favorites sharing merge and Space Mode memory. Synthetic data only.

#include "chrome/browser/ui/views/ramosus/ramosus_link_routing_core.h"

#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "base/check.h"
#include "base/check_op.h"
#include "base/i18n/icu_util.h"

namespace {
using namespace mori::routing;

Rule MakeRule(std::string host,
              std::string app,
              std::string profile,
              std::string space = "",
              bool little = false) {
  Rule rule;
  rule.match_host = host;
  rule.source_app = app;
  rule.destination.profile_key = profile;
  rule.destination.space_id = space;
  rule.destination.little = little;
  return rule;
}

std::string RouteProfile(const std::string& url,
                         std::string_view app,
                         const std::vector<Rule>& rules) {
  std::optional<Destination> d = Route(GURL(url), app, rules);
  return d ? d->profile_key : std::string("<none>");
}

void HostPatterns() {
  // Exact and case/whitespace folding.
  CHECK_EQ(*NormalizeHostPattern("example.com"), "example.com");
  CHECK_EQ(*NormalizeHostPattern("  Example.COM \t"), "example.com");
  CHECK_EQ(*NormalizeHostPattern("example.com."), "example.com");
  CHECK_EQ(*NormalizeHostPattern("localhost"), "localhost");
  CHECK_EQ(*NormalizeHostPattern("10.0.0.1"), "10.0.0.1");
  CHECK_EQ(*NormalizeHostPattern("my-host_1.example.com"),
           "my-host_1.example.com");
  // Wildcards.
  CHECK_EQ(*NormalizeHostPattern("*.example.com"), "*.example.com");
  CHECK_EQ(*NormalizeHostPattern("*.Corp.Example.com"), "*.corp.example.com");
  CHECK(!NormalizeHostPattern("*.com"));        // Fewer than 2 labels.
  CHECK(!NormalizeHostPattern("*.localhost"));  // Fewer than 2 labels.
  CHECK(!NormalizeHostPattern("*.10.0.0.1"));   // IP after the wildcard.
  CHECK(!NormalizeHostPattern("*"));
  CHECK(!NormalizeHostPattern("*."));
  CHECK(!NormalizeHostPattern("**.example.com"));
  CHECK(!NormalizeHostPattern("a.*.example.com"));
  CHECK(!NormalizeHostPattern("*example.com"));
  CHECK(!NormalizeHostPattern("example.*"));
  // Not a bare host.
  CHECK(!NormalizeHostPattern(""));
  CHECK(!NormalizeHostPattern("   "));
  CHECK(!NormalizeHostPattern("https://example.com"));
  CHECK(!NormalizeHostPattern("example.com/path"));
  CHECK(!NormalizeHostPattern("example.com?q=1"));
  CHECK(!NormalizeHostPattern("example.com#x"));
  CHECK(!NormalizeHostPattern("example.com:8080"));
  CHECK(!NormalizeHostPattern("user@example.com"));
  CHECK(!NormalizeHostPattern("exa mple.com"));
  CHECK(!NormalizeHostPattern("[::1]"));
  CHECK(!NormalizeHostPattern("ex%41mple.com"));
  CHECK(!NormalizeHostPattern("a..b.com"));
  CHECK(!NormalizeHostPattern(".example.com"));
  CHECK(!NormalizeHostPattern("-bad.example.com"));
  CHECK(!NormalizeHostPattern("bad-.example.com"));
  CHECK(!NormalizeHostPattern(std::string(64, 'a') + ".com"));  // Label > 63.
  CHECK(NormalizeHostPattern(std::string(63, 'a') + ".com"));
  // IDN becomes punycode (例え.jp is the classic IDNA test host).
  CHECK_EQ(*NormalizeHostPattern("\xE4\xBE\x8B\xE3\x81\x88.jp"),
           "xn--r8jz45g.jp");
  CHECK_EQ(*NormalizeHostPattern("*.\xE4\xBE\x8B\xE3\x81\x88.jp"),
           "*.xn--r8jz45g.jp");
  CHECK_EQ(*NormalizeHostPattern("xn--r8jz45g.jp"), "xn--r8jz45g.jp");
  // Idempotent.
  for (const char* p : {"example.com", "*.example.com", "xn--r8jz45g.jp"}) {
    CHECK_EQ(*NormalizeHostPattern(*NormalizeHostPattern(p)), p);
  }
}

void HostMatching() {
  CHECK(HostMatches("example.com", "example.com"));
  CHECK(!HostMatches("example.com", "www.example.com"));
  CHECK(HostMatches("*.example.com", "www.example.com"));
  CHECK(HostMatches("*.example.com", "a.b.example.com"));
  CHECK(!HostMatches("*.example.com", "example.com"));  // Not the apex.
  CHECK(!HostMatches("*.example.com", "badexample.com"));
  CHECK(!HostMatches("*.example.com", "example.com.evil.net"));
  CHECK(!HostMatches("", "example.com"));
  CHECK(!HostMatches("example.com", ""));
}

void BundleIds() {
  CHECK_EQ(*NormalizeBundleId("com.tinyspeck.slackmacgap"),
           "com.tinyspeck.slackmacgap");
  CHECK_EQ(*NormalizeBundleId(" com.Apple.Mail "), "com.apple.mail");
  CHECK_EQ(*NormalizeBundleId("com.microsoft.VSCode"), "com.microsoft.vscode");
  CHECK_EQ(*NormalizeBundleId("org.mozilla.thunder-bird"),
           "org.mozilla.thunder-bird");
  CHECK(!NormalizeBundleId(""));
  CHECK(!NormalizeBundleId("slack"));  // One component.
  CHECK(!NormalizeBundleId("com..slack"));
  CHECK(!NormalizeBundleId(".com.slack"));
  CHECK(!NormalizeBundleId("com.slack."));
  CHECK(!NormalizeBundleId("com.slack app"));
  CHECK(!NormalizeBundleId("com/slack"));
  CHECK(!NormalizeBundleId("com.slack_app"));
  CHECK(!NormalizeBundleId("com.sl\xC3\xA4" "ck"));  // Non-ASCII.
  CHECK(!NormalizeBundleId("com.slack;rm"));
  CHECK(!NormalizeBundleId("com." + std::string(300, 'a')));
}

void Validation() {
  CHECK(!NormalizeRule(MakeRule("", "", "Default")));  // No criterion.
  CHECK(!NormalizeRule(MakeRule("example.com", "", "")));
  CHECK(!NormalizeRule(MakeRule("example.com", "", "..")));
  CHECK(!NormalizeRule(MakeRule("example.com", "", "a/b")));
  CHECK(!NormalizeRule(MakeRule("example.com", "", "a\nb")));
  CHECK(!NormalizeRule(MakeRule("example.com", "bad", "Default")));
  CHECK(!NormalizeRule(MakeRule("https://example.com", "", "Default")));
  CHECK(!NormalizeRule(
      MakeRule("example.com", "", "Default", std::string(200, 's'))));
  CHECK(NormalizeRule(MakeRule("example.com", "", "Profile 1")));
  const Rule n = *NormalizeRule(
      MakeRule("*.Example.com", "COM.Apple.Mail", "Default", "s1", true));
  CHECK_EQ(n.match_host, "*.example.com");
  CHECK_EQ(n.source_app, "com.apple.mail");
  CHECK(n.destination.little);
  CHECK_EQ(n.destination.space_id, "s1");
}

void Precedence() {
  const std::vector<Rule> rules = {
      MakeRule("", "com.tinyspeck.slackmacgap", "AppOnly"),
      MakeRule("*.work.example", "", "HostWild"),
      MakeRule("docs.work.example", "", "HostExact"),
      MakeRule("docs.work.example", "com.tinyspeck.slackmacgap", "Both"),
      MakeRule("", "com.tinyspeck.slackmacgap", "AppOnly2"),
      MakeRule("docs.work.example", "com.tinyspeck.slackmacgap", "Both2"),
  };
  const char* kSlack = "com.tinyspeck.slackmacgap";
  // Host + app beats host only and app only, whatever the list order.
  CHECK_EQ(RouteProfile("https://docs.work.example/a", kSlack, rules), "Both");
  // Bundle id matching is case-insensitive.
  CHECK_EQ(RouteProfile("https://docs.work.example/a",
                        "COM.TinySpeck.SlackMacGap", rules),
           "Both");
  // Host only beats app only; within a class, list order (wildcard first).
  CHECK_EQ(RouteProfile("https://docs.work.example/a", "com.apple.mail", rules),
           "HostWild");
  CHECK_EQ(RouteProfile("https://docs.work.example/a", "", rules), "HostWild");
  CHECK_EQ(RouteProfile("https://x.work.example/", kSlack, rules), "HostWild");
  // App only when no host rule matches; first in list order.
  CHECK_EQ(RouteProfile("https://news.example/", kSlack, rules), "AppOnly");
  // Unknown sender never matches an app rule.
  CHECK_EQ(RouteProfile("https://news.example/", "", rules), "<none>");
  CHECK_EQ(RouteProfile("https://news.example/", "not a bundle", rules),
           "<none>");
  // Apex is not covered by the wildcard.
  CHECK_EQ(RouteProfile("https://work.example/", "", rules), "<none>");

  // Host + app rule needs both to match.
  const std::vector<Rule> both = {
      MakeRule("example.com", "com.apple.mail", "Both")};
  CHECK_EQ(RouteProfile("https://example.com/", "com.apple.mail", both),
           "Both");
  CHECK_EQ(RouteProfile("https://example.com/", "com.other.app", both),
           "<none>");
  CHECK_EQ(RouteProfile("https://other.com/", "com.apple.mail", both),
           "<none>");

  // The destination is carried whole.
  const std::vector<Rule> little = {
      MakeRule("example.com", "", "Profile 2", "space-7", true)};
  const std::optional<Destination> d =
      Route(GURL("http://EXAMPLE.com./x?y#z"), "", little);
  CHECK(d);
  CHECK_EQ(d->profile_key, "Profile 2");
  CHECK_EQ(d->space_id, "space-7");
  CHECK(d->little);
}

void SchemesAndInvalid() {
  const std::vector<Rule> rules = {MakeRule("example.com", "", "P"),
                                   MakeRule("", "com.apple.mail", "M")};
  CHECK_EQ(RouteProfile("https://example.com/", "", rules), "P");
  CHECK_EQ(RouteProfile("http://example.com/", "", rules), "P");
  CHECK_EQ(RouteProfile("ftp://example.com/", "com.apple.mail", rules),
           "<none>");
  CHECK_EQ(RouteProfile("file:///etc/hosts", "com.apple.mail", rules),
           "<none>");
  CHECK_EQ(RouteProfile("mailto:a@example.com", "com.apple.mail", rules),
           "<none>");
  CHECK_EQ(RouteProfile("javascript:alert(1)", "com.apple.mail", rules),
           "<none>");
  CHECK_EQ(RouteProfile("chrome://settings", "com.apple.mail", rules),
           "<none>");
  CHECK_EQ(RouteProfile("not a url", "com.apple.mail", rules), "<none>");
  CHECK_EQ(RouteProfile("", "com.apple.mail", rules), "<none>");
  // Userinfo cannot fake the host.
  CHECK_EQ(RouteProfile("https://example.com@evil.net/", "", rules), "<none>");
  // IDN URL matches its punycode rule.
  const std::vector<Rule> idn = {
      MakeRule("\xE4\xBE\x8B\xE3\x81\x88.jp", "", "Idn")};
  CHECK_EQ(RouteProfile("https://\xE4\xBE\x8B\xE3\x81\x88.jp/", "", idn),
           "Idn");
  CHECK_EQ(RouteProfile("https://xn--r8jz45g.jp/", "", idn), "Idn");
  // Invalid rules are skipped, not matched loosely.
  const std::vector<Rule> bad = {MakeRule("*", "", "Star"),
                                 MakeRule("", "", "Empty"),
                                 MakeRule("example.com", "", "../x"),
                                 MakeRule("example.com", "", "Good")};
  CHECK_EQ(RouteProfile("https://example.com/", "", bad), "Good");
  CHECK(!Route(GURL("https://example.com/"), "", {}));
}

void RouteCap() {
  std::vector<Rule> rules;
  for (size_t i = 0; i < kMaxRules; ++i) {
    rules.push_back(MakeRule("filler" + std::to_string(i) + ".com", "", "F"));
  }
  rules.push_back(MakeRule("example.com", "", "Beyond"));
  CHECK_EQ(RouteProfile("https://example.com/", "", rules), "<none>");
  CHECK_EQ(RouteProfile("https://filler199.com/", "", rules), "F");
}

void Serialization() {
  const std::vector<Rule> rules = {
      MakeRule("*.Example.com", "", "Default"),
      MakeRule("", "com.Apple.Mail", "Profile 1", "s2", true),
      MakeRule("docs.example.com", "com.tinyspeck.slackmacgap", "Profile 2",
               "s3"),
      MakeRule("bad host", "", "Default"),  // Dropped.
  };
  const base::ListValue list = SerializeRules(rules);
  CHECK_EQ(list.size(), 3u);
  const std::vector<Rule> parsed = ParseRules(&list);
  CHECK_EQ(parsed.size(), 3u);
  CHECK(parsed[0] == *NormalizeRule(rules[0]));
  CHECK(parsed[1] == *NormalizeRule(rules[1]));
  CHECK(parsed[2] == *NormalizeRule(rules[2]));
  CHECK_EQ(parsed[0].match_host, "*.example.com");
  CHECK_EQ(parsed[1].source_app, "com.apple.mail");
  CHECK(parsed[1].destination.little);
  // Round trip is stable.
  CHECK(SerializeRules(parsed) == list);

  // Strict parsing.
  base::ListValue messy;
  messy.Append("not a dict");
  messy.Append(42);
  {
    base::DictValue d;  // Wrong type for host.
    d.Set("host", 5);
    d.Set("profile", "Default");
    messy.Append(std::move(d));
  }
  {
    base::DictValue d;  // Wrong type for little.
    d.Set("host", "example.com");
    d.Set("profile", "Default");
    d.Set("little", "yes");
    messy.Append(std::move(d));
  }
  {
    base::DictValue d;  // No criterion.
    d.Set("profile", "Default");
    messy.Append(std::move(d));
  }
  {
    base::DictValue d;  // No profile.
    d.Set("host", "example.com");
    messy.Append(std::move(d));
  }
  {
    base::DictValue d;  // Invalid bundle id.
    d.Set("app", "slack");
    d.Set("profile", "Default");
    messy.Append(std::move(d));
  }
  {
    base::DictValue d;  // Good; unknown keys are ignored.
    d.Set("host", "EXAMPLE.com");
    d.Set("profile", "Default");
    d.Set("extra", "ignored");
    messy.Append(std::move(d));
  }
  const std::vector<Rule> strict = ParseRules(&messy);
  CHECK_EQ(strict.size(), 1u);
  CHECK_EQ(strict[0].match_host, "example.com");
  CHECK(!strict[0].destination.little);
  CHECK(ParseRules(nullptr).empty());

  // Cap of 200 rules on both sides.
  std::vector<Rule> many;
  for (int i = 0; i < 250; ++i) {
    many.push_back(MakeRule("h" + std::to_string(i) + ".com", "", "Default"));
  }
  const base::ListValue capped = SerializeRules(many);
  CHECK_EQ(capped.size(), kMaxRules);
  base::ListValue big;
  for (int i = 0; i < 250; ++i) {
    base::DictValue d;
    d.Set("host", "h" + std::to_string(i) + ".com");
    d.Set("profile", "Default");
    big.Append(std::move(d));
  }
  const std::vector<Rule> parsed_big = ParseRules(&big);
  CHECK_EQ(parsed_big.size(), kMaxRules);
  CHECK_EQ(parsed_big.back().match_host, "h199.com");
  // Invalid entries do not use up the cap.
  base::ListValue padded;
  for (int i = 0; i < 50; ++i) {
    padded.Append("junk");
  }
  for (int i = 0; i < 210; ++i) {
    base::DictValue d;
    d.Set("host", "p" + std::to_string(i) + ".com");
    d.Set("profile", "Default");
    padded.Append(std::move(d));
  }
  CHECK_EQ(ParseRules(&padded).size(), kMaxRules);
}

FavoriteEntry Fav(std::string id,
                  std::string url,
                  std::string title,
                  int64_t at,
                  bool deleted = false) {
  FavoriteEntry e;
  e.id = id;
  e.url = url;
  e.title = title;
  e.updated_at = at;
  e.deleted = deleted;
  return e;
}

void SharingChoice() {
  CHECK_EQ(SharingKey(FavoritesSharing::kOwn), "own");
  CHECK_EQ(SharingKey(FavoritesSharing::kShared), "shared");
  CHECK(ParseSharing("shared") == FavoritesSharing::kShared);
  CHECK(ParseSharing("own") == FavoritesSharing::kOwn);
  CHECK(ParseSharing("SHARED") == FavoritesSharing::kOwn);  // Opt-in only.
  CHECK(ParseSharing("") == FavoritesSharing::kOwn);

  base::DictValue dict;
  dict.Set("Default", "shared");
  dict.Set("Profile 1", "own");
  dict.Set("Profile 2", "everything");  // Unknown value: dropped.
  dict.Set("Profile 3", true);          // Wrong type: dropped.
  dict.Set("..", "shared");             // Invalid key: dropped.
  const auto map = ParseSharingMap(&dict);
  CHECK_EQ(map.size(), 2u);
  CHECK(SharingFor(map, "Default") == FavoritesSharing::kShared);
  CHECK(SharingFor(map, "Profile 1") == FavoritesSharing::kOwn);
  CHECK(SharingFor(map, "Profile 2") == FavoritesSharing::kOwn);
  CHECK(SharingFor(map, "Nobody") == FavoritesSharing::kOwn);
  const base::DictValue out = SerializeSharingMap(map);
  CHECK_EQ(out.size(), 2u);
  CHECK(ParseSharingMap(&out) == map);
  CHECK(ParseSharingMap(nullptr).empty());
}

void FavoritesMerge() {
  // Last writer wins; order by first appearance.
  const std::vector<std::vector<FavoriteEntry>> input = {
      {Fav("a", "https://a.example/", "A old", 10),
       Fav("b", "https://b.example/", "B", 10)},
      {Fav("c", "https://c.example/", "C", 5),
       Fav("a", "https://a.example/new", "A new", 20),
       Fav("b", "https://b.example/", "B older", 1)},
  };
  const std::vector<FavoriteEntry> merged = MergeSharedFavorites(input);
  CHECK_EQ(merged.size(), 3u);
  CHECK_EQ(merged[0].id, "a");
  CHECK_EQ(merged[0].title, "A new");
  CHECK_EQ(merged[0].url, "https://a.example/new");
  CHECK_EQ(merged[1].id, "b");
  CHECK_EQ(merged[1].title, "B");
  CHECK_EQ(merged[2].id, "c");

  // Tombstones: a newer delete wins; an older delete loses; ties go to the
  // tombstone in either input order.
  const auto del_newer = MergeSharedFavorites(
      {{Fav("x", "https://x.example/", "X", 10)},
       {Fav("x", "", "", 11, true)}});
  CHECK_EQ(del_newer.size(), 1u);
  CHECK(del_newer[0].deleted);
  CHECK(VisibleFavorites(del_newer).empty());

  const auto del_older = MergeSharedFavorites(
      {{Fav("x", "", "", 9, true)},
       {Fav("x", "https://x.example/", "X", 10)}});
  CHECK(!del_older[0].deleted);
  CHECK_EQ(VisibleFavorites(del_older).size(), 1u);

  const auto tie1 = MergeSharedFavorites(
      {{Fav("x", "https://x.example/", "X", 10)},
       {Fav("x", "", "", 10, true)}});
  const auto tie2 = MergeSharedFavorites(
      {{Fav("x", "", "", 10, true)},
       {Fav("x", "https://x.example/", "X", 10)}});
  CHECK(tie1[0].deleted);
  CHECK(tie2[0].deleted);

  // A full tie converges whatever the order.
  const FavoriteEntry p = Fav("y", "https://p.example/", "P", 7);
  const FavoriteEntry q = Fav("y", "https://q.example/", "Q", 7);
  CHECK(MergeSharedFavorites({{p}, {q}}) == MergeSharedFavorites({{q}, {p}}));

  // Order is by first appearance even when a later profile wins.
  const auto order = MergeSharedFavorites(
      {{Fav("m", "https://m.example/", "M", 1),
        Fav("n", "https://n.example/", "N", 1)},
       {Fav("n", "https://n.example/", "N2", 9),
        Fav("m", "https://m.example/", "M2", 9)}});
  CHECK_EQ(order[0].id, "m");
  CHECK_EQ(order[0].title, "M2");
  CHECK_EQ(order[1].id, "n");

  // Sanitising: empty id, non-http(s) live URL, oversize title are dropped;
  // a tombstone needs no URL.
  const auto clean = MergeSharedFavorites({{
      Fav("", "https://e.example/", "E", 1),
      Fav("js", "javascript:alert(1)", "JS", 1),
      Fav("file", "file:///etc/passwd", "F", 1),
      Fav("long", "https://l.example/", std::string(2000, 't'), 1),
      Fav("ok", "https://ok.example/", "OK", 1),
      Fav("gone", "", "", 1, true),
  }});
  CHECK_EQ(clean.size(), 2u);
  CHECK_EQ(clean[0].id, "ok");
  CHECK_EQ(clean[1].id, "gone");
  // A dropped entry cannot overwrite a good one.
  const auto guard = MergeSharedFavorites(
      {{Fav("g", "https://g.example/", "G", 1)},
       {Fav("g", "chrome://settings", "Evil", 99)}});
  CHECK_EQ(guard[0].url, "https://g.example/");

  // Empty input.
  CHECK(MergeSharedFavorites({}).empty());
  CHECK(MergeSharedFavorites({{}, {}}).empty());

  // Cap.
  std::vector<FavoriteEntry> many;
  for (size_t i = 0; i < kMaxSharedFavorites + 50; ++i) {
    many.push_back(Fav("id" + std::to_string(i),
                       "https://f" + std::to_string(i) + ".example/", "T", 1));
  }
  const auto capped = MergeSharedFavorites({many});
  CHECK_EQ(capped.size(), kMaxSharedFavorites);
  CHECK_EQ(capped.back().id, "id" + std::to_string(kMaxSharedFavorites - 1));
  // An existing id can still be updated after the cap is reached.
  const auto capped2 = MergeSharedFavorites(
      {many, {Fav("id0", "https://f0.example/", "Updated", 2)}});
  CHECK_EQ(capped2[0].title, "Updated");
}

void ProfileFavoritesSyncStep() {
  // Profile A publishes into an empty group: nothing to add to it.
  const std::vector<FavoriteEntry> a_own = {
      Fav("a1", "https://a.example/", "A", 0),
      Fav("dup", "https://dup.example/", "D", 0),
      Fav("dup", "https://dup.example/other", "D2", 0),  // Same id: first.
      Fav("bad", "javascript:alert(1)", "X", 0)};        // Not http(s).
  ProfileFavoritesSync a = SyncProfileFavorites({}, a_own, {}, {}, 100);
  CHECK_EQ(a.group.size(), 2u);
  CHECK_EQ(a.group[0].updated_at, 100);
  CHECK_EQ(a.group[1].url, "https://dup.example/");
  CHECK(a.published == (std::vector<std::string>{"a1", "dup"}));
  CHECK(a.declined.empty());
  CHECK(a.to_add.empty());

  // Profile B has one of its own and gets A's two.
  ProfileFavoritesSync b = SyncProfileFavorites(
      a.group, {Fav("b1", "https://b.example/", "B", 0)}, {}, {}, 200);
  CHECK_EQ(b.group.size(), 3u);
  CHECK_EQ(b.to_add.size(), 2u);
  CHECK_EQ(b.to_add[0].id, "a1");
  CHECK(b.published == (std::vector<std::string>{"b1"}));

  // A again, unchanged: keeps the group's times (no false "newer edit"),
  // and gets B's.
  ProfileFavoritesSync a2 =
      SyncProfileFavorites(b.group, a_own, a.published, {}, 300);
  CHECK_EQ(a2.group[0].updated_at, 100);
  CHECK_EQ(a2.to_add.size(), 1u);
  CHECK_EQ(a2.to_add[0].id, "b1");

  // A renames a1: newer time, the group takes the new title.
  ProfileFavoritesSync a3 = SyncProfileFavorites(
      a2.group,
      {Fav("a1", "https://a.example/", "A renamed", 0),
       Fav("dup", "https://dup.example/", "D", 0),
       Fav("b1", "https://b.example/", "B", 0)},
      a2.published, {}, 400);
  CHECK_EQ(a3.group[0].title, "A renamed");
  CHECK_EQ(a3.group[0].updated_at, 400);
  CHECK(a3.to_add.empty());

  // A removes dup: declined for A (never added back to A), still in the
  // group for the others. Nothing is ever removed from another profile.
  ProfileFavoritesSync a4 = SyncProfileFavorites(
      a3.group,
      {Fav("a1", "https://a.example/", "A renamed", 0),
       Fav("b1", "https://b.example/", "B", 0)},
      a3.published, {}, 500);
  CHECK(a4.declined == (std::vector<std::string>{"dup"}));
  CHECK(a4.to_add.empty());
  CHECK_EQ(VisibleFavorites(a4.group).size(), 3u);
  ProfileFavoritesSync a5 = SyncProfileFavorites(
      a4.group, {Fav("a1", "https://a.example/", "A renamed", 0)},
      {"a1"}, a4.declined, 600);
  CHECK(a5.declined == (std::vector<std::string>{"dup"}));
  for (const FavoriteEntry& entry : a5.to_add) {
    CHECK_NE(entry.id, "dup");
  }

  // An empty profile (favorites not restored) declines nothing.
  ProfileFavoritesSync empty =
      SyncProfileFavorites(a4.group, {}, {"a1", "b1"}, {}, 700);
  CHECK(empty.declined.empty());
  CHECK_EQ(empty.to_add.size(), 3u);
  CHECK(empty.published.empty());

  // Adding a declined favorite again un-declines it.
  ProfileFavoritesSync again = SyncProfileFavorites(
      a4.group, {Fav("dup", "https://dup.example/", "D", 0)}, {},
      {"dup"}, 800);
  CHECK(again.declined.empty());

  // Storage round trip; malformed entries are dropped.
  const base::ListValue stored = SerializeFavorites(a4.group);
  CHECK(ParseFavorites(&stored) == a4.group);
  base::ListValue junk;
  junk.Append(1);
  junk.Append(base::DictValue().Set("id", "x").Set("url", "https://x/"));
  junk.Append(base::DictValue()
                  .Set("id", "y")
                  .Set("url", "https://y.example/")
                  .Set("title", "Y")
                  .Set("updated_at", "not a number"));
  junk.Append(base::DictValue()
                  .Set("id", "z")
                  .Set("url", "https://z.example/")
                  .Set("title", "Z")
                  .Set("updated_at", "9007199254740993"));
  const std::vector<FavoriteEntry> parsed = ParseFavorites(&junk);
  CHECK_EQ(parsed.size(), 1u);
  CHECK_EQ(parsed[0].updated_at, 9007199254740993LL);
  CHECK(ParseFavorites(nullptr).empty());

  std::map<std::string, std::vector<std::string>> lists = {
      {"Default", {"a", "b"}}, {"Profile 1", {}}, {"../x", {"c"}}};
  const base::DictValue dict = SerializeIdLists(lists);
  const auto back = ParseIdLists(&dict);
  CHECK_EQ(back.size(), 1u);
  CHECK(back.at("Default") == (std::vector<std::string>{"a", "b"}));
  base::DictValue bad;
  bad.Set("Default", "not a list");
  bad.Set("Profile 2", base::ListValue().Append(3).Append("ok").Append(""));
  const auto bad_back = ParseIdLists(&bad);
  CHECK_EQ(bad_back.size(), 1u);
  CHECK(bad_back.at("Profile 2") == (std::vector<std::string>{"ok"}));
}

void SpaceModes() {
  base::DictValue dict;
  {
    base::DictValue dev;
    dev.Set("developer", true);
    dict.Set("ramosus", std::move(dev));
  }
  {
    base::DictValue plain;
    plain.Set("developer", false);
    dict.Set("home", std::move(plain));
  }
  {
    base::DictValue bad;
    bad.Set("developer", "yes");  // Wrong type: dropped.
    dict.Set("bad", std::move(bad));
  }
  dict.Set("scalar", true);  // Not a dict: dropped.
  {
    base::DictValue empty;  // No field: default mode.
    dict.Set("empty", std::move(empty));
  }
  const auto modes = ParseSpaceModes(&dict);
  CHECK_EQ(modes.size(), 3u);
  CHECK(SpaceModeFor(modes, "ramosus").developer);
  CHECK(!SpaceModeFor(modes, "home").developer);
  CHECK(!SpaceModeFor(modes, "empty").developer);
  CHECK(!SpaceModeFor(modes, "bad").developer);
  CHECK(!SpaceModeFor(modes, "missing").developer);
  CHECK(ParseSpaceModes(nullptr).empty());

  // Only developer Spaces are written; round trip keeps them.
  const base::DictValue out = SerializeSpaceModes(modes);
  CHECK_EQ(out.size(), 1u);
  const auto again = ParseSpaceModes(&out);
  CHECK_EQ(again.size(), 1u);
  CHECK(SpaceModeFor(again, "ramosus").developer);

  // Cap.
  base::DictValue big;
  for (int i = 0; i < 600; ++i) {
    base::DictValue dev;
    dev.Set("developer", true);
    big.Set("s" + std::to_string(i), std::move(dev));
  }
  CHECK_EQ(ParseSpaceModes(&big).size(), kMaxSpaceModes);
  std::map<std::string, SpaceMode> lots;
  for (int i = 0; i < 600; ++i) {
    lots["s" + std::to_string(i)] = SpaceMode{true};
  }
  CHECK_EQ(SerializeSpaceModes(lots).size(), kMaxSpaceModes);
}

void StudioDecision() {
  const SpaceMode dev{true};
  const SpaceMode plain{false};
  const GURL web("https://news.example/");
  const GURL local("http://localhost:3000/");
  const GURL settings("chrome://settings");
  const GURL file("file:///tmp/index.html");
  // Developer Space: any http(s) tab.
  CHECK(ShouldStudioRunFor(dev, web, false));
  CHECK(ShouldStudioRunFor(dev, local, true));
  CHECK(!ShouldStudioRunFor(dev, settings, false));
  CHECK(!ShouldStudioRunFor(dev, GURL(), false));
  // Other Spaces: only dev targets (as decided by IsDevTarget()).
  CHECK(!ShouldStudioRunFor(plain, web, false));
  CHECK(ShouldStudioRunFor(plain, local, true));
  CHECK(ShouldStudioRunFor(plain, file, true));
  CHECK(ShouldStudioRunFor(dev, file, true));
  CHECK(!ShouldStudioRunFor(dev, file, false));
}

// Review fix: what of a pinned tab's address is shared and hashed.
void ShareableFavoriteUrls() {
  auto share = [](const std::string& url) {
    return ShareableFavoriteUrl(GURL(url)).value_or("<none>");
  };
  // User name, password and fragment never leave the profile.
  CHECK_EQ(share("https://user:pw@mail.example.com/mail/u/0/#inbox/abc"),
           "https://mail.example.com/mail/u/0/");
  CHECK_EQ(share("https://user@example.com/"), "https://example.com/");
  // Moving inside the page (fragment) keeps the same favorite.
  CHECK_EQ(share("https://mail.example.com/mail/u/0/#inbox"),
           share("https://mail.example.com/mail/u/0/#sent/xyz"));
  // Ordinary query parameters stay; secret-looking ones go.
  CHECK_EQ(share("https://video.example.com/watch?v=abc"),
           "https://video.example.com/watch?v=abc");
  CHECK_EQ(share("https://example.com/p?id=1&access_token=s3cret&x=2"),
           "https://example.com/p?id=1&x=2");
  CHECK_EQ(share("https://example.com/cb?code=123&state=xyz"),
           "https://example.com/cb");
  CHECK_EQ(share("https://example.com/?API_KEY=1&Session=2&sig=3"),
           "https://example.com/");
  CHECK_EQ(share("https://example.com/?a&&b=1"), "https://example.com/?a&b=1");
  CHECK_EQ(share("https://example.com/?"), "https://example.com/");
  // Only http(s).
  CHECK_EQ(share("file:///etc/hosts"), "<none>");
  CHECK_EQ(share("chrome://settings"), "<none>");
  CHECK_EQ(share("not a url"), "<none>");
  // The result is stable: sharing it again changes nothing.
  const std::string once = share("https://u:p@example.com/a?b=1&token=2#c");
  CHECK_EQ(share(once), once);
}

// Review fix: leaving the group or being deleted withdraws what only that
// profile contributed.
void SoleContributionsLeave() {
  const std::vector<FavoriteEntry> group = {
      {"a", "https://a.example/", "A", 1, false},
      {"b", "https://b.example/", "B", 1, false},
      {"c", "https://c.example/", "C", 1, false},
      {"d", "https://d.example/", "D", 1, true},
  };
  std::map<std::string, std::vector<std::string>> published = {
      {"Default", {"a", "b", "d"}},
      {"Profile 1", {"b"}},
      {"Profile 2", {"c"}},
  };
  // "a" and the tombstone "d" were only Default's; "b" Profile 1 has too.
  std::vector<FavoriteEntry> out =
      WithoutSoleContributions(group, published, "Default");
  CHECK_EQ(out.size(), 2u);
  CHECK_EQ(out[0].id, "b");
  CHECK_EQ(out[1].id, "c");
  // A profile with no record changes nothing.
  CHECK(WithoutSoleContributions(group, published, "Profile 9") == group);
  // A profile that joins later no longer receives "a".
  const ProfileFavoritesSync later =
      SyncProfileFavorites(out, {}, {}, {}, 10);
  for (const FavoriteEntry& entry : later.to_add) {
    CHECK_NE(entry.id, "a");
  }
  CHECK_EQ(later.to_add.size(), 2u);
}

}  // namespace

int main() {
  // GURL needs the ICU UTS46 tables for IDN hosts (icudtl.dat next to the
  // binary in out/Tests).
  CHECK(base::i18n::InitializeICU());
  HostPatterns();
  HostMatching();
  BundleIds();
  Validation();
  Precedence();
  SchemesAndInvalid();
  RouteCap();
  Serialization();
  SharingChoice();
  FavoritesMerge();
  ProfileFavoritesSyncStep();
  SpaceModes();
  StudioDecision();
  ShareableFavoriteUrls();
  SoleContributionsLeave();
  std::cout << "ramosus_link_routing_tests: all passed\n";
  return 0;
}

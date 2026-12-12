// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Trail decisions (NEXT_GEN_SPEC 9.3).

#include "chrome/browser/ui/views/ramosus/ramosus_trails_core.h"

#include <iostream>

#include "base/check.h"
#include "base/check_op.h"

namespace {
using namespace mori::workspace;

constexpr int64_t kNow = 1000 * kTrailMicrosPerDay;

void Keys() {
  CHECK_EQ(TrailKeyOf(GURL("https://ex.com/docs/a?q=1#x")),
           "https://ex.com/docs/a");
  CHECK_EQ(TrailKeyOf(GURL("http://ex.com")), "http://ex.com/");
  CHECK(TrailKeyOf(GURL("file:///tmp/a.html")).empty());
  CHECK(TrailKeyOf(GURL("chrome://newtab/")).empty());
  CHECK(TrailKeyOf(GURL("data:text/html,x")).empty());
  CHECK_EQ(TrailKeyOf(GURL("https://ex.com/" + std::string(400, 'a'))).size(),
           kTrailKeyMax);
  // Excluded sites, with their subdomains, never make keys.
  const std::vector<std::string> excluded =
      ParseExcludedSites(" Bank.example , https://www.mail.test/inbox; x.org");
  CHECK_EQ(excluded.size(), 3u);
  CHECK_EQ(excluded[0], "bank.example");
  CHECK_EQ(excluded[1], "mail.test");
  CHECK(TrailKeyOf(GURL("https://bank.example/login"), excluded).empty());
  CHECK(TrailKeyOf(GURL("https://my.bank.example/"), excluded).empty());
  CHECK(!TrailKeyOf(GURL("https://notbank.example/"), excluded).empty());
  CHECK(TrailKeyOf(GURL("https://www.mail.test/"), excluded).empty());
}

void Weights() {
  TrailEdge edge = Reinforce(nullptr, "a", "b", kNow);
  CHECK_EQ(edge.weight, 1.0);
  CHECK_EQ(edge.count, 1);
  // Halves in 7 days.
  CHECK(std::abs(DecayedWeight(edge, kNow + kTrailHalfLife) - 0.5) < 1e-9);
  edge = Reinforce(&edge, "a", "b", kNow + kTrailHalfLife);
  CHECK(std::abs(edge.weight - 1.5) < 1e-9);
  CHECK_EQ(edge.count, 2);
  // Ten minutes link two uses; more does not, nor the same page.
  CHECK(Continues("a", kNow, "b", kNow + kTrailLink));
  CHECK(!Continues("a", kNow, "b", kNow + kTrailLink + 1));
  CHECK(!Continues("a", kNow, "a", kNow + 1));
  CHECK(!Continues("", kNow, "b", kNow + 1));
}

void Suggestions() {
  std::map<TrailKey, TrailEdge> edges;
  auto put = [&](std::string from, std::string to, double weight,
                 int64_t last) {
    TrailEdge e{from, to, weight, 1, last};
    edges[{from, to}] = e;
  };
  put("a", "b", 5, kNow);
  put("a", "c", 3, kNow);
  put("a", "d", 2.9, kNow);            // Below 3.
  put("a", "e", 8, kNow - 3 * kTrailHalfLife);  // Faded to 1.
  put("a", "f", 4, kNow);
  put("a", "g", 3.5, kNow);
  put("b", "a", 9, kNow);              // Another start.
  std::vector<TrailEdge> shown = FromHere(edges, "a", kNow);
  CHECK_EQ(shown.size(), kTrailShown);
  CHECK_EQ(shown[0].to, "b");
  CHECK_EQ(shown[1].to, "f");
  CHECK_EQ(shown[2].to, "g");
  CHECK(FromHere(edges, "zzz", kNow).empty());
  // The sweep drops what faded below 0.5.
  put("x", "y", 1, kNow - 2 * kTrailHalfLife);  // 0.25
  std::vector<TrailKey> faded = FadedEdges(edges, kNow);
  CHECK_EQ(faded.size(), 1u);
  CHECK(faded[0] == TrailKey("x", "y"));
}

}  // namespace

int main() {
  Keys();
  Weights();
  Suggestions();
  std::cout << "Trail regressions passed\n";
}

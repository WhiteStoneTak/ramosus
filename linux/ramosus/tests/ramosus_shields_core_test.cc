// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// Shields' plain helpers: which requests are checked, the per-site key, and
// the blocked-request log.

#include <iostream>
#include <string>

#include "base/check.h"
#include "base/check_op.h"
#include "chrome/browser/ui/views/ramosus/ramosus_shields_core.h"

namespace {
using namespace mori::shields;

void RequestTypes() {
  // blink::mojom::ResourceType values, as ResourceRequest carries them.
  CHECK_EQ(RequestTypeName(3), "script");
  CHECK_EQ(RequestTypeName(4), "image");
  CHECK_EQ(RequestTypeName(2), "stylesheet");
  CHECK_EQ(RequestTypeName(1), "sub_frame");
  CHECK_EQ(RequestTypeName(13), "xmlhttprequest");
  CHECK_EQ(RequestTypeName(14), "ping");
  CHECK_EQ(RequestTypeName(8), "media");
  CHECK_EQ(RequestTypeName(5), "font");
  // The page itself, workers and unknown values are never checked.
  CHECK(RequestTypeName(0).empty());
  CHECK(RequestTypeName(9).empty());
  CHECK(RequestTypeName(-1).empty());
  CHECK(RequestTypeName(99).empty());
}

void Schemes() {
  CHECK(IsCheckedScheme("https"));
  CHECK(IsCheckedScheme("http"));
  CHECK(IsCheckedScheme("wss"));
  CHECK(!IsCheckedScheme("chrome"));
  CHECK(!IsCheckedScheme("data"));
  CHECK(!IsCheckedScheme("file"));
}

void SiteKeys() {
  CHECK_EQ(SiteKey("www.Example.COM", "example.com"), "example.com");
  CHECK_EQ(SiteKey("news.example.co.uk.", "example.co.uk"), "example.co.uk");
  // No registrable domain (an IP, a bare host): the host itself.
  CHECK_EQ(SiteKey("192.168.0.1", ""), "192.168.0.1");
  CHECK_EQ(SiteKey("LOCALHOST", ""), "localhost");
  CHECK(SiteKey("", "").empty());
}

void Log() {
  BlockedLog log;
  for (int i = 0; i < 250; ++i) {
    log.Add("https://ads.test/" + std::to_string(i));
  }
  CHECK_EQ(log.count(), 250u);
  CHECK_EQ(log.entries().size(), BlockedLog::kMaxEntries);
  CHECK_EQ(log.entries().back(), "https://ads.test/249");
  log.Clear();
  CHECK_EQ(log.count(), 0u);
  CHECK(log.entries().empty());
}

void ListChecks() {
  CHECK_EQ(RuleCount("! Title\n[Adblock Plus 2.0]\n||a.test^\n\n  ##.ad\r\n"), 2u);
  const std::string list = "! EasyList\n||a.test^\n||b.test^\n##.ad\n";
  CHECK(!CheckDownloadedList(list, 3));
  CHECK(!CheckDownloadedList(list, 0));
  CHECK(!CheckDownloadedList(list, 6));
  CHECK(CheckDownloadedList(list, 7));        // shrank by more than half
  CHECK(!CheckDownloadedList(list, 1));       // threefold: still fine
  CHECK(CheckDownloadedList(list + "||d.test^\n", 1));  // more than threefold
  CHECK(CheckDownloadedList("", 3));
  CHECK(CheckDownloadedList("! only comments\n", 0));
  CHECK(CheckDownloadedList("<!DOCTYPE html><html>Not found</html>", 0));
  CHECK_EQ(*CheckDownloadedList("<HTML><body>Oops", 0), "an HTML page");
}

void Includes() {
  const std::string list =
      "! uBlock filters\n!#include filters-2025.txt\n||a.test^\n"
      "!#include filters-mobile.txt\r\n";
  const std::vector<std::string> parts = ListIncludes(list);
  CHECK_EQ(parts.size(), 2u);
  CHECK_EQ(parts[0], "filters-2025.txt");
  CHECK_EQ(parts[1], "filters-mobile.txt");
  CHECK_EQ(InlineIncludes(list, {"||b.test^", "||c.test^\n"}),
           "! uBlock filters\n! Included: filters-2025.txt\n||b.test^\n"
           "||a.test^\n! Included: filters-mobile.txt\n||c.test^\n");
  CHECK_EQ(InlineIncludes(list, {}),
           "! uBlock filters\n! Included: filters-2025.txt\n||a.test^\n"
           "! Included: filters-mobile.txt\n");
}

}  // namespace

int main() {
  RequestTypes();
  Schemes();
  SiteKeys();
  Log();
  ListChecks();
  Includes();
  std::cout << "ramosus_shields_core_tests: all passed\n";
  return 0;
}

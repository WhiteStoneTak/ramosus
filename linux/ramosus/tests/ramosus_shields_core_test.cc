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

}  // namespace

int main() {
  RequestTypes();
  Schemes();
  SiteKeys();
  Log();
  std::cout << "ramosus_shields_core_tests: all passed\n";
  return 0;
}

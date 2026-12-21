// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Shields (built-in ad and tracker blocking, docs/ramosus/SHIELDS_PLAN.md):
// the rules that need no browser, unit tested in
// tests/ramosus_shields_core_test.cc.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHIELDS_CORE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHIELDS_CORE_H_

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace mori::shields {

// blink::mojom::ResourceType (resource_load_info.mojom) as adblock-rust names
// it. Empty: not something filter lists address, so it is never checked
// (the page itself, workers, prefetches, favicons, navigation preloads).
inline std::string_view RequestTypeName(int resource_type) {
  switch (resource_type) {
    case 1: return "sub_frame";      // kSubFrame
    case 2: return "stylesheet";     // kStylesheet
    case 3: return "script";         // kScript
    case 4: return "image";          // kImage
    case 5: return "font";           // kFontResource
    case 6: return "other";          // kSubResource
    case 7: return "object";         // kObject
    case 8: return "media";          // kMedia
    case 13: return "xmlhttprequest";  // kXhr
    case 14: return "ping";          // kPing
    case 16: return "csp_report";    // kCspReport
    case 17: return "object";        // kPluginResource
    case 21: return "xmlhttprequest";  // kJson
    default: return "";
  }
}

// Only these schemes reach the network and are covered by filter lists.
inline bool IsCheckedScheme(std::string_view scheme) {
  return scheme == "http" || scheme == "https" || scheme == "ws" ||
         scheme == "wss";
}

// The key a site is remembered by in "Shields off for this site": its
// registrable domain (so www. and m. share it), or the host when there is
// none (localhost, an IP address).
inline std::string SiteKey(std::string_view host,
                           std::string_view registrable_domain) {
  std::string key(registrable_domain.empty() ? host : registrable_domain);
  std::transform(key.begin(), key.end(), key.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  while (!key.empty() && key.back() == '.') {
    key.pop_back();
  }
  return key;
}

// What a tab blocked, newest last, for its "what was blocked" list. Bounded:
// a page that loads thousands of ads keeps only the latest.
class BlockedLog {
 public:
  static constexpr size_t kMaxEntries = 200;

  void Add(std::string url) {
    ++count_;
    entries_.push_back(std::move(url));
    if (entries_.size() > kMaxEntries) {
      entries_.pop_front();
    }
  }
  void Clear() {
    count_ = 0;
    entries_.clear();
  }
  size_t count() const { return count_; }
  std::vector<std::string> entries() const {
    return {entries_.begin(), entries_.end()};
  }

 private:
  size_t count_ = 0;
  std::deque<std::string> entries_;
};

}  // namespace mori::shields

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHIELDS_CORE_H_

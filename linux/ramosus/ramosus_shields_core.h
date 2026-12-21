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
#include <optional>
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

// ---- list updates ---------------------------------------------------------

constexpr size_t kMaxListBytes = 16 * 1024 * 1024;

// Rules in a filter list: lines that are not blank, comments (!) or headers
// ([Adblock Plus 2.0]).
inline size_t RuleCount(std::string_view text) {
  size_t rules = 0;
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string_view::npos) {
      end = text.size();
    }
    std::string_view line = text.substr(start, end - start);
    while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) {
      line.remove_prefix(1);
    }
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
      line.remove_suffix(1);
    }
    if (!line.empty() && line.front() != '!' && line.front() != '[') {
      ++rules;
    }
    start = end + 1;
  }
  return rules;
}

// Whether a downloaded list may replace one that had `previous_rules` rules:
// an error, or nullopt when it may. A list that shrank by more than half or
// grew more than threefold is held back as a likely error page, truncation
// or mistake upstream; the previous one stays.
inline std::optional<std::string> CheckDownloadedList(std::string_view text,
                                                      size_t previous_rules) {
  if (text.empty()) {
    return "empty";
  }
  if (text.size() > kMaxListBytes) {
    return "too large";
  }
  std::string head(text.substr(0, 2048));
  std::transform(head.begin(), head.end(), head.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  if (head.find("<html") != std::string::npos ||
      head.find("<!doctype") != std::string::npos) {
    return "an HTML page";
  }
  const size_t rules = RuleCount(text);
  if (rules == 0) {
    return "no rules";
  }
  if (previous_rules > 0 &&
      (rules * 2 < previous_rules || rules > previous_rules * 3)) {
    return "rule count " + std::to_string(rules) + " against " +
           std::to_string(previous_rules) + " before";
  }
  return std::nullopt;
}

// The `!#include part.txt` lines of a list (uBO splits lists into parts the
// engine does not fetch itself): the relative names, in order.
inline std::vector<std::string> ListIncludes(std::string_view text) {
  constexpr std::string_view kInclude = "!#include ";
  std::vector<std::string> parts;
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string_view::npos) {
      end = text.size();
    }
    std::string_view line = text.substr(start, end - start);
    if (line.starts_with(kInclude)) {
      std::string_view part = line.substr(kInclude.size());
      while (!part.empty() && (part.back() == '\r' || part.back() == ' ')) {
        part.remove_suffix(1);
      }
      if (!part.empty()) {
        parts.emplace_back(part);
      }
    }
    start = end + 1;
  }
  return parts;
}

// The list with each `!#include` line replaced by its part's text, as
// mac/tools/fetch_shields_lists.py writes them; parts not in `texts` (same
// order as ListIncludes) are dropped.
inline std::string InlineIncludes(std::string_view text,
                                  const std::vector<std::string>& texts) {
  constexpr std::string_view kInclude = "!#include ";
  std::string out;
  out.reserve(text.size());
  size_t next = 0;
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string_view::npos) {
      end = text.size();
    }
    std::string_view line = text.substr(start, end - start);
    if (line.starts_with(kInclude)) {
      std::string_view part = line.substr(kInclude.size());
      while (!part.empty() && (part.back() == '\r' || part.back() == ' ')) {
        part.remove_suffix(1);
      }
      if (!part.empty()) {
        out += "! Included: ";
        out += part;
        out += '\n';
        if (next < texts.size()) {
          out += texts[next];
          if (!texts[next].empty() && texts[next].back() != '\n') {
            out += '\n';
          }
        }
        ++next;
      }
    } else {
      out += line;
      out += '\n';
    }
    start = end + 1;
  }
  return out;
}

// Start-ups a newly installed list set gets to prove itself: the browser
// counts them and, past this many without a confirmed good run, goes back to
// the previous set.
constexpr int kMaxUnconfirmedStarts = 2;

}  // namespace mori::shields

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHIELDS_CORE_H_

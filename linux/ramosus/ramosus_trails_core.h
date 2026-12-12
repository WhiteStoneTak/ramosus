// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Trails (docs/ramosus/NEXT_GEN_SPEC.md 9.3, experimental): ways through
// pages that get stronger with use and fade without it, offered only as
// "from here" suggestions; nothing moves. Pure decisions, unit tested in
// tests/ramosus_trails_test.cc.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_TRAILS_CORE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_TRAILS_CORE_H_

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "url/gurl.h"

namespace mori::workspace {

struct TrailEdge {
  std::string from, to;
  double weight = 0;
  int count = 0;
  int64_t last = 0;  // Microseconds since the Windows epoch.

  bool operator==(const TrailEdge&) const = default;
};

using TrailKey = std::pair<std::string, std::string>;  // (from, to)

inline constexpr int64_t kTrailMicrosPerDay = int64_t{86400} * 1000 * 1000;
inline constexpr int64_t kTrailHalfLife = 7 * kTrailMicrosPerDay;
inline constexpr int64_t kTrailLink = 10 * 60 * int64_t{1000} * 1000;
inline constexpr double kTrailShowAt = 3.0;
inline constexpr double kTrailForgetBelow = 0.5;
inline constexpr size_t kTrailShown = 3;
inline constexpr size_t kTrailKeyMax = 256;

// "scheme://host/path" (no query, no fragment, 256 characters at most):
// where a trail starts or ends. Empty for pages never learned from: not
// http(s), or a site the user excluded (the host or any subdomain of it).
inline std::string TrailKeyOf(const GURL& url,
                              const std::vector<std::string>& excluded = {}) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() || url.host().empty()) {
    return std::string();
  }
  const std::string host(url.host());
  for (const std::string& site : excluded) {
    if (site.empty()) {
      continue;
    }
    if (host == site || base::EndsWith(host, "." + site)) {
      return std::string();
    }
  }
  std::string key = std::string(url.scheme()) + "://" + host +
                    std::string(url.path());
  if (key.size() > kTrailKeyMax) {
    key.resize(kTrailKeyMax);
  }
  return key;
}

// The user's list ("example.com, mail.example.org") as hosts, lower case.
inline std::vector<std::string> ParseExcludedSites(std::string_view text) {
  std::vector<std::string> sites;
  for (std::string_view part : base::SplitStringPiece(
           text, ",; \n", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    std::string site = base::ToLowerASCII(part);
    if (GURL url(site); url.is_valid() && url.has_host()) {
      site = std::string(url.host());
    }
    if (base::StartsWith(site, "www.")) {
      site.erase(0, 4);
    }
    if (!site.empty() &&
        std::ranges::find(sites, site) == sites.end()) {
      sites.push_back(site);
    }
  }
  return sites;
}

// The weight now: halves every 7 days without use.
inline double DecayedWeight(const TrailEdge& edge, int64_t now) {
  const double age = static_cast<double>(std::max<int64_t>(0, now - edge.last));
  return edge.weight * std::exp2(-age / static_cast<double>(kTrailHalfLife));
}

// A use of `to` within 10 minutes after using `from` (same window): the
// edge gets one stronger (after fading).
inline TrailEdge Reinforce(const TrailEdge* existing,
                           const std::string& from,
                           const std::string& to,
                           int64_t now) {
  TrailEdge edge;
  edge.from = from;
  edge.to = to;
  if (existing) {
    edge.weight = DecayedWeight(*existing, now);
    edge.count = existing->count;
  }
  edge.weight += 1.0;
  ++edge.count;
  edge.last = now;
  return edge;
}

// Whether `to` used at `now` continues from `from` used at `from_at`.
inline bool Continues(const std::string& from,
                      int64_t from_at,
                      const std::string& to,
                      int64_t now) {
  return !from.empty() && !to.empty() && from != to && now >= from_at &&
         now - from_at <= kTrailLink;
}

// "From here": the strongest edges from `from` (weight 3 and up), at most 3.
inline std::vector<TrailEdge> FromHere(const std::map<TrailKey, TrailEdge>& edges,
                                       const std::string& from,
                                       int64_t now) {
  std::vector<TrailEdge> out;
  for (auto it = edges.lower_bound({from, std::string()});
       it != edges.end() && it->first.first == from; ++it) {
    if (DecayedWeight(it->second, now) >= kTrailShowAt) {
      out.push_back(it->second);
    }
  }
  std::ranges::sort(out, [now](const TrailEdge& a, const TrailEdge& b) {
    return DecayedWeight(a, now) > DecayedWeight(b, now);
  });
  if (out.size() > kTrailShown) {
    out.resize(kTrailShown);
  }
  return out;
}

// The weekly sweep: edges faded below 0.5.
inline std::vector<TrailKey> FadedEdges(
    const std::map<TrailKey, TrailEdge>& edges,
    int64_t now) {
  std::vector<TrailKey> faded;
  for (const auto& [key, edge] : edges) {
    if (DecayedWeight(edge, now) < kTrailForgetBelow) {
      faded.push_back(key);
    }
  }
  return faded;
}

}  // namespace mori::workspace

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_TRAILS_CORE_H_

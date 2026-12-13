// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Identity routing decisions (docs/ramosus/PROFILES_SPEC.md P3 and section 4),
// as pure functions so each one is unit tested
// (tests/ramosus_link_routing_test.cc). Nothing here touches a Profile,
// cookies, history, the network or the disk; the browser side gathers the
// inputs and applies the result behind kRamosusIdentities.
//
//   1. Link routing ("Air Traffic Control"): a link opened from another app
//      goes to an Identity (Chromium profile) and a Space by rules on the
//      host and the sending app.
//   2. Favorites sharing: a per-profile choice (own / shared) and the merge of
//      a shared Favorites group. Only Ramosus favorites (URL + title) are ever
//      merged; Chromium profiles never share cookies, passwords, history or
//      extensions.
//   3. Space Mode memory: which Spaces are Developer Spaces, and whether the
//      Studio toolbar runs for a tab.
//
// Times are int64 microseconds, stored in base::Value as decimal strings (as
// in ramosus_auto_rules_core.h), because base::Value has no int64.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_LINK_ROUTING_CORE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_LINK_ROUTING_CORE_H_

#include <array>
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

#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "url/gurl.h"

namespace mori::routing {

// ===========================================================================
// 1. Link routing (P3 Air Traffic Control)
// ===========================================================================

inline constexpr size_t kMaxRules = 200;
inline constexpr size_t kMaxHostPatternLength = 253;
inline constexpr size_t kMaxBundleIdLength = 255;
inline constexpr size_t kMaxProfileKeyLength = 255;
inline constexpr size_t kMaxSpaceIdLength = 128;

// Where a routed link opens.
struct Destination {
  // The profile directory base name ("Default", "Profile 1"), as stored in
  // ProfileAttributesStorage. Required.
  std::string profile_key;
  // A Space of that identity; empty means the Space it currently shows.
  std::string space_id;
  // Open in a Little window instead of a tab in the Space.
  bool little = false;

  bool operator==(const Destination&) const = default;
};

struct Rule {
  // "example.com" (exact host) or "*.example.com" (any subdomain, not the
  // apex, as in CSP). Empty means "any host". See NormalizeHostPattern().
  std::string match_host;
  // macOS bundle id of the app that sent the link, e.g.
  // "com.tinyspeck.slackmacgap". Empty means "any app".
  std::string source_app;
  Destination destination;

  bool operator==(const Rule&) const = default;
};

namespace internal {

inline bool IsLowerAlnum(char c) {
  return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
}

// Splits on '.', keeping empty pieces so "a..b" is visible as invalid.
inline std::vector<std::string_view> Labels(std::string_view host) {
  std::vector<std::string_view> labels;
  size_t start = 0;
  while (true) {
    const size_t dot = host.find('.', start);
    if (dot == std::string_view::npos) {
      labels.push_back(host.substr(start));
      break;
    }
    labels.push_back(host.substr(start, dot - start));
    start = dot + 1;
  }
  return labels;
}

// Canonical host for a bare host name (no scheme, path, port or userinfo),
// via GURL so IDN becomes punycode and case is folded. nullopt if invalid.
// `is_ip` reports whether the host is an IP literal.
inline std::optional<std::string> CanonicalHost(std::string_view raw,
                                                bool* is_ip) {
  if (raw.empty() || raw.size() > kMaxHostPatternLength * 4) {
    return std::nullopt;
  }
  for (char c : raw) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u <= 0x20 || u == 0x7f) {
      return std::nullopt;
    }
    switch (c) {
      case '/':
      case '\\':
      case '?':
      case '#':
      case '@':
      case ':':
      case '*':
      case '%':
      case '[':
      case ']':
        return std::nullopt;
      default:
        break;
    }
  }
  const GURL url("https://" + std::string(raw) + "/");
  if (!url.is_valid() || !url.has_host() || url.has_port() ||
      url.has_username() || url.path() != "/") {
    return std::nullopt;
  }
  std::string host(url.host());
  if (!host.empty() && host.back() == '.') {
    host.pop_back();  // "example.com." is the same host.
  }
  if (host.empty() || host.size() > kMaxHostPatternLength) {
    return std::nullopt;
  }
  *is_ip = url.HostIsIPAddress();
  for (std::string_view label : Labels(host)) {
    if (label.empty() || label.size() > 63) {
      return std::nullopt;
    }
    if (!*is_ip) {
      for (char c : label) {
        if (!IsLowerAlnum(c) && c != '-' && c != '_') {
          return std::nullopt;
        }
      }
      if (label.front() == '-' || label.back() == '-') {
        return std::nullopt;
      }
    }
  }
  return host;
}

// The host of a URL to match against, without a trailing dot.
inline std::string_view MatchableHost(const GURL& url) {
  std::string_view host = url.host();
  if (!host.empty() && host.back() == '.') {
    host.remove_suffix(1);
  }
  return host;
}

}  // namespace internal

// Normalizes a host pattern typed in the settings UI. Accepts surrounding
// whitespace and upper case; returns the canonical pattern ("example.com",
// "*.example.com", IDN in punycode) or nullopt when it is not a bare host:
//   - no scheme, path, query, port, userinfo, IPv6 literal or percent-escape;
//   - "*" only as a leading "*." and the rest must have at least 2 labels and
//     must not be an IP address ("*.com" and "*.10.0.0.1" are rejected).
inline std::optional<std::string> NormalizeHostPattern(std::string_view input) {
  std::string_view trimmed =
      base::TrimWhitespaceASCII(input, base::TrimPositions::TRIM_ALL);
  bool wildcard = false;
  if (trimmed.size() >= 2 && trimmed[0] == '*' && trimmed[1] == '.') {
    wildcard = true;
    trimmed.remove_prefix(2);
  }
  bool is_ip = false;
  std::optional<std::string> host = internal::CanonicalHost(trimmed, &is_ip);
  if (!host) {
    return std::nullopt;
  }
  if (wildcard) {
    if (is_ip || internal::Labels(*host).size() < 2) {
      return std::nullopt;
    }
    return "*." + *host;
  }
  return host;
}

// Validates a macOS bundle id (reverse-DNS: ASCII letters, digits, '-' and
// '.', at least 2 non-empty components) and folds it to lower case, because
// Launch Services compares bundle ids case-insensitively.
inline std::optional<std::string> NormalizeBundleId(std::string_view input) {
  const std::string_view trimmed =
      base::TrimWhitespaceASCII(input, base::TrimPositions::TRIM_ALL);
  if (trimmed.empty() || trimmed.size() > kMaxBundleIdLength) {
    return std::nullopt;
  }
  for (char c : trimmed) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '-' || c == '.';
    if (!ok) {
      return std::nullopt;
    }
  }
  const std::vector<std::string_view> parts = internal::Labels(trimmed);
  if (parts.size() < 2) {
    return std::nullopt;
  }
  for (std::string_view part : parts) {
    if (part.empty()) {
      return std::nullopt;
    }
  }
  return base::ToLowerASCII(trimmed);
}

// Profile keys are directory base names: no separators, no "." / "..", no
// control characters.
inline bool IsValidProfileKey(std::string_view key) {
  if (key.empty() || key.size() > kMaxProfileKeyLength || key == "." ||
      key == "..") {
    return false;
  }
  for (char c : key) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x20 || u == 0x7f || c == '/' || c == '\\' || c == ':') {
      return false;
    }
  }
  return true;
}

inline bool IsValidSpaceId(std::string_view id) {
  if (id.size() > kMaxSpaceIdLength) {
    return false;
  }
  for (char c : id) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x20 || u == 0x7f) {
      return false;
    }
  }
  return true;
}

// Returns the rule in canonical form, or nullopt when it is invalid: no
// criterion at all, a bad host pattern or bundle id, or a bad destination.
inline std::optional<Rule> NormalizeRule(const Rule& rule) {
  Rule out;
  if (rule.match_host.empty() && rule.source_app.empty()) {
    return std::nullopt;  // A catch-all would hijack every link.
  }
  if (!rule.match_host.empty()) {
    std::optional<std::string> host = NormalizeHostPattern(rule.match_host);
    if (!host) {
      return std::nullopt;
    }
    out.match_host = std::move(*host);
  }
  if (!rule.source_app.empty()) {
    std::optional<std::string> app = NormalizeBundleId(rule.source_app);
    if (!app) {
      return std::nullopt;
    }
    out.source_app = std::move(*app);
  }
  if (!IsValidProfileKey(rule.destination.profile_key) ||
      !IsValidSpaceId(rule.destination.space_id)) {
    return std::nullopt;
  }
  out.destination = rule.destination;
  return out;
}

// Whether a canonical host pattern matches a canonical host.
inline bool HostMatches(std::string_view pattern, std::string_view host) {
  if (pattern.empty() || host.empty()) {
    return false;
  }
  if (pattern.size() > 2 && pattern[0] == '*' && pattern[1] == '.') {
    const std::string_view suffix = pattern.substr(1);  // ".example.com"
    return host.size() > suffix.size() && host.ends_with(suffix);
  }
  return host == pattern;
}

enum class RuleClass { kHostAndApp = 0, kHostOnly = 1, kAppOnly = 2 };

inline RuleClass ClassOf(const Rule& normalized) {
  if (!normalized.match_host.empty() && !normalized.source_app.empty()) {
    return RuleClass::kHostAndApp;
  }
  return normalized.match_host.empty() ? RuleClass::kAppOnly
                                       : RuleClass::kHostOnly;
}

// The destination for a link opened from another app, or nullopt to keep the
// existing behaviour. Only http/https URLs route. `source_app` is the sending
// app's bundle id (empty when unknown; then app rules do not match).
// Precedence: rules with both host and app, then host only, then app only;
// within a class, list order. Invalid rules are skipped.
inline std::optional<Destination> Route(const GURL& url,
                                        std::string_view source_app,
                                        const std::vector<Rule>& rules) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return std::nullopt;
  }
  const std::string_view host = internal::MatchableHost(url);
  const std::optional<std::string> app =
      source_app.empty() ? std::nullopt : NormalizeBundleId(source_app);

  std::array<std::optional<Destination>, 3> best;
  size_t considered = 0;
  for (const Rule& raw : rules) {
    if (considered++ >= kMaxRules) {
      break;
    }
    const std::optional<Rule> rule = NormalizeRule(raw);
    if (!rule) {
      continue;
    }
    if (!rule->match_host.empty() && !HostMatches(rule->match_host, host)) {
      continue;
    }
    if (!rule->source_app.empty() && (!app || *app != rule->source_app)) {
      continue;
    }
    std::optional<Destination>& slot =
        best[static_cast<size_t>(ClassOf(*rule))];
    if (!slot) {
      slot = rule->destination;
    }
  }
  for (const std::optional<Destination>& destination : best) {
    if (destination) {
      return destination;
    }
  }
  return std::nullopt;
}

// Storage: [{"host": "*.example.com", "app": "com.x.y", "profile": "Default",
//            "space": "s1", "little": false}, ...]
inline base::ListValue SerializeRules(const std::vector<Rule>& rules) {
  base::ListValue list;
  for (const Rule& raw : rules) {
    if (list.size() >= kMaxRules) {
      break;
    }
    const std::optional<Rule> rule = NormalizeRule(raw);
    if (!rule) {
      continue;
    }
    base::DictValue item;
    if (!rule->match_host.empty()) {
      item.Set("host", rule->match_host);
    }
    if (!rule->source_app.empty()) {
      item.Set("app", rule->source_app);
    }
    item.Set("profile", rule->destination.profile_key);
    if (!rule->destination.space_id.empty()) {
      item.Set("space", rule->destination.space_id);
    }
    item.Set("little", rule->destination.little);
    list.Append(std::move(item));
  }
  return list;
}

// Strict: entries that are not dicts, have a wrongly typed field or are
// invalid after normalization are dropped; at most kMaxRules are kept.
inline std::vector<Rule> ParseRules(const base::ListValue* list) {
  std::vector<Rule> rules;
  if (!list) {
    return rules;
  }
  for (const base::Value& value : *list) {
    if (rules.size() >= kMaxRules) {
      break;
    }
    const base::DictValue* item = value.GetIfDict();
    if (!item) {
      continue;
    }
    Rule rule;
    bool ok = true;
    auto read_string = [&](std::string_view key, std::string* out) {
      const base::Value* field = item->Find(key);
      if (!field) {
        return;
      }
      if (!field->is_string()) {
        ok = false;
        return;
      }
      *out = field->GetString();
    };
    read_string("host", &rule.match_host);
    read_string("app", &rule.source_app);
    read_string("profile", &rule.destination.profile_key);
    read_string("space", &rule.destination.space_id);
    if (const base::Value* little = item->Find("little")) {
      if (little->is_bool()) {
        rule.destination.little = little->GetBool();
      } else {
        ok = false;
      }
    }
    if (!ok) {
      continue;
    }
    std::optional<Rule> normalized = NormalizeRule(rule);
    if (normalized) {
      rules.push_back(std::move(*normalized));
    }
  }
  return rules;
}

// ===========================================================================
// 2. Favorites sharing (P3)
// ===========================================================================

// Per profile: keep its own Favorites, or take part in the shared group.
// kOwn is the default; sharing is opt-in.
enum class FavoritesSharing { kOwn, kShared };

inline constexpr size_t kMaxSharedFavorites = 1000;
inline constexpr size_t kMaxFavoriteTitleLength = 1024;
inline constexpr size_t kMaxFavoriteIdLength = 128;

inline std::string_view SharingKey(FavoritesSharing sharing) {
  return sharing == FavoritesSharing::kShared ? "shared" : "own";
}

inline FavoritesSharing ParseSharing(std::string_view key) {
  return key == "shared" ? FavoritesSharing::kShared : FavoritesSharing::kOwn;
}

// Storage: {"<profile_key>": "own" | "shared"}. Invalid keys and values are
// dropped (a missing profile means kOwn).
inline std::map<std::string, FavoritesSharing> ParseSharingMap(
    const base::DictValue* dict) {
  std::map<std::string, FavoritesSharing> out;
  if (!dict) {
    return out;
  }
  for (const auto [key, value] : *dict) {
    if (!IsValidProfileKey(key) || !value.is_string()) {
      continue;
    }
    const std::string& text = value.GetString();
    if (text != "own" && text != "shared") {
      continue;
    }
    out[key] = ParseSharing(text);
  }
  return out;
}

inline base::DictValue SerializeSharingMap(
    const std::map<std::string, FavoritesSharing>& map) {
  base::DictValue dict;
  for (const auto& [key, sharing] : map) {
    if (IsValidProfileKey(key)) {
      dict.Set(key, SharingKey(sharing));
    }
  }
  return dict;
}

inline FavoritesSharing SharingFor(
    const std::map<std::string, FavoritesSharing>& map,
    const std::string& profile_key) {
  const auto it = map.find(profile_key);
  return it == map.end() ? FavoritesSharing::kOwn : it->second;
}

// One Ramosus favorite as seen by one profile. Deliberately only URL and
// title: nothing from Chromium's per-profile stores (cookies, history,
// passwords, extensions) is ever part of a shared group.
struct FavoriteEntry {
  std::string id;
  std::string url;
  std::string title;
  int64_t updated_at = 0;
  bool deleted = false;  // A tombstone, kept so a delete reaches all profiles.

  bool operator==(const FavoriteEntry&) const = default;
};

namespace internal {

inline bool IsMergeable(const FavoriteEntry& entry) {
  if (entry.id.empty() || entry.id.size() > kMaxFavoriteIdLength ||
      entry.title.size() > kMaxFavoriteTitleLength) {
    return false;
  }
  if (entry.deleted) {
    return true;  // A tombstone needs no URL.
  }
  const GURL url(entry.url);
  return url.is_valid() && url.SchemeIsHTTPOrHTTPS();
}

// True when `a` should replace `b`. Last writer wins; on equal times a
// tombstone wins; a full tie is broken by content so every profile converges
// on the same result whatever the input order.
inline bool Beats(const FavoriteEntry& a, const FavoriteEntry& b) {
  if (a.updated_at != b.updated_at) {
    return a.updated_at > b.updated_at;
  }
  if (a.deleted != b.deleted) {
    return a.deleted;
  }
  return std::tie(a.url, a.title) > std::tie(b.url, b.title);
}

}  // namespace internal

// Merges the Favorites of the profiles in a shared group. The result keeps
// tombstones (so the delete can be written back to each profile) and is in
// order of first appearance by id (profile order, then list order). Entries
// with an empty or oversize id, an oversize title, or a non-http(s) URL (for
// live entries) are dropped. At most kMaxSharedFavorites ids are kept.
inline std::vector<FavoriteEntry> MergeSharedFavorites(
    const std::vector<std::vector<FavoriteEntry>>& per_profile) {
  std::vector<FavoriteEntry> merged;
  std::map<std::string, size_t> index;
  for (const std::vector<FavoriteEntry>& entries : per_profile) {
    for (const FavoriteEntry& entry : entries) {
      if (!internal::IsMergeable(entry)) {
        continue;
      }
      const auto it = index.find(entry.id);
      if (it == index.end()) {
        if (merged.size() >= kMaxSharedFavorites) {
          continue;
        }
        index.emplace(entry.id, merged.size());
        merged.push_back(entry);
        continue;
      }
      FavoriteEntry& current = merged[it->second];
      if (internal::Beats(entry, current)) {
        current = entry;
      }
    }
  }
  return merged;
}

// The entries to show: the merge without tombstones.
inline std::vector<FavoriteEntry> VisibleFavorites(
    const std::vector<FavoriteEntry>& merged) {
  std::vector<FavoriteEntry> visible;
  for (const FavoriteEntry& entry : merged) {
    if (!entry.deleted) {
      visible.push_back(entry);
    }
  }
  return visible;
}

// One profile's turn in the shared group, run when that profile is loaded
// (its windows are restored) and when the user turns sharing on. Nothing is
// ever removed from a profile: a favorite this profile had published before
// and no longer has is "declined" (the user removed it here), so it is never
// added back to this profile, while the other profiles keep their copies.
struct ProfileFavoritesSync {
  // The group to store: the old group merged with this profile's favorites.
  std::vector<FavoriteEntry> group;
  // The ids this profile has now (stored, to notice removals next time).
  std::vector<std::string> published;
  // The ids removed from this profile: never added back to it.
  std::vector<std::string> declined;
  // Group favorites this profile lacks, to add to it (in group order).
  std::vector<FavoriteEntry> to_add;
};

inline constexpr size_t kMaxDeclinedFavorites = 1000;

// `own` is what the profile has now (id, url, title; updated_at and deleted
// are ignored). An empty `own` says nothing about removals (a profile whose
// favorites were not restored must not decline the whole group). `now` is
// the time stamp for favorites that are new or changed in this profile.
inline ProfileFavoritesSync SyncProfileFavorites(
    const std::vector<FavoriteEntry>& group,
    const std::vector<FavoriteEntry>& own,
    const std::vector<std::string>& published_before,
    const std::vector<std::string>& declined_before,
    int64_t now) {
  ProfileFavoritesSync result;
  std::map<std::string, const FavoriteEntry*> in_group;
  for (const FavoriteEntry& entry : group) {
    in_group.emplace(entry.id, &entry);
  }
  std::vector<FavoriteEntry> own_timed;
  std::set<std::string> own_ids;
  for (const FavoriteEntry& raw : own) {
    FavoriteEntry entry = raw;
    entry.deleted = false;
    if (!internal::IsMergeable(entry) || !own_ids.insert(entry.id).second ||
        own_ids.size() > kMaxSharedFavorites) {
      continue;
    }
    // Unchanged favorites keep the group's time, so the next profile's
    // unchanged copy does not count as a newer edit.
    const auto it = in_group.find(entry.id);
    entry.updated_at = it != in_group.end() && !it->second->deleted &&
                               it->second->url == entry.url &&
                               it->second->title == entry.title
                           ? it->second->updated_at
                           : now;
    own_timed.push_back(entry);
    result.published.push_back(entry.id);
  }
  result.group = MergeSharedFavorites({group, own_timed});

  std::set<std::string> declined;
  for (const std::string& id : declined_before) {
    if (!own_ids.contains(id)) {
      declined.insert(id);  // Added here again: no longer declined.
    }
  }
  if (!own_ids.empty()) {
    for (const std::string& id : published_before) {
      if (!own_ids.contains(id)) {
        declined.insert(id);
      }
    }
  }
  for (const std::string& id : declined) {
    if (result.declined.size() >= kMaxDeclinedFavorites) {
      break;
    }
    result.declined.push_back(id);
  }
  for (const FavoriteEntry& entry : VisibleFavorites(result.group)) {
    if (!own_ids.contains(entry.id) && !declined.contains(entry.id)) {
      result.to_add.push_back(entry);
    }
  }
  return result;
}

// Storage of the group: [{"id", "url", "title", "updated_at": "<int64>",
// "deleted": bool}]; invalid entries are dropped, at most
// kMaxSharedFavorites.
inline base::ListValue SerializeFavorites(
    const std::vector<FavoriteEntry>& entries) {
  base::ListValue list;
  for (const FavoriteEntry& entry : entries) {
    if (list.size() >= kMaxSharedFavorites ||
        !internal::IsMergeable(entry)) {
      continue;
    }
    base::DictValue item;
    item.Set("id", entry.id);
    item.Set("url", entry.url);
    item.Set("title", entry.title);
    item.Set("updated_at", base::NumberToString(entry.updated_at));
    item.Set("deleted", entry.deleted);
    list.Append(std::move(item));
  }
  return list;
}

inline std::vector<FavoriteEntry> ParseFavorites(const base::ListValue* list) {
  std::vector<FavoriteEntry> out;
  if (!list) {
    return out;
  }
  for (const base::Value& value : *list) {
    if (out.size() >= kMaxSharedFavorites) {
      break;
    }
    const base::DictValue* item = value.GetIfDict();
    if (!item) {
      continue;
    }
    const std::string* id = item->FindString("id");
    const std::string* url = item->FindString("url");
    const std::string* title = item->FindString("title");
    const std::string* time = item->FindString("updated_at");
    int64_t updated_at = 0;
    if (!id || !url || !title || !time ||
        !base::StringToInt64(*time, &updated_at)) {
      continue;
    }
    FavoriteEntry entry{*id, *url, *title, updated_at,
                        item->FindBool("deleted").value_or(false)};
    if (internal::IsMergeable(entry)) {
      out.push_back(std::move(entry));
    }
  }
  return out;
}

// A list of ids ({"<profile_key>": ["id", ...]}), as stored for published
// and declined favorites. Wrongly typed entries are dropped.
inline std::map<std::string, std::vector<std::string>> ParseIdLists(
    const base::DictValue* dict) {
  std::map<std::string, std::vector<std::string>> out;
  if (!dict) {
    return out;
  }
  for (const auto [key, value] : *dict) {
    const base::ListValue* list = value.GetIfList();
    if (!IsValidProfileKey(key) || !list) {
      continue;
    }
    std::vector<std::string>& ids = out[key];
    for (const base::Value& id : *list) {
      if (ids.size() >= kMaxSharedFavorites) {
        break;
      }
      if (id.is_string() && !id.GetString().empty() &&
          id.GetString().size() <= kMaxFavoriteIdLength) {
        ids.push_back(id.GetString());
      }
    }
  }
  return out;
}

inline base::DictValue SerializeIdLists(
    const std::map<std::string, std::vector<std::string>>& lists) {
  base::DictValue dict;
  for (const auto& [key, ids] : lists) {
    if (!IsValidProfileKey(key) || ids.empty()) {
      continue;
    }
    base::ListValue list;
    for (const std::string& id : ids) {
      if (list.size() >= kMaxSharedFavorites) {
        break;
      }
      list.Append(id);
    }
    dict.Set(key, std::move(list));
  }
  return dict;
}

namespace internal {

// A query parameter name that may carry a secret (a sign-in link, an API
// key, a one-time code). Deliberately broad: a favorite that loses a
// harmless parameter still opens its site; a token that crosses into another
// profile cannot be taken back.
inline bool LooksSecretParam(std::string_view name) {
  const std::string lower = base::ToLowerASCII(name);
  for (std::string_view word :
       {"token", "auth", "code", "key", "secret", "session", "sig", "pass",
        "pwd", "otp", "state", "ticket", "nonce", "jwt", "sid", "login"}) {
    if (lower.find(word) != std::string::npos) {
      return true;
    }
  }
  return false;
}

}  // namespace internal

// The address of a pinned tab as it may be shared with other profiles, and
// hashed into the favorite's id: http(s) only, without user name, password
// and fragment ("#inbox/…" changes as the user moves inside the page), and
// without query parameters that look like secrets (LooksSecretParam). The
// rest of the query stays (a video's "?v=…" is the favorite). nullopt for
// anything that is not a valid http(s) URL.
inline std::optional<std::string> ShareableFavoriteUrl(const GURL& url) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return std::nullopt;
  }
  GURL::Replacements replacements;
  replacements.ClearUsername();
  replacements.ClearPassword();
  replacements.ClearRef();
  std::string query;
  if (url.has_query()) {
    const std::string_view all = url.query();
    size_t start = 0;
    while (start <= all.size()) {
      size_t end = all.find('&', start);
      if (end == std::string_view::npos) {
        end = all.size();
      }
      const std::string_view piece = all.substr(start, end - start);
      const std::string_view name = piece.substr(0, piece.find('='));
      if (!piece.empty() && !internal::LooksSecretParam(name)) {
        if (!query.empty()) {
          query += '&';
        }
        query.append(piece);
      }
      start = end + 1;
    }
    if (query.empty()) {
      replacements.ClearQuery();
    } else {
      replacements.SetQueryStr(query);
    }
  }
  const GURL out = url.ReplaceComponents(replacements);
  if (!out.is_valid() || !out.SchemeIsHTTPOrHTTPS()) {
    return std::nullopt;
  }
  return out.spec();
}

// The group without what only `key` contributed: entries whose id `key`
// published and no other profile has published. Used when `key` goes back
// to Own and when its profile is deleted, so a profile that joins later
// never receives what a profile that left shared (its consent is
// withdrawn). Entries another profile also has (it received them, or had
// them itself) stay: that profile shares them now.
inline std::vector<FavoriteEntry> WithoutSoleContributions(
    const std::vector<FavoriteEntry>& group,
    const std::map<std::string, std::vector<std::string>>& published,
    const std::string& key) {
  const auto mine = published.find(key);
  if (mine == published.end()) {
    return group;
  }
  std::set<std::string> others;
  for (const auto& [other_key, ids] : published) {
    if (other_key != key) {
      others.insert(ids.begin(), ids.end());
    }
  }
  const std::set<std::string> sole_ids = [&] {
    std::set<std::string> ids;
    for (const std::string& id : mine->second) {
      if (!others.contains(id)) {
        ids.insert(id);
      }
    }
    return ids;
  }();
  std::vector<FavoriteEntry> out;
  for (const FavoriteEntry& entry : group) {
    if (!sole_ids.contains(entry.id)) {
      out.push_back(entry);
    }
  }
  return out;
}

// ===========================================================================
// 3. Space Mode memory (PROFILES_SPEC section 4)
// ===========================================================================
//
// Developer Mode is stored on the Space itself (ramosus_spaces_core.h
// Space::developer), not in a separate map. ParseSpaceModes,
// SerializeSpaceModes and SpaceModeFor are kept only as the unit-tested,
// documented format for a cross-profile Space-mode map, should one be needed
// (none is read or written today); ShouldStudioRunFor is used by
// ramosus_studio.cc.

inline constexpr size_t kMaxSpaceModes = 500;

struct SpaceMode {
  bool developer = false;

  bool operator==(const SpaceMode&) const = default;
};

// Storage: {"<space_id>": {"developer": true}}. Non-dict values, a wrongly
// typed "developer" and invalid ids are dropped; at most kMaxSpaceModes.
inline std::map<std::string, SpaceMode> ParseSpaceModes(
    const base::DictValue* dict) {
  std::map<std::string, SpaceMode> out;
  if (!dict) {
    return out;
  }
  for (const auto [key, value] : *dict) {
    if (out.size() >= kMaxSpaceModes) {
      break;
    }
    if (key.empty() || !IsValidSpaceId(key)) {
      continue;
    }
    const base::DictValue* item = value.GetIfDict();
    if (!item) {
      continue;
    }
    SpaceMode mode;
    if (const base::Value* developer = item->Find("developer")) {
      if (!developer->is_bool()) {
        continue;
      }
      mode.developer = developer->GetBool();
    }
    out[key] = mode;
  }
  return out;
}

// Only non-default modes are written, so the stored dict stays small.
inline base::DictValue SerializeSpaceModes(
    const std::map<std::string, SpaceMode>& modes) {
  base::DictValue dict;
  for (const auto& [key, mode] : modes) {
    if (dict.size() >= kMaxSpaceModes) {
      break;
    }
    if (key.empty() || !IsValidSpaceId(key) || !mode.developer) {
      continue;
    }
    base::DictValue item;
    item.Set("developer", true);
    dict.Set(key, std::move(item));
  }
  return dict;
}

inline SpaceMode SpaceModeFor(const std::map<std::string, SpaceMode>& modes,
                              const std::string& space_id) {
  const auto it = modes.find(space_id);
  return it == modes.end() ? SpaceMode() : it->second;
}

// Whether the Studio toolbar runs for a tab. In a Developer Space it runs for
// any http(s) tab; elsewhere only for dev targets (see
// ramosus_studio_core.h IsDevTarget(), computed by the caller).
inline bool ShouldStudioRunFor(const SpaceMode& space_mode,
                               const GURL& url,
                               bool url_is_dev_target) {
  if (space_mode.developer && url.is_valid() && url.SchemeIsHTTPOrHTTPS()) {
    return true;
  }
  return url_is_dev_target;
}

}  // namespace mori::routing

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_LINK_ROUTING_CORE_H_

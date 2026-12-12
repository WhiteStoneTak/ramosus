// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Ramosus Studio (docs/ramosus/STUDIO_SPEC.md): pure decisions — dev-target
// detection (section 2), the Level 1 toolbar model (section 3), spacing snap
// and source locations (section 5.1). Header-only and free of //net and Views
// so it is unit tested in tests/ramosus_studio_test.cc with only //base and
// //url.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_CORE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_CORE_H_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "url/gurl.h"

namespace mori::studio {

// ---------------------------------------------------------------------------
// 2. Dev-target decision
// ---------------------------------------------------------------------------

// What Studio does with a tab, decided from its URL alone.
enum class TargetKind {
  kAuto,        // Loopback (or *.test when enabled): Level 1 toolbar at once.
  kSuggest,     // Private network: offer once with a chip, never auto-switch;
                // it may be a router or a NAS rather than the user's own app.
  kOptIn,       // *.test while the setting is off: only the manual command.
  kRegistered,  // Matches a pattern the user registered (Vercel Preview etc).
  kNone,        // Any other site: only ⌘⇧D or the ⋯ menu.
};

struct TargetRules {
  // "Treat *.test as a dev target" (off by default, spec section 2).
  bool test_tld_auto = false;
  // User-registered patterns, see NormalizeTargetPattern() for the grammar.
  // Invalid entries are ignored rather than matched loosely.
  std::vector<std::string> registered;
};

// Patterns longer than this are refused; a host name is at most 253 bytes and
// the rest is room for "*." and ":65535".
inline constexpr size_t kMaxTargetPatternLength = 270;

namespace internal {

// Lowercases and drops one trailing dot, so "LocalHost." and "localhost"
// compare equal. GURL already lowercases hosts; patterns typed by a person do
// not go through GURL.
inline std::string CanonicalHost(std::string_view host) {
  std::string out = base::ToLowerASCII(host);
  if (!out.empty() && out.back() == '.') {
    out.pop_back();
  }
  return out;
}

inline bool EndsWithLabel(std::string_view host, std::string_view suffix) {
  // `suffix` includes its leading dot (".test"); the host must have at least
  // one label before it, so a bare "test" never matches.
  return host.size() > suffix.size() && host.ends_with(suffix);
}

// Strict dotted-decimal IPv4 ("10.0.0.1"). GURL canonicalizes every IPv4
// spelling (hex, octal, "127.1") to this form before we see it, so the strict
// parser is enough and avoids pulling in //net.
inline std::optional<std::array<uint8_t, 4>> ParseIPv4(std::string_view host) {
  std::array<uint8_t, 4> out{};
  size_t part = 0;
  size_t i = 0;
  while (part < 4) {
    if (i >= host.size()) {
      return std::nullopt;
    }
    int value = 0;
    size_t digits = 0;
    while (i < host.size() && host[i] >= '0' && host[i] <= '9') {
      value = value * 10 + (host[i] - '0');
      ++digits;
      ++i;
      if (digits > 3 || value > 255) {
        return std::nullopt;
      }
    }
    if (digits == 0) {
      return std::nullopt;
    }
    out[part++] = static_cast<uint8_t>(value);
    if (part < 4) {
      if (i >= host.size() || host[i] != '.') {
        return std::nullopt;
      }
      ++i;
    }
  }
  if (i != host.size()) {
    return std::nullopt;
  }
  return out;
}

inline bool IsLoopbackIPv4(const std::array<uint8_t, 4>& ip) {
  return ip[0] == 127;  // 127.0.0.0/8
}

inline bool IsPrivateIPv4(const std::array<uint8_t, 4>& ip) {
  return ip[0] == 10 ||                                   // 10.0.0.0/8
         (ip[0] == 172 && ip[1] >= 16 && ip[1] <= 31) ||  // 172.16.0.0/12
         (ip[0] == 192 && ip[1] == 168);                  // 192.168.0.0/16
}

// Parses a decimal port 1..65535 with no sign or spaces.
inline std::optional<int> ParsePort(std::string_view text) {
  if (text.empty() || text.size() > 5) {
    return std::nullopt;
  }
  int value = 0;
  for (char c : text) {
    if (c < '0' || c > '9') {
      return std::nullopt;
    }
    value = value * 10 + (c - '0');
  }
  if (value < 1 || value > 65535) {
    return std::nullopt;
  }
  return value;
}

// Host name characters a pattern may contain (already lowercased). IPv6
// literals are written in brackets and checked separately.
inline bool IsHostChar(char c) {
  return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
         c == '.' || c == '_';
}

struct ParsedPattern {
  bool wildcard = false;  // "*.example.com": subdomains only, not the apex.
  std::string host;       // Without "*." ; IPv6 keeps its brackets.
  std::optional<int> port;
};

inline std::optional<ParsedPattern> ParsePattern(std::string_view raw) {
  std::string text = base::ToLowerASCII(
      base::TrimWhitespaceASCII(raw, base::TRIM_ALL));
  if (text.empty() || text.size() > kMaxTargetPatternLength) {
    return std::nullopt;
  }
  ParsedPattern out;
  std::string_view rest(text);
  if (rest.starts_with("*.")) {
    out.wildcard = true;
    rest.remove_prefix(2);
  }
  std::string_view host = rest;
  std::string_view port;
  if (rest.starts_with("[")) {
    // IPv6 literal, e.g. "[::1]:3000". No wildcard on addresses.
    const size_t close = rest.find(']');
    if (out.wildcard || close == std::string_view::npos || close < 2) {
      return std::nullopt;
    }
    host = rest.substr(0, close + 1);
    std::string_view after = rest.substr(close + 1);
    if (!after.empty()) {
      if (after.front() != ':') {
        return std::nullopt;
      }
      port = after.substr(1);
      if (port.empty()) {
        return std::nullopt;
      }
    }
    for (char c : host.substr(1, host.size() - 2)) {
      if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || c == ':' ||
            c == '.')) {
        return std::nullopt;
      }
    }
  } else {
    const size_t colon = rest.find(':');
    if (colon != std::string_view::npos) {
      host = rest.substr(0, colon);
      port = rest.substr(colon + 1);
      if (port.empty()) {
        return std::nullopt;
      }
    }
    if (host.empty() || host.front() == '.' || host.find("..") !=
        std::string_view::npos) {
      return std::nullopt;
    }
    for (char c : host) {
      if (!IsHostChar(c)) {  // Rejects "*" in the middle, "/", "@", spaces.
        return std::nullopt;
      }
    }
    if (out.wildcard) {
      // "*.app" or "*" alone would turn whole TLDs (or the web) into Studio
      // targets; require at least two labels after the wildcard.
      if (host.find('.') == std::string_view::npos) {
        return std::nullopt;
      }
      // A wildcard over an IPv4 address makes no sense.
      if (ParseIPv4(CanonicalHost(host))) {
        return std::nullopt;
      }
    }
  }
  if (!port.empty()) {
    out.port = ParsePort(port);
    if (!out.port) {
      return std::nullopt;
    }
  }
  out.host = CanonicalHost(host);
  if (out.host.empty()) {
    return std::nullopt;
  }
  return out;
}

inline bool PatternMatches(const ParsedPattern& pattern,
                           std::string_view host,
                           int port) {
  if (pattern.port && *pattern.port != port) {
    return false;
  }
  if (pattern.wildcard) {
    return host.size() > pattern.host.size() + 1 &&
           host.ends_with(pattern.host) &&
           host[host.size() - pattern.host.size() - 1] == '.';
  }
  return host == pattern.host;
}

}  // namespace internal

// Returns the canonical spelling of a user-typed pattern, or nullopt when it
// is not one. Grammar: [ "*." ] host [ ":" port ], where host is a DNS name,
// a dotted IPv4 address, or a bracketed IPv6 literal. "*." matches strict
// subdomains only ("*.vercel.app" matches "x.vercel.app", not "vercel.app").
// Without a port any port matches. Schemes and paths are refused so the
// settings UI can tell the user instead of silently matching nothing.
inline std::optional<std::string> NormalizeTargetPattern(std::string_view raw) {
  const auto parsed = internal::ParsePattern(raw);
  if (!parsed) {
    return std::nullopt;
  }
  std::string out = parsed->wildcard ? "*." + parsed->host : parsed->host;
  if (parsed->port) {
    out += ":" + base::NumberToString(*parsed->port);
  }
  return out;
}

inline TargetKind DecideTarget(const GURL& url, const TargetRules& rules) {
  // Studio drives pages through CDP; only web pages served over HTTP(S) are
  // candidates. file:, chrome:, data:, blob:, about: etc. never are.
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() || url.host().empty()) {
    return TargetKind::kNone;
  }
  const std::string host = internal::CanonicalHost(url.host());
  const int port = url.EffectiveIntPort();

  std::optional<std::array<uint8_t, 4>> ipv4;
  if (url.HostIsIPAddress()) {
    ipv4 = internal::ParseIPv4(host);
  }

  // Loopback is the user's own machine.
  if (host == "localhost" || internal::EndsWithLabel(host, ".localhost") ||
      host == "[::1]" || (ipv4 && internal::IsLoopbackIPv4(*ipv4))) {
    return TargetKind::kAuto;
  }

  // An explicit registration wins over the softer defaults below: the user
  // said this host is theirs (e.g. a NAS-hosted staging box or a .test site
  // while the .test setting is off).
  for (const std::string& raw : rules.registered) {
    const auto pattern = internal::ParsePattern(raw);
    if (pattern && internal::PatternMatches(*pattern, host, port)) {
      return TargetKind::kRegistered;
    }
  }

  if (internal::EndsWithLabel(host, ".test")) {
    return rules.test_tld_auto ? TargetKind::kAuto : TargetKind::kOptIn;
  }

  if ((ipv4 && internal::IsPrivateIPv4(*ipv4)) ||
      internal::EndsWithLabel(host, ".local")) {
    return TargetKind::kSuggest;
  }
  return TargetKind::kNone;
}

// True when Studio turns the toolbar on by itself (spec section 2 name).
// kSuggest and kOptIn need a user action first.
inline bool IsDevTarget(const GURL& url, const TargetRules& rules) {
  const TargetKind kind = DecideTarget(url, rules);
  return kind == TargetKind::kAuto || kind == TargetKind::kRegistered;
}

// ---------------------------------------------------------------------------
// 3. Level 1 toolbar model
// ---------------------------------------------------------------------------

enum class Mode { kDesign, kDebug, kTest };

struct ToolbarState {
  int errors = 0;
  int warnings = 0;
  int viewport_width = 0;
  int viewport_height = 0;
  Mode mode = Mode::kDesign;
};

inline const char* ModeLabel(Mode mode) {
  switch (mode) {
    case Mode::kDesign:
      return "Design";
    case Mode::kDebug:
      return "Debug";
    case Mode::kTest:
      return "Test";
  }
  return "Design";
}

// Design → Debug → Test → Design, for a single key that cycles modes.
inline Mode NextMode(Mode mode) {
  switch (mode) {
    case Mode::kDesign:
      return Mode::kDebug;
    case Mode::kDebug:
      return Mode::kTest;
    case Mode::kTest:
      return Mode::kDesign;
  }
  return Mode::kDesign;
}

namespace internal {
inline std::string CountLabel(int count,
                              std::string_view one,
                              std::string_view many) {
  return base::NumberToString(count) + " " +
         std::string(count == 1 ? one : many);
}
}  // namespace internal

// "No issues", "1 error", "3 errors", "2 warnings", "1 error · 2 warnings".
// Negative counts (never expected) are treated as zero.
inline std::string IssuesLabel(int errors, int warnings) {
  errors = std::max(errors, 0);
  warnings = std::max(warnings, 0);
  if (errors == 0 && warnings == 0) {
    return "No issues";
  }
  std::string out;
  if (errors > 0) {
    out = internal::CountLabel(errors, "error", "errors");
  }
  if (warnings > 0) {
    if (!out.empty()) {
      out += " \u00B7 ";  // Middle dot, as elsewhere in the Ramosus chrome.
    }
    out += internal::CountLabel(warnings, "warning", "warnings");
  }
  return out;
}

// "1280 × 800" (U+00D7). Empty when the size is not known yet, so the
// toolbar can hide the chip instead of showing "0 × 0".
inline std::string ViewportLabel(int width, int height) {
  if (width <= 0 || height <= 0) {
    return std::string();
  }
  return base::NumberToString(width) + " \u00D7 " +
         base::NumberToString(height);
}

// One line for the accessible name / tooltip of the whole toolbar:
// "3 errors · 1280 × 800 · Design".
inline std::string ToolbarSummary(const ToolbarState& state) {
  std::string out = IssuesLabel(state.errors, state.warnings);
  const std::string viewport =
      ViewportLabel(state.viewport_width, state.viewport_height);
  if (!viewport.empty()) {
    out += " \u00B7 " + viewport;
  }
  out += " \u00B7 ";
  out += ModeLabel(state.mode);
  return out;
}

// ---------------------------------------------------------------------------
// 5.1 Spacing snap
// ---------------------------------------------------------------------------

// docs/ramosus/SPACING.md scale plus the larger layout steps.
inline constexpr std::array<double, 9> kSpacingScale = {0,  4,  8,  12, 16,
                                                        24, 32, 48, 64};
// A drag within this many CSS px of a step snaps to it.
inline constexpr double kDefaultSnapThreshold = 2.0;
// Page tokens beyond this are almost certainly not spacing (e.g. 9999px
// radius hacks) and are ignored as snap targets.
inline constexpr double kMaxSnapToken = 1024.0;

// Snaps a dragged spacing value (CSS px) to the nearest step of the Ramosus
// scale merged with the page's own spacing tokens (resolved CSS variable
// values). Within `threshold` of the nearest step it snaps; otherwise the raw
// value is returned unchanged, so free values stay possible.
//
// Hysteresis: pass the step the handle is currently held at as `held`. It is
// kept until the pointer moves more than twice the threshold away, so a value
// that sits between two steps does not flicker between snapping and not.
// Negative values (negative margins) snap by magnitude and keep their sign.
inline double SnapToScale(double px,
                          const std::vector<double>& page_tokens,
                          double threshold = kDefaultSnapThreshold,
                          std::optional<double> held = std::nullopt) {
  if (!std::isfinite(px) || !std::isfinite(threshold) || threshold < 0) {
    return px;
  }
  const double sign = px < 0 ? -1.0 : 1.0;
  const double magnitude = std::fabs(px);

  std::vector<double> candidates(kSpacingScale.begin(), kSpacingScale.end());
  for (double token : page_tokens) {
    if (std::isfinite(token) && token >= 0 && token <= kMaxSnapToken) {
      candidates.push_back(token);
    }
  }
  std::sort(candidates.begin(), candidates.end());

  if (held && std::isfinite(*held)) {
    const double held_magnitude = std::fabs(*held);
    const bool held_is_step =
        std::any_of(candidates.begin(), candidates.end(),
                    [&](double c) { return c == held_magnitude; });
    if (held_is_step && std::fabs(magnitude - held_magnitude) <=
                            2 * threshold) {
      return sign * held_magnitude;
    }
  }

  // Ties go to the smaller step (candidates are sorted, strict <).
  double best = candidates.front();
  double best_distance = std::fabs(magnitude - best);
  for (double c : candidates) {
    const double distance = std::fabs(magnitude - c);
    if (distance < best_distance) {
      best = c;
      best_distance = distance;
    }
  }
  if (best_distance <= threshold) {
    return sign * best;
  }
  return px;
}

// ---------------------------------------------------------------------------
// 5.1 Source locations (Vite + React build plugin attribute)
// ---------------------------------------------------------------------------

// The DOM attribute the Ramosus Vite plugin writes on JSX elements.
inline constexpr char kSourceAttribute[] = "data-ramosus-src";
inline constexpr size_t kMaxSourcePathLength = 512;

// "src/components/Activity.tsx:24:5" — a project-relative path, a 1-based
// line and a 1-based column.
struct SourceLocation {
  std::string path;
  int line = 0;
  int column = 0;

  bool operator==(const SourceLocation&) const = default;
};

namespace internal {
// Positive decimal, no sign, no leading zero, below ten million.
inline std::optional<int> ParsePositive(std::string_view text) {
  if (text.empty() || text.size() > 7 || text.front() == '0') {
    return std::nullopt;
  }
  int value = 0;
  for (char c : text) {
    if (c < '0' || c > '9') {
      return std::nullopt;
    }
    value = value * 10 + (c - '0');
  }
  return value;
}
}  // namespace internal

// Parses the attribute value. The value comes from the page, so it is
// untrusted: only project-relative paths are accepted and a path may never
// leave the project folder. Refused: empty, absolute ("/x", "C:\x", "~/x"),
// any ".." or "." segment (one leading "./" is dropped), empty segments,
// backslashes, colons inside the path, control characters, non-numeric or
// zero line/column, and paths longer than kMaxSourcePathLength.
inline std::optional<SourceLocation> ParseSourceAttribute(
    std::string_view value) {
  // Split from the right: path:line:column.
  const size_t column_colon = value.rfind(':');
  if (column_colon == std::string_view::npos) {
    return std::nullopt;
  }
  const size_t line_colon =
      column_colon == 0 ? std::string_view::npos
                        : value.rfind(':', column_colon - 1);
  if (line_colon == std::string_view::npos) {
    return std::nullopt;
  }
  const auto line = internal::ParsePositive(
      value.substr(line_colon + 1, column_colon - line_colon - 1));
  const auto column = internal::ParsePositive(value.substr(column_colon + 1));
  if (!line || !column) {
    return std::nullopt;
  }

  std::string_view path = value.substr(0, line_colon);
  if (path.starts_with("./")) {
    path.remove_prefix(2);
  }
  if (path.empty() || path.size() > kMaxSourcePathLength) {
    return std::nullopt;
  }
  if (path.front() == '/' || path.front() == '~') {
    return std::nullopt;
  }
  for (unsigned char c : path) {
    // ':' covers drive letters and URLs ("C:", "file://"); '\\' covers
    // Windows separators that could smuggle "..\".
    if (c < 0x20 || c == 0x7f || c == ':' || c == '\\') {
      return std::nullopt;
    }
  }
  size_t start = 0;
  while (start <= path.size()) {
    size_t end = path.find('/', start);
    if (end == std::string_view::npos) {
      end = path.size();
    }
    const std::string_view segment = path.substr(start, end - start);
    if (segment.empty() || segment == "." || segment == "..") {
      return std::nullopt;
    }
    start = end + 1;
  }
  return SourceLocation{std::string(path), *line, *column};
}

// "src/components/Activity.tsx:24:5", the inverse of ParseSourceAttribute.
inline std::string FormatSourceLocation(const SourceLocation& location) {
  return location.path + ":" + base::NumberToString(location.line) + ":" +
         base::NumberToString(location.column);
}

}  // namespace mori::studio

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_CORE_H_

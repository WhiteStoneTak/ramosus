// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Ramosus Studio Agent handoff (docs/ramosus/STUDIO_SPEC.md 5.3, ST3): the
// Handoff Bundle, the cleaning it goes through before it leaves the browser
// (clipboard or project folder), its Markdown, and the per-element layout
// diff behind Visual Diff. Pure functions, no AI: everything here is rule
// based. Unit tested in tests/ramosus_studio_handoff_test.cc.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_HANDOFF_CORE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_HANDOFF_CORE_H_

#include <stddef.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/strings/escape.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "url/gurl.h"

namespace mori::studio::handoff {

// Size caps (STUDIO_SPEC 5.3): enough for an agent to act on, small enough
// to paste. Anything cut is announced in Bundle::notices.
inline constexpr size_t kMaxOuterHtml = 4 * 1024;
inline constexpr size_t kMaxConsoleText = 1024;
inline constexpr size_t kMaxConsoleEntries = 30;
inline constexpr size_t kMaxNetworkEntries = 30;
inline constexpr size_t kMaxUrl = 2048;
inline constexpr size_t kMaxTitle = 200;
inline constexpr char kRedacted[] = "[redacted]";
inline constexpr char kCut[] = "… [truncated]";

struct NameValue {
  std::string name, value;
  bool operator==(const NameValue&) const = default;
};

struct ConsoleEntry {
  std::string level;  // "error", "warning", "info", "log", "debug".
  std::string text;
  std::string source_url;
  int line = 0;  // 1-based; 0 when unknown.
  bool operator==(const ConsoleEntry&) const = default;
};

struct NetworkEntry {
  std::string method;
  std::string url;
  int status = 0;  // 0 when the request never got a response.
  double duration_ms = 0;
  std::string error;  // e.g. "net::ERR_CONNECTION_REFUSED"; empty if none.
  bool operator==(const NetworkEntry&) const = default;
};

struct SourceCandidate {
  std::string path;
  int line = 0;
  int column = 0;
  bool operator==(const SourceCandidate&) const = default;
};

struct CssOverride {
  std::string selector, property, before, after;
  bool operator==(const CssOverride&) const = default;
};

// STUDIO_SPEC 5.3 Handoff Bundle. Lists are chronological (oldest first) for
// console and network; parent_chain is closest parent first.
struct Bundle {
  std::string page_url;
  std::string title;
  int viewport_width = 0;
  int viewport_height = 0;
  double device_scale = 1;
  std::string color_scheme;  // "light" or "dark".
  std::string locale;
  std::string user_note;
  std::string selector;
  std::string outer_html_excerpt;
  std::vector<NameValue> computed;
  std::vector<std::string> parent_chain;
  std::vector<ConsoleEntry> console;
  std::vector<NetworkEntry> network;
  std::vector<SourceCandidate> source_candidates;
  std::vector<CssOverride> css_overrides;
  std::string screenshot_path;
  std::vector<std::string> diagnoses;  // Rule-based, plain sentences.
  // Filled by Sanitize(): what was cut, for the reader of the Markdown.
  std::vector<std::string> notices;
  bool operator==(const Bundle&) const = default;
};

// ---------------------------------------------------------------------------
// Sanitising.

// Same names as mori::workspace::share::SensitiveParam
// (ramosus_share_core.h). Mirrored instead of included because that header
// pulls in //net, and because SanitizeForShare refuses localhost, which is
// exactly where Studio's pages live. Keep the two lists in step.
inline bool SensitiveParam(std::string_view name) {
  const std::string lower = base::ToLowerASCII(base::UnescapeBinaryURLComponent(
      name, base::UnescapeRule::REPLACE_PLUS_WITH_SPACE));
  static constexpr const char* kNames[] = {
      "token",    "access_token", "id_token", "refresh_token", "auth",
      "authorization", "code",    "state",    "session",       "sessionid",
      "sid",      "jsessionid",   "phpsessid", "key",          "apikey",
      "api_key",  "password",     "passwd",   "pwd",           "secret",
      "signature", "sig",         "awsaccesskeyid", "fbclid",  "gclid"};
  for (const char* sensitive : kNames) {
    if (lower == sensitive) {
      return true;
    }
  }
  return base::StartsWith(lower, "x-amz-") ||
         base::StartsWith(lower, "x-goog-") || base::StartsWith(lower, "utm_");
}

// Length of the parameter separator at `at`, or 0. Besides a bare '&' this
// takes the HTML-escaped forms Element.outerHTML writes inside attribute
// values ("&amp;", "&#38;", "&#x26;"): split on '&' alone, the pair after
// "?a=1&amp;code=SECRET" would be named "amp;code" and kept.
inline size_t ParamSeparatorAt(std::string_view params, size_t at) {
  if (at >= params.size() || params[at] != '&') {
    return 0;
  }
  for (std::string_view escaped : {std::string_view("&amp;"),
                                   std::string_view("&#38;"),
                                   std::string_view("&#x26;")}) {
    if (params.size() - at >= escaped.size() &&
        base::EqualsCaseInsensitiveASCII(params.substr(at, escaped.size()),
                                         escaped)) {
      return escaped.size();
    }
  }
  return 1;
}

// "a=1&token=2" -> "a=1". Works for queries and for fragments that carry
// parameters (OAuth implicit flows put access_token in the fragment). Each
// kept pair keeps the separator it had, so escaped HTML stays escaped.
inline std::string FilterParams(std::string_view params, bool* changed) {
  std::string out;
  std::string_view separator;  // In front of the pair being read.
  size_t i = 0;
  while (i <= params.size()) {
    size_t end = i;
    while (end < params.size() && !ParamSeparatorAt(params, end)) {
      ++end;
    }
    const std::string_view pair = params.substr(i, end - i);
    if (!pair.empty()) {
      if (SensitiveParam(pair.substr(0, pair.find('=')))) {
        *changed = true;
      } else {
        if (!out.empty()) {
          out += separator;
        }
        out += pair;
      }
    }
    if (end >= params.size()) {
      break;
    }
    const size_t length = ParamSeparatorAt(params, end);
    // A separator before the first kept pair, or a run of them, is kept
    // once (the old split dropped empty pairs the same way).
    if (!pair.empty() || separator.empty()) {
      separator = params.substr(end, length);
    }
    i = end + length;
  }
  return out;
}

// Cuts to at most `max` bytes on a UTF-8 boundary, ending with kCut. Returns
// false if nothing had to be cut. A cut result is never longer than `max`,
// so cutting again changes nothing.
inline bool Cut(std::string* text, size_t max) {
  if (text->size() <= max) {
    return false;
  }
  const size_t marker = sizeof(kCut) - 1;
  std::string out(
      base::TruncateUTF8ToByteSize(*text, max > marker ? max - marker : 0));
  out += kCut;
  *text = std::move(out);
  return true;
}

// Unlike SanitizeForShare this keeps localhost and private hosts (the page
// under development is usually one) and keeps the rest of the URL; it only
// takes secrets out: user info, secret query and fragment parameters.
// Strings that are not http(s)/ws(s) URLs come back unchanged.
inline std::string CleanUrl(std::string_view in) {
  GURL url{in};
  if (!url.is_valid() || !(url.SchemeIsHTTPOrHTTPS() || url.SchemeIsWSOrWSS())) {
    return std::string(in);
  }
  bool changed = false;
  GURL::Replacements replacements;
  if (url.has_username() || url.has_password()) {
    replacements.ClearUsername();
    replacements.ClearPassword();
    changed = true;
  }
  std::string query, ref;
  if (url.has_query()) {
    query = FilterParams(url.query(), &changed);
    if (query.empty()) {
      replacements.ClearQuery();
    } else {
      replacements.SetQueryStr(query);
    }
  }
  if (url.has_ref() && url.ref().find('=') != std::string_view::npos &&
      !base::StartsWith(url.ref(), ":~:")) {
    // Hash routers: "#/reset?token=…" keeps its route.
    const std::string_view whole = url.ref();
    const size_t mark = whole.find('?');
    ref = mark == std::string_view::npos
              ? FilterParams(whole, &changed)
              : std::string(whole.substr(0, mark + 1)) +
                    FilterParams(whole.substr(mark + 1), &changed);
    if (ref.ends_with('?')) {
      ref.pop_back();
    }
    if (ref.empty()) {
      replacements.ClearRef();
    } else {
      replacements.SetRefStr(ref);
    }
  }
  std::string out = changed ? url.ReplaceComponents(replacements).spec()
                            : std::string(in);
  Cut(&out, kMaxUrl);
  return out;
}

// URLs written inside free text (console messages, error strings).
inline std::string CleanUrlsInText(std::string_view text) {
  static constexpr std::string_view kStarts[] = {"http://", "https://",
                                                 "ws://", "wss://"};
  const std::string lower = base::ToLowerASCII(text);
  std::string out;
  size_t i = 0;
  while (i < text.size()) {
    size_t start = std::string::npos;
    for (std::string_view prefix : kStarts) {
      start = std::min(start, lower.find(prefix, i));
    }
    if (start == std::string::npos) {
      break;
    }
    size_t end = start;
    while (end < text.size()) {
      const char c = text[end];
      if (base::IsAsciiWhitespace(c) ||
          std::string_view("\"'<>()[]{}`").find(c) != std::string_view::npos) {
        break;
      }
      ++end;
    }
    out.append(text.substr(i, start - i));
    out += CleanUrl(text.substr(start, end - start));
    i = end;
  }
  out.append(text.substr(std::min(i, text.size())));
  return out;
}

inline bool HeaderNameChar(char c) {
  return base::IsAsciiAlphaNumeric(c) || c == '-' || c == '_';
}

// Removes the values of credential headers wherever they are written:
// "Cookie: a=1; b=2", "\"authorization\": \"Bearer x\"", "document.cookie =
// 'a=1'", and bare "Bearer <token>". Errs on the side of removing too much:
// an unquoted value runs to the end of the line.
inline std::string RedactHeaders(std::string_view text) {
  static constexpr std::string_view kNames[] = {
      "proxy-authorization", "set-cookie", "authorization", "cookie",
      "x-api-key",           "x-auth-token", "x-csrf-token"};
  std::string out(text);
  for (std::string_view name : kNames) {
    size_t from = 0;
    while (true) {
      const std::string lower = base::ToLowerASCII(out);
      const size_t at = lower.find(name, from);
      if (at == std::string::npos) {
        break;
      }
      size_t i = at + name.size();
      from = i;
      if ((at > 0 && HeaderNameChar(out[at - 1])) ||
          (i < out.size() && HeaderNameChar(out[i]))) {
        continue;
      }
      if (i < out.size() && (out[i] == '"' || out[i] == '\'')) {
        ++i;
      }
      while (i < out.size() && (out[i] == ' ' || out[i] == '\t')) {
        ++i;
      }
      if (i >= out.size() || (out[i] != ':' && out[i] != '=')) {
        continue;
      }
      ++i;
      while (i < out.size() && (out[i] == ' ' || out[i] == '\t')) {
        ++i;
      }
      size_t begin = i, end = i;
      if (i < out.size() && (out[i] == '"' || out[i] == '\'')) {
        const char quote = out[i];
        begin = i + 1;
        end = begin;
        while (end < out.size() && out[end] != quote && out[end] != '\n') {
          end += out[end] == '\\' ? 2 : 1;
        }
        end = std::min(end, out.size());
      } else {
        while (end < out.size() && out[end] != '\n' && out[end] != '\r') {
          ++end;
        }
      }
      if (end > begin) {
        out.replace(begin, end - begin, kRedacted);
        from = begin + sizeof(kRedacted) - 1;
      }
    }
  }
  // "Bearer <token>" / "Basic <token>" without a header name in front.
  for (std::string_view scheme : {std::string_view("bearer "),
                                  std::string_view("basic ")}) {
    size_t from = 0;
    while (true) {
      const std::string lower = base::ToLowerASCII(out);
      const size_t at = lower.find(scheme, from);
      if (at == std::string::npos) {
        break;
      }
      const size_t begin = at + scheme.size();
      from = begin;
      if (at > 0 && base::IsAsciiAlphaNumeric(out[at - 1])) {
        continue;
      }
      size_t end = begin;
      while (end < out.size() &&
             (base::IsAsciiAlphaNumeric(out[end]) ||
              std::string_view("-._~+/=").find(out[end]) !=
                  std::string_view::npos)) {
        ++end;
      }
      // Ordinary words after "basic " ("basic usage") are left alone:
      // tokens are long.
      if (end - begin >= 12 && out.compare(begin, end - begin, kRedacted)) {
        out.replace(begin, end - begin, kRedacted);
        from = begin + sizeof(kRedacted) - 1;
      }
    }
  }
  return out;
}

inline std::string CleanText(std::string_view text) {
  return RedactHeaders(CleanUrlsInText(text));
}

// Finds attribute `name` inside one tag (between '<' and '>'). Returns the
// value's [begin, end) in `tag`, or false.
inline bool FindAttribute(std::string_view tag, std::string_view name,
                          size_t* begin, size_t* end) {
  const std::string lower = base::ToLowerASCII(tag);
  size_t from = 0;
  while (true) {
    const size_t at = lower.find(name, from);
    if (at == std::string::npos) {
      return false;
    }
    from = at + name.size();
    if (at == 0 || !base::IsAsciiWhitespace(tag[at - 1])) {
      continue;
    }
    size_t i = at + name.size();
    while (i < tag.size() && base::IsAsciiWhitespace(tag[i])) {
      ++i;
    }
    if (i >= tag.size() || tag[i] != '=') {
      continue;
    }
    ++i;
    while (i < tag.size() && base::IsAsciiWhitespace(tag[i])) {
      ++i;
    }
    if (i < tag.size() && (tag[i] == '"' || tag[i] == '\'')) {
      const char quote = tag[i];
      *begin = i + 1;
      const size_t close = tag.find(quote, *begin);
      *end = close == std::string_view::npos ? tag.size() : close;
    } else {
      *begin = i;
      *end = i;
      while (*end < tag.size() && !base::IsAsciiWhitespace(tag[*end]) &&
             tag[*end] != '>' && tag[*end] != '/') {
        ++*end;
      }
    }
    return true;
  }
}

// Values of password fields in an outerHTML excerpt. A tag cut off before
// its end might be a password field whose type we never saw, so its value
// goes too.
inline std::string RedactPasswordInputs(std::string_view html) {
  std::string out(html);
  size_t from = 0;
  while (true) {
    const size_t at = base::ToLowerASCII(out).find("<input", from);
    if (at == std::string::npos) {
      break;
    }
    const size_t close = out.find('>', at);
    const size_t tag_end = close == std::string::npos ? out.size() : close;
    std::string_view tag(out);
    tag = tag.substr(at, tag_end - at);
    bool secret = close == std::string::npos;
    size_t begin = 0, end = 0;
    if (FindAttribute(tag, "type", &begin, &end) &&
        base::EqualsCaseInsensitiveASCII(tag.substr(begin, end - begin),
                                         "password")) {
      secret = true;
    }
    if (FindAttribute(tag, "autocomplete", &begin, &end)) {
      const std::string value =
          base::ToLowerASCII(tag.substr(begin, end - begin));
      if (value.find("password") != std::string::npos) {
        secret = true;
      }
    }
    from = tag_end;
    if (secret && FindAttribute(tag, "value", &begin, &end) && end > begin &&
        tag.substr(begin, end - begin) != kRedacted) {
      out.replace(at + begin, end - begin, kRedacted);
      from = at + begin + sizeof(kRedacted) - 1;
    }
  }
  return out;
}

// The query and parameter-carrying fragment of a URL written in an
// attribute, relative or not ("/reset?token=abc", "?code=x#state=y",
// "#/cb?access_token=t"). Absolute http(s)/ws(s) URLs go through CleanUrl,
// which also drops user info. Anything without '?' or '#' is unchanged.
inline std::string CleanUrlInAttribute(std::string_view value) {
  const std::string_view trimmed =
      base::TrimWhitespaceASCII(value, base::TRIM_ALL);
  const GURL absolute{trimmed};
  if (absolute.is_valid() &&
      (absolute.SchemeIsHTTPOrHTTPS() || absolute.SchemeIsWSOrWSS())) {
    return CleanUrl(value);
  }
  const size_t hash = value.find('#');
  const size_t question = value.find('?');
  if (question == std::string_view::npos && hash == std::string_view::npos) {
    return std::string(value);
  }
  bool changed = false;
  std::string out;
  const size_t query_end = hash == std::string_view::npos ? value.size() : hash;
  if (question != std::string_view::npos && question < query_end) {
    out = std::string(value.substr(0, question));
    const std::string query = FilterParams(
        value.substr(question + 1, query_end - question - 1), &changed);
    if (!query.empty()) {
      out += "?" + query;
    }
  } else {
    out = std::string(value.substr(0, query_end));
  }
  if (hash != std::string_view::npos) {
    const std::string_view ref = value.substr(hash + 1);
    if (ref.find('=') != std::string_view::npos &&
        !base::StartsWith(ref, ":~:")) {
      const size_t mark = ref.find('?');
      std::string cleaned =
          mark == std::string_view::npos
              ? FilterParams(ref, &changed)
              : std::string(ref.substr(0, mark + 1)) +
                    FilterParams(ref.substr(mark + 1), &changed);
      if (cleaned.ends_with('?')) {
        cleaned.pop_back();
      }
      if (!cleaned.empty()) {
        out += "#" + cleaned;
      }
    } else {
      out += "#";
      out += ref;
    }
  }
  return changed ? out : std::string(value);
}

// Attribute names whose value is a URL (or, for srcset, a list of them).
inline bool UrlAttribute(std::string_view lower_name) {
  static constexpr std::string_view kNames[] = {
      "href",   "src",        "action", "formaction", "srcset", "poster",
      "cite",   "background", "ping",   "data",       "xlink:href",
      "manifest", "longdesc", "codebase"};
  for (std::string_view name : kNames) {
    if (lower_name == name) {
      return true;
    }
  }
  return base::StartsWith(lower_name, "data-");
}

// A name that says its value is a credential: "csrf_token", "csrf-token",
// "authenticity_token", "data-api-key", "xsrf"... Broader than
// SensitiveParam on purpose: it is matched by substring, and only decides
// whether an attribute value is hidden, not whether a URL is cut. Short
// names that are everyday UI words ("state", "code": Radix and others write
// data-state="open") are left out.
inline bool SecretName(std::string_view name) {
  std::string lower = base::ToLowerASCII(name);
  if (base::StartsWith(lower, "data-")) {
    lower = lower.substr(5);
  }
  for (std::string_view exact :
       {std::string_view("key"), std::string_view("auth"),
        std::string_view("sid"), std::string_view("pwd"),
        std::string_view("sig")}) {
    if (lower == exact) {
      return true;
    }
  }
  static constexpr std::string_view kParts[] = {
      "token",  "csrf",   "xsrf",     "secret",  "password", "passwd",
      "apikey", "api_key", "api-key", "session", "nonce",    "authenticity",
      "credential", "signature", "private"};
  for (std::string_view part : kParts) {
    if (lower.find(part) != std::string::npos) {
      return true;
    }
  }
  return false;
}

struct TagAttribute {
  std::string_view name;
  size_t begin = 0, end = 0;  // Value range in the whole text; empty if none.
  bool has_value = false;
};

// Reads the attributes of the tag whose name starts at `i` (just after '<').
// Quote aware, so a '>' inside a quoted value does not end the tag. Returns
// the index just past the tag (or text.size() when it was cut off).
inline size_t ReadTag(std::string_view text, size_t i, std::string_view* tag,
                      std::vector<TagAttribute>* attributes) {
  const size_t name_begin = i;
  while (i < text.size() && !base::IsAsciiWhitespace(text[i]) &&
         text[i] != '>' && text[i] != '/') {
    ++i;
  }
  *tag = text.substr(name_begin, i - name_begin);
  while (i < text.size()) {
    while (i < text.size() &&
           (base::IsAsciiWhitespace(text[i]) || text[i] == '/')) {
      ++i;
    }
    if (i >= text.size()) {
      break;
    }
    if (text[i] == '>') {
      return i + 1;
    }
    TagAttribute attribute;
    const size_t attr_begin = i;
    while (i < text.size() && !base::IsAsciiWhitespace(text[i]) &&
           text[i] != '=' && text[i] != '>' && text[i] != '/') {
      ++i;
    }
    attribute.name = text.substr(attr_begin, i - attr_begin);
    size_t j = i;
    while (j < text.size() && base::IsAsciiWhitespace(text[j])) {
      ++j;
    }
    if (j < text.size() && text[j] == '=') {
      ++j;
      while (j < text.size() && base::IsAsciiWhitespace(text[j])) {
        ++j;
      }
      attribute.has_value = true;
      if (j < text.size() && (text[j] == '"' || text[j] == '\'')) {
        const char quote = text[j];
        attribute.begin = j + 1;
        const size_t close = text.find(quote, attribute.begin);
        attribute.end = close == std::string_view::npos ? text.size() : close;
        i = close == std::string_view::npos ? text.size() : close + 1;
      } else {
        attribute.begin = j;
        attribute.end = j;
        while (attribute.end < text.size() &&
               !base::IsAsciiWhitespace(text[attribute.end]) &&
               text[attribute.end] != '>') {
          ++attribute.end;
        }
        i = attribute.end;
      }
    }
    if (!attribute.name.empty()) {
      attributes->push_back(attribute);
    } else if (i == attr_begin) {
      ++i;  // A stray character such as '=': step over it.
    }
  }
  return text.size();
}

// Secrets carried by tags in an outerHTML excerpt, other than password
// fields (RedactPasswordInputs): the query and fragment parameters of URL
// attributes, relative ones included; the value of hidden inputs and of
// inputs with a credential name (csrf_token, authenticity_token); the
// content of <meta> tags named like csrf-token; and data-* attributes named
// like a credential. Idempotent.
inline std::string RedactTagSecrets(std::string_view html) {
  struct Replacement {
    size_t begin, end;
    std::string text;
  };
  std::vector<Replacement> replacements;
  size_t i = 0;
  while (i < html.size()) {
    const size_t lt = html.find('<', i);
    if (lt == std::string_view::npos || lt + 1 >= html.size()) {
      break;
    }
    if (!base::IsAsciiAlpha(html[lt + 1])) {
      i = lt + 1;
      continue;
    }
    std::string_view tag;
    std::vector<TagAttribute> attributes;
    i = ReadTag(html, lt + 1, &tag, &attributes);
    const std::string tag_name = base::ToLowerASCII(tag);
    auto value_of = [&](std::string_view name) -> std::string {
      for (const TagAttribute& a : attributes) {
        if (a.has_value && base::EqualsCaseInsensitiveASCII(a.name, name)) {
          return base::ToLowerASCII(html.substr(a.begin, a.end - a.begin));
        }
      }
      return std::string();
    };
    const bool hidden_input =
        tag_name == "input" &&
        (value_of("type") == "hidden" || SecretName(value_of("name")) ||
         SecretName(value_of("id")));
    const std::string meta_name =
        value_of("name") + " " + value_of("property") + " " +
        value_of("http-equiv");
    const bool secret_meta = tag_name == "meta" && SecretName(meta_name);
    for (const TagAttribute& a : attributes) {
      if (!a.has_value || a.end <= a.begin) {
        continue;
      }
      const std::string name = base::ToLowerASCII(a.name);
      const std::string_view value = html.substr(a.begin, a.end - a.begin);
      if (value == kRedacted) {
        continue;
      }
      if ((hidden_input && name == "value") ||
          (secret_meta && name == "content") ||
          (base::StartsWith(name, "data-") && SecretName(name))) {
        replacements.push_back({a.begin, a.end, kRedacted});
        continue;
      }
      if (!UrlAttribute(name)) {
        continue;
      }
      std::string cleaned;
      if (name == "srcset") {
        // "a.png?token=1 1x, b.png 2x": each candidate's URL is the part
        // before its first space.
        std::vector<std::string> parts;
        for (std::string_view candidate : base::SplitStringPiece(
                 value, ",", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL)) {
          const size_t lead = candidate.find_first_not_of(" \t\n\r\f");
          if (lead == std::string_view::npos) {
            parts.emplace_back(candidate);
            continue;
          }
          size_t space = candidate.find_first_of(" \t\n\r\f", lead);
          if (space == std::string_view::npos) {
            space = candidate.size();
          }
          parts.push_back(
              std::string(candidate.substr(0, lead)) +
              CleanUrlInAttribute(candidate.substr(lead, space - lead)) +
              std::string(candidate.substr(space)));
        }
        cleaned = base::JoinString(parts, ",");
      } else {
        cleaned = CleanUrlInAttribute(value);
      }
      if (cleaned != value) {
        replacements.push_back({a.begin, a.end, std::move(cleaned)});
      }
    }
  }
  std::string out(html);
  for (auto it = replacements.rbegin(); it != replacements.rend(); ++it) {
    out.replace(it->begin, it->end - it->begin, it->text);
  }
  return out;
}

// One line, no control characters, at most kMaxTitle bytes (cf.
// CleanShareTitle).
inline std::string OneLine(std::string_view text, size_t max) {
  std::string out;
  for (char c : text) {
    if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) {
      c = ' ';
    }
    if (c == ' ' && (out.empty() || out.back() == ' ')) {
      continue;
    }
    out.push_back(c);
  }
  base::TrimWhitespaceASCII(out, base::TRIM_ALL, &out);
  Cut(&out, max);
  return out;
}

// Everything that leaves the browser goes through this. Idempotent: a
// sanitised Bundle sanitises to itself (notices are not repeated).
// Before cleaning, very long text is first cut (without a marker) to a few
// times its cap, which bounds the work; the real cut with its notice comes
// after cleaning.
inline void PreCut(std::string* text, size_t cap) {
  if (text->size() > 8 * cap) {
    *text = std::string(base::TruncateUTF8ToByteSize(*text, 8 * cap));
  }
}

inline Bundle Sanitize(Bundle in) {
  Bundle b = std::move(in);
  PreCut(&b.outer_html_excerpt, kMaxOuterHtml);
  b.page_url = CleanUrl(b.page_url);
  b.title = OneLine(b.title, kMaxTitle);

  b.outer_html_excerpt = RedactHeaders(CleanUrlsInText(
      RedactTagSecrets(RedactPasswordInputs(b.outer_html_excerpt))));
  if (Cut(&b.outer_html_excerpt, kMaxOuterHtml)) {
    b.notices.push_back("Element HTML cut to 4 KB.");
  }

  if (b.console.size() > kMaxConsoleEntries) {
    const size_t dropped = b.console.size() - kMaxConsoleEntries;
    b.console.erase(b.console.begin(), b.console.begin() + dropped);
    b.notices.push_back(base::StringPrintf(
        "Console: %zu older entries left out (kept the %zu most recent).",
        dropped, kMaxConsoleEntries));
  }
  size_t cut_messages = 0;
  for (ConsoleEntry& entry : b.console) {
    entry.level = OneLine(entry.level, 16);
    PreCut(&entry.text, kMaxConsoleText);
    entry.text = CleanText(entry.text);
    entry.source_url = CleanUrl(entry.source_url);
    if (Cut(&entry.text, kMaxConsoleText)) {
      ++cut_messages;
    }
  }
  if (cut_messages) {
    b.notices.push_back(base::StringPrintf(
        "Console: %zu message%s cut to 1 KB.", cut_messages,
        cut_messages == 1 ? "" : "s"));
  }

  if (b.network.size() > kMaxNetworkEntries) {
    const size_t dropped = b.network.size() - kMaxNetworkEntries;
    b.network.erase(b.network.begin(), b.network.begin() + dropped);
    b.notices.push_back(base::StringPrintf(
        "Network: %zu older requests left out (kept the %zu most recent).",
        dropped, kMaxNetworkEntries));
  }
  for (NetworkEntry& entry : b.network) {
    entry.method = OneLine(entry.method, 16);
    entry.url = CleanUrl(entry.url);
    PreCut(&entry.error, kMaxConsoleText);
    entry.error = OneLine(CleanText(entry.error), kMaxConsoleText);
  }

  for (std::string& diagnosis : b.diagnoses) {
    diagnosis = CleanText(diagnosis);
  }
  return b;
}

// ---------------------------------------------------------------------------
// Markdown.

// A number for people: "2", "1.5".
inline std::string Num(double value) {
  const double rounded = std::round(value * 10) / 10;
  if (rounded == std::floor(rounded)) {
    return base::NumberToString(static_cast<long long>(rounded));
  }
  return base::StringPrintf("%.1f", rounded);
}

// `text` as an inline code span that survives backticks inside it.
inline std::string Code(std::string_view text) {
  size_t run = 0, longest = 0;
  for (char c : text) {
    run = c == '`' ? run + 1 : 0;
    longest = std::max(longest, run);
  }
  const std::string ticks(longest + 1, '`');
  const bool pad = !text.empty() && (text.front() == '`' || text.back() == '`');
  return ticks + (pad ? " " : "") + std::string(text) + (pad ? " " : "") +
         ticks;
}

// A fenced block whose fence cannot be closed by the content.
inline std::string Fenced(std::string_view lang, std::string_view body) {
  size_t run = 0, longest = 0;
  for (char c : body) {
    run = c == '`' ? run + 1 : 0;
    longest = std::max(longest, run);
  }
  const std::string fence(std::max<size_t>(3, longest + 1), '`');
  std::string out = fence + std::string(lang) + "\n" + std::string(body);
  if (out.back() != '\n') {
    out += '\n';
  }
  return out + fence + "\n";
}

// Continuation lines of a list item stay inside the item.
inline std::string Indented(std::string_view text) {
  std::string out;
  for (char c : text) {
    out += c;
    if (c == '\n') {
      out += "  ";
    }
  }
  return out;
}

inline std::string SourceText(const SourceCandidate& source) {
  std::string out = source.path;
  if (source.line > 0) {
    out += ":" + base::NumberToString(source.line);
    if (source.column > 0) {
      out += ":" + base::NumberToString(source.column);
    }
  }
  return out;
}

// STUDIO_SPEC 5.3: only what explains layout and look. The rank is the
// order in the Markdown.
inline int ComputedRank(std::string_view name) {
  static constexpr const char* kOrder[] = {
      "display", "position", "top", "right", "bottom", "left", "box-sizing",
      "width", "height", "min-width", "min-height", "max-width", "max-height",
      "margin", "margin-top", "margin-right", "margin-bottom", "margin-left",
      "padding", "padding-top", "padding-right", "padding-bottom",
      "padding-left", "gap", "row-gap", "column-gap", "flex",
      "flex-direction", "flex-wrap", "flex-grow", "flex-shrink",
      "flex-basis", "justify-content", "align-items", "align-self",
      "align-content", "grid-template-columns", "grid-template-rows",
      "grid-column", "grid-row", "grid-auto-flow", "font", "font-family",
      "font-size", "font-weight", "line-height", "color",
      "background-color"};
  for (size_t i = 0; i < std::size(kOrder); ++i) {
    if (name == kOrder[i]) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

// Browser defaults say nothing about why an element looks the way it does.
inline bool DefaultComputed(std::string_view name, std::string_view value) {
  if (name == "display" || name == "color" || name == "font-family" ||
      name == "font-size") {
    return false;
  }
  if (value.empty() || value == "normal" || value == "auto" ||
      value == "none" || value == "0px") {
    return true;
  }
  static constexpr std::pair<const char*, const char*> kDefaults[] = {
      {"position", "static"},       {"box-sizing", "content-box"},
      {"flex-direction", "row"},    {"flex-wrap", "nowrap"},
      {"flex-grow", "0"},           {"flex-shrink", "1"},
      {"grid-auto-flow", "row"},    {"font-weight", "400"},
      {"background-color", "rgba(0, 0, 0, 0)"},
      {"background-color", "transparent"}};
  for (const auto& [default_name, default_value] : kDefaults) {
    if (name == default_name && value == default_value) {
      return true;
    }
  }
  return false;
}

inline std::vector<NameValue> InterestingComputed(
    const std::vector<NameValue>& computed) {
  std::vector<NameValue> out;
  for (const NameValue& item : computed) {
    const std::string name = base::ToLowerASCII(item.name);
    if (ComputedRank(name) < 0 || DefaultComputed(name, item.value)) {
      continue;
    }
    bool seen = false;
    for (const NameValue& kept : out) {
      seen = seen || kept.name == name;
    }
    if (!seen) {
      out.push_back({name, item.value});
    }
  }
  std::stable_sort(out.begin(), out.end(),
                   [](const NameValue& a, const NameValue& b) {
                     return ComputedRank(a.name) < ComputedRank(b.name);
                   });
  return out;
}

inline bool FailedRequest(const NetworkEntry& entry) {
  return !entry.error.empty() || entry.status == 0 || entry.status >= 400;
}

inline bool ConsoleProblem(const ConsoleEntry& entry) {
  const std::string level = base::ToLowerASCII(entry.level);
  return level == "error" || level == "warning" || level == "warn" ||
         level == "assert";
}

// The document an agent reads (clipboard or .ramosus/handoff/<time>.md).
// Sanitises first, so no caller can hand out an uncleaned Bundle.
inline std::string ToMarkdown(const Bundle& raw) {
  const Bundle b = Sanitize(raw);
  std::string out = "# Ramosus Studio handoff";
  if (!b.title.empty()) {
    out += ": " + b.title;
  }
  out += "\n\n## What I want\n\n";
  out += b.user_note.empty() ? "(No note.)" : b.user_note;
  out += "\n\n## Where\n\n";
  out += "- URL: " + (b.page_url.empty() ? "(unknown)" : b.page_url) + "\n";
  if (b.viewport_width > 0 && b.viewport_height > 0) {
    out += "- Viewport: " + base::NumberToString(b.viewport_width) + "x" +
           base::NumberToString(b.viewport_height) + " CSS px @" +
           Num(b.device_scale) + "x\n";
  }
  if (!b.color_scheme.empty()) {
    out += "- Color scheme: " + b.color_scheme + "\n";
  }
  if (!b.locale.empty()) {
    out += "- Locale: " + b.locale + "\n";
  }

  if (!b.selector.empty() || !b.source_candidates.empty() ||
      !b.outer_html_excerpt.empty()) {
    out += "\n## Element\n\n";
    if (!b.source_candidates.empty()) {
      out += "Source candidates (most likely first):\n\n";
      for (const SourceCandidate& source : b.source_candidates) {
        out += "- " + Code(SourceText(source)) + "\n";
      }
      out += "\n";
    }
    if (!b.selector.empty()) {
      out += "Selector: " + Code(b.selector) + "\n\n";
    }
    if (!b.outer_html_excerpt.empty()) {
      out += Fenced("html", b.outer_html_excerpt) + "\n";
    }
    out.pop_back();
  }

  if (!b.css_overrides.empty()) {
    out += "\n## Overrides to apply in source\n\n";
    std::string diff;
    std::vector<std::string> selectors;
    for (const CssOverride& item : b.css_overrides) {
      if (std::find(selectors.begin(), selectors.end(), item.selector) ==
          selectors.end()) {
        selectors.push_back(item.selector);
      }
    }
    for (const std::string& selector : selectors) {
      diff += " " + selector + " {\n";
      for (const CssOverride& item : b.css_overrides) {
        if (item.selector != selector) {
          continue;
        }
        if (!item.before.empty()) {
          diff += "-  " + item.property + ": " + item.before + ";\n";
        }
        if (!item.after.empty()) {
          diff += "+  " + item.property + ": " + item.after + ";\n";
        }
      }
      diff += " }\n";
    }
    out += Fenced("diff", diff);
  }

  const std::vector<NameValue> computed = InterestingComputed(b.computed);
  if (!computed.empty()) {
    out += "\n## Computed\n\n";
    for (const NameValue& item : computed) {
      out += "- " + item.name + ": " + item.value + "\n";
    }
  }

  if (!b.parent_chain.empty()) {
    out += "\n## Parents (closest first)\n\n";
    for (const std::string& parent : b.parent_chain) {
      out += "- " + Code(parent) + "\n";
    }
  }

  std::string console;
  for (const ConsoleEntry& entry : b.console) {
    if (!ConsoleProblem(entry)) {
      continue;
    }
    console += "- [" + base::ToLowerASCII(entry.level) + "] " +
               Indented(entry.text);
    if (!entry.source_url.empty()) {
      console += " (" + entry.source_url;
      if (entry.line > 0) {
        console += ":" + base::NumberToString(entry.line);
      }
      console += ")";
    }
    console += "\n";
  }
  if (!console.empty()) {
    out += "\n## Console errors\n\n" + console;
  }

  if (!b.network.empty()) {
    out += "\n## Network (failed first)\n\n";
    for (bool failed : {true, false}) {
      for (const NetworkEntry& entry : b.network) {
        if (FailedRequest(entry) != failed) {
          continue;
        }
        out += "- " + (entry.method.empty() ? "GET" : entry.method) + " " +
               (entry.status ? base::NumberToString(entry.status) : "(failed)") +
               " " + entry.url + " " + Num(entry.duration_ms) + " ms";
        if (!entry.error.empty()) {
          out += ": " + entry.error;
        }
        out += "\n";
      }
    }
  }

  if (!b.screenshot_path.empty()) {
    out += "\n## Screenshot\n\n" + Code(b.screenshot_path) + "\n";
  }

  if (!b.diagnoses.empty()) {
    out += "\n## Diagnoses (rule-based candidates)\n\n";
    for (const std::string& diagnosis : b.diagnoses) {
      out += "- " + Indented(diagnosis) + "\n";
    }
  }

  if (!b.notices.empty()) {
    out += "\n## Notes\n\n";
    for (const std::string& notice : b.notices) {
      out += "- " + notice + "\n";
    }
  }
  return out;
}

// ---------------------------------------------------------------------------
// Visual Diff: per-element layout before and after an HMR update or reload
// (STUDIO_SPEC 5.3). Boxes are in CSS px.

struct Box {
  std::string key;  // Stable node path, e.g. "body>main>div.card:nth(2)".
  double x = 0, y = 0, w = 0, h = 0;
  std::array<double, 4> margin{};   // top, right, bottom, left.
  std::array<double, 4> padding{};  // top, right, bottom, left.
  double font_size = 0;
  std::string color, background;
};

// A difference counts when it is at least this large; smaller ones are
// sub-pixel noise from layout rounding.
struct Thresholds {
  double position = 1;
  double size = 1;
  double spacing = 1;
  double font = 1;
};

enum class ChangeKind {
  kMoved,
  kResized,
  kSpacing,
  kFont,
  kColor,
  kAdded,
  kRemoved,
};

struct Change {
  std::string key;
  ChangeKind kind = ChangeKind::kMoved;
  std::string before_text, after_text;
  bool operator==(const Change&) const = default;
};

inline bool Differs(double a, double b, double tolerance) {
  // A hair under the tolerance still counts as the tolerance: 0.1 + 0.9.
  return std::abs(a - b) >= tolerance - 1e-6;
}

inline std::string BoxText(const Box& box) {
  return "x=" + Num(box.x) + " y=" + Num(box.y) + " " + Num(box.w) + "x" +
         Num(box.h);
}

inline void SpacingChanges(const char* what,
                           const std::array<double, 4>& before,
                           const std::array<double, 4>& after,
                           double tolerance,
                           std::vector<std::string>* before_parts,
                           std::vector<std::string>* after_parts) {
  static constexpr const char* kSides[] = {"top", "right", "bottom", "left"};
  for (size_t i = 0; i < 4; ++i) {
    if (Differs(before[i], after[i], tolerance)) {
      const std::string name = std::string(what) + "-" + kSides[i];
      before_parts->push_back(name + " " + Num(before[i]));
      after_parts->push_back(name + " " + Num(after[i]));
    }
  }
}

// Order: boxes present before, in their order (changes, then removals in
// place); then boxes that are new, in their order. Within a box: moved,
// resized, spacing, font, color. Duplicate keys: the first one wins.
inline std::vector<Change> Diff(const std::vector<Box>& before,
                                const std::vector<Box>& after,
                                Thresholds thresholds = {}) {
  std::map<std::string, const Box*> after_by_key, before_by_key;
  for (const Box& box : after) {
    after_by_key.emplace(box.key, &box);
  }
  for (const Box& box : before) {
    before_by_key.emplace(box.key, &box);
  }
  std::vector<Change> changes;
  for (const Box& old_box : before) {
    if (before_by_key[old_box.key] != &old_box) {
      continue;
    }
    auto found = after_by_key.find(old_box.key);
    if (found == after_by_key.end()) {
      changes.push_back({old_box.key, ChangeKind::kRemoved, BoxText(old_box),
                         ""});
      continue;
    }
    const Box& new_box = *found->second;
    if (Differs(old_box.x, new_box.x, thresholds.position) ||
        Differs(old_box.y, new_box.y, thresholds.position)) {
      changes.push_back({old_box.key, ChangeKind::kMoved,
                         "x=" + Num(old_box.x) + " y=" + Num(old_box.y),
                         "x=" + Num(new_box.x) + " y=" + Num(new_box.y)});
    }
    if (Differs(old_box.w, new_box.w, thresholds.size) ||
        Differs(old_box.h, new_box.h, thresholds.size)) {
      changes.push_back({old_box.key, ChangeKind::kResized,
                         Num(old_box.w) + "x" + Num(old_box.h),
                         Num(new_box.w) + "x" + Num(new_box.h)});
    }
    std::vector<std::string> before_parts, after_parts;
    SpacingChanges("margin", old_box.margin, new_box.margin,
                   thresholds.spacing, &before_parts, &after_parts);
    SpacingChanges("padding", old_box.padding, new_box.padding,
                   thresholds.spacing, &before_parts, &after_parts);
    if (!before_parts.empty()) {
      changes.push_back({old_box.key, ChangeKind::kSpacing,
                         base::JoinString(before_parts, ", "),
                         base::JoinString(after_parts, ", ")});
    }
    if (Differs(old_box.font_size, new_box.font_size, thresholds.font)) {
      changes.push_back({old_box.key, ChangeKind::kFont,
                         Num(old_box.font_size) + "px",
                         Num(new_box.font_size) + "px"});
    }
    before_parts.clear();
    after_parts.clear();
    if (old_box.color != new_box.color) {
      before_parts.push_back("color " + old_box.color);
      after_parts.push_back("color " + new_box.color);
    }
    if (old_box.background != new_box.background) {
      before_parts.push_back("background " + old_box.background);
      after_parts.push_back("background " + new_box.background);
    }
    if (!before_parts.empty()) {
      changes.push_back({old_box.key, ChangeKind::kColor,
                         base::JoinString(before_parts, ", "),
                         base::JoinString(after_parts, ", ")});
    }
  }
  for (const Box& new_box : after) {
    if (after_by_key[new_box.key] == &new_box &&
        !before_by_key.contains(new_box.key)) {
      changes.push_back({new_box.key, ChangeKind::kAdded, "",
                         BoxText(new_box)});
    }
  }
  return changes;
}

struct Summary {
  int moved = 0, resized = 0, spacing = 0, font = 0, color = 0, added = 0,
      removed = 0;
  int total() const {
    return moved + resized + spacing + font + color + added + removed;
  }
  bool operator==(const Summary&) const = default;
};

inline Summary Summarize(const std::vector<Change>& changes) {
  Summary summary;
  for (const Change& change : changes) {
    switch (change.kind) {
      case ChangeKind::kMoved: ++summary.moved; break;
      case ChangeKind::kResized: ++summary.resized; break;
      case ChangeKind::kSpacing: ++summary.spacing; break;
      case ChangeKind::kFont: ++summary.font; break;
      case ChangeKind::kColor: ++summary.color; break;
      case ChangeKind::kAdded: ++summary.added; break;
      case ChangeKind::kRemoved: ++summary.removed; break;
    }
  }
  return summary;
}

// "2 moved, 1 resized" or "No layout changes".
inline std::string SummaryText(const Summary& summary) {
  const std::pair<int, const char*> parts[] = {
      {summary.moved, "moved"},     {summary.resized, "resized"},
      {summary.spacing, "spacing"}, {summary.font, "font"},
      {summary.color, "color"},     {summary.added, "added"},
      {summary.removed, "removed"}};
  std::vector<std::string> words;
  for (const auto& [count, word] : parts) {
    if (count) {
      words.push_back(base::NumberToString(count) + " " + word);
    }
  }
  return words.empty() ? "No layout changes" : base::JoinString(words, ", ");
}

inline const char* KindName(ChangeKind kind) {
  switch (kind) {
    case ChangeKind::kMoved: return "moved";
    case ChangeKind::kResized: return "resized";
    case ChangeKind::kSpacing: return "spacing";
    case ChangeKind::kFont: return "font";
    case ChangeKind::kColor: return "color";
    case ChangeKind::kAdded: return "added";
    case ChangeKind::kRemoved: return "removed";
  }
  return "";
}

}  // namespace mori::studio::handoff

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_HANDOFF_CORE_H_

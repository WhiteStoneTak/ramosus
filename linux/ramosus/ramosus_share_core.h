// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Share a Scene and Recipes (docs/ramosus/NEXT_GEN_SPEC.md 10.2, 10.3):
// what leaves the device is cleaned first (SanitizeForShare), and what
// comes in is not trusted (ParseShared). Pure functions, unit tested in
// tests/ramosus_share_test.cc.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHARE_CORE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHARE_CORE_H_

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/strings/escape.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "net/base/ip_address.h"
#include "url/gurl.h"

namespace mori::workspace::share {

inline constexpr size_t kMaxUrl = 2048;
inline constexpr size_t kMaxTitle = 200;
inline constexpr size_t kMaxFileBytes = 64 * 1024;
inline constexpr size_t kMaxPages = 50;

struct SharedUrl {
  GURL url;            // Valid only when ok.
  bool ok = false;
  bool has_params = false;  // Query left after cleaning: check before sharing.
  std::string why;     // Why it cannot be shared, for people.
};

inline bool SensitiveParam(std::string_view name) {
  const std::string lower = base::ToLowerASCII(name);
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

// Hosts that only mean something on this network or this machine.
inline bool PrivateHost(const GURL& url) {
  std::string host(url.host());
  if (url.HostIsIPAddress()) {
    if (host.size() > 2 && host.front() == '[' && host.back() == ']') {
      host = host.substr(1, host.size() - 2);
    }
    net::IPAddress address;
    return !address.AssignFromIPLiteral(host) || !address.IsPubliclyRoutable();
  }
  host = base::ToLowerASCII(host);
  if (base::EndsWith(host, ".")) {
    host.pop_back();
  }
  return host.empty() || host == "localhost" ||
         base::EndsWith(host, ".localhost") || base::EndsWith(host, ".local") ||
         base::EndsWith(host, ".internal") ||
         host.find('.') == std::string::npos;
}

// NEXT_GEN_SPEC 10.2: only public web pages, no user info, no secrets in
// the query, no fragment but a text fragment, 2,048 characters at most.
inline SharedUrl SanitizeForShare(const GURL& in) {
  SharedUrl out;
  if (!in.is_valid() || !in.SchemeIsHTTPOrHTTPS()) {
    out.why = "Not a web page";
    return out;
  }
  if (PrivateHost(in)) {
    out.why = "Only on this network";
    return out;
  }
  GURL::Replacements replacements;
  replacements.ClearUsername();
  replacements.ClearPassword();
  std::string query;
  if (in.has_query()) {
    std::vector<std::string_view> kept;
    for (std::string_view pair : base::SplitStringPiece(
             in.query(), "&", base::KEEP_WHITESPACE,
             base::SPLIT_WANT_NONEMPTY)) {
      const std::string_view name = pair.substr(0, pair.find('='));
      if (!SensitiveParam(name)) {
        kept.push_back(pair);
      }
    }
    query = base::JoinString(kept, "&");
  }
  if (query.empty()) {
    replacements.ClearQuery();
  } else {
    replacements.SetQueryStr(query);
    out.has_params = true;
  }
  std::string ref;
  if (in.has_ref() && base::StartsWith(in.ref(), ":~:text=")) {
    ref = std::string(in.ref());
    replacements.SetRefStr(ref);
  } else {
    replacements.ClearRef();
  }
  GURL cleaned = in.ReplaceComponents(replacements);
  if (!cleaned.is_valid() || cleaned.spec().size() > kMaxUrl) {
    out.why = "Too long";
    return out;
  }
  out.url = cleaned;
  out.ok = true;
  return out;
}

// One line, no control characters, at most 200 UTF-16 units.
inline std::string CleanShareTitle(std::string_view title) {
  std::u16string in = base::UTF8ToUTF16(title);
  std::u16string out;
  for (char16_t c : in) {
    // Control characters and runs of spaces become one space.
    if (c <= 0x20 || c == 0x7F || (c >= 0x80 && c <= 0xA0)) {
      if (!out.empty() && out.back() != u' ') {
        out.push_back(u' ');
      }
      continue;
    }
    out.push_back(c);
  }
  base::TrimWhitespace(out, base::TRIM_ALL, &out);
  if (out.size() > kMaxTitle) {
    size_t cut = kMaxTitle;
    if (out[cut - 1] >= 0xD800 && out[cut - 1] <= 0xDBFF) {
      --cut;
    }
    out.resize(cut);
  }
  return base::UTF16ToUTF8(out);
}

struct SharedPage {
  std::string url, title;
  bool kept = false;  // Recipes only.
  bool operator==(const SharedPage&) const = default;
};

struct SharedScene {
  bool recipe = false;
  std::string title;
  std::string layout = "single";  // single, side_by_side, stacked
  double ratio = 0.5;
  std::vector<SharedPage> panes;  // At most two.
  std::vector<SharedPage> pages;
  std::string note;
  bool operator==(const SharedScene&) const = default;
};

inline bool ValidLayout(std::string_view layout) {
  return layout == "single" || layout == "side_by_side" || layout == "stacked";
}

inline base::ListValue PagesToList(const std::vector<SharedPage>& pages,
                                   bool with_kept) {
  base::ListValue list;
  for (const SharedPage& page : pages) {
    base::DictValue entry;
    entry.Set("url", page.url);
    entry.Set("title", page.title);
    if (with_kept) {
      entry.Set("kept", page.kept);
    }
    list.Append(std::move(entry));
  }
  return list;
}

// The file (.ramosus-scene or .ramosus-recipe), UTF-8 JSON.
inline std::string ToJson(const SharedScene& scene) {
  base::DictValue dict;
  dict.Set(scene.recipe ? "ramosus_recipe" : "ramosus_scene", 1);
  dict.Set("title", scene.title);
  dict.Set("layout", scene.layout);
  dict.Set("ratio", scene.ratio);
  dict.Set("panes", PagesToList(scene.panes, false));
  dict.Set("pages", PagesToList(scene.pages, scene.recipe));
  dict.Set("note", scene.note);
  std::string json;
  base::JSONWriter::WriteWithOptions(
      base::Value(std::move(dict)), base::JSONWriter::OPTIONS_PRETTY_PRINT,
      &json);
  return json;
}

// A file from anywhere: 64 KiB at most, strict JSON, 2 panes and 50 pages
// at most, every URL cleaned again (ones that cannot be shared are left
// out), titles cleaned. Nullopt if it is not a Scene (or Recipe) file.
inline std::optional<SharedScene> ParseShared(std::string_view text,
                                              bool allow_recipe) {
  if (text.size() > kMaxFileBytes) {
    return std::nullopt;
  }
  std::optional<base::Value> value =
      base::JSONReader::Read(text, base::JSON_PARSE_RFC);
  const base::DictValue* dict = value ? value->GetIfDict() : nullptr;
  if (!dict) {
    return std::nullopt;
  }
  SharedScene scene;
  if (dict->FindInt("ramosus_scene") == 1) {
    scene.recipe = false;
  } else if (allow_recipe && dict->FindInt("ramosus_recipe") == 1) {
    scene.recipe = true;
  } else {
    return std::nullopt;
  }
  if (const std::string* title = dict->FindString("title")) {
    scene.title = CleanShareTitle(*title);
  }
  if (const std::string* layout = dict->FindString("layout");
      layout && ValidLayout(*layout)) {
    scene.layout = *layout;
  }
  scene.ratio = std::clamp(dict->FindDouble("ratio").value_or(0.5), 0.1, 0.9);
  if (const std::string* note = dict->FindString("note")) {
    scene.note = CleanShareTitle(*note);
  }
  auto read = [&](const char* key, size_t limit, bool with_kept) {
    std::vector<SharedPage> pages;
    const base::ListValue* list = dict->FindList(key);
    if (!list) {
      return pages;
    }
    for (const base::Value& item : *list) {
      const base::DictValue* entry = item.GetIfDict();
      const std::string* url = entry ? entry->FindString("url") : nullptr;
      if (!url || pages.size() >= limit) {
        continue;
      }
      SharedUrl clean = SanitizeForShare(GURL(*url));
      if (!clean.ok) {
        continue;
      }
      SharedPage page;
      page.url = clean.url.spec();
      if (const std::string* title = entry->FindString("title")) {
        page.title = CleanShareTitle(*title);
      }
      page.kept = with_kept && entry->FindBool("kept").value_or(false);
      pages.push_back(std::move(page));
    }
    return pages;
  };
  scene.panes = read("panes", 2, false);
  scene.pages = read("pages", kMaxPages, scene.recipe);
  if (scene.layout != "single" && scene.panes.size() < 2) {
    scene.layout = "single";
  }
  return scene;
}

inline std::string LayoutWords(const SharedScene& scene) {
  if (scene.layout == "side_by_side") {
    return base::StringPrintf("side by side (%d/%d)",
                              static_cast<int>(scene.ratio * 100 + 0.5),
                              100 - static_cast<int>(scene.ratio * 100 + 0.5));
  }
  if (scene.layout == "stacked") {
    return "stacked";
  }
  return "one page";
}

inline std::string MarkdownLink(const SharedPage& page) {
  std::string title = page.title.empty() ? page.url : page.title;
  base::ReplaceChars(title, "[]", "", &title);
  return "[" + title + "](" + page.url + ")";
}

// "Copy as Markdown".
inline std::string ShareMarkdown(const SharedScene& scene) {
  std::string out = "# " + (scene.title.empty() ? "Scene" : scene.title) + "\n\n";
  if (!scene.panes.empty()) {
    out += "Layout: " + LayoutWords(scene) + "\n\n";
  }
  int n = 1;
  for (const SharedPage& page : scene.panes) {
    out += base::NumberToString(n++) + ". " + MarkdownLink(page) + "\n";
  }
  for (const SharedPage& page : scene.pages) {
    out += base::NumberToString(n++) + ". " + MarkdownLink(page) + "\n";
  }
  if (!scene.note.empty()) {
    out += "\n" + scene.note + "\n";
  }
  return out;
}

// "Save as HTML…": static, no script, no outside resource.
inline std::string ShareHtml(const SharedScene& scene) {
  const std::string title =
      base::EscapeForHTML(scene.title.empty() ? "Scene" : scene.title);
  std::string out =
      "<!doctype html>\n<html><head><meta charset=\"utf-8\">\n"
      "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src "
      "'none'; style-src 'unsafe-inline'\">\n<title>" +
      title + "</title>\n</head><body>\n<h1>" + title + "</h1>\n";
  if (!scene.panes.empty()) {
    out += "<p>Layout: " + base::EscapeForHTML(LayoutWords(scene)) + "</p>\n";
  }
  out += "<ol>\n";
  auto item = [&](const SharedPage& page) {
    const std::string label =
        base::EscapeForHTML(page.title.empty() ? page.url : page.title);
    out += "<li><a href=\"" + base::EscapeForHTML(page.url) +
           "\" rel=\"noreferrer noopener\">" + label + "</a></li>\n";
  };
  for (const SharedPage& page : scene.panes) {
    item(page);
  }
  for (const SharedPage& page : scene.pages) {
    item(page);
  }
  out += "</ol>\n";
  if (!scene.note.empty()) {
    out += "<p>" + base::EscapeForHTML(scene.note) + "</p>\n";
  }
  out += "</body></html>\n";
  return out;
}

}  // namespace mori::workspace::share

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHARE_CORE_H_

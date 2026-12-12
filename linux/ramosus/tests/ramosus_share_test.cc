// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Share a Scene and Recipes (NEXT_GEN_SPEC 10.2, 10.3): every cleaning
// rule, and untrusted files.

#include "chrome/browser/ui/views/ramosus/ramosus_share_core.h"

#include <iostream>

#include "base/check.h"
#include "base/check_op.h"

namespace {
using namespace mori::workspace::share;

std::string Clean(std::string_view url) {
  SharedUrl out = SanitizeForShare(GURL(url));
  return out.ok ? out.url.spec() : "REFUSED: " + out.why;
}

void Schemes() {
  for (const char* url :
       {"file:///Users/me/a.html", "chrome://settings", "data:text/html,x",
        "javascript:alert(1)", "about:blank",
        "blob:https://ex.com/1234", "ftp://ex.com/a"}) {
    CHECK(Clean(url).starts_with("REFUSED")) << url;
  }
  CHECK_EQ(Clean("https://ex.com/a"), "https://ex.com/a");
  CHECK_EQ(Clean("http://ex.com/a"), "http://ex.com/a");
}

void Hosts() {
  for (const char* url :
       {"http://localhost:3000/", "http://app.localhost/",
        "http://printer.local/", "http://wiki.corp.internal/",
        "http://intranet/", "http://127.0.0.1:8080/", "http://10.1.2.3/",
        "http://172.16.0.9/", "http://172.31.255.1/", "http://192.168.1.1/",
        "http://169.254.169.254/latest/", "http://[::1]/",
        "http://[fd12:3456::1]/", "http://[fe80::1]/"}) {
    CHECK(Clean(url).starts_with("REFUSED")) << url;
  }
  // Just outside the private ranges.
  CHECK_EQ(Clean("http://172.32.0.1/"), "http://172.32.0.1/");
  CHECK_EQ(Clean("https://8.8.8.8/"), "https://8.8.8.8/");
}

void Parts() {
  // User info goes.
  CHECK_EQ(Clean("https://me:secret@ex.com/a"), "https://ex.com/a");
  // Secrets and trackers in the query go, case-insensitively; the rest stays
  // and is flagged.
  CHECK_EQ(Clean("https://ex.com/a?Token=1&q=mac&utm_source=x&X-Amz-Date=2&"
                 "fbclid=3&code=4&state=5&page=2"),
           "https://ex.com/a?q=mac&page=2");
  CHECK(SanitizeForShare(GURL("https://ex.com/a?q=mac")).has_params);
  CHECK(!SanitizeForShare(GURL("https://ex.com/a?token=1")).has_params);
  CHECK_EQ(Clean("https://ex.com/a?access_token=1&api_key=2&sig=3"),
           "https://ex.com/a");
  // Fragments: only a text fragment survives (tokens hide in fragments).
  CHECK_EQ(Clean("https://ex.com/cb#access_token=abc"), "https://ex.com/cb");
  CHECK_EQ(Clean("https://ex.com/a#:~:text=Up%20to"),
           "https://ex.com/a#:~:text=Up%20to");
  // Length.
  CHECK(Clean("https://ex.com/" + std::string(2100, 'a')).starts_with("REFUSED"));
  // Titles: one line, no control characters, 200 at most.
  CHECK_EQ(CleanShareTitle(" a\x01\n b\x7f "), "a b");
  CHECK_EQ(CleanShareTitle(std::string(300, 'x')).size(), kMaxTitle);
}

void Files() {
  SharedScene scene;
  scene.title = "Mac purchase";
  scene.layout = "side_by_side";
  scene.ratio = 0.6;
  scene.panes = {{"https://github.com/x", "GitHub", false},
                 {"https://docs.ex.com/", "Docs", false}};
  scene.pages = {{"https://ex.com/review", "Review", false}};
  std::optional<SharedScene> read = ParseShared(ToJson(scene), false);
  CHECK(read);
  CHECK(*read == scene);
  // Recipes keep "kept"; a Scene reader refuses a Recipe.
  SharedScene recipe = scene;
  recipe.recipe = true;
  recipe.pages[0].kept = true;
  CHECK(!ParseShared(ToJson(recipe), false));
  CHECK(*ParseShared(ToJson(recipe), true) == recipe);
  // Untrusted: not JSON, wrong kind, too big; bad URLs dropped; limits.
  CHECK(!ParseShared("not json", true));
  CHECK(!ParseShared("{\"something\": 1}", true));
  CHECK(!ParseShared(std::string(kMaxFileBytes + 1, ' '), true));
  std::string many = "{\"ramosus_scene\":1,\"layout\":\"side_by_side\","
                     "\"panes\":[{\"url\":\"http://localhost/\"},"
                     "{\"url\":\"https://ex.com/p\"}],\"pages\":[";
  for (int i = 0; i < 80; ++i) {
    many += std::string(i ? "," : "") + "{\"url\":\"https://ex.com/" +
            base::NumberToString(i) + "?token=x\",\"title\":\"t\\u0007\"}";
  }
  many += "],\"ratio\":7}";
  std::optional<SharedScene> limited = ParseShared(many, false);
  CHECK(limited);
  CHECK_EQ(limited->pages.size(), kMaxPages);
  CHECK_EQ(limited->pages[0].url, "https://ex.com/0");  // Token removed.
  CHECK_EQ(limited->pages[0].title, "t");
  CHECK_EQ(limited->panes.size(), 1u);         // localhost dropped ...
  CHECK_EQ(limited->layout, "single");         // ... so not a split.
  CHECK_EQ(limited->ratio, 0.9);               // Clamped.
}

void Writers() {
  SharedScene scene;
  scene.title = "A <b>&</b>";
  scene.layout = "side_by_side";
  scene.panes = {{"https://a.example/x?q=\"><script>", "A [1]", false},
                 {"https://b.example/", "", false}};
  const std::string md = ShareMarkdown(scene);
  CHECK(md.starts_with("# A <b>&</b>\n\nLayout: side by side (50/50)\n\n1. [A 1]"));
  CHECK(md.find("2. [https://b.example/](https://b.example/)") !=
        std::string::npos);
  const std::string html = ShareHtml(scene);
  CHECK(html.find("<script>") == std::string::npos);
  CHECK(html.find("&lt;b&gt;&amp;&lt;/b&gt;") != std::string::npos);
  CHECK(html.find("default-src 'none'") != std::string::npos);
  CHECK(html.find("<img") == std::string::npos);
}

}  // namespace

int main() {
  Schemes();
  Hosts();
  Parts();
  Files();
  Writers();
  std::cout << "Share regressions passed\n";
}

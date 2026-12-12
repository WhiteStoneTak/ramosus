// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Ramosus Studio Agent handoff (STUDIO_SPEC 5.3): every secret kind is
// removed, cuts are announced, the Markdown is stable, and the layout diff
// reports each kind of change and ignores noise.

#include "chrome/browser/ui/views/ramosus/ramosus_studio_handoff_core.h"

#include <iostream>

#include "base/check.h"
#include "base/check_op.h"

namespace {
using namespace mori::studio::handoff;

bool Has(std::string_view text, std::string_view part) {
  return text.find(part) != std::string_view::npos;
}

void Urls() {
  // Secret query names go (case-insensitive, percent-encoded too), the rest
  // stays; localhost is kept, unlike SanitizeForShare.
  CHECK_EQ(CleanUrl("http://localhost:5173/login?Token=abc&q=1&code=x&"
                    "utm_source=y&%74oken=z&page=2"),
           "http://localhost:5173/login?q=1&page=2");
  CHECK_EQ(CleanUrl("https://me:hunter2@example.test/a"),
           "https://example.test/a");
  CHECK_EQ(CleanUrl("https://ex.test/a?access_token=1&api_key=2"),
           "https://ex.test/a");
  CHECK_EQ(CleanUrl("wss://ex.test/socket?session=abc"), "wss://ex.test/socket");
  // OAuth implicit flow and hash routers put secrets in the fragment.
  CHECK_EQ(CleanUrl("https://ex.test/cb#access_token=abc&state=s&x=1"),
           "https://ex.test/cb#x=1");
  CHECK_EQ(CleanUrl("http://localhost:3000/#/reset?token=abc&step=2"),
           "http://localhost:3000/#/reset?step=2");
  CHECK_EQ(CleanUrl("http://localhost:3000/#/reset?token=abc"),
           "http://localhost:3000/#/reset");
  // Plain fragments, text fragments and clean URLs are left exactly alone.
  CHECK_EQ(CleanUrl("http://localhost:5173/src/App.tsx?t=1712#L4"),
           "http://localhost:5173/src/App.tsx?t=1712#L4");
  CHECK_EQ(CleanUrl("https://ex.test/a#:~:text=a=b"),
           "https://ex.test/a#:~:text=a=b");
  CHECK_EQ(CleanUrl("not a url"), "not a url");
  CHECK_EQ(CleanUrl("file:///Users/x/a.html?token=1"),
           "file:///Users/x/a.html?token=1");
  // Long URLs are capped.
  std::string long_url = "https://ex.test/" + std::string(5000, 'a');
  CHECK_LE(CleanUrl(long_url).size(), kMaxUrl);
  // URLs inside text.
  CHECK_EQ(CleanUrlsInText("GET https://api.test/me?token=abc failed "
                           "(see 'http://u:p@localhost/x?sid=9')"),
           "GET https://api.test/me failed (see 'http://localhost/x')");
}

void Headers() {
  const std::string text = RedactHeaders(
      "Cookie: sid=abc; theme=dark\n"
      "set-cookie: refresh=xyz; HttpOnly\n"
      "Authorization: Bearer abc.def.ghi\n"
      "Proxy-Authorization: Basic dXNlcjpwYXNz\n"
      "{\"authorization\": \"Token s3cr3t\", \"accept\": \"json\"}\n"
      "document.cookie = 'a=1'\n"
      "fetch failed with bearer eyJhbGciOiJIUzI1NiJ9.payload.sig\n"
      "basic usage is fine; cookies: are words; x-cookie: kept");
  for (const char* secret :
       {"sid=abc", "refresh=xyz", "abc.def.ghi", "dXNlcjpwYXNz", "s3cr3t",
        "a=1", "eyJhbGciOiJIUzI1NiJ9"}) {
    CHECK(!Has(text, secret)) << secret << "\n" << text;
  }
  CHECK(Has(text, "Cookie: [redacted]\n")) << text;
  CHECK(Has(text, "set-cookie: [redacted]\n")) << text;
  CHECK(Has(text, "Authorization: [redacted]\n")) << text;
  CHECK(Has(text, "Proxy-Authorization: [redacted]\n")) << text;
  CHECK(Has(text, "{\"authorization\": \"[redacted]\", \"accept\": \"json\"}"))
      << text;
  CHECK(Has(text, "document.cookie = '[redacted]'")) << text;
  CHECK(Has(text, "bearer [redacted]")) << text;
  // Names that only contain a header name, and short words after "basic".
  CHECK(Has(text, "basic usage is fine; cookies: are words; x-cookie: kept"))
      << text;
  // Idempotent.
  CHECK_EQ(RedactHeaders(text), text);
}

void Passwords() {
  const std::string html = RedactPasswordInputs(
      "<form><input name=\"user\" value=\"alice\">"
      "<input type=\"password\" value=\"hunter2\" name=\"pw\">"
      "<INPUT VALUE='p4ss' TYPE=Password>"
      "<input autocomplete=\"new-password\" value=hidden1>"
      "<input data-type=\"password\" value=\"visible\">"
      "<input type=\"text\" value=\"cut");
  CHECK(Has(html, "value=\"alice\"")) << html;
  CHECK(Has(html, "value=\"visible\"")) << html;
  for (const char* secret : {"hunter2", "p4ss", "hidden1"}) {
    CHECK(!Has(html, secret)) << secret << "\n" << html;
  }
  CHECK(Has(html, "<input type=\"password\" value=\"[redacted]\" name=\"pw\">"))
      << html;
  CHECK(Has(html, "<INPUT VALUE='[redacted]' TYPE=Password>")) << html;
  // A tag cut off before its end may be a password field: value goes.
  CHECK(Has(html, "value=\"[redacted]")) << html;
  CHECK(!Has(html, "value=\"cut")) << html;
  CHECK_EQ(RedactPasswordInputs(html), html);
}

void SanitizeBundle() {
  Bundle b;
  b.page_url = "http://me:pw@localhost:5173/?code=abc";
  b.title = "Login\n\tpage";
  b.outer_html_excerpt = "<input type=password value=secretpw>";
  b.console.push_back({"error", "401 from https://api.test/me?token=t1 with "
                                "Cookie: sid=s1",
                       "http://localhost:5173/src/api.ts?t=1&key=k1", 3});
  b.network.push_back({"GET", "https://api.test/me?apikey=k2", 401, 12,
                       "Authorization: Bearer tok_abcdefghijkl"});
  b.diagnoses.push_back("Request to https://api.test/x?password=p3 failed");
  const Bundle s = Sanitize(b);
  const std::string all = ToMarkdown(b);
  for (const char* secret : {"me:pw", "code=abc", "secretpw", "t1", "sid=s1",
                             "k1", "k2", "tok_abc", "p3"}) {
    CHECK(!Has(all, secret)) << secret << "\n" << all;
  }
  CHECK_EQ(s.page_url, "http://localhost:5173/");
  CHECK_EQ(s.title, "Login page");
  CHECK_EQ(s.console[0].source_url, "http://localhost:5173/src/api.ts?t=1");
  CHECK(s.notices.empty());
  CHECK(Sanitize(s) == s);
}

void Truncation() {
  Bundle b;
  b.outer_html_excerpt = "<div>" + std::string(10000, 'x') + "</div>";
  for (int i = 0; i < 45; ++i) {
    b.console.push_back({"error", "message " + base::NumberToString(i), "", 0});
  }
  b.console.back().text = std::string(3000, 'y');
  b.console[b.console.size() - 2].text = "あ" + std::string(2000, 'z');
  for (int i = 0; i < 31; ++i) {
    b.network.push_back(
        {"GET", "http://localhost/r" + base::NumberToString(i), 200, 1, ""});
  }
  const Bundle s = Sanitize(b);
  CHECK_LE(s.outer_html_excerpt.size(), kMaxOuterHtml);
  CHECK(s.outer_html_excerpt.ends_with(kCut));
  CHECK_EQ(s.console.size(), kMaxConsoleEntries);
  // The most recent are kept.
  CHECK_EQ(s.console.front().text, "message 15");
  for (const ConsoleEntry& entry : s.console) {
    CHECK_LE(entry.text.size(), kMaxConsoleText);
    CHECK(base::IsStringUTF8(entry.text));
  }
  CHECK_EQ(s.network.size(), kMaxNetworkEntries);
  CHECK_EQ(s.network.front().url, "http://localhost/r1");
  const std::vector<std::string> expected = {
      "Element HTML cut to 4 KB.",
      "Console: 15 older entries left out (kept the 30 most recent).",
      "Console: 2 messages cut to 1 KB.",
      "Network: 1 older requests left out (kept the 30 most recent)."};
  CHECK(s.notices == expected);
  // Idempotent: no repeated notices.
  CHECK(Sanitize(s) == s);
  const std::string markdown = ToMarkdown(b);
  CHECK(Has(markdown, "## Notes\n\n- Element HTML cut to 4 KB.\n")) << markdown;
  // Very long text is bounded before cleaning, still announced.
  Bundle huge;
  huge.console.push_back({"error", std::string(2'000'000, 'q'), "", 0});
  CHECK_LE(Sanitize(huge).console[0].text.size(), kMaxConsoleText);
  CHECK_EQ(Sanitize(huge).notices.size(), 1u);
}

Bundle Sample() {
  Bundle b;
  b.page_url = "http://localhost:5173/checkout?step=2&token=abc";
  b.title = "Checkout";
  b.viewport_width = 1280;
  b.viewport_height = 800;
  b.device_scale = 2;
  b.color_scheme = "dark";
  b.locale = "ja-JP";
  b.user_note = "Center the Pay button and match the 8px grid.";
  b.selector = "main > form.checkout > button.pay";
  b.outer_html_excerpt = "<button class=\"pay\">Pay</button>";
  b.computed = {{"color", "rgb(255, 255, 255)"},
                {"display", "inline-block"},
                {"margin-left", "0px"},
                {"cursor", "pointer"},
                {"padding-top", "6px"},
                {"position", "static"},
                {"width", "120px"},
                {"font-size", "14px"}};
  b.parent_chain = {"form.checkout", "main", "body"};
  b.console = {{"log", "HMR connected", "", 0},
               {"error", "Uncaught TypeError: x is undefined\n    at Pay",
                "http://localhost:5173/src/Pay.tsx", 12}};
  b.network = {{"GET", "http://localhost:5173/api/cart", 200, 18.4, ""},
               {"POST", "http://localhost:5173/api/pay", 500, 230, ""},
               {"GET", "http://localhost:9999/x", 0, 3,
                "net::ERR_CONNECTION_REFUSED"}};
  b.source_candidates = {{"src/Pay.tsx", 12, 5}, {"src/Checkout.tsx", 40, 0}};
  b.css_overrides = {{".pay", "padding", "6px 12px", "8px 16px"},
                     {".pay", "margin", "", "0 auto"},
                     {"form.checkout", "display", "block", "flex"}};
  b.screenshot_path = "/tmp/ramosus-studio/shot-1.png";
  b.diagnoses = {"Candidate: the parent is display:block, so margin auto "
                 "needs a width."};
  return b;
}

void MarkdownGolden() {
  const std::string golden =
      "# Ramosus Studio handoff: Checkout\n"
      "\n"
      "## What I want\n"
      "\n"
      "Center the Pay button and match the 8px grid.\n"
      "\n"
      "## Where\n"
      "\n"
      "- URL: http://localhost:5173/checkout?step=2\n"
      "- Viewport: 1280x800 CSS px @2x\n"
      "- Color scheme: dark\n"
      "- Locale: ja-JP\n"
      "\n"
      "## Element\n"
      "\n"
      "Source candidates (most likely first):\n"
      "\n"
      "- `src/Pay.tsx:12:5`\n"
      "- `src/Checkout.tsx:40`\n"
      "\n"
      "Selector: `main > form.checkout > button.pay`\n"
      "\n"
      "```html\n"
      "<button class=\"pay\">Pay</button>\n"
      "```\n"
      "\n"
      "## Overrides to apply in source\n"
      "\n"
      "```diff\n"
      " .pay {\n"
      "-  padding: 6px 12px;\n"
      "+  padding: 8px 16px;\n"
      "+  margin: 0 auto;\n"
      " }\n"
      " form.checkout {\n"
      "-  display: block;\n"
      "+  display: flex;\n"
      " }\n"
      "```\n"
      "\n"
      "## Computed\n"
      "\n"
      "- display: inline-block\n"
      "- width: 120px\n"
      "- padding-top: 6px\n"
      "- font-size: 14px\n"
      "- color: rgb(255, 255, 255)\n"
      "\n"
      "## Parents (closest first)\n"
      "\n"
      "- `form.checkout`\n"
      "- `main`\n"
      "- `body`\n"
      "\n"
      "## Console errors\n"
      "\n"
      "- [error] Uncaught TypeError: x is undefined\n"
      "      at Pay (http://localhost:5173/src/Pay.tsx:12)\n"
      "\n"
      "## Network (failed first)\n"
      "\n"
      "- POST 500 http://localhost:5173/api/pay 230 ms\n"
      "- GET (failed) http://localhost:9999/x 3 ms: "
      "net::ERR_CONNECTION_REFUSED\n"
      "- GET 200 http://localhost:5173/api/cart 18.4 ms\n"
      "\n"
      "## Screenshot\n"
      "\n"
      "`/tmp/ramosus-studio/shot-1.png`\n"
      "\n"
      "## Diagnoses (rule-based candidates)\n"
      "\n"
      "- Candidate: the parent is display:block, so margin auto needs a "
      "width.\n";
  const std::string markdown = ToMarkdown(Sample());
  CHECK_EQ(markdown, golden);
  // Deterministic.
  CHECK_EQ(ToMarkdown(Sample()), markdown);

  // Empty bundle still reads well.
  CHECK_EQ(ToMarkdown(Bundle()),
           "# Ramosus Studio handoff\n\n## What I want\n\n(No note.)\n\n"
           "## Where\n\n- URL: (unknown)\n");
  // Backticks in a selector cannot break out of the code span or fence.
  CHECK_EQ(Code("a`b"), "``a`b``");
  CHECK_EQ(Fenced("html", "```x"), "````html\n```x\n````\n");
}

Box MakeBox(std::string key) {
  Box box;
  box.key = std::move(key);
  box.x = 10;
  box.y = 20;
  box.w = 100;
  box.h = 40;
  box.margin = {0, 0, 8, 0};
  box.padding = {4, 8, 4, 8};
  box.font_size = 14;
  box.color = "rgb(0, 0, 0)";
  box.background = "rgb(255, 255, 255)";
  return box;
}

void LayoutDiff() {
  const std::vector<Box> before = {MakeBox("a"), MakeBox("b"), MakeBox("c"),
                                   MakeBox("gone")};
  // No change, and sub-pixel noise, report nothing.
  CHECK(Diff(before, before).empty());
  CHECK_EQ(SummaryText(Summarize(Diff(before, before))), "No layout changes");
  std::vector<Box> noisy = before;
  noisy[0].x += 0.4;
  noisy[0].w -= 0.6;
  noisy[1].margin[2] += 0.5;
  noisy[2].font_size += 0.25;
  CHECK(Diff(before, noisy).empty());

  std::vector<Box> after = {MakeBox("a"), MakeBox("b"), MakeBox("c"),
                            MakeBox("new")};
  after[0].y = 24;          // Moved.
  after[0].w = 120;         // Resized.
  after[1].margin[2] = 16;  // Spacing.
  after[1].padding[1] = 12;
  after[1].font_size = 16;  // Font.
  after[2].color = "rgb(255, 0, 0)";  // Color.
  const std::vector<Change> changes = Diff(before, after);
  const std::vector<Change> expected = {
      {"a", ChangeKind::kMoved, "x=10 y=20", "x=10 y=24"},
      {"a", ChangeKind::kResized, "100x40", "120x40"},
      {"b", ChangeKind::kSpacing, "margin-bottom 8, padding-right 8",
       "margin-bottom 16, padding-right 12"},
      {"b", ChangeKind::kFont, "14px", "16px"},
      {"c", ChangeKind::kColor, "color rgb(0, 0, 0)", "color rgb(255, 0, 0)"},
      {"gone", ChangeKind::kRemoved, "x=10 y=20 100x40", ""},
      {"new", ChangeKind::kAdded, "", "x=10 y=20 100x40"}};
  CHECK_EQ(changes.size(), expected.size());
  for (size_t i = 0; i < expected.size(); ++i) {
    CHECK(changes[i] == expected[i])
        << i << ": " << changes[i].key << " " << KindName(changes[i].kind)
        << " '" << changes[i].before_text << "' -> '" << changes[i].after_text
        << "'";
  }
  const Summary summary = Summarize(changes);
  CHECK_EQ(summary.total(), 7);
  CHECK_EQ(SummaryText(summary),
           "1 moved, 1 resized, 1 spacing, 1 font, 1 color, 1 added, "
           "1 removed");

  // Exactly the tolerance counts; a looser threshold hides it.
  std::vector<Box> one = before;
  one[0].x += 1;
  CHECK_EQ(Diff(before, one).size(), 1u);
  CHECK(Diff(before, one, {.position = 2}).empty());
  // Fractional values print with one decimal.
  one[0].x = 10.25;
  one[0].y = 21.5;
  CHECK_EQ(Diff(before, one)[0].after_text, "x=10.3 y=21.5");
  // Duplicate keys: the first wins, no double reports.
  std::vector<Box> dup = before;
  dup.push_back(MakeBox("a"));
  dup.back().x = 500;
  CHECK(Diff(before, dup).empty());
}

}  // namespace

void TagSecrets() {
  // outerHTML writes '&' in attribute values as "&amp;": the pair after it
  // must still be read by its real name.
  CHECK_EQ(CleanUrl("https://x.test/cb?a=1&amp;code=SECRET&amp;b=2"),
           "https://x.test/cb?a=1&amp;b=2");
  CHECK_EQ(CleanUrlsInText("<a href=\"https://x.test/cb?state=1&amp;"
                           "code=SECRET\">"),
           "<a href=\"https://x.test/cb\">");
  // Relative URLs in URL attributes, query and fragment.
  CHECK_EQ(RedactTagSecrets("<a href=\"/reset?token=abc&amp;step=2\">"),
           "<a href=\"/reset?step=2\">");
  CHECK_EQ(RedactTagSecrets("<form action='/cb?code=c1'><button "
                            "formaction=\"?x=1&amp;access_token=t2\">"),
           "<form action='/cb'><button formaction=\"?x=1\">");
  CHECK_EQ(RedactTagSecrets("<a href=\"#/cb?access_token=t3&amp;tab=2\">"),
           "<a href=\"#/cb?tab=2\">");
  CHECK_EQ(RedactTagSecrets("<img srcset=\"/a.png?sig=s1 1x, /b.png 2x\">"),
           "<img srcset=\"/a.png 1x, /b.png 2x\">");
  // Hidden inputs, credential-named inputs, csrf meta tags and data-*
  // token attributes lose their values; ordinary ones stay.
  const std::string html = RedactTagSecrets(
      "<form><input type=\"hidden\" name=\"csrf_token\" value=\"h1\">"
      "<input name=\"authenticity_token\" value=\"h2\">"
      "<input name=\"q\" value=\"search me\">"
      "<meta name=\"csrf-token\" content=\"h3\">"
      "<meta name=\"viewport\" content=\"width=device-width\">"
      "<div data-api-token=\"h4\" data-state=\"open\" data-id=\"7\" "
      "title=\"a > b\" data-xsrf=\"h5\"></div>");
  for (const char* secret : {"\"h1\"", "\"h2\"", "\"h3\"", "\"h4\"", "\"h5\""}) {
    CHECK(!Has(html, secret)) << secret << "\n" << html;
  }
  CHECK(Has(html, "value=\"search me\"")) << html;
  CHECK(Has(html, "content=\"width=device-width\"")) << html;
  CHECK(Has(html, "data-state=\"open\" data-id=\"7\"")) << html;
  CHECK(Has(html, "<meta name=\"csrf-token\" content=\"[redacted]\">"))
      << html;
  CHECK_EQ(RedactTagSecrets(html), html);
  // Clean markup comes back byte for byte.
  const std::string clean =
      "<a href=\"/docs?page=2#intro\" class=\"x\">a < b</a><!-- c -->";
  CHECK_EQ(RedactTagSecrets(clean), clean);

  // The whole path: Sanitize and the Markdown.
  Bundle b;
  b.outer_html_excerpt =
      "<form action=\"/login?next=%2F&amp;token=t9\">"
      "<input type=hidden name=\"_csrf\" value=\"c9\">"
      "<a href=\"https://x.test/cb?state=1&amp;code=k9\">x</a></form>";
  const Bundle s = Sanitize(b);
  const std::string all = ToMarkdown(b);
  for (const char* secret : {"t9", "c9", "k9"}) {
    CHECK(!Has(s.outer_html_excerpt, secret)) << secret << "\n"
                                               << s.outer_html_excerpt;
    CHECK(!Has(all, secret)) << secret << "\n" << all;
  }
  CHECK(Has(s.outer_html_excerpt, "action=\"/login?next=%2F\""))
      << s.outer_html_excerpt;
  CHECK(Sanitize(s) == s);
}

int main() {
  Urls();
  Headers();
  Passwords();
  TagSecrets();
  SanitizeBundle();
  Truncation();
  MarkdownGolden();
  LayoutDiff();
  std::cout << "Studio Handoff regressions passed\n";
}

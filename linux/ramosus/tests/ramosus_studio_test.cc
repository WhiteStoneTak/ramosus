// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_studio_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio_inspector_core.h"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "base/check.h"
#include "base/check_op.h"
#include "url/gurl.h"

namespace {
using namespace mori::studio;

TargetKind Decide(const char* url, const TargetRules& rules = {}) {
  return DecideTarget(GURL(url), rules);
}

void LoopbackIsAuto() {
  CHECK(Decide("http://localhost:5173/") == TargetKind::kAuto);
  CHECK(Decide("https://localhost/") == TargetKind::kAuto);
  CHECK(Decide("http://LOCALHOST.:3000/") == TargetKind::kAuto);
  CHECK(Decide("http://app.localhost:3000/") == TargetKind::kAuto);
  CHECK(Decide("http://a.b.localhost/") == TargetKind::kAuto);
  CHECK(Decide("http://127.0.0.1:8080/") == TargetKind::kAuto);
  CHECK(Decide("http://127.255.10.2/") == TargetKind::kAuto);
  CHECK(Decide("http://127.1/") == TargetKind::kAuto);  // GURL → 127.0.0.1.
  CHECK(Decide("http://[::1]:5173/") == TargetKind::kAuto);
  // Look-alikes are not loopback.
  CHECK(Decide("http://localhost.example.com/") == TargetKind::kNone);
  CHECK(Decide("http://notlocalhost/") == TargetKind::kNone);
  CHECK(Decide("http://128.0.0.1/") == TargetKind::kNone);
  CHECK(Decide("http://0.0.0.0/") == TargetKind::kNone);
}

void NonWebSchemesAreNone() {
  CHECK(Decide("file:///Users/x/index.html") == TargetKind::kNone);
  CHECK(Decide("chrome://settings/") == TargetKind::kNone);
  CHECK(Decide("data:text/html,hi") == TargetKind::kNone);
  CHECK(Decide("about:blank") == TargetKind::kNone);
  CHECK(Decide("ws://localhost:5173/") == TargetKind::kNone);
  CHECK(Decide("blob:http://localhost/abc") == TargetKind::kNone);
  CHECK(Decide("not a url") == TargetKind::kNone);
  CHECK(Decide("") == TargetKind::kNone);
}

void TestTldFollowsSetting() {
  CHECK(Decide("http://myapp.test/") == TargetKind::kOptIn);
  TargetRules rules;
  rules.test_tld_auto = true;
  CHECK(Decide("http://myapp.test/", rules) == TargetKind::kAuto);
  CHECK(Decide("https://a.b.test:8443/", rules) == TargetKind::kAuto);
  // "test" as a non-final label is unrelated.
  CHECK(Decide("http://test.example.com/", rules) == TargetKind::kNone);
  CHECK(Decide("http://mytest/", rules) == TargetKind::kNone);
}

void PrivateNetworksAreSuggested() {
  CHECK(Decide("http://192.168.1.10/") == TargetKind::kSuggest);
  CHECK(Decide("http://10.0.0.5:3000/") == TargetKind::kSuggest);
  CHECK(Decide("http://172.16.0.1/") == TargetKind::kSuggest);
  CHECK(Decide("http://172.31.255.255/") == TargetKind::kSuggest);
  CHECK(Decide("http://nas.local/") == TargetKind::kSuggest);
  // Edges of the private ranges.
  CHECK(Decide("http://172.15.0.1/") == TargetKind::kNone);
  CHECK(Decide("http://172.32.0.1/") == TargetKind::kNone);
  CHECK(Decide("http://192.169.0.1/") == TargetKind::kNone);
  CHECK(Decide("http://11.0.0.1/") == TargetKind::kNone);
  CHECK(Decide("http://local/") == TargetKind::kNone);
  CHECK(Decide("http://example.com/") == TargetKind::kNone);
}

void RegisteredPatternsMatch() {
  TargetRules rules;
  rules.registered = {"*.vercel.app", "staging.example.com:8443",
                      "192.168.1.20:5173", "[fd00::1]", "myapp.test"};
  CHECK(Decide("https://pr-12.vercel.app/", rules) == TargetKind::kRegistered);
  CHECK(Decide("https://a.b.vercel.app/", rules) == TargetKind::kRegistered);
  // Wildcards cover strict subdomains only, never the apex or look-alikes.
  CHECK(Decide("https://vercel.app/", rules) == TargetKind::kNone);
  CHECK(Decide("https://evilvercel.app/", rules) == TargetKind::kNone);
  CHECK(Decide("https://vercel.app.evil.com/", rules) == TargetKind::kNone);
  // Port must match when the pattern names one.
  CHECK(Decide("https://staging.example.com:8443/x", rules) ==
        TargetKind::kRegistered);
  CHECK(Decide("https://staging.example.com/", rules) == TargetKind::kNone);
  CHECK(Decide("https://www.staging.example.com:8443/", rules) ==
        TargetKind::kNone);
  // Registration outranks the softer defaults.
  CHECK(Decide("http://192.168.1.20:5173/", rules) == TargetKind::kRegistered);
  CHECK(Decide("http://192.168.1.20:8080/", rules) == TargetKind::kSuggest);
  CHECK(Decide("http://myapp.test/", rules) == TargetKind::kRegistered);
  CHECK(Decide("http://[fd00::1]:3000/", rules) == TargetKind::kRegistered);
  // Loopback stays kAuto even if registered.
  rules.registered.push_back("localhost");
  CHECK(Decide("http://localhost/", rules) == TargetKind::kAuto);
  // Default ports count: https:// without a port is 443.
  rules.registered = {"secure.example.com:443"};
  CHECK(Decide("https://secure.example.com/", rules) ==
        TargetKind::kRegistered);
  CHECK(Decide("http://secure.example.com/", rules) == TargetKind::kNone);
}

void InvalidPatternsNeverMatch() {
  TargetRules rules;
  rules.registered = {"*", "*.app", "*.", "", "https://x.example.com",
                      "x.example.com/path", "x.*.example.com",
                      "x.example.com:0", "x.example.com:99999",
                      "x.example.com:", "*.10.0.0.1", "a..b.com", ".a.com",
                      "[::1", "[]", "*.[::1]"};
  CHECK(Decide("https://x.example.com/", rules) == TargetKind::kNone);
  CHECK(Decide("https://anything.app/", rules) == TargetKind::kNone);
  CHECK(Decide("https://example.com/", rules) == TargetKind::kNone);
  for (const std::string& bad : rules.registered) {
    CHECK(!NormalizeTargetPattern(bad)) << bad;
  }
  CHECK(!NormalizeTargetPattern(std::string(300, 'a')));
}

void PatternsNormalize() {
  CHECK_EQ(*NormalizeTargetPattern("  *.Vercel.App  "), "*.vercel.app");
  CHECK_EQ(*NormalizeTargetPattern("Staging.Example.com:08443"),
           "staging.example.com:8443");
  CHECK_EQ(*NormalizeTargetPattern("example.com."), "example.com");
  CHECK_EQ(*NormalizeTargetPattern("[::1]:3000"), "[::1]:3000");
  CHECK_EQ(*NormalizeTargetPattern("10.0.0.1"), "10.0.0.1");
}

void IsDevTargetMeansAutomatic() {
  TargetRules rules;
  rules.registered = {"*.vercel.app"};
  CHECK(IsDevTarget(GURL("http://localhost:5173/"), rules));
  CHECK(IsDevTarget(GURL("https://x.vercel.app/"), rules));
  CHECK(!IsDevTarget(GURL("http://192.168.0.2/"), rules));  // Suggest only.
  CHECK(!IsDevTarget(GURL("http://a.test/"), rules));       // Opt-in only.
  CHECK(!IsDevTarget(GURL("https://example.com/"), rules));
}

void ToolbarLabels() {
  CHECK_EQ(IssuesLabel(0, 0), "No issues");
  CHECK_EQ(IssuesLabel(1, 0), "1 error");
  CHECK_EQ(IssuesLabel(3, 0), "3 errors");
  CHECK_EQ(IssuesLabel(0, 1), "1 warning");
  CHECK_EQ(IssuesLabel(0, 2), "2 warnings");
  CHECK_EQ(IssuesLabel(1, 2), "1 error \u00B7 2 warnings");
  CHECK_EQ(IssuesLabel(-4, -1), "No issues");
  CHECK_EQ(ViewportLabel(1280, 800), "1280 \u00D7 800");
  CHECK_EQ(ViewportLabel(0, 800), "");
  CHECK_EQ(ViewportLabel(375, -1), "");
  CHECK_EQ(std::string(ModeLabel(Mode::kDesign)), "Design");
  CHECK_EQ(std::string(ModeLabel(Mode::kDebug)), "Debug");
  CHECK_EQ(std::string(ModeLabel(Mode::kTest)), "Test");
  CHECK(NextMode(Mode::kDesign) == Mode::kDebug);
  CHECK(NextMode(Mode::kDebug) == Mode::kTest);
  CHECK(NextMode(Mode::kTest) == Mode::kDesign);

  ToolbarState state;
  state.errors = 3;
  state.viewport_width = 1280;
  state.viewport_height = 800;
  state.mode = Mode::kDebug;
  CHECK_EQ(ToolbarSummary(state),
           "3 errors \u00B7 1280 \u00D7 800 \u00B7 Debug");
  CHECK_EQ(ToolbarSummary(ToolbarState()), "No issues \u00B7 Design");
}

void SnapToSpacingScale() {
  const std::vector<double> none;
  CHECK_EQ(SnapToScale(15.0, none), 16.0);
  CHECK_EQ(SnapToScale(17.5, none), 16.0);
  CHECK_EQ(SnapToScale(1.0, none), 0.0);
  CHECK_EQ(SnapToScale(47.0, none), 48.0);
  CHECK_EQ(SnapToScale(20.0, none), 20.0);  // 4 from 16 and 24: free value.
  CHECK_EQ(SnapToScale(100.0, none), 100.0);
  CHECK_EQ(SnapToScale(10.0, none), 8.0);   // Tie 8/12 → smaller.
  CHECK_EQ(SnapToScale(-15.0, none), -16.0);  // Negative margin keeps sign.
  // Threshold parameter.
  CHECK_EQ(SnapToScale(13.0, none, 0.5), 13.0);
  CHECK_EQ(SnapToScale(13.0, none, 1.0), 12.0);
  CHECK_EQ(SnapToScale(20.0, none, 4.0), 16.0);
  // Page tokens join the scale; junk tokens are ignored.
  const std::vector<double> tokens = {20.0, 10.0, -5.0, NAN, INFINITY, 9999.0};
  CHECK_EQ(SnapToScale(19.0, tokens), 20.0);
  CHECK_EQ(SnapToScale(10.5, tokens), 10.0);
  CHECK_EQ(SnapToScale(9998.0, tokens), 9998.0);
  // Hysteresis: once held at 16, stay until more than 2× threshold away.
  CHECK_EQ(SnapToScale(19.0, none, 2.0, 16.0), 16.0);
  CHECK_EQ(SnapToScale(20.0, none, 2.0, 16.0), 16.0);
  CHECK_EQ(SnapToScale(20.5, none, 2.0, 16.0), 20.5);
  CHECK_EQ(SnapToScale(22.5, none, 2.0, 16.0), 24.0);  // Captured by 24.
  // A "held" value that is not a step has no effect.
  CHECK_EQ(SnapToScale(19.0, none, 2.0, 18.0), 19.0);
  // Non-finite input is returned unchanged.
  CHECK(std::isnan(SnapToScale(NAN, none)));
  CHECK_EQ(SnapToScale(15.0, none, -1.0), 15.0);
}

void SourceAttributesParse() {
  auto loc = ParseSourceAttribute("src/components/Activity.tsx:24:5");
  CHECK(loc);
  CHECK_EQ(loc->path, "src/components/Activity.tsx");
  CHECK_EQ(loc->line, 24);
  CHECK_EQ(loc->column, 5);
  CHECK_EQ(FormatSourceLocation(*loc), "src/components/Activity.tsx:24:5");
  CHECK((*ParseSourceAttribute("./App.jsx:1:1") ==
         SourceLocation{"App.jsx", 1, 1}));
  CHECK(ParseSourceAttribute("src/@scope/my file.tsx:10:2"));
  CHECK_EQ(ParseSourceAttribute(std::string(512, 'a') + ":1:1")->path.size(),
           512u);

  const std::vector<std::string> bad = {
      "",
      ":1:1",
      "src/App.tsx",
      "src/App.tsx:24",
      "src/App.tsx::5",
      "src/App.tsx:24:",
      "src/App.tsx:x:5",
      "src/App.tsx:24:5a",
      "src/App.tsx:-1:5",
      "src/App.tsx:+1:5",
      "src/App.tsx:0:5",
      "src/App.tsx:24:0",
      "src/App.tsx:024:5",
      "src/App.tsx:99999999:5",
      "/Users/x/src/App.tsx:1:1",
      "~/src/App.tsx:1:1",
      "C:\\src\\App.tsx:1:1",
      "C:/src/App.tsx:1:1",
      "file:///src/App.tsx:1:1",
      "../secret.tsx:1:1",
      "src/../../etc/passwd:1:1",
      "src/..:1:1",
      "src/./App.tsx:1:1",
      "src//App.tsx:1:1",
      "src/:1:1",
      "src\\..\\App.tsx:1:1",
      "src/App\n.tsx:1:1",
      "./:1:1",
      std::string(513, 'a') + ":1:1",
  };
  for (const std::string& value : bad) {
    CHECK(!ParseSourceAttribute(value)) << value;
  }
  CHECK_EQ(std::string(kSourceAttribute), "data-ramosus-src");
}

// ST1: input that would end up in Studio's stylesheet cannot close the rule,
// open another one, or comment the rest out.
void InspectorRejectsInjection() {
  using namespace inspector;
  CHECK(IsSafeSelector("#app > div.card:nth-of-type(2)"));
  CHECK(IsSafeSelector("html > body > div.\\31 col"));  // CSS escape.
  CHECK(IsSafeValue("16px"));
  CHECK(IsSafeValue(" 8px 4px "));
  CHECK(IsSafeValue("rgb(0, 0, 0)"));
  CHECK(IsSafeProperty("margin-top"));
  CHECK(IsSafeProperty("--space-2"));
  CHECK(IsSafeProperty("-webkit-line-clamp"));
  for (const char* bad :
       {"", "a}", "a{", "a;", "a /* x", "x */", "<style>", "@import", "a!",
        "a\"", "a'", "a\nb"}) {
    CHECK(!IsSafeSelector(bad)) << bad;
  }
  CHECK(!IsSafeSelector(std::string(kMaxSelectorLength + 1, 'a')));
  for (const char* bad :
       {"", "   ", "1px}", "red; color: blue", "1px /* x", "x */",
        "url(<x>)", "@media", "red !important", "\"a\"", "'a'",
        "\\7d", "1px\tsolid"}) {
    CHECK(!IsSafeValue(bad)) << bad;
  }
  CHECK(!IsSafeValue(std::string(1, '\x7f')));
  CHECK(!IsSafeValue(std::string(kMaxValueLength + 1, 'a')));
  for (const char* bad : {"", "Margin", "margin top", "margin;", "1px", "---x",
                          "margin:top", "-", "--"}) {
    CHECK(!IsSafeProperty(bad)) << bad;
  }
  CHECK(!IsSafeProperty(std::string(kMaxPropertyLength + 1, 'a')));
}

void InspectorStyleSheetText() {
  using namespace inspector;
  CHECK_EQ(StyleSheetText({}), "");
  const std::vector<StyleOverride> overrides = {
      {"#card", "margin-top", "8px", "16px"},
      {".title", "color", "", " red "},
      {"#card", "padding", "0", "4px"},
      {"#evil", "color", "", "red} body{display:none"},  // Skipped.
  };
  const std::string text = StyleSheetText(overrides);
  CHECK(text.starts_with(kStyleSheetMarker)) << text;
  CHECK_EQ(text.substr(text.find('\n') + 1),
           "#card {\n  margin-top: 16px !important;\n"
           "  padding: 4px !important;\n}\n"
           ".title {\n  color: red !important;\n}\n");
  CHECK_EQ(OverridesToCss(overrides),
           "#card {\n  margin-top: 16px;  /* was: 8px */\n"
           "  padding: 4px;  /* was: 0 */\n}\n"
           ".title {\n  color: red;\n}\n");
  // A before value that would close the comment is left out.
  CHECK_EQ(OverridesToCss({{"a", "color", "x */ b{", "red"}}),
           "a {\n  color: red;\n}\n");
}

void InspectorPxAndTokens() {
  using namespace inspector;
  CHECK_EQ(ParsePx("16px").value(), 16);
  CHECK_EQ(ParsePx(" 12.5px ").value(), 12.5);
  CHECK_EQ(ParsePx("0").value(), 0);
  CHECK(!ParsePx("px"));
  CHECK(!ParsePx("1em"));
  CHECK(!ParsePx("auto"));
  CHECK_EQ(FormatPx(16), "16px");
  CHECK_EQ(FormatPx(12.54), "12.5px");
  CHECK_EQ(FormatPx(0.04), "0");
  CHECK_EQ(FormatPx(NAN), "0");
  CHECK(SpacingTokens({{"--space-1", "4px"},
                       {"--space-2", "8px"},
                       {"--dup", "8px"},
                       {"--big", "5000px"},
                       {"--color", "red"},
                       {"margin-top", "12px"}}) ==
        std::vector<double>({4, 8}));
  CHECK_EQ(CollapseSides("1px", "1px", "1px", "1px"), "1px");
  CHECK_EQ(CollapseSides("1px", "2px", "1px", "2px"), "1px 2px");
  CHECK_EQ(CollapseSides("1px", "2px", "3px", "2px"), "1px 2px 3px");
  CHECK_EQ(CollapseSides("1px", "2px", "3px", "4px"), "1px 2px 3px 4px");
}

// ST1 done criterion: change the margin, Undo restores it. Snapshots, in
// order, with the caps.
void InspectorUndoRedo() {
  using namespace inspector;
  OverrideHistory history;
  CHECK(!history.CanUndo());
  CHECK(!history.Undo());
  CHECK(history.Set({"#card", "margin-top", "8px", "16px"}));
  CHECK(history.Set({"#card", "margin-top", "8px", "24px"}));
  CHECK_EQ(history.current().size(), 1u);
  CHECK_EQ(history.current()[0].before, "8px");
  CHECK_EQ(history.current()[0].after, "24px");
  CHECK(history.Undo());
  CHECK_EQ(history.current()[0].after, "16px");
  CHECK(history.Undo());
  CHECK(history.current().empty());
  CHECK(!history.Undo());
  CHECK(history.Redo());
  CHECK(history.Redo());
  CHECK_EQ(history.current()[0].after, "24px");
  CHECK(!history.Redo());
  // A new change drops the redo stack.
  CHECK(history.Undo());
  CHECK(history.Set({"#card", "color", "", "red"}));
  CHECK(!history.CanRedo());
  // Dragging folds into one step.
  OverrideHistory drag;
  CHECK(drag.Set({"a", "padding", "0", "1px"}));
  CHECK(drag.Set({"a", "padding", "0", "2px"}, /*new_step=*/false));
  CHECK(drag.Set({"a", "padding", "0", "3px"}, /*new_step=*/false));
  CHECK(drag.Undo());
  CHECK(drag.current().empty());
  // Back to the before value removes the override.
  CHECK(drag.Set({"a", "padding", "0", "5px"}));
  CHECK(drag.Set({"a", "padding", "0", "0"}));
  CHECK(drag.current().empty());
  CHECK(!drag.Find("a", "padding"));
  // Unsafe input is refused and changes nothing.
  CHECK(!drag.Set({"a", "color", "", "red;}"}));
  CHECK(!drag.Set({"a{", "color", "", "red"}));
  CHECK(!drag.Set({"a", "Color", "", "red"}));
  CHECK(drag.current().empty());
  // Caps: kMaxOverrides distinct overrides, kMaxUndoSteps undo steps.
  OverrideHistory caps;
  for (size_t i = 0; i < kMaxOverrides; ++i) {
    CHECK(caps.Set({"#e" + base::NumberToString(i), "width", "", "1px"}));
  }
  CHECK(!caps.Set({"#one-more", "width", "", "1px"}));
  CHECK(caps.Set({"#e0", "width", "", "2px"}));  // Existing: still allowed.
  size_t undos = 0;
  while (caps.Undo()) {
    ++undos;
  }
  CHECK_EQ(undos, kMaxUndoSteps);
  caps.Clear();
  CHECK(caps.current().empty());
  CHECK(!caps.CanUndo());
  CHECK(!caps.CanRedo());
}

}  // namespace

int main() {
  LoopbackIsAuto();
  NonWebSchemesAreNone();
  TestTldFollowsSetting();
  PrivateNetworksAreSuggested();
  RegisteredPatternsMatch();
  InvalidPatternsNeverMatch();
  PatternsNormalize();
  IsDevTargetMeansAutomatic();
  ToolbarLabels();
  SnapToSpacingScale();
  SourceAttributesParse();
  InspectorRejectsInjection();
  InspectorStyleSheetText();
  InspectorPxAndTokens();
  InspectorUndoRedo();
  std::cout << "Studio regressions passed\n";
}

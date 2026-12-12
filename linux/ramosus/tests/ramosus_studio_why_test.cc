// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Rule-based Why Inspector diagnoses (STUDIO_SPEC.md 5.2) over synthetic
// DOM facts. No renderer, no CDP, no user data.

#include "chrome/browser/ui/views/ramosus/ramosus_studio_why_core.h"

#include <iostream>
#include <string>
#include <string_view>

#include "base/check.h"
#include "base/check_op.h"

namespace {
using namespace mori::studio::why;

bool Contains(std::string_view haystack, std::string_view needle) {
  return haystack.find(needle) != std::string_view::npos;
}

MatchedDeclaration Decl(std::string property,
                        std::string value,
                        std::string selector,
                        Specificity specificity,
                        int line = 0,
                        bool important = false) {
  MatchedDeclaration d;
  d.property = std::move(property);
  d.value = std::move(value);
  d.selector = std::move(selector);
  d.specificity = specificity;
  d.important = important;
  d.source_url = line ? "http://localhost:5173/src/App.css" : "";
  d.line = line;
  return d;
}

AncestorFacts Ancestor(std::string selector) {
  AncestorFacts a;
  a.selector = std::move(selector);
  a.tag = "div";
  return a;
}

// A plain block child that fits its parent: healthy for every question
// except where a test changes something.
NodeFacts Healthy() {
  NodeFacts n;
  n.selector = ".item";
  n.tag = "div";
  n.width = 200;
  n.height = 40;
  n.scroll_width = 200;
  n.client_width = 200;
  n.parent_content_width = 400;
  n.ancestors.push_back(Ancestor(".parent"));
  return n;
}

// --- Helpers --------------------------------------------------------------

void HelpersAndContracts() {
  const Specificity two_classes{0, 2, 0};
  const Specificity class_and_types{0, 1, 5};
  const Specificity one_id{1, 0, 0};
  const Specificity many_classes{0, 9, 9};
  CHECK(two_classes > class_and_types);
  CHECK(one_id > many_classes);
  CHECK_EQ(two_classes.ToString(), "0,2,0");

  Contribution c{".a", "color", "red", "http://localhost:5173/a.css", 12};
  CHECK_EQ(c.Location(), "http://localhost:5173/a.css:12");
  c.line = 0;
  CHECK_EQ(c.Location(), "http://localhost:5173/a.css");
  c.source_url.clear();
  CHECK_EQ(c.Location(), "");

  // Cascade: specificity, then source order, then !important, then style
  // attribute; user-agent loses to any author rule.
  std::vector<MatchedDeclaration> d = {
      Decl("padding", "8px", ".btn", {0, 1, 0}),
      Decl("padding", "12px", ".btn.primary", {0, 2, 0}),
  };
  CHECK_EQ(*internal::CascadeWinner(d, "padding"), 1u);
  d.push_back(Decl("padding", "4px", ".x", {0, 2, 0}));
  CHECK_EQ(*internal::CascadeWinner(d, "padding"), 2u);  // Later tie wins.
  d.push_back(Decl("padding", "2px", ".a", {0, 1, 0}, 0, true));
  CHECK_EQ(*internal::CascadeWinner(d, "padding"), 3u);
  MatchedDeclaration ua = Decl("padding", "1px", "button", {9, 9, 9});
  ua.user_agent = true;
  std::vector<MatchedDeclaration> with_ua = {
      Decl("padding", "8px", ".btn", {0, 1, 0}), ua};
  CHECK_EQ(*internal::CascadeWinner(with_ua, "padding"), 0u);
  CHECK(!internal::CascadeWinner(with_ua, "margin"));

  // Stacking contexts.
  CHECK(StackingContextReasons(Ancestor(".plain")).empty());
  AncestorFacts relative_no_z = Ancestor(".r");
  relative_no_z.position = "relative";
  CHECK(StackingContextReasons(relative_no_z).empty());
  AncestorFacts relative_z = relative_no_z;
  relative_z.z_index = 0;
  CHECK_EQ(StackingContextReasons(relative_z).front().first, "z-index");
  AncestorFacts flex_item_z = Ancestor(".f");
  flex_item_z.parent_display = "flex";
  flex_item_z.z_index = 2;
  CHECK_EQ(StackingContextReasons(flex_item_z).size(), 1u);
  AncestorFacts many = Ancestor(".m");
  many.opacity = 0.9;
  many.filter = "blur(2px)";
  many.isolation = "isolate";
  many.mix_blend_mode = "multiply";
  many.will_change = "opacity, scroll-position";
  many.contain = "paint";
  many.position = "sticky";
  many.container_type = "inline-size";
  CHECK_EQ(StackingContextReasons(many).size(), 8u);
  AncestorFacts will_change_other = Ancestor(".w");
  will_change_other.will_change = "scroll-position";
  will_change_other.contain = "style";
  CHECK(StackingContextReasons(will_change_other).empty());

  CHECK_EQ(internal::ParsePx("320px").value(), 320.0);
  CHECK(!internal::ParsePx("auto"));
  CHECK(!internal::ParsePx("50%"));
}

// --- 1. Overflow ----------------------------------------------------------

void OverflowFlexMinWidthAuto() {
  NodeFacts n = Healthy();
  n.is_flex_item = true;
  n.parent_display = "flex";
  n.width = 520;
  n.parent_content_width = 400;
  auto out = DiagnoseOverflow(n);
  CHECK_EQ(out.size(), 1u);
  CHECK(out[0].kind == Kind::kOverflow);
  CHECK(out[0].certainty == Certainty::kRule);
  CHECK(Contains(out[0].observation, "min-width: auto"));
  CHECK(Contains(out[0].observation, "120px"));
  CHECK_EQ(out[0].try_this, ".item { min-width: 0; }");
  CHECK_EQ(out[0].contributing[0].property, "min-width");

  // Column direction: min-width auto is not what blocks horizontal shrink.
  n.parent_flex_direction = "column";
  out = DiagnoseOverflow(n);
  CHECK_EQ(out.size(), 1u);
  CHECK(out[0].certainty == Certainty::kCandidate);
  CHECK(!Contains(out[0].observation, "min-width: auto"));

  // An explicit min-width: 0 removes the cause.
  n.parent_flex_direction = "row";
  n.min_width = "0px";
  out = DiagnoseOverflow(n);
  CHECK_EQ(out.size(), 1u);
  CHECK(out[0].certainty == Certainty::kCandidate);
}

void OverflowFlexShrinkZero() {
  NodeFacts n = Healthy();
  n.is_flex_item = true;
  n.parent_display = "flex";
  n.flex_shrink = 0;
  n.width = 450;
  n.declarations.push_back(Decl("flex-shrink", "0", ".item", {0, 1, 0}, 7));
  auto out = DiagnoseOverflow(n);
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "flex-shrink: 0"));
  CHECK_EQ(out[0].contributing[0].Location(),
           "http://localhost:5173/src/App.css:7");
  CHECK(Contains(out[0].try_this, "flex-shrink: 1"));
}

void OverflowFixedSizes() {
  NodeFacts n = Healthy();
  n.width = 600;
  n.min_width = "600px";
  n.declarations.push_back(Decl("min-width", "600px", ".item", {0, 1, 0}, 3));
  auto out = DiagnoseOverflow(n);
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "min-width: 600px"));
  CHECK(Contains(out[0].observation, "400px"));
  CHECK_EQ(out[0].try_this, ".item { min-width: min(600px, 100%); }");

  NodeFacts w = Healthy();
  w.width = 640;
  w.declarations.push_back(Decl("width", "640px", ".item", {0, 1, 0}, 9));
  out = DiagnoseOverflow(w);
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "fixed width: 640px"));
  CHECK_EQ(out[0].try_this, ".item { max-width: 100%; }");
  CHECK_EQ(out[0].contributing[0].line, 9);

  NodeFacts b = Healthy();
  b.width = 432;
  b.declarations.push_back(Decl("width", "100%", ".item", {0, 1, 0}));
  out = DiagnoseOverflow(b);
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "box-sizing: content-box"));
  CHECK_EQ(out[0].try_this, ".item { box-sizing: border-box; }");
  b.box_sizing = "border-box";
  out = DiagnoseOverflow(b);
  CHECK(out[0].certainty == Certainty::kCandidate);
}

void OverflowContent() {
  NodeFacts n = Healthy();
  n.scroll_width = 380;
  n.white_space = "nowrap";
  auto out = DiagnoseOverflow(n);
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "white-space: nowrap"));
  CHECK(Contains(out[0].observation, "180px"));
  CHECK_EQ(out[0].try_this, ".item { white-space: normal; }");

  n.white_space = "normal";
  out = DiagnoseOverflow(n);
  CHECK_EQ(out.size(), 1u);
  CHECK(out[0].certainty == Certainty::kCandidate);
  CHECK_EQ(out[0].try_this, ".item { overflow-x: auto; }");

  // Intentional scrolling or clipping is not an overflow bug.
  n.overflow_x = "auto";
  CHECK(DiagnoseOverflow(n).empty());
  n.overflow_x = "hidden";
  CHECK(DiagnoseOverflow(n).empty());
}

void OverflowHealthy() {
  CHECK(DiagnoseOverflow(Healthy()).empty());
  NodeFacts flex_ok = Healthy();
  flex_ok.is_flex_item = true;
  flex_ok.parent_display = "flex";
  CHECK(DiagnoseOverflow(flex_ok).empty());  // Fits, so min-width is moot.
  NodeFacts sub_pixel = Healthy();
  sub_pixel.width = 400.4;
  CHECK(DiagnoseOverflow(sub_pixel).empty());
  NodeFacts unknown_parent = Healthy();
  unknown_parent.parent_content_width.reset();
  unknown_parent.width = 9000;
  CHECK(DiagnoseOverflow(unknown_parent).empty());
}

// --- 2. z-index -----------------------------------------------------------

void ZIndexStatic() {
  NodeFacts n = Healthy();
  n.z_index = 10;
  n.declarations.push_back(Decl("z-index", "10", ".item", {0, 1, 0}, 4));
  auto out = DiagnoseZIndex(n);
  CHECK_EQ(out.size(), 1u);
  CHECK(out[0].kind == Kind::kZIndex);
  CHECK(out[0].certainty == Certainty::kRule);
  CHECK(Contains(out[0].observation, "position: static"));
  CHECK_EQ(out[0].try_this, ".item { position: relative; }");
  CHECK_EQ(out[0].contributing[0].Location(),
           "http://localhost:5173/src/App.css:4");

  // A flex item honours z-index without position.
  n.parent_display = "flex";
  CHECK(DiagnoseZIndex(n).empty());
}

void ZIndexAncestorContext() {
  NodeFacts n = Healthy();
  n.position = "relative";
  n.z_index = 999;
  AncestorFacts wrapper = Ancestor(".wrapper");
  AncestorFacts card = Ancestor(".card");
  card.transform = "translateY(-2px)";
  card.declarations.push_back(
      Decl("transform", "translateY(-2px)", ".card", {0, 1, 0}, 21));
  AncestorFacts page = Ancestor(".page");
  page.opacity = 0.5;
  n.ancestors = {wrapper, card, page};
  auto out = DiagnoseZIndex(n);
  CHECK_EQ(out.size(), 1u);  // Nearest context only.
  CHECK(out[0].certainty == Certainty::kCandidate);
  CHECK(Contains(out[0].observation, "Ancestor .card"));
  CHECK(Contains(out[0].observation, "transform"));
  CHECK(!Contains(out[0].observation, ".page"));
  CHECK_EQ(out[0].try_this, ".card { transform: none; }");
  CHECK_EQ(out[0].contributing[0].line, 21);

  AncestorFacts faded = Ancestor(".faded");
  faded.opacity = 0.99;
  n.ancestors = {faded};
  out = DiagnoseZIndex(n);
  CHECK_EQ(out[0].try_this, ".faded { opacity: 1; }");

  AncestorFacts layered = Ancestor(".layer");
  layered.position = "absolute";
  layered.z_index = 1;
  n.ancestors = {layered};
  out = DiagnoseZIndex(n);
  CHECK(Contains(out[0].try_this, ".layer { z-index:"));
}

void ZIndexAuto() {
  NodeFacts n = Healthy();
  auto out = DiagnoseZIndex(n);
  CHECK_EQ(out.size(), 1u);
  CHECK(out[0].certainty == Certainty::kCandidate);
  CHECK(Contains(out[0].observation, "z-index: auto"));
}

void ZIndexHealthy() {
  NodeFacts n = Healthy();
  n.position = "absolute";
  n.z_index = 5;
  n.ancestors.push_back(Ancestor(".body"));
  AncestorFacts relative = Ancestor(".rel");
  relative.position = "relative";  // No z-index: not a context.
  n.ancestors.push_back(relative);
  CHECK(DiagnoseZIndex(n).empty());
}

// --- 3. Not centered ------------------------------------------------------

NodeFacts OffCenter() {
  NodeFacts n = Healthy();
  n.gaps = Gaps{0, 200, 0, 0};
  return n;
}

void CenterFlex() {
  NodeFacts n = OffCenter();
  n.parent_display = "flex";
  n.ancestors[0].display = "flex";
  n.ancestors[0].declarations.push_back(
      Decl("display", "flex", ".parent", {0, 1, 0}, 2));
  auto out = DiagnoseNotCentered(n);
  CHECK_EQ(out.size(), 1u);
  CHECK(out[0].certainty == Certainty::kRule);
  CHECK(Contains(out[0].observation, "justify-content is normal"));
  CHECK_EQ(out[0].try_this, ".parent { justify-content: center; }");

  n.parent_justify_content = "center";
  CHECK(DiagnoseNotCentered(n).empty() ||
        DiagnoseNotCentered(n)[0].certainty == Certainty::kCandidate);

  // margin-inline: auto centers a flex item without justify-content.
  n.parent_justify_content = "flex-start";
  n.margin_left = n.margin_right = "auto";
  CHECK(DiagnoseNotCentered(n).empty());

  // Column direction: horizontal is the cross axis.
  NodeFacts column = OffCenter();
  column.parent_display = "flex";
  column.parent_flex_direction = "column";
  column.parent_align_items = "flex-start";
  out = DiagnoseNotCentered(column);
  CHECK_EQ(out.size(), 1u);
  CHECK_EQ(out[0].try_this, ".parent { align-items: center; }");
  column.align_self = "center";
  CHECK(DiagnoseNotCentered(column).empty());

  // Vertical, row direction.
  NodeFacts vertical = Healthy();
  vertical.gaps = Gaps{100, 100, 0, 60};
  vertical.parent_display = "flex";
  vertical.parent_justify_content = "center";
  out = DiagnoseNotCentered(vertical);
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "align-items"));
  vertical.parent_align_items = "center";
  CHECK(DiagnoseNotCentered(vertical).empty());
}

void CenterGrid() {
  NodeFacts n = OffCenter();
  n.parent_display = "grid";
  n.parent_justify_items = "start";
  auto out = DiagnoseNotCentered(n);
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "justify-items is start"));
  CHECK_EQ(out[0].try_this, ".parent { place-items: center; }");
  n.parent_justify_items = "center";
  CHECK(DiagnoseNotCentered(n).empty());
  n.parent_justify_items = "start";
  n.justify_self = "center";
  CHECK(DiagnoseNotCentered(n).empty());
}

void CenterBlock() {
  // Spec example: parent is block, child has no width.
  NodeFacts fills = Healthy();
  fills.width = 400;
  fills.gaps = Gaps{0, 0, 0, 0};
  fills.margin_left = fills.margin_right = "auto";
  auto out = DiagnoseNotCentered(fills);
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "has no width"));
  CHECK_EQ(out[0].try_this, ".item { width: fit-content; }");

  fills.margin_left = fills.margin_right = "0px";
  out = DiagnoseNotCentered(fills);
  CHECK_EQ(out.size(), 1u);
  CHECK_EQ(out[0].try_this,
           ".item { width: fit-content; margin-inline: auto; }");

  // Fixed width, no auto margins.
  NodeFacts fixed = OffCenter();
  fixed.specified_width = "200px";
  out = DiagnoseNotCentered(fixed);
  CHECK_EQ(out.size(), 1u);
  CHECK_EQ(out[0].try_this, ".item { margin-inline: auto; }");

  // margin auto on an inline-block does nothing.
  NodeFacts inline_box = OffCenter();
  inline_box.display = "inline-block";
  inline_box.margin_left = inline_box.margin_right = "auto";
  out = DiagnoseNotCentered(inline_box);
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "margin: auto does not center"));
  CHECK_EQ(out[0].try_this, ".parent { text-align: center; }");
  inline_box.parent_text_align = "center";
  CHECK(DiagnoseNotCentered(inline_box).empty() ||
        DiagnoseNotCentered(inline_box)[0].certainty ==
            Certainty::kCandidate);

  // Vertical in block layout.
  NodeFacts vertical = Healthy();
  vertical.specified_width = "200px";
  vertical.margin_left = vertical.margin_right = "auto";
  vertical.gaps = Gaps{100, 100, 0, 300};
  out = DiagnoseNotCentered(vertical);
  CHECK_EQ(out.size(), 1u);
  CHECK_EQ(out[0].try_this, ".parent { display: grid; place-items: center; }");
}

void CenterPositionedAndMargins() {
  NodeFacts abs = OffCenter();
  abs.position = "absolute";
  auto out = DiagnoseNotCentered(abs);
  CHECK_EQ(out.size(), 1u);
  CHECK(out[0].certainty == Certainty::kCandidate);
  CHECK_EQ(out[0].try_this, ".item { left: 50%; translate: -50% 0; }");

  NodeFacts margins = OffCenter();
  margins.parent_display = "flex";
  margins.parent_justify_content = "center";
  margins.margin_left = "0px";
  margins.margin_right = "24px";
  out = DiagnoseNotCentered(margins);
  CHECK_EQ(out.size(), 1u);
  CHECK(out[0].certainty == Certainty::kCandidate);
  CHECK(Contains(out[0].observation, "unequal side margins"));
}

void CenterHealthyAndUnmeasured() {
  NodeFacts centered = Healthy();
  centered.gaps = Gaps{100, 100, 20, 20};
  CHECK(DiagnoseNotCentered(centered).empty());
  centered.parent_display = "flex";
  CHECK(DiagnoseNotCentered(centered).empty());

  // Without gaps nothing is proven: candidates only.
  NodeFacts unmeasured = Healthy();
  unmeasured.parent_display = "flex";
  for (const Diagnosis& d : DiagnoseNotCentered(unmeasured)) {
    CHECK(d.certainty == Certainty::kCandidate);
  }
}

// --- 4. Not clickable -----------------------------------------------------

void ClickCovered() {
  NodeFacts n = Healthy();
  n.topmost_at_center = HitFacts{".overlay", false, "auto", 0.0, "transparent"};
  auto out = DiagnoseNotClickable(n);
  CHECK_EQ(out.size(), 1u);
  CHECK(out[0].certainty == Certainty::kRule);
  CHECK(Contains(out[0].observation, "Transparent .overlay covers .item"));
  CHECK_EQ(out[0].try_this, ".overlay { pointer-events: none; }");

  n.topmost_at_center = HitFacts{".modal", false, "auto", 1.0, "rgb(0, 0, 0)"};
  out = DiagnoseNotClickable(n);
  CHECK(!Contains(out[0].observation, "Transparent"));
  CHECK(Contains(out[0].observation, ".modal covers .item"));

  // A child of the node on top is still a hit on the node.
  n.topmost_at_center = HitFacts{".item > span", true};
  CHECK(DiagnoseNotClickable(n).empty());
}

void ClickPointerEvents() {
  NodeFacts self = Healthy();
  self.pointer_events = "none";
  self.declarations.push_back(
      Decl("pointer-events", "none", ".item", {0, 1, 0}, 30));
  // Hit test falls through to the parent; that is not a cover.
  self.topmost_at_center = HitFacts{".parent", false};
  auto out = DiagnoseNotClickable(self);
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "has pointer-events: none"));
  CHECK_EQ(out[0].contributing[0].line, 30);
  CHECK_EQ(out[0].try_this, ".item { pointer-events: auto; }");

  NodeFacts inherited = Healthy();
  inherited.pointer_events = "none";
  AncestorFacts menu = Ancestor(".menu");
  menu.pointer_events = "none";
  menu.declarations.push_back(
      Decl("pointer-events", "none", ".menu.closed", {0, 2, 0}, 44));
  AncestorFacts nav = Ancestor(".nav");
  inherited.ancestors = {Ancestor(".row"), menu, nav};
  inherited.ancestors[0].pointer_events = "none";
  out = DiagnoseNotClickable(inherited);
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "inherits pointer-events: none from .menu"));
  CHECK_EQ(out[0].contributing[0].selector, ".menu.closed");
}

void ClickStateAndSize() {
  NodeFacts disabled = Healthy();
  disabled.tag = "button";
  disabled.disabled = true;
  auto out = DiagnoseNotClickable(disabled);
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "disabled"));

  NodeFacts inert = Healthy();
  AncestorFacts dialog_bg = Ancestor("main");
  dialog_bg.inert = true;
  inert.ancestors.push_back(dialog_bg);
  out = DiagnoseNotClickable(inert);
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "inside main, which is inert"));

  NodeFacts hidden = Healthy();
  hidden.visibility = "hidden";
  hidden.topmost_at_center = HitFacts{".parent", false};
  out = DiagnoseNotClickable(hidden);
  CHECK_EQ(out.size(), 1u);
  CHECK_EQ(out[0].try_this, ".item { visibility: visible; }");

  NodeFacts zero = Healthy();
  zero.tag = "a";
  zero.display = "inline";
  zero.width = 0;
  out = DiagnoseNotClickable(zero);
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "no area"));
  CHECK(Contains(out[0].try_this, "display: inline-block"));

  NodeFacts gone = Healthy();
  gone.display = "none";
  gone.disabled = true;
  out = DiagnoseNotClickable(gone);
  CHECK_EQ(out.size(), 1u);  // Not rendered trumps everything else.

  // Several causes are all reported.
  NodeFacts both = Healthy();
  both.disabled = true;
  both.inert = true;
  CHECK_EQ(DiagnoseNotClickable(both).size(), 2u);
}

void ClickHealthy() {
  NodeFacts n = Healthy();
  CHECK(DiagnoseNotClickable(n).empty());
  n.topmost_at_center = HitFacts{".item", true};
  n.opacity = 0.0;  // Invisible but still clickable; not a click blocker.
  CHECK(DiagnoseNotClickable(n).empty());
}

// --- 5. CSS not applying --------------------------------------------------

void CssOverridden() {
  NodeFacts n = Healthy();
  n.declarations = {
      Decl("padding", "8px", ".btn", {0, 1, 0}, 10),
      Decl("padding", "12px", ".btn.primary", {0, 2, 0}, 20),
  };
  auto out = DiagnoseCssNotApplying(n, "padding");
  CHECK_EQ(out.size(), 1u);
  CHECK(out[0].kind == Kind::kCssNotApplying);
  CHECK(Contains(out[0].observation,
                 ".btn padding: 8px is overridden by .btn.primary"));
  CHECK(Contains(out[0].observation, "specificity 0,2,0 beats 0,1,0"));
  CHECK_EQ(out[0].contributing.size(), 2u);
  CHECK_EQ(out[0].contributing[0].line, 10);
  CHECK_EQ(out[0].contributing[1].line, 20);
  CHECK_EQ(out[0].try_this, ".btn.primary { padding: 8px; }");

  // !important.
  n.declarations = {
      Decl("color", "red", "#title", {1, 0, 0}),
      Decl("color", "blue", ".reset", {0, 1, 0}, 0, true),
  };
  out = DiagnoseCssNotApplying(n, "color");
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "(!important)"));
  CHECK_EQ(out[0].try_this, ".reset { color: red !important; }");

  // Same specificity, later rule.
  n.declarations = {
      Decl("margin", "0px", ".a", {0, 1, 0}),
      Decl("margin", "8px", ".b", {0, 1, 0}),
  };
  out = DiagnoseCssNotApplying(n, "margin");
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "declared later"));

  // Style attribute.
  MatchedDeclaration inline_decl = Decl("color", "green", "element.style", {});
  inline_decl.inline_style = true;
  n.declarations = {Decl("color", "red", "#title", {1, 0, 0}), inline_decl};
  out = DiagnoseCssNotApplying(n, "color");
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "the style attribute"));
  CHECK(Contains(out[0].try_this, "style attribute"));

  // The runtime said it lost, but the winner is not in the facts.
  MatchedDeclaration lonely = Decl("gap", "8px", ".list", {0, 1, 0});
  lonely.overridden_by = ".list.dense";
  n.display = "flex";
  n.declarations = {lonely};
  out = DiagnoseCssNotApplying(n, "gap");
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "overridden by .list.dense"));
}

void CssNotApplicable() {
  NodeFacts span = Healthy();
  span.selector = ".label";
  span.tag = "span";
  span.display = "inline";
  span.declarations = {Decl("width", "200px", ".label", {0, 1, 0}, 5)};
  auto out = DiagnoseCssNotApplying(span, "width");
  CHECK_EQ(out.size(), 1u);
  CHECK(Contains(out[0].observation, "width: 200px has no effect"));
  CHECK(Contains(out[0].observation, "display: inline"));
  CHECK_EQ(out[0].try_this, ".label { display: inline-block; }");
  CHECK_EQ(out[0].contributing[0].line, 5);

  // Replaced inline elements take width.
  span.tag = "img";
  CHECK(DiagnoseCssNotApplying(span, "width").empty());

  NodeFacts top = Healthy();
  top.declarations = {Decl("top", "10px", ".item", {0, 1, 0})};
  out = DiagnoseCssNotApplying(top, "top");
  CHECK_EQ(out.size(), 1u);
  CHECK_EQ(out[0].try_this, ".item { position: relative; }");
  top.position = "relative";
  CHECK(DiagnoseCssNotApplying(top, "top").empty());

  NodeFacts container = Healthy();
  container.declarations = {
      Decl("justify-content", "center", ".item", {0, 1, 0}),
      Decl("grid-template-columns", "1fr 1fr", ".item", {0, 1, 0}),
      Decl("flex-grow", "1", ".item", {0, 1, 0}),
  };
  out = DiagnoseCssNotApplying(container);  // All properties.
  CHECK_EQ(out.size(), 3u);
  CHECK_EQ(out[0].try_this, ".item { display: flex; }");
  CHECK_EQ(out[1].try_this, ".item { display: grid; }");
  CHECK_EQ(out[2].try_this, ".parent { display: flex; }");

  NodeFacts ellipsis = Healthy();
  ellipsis.declarations = {
      Decl("text-overflow", "ellipsis", ".item", {0, 1, 0})};
  out = DiagnoseCssNotApplying(ellipsis, "text-overflow");
  CHECK_EQ(out.size(), 1u);
  ellipsis.overflow_x = "hidden";
  ellipsis.white_space = "nowrap";
  CHECK(DiagnoseCssNotApplying(ellipsis, "text-overflow").empty());

  NodeFacts valign = Healthy();
  valign.declarations = {Decl("vertical-align", "middle", ".item", {0, 1, 0})};
  CHECK_EQ(DiagnoseCssNotApplying(valign, "vertical-align").size(), 1u);
  valign.display = "table-cell";
  CHECK(DiagnoseCssNotApplying(valign, "vertical-align").empty());
}

void CssHealthy() {
  NodeFacts n = Healthy();
  n.declarations = {Decl("color", "red", ".item", {0, 1, 0})};
  CHECK(DiagnoseCssNotApplying(n, "color").empty());
  CHECK(DiagnoseCssNotApplying(n).empty());
  // Not declared at all: nothing to say.
  CHECK(DiagnoseCssNotApplying(n, "padding").empty());

  // A user-agent default losing is normal cascade, not a bug.
  MatchedDeclaration ua = Decl("margin", "8px", "body", {0, 0, 1});
  ua.user_agent = true;
  n.declarations = {ua, Decl("margin", "0px", ".item", {0, 1, 0})};
  CHECK(DiagnoseCssNotApplying(n, "margin").empty());

  // Duplicates with the same value lose nothing visible.
  n.declarations = {Decl("color", "red", ".a", {0, 1, 0}),
                    Decl("color", "red", ".b", {0, 2, 0})};
  CHECK(DiagnoseCssNotApplying(n, "color").empty());

  // Flex container properties on a flex container.
  n.display = "flex";
  n.declarations = {Decl("justify-content", "center", ".item", {0, 1, 0}),
                    Decl("gap", "8px", ".item", {0, 1, 0})};
  CHECK(DiagnoseCssNotApplying(n).empty());
}

void Dispatch() {
  NodeFacts n = Healthy();
  n.z_index = 3;
  CHECK_EQ(Diagnose(Kind::kZIndex, n).size(), 1u);
  CHECK(Diagnose(Kind::kOverflow, n).empty());
  CHECK(Diagnose(Kind::kNotClickable, n).empty());
  n.declarations = {Decl("top", "1px", ".item", {0, 1, 0})};
  CHECK_EQ(Diagnose(Kind::kCssNotApplying, n, "top").size(), 1u);
  // Every diagnosis carries the three spec lines.
  for (const Diagnosis& d : Diagnose(Kind::kCssNotApplying, n)) {
    CHECK(!d.observation.empty());
    CHECK(!d.contributing.empty());
    CHECK(!d.try_this.empty());
  }
}

}  // namespace

int main() {
  HelpersAndContracts();
  OverflowFlexMinWidthAuto();
  OverflowFlexShrinkZero();
  OverflowFixedSizes();
  OverflowContent();
  OverflowHealthy();
  ZIndexStatic();
  ZIndexAncestorContext();
  ZIndexAuto();
  ZIndexHealthy();
  CenterFlex();
  CenterGrid();
  CenterBlock();
  CenterPositionedAndMargins();
  CenterHealthyAndUnmeasured();
  ClickCovered();
  ClickPointerEvents();
  ClickStateAndSize();
  ClickHealthy();
  CssOverridden();
  CssNotApplicable();
  CssHealthy();
  Dispatch();
  std::cout << "Studio Why regressions passed\n";
}

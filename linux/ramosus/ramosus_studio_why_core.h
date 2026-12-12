// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Ramosus Studio Why Inspector (STUDIO_SPEC.md 5.2): rule-based diagnoses
// over plain layout facts. Unit tested in tests/ramosus_studio_why_test.cc.
//
// The runtime (ramosus_studio_why.cc) fills NodeFacts from CDP
// (DOM.getBoxModel, CSS.getComputedStyleForNode, CSS.getMatchedStylesForNode,
// DOM.getNodeForLocation). Everything here is a pure function of those facts
// so each rule can be tested with a synthetic DOM fragment and no renderer.
//
// Owner decision: these diagnoses are rule-based only. No AI/LLM guesses
// (deferred, see docs/ramosus/ISSUES.md). Each Diagnosis is the three lines of
// the spec: observation -> contributing rules and source -> one thing to try.
// When a rule cannot prove the cause it says kCandidate rather than asserting
// causality, as the spec asks.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_WHY_CORE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_WHY_CORE_H_

#include <algorithm>
#include <cmath>
#include <compare>
#include <cstddef>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"

namespace mori::studio::why {

// The five questions of STUDIO_SPEC.md 5.2.
enum class Kind {
  kOverflow,
  kZIndex,
  kNotCentered,
  kNotClickable,
  kCssNotApplying,
};

// kRule: the facts prove this is in effect. kCandidate: a likely cause the
// facts cannot prove (the spec says to label these "candidate").
enum class Certainty {
  kRule,
  kCandidate,
};

struct Specificity {
  int a = 0;  // ids
  int b = 0;  // classes, attributes, pseudo-classes
  int c = 0;  // types, pseudo-elements
  friend auto operator<=>(const Specificity&, const Specificity&) = default;
  std::string ToString() const {
    return base::StrCat({base::NumberToString(a), ",", base::NumberToString(b),
                         ",", base::NumberToString(c)});
  }
};

// One declaration from CSS.getMatchedStylesForNode. The vector a node holds
// is in cascade order: a later entry wins over an earlier one when
// importance, origin and specificity tie (source order).
struct MatchedDeclaration {
  std::string property;
  std::string value;
  std::string selector;  // "element.style" for the style attribute.
  Specificity specificity;
  bool important = false;
  bool inline_style = false;  // From the style attribute.
  bool user_agent = false;    // Browser defaults; losing to them is normal.
  // Set by the runtime when CDP reports the declaration as not applied.
  std::optional<std::string> overridden_by;
  std::string source_url;  // Empty when unknown (e.g. constructed sheets).
  int line = 0;            // 1-based; 0 when unknown.
};

// Properties of one element that decide stacking, hit testing and the
// cascade. Used for the inspected node and for each of its ancestors.
struct ElementFacts {
  std::string selector;
  std::string tag;
  std::string display = "block";
  std::string position = "static";
  std::optional<int> z_index;  // nullopt is "auto".
  double opacity = 1.0;
  std::string transform = "none";
  std::string filter = "none";
  std::string backdrop_filter = "none";
  std::string perspective = "none";
  std::string clip_path = "none";
  std::string mask_image = "none";
  std::string isolation = "auto";
  std::string mix_blend_mode = "normal";
  std::string will_change = "auto";
  std::string contain = "none";
  std::string container_type = "normal";
  std::string parent_display = "block";
  std::string pointer_events = "auto";  // Computed (inherited) value.
  std::string visibility = "visible";
  bool inert = false;
  std::vector<MatchedDeclaration> declarations;
};

using AncestorFacts = ElementFacts;

// Gaps between the node's margin box and its parent's content box, from
// DOM.getBoxModel. Present only when the runtime measured them.
struct Gaps {
  double left = 0;
  double right = 0;
  double top = 0;
  double bottom = 0;
};

// The element DOM.getNodeForLocation returns at the node's center.
struct HitFacts {
  std::string selector;
  bool is_self_or_descendant = false;
  std::string pointer_events = "auto";
  double opacity = 1.0;
  std::string background_color = "rgba(0, 0, 0, 0)";
};

struct NodeFacts : ElementFacts {
  // Box (CSS px).
  double width = 0;
  double height = 0;
  double scroll_width = 0;
  double client_width = 0;
  std::optional<double> parent_content_width;
  std::optional<Gaps> gaps;

  std::string overflow_x = "visible";
  std::string overflow_y = "visible";
  std::string white_space = "normal";
  std::string box_sizing = "content-box";

  // Sizing. min_width is the computed value ("auto", "320px"); specified
  // width/margins are the matched (specified) values, because computed
  // margins and widths are already resolved to px and lose "auto".
  std::string min_width = "auto";
  std::string specified_width = "auto";
  std::string margin_left = "0px";
  std::string margin_right = "0px";
  std::string margin_top = "0px";
  std::string margin_bottom = "0px";
  double flex_shrink = 1;
  bool is_flex_item = false;

  // Parent alignment (computed).
  std::string parent_flex_direction = "row";
  std::string parent_justify_content = "normal";
  std::string parent_align_items = "normal";
  std::string parent_justify_items = "normal";
  std::string parent_text_align = "start";
  std::string align_self = "auto";
  std::string justify_self = "auto";

  bool disabled = false;
  std::optional<HitFacts> topmost_at_center;

  // Nearest first: ancestors[0] is the parent.
  std::vector<AncestorFacts> ancestors;
};

struct Contribution {
  std::string selector;
  std::string property;
  std::string value;
  std::string source_url;
  int line = 0;

  // "url:line", "url", or "" when the source is unknown.
  std::string Location() const {
    if (source_url.empty()) {
      return std::string();
    }
    if (line <= 0) {
      return source_url;
    }
    return base::StrCat({source_url, ":", base::NumberToString(line)});
  }
};

struct Diagnosis {
  Kind kind = Kind::kOverflow;
  std::string observation;  // One sentence, English UI text.
  std::vector<Contribution> contributing;
  std::string try_this;  // One concrete suggestion.
  Certainty certainty = Certainty::kRule;
};

// ---------------------------------------------------------------------------
// Helpers.

namespace internal {

inline bool Is(std::string_view value, std::string_view expected) {
  return base::EqualsCaseInsensitiveASCII(
      base::TrimWhitespaceASCII(value, base::TRIM_ALL), expected);
}

inline bool IsNone(std::string_view value) {
  return value.empty() || Is(value, "none");
}

inline bool HasToken(std::string_view list, std::string_view token) {
  for (std::string_view piece : base::SplitStringPiece(
           list, ", ", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    if (Is(piece, token)) {
      return true;
    }
  }
  return false;
}

inline bool IsFlex(std::string_view display) {
  return Is(display, "flex") || Is(display, "inline-flex");
}

inline bool IsGrid(std::string_view display) {
  return Is(display, "grid") || Is(display, "inline-grid");
}

inline bool IsInlineLevel(std::string_view display) {
  return base::StartsWith(base::TrimWhitespaceASCII(display, base::TRIM_ALL),
                          "inline", base::CompareCase::INSENSITIVE_ASCII);
}

inline bool IsPositioned(std::string_view position) {
  return !position.empty() && !Is(position, "static");
}

// Elements whose size comes from their content (img, input...): width and
// height apply to them even when they are display: inline.
inline bool IsReplaced(std::string_view tag) {
  for (std::string_view replaced :
       {"img", "video", "canvas", "iframe", "embed", "object", "input",
        "textarea", "select", "button", "svg", "audio", "picture"}) {
    if (Is(tag, replaced)) {
      return true;
    }
  }
  return false;
}

inline std::optional<double> ParsePx(std::string_view value) {
  value = base::TrimWhitespaceASCII(value, base::TRIM_ALL);
  if (!base::EndsWith(value, "px", base::CompareCase::INSENSITIVE_ASCII)) {
    return std::nullopt;
  }
  double px = 0;
  if (!base::StringToDouble(value.substr(0, value.size() - 2), &px)) {
    return std::nullopt;
  }
  return px;
}

inline std::string Px(double value) {
  return base::StrCat(
      {base::NumberToString(static_cast<int>(std::lround(value))), "px"});
}

inline std::string NameOf(const ElementFacts& element,
                          std::string_view fallback) {
  return element.selector.empty() ? std::string(fallback) : element.selector;
}

inline std::string ParentName(const NodeFacts& node) {
  return node.ancestors.empty() ? std::string("the parent")
                                : NameOf(node.ancestors.front(), "the parent");
}

inline std::string Rule(std::string_view selector, std::string_view body) {
  return base::StrCat({selector, " { ", body, " }"});
}

// Index of the declaration of `property` that wins the cascade: importance,
// then the style attribute, then specificity, then source order.
inline std::optional<size_t> CascadeWinner(
    const std::vector<MatchedDeclaration>& declarations,
    std::string_view property) {
  std::optional<size_t> winner;
  for (size_t i = 0; i < declarations.size(); ++i) {
    const MatchedDeclaration& candidate = declarations[i];
    if (!Is(candidate.property, property)) {
      continue;
    }
    if (!winner) {
      winner = i;
      continue;
    }
    const MatchedDeclaration& best = declarations[*winner];
    auto key = [](const MatchedDeclaration& d) {
      // User-agent rules lose to author rules of any specificity.
      return std::make_tuple(d.important, !d.user_agent, d.inline_style,
                             d.specificity);
    };
    if (key(candidate) >= key(best)) {
      winner = i;  // Ties go to the later declaration.
    }
  }
  return winner;
}

inline const MatchedDeclaration* Winning(const ElementFacts& element,
                                         std::string_view property) {
  std::optional<size_t> index = CascadeWinner(element.declarations, property);
  return index ? &element.declarations[*index] : nullptr;
}

inline Contribution FromDeclaration(const MatchedDeclaration& declaration) {
  return Contribution{declaration.selector, declaration.property,
                      declaration.value, declaration.source_url,
                      declaration.line};
}

// The declaration of `property` on `element` when one is matched, otherwise
// the computed value with no source.
inline Contribution Contribute(const ElementFacts& element,
                               std::string_view property,
                               std::string_view computed_value) {
  if (const MatchedDeclaration* declaration = Winning(element, property)) {
    return FromDeclaration(*declaration);
  }
  return Contribution{NameOf(element, "element"), std::string(property),
                      std::string(computed_value), std::string(), 0};
}

inline bool HasAuthorDeclaration(const ElementFacts& element,
                                 std::string_view property) {
  const MatchedDeclaration* declaration = Winning(element, property);
  return declaration && !declaration->user_agent;
}

}  // namespace internal

// Why `element` starts a new stacking context, as (property, value) pairs.
// Empty when it does not. Follows the CSS list of stacking-context triggers.
inline std::vector<std::pair<std::string, std::string>> StackingContextReasons(
    const ElementFacts& element) {
  using namespace internal;
  std::vector<std::pair<std::string, std::string>> reasons;
  auto add = [&](std::string_view property, std::string_view value) {
    reasons.emplace_back(std::string(property), std::string(value));
  };
  if (Is(element.position, "fixed") || Is(element.position, "sticky")) {
    add("position", element.position);
  }
  if (element.z_index &&
      ((Is(element.position, "relative") ||
        Is(element.position, "absolute")) ||
       IsFlex(element.parent_display) || IsGrid(element.parent_display))) {
    add("z-index", base::NumberToString(*element.z_index));
  }
  if (element.opacity < 1.0) {
    add("opacity", base::NumberToString(element.opacity));
  }
  if (!IsNone(element.transform)) {
    add("transform", element.transform);
  }
  if (!IsNone(element.filter)) {
    add("filter", element.filter);
  }
  if (!IsNone(element.backdrop_filter)) {
    add("backdrop-filter", element.backdrop_filter);
  }
  if (!IsNone(element.perspective)) {
    add("perspective", element.perspective);
  }
  if (!IsNone(element.clip_path)) {
    add("clip-path", element.clip_path);
  }
  if (!IsNone(element.mask_image)) {
    add("mask-image", element.mask_image);
  }
  if (Is(element.isolation, "isolate")) {
    add("isolation", element.isolation);
  }
  if (!element.mix_blend_mode.empty() &&
      !Is(element.mix_blend_mode, "normal")) {
    add("mix-blend-mode", element.mix_blend_mode);
  }
  for (std::string_view hint :
       {"transform", "opacity", "filter", "backdrop-filter", "perspective",
        "clip-path", "mask", "mask-image", "isolation", "mix-blend-mode",
        "z-index", "position"}) {
    if (HasToken(element.will_change, hint)) {
      add("will-change", element.will_change);
      break;
    }
  }
  for (std::string_view value : {"layout", "paint", "strict", "content"}) {
    if (HasToken(element.contain, value)) {
      add("contain", element.contain);
      break;
    }
  }
  if (Is(element.container_type, "size") ||
      Is(element.container_type, "inline-size")) {
    add("container-type", element.container_type);
  }
  return reasons;
}

// ---------------------------------------------------------------------------
// 1. Why does it overflow horizontally?

inline std::vector<Diagnosis> DiagnoseOverflow(const NodeFacts& node) {
  using namespace internal;
  std::vector<Diagnosis> out;
  const std::string name = NameOf(node, "The element");
  const std::string parent = ParentName(node);

  if (node.parent_content_width && node.width > *node.parent_content_width + 0.5) {
    const double parent_width = *node.parent_content_width;
    const std::string excess = Px(node.width - parent_width);
    const bool row = !base::StartsWith(node.parent_flex_direction, "column",
                                       base::CompareCase::INSENSITIVE_ASCII);
    std::optional<double> min_px = ParsePx(node.min_width);
    const MatchedDeclaration* width_rule = Winning(node, "width");
    std::optional<double> width_px =
        width_rule && !width_rule->user_agent ? ParsePx(width_rule->value)
                                              : std::nullopt;

    if (node.is_flex_item && row && Is(node.min_width, "auto") &&
        node.flex_shrink > 0 && !width_px) {
      out.push_back(
          {Kind::kOverflow,
           base::StrCat({name, " is ", excess, " wider than its flex container ",
                         parent, ": a flex item's default min-width: auto "
                         "keeps it from shrinking below its content."}),
           {Contribute(node, "min-width", node.min_width)},
           Rule(NameOf(node, "this element"), "min-width: 0;"),
           Certainty::kRule});
    } else if (node.is_flex_item && row && node.flex_shrink <= 0) {
      Contribution source = HasAuthorDeclaration(node, "flex-shrink")
                                ? Contribute(node, "flex-shrink", "0")
                                : Contribute(node, "flex", "none");
      out.push_back(
          {Kind::kOverflow,
           base::StrCat({name, " is ", excess, " wider than ", parent,
                         " because flex-shrink: 0 stops it from shrinking."}),
           {source},
           Rule(NameOf(node, "this element"), "flex-shrink: 1; min-width: 0;"),
           Certainty::kRule});
    } else if (min_px && *min_px > parent_width + 0.5) {
      out.push_back(
          {Kind::kOverflow,
           base::StrCat({name, " has min-width: ", Px(*min_px),
                         ", wider than ", parent, " (", Px(parent_width),
                         ")."}),
           {Contribute(node, "min-width", node.min_width)},
           Rule(NameOf(node, "this element"),
                base::StrCat({"min-width: min(", Px(*min_px), ", 100%);"})),
           Certainty::kRule});
    } else if (width_px && *width_px > parent_width + 0.5) {
      out.push_back(
          {Kind::kOverflow,
           base::StrCat({name, " has a fixed width: ", Px(*width_px),
                         ", wider than ", parent, " (", Px(parent_width),
                         ")."}),
           {FromDeclaration(*width_rule)},
           Rule(NameOf(node, "this element"), "max-width: 100%;"),
           Certainty::kRule});
    } else if (width_rule && !width_rule->user_agent &&
               Is(width_rule->value, "100%") &&
               Is(node.box_sizing, "content-box")) {
      out.push_back(
          {Kind::kOverflow,
           base::StrCat({name, " has width: 100% with box-sizing: content-box, "
                         "so its padding and border add ", excess,
                         " beyond ", parent, "."}),
           {FromDeclaration(*width_rule),
            Contribute(node, "box-sizing", node.box_sizing)},
           Rule(NameOf(node, "this element"), "box-sizing: border-box;"),
           Certainty::kRule});
    } else {
      out.push_back(
          {Kind::kOverflow,
           base::StrCat({name, " is ", excess, " wider than ", parent, "."}),
           {Contribute(node, "width", Px(node.width))},
           Rule(NameOf(node, "this element"), "max-width: 100%;"),
           Certainty::kCandidate});
    }
  }

  if (node.scroll_width > node.client_width + 0.5 &&
      Is(node.overflow_x, "visible")) {
    const std::string excess = Px(node.scroll_width - node.client_width);
    if (Is(node.white_space, "nowrap") || Is(node.white_space, "pre")) {
      out.push_back(
          {Kind::kOverflow,
           base::StrCat({"white-space: ", node.white_space,
                         " keeps the text of ", name,
                         " on one line, so its content is ", excess,
                         " wider than its box."}),
           {Contribute(node, "white-space", node.white_space)},
           Rule(NameOf(node, "this element"), "white-space: normal;"),
           Certainty::kRule});
    } else {
      out.push_back(
          {Kind::kOverflow,
           base::StrCat({"The content of ", name, " is ", excess,
                         " wider than its box and overflow-x is visible, so "
                         "it spills out."}),
           {Contribute(node, "overflow-x", node.overflow_x)},
           Rule(NameOf(node, "this element"), "overflow-x: auto;"),
           Certainty::kCandidate});
    }
  }
  return out;
}

// ---------------------------------------------------------------------------
// 2. Why doesn't z-index work?

inline std::vector<Diagnosis> DiagnoseZIndex(const NodeFacts& node) {
  using namespace internal;
  std::vector<Diagnosis> out;
  const std::string name = NameOf(node, "The element");
  const std::string self = NameOf(node, "this element");

  std::optional<std::string> z_value;
  const MatchedDeclaration* z_rule = Winning(node, "z-index");
  if (z_rule && !z_rule->user_agent && !Is(z_rule->value, "auto")) {
    z_value = z_rule->value;
  } else if (node.z_index) {
    z_value = base::NumberToString(*node.z_index);
  }

  const bool item_of_flex_or_grid =
      IsFlex(node.parent_display) || IsGrid(node.parent_display);
  if (!z_value) {
    out.push_back(
        {Kind::kZIndex,
         base::StrCat({name, " has z-index: auto, so it stacks in source "
                       "order with its siblings."}),
         {Contribute(node, "z-index", "auto")},
         Rule(self, "position: relative; z-index: 1;"),
         Certainty::kCandidate});
  } else if (!IsPositioned(node.position) && !item_of_flex_or_grid) {
    out.push_back(
        {Kind::kZIndex,
         base::StrCat({"z-index: ", *z_value, " has no effect because ", name,
                       " is position: static and not a flex or grid item."}),
         {Contribute(node, "z-index", *z_value),
          Contribute(node, "position", node.position)},
         Rule(self, "position: relative;"), Certainty::kRule});
  }

  for (const AncestorFacts& ancestor : node.ancestors) {
    auto reasons = StackingContextReasons(ancestor);
    if (reasons.empty()) {
      continue;
    }
    const std::string ancestor_name = NameOf(ancestor, "an ancestor");
    std::string why;
    std::vector<Contribution> contributing;
    for (const auto& [property, value] : reasons) {
      if (!why.empty()) {
        why += ", ";
      }
      base::StrAppend(&why, {property, ": ", value});
      contributing.push_back(Contribute(ancestor, property, value));
    }
    const std::string& first = reasons.front().first;
    std::string try_this =
        first == "z-index"
            ? Rule(ancestor_name,
                   "z-index: <higher than the element it must cover>;")
            : Rule(ancestor_name, base::StrCat({first, ": none;"}));
    if (first == "opacity") {
      try_this = Rule(ancestor_name, "opacity: 1;");
    } else if (first == "isolation") {
      try_this = Rule(ancestor_name, "isolation: auto;");
    } else if (first == "mix-blend-mode") {
      try_this = Rule(ancestor_name, "mix-blend-mode: normal;");
    } else if (first == "will-change") {
      try_this = Rule(ancestor_name, "will-change: auto;");
    } else if (first == "container-type") {
      try_this = Rule(ancestor_name, "container-type: normal;");
    } else if (first == "position") {
      try_this = Rule(ancestor_name,
                      "z-index: <higher than the element it must cover>;");
    }
    out.push_back(
        {Kind::kZIndex,
         base::StrCat({"Ancestor ", ancestor_name,
                       " creates a new stacking context (", why, "), so ",
                       name, "'s z-index only orders it inside ",
                       ancestor_name, "."}),
         std::move(contributing), std::move(try_this),
         Certainty::kCandidate});
    // The nearest context caps the element; contexts further up are a
    // second-order effect and would bury the useful line.
    break;
  }
  return out;
}

// ---------------------------------------------------------------------------
// 3. Why isn't it centered?

inline std::vector<Diagnosis> DiagnoseNotCentered(const NodeFacts& node) {
  using namespace internal;
  std::vector<Diagnosis> out;
  const std::string name = NameOf(node, "The element");
  const std::string self = NameOf(node, "this element");
  const std::string parent = ParentName(node);
  const AncestorFacts* parent_facts =
      node.ancestors.empty() ? nullptr : &node.ancestors.front();
  auto parent_contribution = [&](std::string_view property,
                                 std::string_view value) {
    if (parent_facts) {
      return Contribute(*parent_facts, property, value);
    }
    return Contribution{parent, std::string(property), std::string(value),
                        std::string(), 0};
  };

  bool horizontal_off = true;
  bool vertical_off = true;
  if (node.gaps) {
    horizontal_off = std::abs(node.gaps->left - node.gaps->right) > 1.0;
    vertical_off = std::abs(node.gaps->top - node.gaps->bottom) > 1.0;
    if (!horizontal_off && !vertical_off) {
      // Fills the parent edge to edge in both axes: the box is "centered"
      // but its content may not be. Only block-level auto width explains it.
      if (!(node.gaps->left <= 1.0 && node.gaps->right <= 1.0 &&
            !IsInlineLevel(node.display) && Is(node.specified_width, "auto") &&
            !IsFlex(node.parent_display) && !IsGrid(node.parent_display))) {
        return out;
      }
      horizontal_off = true;
    }
  }
  // Without measured gaps no axis is proven off-center.
  const Certainty certainty =
      node.gaps ? Certainty::kRule : Certainty::kCandidate;
  const bool margins_auto =
      Is(node.margin_left, "auto") && Is(node.margin_right, "auto");

  if (Is(node.position, "absolute") || Is(node.position, "fixed")) {
    std::string body = horizontal_off && vertical_off
                           ? "left: 50%; top: 50%; translate: -50% -50%;"
                       : horizontal_off ? "left: 50%; translate: -50% 0;"
                                        : "top: 50%; translate: 0 -50%;";
    out.push_back(
        {Kind::kNotCentered,
         base::StrCat({name, " is position: ", node.position,
                       ", so the alignment of ", parent,
                       " does not move it."}),
         {Contribute(node, "position", node.position)}, Rule(self, body),
         Certainty::kCandidate});
    return out;
  }

  auto centered = [](std::string_view v) {
    return Is(v, "center") || Is(v, "safe center") || Is(v, "space-around") ||
           Is(v, "space-evenly");
  };

  if (IsFlex(node.parent_display)) {
    const bool row = !base::StartsWith(node.parent_flex_direction, "column",
                                       base::CompareCase::INSENSITIVE_ASCII);
    auto main_axis = [&](std::string_view axis_name, bool margins_center) {
      if (centered(node.parent_justify_content) || margins_center) {
        return;
      }
      out.push_back(
          {Kind::kNotCentered,
           base::StrCat({parent, " is flex but justify-content is ",
                         node.parent_justify_content, ", so items pack at the "
                         "start of the ", axis_name, " axis."}),
           {parent_contribution("justify-content",
                                node.parent_justify_content)},
           Rule(parent, "justify-content: center;"), certainty});
    };
    auto cross_axis = [&](std::string_view axis_name, bool margins_center) {
      if (Is(node.align_self, "center") ||
          ((Is(node.align_self, "auto") || node.align_self.empty()) &&
           Is(node.parent_align_items, "center")) ||
          margins_center) {
        return;
      }
      out.push_back(
          {Kind::kNotCentered,
           base::StrCat({parent, " is flex but align-items is ",
                         node.parent_align_items, ", so ", name,
                         " sits at the start of the ", axis_name, " axis."}),
           {parent_contribution("align-items", node.parent_align_items)},
           Rule(parent, "align-items: center;"), certainty});
    };
    const bool vertical_margins_auto =
        Is(node.margin_top, "auto") && Is(node.margin_bottom, "auto");
    if (horizontal_off) {
      row ? main_axis("horizontal", margins_auto)
          : cross_axis("horizontal", margins_auto);
    }
    if (vertical_off) {
      row ? cross_axis("vertical", vertical_margins_auto)
          : main_axis("vertical", vertical_margins_auto);
    }
  } else if (IsGrid(node.parent_display)) {
    auto grid_axis = [&](std::string_view self_value,
                         std::string_view items_value,
                         std::string_view items_property,
                         std::string_view axis_name) {
      const bool self_auto = Is(self_value, "auto") || self_value.empty();
      if (Is(self_value, "center") || (self_auto && Is(items_value, "center"))) {
        return;
      }
      out.push_back(
          {Kind::kNotCentered,
           base::StrCat({parent, " is grid but ", items_property, " is ",
                         items_value, ", so ", name,
                         " fills or starts its cell on the ", axis_name,
                         " axis."}),
           {parent_contribution(items_property, items_value)},
           Rule(parent, "place-items: center;"), certainty});
    };
    if (horizontal_off && !margins_auto) {
      grid_axis(node.justify_self, node.parent_justify_items, "justify-items",
                "horizontal");
    }
    if (vertical_off) {
      grid_axis(node.align_self, node.parent_align_items, "align-items",
                "vertical");
    }
  } else {
    // Block (flow) layout.
    if (horizontal_off) {
      if (IsInlineLevel(node.display)) {
        if (!Is(node.parent_text_align, "center") &&
            !Is(node.parent_text_align, "-webkit-center")) {
          out.push_back(
              {Kind::kNotCentered,
               base::StrCat({name, " is display: ", node.display,
                             ", so margin: auto does not center it; inline "
                             "content follows ", parent, "'s text-align (",
                             node.parent_text_align, ")."}),
               {Contribute(node, "display", node.display),
                parent_contribution("text-align", node.parent_text_align)},
               Rule(parent, "text-align: center;"), certainty});
        }
      } else if (Is(node.specified_width, "auto") &&
                 !Is(node.display, "table")) {
        if (margins_auto) {
          out.push_back(
              {Kind::kNotCentered,
               base::StrCat({parent, " is block and ", name,
                             " has no width, so it fills the line and "
                             "margin: auto has nothing to center."}),
               {Contribute(node, "width", "auto"),
                Contribute(node, "margin-left", node.margin_left)},
               Rule(self, "width: fit-content;"), certainty});
        } else {
          out.push_back(
              {Kind::kNotCentered,
               base::StrCat({parent, " is block and ", name,
                             " has no width, so it fills the line and its "
                             "content starts at the left."}),
               {Contribute(node, "width", "auto")},
               Rule(self, "width: fit-content; margin-inline: auto;"),
               certainty});
        }
      } else if (!margins_auto) {
        out.push_back(
            {Kind::kNotCentered,
             base::StrCat({name, " has width: ", node.specified_width,
                           " but its side margins are not auto (",
                           node.margin_left, " / ", node.margin_right,
                           "), so it sits at the start of ", parent, "."}),
             {Contribute(node, "margin-left", node.margin_left),
              Contribute(node, "margin-right", node.margin_right)},
             Rule(self, "margin-inline: auto;"), certainty});
      }
    }
    if (vertical_off) {
      out.push_back(
          {Kind::kNotCentered,
           base::StrCat({parent, " uses block layout, which does not center "
                         "children vertically."}),
           {parent_contribution("display", node.parent_display)},
           Rule(parent, "display: grid; place-items: center;"), certainty});
    }
  }

  // Asymmetric fixed margins push an otherwise centered box aside.
  if (out.empty() && node.gaps && horizontal_off &&
      !Is(node.margin_left, "auto") && !Is(node.margin_right, "auto") &&
      !Is(node.margin_left, node.margin_right)) {
    out.push_back(
        {Kind::kNotCentered,
         base::StrCat({name, " has unequal side margins (", node.margin_left,
                       " / ", node.margin_right, "), which shift it."}),
         {Contribute(node, "margin-left", node.margin_left),
          Contribute(node, "margin-right", node.margin_right)},
         Rule(self, "margin-inline: 0;"), Certainty::kCandidate});
  }
  return out;
}

// ---------------------------------------------------------------------------
// 4. Why can't I click it?

inline std::vector<Diagnosis> DiagnoseNotClickable(const NodeFacts& node) {
  using namespace internal;
  std::vector<Diagnosis> out;
  const std::string name = NameOf(node, "The element");
  const std::string self = NameOf(node, "this element");
  bool hit_testing_skips_self = false;

  if (Is(node.display, "none")) {
    out.push_back({Kind::kNotClickable,
                   base::StrCat({name, " is display: none, so it is not "
                                 "rendered."}),
                   {Contribute(node, "display", node.display)},
                   Rule(self, "display: revert;"), Certainty::kRule});
    return out;
  }
  if (node.width <= 0 || node.height <= 0) {
    out.push_back(
        {Kind::kNotClickable,
         base::StrCat({name, " has no area (", Px(node.width), " x ",
                       Px(node.height), "), so there is nothing to click."}),
         {Contribute(node, node.width <= 0 ? "width" : "height",
                     Px(node.width <= 0 ? node.width : node.height))},
         Rule(self, IsInlineLevel(node.display) && !IsReplaced(node.tag)
                        ? "display: inline-block; min-width: 24px; "
                          "min-height: 24px;"
                        : "min-width: 24px; min-height: 24px;"),
         Certainty::kRule});
  }
  if (Is(node.visibility, "hidden") || Is(node.visibility, "collapse")) {
    hit_testing_skips_self = true;
    out.push_back({Kind::kNotClickable,
                   base::StrCat({name, " is visibility: ", node.visibility,
                                 ", which ignores clicks."}),
                   {Contribute(node, "visibility", node.visibility)},
                   Rule(self, "visibility: visible;"), Certainty::kRule});
  }
  if (Is(node.pointer_events, "none")) {
    hit_testing_skips_self = true;
    const AncestorFacts* source = nullptr;
    if (!HasAuthorDeclaration(node, "pointer-events")) {
      // pointer-events is inherited: find the ancestor that set it.
      for (const AncestorFacts& ancestor : node.ancestors) {
        if (Is(ancestor.pointer_events, "none") &&
            HasAuthorDeclaration(ancestor, "pointer-events")) {
          source = &ancestor;
          break;
        }
      }
      if (!source) {
        for (const AncestorFacts& ancestor : node.ancestors) {
          if (!Is(ancestor.pointer_events, "none")) {
            break;
          }
          source = &ancestor;  // Furthest ancestor of the "none" run.
        }
      }
    }
    if (source) {
      out.push_back(
          {Kind::kNotClickable,
           base::StrCat({name, " inherits pointer-events: none from ",
                         NameOf(*source, "an ancestor"), "."}),
           {Contribute(*source, "pointer-events", "none")},
           Rule(self, "pointer-events: auto;"), Certainty::kRule});
    } else {
      out.push_back({Kind::kNotClickable,
                     base::StrCat({name, " has pointer-events: none."}),
                     {Contribute(node, "pointer-events", "none")},
                     Rule(self, "pointer-events: auto;"), Certainty::kRule});
    }
  }
  if (node.disabled) {
    out.push_back(
        {Kind::kNotClickable,
         base::StrCat({name, " is disabled, so it does not receive clicks."}),
         {Contribution{NameOf(node, "element"), "disabled", "true",
                       std::string(), 0}},
         "Remove the disabled attribute, or style :disabled so the state is "
         "visible.",
         Certainty::kRule});
  }
  const ElementFacts* inert_source = node.inert ? &node : nullptr;
  if (!inert_source) {
    for (const AncestorFacts& ancestor : node.ancestors) {
      if (ancestor.inert) {
        inert_source = &ancestor;
        break;
      }
    }
  }
  if (inert_source) {
    const std::string source_name = NameOf(*inert_source, "an ancestor");
    out.push_back(
        {Kind::kNotClickable,
         inert_source == &node
             ? base::StrCat({name, " is inert, so it ignores clicks."})
             : base::StrCat({name, " is inside ", source_name,
                             ", which is inert, so it ignores clicks."}),
         {Contribution{source_name, "inert", "true", std::string(), 0}},
         base::StrCat({"Remove the inert attribute from ", source_name, "."}),
         Certainty::kRule});
  }
  // When hit testing skips the element itself, whatever sits underneath is
  // reported at its center; calling that a cover would be wrong.
  if (node.topmost_at_center && !node.topmost_at_center->is_self_or_descendant &&
      !hit_testing_skips_self && node.width > 0 && node.height > 0) {
    const HitFacts& hit = *node.topmost_at_center;
    const std::string cover = hit.selector.empty() ? "another element"
                                                   : hit.selector;
    const bool transparent =
        hit.opacity <= 0.0 || Is(hit.background_color, "transparent") ||
        Is(hit.background_color, "rgba(0, 0, 0, 0)");
    std::string subject;
    if (hit.selector.empty()) {
      subject = transparent ? "A transparent element" : "Another element";
    } else {
      subject = transparent ? base::StrCat({"Transparent ", hit.selector})
                            : hit.selector;
    }
    out.push_back(
        {Kind::kNotClickable,
         base::StrCat({subject, " covers ", name,
                       " at its center and takes the click."}),
         {Contribution{cover, "pointer-events", hit.pointer_events,
                       std::string(), 0}},
         Rule(cover, "pointer-events: none;"), Certainty::kRule});
  }
  return out;
}

// ---------------------------------------------------------------------------
// 5. Why doesn't this CSS apply?

namespace internal {

struct Applicability {
  bool applies = true;
  std::string reason;    // "is display: inline"
  std::string fix_rule;  // Full CSS rule to try.
};

inline Applicability CheckApplicability(const NodeFacts& node,
                                        std::string_view property) {
  const std::string self = NameOf(node, "this element");
  auto in = [&](std::initializer_list<std::string_view> list) {
    return std::ranges::any_of(list,
                               [&](std::string_view p) { return Is(property, p); });
  };
  const bool inline_box = Is(node.display, "inline") && !IsReplaced(node.tag);
  if (inline_box && in({"width", "height", "min-width", "min-height",
                        "max-width", "max-height", "aspect-ratio",
                        "margin-top", "margin-bottom", "margin-block",
                        "margin-block-start", "margin-block-end"})) {
    return {false, "is display: inline",
            Rule(self, "display: inline-block;")};
  }
  if (!IsPositioned(node.position) &&
      in({"top", "right", "bottom", "left", "inset", "inset-inline",
          "inset-block", "inset-inline-start", "inset-inline-end",
          "inset-block-start", "inset-block-end"})) {
    return {false, "is position: static", Rule(self, "position: relative;")};
  }
  const bool item = IsFlex(node.parent_display) || IsGrid(node.parent_display);
  if (Is(property, "z-index") && !IsPositioned(node.position) && !item) {
    return {false, "is position: static and not a flex or grid item",
            Rule(self, "position: relative;")};
  }
  const bool flex = IsFlex(node.display);
  const bool grid = IsGrid(node.display);
  if (!flex && in({"flex-direction", "flex-wrap", "flex-flow"})) {
    return {false, base::StrCat({"is display: ", node.display,
                                 ", not a flex container"}),
            Rule(self, "display: flex;")};
  }
  if (!flex && !grid &&
      in({"justify-content", "align-items", "gap", "row-gap", "column-gap",
          "place-items", "place-content"})) {
    return {false, base::StrCat({"is display: ", node.display,
                                 ", not a flex or grid container"}),
            Rule(self, "display: flex;")};
  }
  if (!grid && in({"grid-template-columns", "grid-template-rows",
                   "grid-template-areas", "grid-template", "grid-auto-flow",
                   "grid-auto-columns", "grid-auto-rows"})) {
    return {false, base::StrCat({"is display: ", node.display,
                                 ", not a grid container"}),
            Rule(self, "display: grid;")};
  }
  const std::string parent = ParentName(node);
  if (!IsFlex(node.parent_display) &&
      in({"flex", "flex-grow", "flex-shrink", "flex-basis"})) {
    return {false, base::StrCat({"is not a flex item (", parent, " is display: ",
                                 node.parent_display, ")"}),
            Rule(parent, "display: flex;")};
  }
  if (!item && Is(property, "order")) {
    return {false, base::StrCat({"is not a flex or grid item (", parent,
                                 " is display: ", node.parent_display, ")"}),
            Rule(parent, "display: flex;")};
  }
  if (!IsGrid(node.parent_display) &&
      in({"grid-column", "grid-row", "grid-area", "grid-column-start",
          "grid-column-end", "grid-row-start", "grid-row-end"})) {
    return {false, base::StrCat({"is not a grid item (", parent,
                                 " is display: ", node.parent_display, ")"}),
            Rule(parent, "display: grid;")};
  }
  if (Is(property, "vertical-align") && !IsInlineLevel(node.display) &&
      !Is(node.display, "table-cell")) {
    return {false, base::StrCat({"is display: ", node.display,
                                 ", and vertical-align only affects inline "
                                 "and table-cell boxes"}),
            Rule(self, "display: inline-block;")};
  }
  if (Is(property, "text-overflow") &&
      (Is(node.overflow_x, "visible") || !Is(node.white_space, "nowrap"))) {
    return {false, "does not clip its text (needs overflow: hidden and "
                   "white-space: nowrap)",
            Rule(self, "overflow: hidden; white-space: nowrap;")};
  }
  return {};
}

inline std::string OverrideReason(const MatchedDeclaration& winner,
                                  const MatchedDeclaration& loser) {
  if (winner.important && !loser.important) {
    return "!important";
  }
  if (loser.user_agent == winner.user_agent &&
      winner.inline_style && !loser.inline_style) {
    return "the style attribute";
  }
  if (winner.specificity > loser.specificity) {
    return base::StrCat({"specificity ", winner.specificity.ToString(),
                         " beats ", loser.specificity.ToString()});
  }
  return base::StrCat({"same specificity ", winner.specificity.ToString(),
                       ", declared later"});
}

}  // namespace internal

// `property` limits the check to one property; empty checks every author
// declaration matched on the node.
inline std::vector<Diagnosis> DiagnoseCssNotApplying(
    const NodeFacts& node,
    std::string_view property = std::string_view()) {
  using namespace internal;
  std::vector<Diagnosis> out;
  const std::string name = NameOf(node, "the element");

  std::vector<std::string> properties;
  if (!property.empty()) {
    properties.emplace_back(property);
  } else {
    for (const MatchedDeclaration& d : node.declarations) {
      if (!d.user_agent &&
          std::ranges::none_of(properties, [&](const std::string& p) {
            return Is(p, d.property);
          })) {
        properties.push_back(d.property);
      }
    }
  }

  for (const std::string& prop : properties) {
    std::optional<size_t> winner_index =
        CascadeWinner(node.declarations, prop);
    // If our cascade picks a declaration the runtime reported as overridden,
    // the real winner is missing from the facts (e.g. a rule CDP did not
    // return); trust the runtime and do not invent a winner.
    if (winner_index && node.declarations[*winner_index].overridden_by) {
      winner_index.reset();
    }
    for (size_t i = 0; i < node.declarations.size(); ++i) {
      const MatchedDeclaration& loser = node.declarations[i];
      if (!Is(loser.property, prop) || loser.user_agent ||
          (winner_index && i == *winner_index)) {
        continue;
      }
      if (winner_index) {
        const MatchedDeclaration& winner = node.declarations[*winner_index];
        if (winner.user_agent) {
          continue;  // Cannot happen with an author loser; defensive.
        }
        if (Is(winner.value, loser.value) &&
            winner.important == loser.important) {
          continue;  // Same result either way; not worth a line.
        }
        std::string fix =
            winner.inline_style
                ? base::StrCat({"Change the style attribute to ", prop, ": ",
                                loser.value, ";"})
                : Rule(winner.selector,
                       base::StrCat({prop, ": ", loser.value,
                                     winner.important ? " !important;" : ";"}));
        out.push_back(
            {Kind::kCssNotApplying,
             base::StrCat({loser.selector, " ", prop, ": ", loser.value,
                           " is overridden by ", winner.selector, " ", prop,
                           ": ", winner.value, " (",
                           OverrideReason(winner, loser), ")."}),
             {FromDeclaration(loser), FromDeclaration(winner)},
             std::move(fix), Certainty::kRule});
      } else if (loser.overridden_by) {
        // Only reached if the winner is not in the facts, so the reason is
        // unknown; the runtime still told us it lost.
        out.push_back(
            {Kind::kCssNotApplying,
             base::StrCat({loser.selector, " ", prop, ": ", loser.value,
                           " is overridden by ", *loser.overridden_by, "."}),
             {FromDeclaration(loser)},
             Rule(*loser.overridden_by,
                  base::StrCat({prop, ": ", loser.value, ";"})),
             Certainty::kRule});
      }
    }
    // A declaration that wins the cascade can still do nothing.
    if (winner_index && !node.declarations[*winner_index].user_agent) {
      const MatchedDeclaration& winner = node.declarations[*winner_index];
      Applicability check = CheckApplicability(node, prop);
      if (!check.applies) {
        out.push_back(
            {Kind::kCssNotApplying,
             base::StrCat({prop, ": ", winner.value, " has no effect because ",
                           name, " ", check.reason, "."}),
             {FromDeclaration(winner)}, std::move(check.fix_rule),
             Certainty::kRule});
      }
    }
  }
  return out;
}

// ---------------------------------------------------------------------------

inline std::vector<Diagnosis> Diagnose(
    Kind kind,
    const NodeFacts& node,
    std::string_view property = std::string_view()) {
  switch (kind) {
    case Kind::kOverflow:
      return DiagnoseOverflow(node);
    case Kind::kZIndex:
      return DiagnoseZIndex(node);
    case Kind::kNotCentered:
      return DiagnoseNotCentered(node);
    case Kind::kNotClickable:
      return DiagnoseNotClickable(node);
    case Kind::kCssNotApplying:
      return DiagnoseCssNotApplying(node, property);
  }
  return {};
}

}  // namespace mori::studio::why

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_WHY_CORE_H_

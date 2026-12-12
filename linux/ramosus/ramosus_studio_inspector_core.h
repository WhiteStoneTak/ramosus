// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Ramosus Studio Visual Inspector (STUDIO_SPEC.md 5.1, ST1): the pure part.
// The guards that keep user input from escaping Studio's stylesheet, the
// stylesheet text itself, px parsing, spacing tokens and the override
// history behind Undo / Redo. No CDP, no Views, no gfx, so that
// tests/ramosus_studio_test.cc can run it. The geometry helpers (Measure,
// GapBands, QuadBounds) need gfx and stay in ramosus_studio_inspector.h.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_INSPECTOR_CORE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_INSPECTOR_CORE_H_

#include <stddef.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio_core.h"

namespace mori::studio {

// One temporary property override. `before` is the computed value when
// Studio first overrode the property on that selector (empty if unknown);
// `after` is the value Studio applies.
struct StyleOverride {
  StyleOverride() = default;
  StyleOverride(std::string selector,
                std::string property,
                std::string before,
                std::string after)
      : selector(std::move(selector)),
        property(std::move(property)),
        before(std::move(before)),
        after(std::move(after)) {}
  bool operator==(const StyleOverride&) const = default;

  std::string selector;
  std::string property;
  std::string before;
  std::string after;
};

namespace inspector {

inline constexpr size_t kMaxSelectorLength = 1024;
inline constexpr size_t kMaxPropertyLength = 64;
inline constexpr size_t kMaxValueLength = 256;
// More than this many overrides on one tab is a runaway, not a design.
inline constexpr size_t kMaxOverrides = 200;
inline constexpr size_t kMaxUndoSteps = 100;
// The first line of Studio's stylesheet. Inspector stylesheets belong to
// the document, not to a DevTools session, so this is how a later session
// tells Studio's sheet from one the user's DevTools made.
inline constexpr char kStyleSheetMarker[] =
    "/* Ramosus Studio: temporary overrides.";

// Input that ends up inside the stylesheet text must not be able to close
// the rule or open another one: no braces, semicolons, comments, at-rules,
// "!" (Studio adds !important itself), quotes, angle brackets or control
// characters. Selectors may contain CSS escapes (backslash), which are
// identifier characters to the CSS tokenizer, never structure.
bool IsSafeSelector(std::string_view selector);
bool IsSafeProperty(std::string_view property);
bool IsSafeValue(std::string_view value);

// "16px" or "16.5px" (or "0") → 16 / 16.5 / 0; anything else → nullopt.
std::optional<double> ParsePx(std::string_view value);
// CSS px with at most one decimal and no trailing zeros: "16px", "12.5px".
std::string FormatPx(double css_px);

// The text of Studio's inspector stylesheet: one rule per selector (in the
// order selectors first appear) with each property `!important`, in the
// order the overrides were made, so a later shorthand or longhand wins as
// it did when the user made it. Unsafe entries are skipped.
std::string StyleSheetText(const std::vector<StyleOverride>& overrides);

// The overrides as a CSS diff for people and agents: the same rules, each
// declaration with its before value in a comment.
std::string OverridesToCss(const std::vector<StyleOverride>& overrides);

// The page's spacing tokens: custom properties (from computed style
// name/value pairs) whose value is a plain px length in (0, kMaxSnapToken].
// Sorted, deduplicated, at most 64.
std::vector<double> SpacingTokens(
    const std::vector<std::pair<std::string, std::string>>& computed);

// "8px" "8px 4px" "8px 4px 2px" "8px 4px 2px 1px": the shortest CSS
// shorthand for four sides (top, right, bottom, left).
std::string CollapseSides(const std::string& top,
                          const std::string& right,
                          const std::string& bottom,
                          const std::string& left);

// Ramosus's own history of overrides: snapshots, so Undo and Redo restore
// exactly what the page showed.
class OverrideHistory {
 public:
  OverrideHistory();
  OverrideHistory(const OverrideHistory&) = delete;
  OverrideHistory& operator=(const OverrideHistory&) = delete;
  ~OverrideHistory();

  // Sets one property on one selector. With `new_step` false the change is
  // folded into the last step (one Undo per drag). An `after` equal to the
  // first `before` removes the override. A property set again keeps its
  // first `before` and moves to the end (it applies last). False for unsafe
  // input or when the tab already has kMaxOverrides.
  bool Set(const StyleOverride& change, bool new_step = true);
  bool Undo();
  bool Redo();
  bool CanUndo() const { return !undo_.empty(); }
  bool CanRedo() const { return !redo_.empty(); }
  void Clear();

  const std::vector<StyleOverride>& current() const { return current_; }
  const StyleOverride* Find(std::string_view selector,
                            std::string_view property) const;

 private:
  std::vector<StyleOverride> current_;
  std::vector<std::vector<StyleOverride>> undo_;
  std::vector<std::vector<StyleOverride>> redo_;
};

// --- Definitions ---------------------------------------------------------------

namespace internal {

inline bool HasControlCharacter(std::string_view text) {
  return std::any_of(text.begin(), text.end(), [](char c) {
    const unsigned char u = static_cast<unsigned char>(c);
    return u < 0x20 || u == 0x7F;
  });
}

inline bool HasStructure(std::string_view text) {
  // ">" stays allowed: it is the child combinator of generated selectors.
  return text.find_first_of("{};<!@\"'") != std::string_view::npos ||
         text.find("/*") != std::string_view::npos ||
         text.find("*/") != std::string_view::npos;
}

}  // namespace internal

inline bool IsSafeSelector(std::string_view selector) {
  if (selector.empty() || selector.size() > kMaxSelectorLength ||
      internal::HasControlCharacter(selector)) {
    return false;
  }
  // Attribute selectors are never generated with quotes (see kDescribe), so
  // quotes are refused along with the rest of the structure.
  return !internal::HasStructure(selector);
}

inline bool IsSafeProperty(std::string_view property) {
  if (property.empty() || property.size() > kMaxPropertyLength) {
    return false;
  }
  size_t i = 0;
  while (i < property.size() && i < 2 && property[i] == '-') {
    ++i;
  }
  if (i >= property.size() || !base::IsAsciiLower(property[i])) {
    return false;
  }
  for (; i < property.size(); ++i) {
    const char c = property[i];
    if (!base::IsAsciiLower(c) && !base::IsAsciiDigit(c) && c != '-') {
      return false;
    }
  }
  return true;
}

inline bool IsSafeValue(std::string_view value) {
  std::string_view trimmed = base::TrimWhitespaceASCII(value, base::TRIM_ALL);
  if (trimmed.empty() || value.size() > kMaxValueLength ||
      internal::HasControlCharacter(value) || value.find('\\') != std::string_view::npos) {
    return false;
  }
  return !internal::HasStructure(value);
}

inline std::optional<double> ParsePx(std::string_view value) {
  std::string_view text = base::TrimWhitespaceASCII(value, base::TRIM_ALL);
  if (text == "0") {
    return 0.0;
  }
  if (text.size() < 3 || !text.ends_with("px")) {
    return std::nullopt;
  }
  text.remove_suffix(2);
  double number = 0;
  if (!base::StringToDouble(text, &number) || !std::isfinite(number)) {
    return std::nullopt;
  }
  return number;
}

inline std::string FormatPx(double css_px) {
  if (!std::isfinite(css_px)) {
    return "0";
  }
  const double rounded = std::round(css_px * 10) / 10;
  if (std::fabs(rounded - std::round(rounded)) < 1e-9) {
    const long whole = std::lround(rounded);
    return whole == 0 ? "0" : base::StringPrintf("%ldpx", whole);
  }
  return base::StringPrintf("%.1fpx", rounded);
}

namespace internal {

// Selectors in first-appearance order, each with its declarations in order.
inline std::vector<std::pair<std::string, std::vector<const StyleOverride*>>>
GroupBySelector(const std::vector<StyleOverride>& overrides) {
  std::vector<std::pair<std::string, std::vector<const StyleOverride*>>> rules;
  for (const StyleOverride& o : overrides) {
    if (!IsSafeSelector(o.selector) || !IsSafeProperty(o.property) ||
        !IsSafeValue(o.after)) {
      continue;
    }
    auto it = std::find_if(rules.begin(), rules.end(), [&](const auto& rule) {
      return rule.first == o.selector;
    });
    if (it == rules.end()) {
      rules.emplace_back(o.selector, std::vector<const StyleOverride*>());
      it = rules.end() - 1;
    }
    it->second.push_back(&o);
  }
  return rules;
}

}  // namespace internal

inline std::string StyleSheetText(const std::vector<StyleOverride>& overrides) {
  const auto rules = internal::GroupBySelector(overrides);
  if (rules.empty()) {
    return std::string();
  }
  std::string text = std::string(kStyleSheetMarker) +
                     " Nothing here is written to your files. */\n";
  for (const auto& [selector, declarations] : rules) {
    text += selector + " {\n";
    for (const StyleOverride* o : declarations) {
      text += "  " + o->property + ": " +
              std::string(base::TrimWhitespaceASCII(o->after, base::TRIM_ALL)) +
              " !important;\n";
    }
    text += "}\n";
  }
  return text;
}

inline std::string OverridesToCss(const std::vector<StyleOverride>& overrides) {
  std::string text;
  for (const auto& [selector, declarations] : internal::GroupBySelector(overrides)) {
    text += selector + " {\n";
    for (const StyleOverride* o : declarations) {
      text += "  " + o->property + ": " +
              std::string(base::TrimWhitespaceASCII(o->after, base::TRIM_ALL)) +
              ";";
      // The before value is page data: keep it from closing the comment.
      if (!o->before.empty() && IsSafeValue(o->before)) {
        text += "  /* was: " + o->before + " */";
      }
      text += "\n";
    }
    text += "}\n";
  }
  return text;
}

inline std::vector<double> SpacingTokens(
    const std::vector<std::pair<std::string, std::string>>& computed) {
  std::set<double> tokens;
  for (const auto& [name, value] : computed) {
    if (!name.starts_with("--")) {
      continue;
    }
    std::optional<double> px = ParsePx(value);
    if (px && *px > 0 && *px <= kMaxSnapToken) {
      tokens.insert(*px);
    }
    if (tokens.size() >= 64) {
      break;
    }
  }
  return std::vector<double>(tokens.begin(), tokens.end());
}

inline std::string CollapseSides(const std::string& top,
                          const std::string& right,
                          const std::string& bottom,
                          const std::string& left) {
  if (top == right && right == bottom && bottom == left) {
    return top;
  }
  if (top == bottom && right == left) {
    return top + " " + right;
  }
  if (right == left) {
    return top + " " + right + " " + bottom;
  }
  return top + " " + right + " " + bottom + " " + left;
}

inline OverrideHistory::OverrideHistory() = default;
inline OverrideHistory::~OverrideHistory() = default;

inline bool OverrideHistory::Set(const StyleOverride& change, bool new_step) {
  if (!IsSafeSelector(change.selector) || !IsSafeProperty(change.property) ||
      !IsSafeValue(change.after)) {
    return false;
  }
  auto existing = std::find_if(current_.begin(), current_.end(),
                               [&](const StyleOverride& o) {
                                 return o.selector == change.selector &&
                                        o.property == change.property;
                               });
  if (existing == current_.end() && current_.size() >= kMaxOverrides) {
    return false;
  }
  if (new_step || undo_.empty()) {
    undo_.push_back(current_);
    if (undo_.size() > kMaxUndoSteps) {
      undo_.erase(undo_.begin());
    }
  }
  redo_.clear();
  std::string before = change.before;
  if (existing != current_.end()) {
    before = existing->before;
    current_.erase(existing);
  }
  const std::string after(
      base::TrimWhitespaceASCII(change.after, base::TRIM_ALL));
  if (after != before) {
    current_.emplace_back(change.selector, change.property, before, after);
  }
  return true;
}

inline bool OverrideHistory::Undo() {
  if (undo_.empty()) {
    return false;
  }
  redo_.push_back(std::move(current_));
  current_ = std::move(undo_.back());
  undo_.pop_back();
  return true;
}

inline bool OverrideHistory::Redo() {
  if (redo_.empty()) {
    return false;
  }
  undo_.push_back(std::move(current_));
  current_ = std::move(redo_.back());
  redo_.pop_back();
  return true;
}

inline void OverrideHistory::Clear() {
  current_.clear();
  undo_.clear();
  redo_.clear();
}

inline const StyleOverride* OverrideHistory::Find(std::string_view selector,
                                           std::string_view property) const {
  for (const StyleOverride& o : current_) {
    if (o.selector == selector && o.property == property) {
      return &o;
    }
  }
  return nullptr;
}

}  // namespace inspector

}  // namespace mori::studio

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_STUDIO_INSPECTOR_CORE_H_

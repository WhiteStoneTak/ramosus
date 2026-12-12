// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Evidence (docs/ramosus/NEXT_GEN_SPEC.md 9.2): a quote the user selected,
// where it came from and when, kept with an Activity's path. Pure helpers
// (cleaning the quote, the link back to the passage, the Markdown export),
// unit tested in tests/ramosus_evidence_test.cc.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_EVIDENCE_CORE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_EVIDENCE_CORE_H_

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "url/gurl.h"

namespace mori::workspace {

struct Evidence {
  std::string id, activity_id, path_id, page_id;
  std::string url;  // Without a fragment.
  std::string title, quote, selector, conditions, note;
  int64_t captured = 0;  // Microseconds since the Windows epoch.
  int pos = 0;

  bool operator==(const Evidence&) const = default;
};

inline constexpr size_t kMaxQuoteChars = 2000;

// The selected text on one line of single spaces, at most 2,000 UTF-16
// units (never splitting a surrogate pair).
inline std::string CleanQuote(std::string_view text) {
  std::u16string in = base::UTF8ToUTF16(text);
  std::u16string out;
  bool space = false;
  for (char16_t c : in) {
    if (c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' || c == 0xA0) {
      space = !out.empty();
      continue;
    }
    if (space) {
      out.push_back(u' ');
      space = false;
    }
    out.push_back(c);
  }
  if (out.size() > kMaxQuoteChars) {
    size_t cut = kMaxQuoteChars;
    if (out[cut - 1] >= 0xD800 && out[cut - 1] <= 0xDBFF) {
      --cut;
    }
    out.resize(cut);
  }
  return base::UTF16ToUTF8(out);
}

// Percent-encoding for a text directive: '-', ',' and '&' are syntax there,
// so only letters, digits and a few marks stay as they are.
inline std::string EncodeTextDirective(std::string_view text) {
  std::string out;
  for (unsigned char c : text) {
    if (base::IsAsciiAlphaNumeric(c) || c == '.' || c == '_' || c == '~' ||
        c == '!' || c == '*' || c == '\'' || c == '(' || c == ')') {
      out.push_back(static_cast<char>(c));
    } else {
      base::StringAppendF(&out, "%%%02X", c);
    }
  }
  return out;
}

inline constexpr size_t kFragmentWords = 4;

// The value of `#:~:text=` that finds the quote again: the whole quote when
// short, else its first and last four words (textStart,textEnd).
inline std::string TextFragmentFor(std::string_view quote) {
  std::vector<std::string_view> words = base::SplitStringPiece(
      quote, " ", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
  if (words.empty()) {
    return std::string();
  }
  if (words.size() <= 2 * kFragmentWords) {
    return EncodeTextDirective(base::JoinString(words, " "));
  }
  std::vector<std::string_view> start(words.begin(),
                                      words.begin() + kFragmentWords);
  std::vector<std::string_view> end(words.end() - kFragmentWords, words.end());
  return EncodeTextDirective(base::JoinString(start, " ")) + "," +
         EncodeTextDirective(base::JoinString(end, " "));
}

// The page without its own fragment.
inline std::string WithoutFragment(const GURL& url) {
  return url.is_valid() ? url.GetWithoutRef().spec() : std::string();
}

// The link back to the passage (Chromium scrolls to it and highlights it).
inline std::string EvidenceLink(const Evidence& evidence) {
  if (evidence.selector.empty()) {
    return evidence.url;
  }
  return evidence.url + "#:~:text=" + evidence.selector;
}

// "accessed 2026-12-12" in local time (UTC for tests).
inline std::string AccessedDate(int64_t captured, bool local = true) {
  const base::Time time =
      base::Time::FromDeltaSinceWindowsEpoch(base::Microseconds(captured));
  base::Time::Exploded exploded;
  if (local) {
    time.LocalExplode(&exploded);
  } else {
    time.UTCExplode(&exploded);
  }
  return base::StringPrintf("%04d-%02d-%02d", exploded.year, exploded.month,
                            exploded.day_of_month);
}

// 9.2 "Copy Evidence as Markdown":
//   > quote
//   — [title](link), accessed 2026-11-18. Conditions: GPU, batch 1
inline std::string EvidenceMarkdown(const std::vector<Evidence>& items,
                                    bool local_dates = true) {
  std::string out;
  for (const Evidence& e : items) {
    if (!out.empty()) {
      out += "\n";
    }
    out += "> " + e.quote + "\n";
    std::string title = e.title.empty() ? e.url : e.title;
    base::ReplaceChars(title, "[]", "", &title);
    out += "— [" + title + "](" + EvidenceLink(e) + "), accessed " +
           AccessedDate(e.captured, local_dates) + ".";
    if (!e.conditions.empty()) {
      out += " Conditions: " + e.conditions;
    }
    if (!e.note.empty()) {
      out += " Note: " + e.note;
    }
    out += "\n";
  }
  return out;
}

}  // namespace mori::workspace

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_EVIDENCE_CORE_H_

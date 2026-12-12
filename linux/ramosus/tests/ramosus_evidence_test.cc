// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Evidence helpers (NEXT_GEN_SPEC 9.2).

#include "chrome/browser/ui/views/ramosus/ramosus_evidence_core.h"

#include <iostream>

#include "base/check.h"
#include "base/check_op.h"

namespace {
using namespace mori::workspace;

void Quotes() {
  CHECK_EQ(CleanQuote("  The M4\n\tchip  is fast. "), "The M4 chip is fast.");
  const std::string long_quote(3000, 'a');
  CHECK_EQ(CleanQuote(long_quote).size(), kMaxQuoteChars);
  // A surrogate pair is not split at the cut.
  std::string emoji(kMaxQuoteChars - 1, 'a');
  emoji += "\xF0\x9F\x98\x80";  // U+1F600
  const std::u16string cut = base::UTF8ToUTF16(CleanQuote(emoji));
  CHECK(cut.back() < 0xD800 || cut.back() > 0xDBFF);
}

void Fragments() {
  CHECK_EQ(TextFragmentFor("Up to 1.8x faster"), "Up%20to%201.8x%20faster");
  // Directive syntax characters are encoded.
  CHECK_EQ(TextFragmentFor("a-b, c&d"), "a%2Db%2C%20c%26d");
  // Long quotes: the first and last four words.
  CHECK_EQ(TextFragmentFor("one two three four five six seven eight nine ten"),
           "one%20two%20three%20four,seven%20eight%20nine%20ten");
  CHECK_EQ(TextFragmentFor("   "), "");
  // Non-ASCII as UTF-8 bytes.
  CHECK_EQ(TextFragmentFor("é"), "%C3%A9");
}

void Links() {
  Evidence e;
  e.url = WithoutFragment(GURL("https://ex.com/a?x=1#old"));
  CHECK_EQ(e.url, "https://ex.com/a?x=1");
  CHECK_EQ(EvidenceLink(e), "https://ex.com/a?x=1");
  e.selector = "Up%20to";
  CHECK_EQ(EvidenceLink(e), "https://ex.com/a?x=1#:~:text=Up%20to");
}

void Markdown() {
  Evidence e;
  e.quote = "Up to 1.8x faster";
  e.title = "Mac mini [M4]";
  e.url = "https://ex.com/mini";
  e.selector = "Up%20to%201.8x%20faster";
  // 2026-11-18 00:00 UTC.
  e.captured = (base::Time::FromSecondsSinceUnixEpoch(1794960000) -
                base::Time::FromDeltaSinceWindowsEpoch(base::TimeDelta()))
                   .InMicroseconds();
  e.conditions = "GPU, batch 1";
  const std::string md = EvidenceMarkdown({e}, /*local_dates=*/false);
  CHECK_EQ(md,
           "> Up to 1.8x faster\n"
           "— [Mac mini M4](https://ex.com/mini#:~:text=Up%20to%201.8x%20"
           "faster), accessed 2026-11-18. Conditions: GPU, batch 1\n");
  Evidence f = e;
  f.conditions.clear();
  f.note = "check later";
  CHECK(EvidenceMarkdown({e, f}, false).find("\n\n> Up") != std::string::npos);
  CHECK(EvidenceMarkdown({f}, false).ends_with(". Note: check later\n"));
}

}  // namespace

int main() {
  Quotes();
  Fragments();
  Links();
  Markdown();
  std::cout << "Evidence regressions passed\n";
}

// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Ramosus's search engines: Google (the default on a new profile), Bing,
// DuckDuckGo, Brave and Perplexity. Settings offers exactly these.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SEARCH_ENGINES_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SEARCH_ENGINES_H_

#include <array>
#include <string_view>

class Profile;

namespace mori {

struct SearchEngine {
  std::u16string_view label;    // As Settings shows it.
  std::u16string_view keyword;  // Chromium's key for the engine.
  std::string_view search_url;
  std::string_view suggest_url;  // Empty: no suggestions.
  std::string_view favicon_url;
};

// URLs as in Chromium 157's prepopulated_engines.json, except Google, whose
// entry ungoogled-chromium replaces: its plain search URL, and no suggestions
// (Google's suggest URL needs Google-only parameters and an API key).
inline constexpr std::array<SearchEngine, 5> kSearchEngines = {{
    {u"Google", u"google.com", "https://www.google.com/search?q={searchTerms}",
     "", "https://www.google.com/favicon.ico"},
    {u"Bing", u"bing.com", "https://www.bing.com/search?q={searchTerms}",
     "https://www.bing.com/osjson.aspx?query={searchTerms}&language={language}",
     "https://www.bing.com/favicon.ico"},
    {u"DuckDuckGo", u"duckduckgo.com", "https://duckduckgo.com/?q={searchTerms}",
     "https://duckduckgo.com/ac/?q={searchTerms}&type=list",
     "https://duckduckgo.com/favicon.ico"},
    {u"Brave", u"search.brave.com",
     "https://search.brave.com/search?q={searchTerms}",
     "https://search.brave.com/api/suggest?q={searchTerms}&rich=true&rich_verticals=true",
     "https://cdn.search.brave.com/serp/favicon.ico"},
    {u"Perplexity", u"perplexity.ai",
     "https://www.perplexity.ai/search?q={searchTerms}",
     "https://suggest.perplexity.ai/suggest?q={searchTerms}",
     "https://www.perplexity.ai/favicon.ico"},
}};

// Adds any of them the profile lacks and, the first time only, makes Google
// the default. Waits for the engine list and Ramosus's settings to load.
void SetUpSearchEngines(Profile* profile);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SEARCH_ENGINES_H_

// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The Shields engine (adblock-rust through linux/shields/ffi) on synthetic
// lists: blocking, exceptions, $important, redirects, cosmetic rules, the
// public suffix lookups, and the serialized cache.

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "base/check.h"
#include "base/check_op.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/time/time.h"
#include "base/values.h"
#include "third_party/rust/ramosus_shields/ffi/domain_resolver.h"
#include "third_party/rust/ramosus_shields/ffi/src/lib.rs.h"

namespace {
using ramosus_shields::Engine;
using ramosus_shields::FilterList;

rust::Box<Engine> Build(const std::string& text, bool trusted = false) {
  std::vector<FilterList> lists;
  lists.push_back(FilterList{rust::String(text), trusted});
  return ramosus_shields::new_engine(
      rust::Slice<const FilterList>(lists.data(), lists.size()));
}

ramosus_shields::MatchResult Check(const Engine& engine,
                                   const std::string& url,
                                   const std::string& host,
                                   const std::string& page,
                                   const std::string& type,
                                   bool third_party = true) {
  return engine.check(url, host, page, type, third_party, "GET");
}

void Domains() {
  // Rule text, not hosts: refused, not a crash (HostIsRegistryIdentifier
  // CHECKs its input is canonical).
  CHECK(!ramosus_shields::IsPublicSuffix("tikimall.*"));
  CHECK(!ramosus_shields::IsPublicSuffix("a b.com"));
  CHECK(!ramosus_shields::IsPublicSuffix("127.0.0.1"));
  CHECK(!ramosus_shields::IsPublicSuffix("EXAMPLE.COM"));
  CHECK(ramosus_shields::IsPublicSuffix("co.uk"));
  CHECK_EQ(ramosus_shields::HostDomainStart("tikimall.*"), 0u);
  CHECK_EQ(ramosus_shields::HostDomainStart("www.example.com"), 4u);
  CHECK_EQ(ramosus_shields::HostDomainStart("a.b.co.uk"), 2u);
  CHECK_EQ(ramosus_shields::HostDomainStart("example.com"), 0u);
  CHECK_EQ(ramosus_shields::HostDomainStart("192.168.0.1"), 0u);
  CHECK_EQ(ramosus_shields::HostDomainStart("localhost"), 0u);
  CHECK_EQ(ramosus_shields::HostDomainStart(""), 0u);
  CHECK(ramosus_shields::IsPublicSuffix("com"));
  CHECK(ramosus_shields::IsPublicSuffix("co.uk"));
  CHECK(!ramosus_shields::IsPublicSuffix("example.co.uk"));
}

void BlocksAndExceptions() {
  auto engine = Build(
      "||ads.example^\n"
      "/banner/*$image\n"
      "@@||ads.example/ok.js$script\n"
      "||tracker.example^$third-party\n"
      "||always.example^$important\n"
      "@@||always.example^\n"
      "this is not [a rule\n");
  CHECK(Check(*engine, "https://ads.example/a.js", "ads.example",
              "news.test", "script").block);
  auto ok = Check(*engine, "https://ads.example/ok.js", "ads.example",
                  "news.test", "script");
  CHECK(!ok.block);
  CHECK(ok.exception);
  CHECK(Check(*engine, "https://cdn.test/banner/x.png", "cdn.test",
              "news.test", "image").block);
  CHECK(!Check(*engine, "https://cdn.test/banner/x.js", "cdn.test",
               "news.test", "script").block);
  // $third-party: the tracker's own pages load it.
  CHECK(Check(*engine, "https://tracker.example/t.gif", "tracker.example",
              "news.test", "image").block);
  CHECK(!Check(*engine, "https://tracker.example/t.gif", "tracker.example",
               "tracker.example", "image", /*third_party=*/false).block);
  auto important = Check(*engine, "https://always.example/x", "always.example",
                         "news.test", "script");
  CHECK(important.block);
  CHECK(important.important);
  CHECK(!Check(*engine, "https://news.test/story.js", "news.test",
               "news.test", "script", false).block);
}

void Redirects() {
  auto engine = Build("||ads.example/lib.js$script,redirect=noop.js\n");
  const std::string resources = R"([{"name":"noop.js","aliases":[],)"
                                R"("kind":{"mime":"application/javascript"},)"
                                R"("content":"KGZ1bmN0aW9uKCl7fSkoKTs="}])";
  CHECK(engine->use_resources_json(resources));
  CHECK(!engine->use_resources_json("{not json"));
  auto r = Check(*engine, "https://ads.example/lib.js", "ads.example",
                 "news.test", "script");
  CHECK(r.block);
  CHECK(std::string(r.redirect).starts_with("data:application/javascript"));
}

void Cosmetic() {
  auto engine = Build(
      "news.test##.ad-slot\n"
      "##.sponsored\n"
      "other.test#@#.sponsored\n"
      "news.test##+js(noop.js)\n",
      /*trusted=*/true);
  const std::string resources = R"([{"name":"noop.js","aliases":[],)"
                                R"("kind":{"mime":"application/javascript"},)"
                                R"("content":"KGZ1bmN0aW9uKCl7fSkoKTs="}])";
  CHECK(engine->use_resources_json(resources));
  auto page = engine->url_cosmetic_resources("https://news.test/story");
  bool slot = false;
  for (const auto& s : page.hide_selectors) {
    slot |= std::string(s) == ".ad-slot";
  }
  CHECK(slot);
  CHECK(!page.generichide);
  CHECK(!std::string(page.injected_script).empty());
  // Generic rules come per class, and an exception page opts out.
  std::vector<rust::String> classes = {"sponsored", "story"};
  std::vector<rust::String> none;
  std::vector<rust::String> exceptions;
  for (const auto& e : page.exceptions) {
    exceptions.push_back(e);
  }
  auto generic = engine->hidden_class_id_selectors(
      rust::Slice<const rust::String>(classes.data(), classes.size()),
      rust::Slice<const rust::String>(none.data(), none.size()),
      rust::Slice<const rust::String>(exceptions.data(), exceptions.size()));
  CHECK_EQ(generic.size(), 1u);
  CHECK_EQ(std::string(generic[0]), ".sponsored");
  auto other = engine->url_cosmetic_resources("https://other.test/");
  std::vector<rust::String> other_exceptions;
  for (const auto& e : other.exceptions) {
    other_exceptions.push_back(e);
  }
  CHECK(engine
            ->hidden_class_id_selectors(
                rust::Slice<const rust::String>(classes.data(), classes.size()),
                rust::Slice<const rust::String>(none.data(), none.size()),
                rust::Slice<const rust::String>(other_exceptions.data(),
                                                other_exceptions.size()))
            .empty());
}

void SerializedCache() {
  auto engine = Build("||ads.example^\n");
  rust::Vec<uint8_t> bytes = engine->serialize();
  CHECK(!bytes.empty());
  auto loaded = ramosus_shields::new_empty_engine();
  CHECK(!Check(*loaded, "https://ads.example/a.js", "ads.example", "news.test",
               "script").block);
  CHECK(loaded->deserialize(
      rust::Slice<const uint8_t>(bytes.data(), bytes.size())));
  CHECK(Check(*loaded, "https://ads.example/a.js", "ads.example", "news.test",
              "script").block);
  // Damaged cache: refused, and the engine is left empty, not half-loaded.
  std::vector<uint8_t> junk(bytes.begin(), bytes.end());
  junk.resize(junk.size() / 2);
  CHECK(!loaded->deserialize(rust::Slice<const uint8_t>(junk.data(), junk.size())));
  CHECK(!Check(*loaded, "https://ads.example/a.js", "ads.example", "news.test",
               "script").block);
}

// With RAMOSUS_SHIELDS_SNAPSHOT set to a fetched snapshot
// (mac/tools/fetch_shields_lists.py): the real lists compile, the cache round
// trips, and well-known ad, tracker and page requests come out as expected.
// Prints the timings and sizes.
void RealLists() {
  const char* dir_env = std::getenv("RAMOSUS_SHIELDS_SNAPSHOT");
  if (!dir_env) {
    std::cout << "RealLists: skipped (RAMOSUS_SHIELDS_SNAPSHOT unset)\n";
    return;
  }
  const base::FilePath dir(dir_env);
  std::string manifest_text;
  CHECK(base::ReadFileToString(dir.AppendASCII("shields.json"), &manifest_text));
  std::optional<base::Value> manifest = base::JSONReader::Read(
      manifest_text, base::JSON_PARSE_RFC);
  CHECK(manifest && manifest->is_dict());
  std::vector<FilterList> lists;
  size_t bytes = 0;
  for (const base::Value& entry : *manifest->GetDict().FindList("lists")) {
    std::string text;
    CHECK(base::ReadFileToString(
        dir.AppendASCII(*entry.GetDict().FindString("file")), &text));
    bytes += text.size();
    lists.push_back(FilterList{rust::String::lossy(text),
                               entry.GetDict().FindBool("trusted").value_or(false)});
  }
  base::TimeTicks start = base::TimeTicks::Now();
  auto engine = ramosus_shields::new_engine(
      rust::Slice<const FilterList>(lists.data(), lists.size()));
  const base::TimeDelta compile = base::TimeTicks::Now() - start;
  std::string resources;
  CHECK(base::ReadFileToString(dir.AppendASCII("resources.json"), &resources));
  CHECK(engine->use_resources_json(rust::String::lossy(resources)));

  start = base::TimeTicks::Now();
  rust::Vec<uint8_t> cache = engine->serialize();
  const base::TimeDelta serialize = base::TimeTicks::Now() - start;
  auto loaded = ramosus_shields::new_empty_engine();
  start = base::TimeTicks::Now();
  CHECK(loaded->deserialize(rust::Slice<const uint8_t>(cache.data(), cache.size())));
  const base::TimeDelta deserialize = base::TimeTicks::Now() - start;
  CHECK(loaded->use_resources_json(rust::String::lossy(resources)));

  struct Case {
    const char* url;
    const char* host;
    const char* page;
    const char* type;
    bool third_party;
    bool block;
  };
  const Case cases[] = {
      {"https://securepubads.g.doubleclick.net/tag/js/gpt.js",
       "securepubads.g.doubleclick.net", "news.example", "script", true, true},
      {"https://pagead2.googlesyndication.com/pagead/js/adsbygoogle.js",
       "pagead2.googlesyndication.com", "news.example", "script", true, true},
      {"https://www.google-analytics.com/analytics.js",
       "www.google-analytics.com", "news.example", "script", true, true},
      {"https://connect.facebook.net/en_US/fbevents.js", "connect.facebook.net",
       "news.example", "script", true, true},
      {"https://news.example/assets/app.js", "news.example", "news.example",
       "script", false, false},
      {"https://cdn.jsdelivr.net/npm/jquery@3/dist/jquery.min.js",
       "cdn.jsdelivr.net", "news.example", "script", true, false},
      {"https://fonts.googleapis.com/css2?family=Inter", "fonts.googleapis.com",
       "news.example", "stylesheet", true, false},
  };
  int redirected = 0;
  for (const Case& c : cases) {
    for (const Engine* e : {&*engine, &*loaded}) {
      auto result = Check(*e, c.url, c.host, c.page, c.type, c.third_party);
      if (result.block != c.block) {
        std::cout << "RealLists: unexpected " << (result.block ? "block" : "pass")
                  << " for " << c.url << "\n";
        CHECK(false);
      }
      redirected += !result.redirect.empty();
    }
  }
  // uBO swaps gpt.js for its stand-in on work.ink. (With a port in the
  // URL, `||host/path` rules do not match: blocked, but no stand-in.)
  auto stub = Check(*loaded, "https://securepubads.g.doubleclick.net/tag/js/gpt.js",
                    "securepubads.g.doubleclick.net", "work.ink", "script");
  CHECK(stub.block);
  CHECK(std::string(stub.redirect).starts_with("data:application/javascript"));

  // 10,000 checks, for a per-request figure.
  start = base::TimeTicks::Now();
  int blocked = 0;
  for (int i = 0; i < 1000; ++i) {
    for (const Case& c : cases) {
      blocked += Check(*loaded, c.url, c.host, c.page, c.type, c.third_party).block;
    }
  }
  const base::TimeDelta checks = base::TimeTicks::Now() - start;
  auto cosmetic = loaded->url_cosmetic_resources("https://www.youtube.com/watch?v=x");
  std::cout << "RealLists: " << lists.size() << " lists, " << bytes
            << " bytes; compile " << compile.InMilliseconds() << " ms; cache "
            << cache.size() << " bytes, serialize "
            << serialize.InMilliseconds() << " ms, load "
            << deserialize.InMilliseconds() << " ms; "
            << checks.InMicroseconds() / 7000.0 << " us per check ("
            << blocked << " blocked); " << redirected
            << " stub redirects; youtube.com: "
            << cosmetic.hide_selectors.size() << " hide selectors, "
            << cosmetic.injected_script.size() << " bytes of scriptlets\n";
  CHECK(!cosmetic.injected_script.empty());
  // RAMOSUS_SHIELDS_DUMP: where to write youtube.com's scriptlets, for a
  // syntax check outside the browser (node --check).
  if (const char* dump = std::getenv("RAMOSUS_SHIELDS_DUMP")) {
    CHECK(base::WriteFile(base::FilePath(dump),
                          std::string(cosmetic.injected_script)));
  }
}

}  // namespace

int main() {
  Domains();
  BlocksAndExceptions();
  Redirects();
  Cosmetic();
  SerializedCache();
  RealLists();
  std::cout << "ramosus_shields_engine_tests: all passed\n";
  return 0;
}

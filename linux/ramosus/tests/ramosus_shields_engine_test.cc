// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The Shields engine (adblock-rust through linux/shields/ffi) on synthetic
// lists: blocking, exceptions, $important, redirects, cosmetic rules, the
// public suffix lookups, and the serialized cache.

#include <iostream>
#include <string>
#include <vector>

#include "base/check.h"
#include "base/check_op.h"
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

}  // namespace

int main() {
  Domains();
  BlocksAndExceptions();
  Redirects();
  Cosmetic();
  SerializedCache();
  std::cout << "ramosus_shields_engine_tests: all passed\n";
  return 0;
}

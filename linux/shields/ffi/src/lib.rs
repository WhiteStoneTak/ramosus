// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

//! The bridge between Ramosus (C++) and adblock-rust, the blocking engine
//! Brave ships (MPL-2.0, vendor/adblock-*). Nothing here panics on bad input:
//! a list that does not parse adds no rules, a cached engine that does not
//! load leaves the engine empty, and every result is a plain struct (cxx
//! would turn a Rust `Result` into a C++ exception, which Chromium forbids).

use std::collections::HashSet;
use std::sync::Once;

use adblock::lists::{FilterSet, ParseOptions};
use adblock::request::Request;
use adblock::resources::{PermissionMask, Resource};
use adblock::url_parser::ResolvesDomain;

#[cxx::bridge(namespace = "ramosus_shields")]
mod ffi {
    /// One filter list to compile.
    struct FilterList {
        text: String,
        /// Lists that may use uBlock Origin's trusted scriptlets (uBO's own).
        trusted: bool,
    }

    /// What to do with one network request.
    struct MatchResult {
        /// A blocking rule matched and no exception overrode it.
        block: bool,
        /// An `$important` rule matched: no exception applies.
        important: bool,
        /// An exception rule matched.
        exception: bool,
        /// A `$redirect` resource to answer with instead of the network
        /// (a `data:` URL), or empty.
        redirect: String,
        /// The URL with `$removeparam` parameters removed, or empty.
        rewritten_url: String,
    }

    /// What a page needs at document start.
    struct CosmeticResources {
        hide_selectors: Vec<String>,
        procedural_actions: Vec<String>,
        exceptions: Vec<String>,
        injected_script: String,
        generichide: bool,
    }

    extern "Rust" {
        type Engine;

        /// An engine with no rules (matches nothing).
        fn new_empty_engine() -> Box<Engine>;
        /// Compiles `lists` into one engine. Lines that do not parse are
        /// skipped.
        fn new_engine(lists: &[FilterList]) -> Box<Engine>;

        /// Replaces the rules with a serialized engine; false (and no rules)
        /// if `data` is not one this version wrote.
        fn deserialize(self: &mut Engine, data: &[u8]) -> bool;
        fn serialize(self: &Engine) -> Vec<u8>;
        /// Loads redirect resources and scriptlets (adblock-rust's
        /// `Vec<Resource>` JSON); false if it does not parse.
        fn use_resources_json(self: &mut Engine, json: &str) -> bool;

        /// `url` and `hostname` of the request, `source_hostname` of the
        /// page that made it, `request_type` in adblock-rust's names
        /// ("script", "image", "sub_frame", ...).
        fn check(
            self: &Engine,
            url: &str,
            hostname: &str,
            source_hostname: &str,
            request_type: &str,
            third_party: bool,
            method: &str,
        ) -> MatchResult;

        fn url_cosmetic_resources(self: &Engine, url: &str) -> CosmeticResources;
        fn hidden_class_id_selectors(
            self: &Engine,
            classes: &[String],
            ids: &[String],
            exceptions: &[String],
        ) -> Vec<String>;
    }

    unsafe extern "C++" {
        include!("third_party/rust/ramosus_shields/ffi/domain_resolver.h");

        /// Start of the registrable domain (eTLD+1) in `host`, from
        /// Chromium's public suffix list; 0 if there is none.
        fn HostDomainStart(host: &str) -> usize;
        /// `domain` is a public suffix itself (`com`, `co.uk`).
        fn IsPublicSuffix(domain: &str) -> bool;
    }
}

use ffi::{CosmeticResources, FilterList, MatchResult};

/// uBlock Origin's own lists may use its trusted scriptlets.
const UBO_TRUSTED: PermissionMask = PermissionMask::from_bits(0b0000_0001);

/// The engine uses Chromium's public suffix list, not a second copy.
struct ChromiumDomains;

impl ResolvesDomain for ChromiumDomains {
    fn get_host_domain(&self, host: &str) -> (usize, usize) {
        let start = ffi::HostDomainStart(host);
        if start <= host.len() && host.is_char_boundary(start) {
            (start, host.len())
        } else {
            (0, host.len())
        }
    }

    fn is_public_suffix(&self, domain: &str) -> bool {
        ffi::IsPublicSuffix(domain)
    }
}

fn install_domain_resolver() {
    static ONCE: Once = Once::new();
    ONCE.call_once(|| {
        // Only fails if already set, which `Once` rules out.
        let _ = adblock::url_parser::set_domain_resolver(Box::new(ChromiumDomains));
    });
}

pub struct Engine {
    engine: adblock::Engine,
}

fn new_empty_engine() -> Box<Engine> {
    install_domain_resolver();
    Box::new(Engine { engine: adblock::Engine::new_with_filter_set(FilterSet::new(false)) })
}

fn new_engine(lists: &[FilterList]) -> Box<Engine> {
    install_domain_resolver();
    let mut set = FilterSet::new(false);
    for list in lists {
        let options = ParseOptions {
            permissions: if list.trusted { UBO_TRUSTED } else { PermissionMask::default() },
            ..ParseOptions::default()
        };
        set.add_filter_list(list.text.clone(), options);
    }
    Box::new(Engine { engine: adblock::Engine::new_with_filter_set(set) })
}

impl Engine {
    fn deserialize(&mut self, data: &[u8]) -> bool {
        install_domain_resolver();
        if self.engine.deserialize(data).is_ok() {
            return true;
        }
        self.engine = adblock::Engine::new_with_filter_set(FilterSet::new(false));
        false
    }

    fn serialize(&self) -> Vec<u8> {
        self.engine.serialize()
    }

    fn use_resources_json(&mut self, json: &str) -> bool {
        match serde_json::from_str::<Vec<Resource>>(json) {
            Ok(resources) => {
                self.engine.use_resources(resources);
                true
            }
            Err(_) => false,
        }
    }

    fn check(
        &self,
        url: &str,
        hostname: &str,
        source_hostname: &str,
        request_type: &str,
        third_party: bool,
        method: &str,
    ) -> MatchResult {
        let request =
            Request::preparsed(url, hostname, source_hostname, request_type, third_party, method);
        let result = self.engine.check_network_request(&request);
        MatchResult {
            block: result.should_block(),
            important: result.important,
            exception: result.exception.is_some(),
            redirect: result.redirect.unwrap_or_default(),
            rewritten_url: result.rewritten_url.unwrap_or_default(),
        }
    }

    fn url_cosmetic_resources(&self, url: &str) -> CosmeticResources {
        let r = self.engine.url_cosmetic_resources(url);
        CosmeticResources {
            hide_selectors: sorted(r.hide_selectors),
            procedural_actions: sorted(r.procedural_actions),
            exceptions: sorted(r.exceptions),
            injected_script: r.injected_script,
            generichide: r.generichide,
        }
    }

    fn hidden_class_id_selectors(
        &self,
        classes: &[String],
        ids: &[String],
        exceptions: &[String],
    ) -> Vec<String> {
        let exceptions: HashSet<String> = exceptions.iter().cloned().collect();
        self.engine.hidden_class_id_selectors(classes, ids, &exceptions)
    }
}

/// Sets in a stable order, so the same page always gets the same rules.
fn sorted(set: HashSet<String>) -> Vec<String> {
    let mut v: Vec<String> = set.into_iter().collect();
    v.sort();
    v
}

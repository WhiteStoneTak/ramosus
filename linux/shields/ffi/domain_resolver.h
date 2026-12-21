// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef THIRD_PARTY_RUST_RAMOSUS_SHIELDS_FFI_DOMAIN_RESOLVER_H_
#define THIRD_PARTY_RUST_RAMOSUS_SHIELDS_FFI_DOMAIN_RESOLVER_H_

#include <stddef.h>

#include "third_party/rust/cxx/v1/cxx.h"

namespace ramosus_shields {

// The blocking engine's view of domains comes from Chromium's public suffix
// list (net/base/registry_controlled_domains), so it agrees with the
// browser's own idea of "same site".

// Start of the registrable domain (eTLD+1) in `host`: 4 for "www.example.com",
// 2 for "a.b.co.uk"; 0 when there is none (an IP address, "localhost").
size_t HostDomainStart(rust::Str host);

// `domain` is only a public suffix ("com", "co.uk"), too broad to name a site.
bool IsPublicSuffix(rust::Str domain);

}  // namespace ramosus_shields

#endif  // THIRD_PARTY_RUST_RAMOSUS_SHIELDS_FFI_DOMAIN_RESOLVER_H_

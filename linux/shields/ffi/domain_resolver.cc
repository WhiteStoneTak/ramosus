// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "third_party/rust/ramosus_shields/ffi/domain_resolver.h"

#include <string>
#include <string_view>

#include "base/strings/string_util.h"
#include "net/base/url_util.h"
#include "url/url_canon.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"

namespace ramosus_shields {

namespace rcd = net::registry_controlled_domains;

size_t HostDomainStart(rust::Str host) {
  const std::string_view h(host.data(), host.size());
  if (h.empty()) {
    return 0;
  }
  const std::string domain =
      rcd::GetDomainAndRegistry(h, rcd::INCLUDE_PRIVATE_REGISTRIES);
  // GetDomainAndRegistry canonicalizes; only trust it when it is the tail of
  // the host as given.
  if (domain.empty() || domain.size() > h.size() ||
      !base::EqualsCaseInsensitiveASCII(h.substr(h.size() - domain.size()),
                                        domain)) {
    return 0;
  }
  const size_t start = h.size() - domain.size();
  if (start > 0 && h[start - 1] != '.') {
    return 0;
  }
  return start;
}

bool IsPublicSuffix(rust::Str domain) {
  const std::string_view d(domain.data(), domain.size());
  if (d.find('.') == std::string_view::npos) {
    return true;
  }
  // HostIsRegistryIdentifier CHECKs for a canonical, non-IP host; filter
  // lists hold rule text such as `example.*`, so anything else is not one.
  url::CanonHostInfo info;
  const std::string canon = net::CanonicalizeHost(d, &info);
  if (canon.empty() || canon != base::ToLowerASCII(d) ||
      info.family != url::CanonHostInfo::NEUTRAL) {
    return false;
  }
  return rcd::HostIsRegistryIdentifier(canon, rcd::INCLUDE_PRIVATE_REGISTRIES);
}

}  // namespace ramosus_shields

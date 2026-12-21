// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Shields: ad and tracker blocking built into the browser, on Brave's engine
// (adblock-rust, linux/shields). docs/ramosus/SHIELDS_PLAN.md has the design.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHIELDS_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHIELDS_H_

#include <cstddef>
#include <string>
#include <vector>

#include "content/public/browser/content_browser_client.h"

class GURL;
class PrefRegistrySimple;

namespace content {
class BrowserContext;
class RenderFrameHost;
class WebContents;
}  // namespace content

namespace net {
class IsolationInfo;
}

namespace network {
class URLLoaderFactoryBuilder;
}

namespace url {
class Origin;
}

namespace mori {

// Profile prefs.
inline constexpr char kShieldsEnabled[] = "mori.shields.enabled";
// Sites (registrable domains) with Shields off.
inline constexpr char kShieldsOffSites[] = "mori.shields.off_sites";

void RegisterShieldsPrefs(PrefRegistrySimple* registry);

// Called from ChromeContentBrowserClient::WillCreateURLLoaderFactory: puts
// Shields in front of a document's (or worker's) subresource requests.
void MaybeProxyForShields(
    content::BrowserContext* context,
    content::RenderFrameHost* frame,
    int render_process_id,
    content::ContentBrowserClient::URLLoaderFactoryType type,
    const url::Origin& request_initiator,
    const net::IsolationInfo& isolation_info,
    network::URLLoaderFactoryBuilder& factory_builder);

// Per tab: counts what was blocked; sends pages their cosmetic rules.
void AttachShields(content::WebContents* contents);

// Shields for `url`'s site in `context` (on unless turned off for it, or
// off everywhere).
bool ShieldsOnForSite(content::BrowserContext* context, const GURL& url);
void SetShieldsForSite(content::BrowserContext* context,
                       const GURL& url,
                       bool on);

// What the tab's current page had blocked.
size_t ShieldsBlockedCount(content::WebContents* contents);
std::vector<std::string> ShieldsBlockedUrls(content::WebContents* contents);

// For menus: whether Shields works on the tab's site, the label of the item
// that flips that ("Turn Off Shields for example.com (12 blocked)"; empty
// when there is nothing to flip: Shields off everywhere, or not a web page),
// and the flip itself, which reloads the tab.
bool ShieldsOnForTab(content::WebContents* contents);
std::u16string ShieldsToggleLabel(content::WebContents* contents);
void ToggleShieldsForTab(content::WebContents* contents);

// Settings: the sites Shields is off for, and putting one back.
std::vector<std::string> ShieldsOffSites(content::BrowserContext* context);
void TurnShieldsBackOn(content::BrowserContext* context, const std::string& site);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHIELDS_H_

// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Native messaging hosts other apps install for Chrome but not for Ramosus.
//
// iCloud Passwords (owner report, 2026-12-15: "couldn't connect to a helper
// application"): Apple's extension talks to the host "com.apple.passwordmanager"
// (a helper inside macOS). macOS installs its manifest for the browsers it
// knows; Chromium looks for user-level hosts in
// <user-data-dir>/NativeMessagingHosts (chrome_paths.cc), so Ramosus never
// finds it. This writes the same manifest there, once per launch, when the
// helper exists and no manifest is there yet (never overwrites).
//
// This alone does not make iCloud Passwords work: since macOS 15.5 the helper
// only answers browsers on Apple's list
// (github.com/apple/password-manager-resources,
// quirks/web-browser-extension-distribution-information.json), checked by
// bundle id, code signing id and team id. Ramosus has to be added there by
// Apple (a pull request, then a macOS update). See PROFILES_SPEC / KNOWN
// issues. The manifest's contents are from public reports (ungoogled-chromium
// issue 144, Vivaldi forum), not from Apple's documentation.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_NATIVE_HOSTS_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_NATIVE_HOSTS_H_

namespace mori {

void EnsureNativeMessagingHosts();

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_NATIVE_HOSTS_H_

// Mori's settings: a sheet over the page
// with a rail of categories, in place of Chromium's settings page. Every
// control reads and writes Chromium's own preferences (or Mori's, for
// Mori-only features); "All Settings" opens Chromium's full page for
// what Mori doesn't show.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SETTINGS_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SETTINGS_H_

class BrowserWindowInterface;

namespace mori {

// Ctrl+, and the menus' Settings. False when `browser` isn't a Mori window
// (Chromium's page opens instead).
bool ShowSettings(BrowserWindowInterface* browser);

// The settings on their Appearance category, where the theme is.
void ShowThemeSettings(BrowserWindowInterface* browser);

// The settings on their Extensions category ("Manage extensions", patch
// 0018). False when `browser` isn't a Mori window (Chromium's page opens).
bool ShowExtensionsSettings(BrowserWindowInterface* browser);

// A test aid: with --ramosus-open-settings=extensions, the first window
// opens Settings on that category once it is shown (tests can't rely on the
// app menu, which needs an active window). Nothing without the switch.
void MaybeOpenSettingsFromCommandLine(BrowserWindowInterface* browser);

// Closes Settings in `browser`'s window, if open (the command bar opening:
// one layer at a time).
void CloseSettings(BrowserWindowInterface* browser);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SETTINGS_H_

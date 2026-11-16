// First-run welcome: a short animated introduction, then "Bring your stuff
// with you" (Arc, Zen, Firefox, or Chrome/Safari and others), as Arc's and
// Dia's first launches do. Everything stays on this Mac: choosing a source
// only starts the same import the command bar offers, with its preview.

#ifndef CHROME_BROWSER_UI_VIEWS_MORI_MORI_ONBOARDING_H_
#define CHROME_BROWSER_UI_VIEWS_MORI_MORI_ONBOARDING_H_

class BrowserWindowInterface;

namespace mori {

// Shows the welcome once, in the first window of the first run of a profile
// (or when --ramosus-show-onboarding is given). Does nothing otherwise.
void MaybeShowOnboarding(BrowserWindowInterface* browser);

// Shows it now, from the command bar, starting at "Bring your stuff with you".
void ShowOnboarding(BrowserWindowInterface* browser);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_MORI_MORI_ONBOARDING_H_

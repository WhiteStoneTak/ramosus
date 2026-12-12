// First-run welcome: a native, resizable application window ("the stage")
// that owns the first presentation of a new profile's first browser window.
// While it is up the browser window stays hidden; finishing, skipping
// (Escape) or closing the stage shows the browser again. Three scenes:
// Arrival, Discover (Spaces, the sidebar and Peek, with a labelled preview,
// and the real theme choice) and Bring (importing from installed Arc, Chrome,
// Safari, Zen or Firefox, each independently). Everything stays on this
// computer. The outcome is
// written to "Ramosus Welcome.json" in the profile directory.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_ONBOARDING_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_ONBOARDING_H_

class BrowserWindowInterface;

namespace mori {

// Called by BrowserView::Show() and ShowInactive() before the browser widget
// is shown. Returns true while the welcome owns `browser`'s presentation; the
// caller must then not show the browser widget. The first eligible call (the
// first normal window of a regular profile on the first run, or any run with
// --ramosus-show-onboarding) opens the stage synchronously and returns true.
// Returns false otherwise, including from the moment the welcome finishes,
// before it shows the browser again.
bool MaybeShowOnboarding(BrowserWindowInterface* browser);

// Replays the welcome from the command bar: the browser window hides while it
// is shown and comes back when it finishes. Focuses the stage if it is
// already showing.
void ShowOnboarding(BrowserWindowInterface* browser);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_ONBOARDING_H_

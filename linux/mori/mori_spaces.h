// Spaces (Arc's workspaces): named sets of tabs and folders, one shown at a
// time. The tabs of the active Space are live in the window; the others keep a
// snapshot that is restored, unloaded, when the Space is shown. Favorites
// (pinned tabs) belong to every Space. Kept in "Ramosus Spaces.json".
//
// The window that switches saves its tabs as the Space it leaves, so with two
// windows on one profile the last switch wins; see
// docs/ramosus/FEATURE_GAP_AUDIT.md.

#ifndef CHROME_BROWSER_UI_VIEWS_MORI_MORI_SPACES_H_
#define CHROME_BROWSER_UI_VIEWS_MORI_MORI_SPACES_H_

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "chrome/browser/ui/views/mori/mori_spaces_core.h"

class BrowserWindowInterface;
class Profile;

namespace views {
class View;
}

namespace mori {

struct SpaceInfo {
  std::string id;
  std::u16string name;
  std::string icon;
  bool active = false;
};

// The Spaces in order; empty until the profile's file has been read.
std::vector<SpaceInfo> ListSpaces(Profile* profile);
bool SpacesReady(Profile* profile);

// Runs when a Space is made, renamed, removed or switched to.
base::CallbackListSubscription AddSpacesChangedCallback(
    Profile* profile,
    base::RepeatingClosure callback);

// Makes a Space and shows it. An empty name becomes "Space N".
void NewSpace(BrowserWindowInterface* browser, const std::u16string& name);
void SwitchSpace(BrowserWindowInterface* browser, const std::string& id);
// The next (1) or previous (-1) Space, wrapping around.
void SwitchSpaceBy(BrowserWindowInterface* browser, int delta);

// Ask for a name in a dialog, then make or rename. Cancel changes nothing.
void PromptNewSpace(BrowserWindowInterface* browser);
void PromptRenameSpace(BrowserWindowInterface* browser, const std::string& id);
// Asks first; deleting closes the Space's tabs but can be undone while the
// browser runs (UndoDeleteSpace). The last Space cannot be deleted.
void PromptDeleteSpace(BrowserWindowInterface* browser, const std::string& id);
bool CanUndoDeleteSpace(Profile* profile);
void UndoDeleteSpace(BrowserWindowInterface* browser);

// Adds `tabs` to the Space called `name` (made if there is none), without
// touching what it holds: tabs whose address the Space already has are skipped,
// so importing twice adds nothing the second time. Returns how many were added,
// or -1 while the Spaces are still loading. The window keeps showing its Space.
int AddTabsToNamedSpace(BrowserWindowInterface* browser,
                        const std::string& name,
                        std::vector<spaces::SavedTab> tabs);

// A modal question with a confirming button; Cancel (or Escape) runs nothing.
void ShowConfirmDialog(BrowserWindowInterface* browser,
                       const std::u16string& title,
                       const std::u16string& message,
                       const std::u16string& accept_label,
                       base::OnceClosure accepted);

// A modal multi-choice followed by confirmation. Every row starts selected;
// Continue is disabled when none are selected. Cancel runs nothing. The
// callback receives selected indices in their original order.
void ShowMultiSelectionDialog(
    BrowserWindowInterface* browser,
    const std::u16string& title,
    const std::u16string& message,
    const std::vector<std::u16string>& choices,
    const std::u16string& accept_label,
    base::OnceCallback<void(std::vector<size_t>)> accepted);

// A modal result with one dismiss button and no confirming side effect.
void ShowMessageDialog(BrowserWindowInterface* browser,
                       const std::u16string& title,
                       const std::u16string& message,
                       const std::u16string& dismiss_label);

// The row of Space buttons at the bottom of the sidebar.
std::unique_ptr<views::View> CreateSpaceSwitcher(
    BrowserWindowInterface* browser);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_MORI_MORI_SPACES_H_

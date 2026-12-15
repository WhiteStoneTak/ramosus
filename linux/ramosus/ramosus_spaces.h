// Spaces (Arc's workspaces): named sets of tabs and folders, one shown at a
// time. The tabs of the active Space are live in the window; the others keep a
// snapshot that is restored, unloaded, when the Space is shown. Favorites
// (pinned tabs) belong to every Space. Kept in "Ramosus Spaces.json".
//
// The window that switches saves its tabs as the Space it leaves, so with two
// windows on one profile the last switch wins; see
// docs/ramosus/FEATURE_GAP_AUDIT.md.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SPACES_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SPACES_H_

#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/values.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces_core.h"
#include "third_party/skia/include/core/SkColor.h"

class BrowserWindowInterface;
class Profile;

namespace views {
class View;
}

namespace mori {

struct SpaceInfo {
  std::string id;
  std::u16string name;
  // Always a Lucide name or an emoji: a Space without an icon shows a
  // default one.
  std::string icon;
  bool active = false;
  // Index into kThemeGradients, or -1 for the window's theme.
  int light = -1;
  // Tabs the Space keeps (its last saved snapshot).
  size_t tab_count = 0;
  // Developer Mode (PROFILES_SPEC 4; used only with RamosusStudio on).
  bool developer = false;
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
// The Spaces' name dialog, for other names (Activities).
void PromptForName(BrowserWindowInterface* browser,
                   std::u16string title,
                   std::u16string accept_label,
                   std::u16string initial,
                   base::OnceCallback<void(std::u16string)> accepted);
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
// After an import: the Spaces named in `names` first, in that order (the
// source browser's), the rest after them as they were.
void OrderSpacesFirst(BrowserWindowInterface* browser,
                      const std::vector<std::string>& names);

// The ids of `browser`'s profile's Spaces (empty while they load).
std::vector<std::string> SpaceIds(BrowserWindowInterface* browser);

// After an import into a profile that had only its starter Space(s): those
// of `candidates` the import did not add to (not named in `keep`) are removed
// when they hold nothing but browser pages, so the profile shows only what
// came over. Never removes the last Space; no undo, no toast.
void RemoveStarterSpaces(BrowserWindowInterface* browser,
                         const std::vector<std::string>& candidates,
                         const std::vector<std::string>& keep);

// Delete Space for a Space of any loaded profile, asked in `host`'s window
// (the Space list and the merged bar manage every profile's Spaces). For
// `host`'s own profile this is PromptDeleteSpace.
void PromptDeleteSpaceIn(BrowserWindowInterface* host,
                         Profile* profile,
                         const std::string& id);

// One window (PROFILES_SPEC, 2026-12-15): copies the Spaces of this Mac's
// other Ramosus profiles into `browser`'s profile, after its own, so that all
// of them switch inside one window. The other profiles are not changed (no
// Space, tab or profile is removed; their sign-ins stay theirs). A Space shown
// in an open window of that profile takes that window's tabs. A Space copied
// before is not copied again. Ends with a toast saying how many came over.
void CopySpacesFromOtherProfiles(BrowserWindowInterface* browser);
// Whether this Mac has another profile CopySpacesFromOtherProfiles could
// read (listed in the profile picker, not locked, not ephemeral).
bool HasOtherProfiles(BrowserWindowInterface* browser);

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

// Edits a Space in place (each saves at once and tells the observers).
// Drag in the Spaces bar: `id` moves just before `before_id` (to the end
// when empty).
void MoveSpace(BrowserWindowInterface* browser,
               const std::string& id,
               const std::string& before_id);

void RenameSpace(BrowserWindowInterface* browser,
                 const std::string& id,
                 const std::u16string& name);
void SetSpaceIcon(BrowserWindowInterface* browser,
                  const std::string& id,
                  const std::string& icon);
void SetSpaceLight(BrowserWindowInterface* browser,
                   const std::string& id,
                   int light);
// The same edits for a Space of any loaded profile (the Space list and the
// merged bar manage every profile's Spaces).
void RenameSpace(Profile* profile,
                 const std::string& id,
                 const std::u16string& name);
void SetSpaceIcon(Profile* profile,
                  const std::string& id,
                  const std::string& icon);
void SetSpaceLight(Profile* profile, const std::string& id, int light);
void SetSpaceDeveloper(Profile* profile, const std::string& id, bool developer);
// Developer Mode (PROFILES_SPEC 4): with RamosusStudio on, Studio runs on
// every http(s) tab of a window that shows the Space. Saved whatever the
// flag; nothing reads it with RamosusStudio off.
void SetSpaceDeveloper(BrowserWindowInterface* browser,
                       const std::string& id,
                       bool developer);
// Whether the Space `browser` shows is in Developer Mode (false until the
// Spaces are loaded).
bool ShownSpaceIsDeveloper(BrowserWindowInterface* browser);

// The shown Space's light as a theme gradient, if it has its own.
std::optional<std::pair<SkColor, SkColor>> ShownSpaceLight(Profile* profile);
// The id of the Space the profile's windows show; empty until loaded.
std::string ShownSpaceId(Profile* profile);

// One Space per window (NEXT_GEN_SPEC 3.6, D-17; RamosusWorkspaceSpaces):
// the Space this window shows. Without the feature, the profile's.
std::string ShownSpaceIdFor(BrowserWindowInterface* browser);
// ListSpaces with `active` meaning "shown in this window".
std::vector<SpaceInfo> ListSpaces(BrowserWindowInterface* browser);
std::optional<std::pair<SkColor, SkColor>> ShownSpaceLight(
    BrowserWindowInterface* browser);
// A window without a Space yet gets one (3.6): the one session restore
// remembered, or see spaces::ChooseWindowSpace.
void EnsureWindowSpace(BrowserWindowInterface* browser,
                       const std::string& remembered);
// The window is closing: its tabs become its Space's saved tabs.
void SaveWindowSpaceOnClose(BrowserWindowInterface* browser);
// "Move Here": the Space `id` shown in another window moves into `target`
// with its live tabs (no reload); the other window shows a free Space.
void MoveSpaceHere(BrowserWindowInterface* target, const std::string& id);

// Workspace Sync (NEXT_GEN_SPEC 10.1): Space records from another device.
// `adopt` (local id → remote id) first: a first sync's "Home" becomes the
// same Space everywhere. Then names, icons and lights; new Spaces; order
// from the "prev" links. A Space shown in a window here (or the last one)
// is not deleted.
void ApplyRemoteSpaces(
    Profile* profile,
    const std::map<std::string, std::optional<base::Value>>& changes,
    const std::map<std::string, std::string>& adopt);

// Makes a Space with this name, icon and light in `browser`'s profile and
// shows it there; returns its id. With `use_lone_space` (a profile made for
// it), the profile's one untouched Space becomes it instead of a second one.
// A name not yet used ("Space 3"), for the Create Space sheet.
std::u16string SuggestedSpaceName(Profile* profile);

// `developer`: the new Space starts in Developer Mode (the sheet offers it
// only with RamosusStudio on).
std::optional<std::string> CreateSpaceWith(BrowserWindowInterface* browser,
                                           const std::u16string& name,
                                           const std::string& icon,
                                           int light,
                                           bool use_lone_space,
                                           bool developer = false);

// The sheet that creates a Space: name, icon, light, and whose accounts it
// uses (this profile's, another's, or a new profile's). See
// docs/ramosus/PROFILES_SPEC.md.
void ShowCreateSpace(BrowserWindowInterface* browser);

// The glass popover that edits a Space: its name, its Lucide icon and its
// light. Changes apply as they are made; Esc or a click away closes it.
void ShowEditSpace(BrowserWindowInterface* browser,
                   const std::string& id,
                   views::View* anchor,
                   Profile* profile = nullptr);

// The row of Space buttons at the bottom of the sidebar.
std::unique_ptr<views::View> CreateSpaceSwitcher(
    BrowserWindowInterface* browser);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SPACES_H_

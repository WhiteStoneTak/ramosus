// Little Mori (Arc's Little Arc, Mori's Little Mori): links handed over
// by other apps open in a small window of their own, with a slim header of
// navigation, a centred domain, and an "Open in Mori" window picker. Opening
// the page in Mori moves it to the top of the last window's tabs.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_LITTLE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_LITTLE_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback_forward.h"

class BrowserView;
class BrowserWindowInterface;
class GURL;
class Profile;
class ToolbarView;

namespace gfx {
class Point;
}

namespace mori {

// Whether `url`, handed over by another app to `browser`'s profile, opens
// in Little Mori (the setting is on). With kRamosusIdentities on, also true
// when a link rule routes `url` (PROFILES_SPEC 3.3): OpenLittle then follows
// the rule. The startup hook (patch 0016) calls these two.
bool ShouldOpenInLittle(BrowserWindowInterface* browser, const GURL& url);

// A new Little Mori window for `url`, or, with kRamosusIdentities on and a
// link rule for `url`, wherever the rule sends it (ramosus_identity_links.h).
void OpenLittle(Profile* profile, const GURL& url);

// A new Little Mori window for `url` in `profile`, never routed.
void OpenLittleWindow(Profile* profile, const GURL& url);

// The setting (Mori's "Open links from other apps in"): Little Mori, or
// a tab of the last window.
bool LinksOpenInLittle(Profile* profile);
void SetLinksOpenInLittle(Profile* profile, bool little);

// Kept in the same file: hours a tab may sit unseen before Mori archives
// (closes) it, Arc's auto-archive; 0 turns it off.
int ArchiveAfterHours(Profile* profile);
void SetArchiveAfterHours(Profile* profile, int hours);

// Settings -> Tabs -> "Sort Today by" (NEXT_GEN_SPEC 5.2): recently used
// (Move-to-Front, the default) or newest first.
bool SortTodayByRecentUse(Profile* profile);
void SetSortTodayByRecentUse(Profile* profile, bool by_use);

// Settings -> Sync -> "Sync Activities, Later and Scenes" and "Include
// Evidence" (NEXT_GEN_SPEC 10.1). Both off by default.
bool SyncsWorkspace(Profile* profile);
void SetSyncsWorkspace(Profile* profile, bool on);
bool SyncsEvidence(Profile* profile);
void SetSyncsEvidence(Profile* profile, bool on);

// Settings -> Privacy -> "Learn from how I use Ramosus (on this Mac only)"
// (NEXT_GEN_SPEC D-06, 14.4): On by default. The excluded sites are a
// comma-separated list of hosts.
bool LearnsFromUse(Profile* profile);
void SetLearnsFromUse(Profile* profile, bool learns);
std::string LearningExcludedSites(Profile* profile);
void SetLearningExcludedSites(Profile* profile, std::string sites);

// Settings -> Tabs -> "Automatic organizing" (NEXT_GEN_SPEC 6.8): a rule's
// mode name ("off", "suggest", "auto"), nullopt while at its default.
std::optional<std::string> GetAutoRuleSetting(Profile* profile,
                                              std::string_view key);
void SetAutoRuleSetting(Profile* profile,
                        std::string_view key,
                        std::string mode);

// Ramosus Studio's Save to Project Folder (STUDIO_SPEC 5.3): the folder the
// user chose for a site (a serialized origin), "" when none. An empty `path`
// forgets it. Kept in this file, never synced.
std::string StudioProjectFolder(Profile* profile, std::string_view origin);
void SetStudioProjectFolder(Profile* profile,
                            std::string origin,
                            std::string path);

// Identities (PROFILES_SPEC P2a, behind kRamosusIdentities): the order of
// the merged Spaces bar as "profile_key/space_id" keys, empty until the user
// drags a chip there or while the file is being read. Kept in this profile's
// file, never synced; a write before the file is read is ignored.
std::vector<std::string> IdentityBarOrder(Profile* profile);
void SetIdentityBarOrder(Profile* profile, std::vector<std::string> keys);

// Arc import: which Ramosus profile (folder base name) an Arc profile went
// into last time, kept in `profile` (the one the import ran from).
std::optional<std::string> ArcImportTarget(Profile* profile,
                                           const std::string& arc_id);
void SetArcImportTarget(Profile* profile,
                        const std::string& arc_id,
                        const std::string& profile_dir);

// Copy Spaces from Other Profiles: whether the Space `space_id` of the
// profile folder `profile_dir` was copied into `profile` before (kept in
// `profile`'s file, local only), and recording that it was.
bool WasSpaceCopied(Profile* profile,
                    const std::string& profile_dir,
                    const std::string& space_id);
void MarkSpaceCopied(Profile* profile,
                     const std::string& profile_dir,
                     const std::string& space_id);

// Runs `closure` once these settings of `profile` are read.
void WhenMoriSettingsLoaded(Profile* profile, base::OnceClosure closure);
// Runs `changed` whenever one of them changes (for Mori Sync).
base::CallbackListSubscription AddMoriSettingsCallback(
    Profile* profile,
    base::RepeatingClosure changed);

// Whether the tabs Mori kept in spaces (tab groups) came out of them.
bool SpacesUngrouped(Profile* profile);
void SetSpacesUngrouped(Profile* profile);

// Once per profile: Ramosus's search engines were added and Google made the
// default (ramosus_search_engines.h). Later choices are the user's.
bool SearchEnginesSetUp(Profile* profile);
void SetSearchEnginesSetUp(Profile* profile);

// True only for Mori's disposable link windows, including during construction.
bool IsLittleWindow(BrowserWindowInterface* browser);

// Empty header space drags the window; buttons remain clickable.
bool IsLittleHeaderCaption(BrowserView* browser_view, const gfx::Point& point);

// Move the live tab into the last active regular window. False for other
// windows.
bool OpenLittleInMori(BrowserWindowInterface* browser);

inline constexpr int kLittleHeaderHeight = 44;

// Called as a popup window's toolbar is built: in a Little Mori window, adds
// its header buttons.
void MaybeAddLittleHeader(ToolbarView* toolbar, BrowserView* browser_view);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_LITTLE_H_

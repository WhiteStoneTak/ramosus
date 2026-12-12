// Mori's own browser commands (menu items and shortcuts that are not
// Chromium commands), and the shortcuts Mori adds to Chromium's.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_COMMAND_IDS_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_COMMAND_IDS_H_

#include <vector>

class BrowserWindowInterface;
struct AcceleratorMapping;

namespace mori {

// A block of IDs Chromium leaves unused: below its unbounded menu range at
// 0xE000, which the app menu reserves for bookmarks and recent tabs.
enum CommandId {
  kCommandFirst = 56900,
  kCommandSleepBackgroundTabs = kCommandFirst,
  kCommandEditTheme,
  kCommandTogglePin,
  // Mori's Clear: closes the tabs that aren't favorites.
  kCommandArchiveUnpinnedTabs,
  // Ctrl+Tab and Ctrl+Shift+Tab: recent tabs (ramosus_tab_switcher.h).
  kCommandSwitchRecentTab,
  kCommandSwitchRecentTabBack,
  // Ctrl+/: the shortcut cheatsheet.
  kCommandShowShortcuts,
  // Ctrl+Shift+O: the link on the clipboard in Peek.
  kCommandPeekClipboard,
  // Ctrl+Shift+B: the boost editor for the site on screen.
  kCommandBoostSite,
  // Retired: Ramosus has no assistant. Still named by patch 0025's macOS key
  // table, where Shift+Cmd+K now does nothing.
  kCommandToggleAssistant,
  kCommandNewFolder,
  kCommandPictureInPicture,
  // Ctrl+Alt+Right and Ctrl+Alt+Left: the next and previous Space.
  kCommandNextSpace,
  kCommandPreviousSpace,
  // Ctrl+Shift+Q: quits when pressed twice. The menus use IDC_EXIT directly.
  kCommandQuit,
  // The next-gen workspace (docs/ramosus/NEXT_GEN_SPEC.md 14). Shift+Cmd+S
  // saves the selected tabs for later (after-linux patch 0009).
  kCommandSaveForLater,
  kCommandNewActivity,
  kCommandNewActivityWithTabs,
  kCommandPauseActivity,
  kCommandOpenLater,
  // Gecko Docking (NEXT_GEN_SPEC 7.4): Ctrl+Cmd+Left/Right/Down dock Peek,
  // or move the focused split pane; Ctrl+Cmd+Up floats it into Peek
  // (after-linux patch 0010).
  kCommandDockLeft,
  kCommandDockRight,
  kCommandDockBottom,
  kCommandFloatPane,
  kCommandLast = kCommandFloatPane,
};

bool IsMoriCommand(int command_id);
void ExecuteMoriCommand(BrowserWindowInterface* browser, int command_id);

// Handles Close Tab for favorites and folder tabs. Their sidebar entries and
// folder membership survive; closing an active entry switches away and unloads.
bool HandlePersistentTabClose(BrowserWindowInterface* browser);

// Mori's shortcuts on top of Chromium's (Ctrl+S hides the sidebar,
// Ctrl+Shift+C copies the URL, ...). Replaces
// Chromium's binding where a key has one.
void ApplyMoriAccelerators(std::vector<AcceleratorMapping>* accelerators);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_COMMAND_IDS_H_

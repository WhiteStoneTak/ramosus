#include "chrome/browser/ui/views/ramosus/ramosus_commands.h"

#include <algorithm>
#include <iterator>

#include "base/functional/bind.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_command_ids.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_import.h"
#include "chrome/browser/ui/views/ramosus/ramosus_onboarding.h"
#include "chrome/browser/ui/views/ramosus/ramosus_library.h"
#include "chrome/browser/ui/views/ramosus/ramosus_little.h"
#include "chrome/browser/ui/views/ramosus/ramosus_page_binding.h"
#include "chrome/browser/ui/views/ramosus/ramosus_share.h"
#include "chrome/browser/ui/views/ramosus/ramosus_shields.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "chrome/browser/ui/views/ramosus/ramosus_studio.h"
#include "chrome/browser/ui/views/ramosus/ramosus_tab_names.h"
#include "chrome/browser/ui/views/ramosus/ramosus_updater.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/accelerators/accelerator.h"
#include "url/gurl.h"

namespace mori {
namespace {

struct Candidate {
  CommandItem item;
  std::u16string keywords;
  // Answers only when `keywords`, one phrase per comma, is all that was typed.
  bool whole_query_only = false;
};

std::vector<std::u16string> Words(std::u16string_view text) {
  return base::SplitString(base::ToLowerASCII(text), u" ",
                           base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
}

bool EveryWordStartsOneOf(const std::vector<std::u16string>& query,
                          const std::vector<std::u16string>& words) {
  return std::ranges::all_of(query, [&](const std::u16string& q) {
    return std::ranges::any_of(words, [&](const std::u16string& w) {
      return w.starts_with(q);
    });
  });
}

bool QueryIsOneOf(const std::vector<std::u16string>& query,
                  std::u16string_view phrases) {
  return std::ranges::contains(
      base::SplitString(phrases, u",", base::TRIM_WHITESPACE,
                        base::SPLIT_WANT_NONEMPTY),
      base::JoinString(query, u" "));
}

// Mori's command list, in its order.
std::vector<Candidate> Candidates(BrowserWindowInterface* browser) {
  std::vector<Candidate> out;
  BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser);
  auto shortcut = [view](int command_id) -> std::u16string {
    ui::Accelerator accelerator;
    return view && view->GetAccelerator(command_id, &accelerator)
               ? accelerator.GetShortcutText()
               : std::u16string();
  };
  auto command = [&](std::u16string title, std::u16string keywords,
                     std::string_view icon, int command_id) {
    out.push_back(
        {{std::move(title), &LucideIcon(icon), shortcut(command_id),
          base::BindRepeating(
              [](BrowserWindowInterface* b, int id) {
                chrome::ExecuteCommand(b, id);
              },
              browser, command_id)},
         std::move(keywords)});
  };
  auto action = [&](std::u16string title, std::u16string keywords,
                    std::string_view icon, base::RepeatingClosure run) {
    out.push_back({{std::move(title), &LucideIcon(icon), u"", std::move(run)},
                   std::move(keywords)});
  };

  TabStripModel* model = browser->GetTabStripModel();
  tabs::TabInterface* tab = model->GetActiveTab();

  command(u"New Tab", u"open blank", "plus", IDC_NEW_TAB);
  // Share a Scene (NEXT_GEN_SPEC 10.2), while the workspace is on.
  if (WorkspaceService::IsEnabledFor(browser->GetProfile())) {
    action(u"Open Scene from Clipboard", u"paste shared scene recipe import",
           "layers",
           base::BindRepeating(&OpenSceneFromClipboard, browser));
  }
  if (UpdaterAvailable()) {
    action(u"Check for Updates", u"update upgrade new version", "rotate-ccw",
           base::BindRepeating(&CheckForUpdates));
  }
  // Ramosus Studio (STUDIO_SPEC.md 2): the manual switch for the tab on
  // screen, for pages that are not dev targets by themselves.
  if (studio::StudioEnabled()) {
    action(studio::IsStudioOn(model->GetActiveWebContents())
               ? u"Turn Off Ramosus Studio"
               : u"Ramosus Studio",
           u"studio developer devtools dev mode inspect design debug", "code",
           base::BindRepeating(&studio::ToggleStudio, browser));
  }
  command(u"New Folder", u"create organize tabs", "folder-plus", kCommandNewFolder);
  command(u"New Window", u"browser", "app-window", IDC_NEW_WINDOW);
  command(u"New Private Window", u"incognito", "hat-glasses",
          IDC_NEW_INCOGNITO_WINDOW);
  command(u"Reader View", u"read article distraction", "book-open-text",
          IDC_SHOW_READING_MODE);
  command(u"Sleep Background Tabs", u"memory unload", "moon",
          kCommandSleepBackgroundTabs);
  command(u"Reopen Closed Tab", u"undo restore", "rotate-ccw",
          IDC_RESTORE_TAB);
  command(u"Find in Page", u"search text", "search", IDC_FIND);
  command(u"Peek Link on Clipboard", u"preview glance paste", "eye",
          kCommandPeekClipboard);
  command(u"Capture", u"screenshot snip image area", "camera",
          IDC_SHARING_HUB_SCREENSHOT);
  // Spaces (Arc's workspaces).
  {
    const std::vector<SpaceInfo> all_spaces = ListSpaces(browser);
    // Identities (PROFILES_SPEC P2b): every Identity's Spaces are found by
    // name (WithSpaceMatches), so the per-Space "Switch to" rows below would
    // only repeat them.
    const bool space_search = SpaceSearchAvailable(browser);
    action(u"New Space", u"create workspace", "plus",
           base::BindRepeating(&PromptNewSpace, browser));
    if (space_search) {
      action(u"All Spaces", u"space list workspaces find search browse",
             "layers", base::BindRepeating(&ShowSpaceList, browser));
    }
    if (all_spaces.size() > 1) {
      command(u"Next Space", u"switch workspace", "arrow-right",
              kCommandNextSpace);
      command(u"Previous Space", u"switch workspace back", "arrow-left",
              kCommandPreviousSpace);
    }
    for (const SpaceInfo& space : all_spaces) {
      if (!space.active) {
        if (space_search) {
          continue;
        }
        action(u"Switch to " + space.name + u" Space", u"space workspace go",
               "layers", base::BindRepeating(&SwitchSpace, browser, space.id));
      } else {
        action(u"Rename Space " + space.name, u"workspace name", "pencil",
               base::BindRepeating(&PromptRenameSpace, browser, space.id));
        if (all_spaces.size() > 1) {
          action(u"Delete Space " + space.name, u"workspace remove", "trash",
                 base::BindRepeating(&PromptDeleteSpace, browser, space.id));
        }
      }
    }
    if (CanUndoDeleteSpace(browser->GetProfile())) {
      action(u"Undo Delete Space", u"restore workspace", "rotate-ccw",
             base::BindRepeating(&UndoDeleteSpace, browser));
    }
  }
  command(u"Toggle Sidebar", u"hide show compact mode zen", "panel-left",
          IDC_TOGGLE_VERTICAL_TABS);
  // Later (NEXT_GEN_SPEC 5.3), with the workspace on.
  if (WorkspaceService* workspace =
          WorkspaceService::For(browser->GetProfile());
      workspace && workspace->loaded()) {
    if (tab) {
      action(u"Save for Later", u"later read save close tabs", "clock",
             base::BindRepeating(
                 [](BrowserWindowInterface* b) { SaveSelectionForLater(b); },
                 browser));
    }
    action(u"Open Later", u"saved read library", "clock",
           base::BindRepeating(&ShowLibrarySection, browser, "later"));
  }
  // Mori's setting for links from other apps.
  if (LinksOpenInLittle(browser->GetProfile())) {
    action(u"Open Links from Other Apps in a New Tab",
           u"little ramosus external default setting", "app-window",
           base::BindRepeating(
               [](BrowserWindowInterface* b) {
                 SetLinksOpenInLittle(b->GetProfile(), false);
               },
               browser));
  } else {
    action(u"Open Links from Other Apps in Little Ramosus",
           u"little ramosus external default setting", "app-window",
           base::BindRepeating(
               [](BrowserWindowInterface* b) {
                 SetLinksOpenInLittle(b->GetProfile(), true);
               },
               browser));
  }
  // Mori's import (Arc's onboarding does the same).
  for (auto [title, source] :
       {std::pair{u"Import Tabs from Zen", ImportSource::kZen},
        std::pair{u"Import Tabs from Firefox", ImportSource::kFirefox},
        std::pair{u"Import Tabs from Arc", ImportSource::kArc}}) {
    action(title, u"import migrate switch tabs workspaces essentials",
           "download", base::BindRepeating(&ImportTabs, browser, source));
  }
  // One window (PROFILES_SPEC, 2026-12-15): other profiles' Spaces into
  // this one.
  if (HasOtherProfiles(browser)) {
    action(u"Copy Spaces from Other Profiles",
           u"merge profiles spaces one window bring move combine", "layers",
           base::BindRepeating(&CopySpacesFromOtherProfiles, browser));
  }
  action(u"Welcome and Import", u"onboarding welcome bring your stuff migrate arc",
         "sparkles", base::BindRepeating(&ShowOnboarding, browser));
  command(u"Import Bookmarks and History", u"import migrate passwords",
          "bookmark", IDC_IMPORT_SETTINGS);
  command(u"Keyboard Shortcuts", u"keys hotkeys cheatsheet help", "keyboard",
          kCommandShowShortcuts);
  command(u"Settings", u"preferences options", "settings", IDC_OPTIONS);
  // Commands rank above search and Enter runs the first row, so anything that
  // matches on a prefix or a common word would turn a search into a quit.
  command(u"Quit Ramosus", u"quit, quit ramosus, exit ramosus", "log-out", IDC_EXIT);
  out.back().whole_query_only = true;
  command(u"History & Bookmarks", u"library archive", "library",
          IDC_SHOW_HISTORY);
  command(u"Downloads", u"files", "download", IDC_SHOW_DOWNLOADS);
  command(u"Extensions", u"add-ons plugins", "puzzle",
          IDC_MANAGE_EXTENSIONS);
  command(u"Edit Theme", u"color colour gradient wash appearance", "palette",
          kCommandEditTheme);
  // Mori's Clear (Zen's, Arc's archive of Today).
  command(u"Archive Unpinned Tabs", u"clear today close tabs", "archive",
          kCommandArchiveUnpinnedTabs);
  command(u"Developer Tools", u"inspect console devtools", "code",
          IDC_DEV_TOOLS);
  command(u"Print…", u"pdf", "printer", IDC_PRINT);
  command(u"Clear Browsing Data", u"history cookies cache delete", "trash",
          IDC_CLEAR_BROWSING_DATA);
  if (tab) {
    command(u"Copy URL", u"link clipboard", "copy", IDC_COPY_URL);
    command(tab->IsPinned() ? u"Remove from Favorites" : u"Add to Favorites",
            u"pin unpin tab favourite", tab->IsPinned() ? "pin-off" : "pin",
            kCommandTogglePin);
    command(u"Duplicate Tab", u"copy clone", "copy", IDC_DUPLICATE_TAB);
    action(u"Rename Tab", u"title name", "pencil",
           base::BindRepeating(&RenameActiveTab, browser));
    if (tab->GetContents()->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
      command(u"Boost This Site", u"css javascript zap customize style",
              "zap", kCommandBoostSite);
    }
    if (const std::u16string shields = ShieldsToggleLabel(tab->GetContents());
        !shields.empty()) {
      action(shields, u"shields ad blocker adblock trackers privacy broken site",
             ShieldsOnForTab(tab->GetContents()) ? "shield-check" : "shield",
             base::BindRepeating(
                 [](tabs::TabHandle handle) {
                   if (tabs::TabInterface* t = handle.Get()) {
                     ToggleShieldsForTab(t->GetContents());
                   }
                 },
                 tab->GetHandle()));
    }
    command(u"Bookmark Page", u"star favorite", "star",
            IDC_BOOKMARK_THIS_TAB);
    command(u"Split View", u"side by side split screen", "columns-2",
            IDC_NEW_SPLIT_TAB);
    command(u"Picture in Picture", u"pip video youtube floating player",
            "picture-in-picture-2", kCommandPictureInPicture);
    command(u"Close Tab", u"", "x", IDC_CLOSE_TAB);
    command(u"Move Tab to New Window", u"window split off", "app-window",
            IDC_MOVE_TAB_TO_NEW_WINDOW);
  }
  return out;
}

}  // namespace

std::vector<CommandItem> MatchCommands(BrowserWindowInterface* browser,
                                       std::u16string_view query,
                                       size_t limit) {
  const std::vector<std::u16string> query_words = Words(query);
  if (query_words.empty()) {
    return {};
  }
  // Title matches rank above keyword matches; the list order breaks ties.
  std::vector<CommandItem> by_title;
  std::vector<CommandItem> by_keyword;
  for (Candidate& candidate : Candidates(browser)) {
    if (candidate.whole_query_only) {
      if (QueryIsOneOf(query_words, candidate.keywords)) {
        by_title.push_back(std::move(candidate.item));
      }
      continue;
    }
    const std::vector<std::u16string> title = Words(candidate.item.title);
    std::vector<std::u16string> all = title;
    std::ranges::move(Words(candidate.keywords), std::back_inserter(all));
    if (EveryWordStartsOneOf(query_words, title)) {
      by_title.push_back(std::move(candidate.item));
    } else if (EveryWordStartsOneOf(query_words, all)) {
      by_keyword.push_back(std::move(candidate.item));
    }
  }
  std::ranges::move(by_keyword, std::back_inserter(by_title));
  if (by_title.size() > limit) {
    by_title.resize(limit);
  }
  return by_title;
}

std::vector<CommandItem> WithSpaceMatches(BrowserWindowInterface* browser,
                                          std::u16string_view query,
                                          std::vector<CommandItem> commands,
                                          size_t space_limit) {
  if (space_limit == 0 || Words(query).empty() ||
      !SpaceSearchAvailable(browser)) {
    return commands;
  }
  const SpaceCatalog catalog = SpaceCatalogFor(browser);
  std::vector<CommandItem> strong;
  std::vector<CommandItem> weak;
  for (const identity::SearchResult& result :
       identity::SearchSpaces(query, catalog.items)) {
    if (strong.size() + weak.size() == space_limit) {
      break;
    }
    if (identity::BarKey(result.space) == catalog.shown_key) {
      continue;  // Already here.
    }
    const bool current = result.space.profile_key == catalog.current_key;
    CommandItem item{
        identity::GoToTitle(result.space.name, result.identity_name, current),
        &LucideIcon(IsLucideIcon(result.space.icon) ? result.space.icon
                                                    : "layers"),
        u"",
        base::BindRepeating(&SwitchToIdentitySpaceSoon, browser,
                            result.space.profile_key, result.space.space_id)};
    (result.score >= identity::kStrongSpaceScore ? strong : weak)
        .push_back(std::move(item));
  }
  std::ranges::move(commands, std::back_inserter(strong));
  std::ranges::move(weak, std::back_inserter(strong));
  return strong;
}

}  // namespace mori

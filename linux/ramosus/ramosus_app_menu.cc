#include "chrome/browser/ui/views/ramosus/ramosus_app_menu.h"

#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/defaults.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/ramosus/ramosus_command_ids.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_sidebar.h"
#include "chrome/browser/ui/views/ramosus/ramosus_activities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/models/image_model.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "url/gurl.h"

namespace mori {
namespace {

ui::ImageModel Icon(std::string_view lucide) {
  return ui::ImageModel::FromVectorIcon(LucideIcon(lucide),
                                        ui::kColorMenuIcon, 15);
}

}  // namespace

void BuildAppMenu(ui::SimpleMenuModel* model, BrowserWindowInterface* browser) {
  // Mori's order.
  model->AddItemWithIcon(IDC_NEW_TAB, u"New Tab", Icon("plus"));
  model->AddItemWithIcon(kCommandNewFolder, u"New Folder", Icon("folder-plus"));
  model->AddItemWithIcon(IDC_NEW_WINDOW, u"New Window", Icon("app-window"));
  model->AddItemWithIcon(IDC_NEW_INCOGNITO_WINDOW, u"Private Window",
                         Icon("hat-glasses"));
  model->AddSeparator(ui::NORMAL_SEPARATOR);
  model->AddItemWithIcon(IDC_RESTORE_TAB, u"Reopen Closed Tab",
                         Icon("rotate-ccw"));
  model->AddItemWithIcon(kCommandSleepBackgroundTabs, u"Sleep Background Tabs",
                         Icon("moon"));
  model->AddItemWithIcon(kCommandArchiveUnpinnedTabs, u"Archive Unpinned Tabs",
                         Icon("archive"));
  model->AddItemWithIcon(kCommandPeekClipboard, u"Peek a Link", Icon("eye"));
  // The next-gen workspace (NEXT_GEN_SPEC 14), while it is on.
  if (WorkspaceService::IsEnabledFor(browser->GetProfile())) {
    model->AddSeparator(ui::NORMAL_SEPARATOR);
    model->AddItemWithIcon(kCommandSaveForLater, u"Save for Later",
                           Icon("clock"));
    model->AddItemWithIcon(kCommandOpenLater, u"Later", Icon("inbox"));
    model->AddItemWithIcon(kCommandNewActivity, u"New Activity…",
                           Icon("layers"));
    model->AddItemWithIcon(kCommandNewActivityWithTabs,
                           u"New Activity with Selected Tabs…",
                           Icon("layers"));
    if (ActivitySlotOf(browser, browser->GetTabStripModel()->GetActiveTab())) {
      model->AddItemWithIcon(kCommandPauseActivity, u"Pause Activity",
                             Icon("pause"));
    }
  }
  model->AddSeparator(ui::NORMAL_SEPARATOR);
  model->AddItemWithIcon(IDC_TOGGLE_VERTICAL_TABS,
                         IsSidebarHiddenIn(browser) ? u"Show Sidebar"
                                                  : u"Hide Sidebar",
                         Icon("panel-left-close"));
  model->AddItemWithIcon(kCommandEditTheme, u"Edit Theme…", Icon("palette"));
  model->AddSeparator(ui::NORMAL_SEPARATOR);
  model->AddItemWithIcon(IDC_SHOW_DOWNLOADS, u"Downloads", Icon("download"));
  model->AddItemWithIcon(IDC_MANAGE_EXTENSIONS, u"Extensions", Icon("puzzle"));
  model->AddSeparator(ui::NORMAL_SEPARATOR);
  model->AddItemWithIcon(IDC_OPTIONS, u"Settings", Icon("settings"));
  // macOS quits from its application menu.
  if (browser_defaults::kShowExitMenuItem) {
    model->AddItemWithIcon(IDC_EXIT, u"Quit Ramosus", Icon("log-out"));
  }
}

}  // namespace mori

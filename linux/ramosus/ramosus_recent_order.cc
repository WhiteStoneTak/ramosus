// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_recent_order.h"

#include <map>
#include <vector>

#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/tabs/dragging/tab_drag_controller.h"
#include "chrome/browser/ui/views/ramosus/ramosus_folders.h"
#include "chrome/browser/ui/views/ramosus/ramosus_little.h"
#include "chrome/browser/ui/views/ramosus/ramosus_tab_list.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace_core.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/display/screen.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/widget/widget.h"

namespace mori {

namespace {

constexpr base::TimeDelta kQuietRetry = base::Milliseconds(400);
constexpr int kMaxRetries = 150;  // a minute of a busy sidebar

// Touches waiting for a quiet sidebar, oldest first, per window.
std::map<BrowserWindowInterface*, std::vector<tabs::TabHandle>>& Pending() {
  static base::NoDestructor<
      std::map<BrowserWindowInterface*, std::vector<tabs::TabHandle>>>
      pending;
  return *pending;
}

// Today: after favorites and folders (and, later, Activities) to the end.
int SectionStart(BrowserWindowInterface* browser) {
  return IndexForNewTab(browser);
}

bool InToday(const tabs::TabInterface* tab) {
  return !tab->IsPinned() && !GetTabFolder(tab) && !tab->IsSplit();
}

void Retry(base::WeakPtr<BrowserWindowInterface> weak, int attempt);

// Moves the tab if it is still in Today and below the stable head.
void Apply(BrowserWindowInterface* browser, tabs::TabInterface* tab) {
  TabStripModel* model = browser->GetTabStripModel();
  const int index = model->GetIndexOfTab(tab);
  if (index == TabStripModel::kNoTab || !InToday(tab)) {
    return;
  }
  const int start = SectionStart(browser);
  workspace::RecentPolicy policy;
  if (!workspace::ShouldMoveToFront(index - start, policy)) {
    return;
  }
  model->MoveWebContentsAt(index, start, /*select_after_move=*/false);
}

void Retry(base::WeakPtr<BrowserWindowInterface> weak, int attempt) {
  BrowserWindowInterface* browser = weak.get();
  if (!browser) {
    return;
  }
  auto it = Pending().find(browser);
  if (it == Pending().end() || it->second.empty()) {
    return;
  }
  if (SidebarBusy(browser) && attempt < kMaxRetries) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, base::BindOnce(&Retry, weak, attempt + 1), kQuietRetry);
    return;
  }
  // Oldest first, each tab once (its last touch counts).
  std::vector<tabs::TabHandle> handles = std::move(it->second);
  Pending().erase(it);
  std::vector<tabs::TabHandle> unique;
  for (auto h = handles.rbegin(); h != handles.rend(); ++h) {
    if (std::ranges::find(unique, *h) == unique.end()) {
      unique.insert(unique.begin(), *h);
    }
  }
  for (const tabs::TabHandle& handle : unique) {
    if (tabs::TabInterface* tab = handle.Get()) {
      Apply(browser, tab);
    }
  }
}

}  // namespace

bool SidebarBusy(BrowserWindowInterface* browser) {
  // A tab drag anywhere (the pointer may be outside the sidebar).
  if (TabDragController::IsActive()) {
    return true;
  }
  auto* view = BrowserView::GetBrowserViewForBrowser(browser);
  auto* region = view ? views::AsViewClass<VerticalTabStripRegionView>(
                            view->tab_strip_view())
                      : nullptr;
  if (!region || !region->IsDrawn()) {
    return false;
  }
  if (region->GetBoundsInScreen().Contains(
          display::Screen::Get()->GetCursorScreenPoint())) {
    return true;
  }
  if (views::FocusManager* focus = region->GetFocusManager()) {
    if (views::View* focused = focus->GetFocusedView();
        focused && region->Contains(focused)) {
      return true;
    }
  }
  return false;
}

void MoveRecentToFront(BrowserWindowInterface* browser,
                       tabs::TabInterface* tab) {
  if (!base::FeatureList::IsEnabled(kRamosusMoveToFront) ||
      !SortTodayByRecentUse(browser->GetProfile()) || !tab || !InToday(tab)) {
    return;
  }
  TabStripModel* model = browser->GetTabStripModel();
  const int index = model->GetIndexOfTab(tab);
  if (index == TabStripModel::kNoTab) {
    return;
  }
  workspace::SidebarState sidebar;
  sidebar.pointer_inside = SidebarBusy(browser);
  switch (workspace::DecideMove(index - SectionStart(browser),
                                workspace::RecentPolicy(), sidebar)) {
    case workspace::MoveDecision::kStay:
      return;
    case workspace::MoveDecision::kMoveNow:
      Apply(browser, tab);
      return;
    case workspace::MoveDecision::kDefer: {
      auto& queue = Pending()[browser];
      const bool first = queue.empty();
      queue.push_back(tab->GetHandle());
      if (first) {
        base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
            FROM_HERE, base::BindOnce(&Retry, browser->GetWeakPtr(), 0),
            kQuietRetry);
      }
      return;
    }
  }
}

}  // namespace mori

// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_space_swipe.h"

#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_space_swipe_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "chrome/browser/ui/views/tabs/dragging/tab_drag_controller.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/event_handler.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_utils.h"

namespace mori {
namespace {

SpaceSwipeTracker::Phase PhaseOf(ui::EventMomentumPhase phase) {
  switch (phase) {
    case ui::EventMomentumPhase::MAY_BEGIN:
    case ui::EventMomentumPhase::BEGAN:
      return SpaceSwipeTracker::Phase::kBegin;
    case ui::EventMomentumPhase::NONE:
      return SpaceSwipeTracker::Phase::kFinger;
    case ui::EventMomentumPhase::INERTIAL_UPDATE:
      return SpaceSwipeTracker::Phase::kMomentum;
    case ui::EventMomentumPhase::END:
    case ui::EventMomentumPhase::BLOCKED:
      return SpaceSwipeTracker::Phase::kEnd;
  }
  return SpaceSwipeTracker::Phase::kEnd;
}

// A pre-target handler on the sidebar region, so it sees a scroll over any
// part of the sidebar before the tab list scrolls. Deletes itself with the
// region.
class SpaceSwipe : public ui::EventHandler, public views::ViewObserver {
 public:
  SpaceSwipe(VerticalTabStripRegionView* region,
             BrowserWindowInterface* browser)
      : region_(region), browser_(browser) {
    region_->AddPreTargetHandler(this);
    observation_.Observe(region_);
  }
  SpaceSwipe(const SpaceSwipe&) = delete;
  SpaceSwipe& operator=(const SpaceSwipe&) = delete;
  ~SpaceSwipe() override = default;

  // ui::EventHandler:
  void OnScrollEvent(ui::ScrollEvent* event) override {
    // A tab being dragged keeps the pointer's scrolls. (The region's own
    // IsDragging() is protected; TabDragController covers every tab drag.)
    if (TabDragController::IsActive()) {
      tracker_.Reset();
      return;
    }
    const double seconds =
        (event->time_stamp() - base::TimeTicks()).InSecondsF();
    SpaceSwipeTracker::Result result;
    if (event->type() == ui::EventType::kScroll) {
      result = tracker_.OnScroll(PhaseOf(event->momentum_phase()),
                                 event->x_offset(), event->y_offset(), seconds);
    } else if (event->type() == ui::EventType::kScrollFlingStart ||
               event->type() == ui::EventType::kScrollFlingCancel) {
      result =
          tracker_.OnScroll(SpaceSwipeTracker::Phase::kEnd, 0, 0, seconds);
    } else {
      return;
    }
    if (result.consume) {
      event->SetHandled();
      event->StopPropagation();
    }
    if (result.switch_by != 0) {
      // Right to left, the next Space is the one to the left.
      const int by = base::i18n::IsRTL() ? -result.switch_by : result.switch_by;
      // Switching replaces the sidebar's tabs, possibly the very view this
      // event is being delivered to: switch once the event is done.
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&SpaceSwipe::Switch,
                                    weak_factory_.GetWeakPtr(), by));
    }
  }

  // views::ViewObserver:
  void OnViewIsDeleting(views::View* view) override {
    observation_.Reset();
    region_->RemovePreTargetHandler(this);
    delete this;
  }

 private:
  void Switch(int by) { SwitchSpaceBy(browser_, by); }

  const raw_ptr<VerticalTabStripRegionView> region_;
  const raw_ptr<BrowserWindowInterface> browser_;
  SpaceSwipeTracker tracker_;
  base::ScopedObservation<views::View, views::ViewObserver> observation_{this};
  base::WeakPtrFactory<SpaceSwipe> weak_factory_{this};
};

// Waits for a view inside the sidebar to join the window, then puts a
// SpaceSwipe on the sidebar region around it. Deletes itself either way.
class Attacher : public views::ViewObserver {
 public:
  Attacher(views::View* part, BrowserWindowInterface* browser)
      : browser_(browser) {
    observation_.Observe(part);
  }
  Attacher(const Attacher&) = delete;
  Attacher& operator=(const Attacher&) = delete;
  ~Attacher() override = default;

  // views::ViewObserver:
  void OnViewAddedToWidget(views::View* part) override {
    for (views::View* view = part->parent(); view; view = view->parent()) {
      if (auto* region = views::AsViewClass<VerticalTabStripRegionView>(view)) {
        new SpaceSwipe(region, browser_);
        break;
      }
    }
    Done();
  }
  void OnViewIsDeleting(views::View* part) override { Done(); }

 private:
  void Done() {
    observation_.Reset();
    delete this;
  }

  const raw_ptr<BrowserWindowInterface> browser_;
  base::ScopedObservation<views::View, views::ViewObserver> observation_{this};
};

}  // namespace

void AttachSpaceSwipe(views::View* sidebar_part,
                      BrowserWindowInterface* browser) {
  new Attacher(sidebar_part, browser);
}

}  // namespace mori

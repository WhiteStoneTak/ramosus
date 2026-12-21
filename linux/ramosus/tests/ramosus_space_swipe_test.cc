// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Two-finger swipe across the sidebar switches Spaces.

#include "chrome/browser/ui/views/ramosus/ramosus_space_swipe_core.h"

#include <iostream>

#include "base/check.h"
#include "base/check_op.h"

namespace {
using mori::SpaceSwipeTracker;
using Phase = SpaceSwipeTracker::Phase;

// Feeds a finger stroke of `steps` equal moves, 10 ms apart, from `t`.
// Returns the sum of switches and whether every move was consumed.
struct Stroke {
  int switched = 0;
  int consumed = 0;
};
Stroke Swipe(SpaceSwipeTracker& tracker, float dx, float dy, int steps,
             double& t) {
  Stroke stroke;
  auto add = [&](SpaceSwipeTracker::Result r) {
    stroke.switched += r.switch_by;
    stroke.consumed += r.consume;
  };
  add(tracker.OnScroll(Phase::kBegin, 0, 0, t));
  for (int i = 0; i < steps; ++i) {
    t += 0.01;
    add(tracker.OnScroll(Phase::kFinger, dx, dy, t));
  }
  t += 0.01;
  add(tracker.OnScroll(Phase::kEnd, 0, 0, t));
  return stroke;
}

void LeftShowsNextRightShowsPrevious() {
  SpaceSwipeTracker tracker;
  double t = 1;
  CHECK_EQ(Swipe(tracker, -10, 0, 20, t).switched, 1);
  t += 1;
  CHECK_EQ(Swipe(tracker, 10, 0, 20, t).switched, -1);
}

void OncePerSwipe() {
  SpaceSwipeTracker tracker;
  double t = 1;
  // 400 points: far past the distance, still one switch.
  Stroke s = Swipe(tracker, -20, 1, 20, t);
  CHECK_EQ(s.switched, 1);
  // Every horizontal move and the lift are kept from the tab list.
  CHECK_EQ(s.consumed, 21);
}

void ShortSwipeDoesNothing() {
  SpaceSwipeTracker tracker;
  double t = 1;
  Stroke s = Swipe(tracker, -7, 0, 10, t);  // 70 < 75 points.
  CHECK_EQ(s.switched, 0);
  CHECK(s.consumed > 0);  // Locked horizontal: the list doesn't scroll.
}

void VerticalScrollPassesThrough() {
  SpaceSwipeTracker tracker;
  double t = 1;
  // Scrolling the tab list, drifting sideways: never a switch, never eaten.
  Stroke s = Swipe(tracker, -6, 10, 30, t);
  CHECK_EQ(s.switched, 0);
  CHECK_EQ(s.consumed, 0);
}

void DiagonalDecidesByTheLargerAxis() {
  SpaceSwipeTracker tracker;
  double t = 1;
  CHECK_EQ(Swipe(tracker, -10, 5, 20, t).switched, 1);
  t += 1;
  CHECK_EQ(Swipe(tracker, -5, 10, 20, t).switched, 0);
}

void CoastingAfterASwipeIsEaten() {
  SpaceSwipeTracker tracker;
  double t = 1;
  CHECK_EQ(Swipe(tracker, -10, 0, 10, t).switched, 1);
  for (int i = 0; i < 5; ++i) {
    t += 0.01;
    auto r = tracker.OnScroll(Phase::kMomentum, -15, 0, t);
    CHECK(r.consume);
    CHECK_EQ(r.switch_by, 0);
  }
  t += 0.01;
  CHECK(tracker.OnScroll(Phase::kEnd, 0, 0, t).consume);
  // The next gesture is a fresh one: a vertical scroll goes through.
  t += 0.5;
  CHECK_EQ(Swipe(tracker, 0, 10, 10, t).consumed, 0);
}

void CoastingAfterAScrollIsLeftAlone() {
  SpaceSwipeTracker tracker;
  double t = 1;
  Swipe(tracker, 0, 10, 10, t);
  t += 0.01;
  CHECK(!tracker.OnScroll(Phase::kMomentum, 0, 20, t).consume);
}

void WheelTicksNeverSwitch() {
  // A mouse wheel (or tilt) sends phaseless events, reported as ends.
  SpaceSwipeTracker tracker;
  double t = 1;
  for (int i = 0; i < 20; ++i) {
    t += 0.05;
    auto r = tracker.OnScroll(Phase::kEnd, -40, 0, t);
    CHECK_EQ(r.switch_by, 0);
    CHECK(!r.consume);
  }
}

void APauseStartsOver() {
  SpaceSwipeTracker tracker;
  double t = 1;
  tracker.OnScroll(Phase::kBegin, 0, 0, t);
  for (int i = 0; i < 5; ++i) {
    t += 0.01;
    tracker.OnScroll(Phase::kFinger, -10, 0, t);  // 50 points.
  }
  t += 1;  // Fingers rest a second (no lift reported).
  for (int i = 0; i < 3; ++i) {
    t += 0.01;
    CHECK_EQ(tracker.OnScroll(Phase::kFinger, -10, 0, t).switch_by, 0);
  }
}

void BeginMayCarryMovement() {
  SpaceSwipeTracker tracker;
  double t = 1;
  CHECK_EQ(tracker.OnScroll(Phase::kBegin, -40, 0, t).switch_by, 0);
  t += 0.01;
  CHECK_EQ(tracker.OnScroll(Phase::kFinger, -40, 0, t).switch_by, 1);
}

}  // namespace

int main() {
  LeftShowsNextRightShowsPrevious();
  OncePerSwipe();
  ShortSwipeDoesNothing();
  VerticalScrollPassesThrough();
  DiagonalDecidesByTheLargerAxis();
  CoastingAfterASwipeIsEaten();
  CoastingAfterAScrollIsLeftAlone();
  WheelTicksNeverSwitch();
  APauseStartsOver();
  BeginMayCarryMovement();
  std::cout << "ramosus_space_swipe_tests: all passed\n";
  return 0;
}

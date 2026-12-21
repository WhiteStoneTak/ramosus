// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Arc's two-finger swipe across the sidebar: a horizontal trackpad swipe shows
// the next or previous Space, once per swipe. Pure logic, fed one scroll event
// at a time by ramosus_space_swipe.cc; unit tested in
// tests/ramosus_space_swipe_test.cc. The thresholds follow Chromium's
// VerticalTabStripFocusSwipeController (which does the same for tab groups in
// focus mode).

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SPACE_SWIPE_CORE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SPACE_SWIPE_CORE_H_

#include <cmath>

namespace mori {

class SpaceSwipeTracker {
 public:
  // Where a scroll event sits in a trackpad gesture (macOS reports these as
  // ui::EventMomentumPhase).
  enum class Phase {
    kBegin,     // Fingers touch down (MAY_BEGIN / BEGAN); may carry offsets.
    kFinger,    // Fingers move (NONE).
    kMomentum,  // Coasting after the fingers lift (INERTIAL_UPDATE).
    kEnd,       // Fingers lift, coasting stops, or a wheel tick (END).
  };

  struct Result {
    // Stop the event here: the swipe is horizontal, so the tab list must not
    // scroll with it.
    bool consume = false;
    // 1: the next Space, -1: the previous one, 0: nothing to switch.
    int switch_by = 0;
  };

  // Movement that decides whether a swipe is horizontal or vertical.
  static constexpr float kAxisLock = 15.0f;
  // Horizontal movement that switches the Space.
  static constexpr float kSwitchDistance = 75.0f;
  // A gap this long between events starts a new gesture.
  static constexpr double kResetSeconds = 0.3;

  // `dx`, `dy`: the event's scroll offsets. On macOS the offset follows the
  // content: with natural scrolling, fingers moving left give a negative dx,
  // which shows the next Space (as Arc does, and as Chromium's tab-group swipe
  // does). `seconds`: the event's time.
  Result OnScroll(Phase phase, float dx, float dy, double seconds) {
    if (has_time_ && seconds - last_seconds_ > kResetSeconds) {
      Reset();
    }
    has_time_ = true;
    last_seconds_ = seconds;

    switch (phase) {
      case Phase::kBegin:
        Reset();
        has_time_ = true;
        last_seconds_ = seconds;
        return Move(dx, dy);
      case Phase::kFinger:
        if (coasting_) {
          // Fingers moving again without a new touch: a new gesture.
          Reset();
        }
        return Move(dx, dy);
      case Phase::kMomentum:
        return {.consume = axis_ == Axis::kHorizontal || coasting_};
      case Phase::kEnd: {
        const bool horizontal = axis_ == Axis::kHorizontal;
        const bool was_coasting = coasting_;
        Reset();
        // A horizontal swipe's coasting that follows the lift is eaten too.
        coasting_ = horizontal;
        return {.consume = horizontal || was_coasting};
      }
    }
    return {};
  }

  void Reset() {
    axis_ = Axis::kNone;
    x_ = 0;
    y_ = 0;
    switched_ = false;
    coasting_ = false;
    has_time_ = false;
  }

 private:
  enum class Axis { kNone, kHorizontal, kVertical };

  Result Move(float dx, float dy) {
    if (axis_ == Axis::kVertical) {
      return {};
    }
    x_ += dx;
    y_ += dy;
    if (axis_ == Axis::kNone) {
      if (std::abs(y_) >= kAxisLock && std::abs(y_) > std::abs(x_)) {
        axis_ = Axis::kVertical;
        return {};
      }
      if (std::abs(x_) >= kAxisLock && std::abs(x_) > std::abs(y_)) {
        axis_ = Axis::kHorizontal;
      }
    }
    if (axis_ != Axis::kHorizontal) {
      return {};
    }
    Result result{.consume = true};
    if (!switched_ && std::abs(x_) >= kSwitchDistance) {
      switched_ = true;
      result.switch_by = x_ < 0 ? 1 : -1;
    }
    return result;
  }

  Axis axis_ = Axis::kNone;
  float x_ = 0;
  float y_ = 0;
  bool switched_ = false;
  bool coasting_ = false;
  bool has_time_ = false;
  double last_seconds_ = 0;
};

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SPACE_SWIPE_CORE_H_

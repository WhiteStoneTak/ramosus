// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Ready and Reflex R4 (NEXT_GEN_SPEC 11.2, 11.3).

#include "chrome/browser/ui/views/ramosus/ramosus_ready_core.h"

#include <iostream>

#include "base/check.h"
#include "base/check_op.h"

namespace {
using namespace mori::workspace::ready;

constexpr int64_t kHour = kMicrosPerHour;
constexpr int64_t kDay = 24 * kHour;
// Day 0 is a Monday 00:00 for these tests.
const SlotOf kSlot = [](int64_t at) {
  const int64_t day = at / kDay;
  return Slot{day % 7 >= 5, static_cast<int>((at % kDay) / (60 * 1000000))};
};

void Scores() {
  const int64_t now = 100 * kDay + 9 * kHour;  // A weekday, 9:00.
  Candidate fresh{"fresh", 0, now - kHour, false};
  Candidate stale{"stale", 0, now - 10 * kDay, false};
  CHECK(Score(fresh, {}, now, kSlot) > Score(stale, {}, now, kSlot));
  // Recency halves in 48 hours; unfinished counts for a week.
  Candidate two_days{"x", 0, now - 48 * kHour, false};
  CHECK(std::abs(Score(two_days, {}, now, kSlot) - (0.6 * 0.5 + 0.1)) < 1e-9);
  two_days.done = true;
  CHECK(std::abs(Score(two_days, {}, now, kSlot) - 0.6 * 0.5) < 1e-9);
  // Rhythm: resumed on weekday mornings before.
  std::vector<Event> events;
  for (int d = 90; d < 100; ++d) {
    if (d % 7 < 5) {
      events.push_back({d * kDay + 9 * kHour + 10 * 60 * 1000000LL, kResume,
                        "standup", "s"});
    }
  }
  Candidate standup{"standup", 0, now - 3 * kDay, false};
  Candidate other{"other", 0, now - 3 * kDay, false};
  CHECK(Score(standup, events, now, kSlot) > Score(other, events, now, kSlot) +
                                                0.29);
  // Not at 15:00.
  CHECK(Score(standup, events, now + 6 * kHour, kSlot) <
        Score(standup, events, now, kSlot));
  std::vector<std::string> ranked =
      RankByScore({other, standup}, events, now, kSlot);
  CHECK_EQ(ranked.front(), "standup");
  CHECK_EQ(RankByPause({{"a", 0, 5, false}, {"b", 0, 9, false}}).front(), "b");
}

void Replays() {
  // Every weekday at 9:00 "standup" is resumed, though "news" was paused
  // more recently each time: Ready gets it right, the baseline does not.
  std::vector<Event> events;
  int64_t t = 7 * kDay;
  for (int i = 0; i < 40; ++i) {
    const int64_t day = (7 + i) * kDay;
    if ((day / kDay) % 7 >= 5) {
      continue;
    }
    for (const char* other : {"a", "b", "c"}) {
      events.push_back({day + 7 * kHour, kPause, other, "s"});
    }
    events.push_back({day + 8 * kHour, kPause, "standup", "s"});
    events.push_back({day + 8 * kHour + 30 * 60 * 1000000LL, kPause, "news", "s"});
    events.push_back({day + 8 * kHour + 31 * 60 * 1000000LL, kPause, "mail", "s"});
    events.push_back({day + 8 * kHour + 32 * 60 * 1000000LL, kPause, "chat", "s"});
    events.push_back({day + 9 * kHour, kResume, "standup", "s"});
    t = day;
  }
  Replay replay = ReplayResumes(events, kSlot);
  CHECK(replay.samples >= kMinSamples);
  CHECK(replay.ready_hits > replay.pause_hits);
  CHECK(replay.adopt);
  // Too few samples: no change, however good.
  std::vector<Event> few(events.begin(), events.begin() + 16);
  CHECK(!ReplayResumes(few, kSlot).adopt);
  // When the baseline is as good, keep the baseline.
  std::vector<Event> plain;
  for (int i = 0; i < 30; ++i) {
    const int64_t at = (10 + i) * kDay;
    plain.push_back({at, kPause, "x", "s"});
    plain.push_back({at + 1, kPause, "y", "s"});
    plain.push_back({at + kHour, kResume, "y", "s"});
    plain.push_back({at + 2 * kHour, kResume, "x", "s"});
  }
  CHECK(!ReplayResumes(plain, kSlot).adopt);
  (void)t;
}

void Crowded() {
  const int64_t now = 50 * kDay;
  std::vector<int64_t> today(15, now - kHour);
  CHECK(CrowdedTodayIdle(today, now).empty());  // None idle long enough.
  for (int i = 0; i < 5; ++i) {
    today[i] = now - 3 * kHour;
  }
  CHECK_EQ(CrowdedTodayIdle(today, now).size(), 5u);
  today.pop_back();  // 14 tabs: not crowded.
  CHECK(CrowdedTodayIdle(today, now).empty());
}

}  // namespace

int main() {
  Scores();
  Replays();
  Crowded();
  std::cout << "Ready regressions passed\n";
}

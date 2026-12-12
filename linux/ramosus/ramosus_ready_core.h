// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Ready (docs/ramosus/NEXT_GEN_SPEC.md 11.2, Layer 2, no language model):
// the Resume shelf in an order that makes any choice quick to get back to.
// It replaces "most recently paused" only after replaying this device's own
// past resumes shows it is right clearly more often (H5). Pure functions,
// unit tested in tests/ramosus_ready_test.cc.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_READY_CORE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_READY_CORE_H_

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace mori::workspace::ready {

// The event table's kinds that Ready uses (4.2: 4 resume, 5 pause).
inline constexpr int kResume = 4;
inline constexpr int kPause = 5;

struct Event {
  int64_t at = 0;  // Microseconds since the Windows epoch.
  int kind = 0;
  std::string activity, space;
  bool operator==(const Event&) const = default;
};

// When something happened, as the rhythm term sees it.
struct Slot {
  bool weekend = false;
  int minute = 0;  // Minute of the local day, 0–1439.
};
using SlotOf = std::function<Slot(int64_t)>;

inline constexpr int64_t kMicrosPerHour = int64_t{3600} * 1000 * 1000;
inline constexpr int64_t kRecencyHalfLife = 48 * kMicrosPerHour;
inline constexpr int64_t kUnfinishedWithin = 7 * 24 * kMicrosPerHour;
inline constexpr int kRhythmWindowMinutes = 90;
inline constexpr size_t kRhythmSamples = 20;
inline constexpr size_t kShelf = 3;
inline constexpr size_t kMinSamples = 20;
inline constexpr double kMustBeatBy = 0.10;

// What the score needs to know about one paused Activity.
struct Candidate {
  std::string id;
  int64_t last_open = 0, last_pause = 0;
  bool done = false;
};

inline int MinuteDistance(int a, int b) {
  const int d = std::abs(a - b) % 1440;
  return std::min(d, 1440 - d);
}

// score = 0.6 × recency + 0.3 × rhythm + 0.1 × unfinished (11.2).
inline double Score(const Candidate& c,
                    const std::vector<Event>& events,
                    int64_t now,
                    const SlotOf& slot_of) {
  const int64_t last = std::max(c.last_open, c.last_pause);
  const double recency = std::exp2(
      -static_cast<double>(std::max<int64_t>(0, now - last)) /
      static_cast<double>(kRecencyHalfLife));
  // Of its last 20 resumes, how many were at this kind of day and time.
  std::vector<int64_t> resumes;
  for (const Event& e : events) {
    if (e.kind == kResume && e.activity == c.id && e.at < now) {
      resumes.push_back(e.at);
    }
  }
  std::ranges::sort(resumes, std::greater<>());
  if (resumes.size() > kRhythmSamples) {
    resumes.resize(kRhythmSamples);
  }
  double rhythm = 0;
  if (!resumes.empty()) {
    const Slot here = slot_of(now);
    int matches = 0;
    for (int64_t at : resumes) {
      const Slot then = slot_of(at);
      matches += then.weekend == here.weekend &&
                 MinuteDistance(then.minute, here.minute) <=
                     kRhythmWindowMinutes;
    }
    rhythm = static_cast<double>(matches) / static_cast<double>(resumes.size());
  }
  const double unfinished =
      !c.done && now - c.last_pause <= kUnfinishedWithin ? 1.0 : 0.0;
  return 0.6 * recency + 0.3 * rhythm + 0.1 * unfinished;
}

// The shelf by score (ties: paused more recently first).
inline std::vector<std::string> RankByScore(std::vector<Candidate> candidates,
                                            const std::vector<Event>& events,
                                            int64_t now,
                                            const SlotOf& slot_of) {
  std::map<std::string, double> score;
  for (const Candidate& c : candidates) {
    score[c.id] = Score(c, events, now, slot_of);
  }
  std::ranges::stable_sort(candidates, [&](const Candidate& a,
                                           const Candidate& b) {
    if (score[a.id] != score[b.id]) {
      return score[a.id] > score[b.id];
    }
    return a.last_pause > b.last_pause;
  });
  std::vector<std::string> ids;
  for (const Candidate& c : candidates) {
    ids.push_back(c.id);
  }
  return ids;
}

// The baseline: most recently paused first.
inline std::vector<std::string> RankByPause(std::vector<Candidate> candidates) {
  std::ranges::stable_sort(candidates, [](const Candidate& a,
                                          const Candidate& b) {
    return a.last_pause > b.last_pause;
  });
  std::vector<std::string> ids;
  for (const Candidate& c : candidates) {
    ids.push_back(c.id);
  }
  return ids;
}

struct Replay {
  size_t samples = 0;
  double ready_hits = 0, pause_hits = 0;  // Rates, 0–1.
  bool adopt = false;
};

// H5: replays past resumes. At each resume, the paused Activities of that
// Space (paused before, not resumed since) are ranked both ways; a hit is
// the resumed one in the top three. Ready is adopted only with 20 samples
// or more and a hit rate 10 points above the baseline.
inline Replay ReplayResumes(std::vector<Event> events, const SlotOf& slot_of) {
  std::ranges::stable_sort(events, [](const Event& a, const Event& b) {
    return a.at < b.at;
  });
  Replay replay;
  int ready_hits = 0, pause_hits = 0;
  // Per Space: the Activities paused and when; when each last opened.
  std::map<std::string, std::map<std::string, int64_t>> paused;
  std::map<std::string, int64_t> last_open;
  std::vector<Event> past;
  for (const Event& e : events) {
    if (e.kind == kResume) {
      auto& here = paused[e.space];
      if (here.size() > 1 && here.contains(e.activity)) {
        std::vector<Candidate> candidates;
        for (const auto& [id, at] : here) {
          candidates.push_back({id, last_open[id], at, false});
        }
        auto top = [&](const std::vector<std::string>& ranked) {
          const size_t n = std::min(kShelf, ranked.size());
          return std::find(ranked.begin(), ranked.begin() + n, e.activity) !=
                 ranked.begin() + n;
        };
        ready_hits += top(RankByScore(candidates, past, e.at, slot_of));
        pause_hits += top(RankByPause(candidates));
        ++replay.samples;
      }
      here.erase(e.activity);
      last_open[e.activity] = e.at;
    } else if (e.kind == kPause) {
      paused[e.space][e.activity] = e.at;
    }
    past.push_back(e);
  }
  if (replay.samples > 0) {
    replay.ready_hits =
        static_cast<double>(ready_hits) / static_cast<double>(replay.samples);
    replay.pause_hits =
        static_cast<double>(pause_hits) / static_cast<double>(replay.samples);
  }
  replay.adopt = replay.samples >= kMinSamples &&
                 replay.ready_hits - replay.pause_hits >= kMustBeatBy - 1e-9;
  return replay;
}

// ---- Reflex R4 (11.3): Today crowded with idle tabs --------------------------

inline constexpr size_t kCrowdedToday = 15;
inline constexpr size_t kIdleTabs = 5;
inline constexpr int64_t kIdleFor = 2 * kMicrosPerHour;

// The idle Today tabs to offer saving for Later, or none.
inline std::vector<size_t> CrowdedTodayIdle(
    const std::vector<int64_t>& last_active_of_today_tabs,
    int64_t now) {
  if (last_active_of_today_tabs.size() < kCrowdedToday) {
    return {};
  }
  std::vector<size_t> idle;
  for (size_t i = 0; i < last_active_of_today_tabs.size(); ++i) {
    if (now - last_active_of_today_tabs[i] >= kIdleFor) {
      idle.push_back(i);
    }
  }
  if (idle.size() < kIdleTabs) {
    return {};
  }
  return idle;
}

}  // namespace mori::workspace::ready

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_READY_CORE_H_

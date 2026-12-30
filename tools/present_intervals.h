#pragma once
#include <cstdint>
#include <vector>

struct Sample {
  uint64_t ust;
  unsigned mode;
};

struct Interval {
  Sample end;
  uint64_t us;
};

struct PresentIntervals {
  std::vector<Interval> intervals;
  unsigned skipped = 0, shared = 0, missing = 0, backwards = 0;

  void add(Sample sample, bool skip) {
    if (skip) {
      ++skipped;
      return;
    }
    if (!sample.ust) {
      ++missing;
      return;
    }
    // Multiple pixmaps may complete at the same server timestamp. There is
    // no independent timing information for those extra completions.
    if (sample.ust == previous) {
      ++shared;
      return;
    }
    if (sample.ust < previous) {
      ++backwards;
      return;
    }
    if (previous)
      intervals.push_back({sample, sample.ust - previous});
    previous = sample.ust;
  }

  bool reliable() const {
    return intervals.size() >= 2 && !backwards && !missing;
  }

private:
  uint64_t previous = 0;
};

#include "../tools/present_intervals.h"

int main() {
  PresentIntervals probe;
  uint64_t time = 93825999484;
  // Reproduce the shape of a three-second, 165 Hz XWayland capture.
  for (int i = 0; i < 495; i++) {
    probe.add({time, 1}, false);
    probe.add({time, 1}, false);
    if (i < 85)
      probe.add({time, 1}, false);
    time += 6061;
  }
  if (!probe.reliable() || probe.intervals.size() != 494 || probe.shared != 580)
    return 1;
  for (auto frame : probe.intervals)
    if (frame.us != 6061)
      return 2;
  probe.add({time, 2}, true);
  probe.add({time + 25000, 1}, false);
  if (probe.skipped != 1 || probe.intervals.back().us != 31061)
    return 3;
  auto missing = probe;
  missing.add({0, 1}, false);
  if (missing.reliable() || missing.missing != 1)
    return 4;
  probe.add({time - 1, 1}, false);
  if (probe.reliable() || probe.backwards != 1)
    return 5;
  PresentIntervals frozen;
  for (int i = 0; i < 100; i++)
    frozen.add({42, 1}, false);
  if (frozen.reliable())
    return 6;
}

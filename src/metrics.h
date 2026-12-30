#pragma once
#include <QElapsedTimer>
#include <QJsonObject>
#include <algorithm>
#include <vector>

// Keep recording off the filesystem during the measured interval.
struct Timing {
  std::vector<qint64> ns;
  qint64 total = 0, worst = 0, count = 0;
  void add(qint64 value) {
    ++count;
    total += value;
    worst = std::max(worst, value);
    if (ns.size() < 131072)
      ns.push_back(value);
  }
  QJsonObject report() {
    std::sort(ns.begin(), ns.end());
    auto at = [&](size_t percentile) {
      return ns.empty() ? 0. : ns[(ns.size() * percentile - 1) / 1000] / 1e6;
    };
    return {{"samples", count},        {"truncated", count > qint64(ns.size())},
            {"total_ms", total / 1e6}, {"p50_ms", at(500)},
            {"p99_ms", at(990)},       {"p999_ms", at(999)},
            {"max_ms", worst / 1e6}};
  }
};

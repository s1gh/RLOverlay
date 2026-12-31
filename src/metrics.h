#pragma once
#include <QElapsedTimer>
#include <QJsonObject>
#include <QPointer>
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

class Plugins;
class Plugin;

// Timings are optional. Normal play only needs the elapsed time for "status".
class Metrics {
public:
  explicit Metrics(bool enabled) : recording(enabled) { clock.start(); }
  void finishWarmup(const Plugins &plugins);
  qint64 elapsed() const { return clock.elapsed(); }
  qint64 now() const { return recording ? clock.nsecsElapsed() : 0; }
  void decoded(qint64 start, bool valid);
  qint64 beginDispatch(const QString &event);
  void delivered(Plugin &plugin, qint64 start);
  void dispatched(qint64 start);
  void lostFocus();
  QJsonObject report(const Plugins &plugins);

private:
  struct Widget {
    QPointer<Plugin> instance;
    qint64 updates = 0, paints = 0, callbacks = 0, animations = 0;
    Timing delivery;
  };
  Widget &widget(Plugin &plugin);
  QHash<QString, Widget> widgets;
  QElapsedTimer clock;
  bool recording;
  qint64 startMs = 0, firstTick = 0, lastTick = 0;
  qint64 ticks = 0, invalid = 0, disconnects = 0, focusLosses = 0;
  Timing decode, dispatch, gaps;
};

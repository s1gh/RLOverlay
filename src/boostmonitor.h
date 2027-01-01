#pragma once
#include "api.h"
#include <QHash>
#include <array>

// Opt-in diagnostics. Comparison keys are discarded when recording stops.
class BoostMonitor {
public:
  bool active() const { return running; }
  void observe(const Api &api, const QString &event, const QJsonObject &data,
               const QList<Event> &batch);
  QString command(const QString &args);

private:
  struct Counts {
    qint64 samples = 0, boost = 0, boosting = 0;
    qint64 pairs = 0, rises = 0, drops = 0, empty = 0, full = 0;
    qint64 botPairs = 0, unidentified = 0, duplicates = 0;
    int low = 100, high = 0;
  };
  enum Scope { Self, Teammate, Opponent, Unknown };
  std::array<Counts, 4> counts{};
  // Only the selected account has a HUD value we can check against the feed.
  struct Gap {
    int before = -1, after = -1;
    qint64 samples = 0;
  };
  QList<Gap> gaps;
  qint64 zeros = 0, absent = 0, boostingTrue = 0, flagAbsent = 0;
  static constexpr int omitted = -2;
  struct Sample {
    Scope scope;
    int value;
    bool botKey;
  };
  QHash<QString, Sample> previous;
  QString match;
  qint64 snapshots = 0, pickups = 0;
  qint64 gained = 0, consumed = 0, depleted = 0, filled = 0;
  bool running = false;
};

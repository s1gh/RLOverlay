#include "boostmonitor.h"
#include "events.h"
#include <QJsonArray>

void BoostMonitor::observe(const Api &api, const QString &event,
                           const QJsonObject &data, const QList<Event> &batch) {
  if (!running)
    return;
  if (event == "IdentityChanged" || event == "Disconnected" ||
      event == "MatchCreated" || event == "MatchInitialized" ||
      event == "MatchDestroyed" || event == "CountdownBegin" ||
      event == "RoundStarted" || event == "GoalReplayStart" ||
      event == "GoalReplayEnd" || event == "MatchEnded" ||
      event == "ReplayCreated")
    previous.clear();
  if (event != "UpdateState" && event != "BoostPickup")
    return;
  if (api.historyReplay || api.mode == "replay" || api.phase == "replay" ||
      api.phase == "ended" || api.phase == "podium" ||
      data.value("bReplay").toBool() ||
      data.value("Game").toObject().value("bReplay").toBool()) {
    previous.clear();
    return;
  }
  if (event == "BoostPickup") {
    ++pickups;
    return;
  }
  ++snapshots;
  for (const auto &item : batch) {
    if (!item.name.startsWith("Boost") ||
        !item.data.value("player").toObject().value("isMe").toBool())
      continue;
    gained += item.name == "BoostGained";
    consumed += item.name == "BoostConsumed";
    depleted += item.name == "BoostDepleted";
    filled += item.name == "BoostFull";
  }
  const auto id = data.value("MatchGuid").toString();
  if (match != id) {
    previous.clear();
    match = id;
  }
  const int mine = api.me.value("TeamNum").toInt(-1);
  QHash<QString, Sample> current;
  for (const auto &entry : data.value("Players").toArray()) {
    const auto p = entry.toObject();
    const auto player = p["PrimaryId"].toString();
    const int team = p["TeamNum"].toInt(-1);
    Scope scope = Unknown;
    if (!api.me.isEmpty() && player == api.player)
      scope = Self;
    else if ((mine == 0 || mine == 1) && (team == 0 || team == 1))
      scope = team == mine ? Teammate : Opponent;
    auto &row = counts[scope];
    ++row.samples;
    row.boosting += p["bBoosting"].isBool();
    const int value = p["Boost"].toInt(-1);
    const bool valid = value >= 0 && value <= 100;
    if (scope == Self) {
      zeros += value == 0;
      absent += p["Boost"].isUndefined();
      boostingTrue += p["bBoosting"].toBool();
      flagAbsent += p["bBoosting"].isUndefined();
    }
    if (valid) {
      ++row.boost;
      row.low = qMin(row.low, value);
      row.high = qMax(row.high, value);
    }
    const auto key = Events::comparisonKey(p);
    if (key.isEmpty()) {
      row.unidentified += valid;
      continue;
    }
    // Ignore ambiguous account IDs and break comparisons across missing values.
    int reading = valid ? value : -1;
    if (scope == Self && p["Boost"].isUndefined())
      reading = omitted;
    if (current.contains(key)) {
      ++row.duplicates;
      reading = -1;
    }
    if (p["bDemolished"].toBool() || !p["bHasCar"].toBool(true))
      reading = -1;
    current.insert(key, {scope, reading, key != player});
  }
  for (auto it = current.cbegin(); it != current.cend(); ++it) {
    const auto before = previous.constFind(it.key());
    const int last = before != previous.cend() && before->scope == it->scope
                         ? before->value
                         : -1;
    // Describe omissions without treating either side as a boost change.
    if (it->value == omitted) {
      if (last != omitted) {
        if (gaps.size() == 6)
          gaps.removeFirst();
        gaps.append(Gap{last});
      }
      ++gaps.last().samples;
    } else if (last == omitted)
      gaps.last().after = it->value;
    if (last < 0 || it->value < 0)
      continue;
    auto &row = counts[it->scope];
    ++row.pairs;
    row.botPairs += it->botKey;
    if (it->value > last) {
      ++row.rises;
      row.full += it->value == 100;
    } else if (it->value < last) {
      ++row.drops;
      row.empty += it->value == 0;
    }
  }
  previous.swap(current);
}

QString BoostMonitor::command(const QString &args) {
  if (args == "start") {
    *this = {};
    running = true;
    return "Recording boost samples. Play with the console closed, then run "
           "boost.info stop.";
  }
  if (args == "stop") {
    running = false;
    previous.clear();
    match.clear();
    if (!snapshots && !pickups)
      return "No boost samples received. Check the connection with status.";
  } else if (!args.isEmpty())
    return "Use boost.info start, boost.info or boost.info stop.";
  if (!running && !snapshots && !pickups)
    return "Run boost.info start before playing.";
  QStringList lines;
  lines << QString("%1   Snapshots %2 · BoostPickup packets %3")
               .arg(running ? "Recording" : "Stopped")
               .arg(snapshots)
               .arg(pickups);
  const QStringList labels{"You", "Teammates", "Opponents", "Unclassified"};
  for (int i = 0; i < labels.size(); ++i) {
    const auto &row = counts[i];
    if (!row.samples)
      continue;
    lines << labels[i] + QString("\tBoost %1/%2 · bBoosting %3/%2")
                             .arg(row.boost)
                             .arg(row.samples)
                             .arg(row.boosting);
    if (row.boost) {
      lines.last() += QString(" · range %1–%2").arg(row.low).arg(row.high);
      lines << QString(
                   "Raw changes\tPairs %1 · Rises %2 · Drops %3 · To zero %4 · "
                   "To full %5")
                   .arg(row.pairs)
                   .arg(row.rises)
                   .arg(row.drops)
                   .arg(row.empty)
                   .arg(row.full);
      if (row.botPairs || row.unidentified || row.duplicates)
        lines << QString("Matching\tBot pairs %1 · Unidentified readings %2 · "
                         "Duplicate keys %3")
                     .arg(row.botPairs)
                     .arg(row.unidentified)
                     .arg(row.duplicates);
    }
    if (i == Self) {
      lines
          << QString(
                 "Your events\tGained %1 · Consumed %2 · Depleted %3 · Full %4")
                 .arg(gained)
                 .arg(consumed)
                 .arg(depleted)
                 .arg(filled);
      lines << QString("Your Boost\tZero %1 · Missing %2 · Invalid %3")
                   .arg(zeros)
                   .arg(absent)
                   .arg(row.samples - row.boost - absent);
      lines
          << QString(
                 "Your bBoosting\tTrue %1 · False %2 · Missing %3 · Invalid %4")
                 .arg(boostingTrue)
                 .arg(row.boosting - boostingTrue)
                 .arg(flagAbsent)
                 .arg(row.samples - row.boosting - flagAbsent);
      if (!gaps.isEmpty()) {
        auto label = [](int v) {
          return v < 0 ? QString("?") : QString::number(v);
        };
        QStringList recent;
        for (const auto &gap : gaps)
          recent << QString("%1 → %2 missing → %3")
                        .arg(label(gap.before))
                        .arg(gap.samples)
                        .arg(label(gap.after));
        lines << "Recent gaps\t" + recent.join("   ·   ");
      }
    }
  }
  if (counts[Unknown].samples && !counts[Self].samples)
    lines << "Select your account and join a team to identify teammates and "
             "opponents.";
  return lines.join('\n');
}

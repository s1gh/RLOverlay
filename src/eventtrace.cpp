#include "eventtrace.h"
#include "events.h"
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUuid>

bool EventTrace::start(const QString &path, const QString &source) {
  file.setFileName(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly,
                 QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
    qCritical() << "Cannot create event trace" << path << file.errorString();
    return false;
  }
  salt = QUuid::createUuid().toRfc4122();
  clock.start();
  write({{"version", 2}, {"source", source}});
  qInfo() << "Recording Stats API events to" << path;
  return !failed;
}

QString EventTrace::token(const QByteArray &bytes) const {
  return QString::fromLatin1(
      QCryptographicHash::hash(salt + bytes, QCryptographicHash::Sha256)
          .left(16)
          .toHex());
}

// Account IDs are stable across roster updates. For bots and partial player
// references, use only the available name and team as a best-effort match.
QString EventTrace::playerKey(const QJsonObject &player) const {
  const auto id = player.value("PrimaryId").toString();
  if (Profile::valid(id))
    return token("id:" + id.toUtf8()).left(12);
  const auto name =
      player.value("PlayerName").toString(player.value("Name").toString());
  if (name.isEmpty())
    return {};
  return token("name:" + QByteArray::number(player.value("TeamNum").toInt(-1)) +
               ":" + name.toUtf8())
      .left(12);
}

void EventTrace::addDetails(QJsonObject &row, const QString &name,
                            const QJsonObject &data, const Api &api) const {
  auto player = [&](QJsonObject ref) {
    if (ref.isEmpty())
      return QString{};
    if (!Profile::valid(ref.value("PrimaryId").toString())) {
      ref.remove("PrimaryId");
      const auto resolved = Events::player(api, ref);
      if (resolved.contains("id"))
        ref["PrimaryId"] = resolved.value("id");
    }
    return playerKey(ref);
  };
  auto addPlayer = [&](const QString &role, const QJsonValue &ref) {
    const auto key = player(ref.toObject());
    if (!key.isEmpty())
      row[role] = key;
  };
  auto number = [&](const QString &key, const QJsonValue &value) {
    if (value.isDouble())
      row[key] = value;
  };
  if (name == "StatfeedEvent") {
    const auto stat = data.value("EventName").toString();
    row["award"] = Events::awardName(stat);
    // Only asset identifiers, never localized labels or arbitrary free text.
    static const QRegularExpression asset(R"(^[A-Za-z_][A-Za-z0-9_]{0,63}\z)");
    if (row.value("award") == "StatAwarded" && asset.match(stat).hasMatch())
      row["stat"] = stat;
    addPlayer("player", data.value("MainTarget"));
    addPlayer("other", data.value("SecondaryTarget"));
  } else if (name == "BallHit") {
    QJsonArray players;
    for (const auto &ref : data.value("Players").toArray()) {
      const auto key = player(ref.toObject());
      if (!key.isEmpty())
        players.append(key);
    }
    if (!players.isEmpty())
      row["players"] = players;
    const auto ball = data.value("Ball").toObject();
    number("before", ball.value("PreHitSpeed"));
    number("speed", ball.value("PostHitSpeed"));
  } else if (name == "CrossbarHit" || name == "GoalScored") {
    const auto last = data.value("BallLastTouch").toObject();
    addPlayer("lastTouch", last.value("Player"));
    if (name == "CrossbarHit") {
      number("speed", data.value("BallSpeed"));
      number("force", data.value("ImpactForce"));
      const auto location = data.value("BallLocation").toObject();
      for (const auto axis : {"X", "Y", "Z"})
        number(axis, location.value(axis));
    } else {
      addPlayer("scorer", data.value("Scorer"));
      addPlayer("assister", data.value("Assister"));
      number("speed", data.value("GoalSpeed"));
    }
  } else if (name == "BoostPickup") {
    addPlayer("player", data.value("Player"));
  } else if (name == "PlayerJoined" || name == "PlayerLeft") {
    addPlayer("player", data);
  }
}

void EventTrace::write(const QJsonObject &row) {
  const auto line = QJsonDocument(row).toJson(QJsonDocument::Compact) + '\n';
  if (file.pos() + line.size() > 64 * 1024 * 1024) {
    qWarning() << "Event trace stopped at 64 MiB";
  } else if (file.write(line) != line.size()) {
    qWarning() << "Event trace write failed" << file.errorString();
  } else {
    return;
  }
  failed = true;
  file.close();
}

void EventTrace::record(const QString &name, const QJsonObject &data,
                        const QList<Event> &batch, const Api &api) {
  if (!file.isOpen())
    return;
  QJsonArray emitted;
  for (const auto &event : batch)
    emitted.append(event.name);
  QJsonObject row{{"ms", clock.elapsed()},
                  {"event", name},
                  {"phase", api.phase},
                  {"emitted", emitted}};
  const auto guid = data.value("MatchGuid").toString();
  if (!guid.isEmpty())
    row["match"] = token(guid.toUtf8());
  const bool snapshot = name == "UpdateState";
  const auto replay = snapshot ? data.value("Game").toObject().value("bReplay")
                               : data.value("bReplay");
  if (replay.isBool())
    row["replay"] = replay;
  if (name == "MatchCreated" || name == "MatchDestroyed" ||
      name == "Disconnected" || name == "ReplayCreated" ||
      name == "GoalReplayStart" || name == "GoalReplayEnd" || replay.toBool() ||
      api.historyReplay || api.phase == "replay" ||
      (!guid.isEmpty() && guid != lastGuid))
    lastTouches = {};
  if (!guid.isEmpty())
    lastGuid = guid;
  if (snapshot && !replay.toBool() && !api.historyReplay &&
      api.phase != "replay") {
    // Save only changes, independently of the active plugins' subscriptions.
    QJsonObject touches;
    for (const auto &entry : data.value("Players").toArray()) {
      const auto p = entry.toObject();
      if (!p.value("Touches").isDouble())
        continue;
      const auto key = playerKey(p);
      if (!key.isEmpty())
        touches[key] =
            touches.contains(key) ? QJsonValue::Null : p.value("Touches");
    }
    if (touches != lastTouches) {
      row["touches"] = touches;
      lastTouches = touches;
    }
  }
  if (snapshot) {
    for (const auto &event : batch)
      if (event.name == "StateUpdated") {
        row["score"] = event.data.value("score");
        break;
      }
  } else {
    row["fingerprint"] =
        token(QJsonDocument(data).toJson(QJsonDocument::Compact));
    addDetails(row, name, data, api);
  }
  write(row);
}

bool EventTrace::finish() {
  if (file.isOpen()) {
    if (!file.flush()) {
      qCritical() << "Event trace flush failed" << file.errorString();
      failed = true;
    }
    file.close();
  }
  return !failed;
}

#include "api.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QtConcurrentRun>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <utility>

const QStringList Api::rawEvents = {
    "UpdateState",         "BallHit",          "BoostPickup",
    "ClockUpdatedSeconds", "CountdownBegin",   "CrossbarHit",
    "GoalReplayEnd",       "GoalReplayStart",  "GoalReplayWillEnd",
    "GoalScored",          "MatchCreated",     "MatchDestroyed",
    "MatchEnded",          "MatchInitialized", "MatchPaused",
    "MatchUnpaused",       "PlayerJoined",     "PlayerLeft",
    "PodiumStart",         "ReplayCreated",    "RoundStarted",
    "StatfeedEvent"};

Event Api::decode(const QByteArray &bytes) {
  const auto packet = QJsonDocument::fromJson(bytes).object();
  auto name = packet["Event"].toString();
  if (name.isEmpty())
    name = packet["event"].toString();
  static const auto canonical = [] {
    QHash<QString, QString> names;
    for (const auto &event : rawEvents)
      names.insert(event.toLower(), event);
    names.insert("replaywillend", "GoalReplayWillEnd");
    return names;
  }();
  name = canonical.value(name.toLower());
  if (name.isEmpty())
    return {};
  auto data = packet.contains("Data") ? packet["Data"] : packet["data"];
  if (data.isString()) {
    auto decoded = QJsonDocument::fromJson(data.toString().toUtf8());
    if (!decoded.isObject())
      return {};
    data = decoded.object();
  }
  if (!data.isObject())
    return {};
  return {name, data.toObject()};
}

QString Api::command(const QString &name, const QJsonObject &d) const {
  auto nonempty = [](QJsonValue v) {
    return v.isString() && !v.toString().trimmed().isEmpty();
  };
  auto positive = [](QJsonValue v) {
    return v.isDouble() && std::isfinite(v.toDouble()) && v.toDouble() >= 0;
  };
  QStringList fields;
  bool ok = false;
  if (name == "ChangePOV") {
    fields = {"Focus", "Perspective"};
    static const QRegularExpression focus("^(Ball|[0-9]+)\\z");
    static const QStringList views = {"Fly",        "SoftAttach",
                                      "HardAttach", "PlayerView",
                                      "AutoCam",    "Camera_Director"};
    ok = (!d.contains("Focus") ||
          focus.match(d["Focus"].toString()).hasMatch()) &&
         (!d.contains("Perspective") ||
          views.contains(d["Perspective"].toString()));
  } else if (name == "LoadReplay") {
    fields = {"FileName", "Path"};
    ok = (nonempty(d["FileName"]) || nonempty(d["Path"])) &&
         (!d.contains("FileName") || d["FileName"].isString()) &&
         (!d.contains("Path") || d["Path"].isString());
  } else if (name == "SeekReplay") {
    fields = {"Frame", "TimeSeconds"};
    ok = (!d.contains("Frame") || d["Frame"].toInt(-1) >= 0) &&
         (!d.contains("TimeSeconds") || positive(d["TimeSeconds"]));
  } else if (name == "SetGameSpeed") {
    fields = {"Speed"};
    ok = positive(d["Speed"]);
  } else if (name == "SetHUDVisibility" || name == "SetMatchPaused") {
    fields = {name == "SetHUDVisibility" ? "bVisible" : "bPaused"};
    ok = d[fields.first()].isBool();
  } else
    return "Unknown command";
  for (auto key : d.keys())
    if (!fields.contains(key))
      return "Unknown field: " + key;
  if (d.isEmpty() || !ok)
    return "Invalid command arguments";
  if (!transmit ||
      !transmit(QJsonDocument(QJsonObject{{"Command", name}, {"Data", d}})
                    .toJson(QJsonDocument::Compact)))
    return "Commands disabled or disconnected";
  return {};
}

bool Profile::valid(const QString &id) {
  static const QRegularExpression pattern("^[^|\\s]+\\|[^|\\s]+\\|[0-9]+\\z");
  auto parts = id.split('|');
  return pattern.match(id).hasMatch() &&
         !QStringList{"bot", "unknown", "none"}.contains(
             parts.first().toLower()) &&
         parts.at(1) != "0";
}

Profile::Profile(QString path) {
  QObject::connect(&writer, &QFutureWatcher<void>::finished, &writer,
                   [this] { saveMetadata(); });
  db = QSqlDatabase::addDatabase("QSQLITE");
  db.setDatabaseName(path);
  if (!db.open()) {
    qWarning() << db.lastError();
    return;
  }
  QSqlQuery q(db);
  q.exec("PRAGMA journal_mode=WAL");
  q.exec("PRAGMA synchronous=NORMAL");
  if (!q.exec("CREATE TABLE IF NOT EXISTS identity (slot INTEGER PRIMARY KEY, "
              "player TEXT NOT NULL, display_name TEXT)") ||
      (!db.record("identity").contains("display_name") &&
       !q.exec("ALTER TABLE identity ADD COLUMN display_name TEXT")) ||
      !q.exec("CREATE TABLE IF NOT EXISTS encounters (player TEXT, opponent "
              "TEXT, match_id TEXT, PRIMARY KEY(player,opponent,match_id)) "
              "WITHOUT ROWID") ||
      !q.exec(
          "CREATE TABLE IF NOT EXISTS last_finish (slot INTEGER PRIMARY KEY, "
          "match_id TEXT, spectating INTEGER)") ||
      !q.exec("SELECT player, display_name FROM identity WHERE slot=1")) {
    qWarning() << "Profile unavailable" << db.lastError() << q.lastError();
    return;
  }
  if (q.next()) {
    api.player = q.value(0).toString();
    lastName = q.value(1).toString();
  }
  if (q.exec("SELECT match_id,spectating FROM last_finish WHERE slot=1") &&
      q.next()) {
    api.finishedId = q.value(0).toString();
    api.finishedSpectating = q.value(1).toBool();
  }
}

Profile::~Profile() { drainMetadata(); }

void Profile::Metadata::write(QSqlDatabase connection) const {
  if (!name.isEmpty()) {
    QSqlQuery query(connection);
    query.prepare("UPDATE identity SET display_name=? WHERE slot=1 AND player=?");
    query.addBindValue(name);
    query.addBindValue(player);
    if (!query.exec())
      qWarning() << "Cannot save display name" << query.lastError();
  }
  if (!finish.isEmpty()) {
    QSqlQuery query(connection);
    query.prepare("INSERT OR REPLACE INTO last_finish VALUES(1,?,?)");
    query.addBindValue(finish);
    query.addBindValue(spectating);
    if (!query.exec())
      qWarning() << "Cannot save last match finish" << query.lastError();
  }
}

void Profile::saveMetadata() {
  // Coalesce changes while a write is outstanding. Only the latest display
  // name and match finish need to survive a restart.
  if (writer.isRunning() || (pending.name.isEmpty() && pending.finish.isEmpty()))
    return;
  const auto data = std::exchange(pending, Metadata{});
  const auto path = db.databaseName();
  if (path == ":memory:" || path.isEmpty()) {
    data.write(db);
    return;
  }
  writer.setFuture(QtConcurrent::run([path, data] {
    // Qt SQL connections and their queries belong to the creating thread.
    const auto id = QUuid::createUuid().toString();
    const auto remove = qScopeGuard([&] { QSqlDatabase::removeDatabase(id); });
    auto connection = QSqlDatabase::addDatabase("QSQLITE", id);
    connection.setDatabaseName(path);
    connection.setConnectOptions("QSQLITE_BUSY_TIMEOUT=3000");
    if (!connection.open()) {
      qWarning() << "Cannot open profile for saving" << connection.lastError();
      return;
    }
    data.write(connection);
  }));
}

void Profile::drainMetadata() {
  writer.waitForFinished();
  saveMetadata();
  writer.waitForFinished();
}

// Only the last finish is needed to recognize looping highlights on restart.
bool Profile::rememberFinish() {
  if (guid.isEmpty() || guid == api.finishedId || api.mode != "match" ||
      api.historyReplay)
    return false;
  api.finishedId = guid;
  api.finishedSpectating = api.spectating;
  pending.finish = guid;
  pending.spectating = api.spectating;
  saveMetadata();
  return true;
}

int Profile::record(const QString &other) {
  if (counts.contains(other))
    return counts[other].toInt();
  // Another instance can hold the writer lock. An uncached opponent will
  // be retried on the next snapshot, so never wait for that lock in a match.
  QSqlQuery timeout(db);
  if (!timeout.exec("PRAGMA busy_timeout") || !timeout.next())
    return -1;
  const auto previous = timeout.value(0).toInt();
  if (!timeout.exec("PRAGMA busy_timeout=0"))
    return -1;
  timeout.finish();
  const auto restore = qScopeGuard([&] {
    timeout.exec(QString("PRAGMA busy_timeout=%1").arg(previous));
  });
  QSqlQuery q(db);
  q.prepare("INSERT OR IGNORE INTO encounters VALUES(?,?,?)");
  for (auto s : {api.player, other, guid})
    q.addBindValue(s);
  if (!q.exec())
    return -1;
  q.prepare("SELECT count(*) FROM encounters WHERE player=? AND opponent=? AND "
            "match_id<>?");
  for (auto s : {api.player, other, guid})
    q.addBindValue(s);
  if (!q.exec() || !q.next())
    return -1;
  int prior = q.value(0).toInt();
  counts.insert(other, prior);
  return prior;
}

void Profile::refresh() {
  api.me = {};
  api.opponents = {};
  if (api.player.isEmpty())
    return;
  const auto players = api.state.value("Players").toArray();
  for (auto entry : players) {
    const auto p = entry.toObject();
    if (p["PrimaryId"].toString() == api.player) {
      if (!api.me.isEmpty() || p["bBot"].toBool()) {
        api.me = {};
        return;
      }
      api.me = p;
    }
  }
  // Keep the last known name in menus, without treating it as a live player.
  const auto name = api.me.value("Name").toString();
  if (!name.isEmpty() && name != lastName && !inReplay()) {
    lastName = name;
    pending.player = api.player;
    pending.name = name;
    // Finish processing this roster before starting a competing SQLite write.
    QMetaObject::invokeMethod(&writer, [this] { saveMetadata(); },
                              Qt::QueuedConnection);
  }
  int team = api.me.value("TeamNum").toInt(-1);
  if (api.historyReplay || (team != 0 && team != 1) || guid.isEmpty() ||
      api.state.value("Game").toObject().value("bReplay").toBool())
    return;
  for (auto entry : players) {
    const auto p = entry.toObject();
    auto id = p["PrimaryId"].toString();
    if (p["TeamNum"].toInt(-1) != 1 - team || id == api.player ||
        p["bBot"].toBool() || !valid(id))
      continue;
    int prior = record(id);
    if (prior >= 0)
      api.opponents.insert(id, prior);
  }
}

void Profile::observe(const QString &event, const QJsonObject &data) {
  auto incoming = data["MatchGuid"].toString();
  if (event == "MatchDestroyed" && !guid.isEmpty() && !incoming.isEmpty() &&
      incoming != guid)
    return;
  if (event == "ReplayCreated" ||
      (event == "MatchInitialized" && !incoming.isEmpty() &&
       incoming != guid) ||
      event == "MatchDestroyed" || event == "MatchCreated" ||
      event == "Disconnected") {
    api.historyReplay = event == "ReplayCreated";
    reported = Detection::Waiting;
    api.state = {};
    api.me = {};
    api.opponents = {};
    counts = {};
    guid = api.historyReplay ? incoming : QString();
    choices.clear();
  }
  if (event != "UpdateState")
    return;
  if (guid != incoming) {
    if (!guid.isEmpty() && !incoming.isEmpty()) {
      api.historyReplay = false;
      reported = Detection::Waiting;
    }
    guid = incoming;
    counts = {};
    choices.clear();
  }
  api.state = data;
  refresh();
}

QMap<QString, QString> Profile::playerChoices() const {
  QMap<QString, QString> result;
  if (inReplay())
    return {{"", "Wait until the replay ends"}};
  for (const auto &[id, name] : accounts()) {
    int row = choices.indexOf(id);
    if (row >= 0)
      result[QString::number(row + 1)] = name + " (" + id + ")";
  }
  if (result.isEmpty())
    result[""] = "Run player.list to list current accounts";
  return result;
}

bool Profile::resetHistory() {
  if (api.player.isEmpty())
    return false;
  QSqlQuery query(db);
  query.prepare("DELETE FROM encounters WHERE player=?");
  query.addBindValue(api.player);
  if (!query.exec())
    return false;
  counts = {};
  // A match in progress counts as the first encounter after the reset.
  refresh();
  return true;
}

bool Profile::resetAll() {
  // A late finish must not repopulate a reset profile.
  drainMetadata();
  if (!db.transaction())
    return false;
  QSqlQuery query(db);
  if (!query.exec("DELETE FROM last_finish") ||
      !query.exec("DELETE FROM encounters") ||
      !query.exec("DELETE FROM identity") || !db.commit()) {
    db.rollback();
    return false;
  }
  api.finishedId.clear();
  api.player.clear();
  lastName.clear();
  reported = Detection::Waiting;
  choices.clear();
  counts = {};
  refresh();
  return true;
}

QString Profile::playerStatus(bool changesOnly) {
  if (api.player.isEmpty())
    return changesOnly
               ? QString()
               : "No player selected. Run player.list in Free Play or a match.";
  const auto current =
      api.me.isEmpty() ? Detection::Missing : Detection::Detected;
  if (changesOnly && (current == reported || api.phase == "replay" ||
                      api.phase == "ended" || api.phase == "podium"))
    return {};
  if (api.historyReplay || api.mode == "replay")
    return changesOnly ? QString() : "Watching a replay.";

  // An empty or bot-only roster during loading says nothing about our account.
  if (current == Detection::Missing &&
      (api.phase == "lobby" || accounts().isEmpty()))
    return changesOnly ? QString() : "Account saved. Waiting for game data.";
  reported = current;
  if (current == Detection::Missing)
    return "Your selected account isn't in the current roster.";
  auto name = api.me.value("Name").toString().simplified();
  if (name.isEmpty())
    name = "Unnamed player";
  return "Playing as " + name + " (" + api.player.section('|', 0, 0) + ").";
}

QString Profile::console(const QString &cmd) {
  if (cmd == "player.opponents") {
    QStringList lines;
    for (auto entry : api.state["Players"].toArray()) {
      const auto p = entry.toObject();
      auto id = p["PrimaryId"].toString();
      if (api.opponents.contains(id)) {
        int count = api.opponents.value(id).toInt();
        lines << p["Name"].toString() + "\t" +
                     (count == 1
                          ? "1 previous match"
                          : QString::number(count) + " previous matches");
      }
    }
    return lines.isEmpty()
               ? "No identified opponents in this match. Check player.status."
               : lines.join("\n");
  }
  if (cmd == "player.list") {
    choices.clear();
    QStringList lines;
    if (inReplay())
      return "Wait until the replay ends.";
    for (const auto &[id, name] : accounts()) {
      choices.append(id);
      lines << QString("%1. %2  (%3)").arg(choices.size()).arg(name, id);
    }
    return lines.isEmpty()
               ? "No players detected. Enter Free Play or join a match, then "
                 "run player.list again."
               : lines.join("\n") +
                     "\nRun player.select N with your account number.";
  }
  if (cmd == "player.status")
    return playerStatus();
  QString id;
  if (cmd.startsWith("player.select ")) {
    id = choices.value(cmd.section(' ', 1).toInt() - 1);
    if (id.isEmpty())
      return "Choose a current account from player.list.";
  } else if (cmd != "player.clear")
    return "Run help to see player commands.";
  auto error = selectAccount(id);
  return error.isEmpty() ? console("player.status") : error;
}

bool Profile::inReplay() const {
  return api.historyReplay || api.phase == "replay" ||
         api.state.value("Game").toObject().value("bReplay").toBool();
}

QList<QPair<QString, QString>> Profile::accounts() const {
  QList<QPair<QString, QString>> result;
  if (inReplay())
    return result;
  QSet<QString> seen;
  for (auto entry : api.state["Players"].toArray()) {
    const auto player = entry.toObject();
    auto id = player["PrimaryId"].toString();
    // An ID shared by two rows cannot identify a single local player.
    if (seen.contains(id)) {
      result.removeIf([&](const auto &row) { return row.first == id; });
      continue;
    }
    seen.insert(id);
    if (!player["bBot"].toBool() && valid(id))
      result.append({id, player["Name"].toString()});
  }
  return result;
}

QString Profile::selectAccount(const QString &id) {
  QString name;
  if (!id.isEmpty()) {
    const auto players = accounts();
    const auto player =
        std::find_if(players.begin(), players.end(),
                     [&](const auto &entry) { return entry.first == id; });
    if (player == players.end())
      return "That account is no longer available.";
    name = player->second;
  }
  // If an older name can still land after this selection, queue the
  // selection's name behind it, even if it finishes during q.exec().
  const bool writing = writer.isRunning();
  QSqlQuery q(db);
  q.prepare("INSERT OR REPLACE INTO identity(slot,player,display_name) "
            "VALUES(1,?,?)");
  q.addBindValue(id.isEmpty() ? QStringLiteral("") : id);
  q.addBindValue(name);
  if (!q.exec())
    return "Cannot save profile.";
  pending.player = id;
  pending.name = writing ? name : QString();
  lastName = name;
  api.player = id;
  reported = Detection::Waiting;
  counts = {};
  choices.clear();
  refresh();
  return {};
}

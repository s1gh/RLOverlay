#include "bingo.h"
#include "plugin.h"
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMouseEvent>
#include <QRandomGenerator>

static QByteArray encode(const QJsonObject &value) {
  return QJsonDocument(value).toJson(QJsonDocument::Compact);
}

Bingo::Bingo() {
  write = [this](QString text) { socket.sendTextMessage(text); };
  activity.setSingleShot(true);
  connect(&activity, &QTimer::timeout, this, [this] {
    if (changed)
      changed();
  });
  impact.setSingleShot(true);
  connect(&impact, &QTimer::timeout, this, [this] {
    if (changed)
      changed();
  });
  celebration.setSingleShot(true);
  connect(&celebration, &QTimer::timeout, this, [this] {
    if (changed)
      changed();
  });
  heartbeat.setInterval(25000);
  connect(&heartbeat, &QTimer::timeout, this, [this] {
    if (waitingPong) {
      socket.abort();
      offline();
    } else {
      waitingPong = true;
      socket.ping();
    }
  });
  connect(&socket, &QWebSocket::pong, this, [this] { waitingPong = false; });
  retry.setSingleShot(true);
  deadline.setSingleShot(true);
  socket.setMaxAllowedIncomingMessageSize(65536);
  socket.setMaxAllowedIncomingFrameSize(65536);
  connect(&retry, &QTimer::timeout, this, &Bingo::connectRoom);
  connect(&deadline, &QTimer::timeout, this, [this] {
    socket.abort();
    offline();
  });
  connect(&socket, &QWebSocket::connected, this, [this] {
    waitingPong = false;
    heartbeat.start();
    write(QString::fromUtf8(encode(opening)));
  });
  connect(&socket, &QWebSocket::disconnected, this, &Bingo::offline);
  connect(&socket, &QWebSocket::errorOccurred, this, [this] {
    if (socket.state() == QAbstractSocket::UnconnectedState)
      offline();
  });
  connect(&socket, &QWebSocket::textMessageReceived, this,
          [this](QString text) {
            receive(QJsonDocument::fromJson(text.toUtf8()).object());
          });
}

Bingo::~Bingo() {
  socket.disconnect(this);
  socket.abort();
}

void Bingo::notify(QString text) {
  message = text;
  if (changed)
    changed();
}

QUrl Bingo::serverUrl(QString address) {
  address = address.trimmed();
  if (!address.contains("://"))
    address.prepend("wss://");
  QUrl url(address, QUrl::StrictMode);
  const auto host = url.host();
  const bool local =
      host == "localhost" || host == "127.0.0.1" || host == "::1";
  if (!url.isValid() || host.isEmpty() || !url.userInfo().isEmpty() ||
      url.hasQuery() || url.hasFragment() ||
      !(url.scheme() == "wss" || (local && url.scheme() == "ws")))
    return {};
  if (url.path().isEmpty() || url.path() == "/")
    url.setPath("/v1/ws");
  return url;
}

void Bingo::enter(QString address, QString name, QString mode, QString code,
                  int teamSize, QString difficulty, QString password) {
  if (active())
    return;
  url = serverUrl(address);
  if (url.isEmpty())
    return notify("Enter a hostname like bingo.example.com. "
                  "Use ws:// only for a local server.");
  name = name.trimmed();
  if (name.isEmpty() || name.size() > 24)
    return notify("Enter a display name of up to 24 characters.");
  opening = {{"name", name}};
  if (!password.isEmpty())
    opening["password"] = password;
  if (mode == "join") {
    if (code.trimmed().size() != 6) {
      opening = {};
      return notify("Enter a six-character room code.");
    }
    opening["type"] = "join";
    opening["code"] = code.trimmed().toUpper();
  } else {
    opening["type"] = "create";
    opening["mode"] = mode;
    opening["teamSize"] = teamSize;
    opening["difficulty"] = difficulty;
  }
  connectRoom();
}

void Bingo::connectRoom() {
  if (!active())
    return;
  deadline.start(12000);
  notify(player < 0 ? "Connecting…" : "Reconnecting…");
  socket.open(url);
}

void Bingo::offline() {
  activity.stop();
  heartbeat.stop();
  if (!active() || retry.isActive())
    return;
  deadline.stop();
  ready = false;
  if (player < 0) {
    opening = {};
    return notify("Could not connect. Check the server address and try again.");
  }
  retry.start(delay + QRandomGenerator::global()->bounded(500));
  delay = qMin(30000, delay * 2);
  notify("Connection lost. Reconnecting…");
}

void Bingo::leave() {
  activity.stop();
  celebration.stop();
  impact.stop();
  heartbeat.stop();
  opening = board = totals = {};
  ready = sending = false;
  player = -1;
  delay = 1000;
  sequence = 0;
  match.clear();
  account.clear();
  pending.clear();
  retry.stop();
  deadline.stop();
  socket.abort();
  notify({});
}

bool Bingo::playing() const {
  return board.value("card").toArray().size() == 25;
}

// Compare live snapshots once for both views. A resumed session supplies a new
// baseline.
void Bingo::updateActivity(const QJsonObject &next) {
  const auto before = board.value("players").toArray();
  const auto after = next.value("players").toArray();
  const auto card = next.value("card").toArray();
  if (before.size() != after.size() ||
      board.value("card") != next.value("card")) {
    activity.stop();
    return;
  }
  const bool shared = next.value("mode") == "coop";
  for (int i = 0; i < after.size(); ++i) {
    if (i == player)
      continue;
    const auto old = before.at(i).toObject(), peer = after.at(i).toObject();
    const auto name = peer.value("name").toString();
    if (old.value("connected") != peer.value("connected")) {
      noticeSquares = {};
      notice = name + (peer.value("connected").toBool() ? " reconnected"
                                                        : " disconnected");
      activity.start(3000);
      return;
    }
    const auto previous = old.value("progress").toArray(),
               progress = peer.value("progress").toArray();
    if (previous.size() != 25 || progress.size() != 25)
      continue;
    QJsonArray earned;
    for (int j = 0; j < 25; ++j) {
      const auto tile = card.at(j).toObject();
      const auto target = tile.value("target").toInt();
      if (previous.at(j).toInt() >= target && progress.at(j).toInt() < target)
        activity.stop();
      if (previous.at(j).toInt() >= target || progress.at(j).toInt() < target)
        continue;
      // Shared automatic progress cannot identify a single contributor.
      if (shared && !peer.value("claims").toArray().contains(j))
        continue;
      earned.append(j);
    }
    if (earned.isEmpty())
      continue;
    noticeSquares = earned;
    const auto tile = card.at(earned.first().toInt()).toObject();
    const auto label = tile.value("shortLabel")
                           .toString(tile.value("label").toString())
                           .replace('\n', ' ');
    notice = name + " claimed " +
             (earned.size() == 1 ? label
                                 : QString("%1 squares").arg(earned.size()));
    activity.start(next.value("mode") == "versus" ? 5000 : 2700);
    return;
  }
}

void Bingo::receive(const QJsonObject &data) {
  if (!active())
    return;
  const auto type = data.value("type").toString();
  if (type == "error") {
    const bool sentPassword = opening.contains("password");
    auto reason = data.value("error").toString().replace('_', ' ');
    if (!ready && opening.value("mode") == "solo" && reason == "invalid room")
      reason = "This server does not support Solo. Update the Bingo server.";
    if (!ready || reason == "bad sequence") {
      leave();
    } else if (sending) {
      pending.dequeue();
      sending = false;
      deadline.stop();
      flush();
    }
    if (reason == "invalid password")
      return notify(sentPassword ? "The server rejected the password."
                                 : "This server requires a password.");
    if (reason == "rate limited")
      return notify("Too many attempts. Try again in a minute.");
    return notify("Bingo · " + reason);
  }
  if (type == "session" && !ready) {
    const int seq = data.value("seq").toInt(-1);
    const int id = data.value("id").toInt(-1);
    if (id < 0 || id > 2 || seq < 0 ||
        data.value("token").toString().isEmpty() ||
        data.value("code").toString().size() != 6 ||
        (player >= 0 &&
         (player != id || data.value("code") != opening.value("code") ||
          seq < sequence || seq > sequence + int(sending)))) {
      leave();
      return notify("Invalid Bingo session.");
    }
    if (sending && seq == sequence + 1)
      pending.dequeue();
    sending = false;
    sequence = seq;
    player = id;
    const auto password = opening.value("password");
    opening = {{"type", "resume"},
               {"token", data.value("token")},
               {"code", data.value("code")}};
    if (password.isString())
      opening["password"] = password;
    return;
  }
  if (type == "ack" && sending && data.value("seq").toInt() == sequence + 1) {
    ++sequence;
    sending = false;
    deadline.stop();
    pending.dequeue();
    return flush();
  }
  if (type != "state" || player < 0 ||
      data.value("code") != opening.value("code"))
    return;
  const auto players = data.value("players").toArray();
  const auto card = data.value("card").toArray();
  if (player >= players.size() || players.size() > 3 ||
      (!card.isEmpty() && card.size() != 25))
    return;
  if (!ready)
    deadline.stop();
  if (ready && playing() && !finished() && card.size() == 25 &&
      data.value("winner").toString().isEmpty() &&
      data.value("mode") == board.value("mode"))
    updateActivity(data);
  else
    activity.stop();
  ready = true;
  delay = 1000;
  const bool firstWin =
      !finished() && !data.value("winner").toString().isEmpty();
  if (finished() && data.value("winner").toString().isEmpty()) {
    match.clear();
    account.clear();
    totals = {};
  }
  if (board.value("card") != data.value("card")) {
    detectors.clear();
    for (int i = 0; i < card.size(); ++i) {
      const auto key = card.at(i).toObject().value("detect").toString();
      if (!key.isEmpty())
        detectors.insert(key, i);
    }
  }
  board = data;
  if (!finished()) {
    celebration.stop();
    impact.stop();
  }
  if (firstWin) {
    constexpr int resultMs = 8000;
    constexpr int lossIntroMs = 480;
    const bool lost =
        (data.value("mode") == "versus" || data.value("mode") == "lockout") &&
        data.value("winner") != players.at(player).toObject().value("name");
    if (lost)
      impact.start(lossIntroMs);
    celebration.start(resultMs + (lost ? lossIntroMs : 0));
    pending.clear();
    sending = false;
    deadline.stop();
  }
  notify({});
  flush();
}

void Bingo::rematch() {
  if (canRematch())
    queue({{"type", "rematch"}, {"checked", !requestedRematch()}});
}

void Bingo::queue(QJsonObject action) {
  if (pending.size() >= 128)
    return notify("Bingo queue full. Waiting for the server.");
  pending.enqueue(action);
  flush();
}

void Bingo::flush() {
  if (!ready || sending || pending.isEmpty())
    return;
  sending = true;
  auto next = pending.head();
  next["seq"] = sequence + 1;
  deadline.start(12000);
  write(QString::fromUtf8(encode(next)));
}

void Bingo::start() {
  if (canStart())
    queue({{"type", "start"}});
}

Bingo::Action Bingo::actionFor(int index) const {
  const auto card = board.value("card").toArray();
  if (!interactive() || index < 0 || index >= card.size())
    return Action::None;
  const auto square = card.at(index).toObject();
  const auto stat = square.value("stat").toString();
  if (stat == "free")
    return Action::None;
  const auto me = board.value("players").toArray().at(player).toObject();
  if (me.value("claims").toArray().contains(index))
    return Action::Undo;
  if (board.value("owners").toObject().contains(QString::number(index)) ||
      me.value("progress").toArray().at(index).toInt() >=
          square.value("target").toInt())
    return Action::None;
  if (stat == "manual")
    return Action::Claim;
  return board.value("canCorrect").toBool() ? Action::Correct : Action::None;
}

void Bingo::mark(const QString &key) {
  const int index = detectors.value(key, -1);
  if (index >= 0 && !detected.contains(index))
    detected.append(index);
}

static bool recent(const QElapsedTimer &timer, int ms) {
  return timer.isValid() && timer.elapsed() <= ms;
}

static QString participant(const QJsonObject &player) {
  const auto id = player.value("id").toString();
  if (!id.isEmpty())
    return id;
  if (player.value("isBot").toBool() && player.contains("shortcut"))
    return "bot:" + player.value("shortcut").toVariant().toString();
  return {};
}

void Bingo::trackPlay(const Api &api, const Event &event) {
  const auto &name = event.name;
  const auto &data = event.data;
  const auto game = api.state.value("Game").toObject();
  const auto seconds = game.value("TimeSeconds").toDouble(-1);
  const bool overtime = game.value("bOvertime").toBool();
  const bool regulation = game.value("bOvertime") == false;
  const bool empty = api.me.value("Boost") == 0;
  const auto player = data.value("player").toObject();
  const bool mine = player.value("isMe").toBool();

  if (name == "RoundStarted" || name == "CountdownStarted") {
    play = {};
    history.lateGoal.invalidate();
    history.equalized.invalidate();
    history.demo.invalidate();
    if (name == "RoundStarted")
      play.kickoff.start();
  } else if (name == "PlayerDemolished") {
    const auto victim = data.value("victim").toObject();
    if (victim.value("isMe").toBool()) {
      if (recent(play.kickoff, 3000))
        mark("kickoffDemo");
      play.shotBeforeDemo = play.shot;
      play.respawnTouches = -1;
    } else if (data.value("attacker").toObject().value("isMe").toBool() &&
               victim.value("isOpponent").toBool()) {
      const auto id = participant(victim);
      if (!id.isEmpty()) {
        if (recent(history.demo, 3000) && history.victim != id)
          mark("doubleDemo");
        history.victim = id;
        history.demo.start();
      }
    }
  } else if (name == "PlayerRespawned" && mine) {
    play.respawnTouches = 0;
  } else if (name == "Shot" && mine) {
    play.shot = true;
  } else if (name == "Save" || name == "EpicSave") {
    play.saved = mine;
    play.tookRebound = false;
    play.rebound.invalidate();
    if (mine && empty)
      mark("zeroBoostSave");
    if (player.value("isOpponent").toBool())
      play.rebound.start();
  } else if (name == "BallHit") {
    // FirstTouch follows the same BallHit. Count each collision only once.
    play.directKickoff = false;
    const auto people = data.value("players").toArray();
    bool local = false, interrupted = people.isEmpty();
    for (const auto &entry : people) {
      const auto who = entry.toObject();
      if (who.value("isMe").toBool())
        local = true;
      else if (const auto id = participant(who);
               who.value("isTeammate").toBool() && !id.isEmpty())
        play.teammates.insert(id);
      else
        interrupted = true;
    }
    if (interrupted)
      play.teammates.clear();
    if (!local || people.size() != 1) {
      play.saved = false;
      play.rebound.invalidate();
      play.tookRebound = false;
    }
    if (people.isEmpty()) {
      play.shot = play.shotBeforeDemo = false;
      play.respawnTouches = -1;
    }
    if (local) {
      play.shot = play.shotBeforeDemo = false;
      if (play.respawnTouches >= 0)
        ++play.respawnTouches;
      play.tookRebound = recent(play.rebound, 3000);
      if (regulation && seconds == 0)
        play.zeroTouch.start();
    }
  } else if (name == "FirstTouch") {
    for (const auto &entry : data.value("players").toArray())
      if (entry.toObject().value("isMe").toBool())
        play.directKickoff = true;
  } else if (name == "StateUpdated" && api.phase == "live" && regulation &&
             seconds == 0 && play.zeroTouch.isValid() &&
             play.zeroTouch.elapsed() >= 500) {
    mark("keepUp");
  } else if (name == "ScoreEqualized") {
    // Score and goal packets arrive in either order.
    history.equalized.start();
    if (recent(history.lateGoal, 1000))
      mark("lateEqualizer");
  } else if (name == "GoalScored") {
    if (data.value("scorer").toObject().value("isMe").toBool()) {
      const auto duration = data.value("roundSeconds").toDouble(-1);
      if (duration >= 0 && duration <= 5)
        mark("quickGoal");
      if (regulation && seconds >= 0 && seconds < 10) {
        history.lateGoal.start();
        if (recent(history.equalized, 1000))
          mark("lateEqualizer");
        if (seconds == 0)
          mark("zeroSecondGoal");
      }
      if (overtime && seconds >= 60)
        mark("lateOtGoal");
      if (empty)
        mark("zeroBoostGoal");
      if (play.saved)
        mark("saveGoal");
      if (play.shotBeforeDemo)
        mark("postDemoGoal");
      if (play.respawnTouches == 1)
        mark("respawnGoal");
      if (play.directKickoff) {
        mark("kickoffGoal");
        if (overtime)
          mark("otKickoffGoal");
      }
      if (play.tookRebound && recent(play.rebound, 3000))
        mark("rebound");
      if (play.teammates.size() >= 2)
        mark("teamGoal");
    }
    play = {};
  }
}

// Only send card indices. Names, player IDs and event payloads stay local.
void Bingo::detectPlays(const Api &api, const QList<Event> &batch, bool won) {
  static const QHash<QString, QString> personal{{"AerialGoal", "aerial"},
                                                {"PoolShot", "poolShot"},
                                                {"LongGoal", "longGoal"},
                                                {"BackwardsGoal", "backwards"},
                                                {"MVP", "mvp"},
                                                {"EpicSave", "epicSave"}};
  for (const auto &event : batch) {
    if (!event.name.startsWith("raw."))
      trackPlay(api, event);
    const auto &data = event.data;
    auto mine = [&](const QString &key) {
      return data.value(key).toObject().value("isMe").toBool();
    };
    if (event.name == "GoalScored") {
      const double speed = data.value("ball").toObject().value("speed").toDouble();
      if (speed > 0 && speed <= 25)
        mark("slowGoal");
      if (speed > 0 && speed < 20 && mine("scorer"))
        mark("slowFinish");
      if (speed > 100 && mine("scorer"))
        mark("fastGoal");
    } else if (event.name == "FirstGoal" && mine("scorer"))
      mark("firstGoal");
    else if (event.name == "PlayerDemolished" && mine("victim"))
      mark("demolished");
    else if (event.name == "CrossbarHit" &&
             data.value("ball").toObject().value("lastTouch").toObject()
                 .value("player").toObject().value("isMe").toBool())
      mark("crossbar");
    // Keep the original spectator keys for rooms dealt by older servers.
    else if (event.name == "TurtleGoal") {
      mark("turtle");
      if (mine("player"))
        mark("myTurtle");
    } else if (event.name == "OwnGoal") {
      mark("ownGoal");
      if (mine("player"))
        mark("myOwnGoal");
    } else if (event.name == "LowFive") {
      mark("lowFive");
      if (mine("player") || mine("other"))
        mark("myLowFive");
    } else if (personal.contains(event.name) && mine("player"))
      mark(personal.value(event.name));
  }
  if (won && history.trailedByTwo)
    mark("comebackWin");
  if (won && history.lateDeficit)
    mark("lateWin");
  const int side = api.me.value("TeamNum").toInt(-1);
  if (side != 0 && side != 1)
    return;
  int us = -1, them = -1;
  for (const auto &entry :
       api.state.value("Game").toObject().value("Teams").toArray()) {
    const auto team = entry.toObject();
    const int id = team.value("TeamNum").toInt(-1);
    if (id == side)
      us = team.value("Score").toInt(-1);
    if (id == 1 - side)
      them = team.value("Score").toInt(-1);
  }
  if (us < 0 || them < 0)
    return;
  const auto game = api.state.value("Game").toObject();
  const double seconds = game.value("TimeSeconds").toDouble(-1);
  if (them > us && game.value("bOvertime") == false && seconds >= 0 &&
      seconds <= 60 && api.phase == "live")
    history.lateDeficit = true;
  if (them - us >= 2)
    history.trailedByTwo = true;
  if (history.trailedByTwo && us == them && us >= 2)
    mark("comeback");
  if (qMax(us, them) == 7 && qMin(us, them) == 1)
    mark("sevenOne");
  if (us == 7 && them == 1)
    mark("leadSevenOne");
  if (won && them == 0 && us > 0 && !history.trailedByTwo)
    mark("shutout");
}

void Bingo::observe(const Profile &profile, const QList<Event> &batch) {
  if (!playing() || !board.value("winner").toString().isEmpty())
    return;
  const auto &api = profile.api;
  bool won = false;
  for (const auto &e : batch) {
    if ((e.name == "MatchCreated" || e.name == "MatchStarted") &&
        !api.historyReplay && !api.player.isEmpty()) {
      const auto id = e.data.value("matchId").toString(profile.matchId());
      if (!id.isEmpty() && id != match) {
        match = id;
        account = api.player;
        history = {};
        play = {};
        detected = {};
        totals = {};
      }
    }
    if (e.name == "MatchResult" && e.data.value("matchId") == match)
      won = e.data.value("won").toBool();
  }
  if (match.isEmpty() || profile.matchId() != match || api.player != account ||
      api.mode != "match" || !api.onTeam || api.spectating ||
      api.historyReplay || api.phase == "replay" || api.me.isEmpty() ||
      (api.state.value("Game").toObject().value("bReplay").toBool() && !won)) {
    // A missed touch during an observation gap invalidates the sequence.
    play = {};
    return;
  }
  const auto game = api.state.value("Game").toObject();
  auto next = totals;
  if (next.isEmpty())
    next["score"] = 0;
  for (const auto key :
       {"Goals", "Assists", "Saves", "Shots", "Demos", "Score"}) {
    const auto lower = QString(key).toLower();
    const int n = api.me.value(key).toInt();
    if (n > totals.value(lower).toInt())
      next[lower] = n;
  }
  if (won)
    next["won"] = true;
  if (game.value("bOvertime").toBool())
    next["overtime"] = true;
  const auto prior = detected.size();
  if (!detectors.isEmpty())
    detectPlays(api, batch, won);
  // Count even a match that has not yet produced any personal stats.
  if (next == totals && prior == detected.size())
    return;
  totals = next;
  const auto id =
      QCryptographicHash::hash(opening.value("code").toString().toUtf8() +
                                   match.toUtf8(),
                               QCryptographicHash::Sha256)
          .toHex();
  QJsonObject action{
      {"type", "stats"}, {"match", QString::fromLatin1(id)}, {"stats", next}};
  if (!detected.isEmpty())
    action["detected"] = detected;
  if (pending.size() > int(sending) &&
      pending.back().value("match") == action.value("match"))
    pending.back() = action;
  else
    queue(action);
}

void Bingo::render(Plugin &plugin, bool animate) {
  if (!playing())
    return;
  auto payload = board;
  payload.remove("code");
  payload["me"] = player;
  payload["online"] = ready;
  payload["showActivity"] = showActivity;
  payload["claimAlerts"] = claimAlerts;
  if (showActivity && activity.isActive() &&
      (claimAlerts || noticeSquares.isEmpty())) {
    payload["notice"] = notice;
    payload["noticeSquares"] = noticeSquares;
  }
  payload["impact"] = animate && impact.isActive();
  payload["celebrating"] = animate && celebration.isActive();
  payload["launcher"] = !plugin.isWindow();
  plugin.deliver("BingoState", payload, animate);
  // Keep the whole square clickable under stripes, flags and progress bars.
  for (auto *label : plugin.findChildren<QLabel *>())
    if (label->objectName().startsWith("mark"))
      label->setAttribute(Qt::WA_TransparentForMouseEvents);
  for (int i = 0; i < 25; ++i) {
    const auto action = actionFor(i);
    if (auto *label = plugin.findChild<QLabel *>("cell" + QString::number(i))) {
      label->setProperty("square", i);
      label->installEventFilter(this);
      label->setCursor(action != Action::None ? Qt::PointingHandCursor
                                              : Qt::ArrowCursor);
      auto tip = board.value("card")
                     .toArray()
                     .at(i)
                     .toObject()
                     .value("label")
                     .toString();
      if (action == Action::Claim) {
        if (board.value("card")
                .toArray()
                .at(i)
                .toObject()
                .value("detect")
                .isString())
          tip += "\nTracked automatically when reported";
        tip += "\nLeft-click to claim";
      } else if (action == Action::Correct)
        tip += "\nMiddle-click to mark complete";
      else if (action == Action::Undo)
        tip += "\nRight-click to undo";
      label->setToolTip(tip);
    }
  }
}

bool Bingo::eventFilter(QObject *target, QEvent *event) {
  if (event->type() == QEvent::MouseButtonPress) {
    auto button = static_cast<QMouseEvent *>(event)->button();
    const int index = target->property("square").toInt();
    const auto action = actionFor(index);
    if ((button == Qt::LeftButton && action == Action::Claim) ||
        (button == Qt::MiddleButton && action == Action::Correct) ||
        (button == Qt::RightButton && action == Action::Undo)) {
      queue({{"type", "manual"}, {"index", index},
             {"checked", action != Action::Undo}});
      return true;
    }
  }
  return false;
}

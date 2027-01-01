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

void Bingo::enter(QString address, QString name, QString mode, QString code) {
  if (active())
    return;
  url = QUrl(address.trimmed(), QUrl::StrictMode);
  const auto host = url.host();
  const bool local =
      host == "localhost" || host == "127.0.0.1" || host == "::1";
  if (!url.isValid() || host.isEmpty() || !url.userInfo().isEmpty() ||
      url.hasQuery() || url.hasFragment() ||
      !(url.scheme() == "wss" || (local && url.scheme() == "ws")))
    return notify("Enter a secure wss:// server URL or a local ws:// address.");
  if (url.path().isEmpty() || url.path() == "/")
    url.setPath("/v1/ws");
  name = name.trimmed();
  if (name.isEmpty() || name.size() > 24)
    return notify("Enter a display name of up to 24 characters.");
  opening = {{"name", name}};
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

void Bingo::receive(const QJsonObject &data) {
  if (!active())
    return;
  const auto type = data.value("type").toString();
  if (type == "error") {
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
    opening = {{"type", "resume"},
               {"token", data.value("token")},
               {"code", data.value("code")}};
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
  ready = true;
  delay = 1000;
  board = data;
  if (!board.value("winner").toString().isEmpty()) {
    pending.clear();
    sending = false;
    deadline.stop();
  }
  notify({});
  flush();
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
  if (ready && host() && !playing() && pending.isEmpty())
    queue({{"type", "start"}});
}

void Bingo::claim(int index, bool mark) {
  const auto card = board.value("card").toArray();
  if (!ready || !playing() || index < 0 || index >= card.size() ||
      !board.value("winner").toString().isEmpty() ||
      card.at(index).toObject().value("stat") != "manual")
    return;
  const auto me = board.value("players").toArray().at(player).toObject();
  if (mark == me.value("claims").toArray().contains(index))
    return;
  queue({{"type", "manual"}, {"index", index}, {"checked", mark}});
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
        totals = {};
      }
    }
    if (e.name == "MatchResult" && e.data.value("matchId") == match)
      won = e.data.value("won").toBool();
  }
  if (match.isEmpty() || profile.matchId() != match || api.player != account ||
      api.mode != "match" || !api.onTeam || api.spectating ||
      api.historyReplay || api.phase == "replay" || api.me.isEmpty())
    return;
  const auto game = api.state.value("Game").toObject();
  if (game.value("bReplay").toBool() && !won)
    return;
  auto next = totals;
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
  if (next == totals)
    return;
  totals = next;
  const auto id =
      QCryptographicHash::hash(opening.value("code").toString().toUtf8() +
                                   match.toUtf8(),
                               QCryptographicHash::Sha256)
          .toHex();
  QJsonObject action{
      {"type", "stats"}, {"match", QString::fromLatin1(id)}, {"stats", next}};
  if (pending.size() > int(sending) &&
      pending.back().value("match") == action.value("match"))
    pending.back() = action;
  else
    queue(action);
}

void Bingo::render(Plugin &plugin) {
  if (!playing())
    return;
  auto payload = board;
  payload["me"] = player;
  payload["online"] = ready;
  plugin.deliver("BingoState", payload, false);
  for (int i = 0; i < 25; ++i) {
    const bool manual = board.value("card").toArray().at(i).toObject().value(
                            "stat") == "manual";
    if (auto *label = plugin.findChild<QLabel *>("cell" + QString::number(i))) {
      label->setProperty("square", i);
      label->installEventFilter(this);
      label->setCursor(manual ? Qt::PointingHandCursor : Qt::ArrowCursor);
      label->setToolTip(board.value("card")
                            .toArray()
                            .at(i)
                            .toObject()
                            .value("label")
                            .toString());
    }
  }
}

bool Bingo::eventFilter(QObject *target, QEvent *event) {
  if (event->type() == QEvent::MouseButtonPress) {
    auto button = static_cast<QMouseEvent *>(event)->button();
    if (button == Qt::LeftButton || button == Qt::RightButton) {
      claim(target->property("square").toInt(), button == Qt::LeftButton);
      return true;
    }
  }
  return false;
}

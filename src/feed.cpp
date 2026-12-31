#include "feed.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QTcpSocket>
#include <iterator>

static constexpr int staleMs = 2500;

void SnapshotRate::observe(qint64 now) {
  if (last < 0 || now - last >= staleMs) {
    start = last = now;
    intervals = 0;
    hz = 0;
    return;
  }
  last = now;
  ++intervals;
  if (now - start >= 1000) {
    hz = 1000. * intervals / (now - start);
    intervals = 0;
    start = now;
  }
}

QString SnapshotRate::description(qint64 now) const {
  if (last < 0)
    return "Waiting for game data";
  if (now - last >= staleMs)
    return QString("No updates for %1 s").arg((now - last) / 1000);
  return hz > 0 ? QString::number(hz, 'f', 1) + " Hz" : "Measuring update rate";
}

// Qt 6.9.1 calls disconnect() on the old TCP socket in open() and teardown.
// Detach its destroyed hook explicitly just before Qt discards the socket,
// avoiding the wildcard warning without filtering application diagnostics.
static void prepareSocketRelease(QWebSocket &socket) {
#if defined(Q_OS_WIN) && QT_VERSION == QT_VERSION_CHECK(6, 9, 1)
  for (auto *tcp : socket.findChildren<QTcpSocket *>(Qt::FindDirectChildrenOnly))
    QObject::disconnect(tcp, &QObject::destroyed, &socket, nullptr);
#else
  Q_UNUSED(socket)
#endif
}

Feed::~Feed() {
  socket.disconnect(this);
  prepareSocketRelease(socket);
}

#ifdef Q_OS_WIN
int HandshakeRetries::delayMs(bool upgradePending,
                              QAbstractSocket::SocketError error) {
  // Rocket League can accept TCP and close the socket during the WebSocket
  // upgrade. Limit fast retries to a brief burst, then back off.
  static constexpr int retryMs[] = {125, 125, 125, 125, 125, 125,
                                    125, 125, 250, 500, 1000};
  if (!upgradePending || error != QAbstractSocket::RemoteHostClosedError)
    earlyCloses = 0;
  else if (earlyCloses < std::ssize(retryMs))
    return retryMs[earlyCloses++];
  return 2000;
}
#endif

Feed::Progress Feed::progress() const {
  if (connected())
    return lastConnection;
  const auto &trace = connectionTrace;
  const auto elapsed = trace.clock.isValid() ? trace.clock.elapsed() : 0;
  QString detail;
  if (trace.written >= 0 && !timer.isActive())
    detail = "Waiting for the server to finish the WebSocket handshake.";
  else if (!trace.lastError.isNull()) {
    if (trace.closedDuringUpgrade)
      detail = "The local server closed the handshake. Retrying…";
    else if (trace.failure == QAbstractSocket::ConnectionRefusedError)
      detail = "No server accepted the connection. Retrying…";
    else
      detail = trace.lastError.isEmpty() ? "Connection closed. Retrying…"
                                        : "Retrying… " + trace.lastError;
  } else
    detail = "Start Rocket League with the Stats API enabled.";
  return {trace.attempts, elapsed, detail, trace.earlyCloses};
}

void Feed::live(int port) {
  socket.setProxy(QNetworkProxy::NoProxy);
  socket.setMaxAllowedIncomingMessageSize(1024 * 1024);
  socket.setMaxAllowedIncomingFrameSize(1024 * 1024);
  // Time the WebSocket opening separately from the retry delay. The first
  // write is the upgrade request, before any Stats API commands can run.
  connect(&socket, &QWebSocket::bytesWritten, this, [this](qint64 bytes) {
    auto &trace = connectionTrace;
    if (trace.attempts && trace.written < 0 && bytes > 0)
      trace.written = trace.clock.elapsed() - trace.started;
  });
  connect(&socket, &QWebSocket::errorOccurred, this,
          [this](QAbstractSocket::SocketError error) {
            auto &trace = connectionTrace;
            if (!trace.attempts)
              return;
            trace.failure = error;
            trace.closedDuringUpgrade =
                trace.written >= 0 && error == QAbstractSocket::RemoteHostClosedError;
            if (trace.closedDuringUpgrade)
              ++trace.earlyCloses;
            const auto reason = socket.errorString().simplified().left(160);
            if (reason == trace.lastError && !trace.lastError.isNull())
              return;
            trace.lastError = reason;
            qInfo() << "Stats API port" << webPort << "attempt" << trace.attempts
                    << "failed after" << trace.clock.elapsed() - trace.started
                    << "ms" << (trace.written < 0 ? "before first write"
                                                  : "after first write")
                    << error << reason;
          });
  connect(&socket, &QWebSocket::connected, this, [this] {
    auto &trace = connectionTrace;
    const auto total = trace.clock.elapsed();
    lastConnection = {trace.attempts, total, {}, trace.earlyCloses};
    if (trace.attempts > 1 || total >= 1000) {
      auto log = qInfo();
      log << "Stats API port" << webPort << "connected on attempt"
          << trace.attempts << "after" << total << "ms, final attempt"
          << total - trace.started << "ms";
      if (trace.written >= 0)
        log << "with first write at" << trace.written << "ms";
    }
    trace = {};
  });
  connect(&socket, &QWebSocket::textMessageReceived, this,
          [this](const QString &s) { receive(s.toUtf8()); });
  connect(&socket, &QWebSocket::binaryMessageReceived, this, receive);
  connect(&socket, &QWebSocket::connected, this,
          [this] { connectionChanged(true); });
  connect(&socket, &QWebSocket::stateChanged, this,
          [this](QAbstractSocket::SocketState state) {
            if (state != QAbstractSocket::UnconnectedState)
              return;
#ifdef Q_OS_WIN
            // A completed upgrade clears the trace, including the retry count.
            auto &trace = connectionTrace;
            const int delay = trace.retries.delayMs(trace.written >= 0, socket.error());
#else
            constexpr int delay = 2000;
#endif
            connectionChanged(false);
            timer.start(delay);
          });
  timer.setSingleShot(true);
  connect(&timer, &QTimer::timeout, this, [this] {
    prepareSocketRelease(socket);
    auto &trace = connectionTrace;
    if (trace.attempts == 0)
      trace.clock.start();
    ++trace.attempts;
    trace.started = trace.clock.elapsed();
    trace.written = -1;
    socket.open(QUrl(QString("ws://127.0.0.1:%1").arg(webPort)));
  });
  setPort(port);
}

void Feed::setPort(int port) {
  if (port == webPort)
    return;
  webPort = port;
  socket.abort();
  connectionTrace = {};
  timer.start(0);
}

bool Feed::transmit(const QByteArray &bytes) {
  return connected() && socket.sendTextMessage(QString::fromUtf8(bytes)) > 0;
}

bool Feed::replay(const QString &file, bool quitAtEnd) {
  input.setFileName(file);
  if (!input.open(QIODevice::ReadOnly))
    return false;
  connect(&timer, &QTimer::timeout, this, [this, quitAtEnd] {
    if (!input.atEnd()) {
      receive(input.readLine());
      return;
    }
    timer.stop();
    if (quitAtEnd)
      QTimer::singleShot(350, this, [] { QCoreApplication::exit(0); });
  });
  timer.start(16);
  return true;
}

static int demoScore(int elapsed, int side) {
  return (elapsed + 80) / (side ? 70 : 50);
}

QJsonObject Feed::sample(int tick) {
  int elapsed = tick % DemoTimeline::cycle;
  QJsonArray teams, players;
  for (int side : {0, 1}) {
    teams.append(
        QJsonObject{{"TeamNum", side}, {"Score", demoScore(elapsed, side)}});
    players.append(
        QJsonObject{{"Name", side ? "River" : "Alex"},
                    {"PrimaryId", side ? "Epic|456|0" : "Steam|123|0"},
                    {"TeamNum", side},
                    {"Shots", (elapsed + 80) / (side ? 16 : 11)}});
  }
  return {{"Game",
           QJsonObject{
               {"TimeSeconds", DemoTimeline::matchSeconds - elapsed},
               {"Teams", teams},
               {"Ball", QJsonObject{{"Speed", 45 + (elapsed * 31) % 115}}}}},
          {"MatchGuid", QString("demo-%1").arg(tick / DemoTimeline::cycle)},
          {"Players", players}};
}

static QByteArray envelope(const QString &event, const QJsonObject &data) {
  return QJsonDocument(QJsonObject{{"Event", event}, {"Data", data}})
      .toJson(QJsonDocument::Compact);
}

void Feed::demo(bool freeze) {
  receive(envelope("UpdateState", sample(0)));
  if (freeze)
    return;
  connect(&timer, &QTimer::timeout, this, [this] {
    const bool hit = timeline.advance();
    const auto state = sample(timeline.tick);
    receive(envelope("UpdateState", state));
    const auto players = state["Players"].toArray();
    const auto game = state["Game"].toObject();
    const auto speed = game["Ball"].toObject()["Speed"].toDouble();
    const int elapsed = timeline.tick % DemoTimeline::cycle;
    if (elapsed % 4 == 1)
      receive(envelope("BallHit",
                       {{"MatchGuid", state["MatchGuid"]},
                        {"Players", QJsonArray{players.at((elapsed / 4) % 2)}},
                        {"Ball", QJsonObject{{"PostHitSpeed", speed}}}}));
    // Match the score changes in sample().
    for (int side : {0, 1})
      if (demoScore(elapsed, side) > demoScore(elapsed - 1, side))
        receive(envelope("GoalScored", {{"MatchGuid", state["MatchGuid"]},
                                        {"Scorer", players.at(side)},
                                        {"GoalSpeed", speed}}));
    if (!hit)
      return;
    QJsonObject award{{"MatchGuid", state["MatchGuid"]},
                      {"EventName", "Demolish"},
                      {"MainTarget", players.first()},
                      {"SecondaryTarget", players.last()}};
    receive(envelope("StatfeedEvent", award));
  });
  timer.start(1000);
}

static QJsonObject sixPlayers(int tick, int match = 0) {
  auto state = Feed::sample(tick);
  auto players = state["Players"].toArray();
  // River is the only returning opponent in consecutive simulated matches.
  for (int n = 2; n < 6; ++n)
    players.append(
        QJsonObject{{"Name", QString("Sim%1").arg(n)},
                    {"TeamNum", n % 2},
                    {"PrimaryId", QString("Steam|%1|0").arg(800 + n + match * 10)},
                    {"Score", 100},
                    {"Goals", 0},
                    {"Assists", 0},
                    {"Shots", tick / (n + 2)},
                    {"Saves", 1},
                    {"Touches", 12}});
  state["Players"] = players;
  return state;
}

// Eight-second matches, in tenths of a second. Keep the HUD in play by
// recording the winning overtime goal before the next roster arrives.
static QList<QByteArray> motionStep(int step) {
  const int match = step / 80, tick = step % 80;
  auto state = sixPlayers(tick, match);
  const auto id = QString("demo-motion-%1").arg(match);
  state["MatchGuid"] = id;
  const int speed = 40 + tick * 2;
  const bool overtime = tick >= 60;
  QJsonArray teams;
  teams.append(QJsonObject{{"TeamNum", 0}, {"Score", int(tick >= 15) + int(tick >= 70)}});
  teams.append(QJsonObject{{"TeamNum", 1}, {"Score", int(tick >= 40)}});
  state["Game"] = QJsonObject{{"TimeSeconds", qAbs(6 - tick / 10)},
                              {"bOvertime", overtime},
                              {"Teams", teams},
                              {"Ball", QJsonObject{{"Speed", speed}}}};
  const auto players = state["Players"].toArray();
  QList<QByteArray> packets{envelope("UpdateState", state)};
  if (tick == 15 || tick == 40 || tick == 70)
    packets.append(envelope("GoalScored", {{"MatchGuid", id},
                                           {"Scorer", players.at(tick == 40 ? 1 : 0)},
                                           {"GoalSpeed", speed}}));
  if (tick > 0 && tick <= 60 && tick % 3 == 0)
    packets.append(envelope("StatfeedEvent", {{"MatchGuid", id},
                                              {"EventName", "Demolish"},
                                              {"MainTarget", players.first()},
                                              {"SecondaryTarget", players.at(1)}}));
  return packets;
}

void Feed::simulate(int hz, bool motion) {
  QList<QByteArray> samples;
  if (motion) {
    // Seed two prior encounters in the simulation's in-memory profile.
    for (int match : {0, 1})
      receive(motionStep(match * 80).first());
  } else {
    for (int i = 0; i < 60; ++i)
      samples.append(envelope("UpdateState", sixPlayers(i)));
  }
  timer.setSingleShot(true);
  timer.setTimerType(Qt::PreciseTimer);
  QElapsedTimer elapsed;
  elapsed.start();
  connect(&timer, &QTimer::timeout, this,
          [this, hz, elapsed, samples, motion, last = -1, cached = QByteArray()]() mutable {
    auto now = elapsed.elapsed();
    if (!motion) {
      receive(samples.at((now / 1000) % samples.size()));
    } else if (const int step = int(now / 100); step != last) {
      last = step;
      const auto packets = motionStep(160 + step);
      cached = packets.first();
      for (const auto &packet : packets)
        receive(packet);
    } else {
      receive(cached);
    }
    // Absolute deadlines prevent cumulative drift and catch-up bursts.
    auto next = ((now * hz / 1000 + 1) * 1000 + hz - 1) / hz;
    timer.start(int(next - now));
  });
  timer.start(0);
}

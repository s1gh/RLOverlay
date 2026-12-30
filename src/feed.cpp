#include "feed.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>

void Feed::live(int port) {
  socket.setProxy(QNetworkProxy::NoProxy);
  socket.setMaxAllowedIncomingMessageSize(1024 * 1024);
  socket.setMaxAllowedIncomingFrameSize(1024 * 1024);
  connect(&socket, &QWebSocket::textMessageReceived, this,
          [this](const QString &s) { receive(s.toUtf8()); });
  connect(&socket, &QWebSocket::binaryMessageReceived, this, receive);
  connect(&socket, &QWebSocket::connected, this,
          [this] { connectionChanged(true); });
  connect(&socket, &QWebSocket::stateChanged, this,
          [this](QAbstractSocket::SocketState state) {
            if (state == QAbstractSocket::UnconnectedState) {
              connectionChanged(false);
              timer.start(2000);
            }
          });
  timer.setSingleShot(true);
  connect(&timer, &QTimer::timeout, this, [this, port] {
    socket.open(QUrl(QString("ws://127.0.0.1:%1").arg(port)));
  });
  timer.start(0);
}

bool Feed::transmit(const QByteArray &bytes) {
  return socket.state() == QAbstractSocket::ConnectedState &&
         socket.sendTextMessage(QString::fromUtf8(bytes)) > 0;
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

QJsonObject Feed::sample(int tick) {
  int elapsed = tick % 301;
  QJsonArray teams, players;
  for (int side : {0, 1}) {
    teams.append(QJsonObject{{"TeamNum", side},
                             {"Score", (elapsed + 80) / (side ? 70 : 50)}});
    players.append(
        QJsonObject{{"Name", side ? "River" : "Alex"},
                    {"PrimaryId", side ? "Epic|456|0" : "Steam|123|0"},
                    {"TeamNum", side},
                    {"Shots", (elapsed + 80) / (side ? 16 : 11)}});
  }
  return {
      {"Game", QJsonObject{{"TimeSeconds", 300 - elapsed}, {"Teams", teams}}},
      {"MatchGuid", QString("demo-%1").arg(tick / 301)},
      {"Players", players}};
}

static QByteArray envelope(const QJsonObject &state) {
  return QJsonDocument(QJsonObject{{"Event", "UpdateState"}, {"Data", state}})
      .toJson(QJsonDocument::Compact);
}

void Feed::demo(bool freeze) {
  receive(envelope(sample(0)));
  if (freeze)
    return;
  connect(&timer, &QTimer::timeout, this, [this] {
    const bool hit = timeline.advance();
    const auto state = sample(timeline.tick);
    receive(envelope(state));
    if (!hit)
      return;
    auto players = state["Players"].toArray();
    QJsonObject award{{"MatchGuid", state["MatchGuid"]},
                      {"EventName", "Demolish"},
                      {"MainTarget", players.first()},
                      {"SecondaryTarget", players.last()}};
    receive(
        QJsonDocument(QJsonObject{{"Event", "StatfeedEvent"}, {"Data", award}})
            .toJson(QJsonDocument::Compact));
  });
  timer.start(1000);
}

void Feed::simulate(int hz) {
  // Cache a six-player packet stream. Decode it via the real socket callback.
  QList<QByteArray> samples;
  for (int i = 0; i < 60; ++i) {
    auto state = sample(i);
    auto players = state["Players"].toArray();
    for (int n = 2; n < 6; ++n)
      players.append(
          QJsonObject{{"Name", QString("Sim%1").arg(n)},
                      {"TeamNum", n % 2},
                      {"PrimaryId", QString("Steam|%1|0").arg(800 + n)},
                      {"Score", 100},
                      {"Goals", 0},
                      {"Assists", 0},
                      {"Shots", i / (n + 2)},
                      {"Saves", 1},
                      {"Touches", 12}});
    state["Players"] = players;
    samples.append(envelope(state));
  }
  timer.setSingleShot(true);
  timer.setTimerType(Qt::PreciseTimer);
  QElapsedTimer elapsed;
  elapsed.start();
  connect(&timer, &QTimer::timeout, this, [this, hz, elapsed, samples] {
    auto now = elapsed.elapsed();
    receive(samples.at((now / 1000) % samples.size()));
    // Absolute deadlines prevent cumulative drift and catch-up bursts.
    auto next = ((now * hz / 1000 + 1) * 1000 + hz - 1) / hz;
    timer.start(int(next - now));
  });
  timer.start(0);
}

#pragma once
#include <QFile>
#include <QElapsedTimer>
#include <QTimer>
#include <QWebSocket>
#include <functional>

struct DemoTimeline {
  static constexpr int matchSeconds = 300;
  static constexpr int cycle = matchSeconds + 1; // Include 0:00.
  static constexpr int hits = 20, spacing = 3;
  static constexpr int streakSeconds = (hits - 1) * spacing + 20;

  int tick = 0;
  int firstHit = 1;

  void restartStreak() {
    const int left = matchSeconds - tick % cycle;
    if (left <= streakSeconds)
      tick += left + 1;
    firstHit = tick + 1;
  }

  bool advance() {
    ++tick;
    if (tick % cycle == 0)
      firstHit = tick + 1;
    int elapsed = tick - firstHit;
    if (elapsed == 100 && matchSeconds - tick % cycle >= streakSeconds) {
      firstHit = tick;
      elapsed = 0;
    }
    return elapsed >= 0 && elapsed < hits * spacing && elapsed % spacing == 0;
  }
};

// Measure UpdateState intervals only. Match events arrive independently.
struct SnapshotRate {
  void observe(qint64 now);
  QString description(qint64 now) const;

private:
  qint64 start = -1, last = -1;
  int intervals = 0;
  double hz = 0;
};

#ifdef Q_OS_WIN
struct HandshakeRetries {
  int delayMs(bool upgradePending, QAbstractSocket::SocketError error);

private:
  int earlyCloses = 0;
};
#endif

// Each run selects one source. All sources deliver Stats API envelopes.
class Feed : public QObject {
public:
  ~Feed() override;
  std::function<void(const QByteArray &)> receive;
  std::function<void(bool)> connectionChanged;
  void live(int port);
  void setPort(int port);
  struct Progress {
    int attempt;
    qint64 elapsedMs;
    QString detail;
    int earlyCloses = 0;
  };
  Progress progress() const;
  bool connected() const {
    return socket.state() == QAbstractSocket::ConnectedState;
  }
  bool transmit(const QByteArray &bytes);
  bool replay(const QString &file, bool quitAtEnd);
  static QJsonObject sample(int tick);
  void demo(bool freeze);
  void restartDemoStreak() { timeline.restartStreak(); }
  void simulate(int hz, bool motion = false);

private:
  DemoTimeline timeline;
  QTimer timer;
  QFile input;
  QWebSocket socket;
  int webPort = 0;
  struct {
    QElapsedTimer clock;
    int attempts = 0;
#ifdef Q_OS_WIN
    HandshakeRetries retries;
#endif
    qint64 started = 0, written = -1;
    QString lastError;
    QAbstractSocket::SocketError failure = QAbstractSocket::UnknownSocketError;
    bool closedDuringUpgrade = false;
    int earlyCloses = 0;
  } connectionTrace;
  Progress lastConnection{};
};

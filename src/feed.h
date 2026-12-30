#pragma once
#include <QFile>
#include <QTimer>
#include <QWebSocket>
#include <functional>

// The demo clock advances once a second. Allow room for 20 hits (57s
// apart from first to last), the 20s countdown and the 1s hold.
struct DemoTimeline {
  int tick = 0;
  int firstHit = 1;

  void restartStreak() {
    int left = 300 - tick % 301;
    if (left < 79)
      tick += left + 1;
    firstHit = tick + 1;
  }

  bool advance() {
    ++tick;
    if (tick % 301 == 0)
      firstHit = tick + 1;
    int elapsed = tick - firstHit;
    if (elapsed == 100 && tick % 301 <= 222) {
      firstHit = tick;
      elapsed = 0;
    }
    return elapsed >= 0 && elapsed < 60 && elapsed % 3 == 0;
  }
};

// Each run selects one source. All sources deliver Stats API envelopes.
class Feed : public QObject {
public:
  ~Feed() override { socket.disconnect(this); }
  std::function<void(const QByteArray &)> receive;
  std::function<void(bool)> connectionChanged;
  void live(int port);
  bool transmit(const QByteArray &bytes);
  bool replay(const QString &file, bool quitAtEnd);
  static QJsonObject sample(int tick);
  void demo(bool freeze);
  void restartDemoStreak() { timeline.restartStreak(); }
  void simulate(int hz);

private:
  DemoTimeline timeline;
  QTimer timer;
  QFile input;
  QWebSocket socket;
};

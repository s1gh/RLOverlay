#pragma once
#include "api.h"
#include <QQueue>
#include <QTimer>
#include <QWebSocket>

class Plugin;

// One opt-in connection, scoped to the current room. Only display data goes to
// Lua.
class Bingo : public QObject {
public:
  Bingo();
  ~Bingo() override;
  void enter(QString address, QString name, QString mode, QString code);
  void leave();
  void start();
  void claim(int index, bool mark);
  void observe(const Profile &profile, const QList<Event> &batch);
  bool active() const { return !opening.isEmpty(); }
  bool playing() const;
  bool host() const { return player == 0; }
  const QJsonObject &state() const { return board; }
  QString status() const { return message; }
  void render(Plugin &plugin);
  std::function<void()> changed;

private:
  friend struct BingoTest;
  QWebSocket socket;
  std::function<void(QString)> write;
  QTimer retry, deadline, heartbeat;
  bool waitingPong = false;
  QUrl url;
  QJsonObject opening, board;
  QString message, match, account;
  QJsonObject totals;
  QQueue<QJsonObject> pending;
  int player = -1, sequence = 0, delay = 1000;
  bool ready = false, sending = false;
  void notify(QString text);
  void connectRoom();
  void offline();
  void receive(const QJsonObject &data);
  void queue(QJsonObject action);
  void flush();
  bool eventFilter(QObject *target, QEvent *event) override;
};

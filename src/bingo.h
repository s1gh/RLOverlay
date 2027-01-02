#pragma once
#include "api.h"
#include <QElapsedTimer>
#include <QJsonArray>
#include <QSet>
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
  static QUrl serverUrl(QString address);
  void enter(QString address, QString name, QString mode, QString code,
             int teamSize = 2, QString difficulty = "standard",
             QString password = {});
  void leave();
  void start();
  void rematch();
  bool showActivity = true, claimAlerts = true;
  bool supportsRematch() const {
    return finished() && (board.value("rematchVotes").isArray() ||
                          (board.value("rematchBy").isDouble() &&
                           (board.value("mode") == "versus" ||
                            board.value("mode") == "lockout")));
  }
  bool requestedRematch() const {
    if (board.value("rematchVotes").isArray())
      return board.value("rematchVotes").toArray().contains(player);
    return player >= 0 && board.value("rematchBy").toInt(-1) == player;
  }
  bool canRematch() const {
    return ready && supportsRematch() && pending.isEmpty();
  }
  void observe(const Profile &profile, const QList<Event> &batch);
  bool needsRespawns() const {
    return playing() && !finished() && detectors.contains("respawnGoal");
  }
  bool active() const { return !opening.isEmpty(); }
  bool playing() const;
  bool finished() const { return !board.value("winner").toString().isEmpty(); }
  bool interactive() const { return ready && playing() && !finished(); }
  bool won() const {
    return finished() &&
           (board.value("mode") == "coop" ||
            board.value("winner") ==
                board.value("players").toArray().at(player).toObject().value(
                    "name"));
  }
  int playerIndex() const { return player; }
  bool canStart() const {
    return ready && host() && !playing() && pending.isEmpty() &&
           board.value("players").toArray().size() >= 2;
  }
  bool host() const { return player == 0; }
  const QJsonObject &state() const { return board; }
  QString status() const { return message; }
  void render(Plugin &plugin, bool animate = true);
  std::function<void()> changed;

private:
  friend struct BingoTest;
  QWebSocket socket;
  std::function<void(QString)> write;
  QTimer retry, deadline, heartbeat, celebration, impact, activity;
  enum class Action { None, Claim, Correct, Undo };
  Action actionFor(int index) const;
  bool waitingPong = false;
  QUrl url;
  QJsonObject opening, board;
  QString message, match, account, notice;
  QJsonArray noticeSquares;
  void updateActivity(const QJsonObject &next);
  QJsonObject totals;
  QHash<QString, int> detectors;
  QJsonArray detected;
  struct Play {
    QElapsedTimer kickoff, rebound, zeroTouch;
    QSet<QString> teammates;
    int respawnTouches = -1;
    bool directKickoff = false, saved = false, shot = false;
    bool shotBeforeDemo = false, tookRebound = false;
  } play;
  struct MatchHistory {
    bool trailedByTwo = false, lateDeficit = false;
    QElapsedTimer lateGoal, equalized, demo;
    QString victim;
  } history;
  void mark(const QString &key);
  void trackPlay(const Api &api, const Event &event);
  void detectPlays(const Api &api, const QList<Event> &batch, bool won);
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

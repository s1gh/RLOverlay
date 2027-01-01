#pragma once
#include "api.h"
#include <QElapsedTimer>
#include <QJsonArray>
#include <QSet>
#include <compare>
#include <optional>

class Events {
public:
  static const QStringList &names();
  static constexpr int goalWindowMs = 100;
  void completeGoal(Event &event) const;
  static QString awardName(const QString &stat);
  static const QStringList localEvents;
  static const QStringList playerEvents;
  static QJsonObject player(const Api &api, QJsonObject ref);
  static QJsonArray players(const Api &api);
  static QJsonObject match(const Api &api);
  const QStringList &startEvents() const { return observedStarts; }
  QList<Event> updates(const Api &api, bool trackRoster = true);
  QList<Event> process(Api &api, const QString &name, const QJsonObject &data,
                       bool trackPlayers = true, bool trackRoster = true);

private:
  QList<Event> snapshot(const Api &api, bool trackPlayers, bool trackRoster);
  struct Member {
    QString id, name;
    int team;
    bool bot;
    std::strong_ordering operator<=>(const Member &) const = default;
  };
  std::optional<QList<Member>> lastRoster;
  void playerChanges(const Api &api, QList<Event> &out);
  QHash<QString, QJsonObject> previous;
  struct Recent {
    QJsonObject data;
    QElapsedTimer age;
    void set(QJsonObject value) {
      data = std::move(value);
      age.start();
    }
    bool fresh(int ms) const { return age.isValid() && age.elapsed() <= ms; }
  };
  Recent hit, shot, goal;
  bool hitUsedForShot = false;
  QHash<QString, Recent> modifiers;
  QElapsedTimer crossbar;
  QString crossbarPlayer;
  int possession = -1;
  QString guid, beforePause = "unknown";
  QStringList observedStarts;
  bool firstGoal = false, canAbandon = false;
  bool started = false, ended = false, kickoff = false, replay = false;
  bool goalReplay = false, resumeShots = false, resultSent = false;
  QList<Event> processPacket(Api &api, const QString &name,
                             const QJsonObject &data, bool trackPlayers,
                             bool trackRoster);
  void appendResult(const Api &api, QList<Event> &batch);
  bool overtime = false;
  QJsonObject score, lastMatch;
  std::optional<QJsonObject> lastOpponents;
  qint64 blueShots = 0, orangeShots = 0;
  QSet<QString> encountered;
};

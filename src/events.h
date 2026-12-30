#pragma once
#include "api.h"
#include <QJsonArray>
#include <QSet>

class Events {
public:
  static QStringList names();
  static const QStringList playerEvents;
  static QJsonObject player(const Api &api, QJsonObject ref);
  static QJsonArray players(const Api &api);
  static QJsonObject match(const Api &api);
  QList<Event> process(Api &api, const QString &name, const QJsonObject &data,
                       bool trackPlayers = true);

private:
  QList<Event> snapshot(const Api &api, bool trackPlayers);
  void playerChanges(const Api &api, QList<Event> &out);
  QHash<QString, QJsonObject> previous;
  int possession = -1;
  QString guid, beforePause = "unknown";
  bool firstGoal = false, canAbandon = false;
  bool started = false, ended = false, kickoff = false, replay = false;
  bool overtime = false;
  QJsonObject score;
  QSet<QString> encountered;
};

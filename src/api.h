#pragma once
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonObject>
#include <QSqlDatabase>
#include <functional>

struct Event {
  QString name;
  QJsonObject data;
};

struct Api {
  QJsonObject state, me, opponents, display;
  QJsonArray recentGoals;
  QString player, phase = "none", mode = "unknown";
  bool historyReplay = false;
  bool spectating = false, onTeam = false;
  bool inferredZeroBoost = false; // Only for normalized local player data.
  QString finishedId;
  bool finishedSpectating = false;
  std::function<bool(const QByteArray &)> transmit;
  QString command(const QString &name, const QJsonObject &data) const;
  static const QStringList rawEvents;
  static Event decode(const QByteArray &bytes);
};

class Profile {
public:
  explicit Profile(QString path);
  ~Profile();
  Api api;
  void observe(const QString &event, const QJsonObject &data);
  QString matchId() const { return guid; }
  bool rememberFinish();
  bool resetHistory();
  bool resetAll();
  QString console(const QString &cmd);
  QString playerName() const { return lastName; }
  QString playerStatus(bool changesOnly = false);
  bool inReplay() const;
  QList<QPair<QString, QString>> accounts() const;
  QString selectAccount(const QString &id);
  QMap<QString, QString> playerChoices() const;
  static bool valid(const QString &id);

private:
  enum class Detection { Waiting, Detected, Missing };
  Detection reported = Detection::Waiting;
  QSqlDatabase db;
  struct Metadata {
    QString player, name, finish;
    bool spectating = false;
    void write(QSqlDatabase connection) const;
  } pending;
  QFutureWatcher<void> writer;
  void saveMetadata();
  void drainMetadata();
  QStringList choices;
  QString guid, lastName;
  QJsonObject counts;
  void refresh();
  int record(const QString &other);
};

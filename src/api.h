#pragma once
#include <QJsonObject>
#include <QSqlDatabase>
#include <functional>

struct Event {
  QString name;
  QJsonObject data;
};

struct Api {
  QJsonObject state, me, opponents, display;
  QString player, phase = "none";
  bool historyReplay = false;
  std::function<bool(const QByteArray &)> transmit;
  QString command(const QString &name, const QJsonObject &data) const;
  static const QStringList rawEvents;
  static Event decode(const QByteArray &bytes);
};

class Profile {
public:
  explicit Profile(QString path);
  Api api;
  void observe(const QString &event, const QJsonObject &data);
  bool resetHistory();
  bool resetAll();
  QString console(const QString &cmd);
  QMap<QString, QString> playerChoices() const;
  static bool valid(const QString &id);

private:
  QSqlDatabase db;
  QStringList choices;
  QString guid;
  QJsonObject counts;
  void refresh();
  int record(const QString &other);
};

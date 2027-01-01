#pragma once
#include "api.h"
#include <QElapsedTimer>
#include <QFile>

// Optional developer trace. Only allowlisted fields leave the process.
class EventTrace {
public:
  bool start(const QString &path, const QString &source);
  void record(const QString &name, const QJsonObject &data,
              const QList<Event> &batch, const Api &api);
  bool finish();

private:
  QFile file;
  QElapsedTimer clock;
  QByteArray salt;
  QJsonObject lastTouches;
  QString lastGuid;
  QString playerKey(const QJsonObject &player) const;
  void addDetails(QJsonObject &row, const QString &name,
                  const QJsonObject &data, const Api &api) const;
  bool failed = false;
  QString token(const QByteArray &bytes) const;
  void write(const QJsonObject &row);
};

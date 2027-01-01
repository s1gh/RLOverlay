#pragma once
#include <QStringList>

namespace GameSetup {
struct Target {
  QString launcher;
  QString file;
};

QList<Target> detect(const QString &home, const QString &config,
                     const QString &data);
QList<Target> detectWindows(const QStringList &steamRoots,
                            const QString &programData,
                            const QString &programFiles);
QString configFile(const QString &folder);

struct Plan {
  QString file, error;
  QByteArray original, updated, backupBytes;
  int webPort = 49124;
  double rate = 0;
  bool ready = false;
  bool canRestore = false;
};

Plan inspect(const QString &file, int port);
QString apply(const Plan &plan);
QString restore(const Plan &plan);
} // namespace GameSetup

#pragma once
#include <QByteArray>
#include <QMap>
#include <QString>

struct PluginPackage {
  static constexpr int maxSize = 8 * 1024 * 1024;
  QString id, version;
  static bool validId(const QString &id);
  static bool validVersion(const QString &version);
  static QString pack(const QString &directory, const QString &output);
  QString read(const QByteArray &archive);
  QString extract(const QString &directory) const;

private:
  QMap<QByteArray, QByteArray> files;
  QByteArray zip() const;
  QString validate();
};

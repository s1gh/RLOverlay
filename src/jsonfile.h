#pragma once
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

// Prefer an existing new key when upgrading bundled widget preferences.
inline void renameBundledWidgets(QJsonObject &entries) {
  auto rename = [&](const QString &from, const QString &to) {
    if (entries.contains(from) && !entries.contains(to))
      entries.insert(to, entries.take(from));
  };
  rename("encounters", "rivals");
  rename("pressure", "shots");
  rename("score", "scoreboard");
}

inline bool saveJson(const QString &path, const QJsonObject &data) {
  if (!QDir().mkpath(QFileInfo(path).absolutePath()))
    return false;
  QSaveFile file(path);
  const auto bytes = QJsonDocument(data).toJson();
  return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() &&
         file.commit();
}

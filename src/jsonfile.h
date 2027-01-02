#pragma once
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

inline bool stageJson(QSaveFile &file, const QJsonObject &data) {
  if (!QDir().mkpath(QFileInfo(file.fileName()).absolutePath()))
    return false;
  const auto bytes = QJsonDocument(data).toJson();
  return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

inline bool saveJson(const QString &path, const QJsonObject &data) {
  QSaveFile file(path);
  return stageJson(file, data) && file.commit();
}

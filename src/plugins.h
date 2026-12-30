#pragma once
#include "plugin.h"
#include <QDir>
#include <memory>
#include <optional>
#include <vector>

class Plugins {
public:
  Plugins(QDir root, QString file, Api &api, Motion &motion,
          QStringList allowed);
  ~Plugins();
  std::vector<std::unique_ptr<Plugin>> active;
  QString load(QString id = {}, std::optional<bool> enable = {},
               bool clearStorage = false);
  bool resetAll();
  QString preview(const QString &id);
  QMap<QString, QString> arguments(const QStringList &words);
  QString execute(const QString &line);
  QMap<QString, QString> commands() const;
  std::function<void()> changed;
  std::function<void(QString)> warning;

private:
  QDir root;
  QString file;
  Api &api;
  Motion &motion;
  QStringList allowed;
  QJsonObject document, saved;
  QTimer timer;
  bool valid = true, dirty = false;
  void scheduleSave();
  Plugin *find(const QString &id) const;
  bool save();
  bool commit(const QString &id, const QJsonObject &config);
};

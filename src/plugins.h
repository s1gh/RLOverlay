#pragma once
#include "plugin.h"
#include <QDir>
#include <QFutureWatcher>
#include <QMutex>
#include <QTemporaryDir>
#include <memory>
#include <optional>
#include <vector>

class Plugins {
public:
  Plugins(QDir directory, QString configPath, Api &game, Motion &animator,
          QStringList trustedPlugins, QString packageDir = {});
  ~Plugins();
  std::vector<std::unique_ptr<Plugin>> active;
  QStringList installedIds() const;
  struct Info {
    QString title, description;
    bool requiresPlayer = false;
    QString error, version;
  };
  QMap<QString, Info> catalog() const;
  const QString &storePath() const { return store; }
  QString path(const QString &id) const;
  QString install(const QByteArray &bytes, const QString &reviewedId = {},
                  const QString &reviewedVersion = {});
  bool isBundled(const QString &id) const;
  bool isPackage(const QString &id) const { return packages.contains(id); }
  QString uninstall(const QString &id);
  Plugin *find(const QString &id) const;
  QJsonObject storageFor(const QString &id) const;
  std::unique_ptr<Plugin> makePreview(const QString &id, Api &sample,
                                      Motion &animator,
                                      QWidget *parent = nullptr) const;
  QString setOption(const QString &id, const QString &key, const QString &text);
  void setDefaultOpacity(int percent);
  int defaultOpacity(const QString &id) const;
  int opacity(const QString &id) const;
  bool hasOpacityOverride(const QString &id) const;
  QString saveOpacity(const QString &id, int percent);
  QString saveVisibility(const QString &id, const QJsonObject &overrides,
                         bool resetOpacity = false);
  QString resetOptions(const QString &id);
  QString load(QString id = {}, std::optional<bool> enable = {},
               bool clearStorage = false);
  bool resetAll();
  void resetMatch();
  QString preview(const QString &id);
  QMap<QString, QString> arguments(const QStringList &words);
  QString execute(const QString &line);
  QMap<QString, QString> commands() const;
  std::function<void()> changed;
  std::function<void()> visibilityChanged;
  std::function<void(QString)> warning;
  PluginLog logger;

private:
  QDir root;
  QString store, configKey;
  QMap<QString, std::shared_ptr<QTemporaryDir>> packages;
  QString loadImpl(QString id, std::optional<bool> enable, bool clearStorage,
                   std::function<bool()> publish);
  QString stage(const QByteArray &bytes, const QString &expectedId,
                bool startup, const QString &reviewedVersion = {});
  QString file;
  Api &api;
  Motion &motion;
  QStringList allowed;
  QJsonObject document, saved;
  int widgetOpacity = 95;
  QMap<QString, QString> persistenceOptions, failures;
  bool started = false;
  QMap<QString, PluginMemory> inactiveMemory;
  QJsonObject persistentConfig(QJsonObject config) const;
  void collectStorage();
  QJsonObject snapshot(const QJsonObject &config) const;
  bool writeConfig(const QJsonObject &config);
  // Serialize only the final atomic replacement, not staging the JSON.
  struct Publication {
    QMutex mutex;
    bool superseded = false;
  } publication;
  bool publishConfig(const QJsonObject &data);
  QFutureWatcher<bool> writer;
  bool writing = false;
  void finishWrite();
  QTimer timer;
  bool valid = true, dirty = false;
  void scheduleSave();
  QString saveSettings(Plugin &plugin, const QJsonObject &settings,
                       bool resetVisibility = false);
  bool save();
  bool commit(const QString &id, const QJsonObject &config);
};

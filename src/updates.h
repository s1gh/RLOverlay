#pragma once
#include <QDateTime>
#include <QMap>
#include <QObject>
#include <QUrl>
#include <functional>
#include <memory>

class Plugins;
class QNetworkAccessManager;
class QProcess;

struct Release {
  QString id, version, repository, filename, sha256;
  QUrl url;
  QString notes;
  QString tag() const;
  bool newerThan(const QString &current) const;
};

class Updates final : public QObject {
public:
  explicit Updates(Plugins &plugins);
  Updates(Plugins &plugins, std::unique_ptr<QNetworkAccessManager> client,
          QString dataDirectory, QString binaryDirectory);
  ~Updates() override;
  void check();
  void start();
  void download(Release release);
  void installApp();
  bool busy() const { return pending > 0; }
  bool automatic() const;
  void setAutomatic(bool enabled);
  int count() const;
  QString status, ready, appIssue, registryIssue, actionIssue;
  QDateTime lastCheck;
  bool checking = false;
  Release app;
  // Identifies the row receiving download, installation or retry feedback.
  Release action;
  QMap<QString, Release> registry;
  std::function<void(bool)> changed;
  std::function<bool(QProcess &)> launch;
  static QString parseCatalog(const QByteArray &json,
                              QMap<QString, Release> &result);
  static QString parseApp(const QByteArray &json, const QString &platform,
                          Release &result);
  static QString checkPluginRelease(const QByteArray &json,
                                    const Release &release);
  static QString replaceImage(const QString &path, const QByteArray &bytes,
                              const Release &release,
                              std::function<bool()> launch);
  static bool verified(const QByteArray &bytes, const Release &release);
  static QString platform();

private:
  Plugins &plugins;
  int pending = 0;
  std::unique_ptr<QNetworkAccessManager> network;
  const QString dataDir, binDir;
  using Callback = std::function<void(QByteArray, QString)>;
  void get(QUrl url, int limit, Callback callback, int redirects = 0);
  void complete();
};

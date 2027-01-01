#include "updates.h"
#include "package.h"
#include "plugins.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFileDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QVersionNumber>

namespace {
const QString official = "s1gh/RLOverlay";
const QString registryUrl = "https://raw.githubusercontent.com/s1gh/RLOverlay/"
                            "main/registry/plugins.json";
const QString latestUrl =
    "https://api.github.com/repos/s1gh/RLOverlay/releases/latest";
const QString noRelease = "No stable release published yet.";
constexpr int maxApp = 256 * 1024 * 1024;
bool validHash(const QString &s) {
  static const QRegularExpression sha(R"(\A[a-f0-9]{64}\z)");
  return sha.match(s).hasMatch();
}

QUrl downloadUrl(const QString &repo, const QString &tag, const QString &name) {
  return QUrl("https://github.com/" + repo + "/releases/download/" + tag + "/" +
              name);
}
} // namespace

QString Release::tag() const {
  return (repository == official && !id.isEmpty() ? "plugin-" + id + "-"
                                                  : QString()) +
         "v" + version;
}

bool Release::newerThan(const QString &current) const {
  return PluginPackage::validVersion(version) &&
         (current.isEmpty() || (PluginPackage::validVersion(current) &&
                                QVersionNumber::fromString(version) >
                                    QVersionNumber::fromString(current)));
}

QString Updates::platform() {
#ifdef Q_OS_WIN
  return "windows";
#else
  // An inherited APPIMAGE variable alone must never select an update target.
  const auto mount = qEnvironmentVariable("APPDIR");
  if (!mount.isEmpty() &&
      QDir(mount + "/usr/bin") ==
          QDir(QCoreApplication::applicationDirPath()) &&
      QFileInfo::exists(mount + "/AppRun"))
    return "appimage";
  return QCoreApplication::applicationDirPath() == "/usr/bin" ? "arch"
                                                              : "linux";
#endif
}

QString Updates::parseCatalog(const QByteArray &json,
                              QMap<QString, Release> &result) {
  const auto doc = QJsonDocument::fromJson(json).object();
  if (doc["schema"].toInt() != 1 || !doc["plugins"].isArray() ||
      doc["plugins"].toArray().size() > 500)
    return "Invalid plugin registry";
  static const QRegularExpression repo(
      R"(\A[a-zA-Z0-9-]{1,39}/[a-zA-Z0-9_-][a-zA-Z0-9._-]{0,99}\z)");
  QMap<QString, Release> checked;
  QSet<QString> seen;
  for (auto value : doc["plugins"].toArray()) {
    const auto item = value.toObject();
    Release r;
    r.id = item["id"].toString();
    r.version = item["version"].toString();
    r.repository = item["repository"].toString();
    r.sha256 = item["sha256"].toString();
    if (!PluginPackage::validId(r.id) ||
        !PluginPackage::validVersion(r.version) || !validHash(r.sha256) ||
        !repo.match(r.repository).hasMatch() || seen.contains(r.id) ||
        item["api"].toInt() < 1)
      return "Invalid plugin entry";
    seen.insert(r.id);
    if (item["api"].toInt() != 1)
      continue;
    if (item.contains("minCore")) {
      const auto minimum = item["minCore"].toString();
      if (!PluginPackage::validVersion(minimum))
        return "Invalid minimum Core version";
      if (QVersionNumber::fromString(QCoreApplication::applicationVersion()) <
          QVersionNumber::fromString(minimum))
        continue;
    }
    r.filename = r.id + ".rlplugin";
    r.url = downloadUrl(r.repository, r.tag(), r.filename);
    checked.insert(r.id, r);
  }
  result = checked;
  return {};
}

// Only advertise releases that still match the registry review. A newer
// upstream release stays invisible until the maintainer approves its hash.
QString Updates::checkPluginRelease(const QByteArray &json, const Release &r) {
  const auto doc = QJsonDocument::fromJson(json).object();
  if (doc["tag_name"].toString() != r.tag() || doc["draft"].toBool() ||
      (doc["prerelease"].toBool() && r.repository != official))
    return "Unexpected release tag or state";
  for (const auto &value : doc["assets"].toArray()) {
    const auto asset = value.toObject();
    if (asset["name"].toString() == r.filename)
      return validHash(r.sha256) &&
                     asset["digest"].toString() == "sha256:" + r.sha256
                 ? QString()
                 : "Release differs from the reviewed package";
  }
  return "Release package missing";
}

QString Updates::parseApp(const QByteArray &json, const QString &platform,
                          Release &result) {
  const auto doc = QJsonDocument::fromJson(json).object();
  const auto tag = doc["tag_name"].toString();
  Release r;
  r.version = tag.mid(1);
  if (!tag.startsWith('v') || !PluginPackage::validVersion(r.version) ||
      doc["prerelease"].toBool() || doc["draft"].toBool())
    return "Invalid stable release";
  r.repository = official;
  r.filename = platform == "windows"    ? "RLOverlay-Setup-x64.exe"
               : platform == "appimage" ? "RLOverlay-x86_64.AppImage"
               : platform == "arch"
                   ? "rloverlay-" + r.version + "-1-x86_64.pkg.tar.zst"
                   : "RLOverlay-Linux-x86_64.tar.gz";
  r.url = downloadUrl(official, tag, r.filename);
  for (auto value : doc["assets"].toArray()) {
    const auto a = value.toObject();
    if (a["name"].toString() != r.filename ||
        a["state"].toString("uploaded") != "uploaded")
      continue;
    auto digest = a["digest"].toString();
    if (!digest.startsWith("sha256:") || !validHash(digest.mid(7)))
      return "Missing release checksum";
    r.sha256 = digest.mid(7);
    r.notes = doc["body"].toString().left(4096);
    result = r;
    return {};
  }
  // CI may still be publishing the package for this platform.
  result = {};
  return {};
}

bool Updates::verified(const QByteArray &bytes, const Release &r) {
  return !bytes.isEmpty() && validHash(r.sha256) &&
         QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() ==
             r.sha256.toLatin1();
}

Updates::Updates(Plugins &manager)
    : Updates(manager, nullptr,
              QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation),
              QCoreApplication::applicationDirPath()) {}
Updates::Updates(Plugins &manager,
                 std::unique_ptr<QNetworkAccessManager> client,
                 QString dataDirectory, QString binaryDirectory)
    : launch([](QProcess &process) { return process.startDetached(); }),
      plugins(manager), network(std::move(client)),
      dataDir(std::move(dataDirectory)), binDir(std::move(binaryDirectory)) {}
Updates::~Updates() = default;

bool Updates::automatic() const {
  return QSettings("RLOverlay", "RLOverlay")
      .value("updates/automatic", true)
      .toBool();
}
void Updates::setAutomatic(bool enabled) {
  QSettings("RLOverlay", "RLOverlay").setValue("updates/automatic", enabled);
}

void Updates::start() {
  auto *timer = new QTimer(this);
  auto checkIfEnabled = [this] {
    if (automatic())
      check();
  };
  connect(timer, &QTimer::timeout, this, checkIfEnabled);
  timer->start(12 * 60 * 60 * 1000);
  QTimer::singleShot(4000, this, checkIfEnabled);
}

// Only follow release redirects to GitHub's HTTPS asset hosts. No arbitrary
// URLs, auth tokens or installation paths are accepted from plugin manifests.
void Updates::get(QUrl url, int limit, Callback callback, int redirects) {
  static const QStringList hosts{
      "api.github.com", "raw.githubusercontent.com", "github.com",
      "release-assets.githubusercontent.com", "objects.githubusercontent.com"};
  if (redirects > 4 || url.scheme() != "https" || !hosts.contains(url.host()) ||
      !url.userInfo().isEmpty() || url.port(443) != 443) {
    callback({}, "Unexpected download redirect");
    return;
  }
  if (!network)
    network = std::make_unique<QNetworkAccessManager>();
  QNetworkRequest request(url);
  request.setRawHeader("User-Agent",
                       "RLOverlay/" +
                           QCoreApplication::applicationVersion().toLatin1());
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                       QNetworkRequest::ManualRedirectPolicy);
  request.setTransferTimeout(30000);
  auto *reply = network->get(request);
  reply->setReadBufferSize(256 * 1024);
  QTimer::singleShot(180000, reply, [reply] {
    if (reply->isRunning())
      reply->abort();
  });
  auto bytes = std::make_shared<QByteArray>();
  connect(reply, &QIODevice::readyRead, this, [reply, bytes, limit] {
    bytes->append(reply->readAll());
    if (bytes->size() > limit)
      reply->abort();
  });
  connect(
      reply, &QNetworkReply::finished, this,
      [this, reply, bytes, limit, callback, redirects] {
        reply->deleteLater();
        const auto redirect =
            reply->attribute(QNetworkRequest::RedirectionTargetAttribute)
                .toUrl();
        if (bytes->size() > limit)
          callback({}, "Download too large");
        else if (reply->error() != QNetworkReply::NoError) {
          // Qt's raw network errors include the full URL and server text.
          const auto code =
              reply->attribute(QNetworkRequest::HttpStatusCodeAttribute)
                  .toInt();
          const auto url = reply->url().toString();
          if (code == 404)
            callback({}, url == latestUrl     ? noRelease
                         : url == registryUrl ? "Plugin registry unavailable."
                                              : "Release file unavailable.");
          else if (code == 403 || code == 429)
            callback({}, "GitHub limited this request. Try again later.");
          else if (reply->error() == QNetworkReply::SslHandshakeFailedError)
            callback({}, "Could not verify the connection to GitHub.");
          else if (code >= 500)
            callback({}, "GitHub is temporarily unavailable.");
          else if (reply->error() == QNetworkReply::TimeoutError ||
                   reply->error() == QNetworkReply::OperationCanceledError)
            callback({}, "The GitHub request timed out.");
          else
            callback({}, "Could not reach GitHub.");
        } else if (!redirect.isEmpty())
          get(reply->url().resolved(redirect), limit, callback, redirects + 1);
        else if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute)
                     .toInt() != 200)
          callback({}, "Unexpected HTTP response");
        else
          callback(std::move(*bytes), {});
      });
}

int Updates::count() const {
  if (checking)
    return 0;
  int n = app.newerThan(QCoreApplication::applicationVersion());
  if (plugins.storePath().isEmpty())
    return n;
  if (!registry.isEmpty()) {
    const auto installed = plugins.catalog();
    for (const auto &r : registry)
      if (installed.contains(r.id) &&
          r.newerThan(installed.value(r.id).version))
        ++n;
  }
  return n;
}

void Updates::complete() {
  if (--pending)
    return;
  checking = false;
  lastCheck = QDateTime::currentDateTime();
  const int n = count();
  status = n == 1 ? "One update available"
           : n    ? QString("%1 updates available").arg(n)
           : !appIssue.isEmpty() && !registryIssue.isEmpty()
               ? "Couldn't check for updates"
           : !appIssue.isEmpty() || !registryIssue.isEmpty()
               ? "Some checks failed"
           : app.version.isEmpty() ? "No updates available"
               : "You're up to date";
  if (changed)
    changed(n > 0);
}

void Updates::check() {
  if (busy())
    return;
  checking = true;
  action = {};
  actionIssue.clear();
  appIssue.clear();
  registryIssue.clear();
  pending = 2;
  status = "Checking GitHub...";
  if (changed)
    changed(false);
  get(QUrl(latestUrl), 1024 * 1024, [this](QByteArray bytes, QString error) {
    Release latest;
    // GitHub returns 404 until the first stable release. Plugin releases
    // can already be available during this period.
    if (error == noRelease)
      error.clear();
    else if (error.isEmpty())
      error = parseApp(bytes, platform(), latest);
    if (latest.version != app.version || latest.sha256 != app.sha256)
      ready.clear();
    app = latest;
    appIssue = error;
    complete();
  });
  get(QUrl(registryUrl), 512 * 1024, [this](QByteArray bytes, QString error) {
    registry.clear();
    QMap<QString, Release> catalog;
    if (error.isEmpty())
      error = parseCatalog(bytes, catalog);
    registryIssue = error;
    const auto installed = plugins.catalog();
    for (const auto &r : catalog) {
      if (plugins.isBundled(r.id) && r.repository != official)
        continue;
      // Avoid an API request for every item in a large registry.
      if (!installed.contains(r.id) ||
          !r.newerThan(installed.value(r.id).version)) {
        registry.insert(r.id, r);
        continue;
      }
      ++pending;
      const auto url = QUrl("https://api.github.com/repos/" + r.repository +
                            "/releases/tags/" + r.tag());
      get(url, 1024 * 1024, [this, r](QByteArray data, QString e) {
        if (e.isEmpty())
          e = checkPluginRelease(data, r);
        if (e.isEmpty()) {
          auto release = r;
          release.notes =
              QJsonDocument::fromJson(data).object()["body"].toString().left(
                  4096);
          registry.insert(r.id, release);
        } else if (registryIssue.isEmpty())
          registryIssue = r.id + " — " + e;
        complete();
      });
    }
    complete();
  });
}

void Updates::download(Release r) {
  if (busy())
    return;
  pending = 1;
  actionIssue.clear();
  action = r;
  status = "Downloading " + r.filename + "...";
  if (changed)
    changed(false);
  get(r.url, r.id.isEmpty() ? maxApp : PluginPackage::maxSize,
      [this, r](QByteArray bytes, QString error) {
        if (error.isEmpty() && !verified(bytes, r))
          error = "Checksum mismatch. Download rejected.";
        if (error.isEmpty() && !r.id.isEmpty())
          error = plugins.install(bytes, r.id, r.version);
        else if (error.isEmpty()) {
          const auto dir = dataDir + "/updates/" + r.version;
          QSaveFile file(dir + "/" + r.filename);
          if (!QDir().mkpath(dir) || !file.open(QIODevice::WriteOnly) ||
              file.write(bytes) != bytes.size() || !file.commit())
            error = "Could not save the update.";
          else
            ready = file.fileName();
        }
        pending = 0;
        if (error.isEmpty() && r.id.isEmpty())
          return installApp();
        actionIssue = error;
        status = !error.isEmpty() ? "Download or installation failed"
                                  : "Installed " + r.id + " " + r.version;
        if (changed)
          changed(false);
      });
}

QString Updates::replaceImage(const QString &path, const QByteArray &bytes,
                              const Release &release,
                              std::function<bool()> launch) {
  const QFileInfo target(path);
  auto image = [](const QByteArray &data) {
    return data.startsWith("\x7f"
                           "ELF") &&
           data.mid(8, 3) == "AI\x02";
  };
  if (!verified(bytes, release) || !image(bytes))
    return "Invalid AppImage download";
  if (!target.isAbsolute() || !target.isFile() || target.isSymLink())
    return "Could not locate the running AppImage";
  QLockFile lock(path + ".update.lock");
  if (!lock.tryLock())
    return "AppImage folder is read-only or another update is running";
  QFile old(path);
  if (!old.open(QIODevice::ReadOnly) || !image(old.read(11)) || !old.seek(0))
    return "Current file is not an AppImage";
  // Keep one uniquely named backup per successful upgrade. Never overwrite a
  // user's existing backup or truncate the mounted executable in place.
  QTemporaryFile backup(path + ".previous-XXXXXX");
  if (!backup.open() || backup.fileName().isEmpty())
    return backup.errorString();
  auto copy = [](QFile &from, QFileDevice &to) {
    while (!from.atEnd()) {
      auto chunk = from.read(1024 * 1024);
      if (chunk.isEmpty() || to.write(chunk) != chunk.size())
        return false;
    }
    return from.error() == QFile::NoError && to.flush();
  };
  const auto executable =
      QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;
  if (!copy(old, backup) || !backup.setPermissions(executable))
    return "Could not back up the old AppImage";
  old.close();
  QSaveFile next(path);
  if (!next.open(QIODevice::WriteOnly) || next.write(bytes) != bytes.size() ||
      !next.setPermissions(executable) || !next.commit())
    return "Could not replace the AppImage";
  backup.setAutoRemove(false);
  if (launch())
    return {};
  QSaveFile restore(path);
  if (!backup.seek(0) || !restore.open(QIODevice::WriteOnly) ||
      !copy(backup, restore) || !restore.setPermissions(executable) ||
      !restore.commit())
    return "Launch failed. Restore " + backup.fileName();
  backup.setAutoRemove(true);
  return "Launch failed. Restored the previous AppImage.";
}

void Updates::installApp() {
  if (busy() || ready.isEmpty() ||
      !app.newerThan(QCoreApplication::applicationVersion()))
    return;
  const auto kind = platform();
  action = app;
  actionIssue.clear();
  QString parent;
  if (kind == "linux") {
    const QDir bin(binDir);
    if (bin.exists("../rloverlay"))
      parent = QDir::cleanPath(bin.absoluteFilePath("../.."));
    if (parent.isEmpty() || !QFileInfo(parent).isWritable())
      parent = QFileDialog::getExistingDirectory(
          nullptr, "Install portable RLOverlay in a new subdirectory");
    if (parent.isEmpty() || busy()) {
      status = "Installation canceled.";
      if (changed)
        changed(false);
      return;
    }
  }
  auto finish = [this](const QString &error) {
    pending = 0;
    actionIssue = error;
    status = "Installation failed";
    if (changed)
      changed(false);
  };
  // Also verify retries from disk, since the downloaded file can change.
  QFile file(ready);
  const auto bytes =
      file.open(QIODevice::ReadOnly) ? file.read(maxApp + 1) : QByteArray();
  if (!verified(bytes, app)) {
    ready.clear();
    return finish("Update verification failed. Download it again.");
  }
  file.close();
  if (kind == "appimage") {
    const auto path = qEnvironmentVariable("APPIMAGE");
    const auto error = replaceImage(path, bytes, app, [this, path] {
      QProcess process;
      auto env = QProcessEnvironment::systemEnvironment();
      for (const auto key : {"APPIMAGE", "APPDIR", "ARGV0", "OWD",
                             "QT_PLUGIN_PATH", "LD_LIBRARY_PATH"})
        env.remove(key);
      process.setProcessEnvironment(env);
      process.setProgram(path);
      return launch(process);
    });
    if (!error.isEmpty())
      return finish(error);
    QFile::remove(ready);
    QCoreApplication::quit();
    return;
  }
  if (kind != "linux") {
    QProcess installer;
    if (kind == "windows") {
      installer.setProgram(ready);
      if (QFileInfo::exists(binDir + "/unins000.exe"))
        installer.setArguments({"/SP-", "/SILENT", "/NORESTART", "/RELAUNCH=1"});
    } else {
      installer.setProgram("/usr/bin/xdg-terminal-exec");
      installer.setArguments({"/usr/bin/sudo", "/usr/bin/pacman", "-U", ready});
    }
    if (!launch(installer))
      return finish("Unable to launch the installer. Open the download folder "
                    "to install manually.");
    QCoreApplication::quit();
    return;
  }
  // Extract alongside existing installations. Never overwrite a running tree.
  auto dest = std::make_shared<QTemporaryDir>(
      QDir(parent).filePath("RLOverlay-" + app.version + "-XXXXXX"));
  if (!dest->isValid())
    return finish(dest->errorString());
  auto *tar = new QProcess(this);
  pending = 1;
  status = "Installing portable RLOverlay...";
  if (changed)
    changed(false);
  connect(tar, &QProcess::errorOccurred, this,
          [finish, tar](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
              tar->deleteLater();
              finish("Unable to run tar.");
            }
          });
  connect(tar, &QProcess::finished, this,
          [this, finish, tar, dest](int code, QProcess::ExitStatus exitStatus) {
            tar->deleteLater();
            const auto program = dest->filePath("rloverlay");
            if (code != 0 || exitStatus != QProcess::NormalExit ||
                !QFileInfo(program).isExecutable())
              return finish("Could not extract the portable archive.");
            QProcess replacement;
            replacement.setProgram(program);
            replacement.setWorkingDirectory(dest->path());
            if (!launch(replacement))
              return finish("Could not launch the portable installation.");
            dest->setAutoRemove(false);
            pending = 0;
            QCoreApplication::quit();
          });
  tar->start("/usr/bin/tar", {"--extract", "--gzip", "--strip-components=1",
                              "--no-same-owner", "--no-same-permissions",
                              "--file", ready, "--directory", dest->path()});
}

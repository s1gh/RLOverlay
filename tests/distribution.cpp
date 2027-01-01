#include "check.h"
#include "package.h"
#include "plugins.h"
#include "updates.h"
#include <QApplication>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest/QTest>

// Simulate asynchronous GitHub responses, including a separate tagged
// release lookup. No local sockets, API token or live releases are needed.
class Reply : public QNetworkReply {
  QByteArray data;

public:
  Reply(const QNetworkRequest &request, QByteArray payload, QObject *parent)
      : QNetworkReply(parent), data(std::move(payload)) {
    setRequest(request);
    setUrl(request.url());
    setAttribute(QNetworkRequest::HttpStatusCodeAttribute,
                 data.isNull() ? 404 : 200);
    if (data.isNull())
      setError(ContentNotFoundError,
               "Error transferring " + request.url().toString());
    open(ReadOnly);
    QTimer::singleShot(0, this, [this] {
      emit readyRead();
      setFinished(true);
      emit finished();
    });
  }
  void abort() override {}
  qint64 bytesAvailable() const override {
    return data.size() + QNetworkReply::bytesAvailable();
  }
  qint64 readData(char *buffer, qint64 max) override {
    if (data.isEmpty())
      return -1;
    const auto n = qMin<qint64>(data.size(), max);
    memcpy(buffer, data.constData(), n);
    data.remove(0, n);
    return n;
  }
};
class Github : public QNetworkAccessManager {
public:
  QMap<QString, QByteArray> responses;
  QNetworkReply *createRequest(Operation op, const QNetworkRequest &request,
                               QIODevice *) override {
    const auto url = request.url().toString();
    CHECK(op == GetOperation && responses.contains(url));
    return new Reply(request, responses.value(url), this);
  }
};

static QByteArray read(const QString &path) {
  QFile file(path);
  CHECK(file.open(QIODevice::ReadOnly));
  return file.readAll();
}
static void put(const QString &path, const QByteArray &bytes) {
  QFile file(path);
  CHECK(file.open(QIODevice::WriteOnly));
  CHECK(file.write(bytes) == bytes.size());
}

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  app.setApplicationVersion("1.0.0");
  QTemporaryDir tmp;
  CHECK(tmp.isValid());
  QDir src(tmp.filePath("starter"));
  CHECK(QDir().mkpath(src.path()));
  for (auto name : {"plugin.json", "style.qss", "main.lua"})
    CHECK(QFile::copy("examples/starter/" + QString(name), src.filePath(name)));
  const auto spec = read(src.filePath("plugin.json"));
  auto make = [&](const QByteArray &version) {
    put(src.filePath("plugin.json"),
        QByteArray(spec).replace("1.0.0", version));
    const auto file = tmp.filePath("starter.rlplugin");
    CHECK(PluginPackage::pack(src.path(), file).isEmpty());
    return read(file);
  };
  const auto first = make("1.0.0");
  CHECK(first == make("1.0.0"));
  auto newer = make("1.10.0");
  PluginPackage test;
  CHECK(test.read(first).isEmpty());
  CHECK(!test.read(first.left(first.size() - 1)).isEmpty());
  CHECK(
      !test.read(QByteArray(first).replace("main.lua", "../x.lua")).isEmpty());
  CHECK(!test.read(QByteArray(first).replace("style.qss", "style.exe"))
             .isEmpty());
  CHECK(!test.read(QByteArray(first).replace("1.0.0", "9.0.0")).isEmpty());
  CHECK(!test.read(QByteArray(PluginPackage::maxSize + 1, 'x')).isEmpty());

  const auto hash = QString::fromLatin1(
      QCryptographicHash::hash(newer, QCryptographicHash::Sha256).toHex());
  QJsonObject entry{{"id", "starter"},
                    {"repository", "owner/starter"},
                    {"sha256", hash},
                    {"version", "1.10.0"},
                    {"api", 1}};
  auto catalog = [](QJsonArray plugins) {
    return QJsonDocument(QJsonObject{{"schema", 1}, {"plugins", plugins}})
        .toJson();
  };
  QMap<QString, Release> list;
  CHECK(Updates::parseCatalog(read("registry/plugins.json"), list).isEmpty());
  CHECK(Updates::parseCatalog(catalog({entry}), list).isEmpty());
  auto release = list.value("starter");
  CHECK(release.url.toString() == "https://github.com/owner/starter/releases/"
                                  "download/v1.10.0/starter.rlplugin");
  CHECK(release.newerThan("1.9.0") && !release.newerThan("1.10.0") &&
        !release.newerThan("2.0.0"));
  CHECK(Updates::verified(newer, release) &&
        !Updates::verified(first, release));
  CHECK(!Updates::parseCatalog(catalog({entry, entry}), list).isEmpty());
  entry["api"] = 2;
  CHECK(Updates::parseCatalog(catalog({entry}), list).isEmpty() &&
        list.isEmpty());
  entry["api"] = 1;
  entry["minCore"] = "1.0.1";
  CHECK(Updates::parseCatalog(catalog({entry}), list).isEmpty() && list.isEmpty());
  entry["minCore"] = "1.0.0";
  CHECK(Updates::parseCatalog(catalog({entry}), list).isEmpty() && list.size() == 1);
  entry["minCore"] = "broken";
  CHECK(!Updates::parseCatalog(catalog({entry}), list).isEmpty());
  entry.remove("minCore");
  entry["repository"] = "../somewhere";
  CHECK(!Updates::parseCatalog(catalog({entry}), list).isEmpty());
  entry["repository"] = "s1gh/RLOverlay";
  CHECK(Updates::parseCatalog(catalog({entry}), list).isEmpty());
  CHECK(list["starter"].url.path().endsWith(
      "/plugin-starter-v1.10.0/starter.rlplugin"));

  QJsonObject widgetAsset{{"name", "starter.rlplugin"},
                          {"digest", "sha256:" + hash}};
  QJsonObject widgetRelease{{"tag_name", "v1.10.0"},
                            {"assets", QJsonArray{widgetAsset}}};
  auto review = [&](const Release &r) {
    return Updates::checkPluginRelease(QJsonDocument(widgetRelease).toJson(),
                                       r);
  };
  CHECK(review(release).isEmpty());
  widgetRelease["tag_name"] = "v1.11.0";
  CHECK(!review(release).isEmpty());
  widgetRelease["tag_name"] = "plugin-starter-v1.10.0";
  widgetRelease["prerelease"] = true;
  CHECK(review(list["starter"]).isEmpty());
  widgetAsset["digest"] = "sha256:" + QString(64, '0');
  widgetRelease["assets"] = QJsonArray{widgetAsset};
  CHECK(!review(list["starter"]).isEmpty());

  // Test the filesystem transaction without launching any downloaded code.
  const auto image = tmp.filePath("Test Overlay.AppImage");
  const QByteArray header = QByteArray::fromHex("7f454c4602010100414902");
  const auto before = header + "before", after = header + "after";
  put(image, before);
  Release update;
  update.sha256 = QString::fromLatin1(
      QCryptographicHash::hash(after, QCryptographicHash::Sha256).toHex());
  CHECK(!Updates::replaceImage(image, before, update, [] {
           return true;
         }).isEmpty());
  CHECK(read(image) == before);
  bool attempted = false;
  CHECK(!Updates::replaceImage(image, after, update, [&] {
           attempted = read(image) == after;
           return false;
         }).isEmpty());
  CHECK(attempted && read(image) == before);
  CHECK(Updates::replaceImage(image, after, update, [] {
          return true;
        }).isEmpty());
  const auto backups =
      QDir(tmp.path()).entryList({"*.previous-*"}, QDir::Files);
  CHECK(backups.size() == 1 && read(tmp.filePath(backups.front())) == before);
  CHECK(read(image) == after);
#ifdef Q_OS_LINUX
  CHECK(QFileInfo(image).isExecutable());
#endif

  // Exercise the real download, staging and installer selection. Only the
  // final process launch is intercepted, so no installed app is modified.
  const auto bin = tmp.filePath("installed/bin");
  CHECK(QDir().mkpath(bin));
  QByteArray core("test installer");
#ifdef Q_OS_WIN
  put(bin + "/unins000.exe", "installed");
#else
  put(tmp.filePath("installed/rloverlay"), "old");
  CHECK(QDir().mkpath(tmp.filePath("RLOverlay")));
  const auto wrapper = tmp.filePath("RLOverlay/rloverlay");
  put(wrapper, "new launcher");
  CHECK(QFile::setPermissions(wrapper, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
  const auto archive = tmp.filePath("app.tar.gz");
  CHECK(QProcess::execute("/usr/bin/tar", {"-czf", archive, "-C", tmp.path(), "RLOverlay"}) == 0);
  core = read(archive);
#endif
  const auto coreHash = QString::fromLatin1(
      QCryptographicHash::hash(core, QCryptographicHash::Sha256).toHex());
  QByteArray appResponse;
  for (const QString platform : {"windows", "linux", "arch", "appimage"}) {
    QString name = platform == "windows"    ? "RLOverlay-Setup-x64.exe"
                   : platform == "appimage" ? "RLOverlay-x86_64.AppImage"
                   : platform == "arch" ? "rloverlay-2.0.0-1-x86_64.pkg.tar.zst"
                                        : "RLOverlay-Linux-x86_64.tar.gz";
    QJsonObject asset{{"name", name},
                      {"digest", "sha256:" + coreHash},
                      {"browser_download_url", "https://invalid.example/test"}};
    QJsonObject meta{{"body", "- New features"},
                     {"tag_name", "v2.0.0"},
                     {"assets", QJsonArray{asset}}};
    if (platform == Updates::platform())
      appResponse = QJsonDocument(meta).toJson();
    Release host;
    CHECK(Updates::parseApp(QJsonDocument(meta).toJson(), platform, host)
              .isEmpty());
    CHECK(host.notes == "- New features");
    CHECK(host.url.toString() ==
          "https://github.com/s1gh/RLOverlay/releases/download/v2.0.0/" + name);
    meta["prerelease"] = true;
    CHECK(!Updates::parseApp(QJsonDocument(meta).toJson(), platform, host)
               .isEmpty());
    meta["prerelease"] = false;
    meta["assets"] = QJsonArray{};
    CHECK(Updates::parseApp(QJsonDocument(meta).toJson(), platform, host)
              .isEmpty());
    CHECK(host.version.isEmpty());
    asset["state"] = "starter";
    meta["assets"] = QJsonArray{asset};
    CHECK(Updates::parseApp(QJsonDocument(meta).toJson(), platform, host)
              .isEmpty());
    CHECK(host.version.isEmpty());
  }

  Api api;
  Motion motion;
  auto store = tmp.filePath("store"), config = tmp.filePath("config.json");
  {
    Plugins manager(QDir("plugins"), config, api, motion, {}, store);
    CHECK(manager.load().isEmpty());
    CHECK(manager.install(first).isEmpty());
    CHECK(manager.find("starter"));
    CHECK(!manager.install(first).isEmpty());
    CHECK(!manager.install(newer, "different", "1.10.0").isEmpty());
    CHECK(!manager.install(newer, "starter", "2.0.0").isEmpty());
    CHECK(manager.saveVisibility("starter", {{"freeplay", true}}).isEmpty());
    auto github = std::make_unique<Github>();
    auto &responses = github->responses;
    entry["repository"] = release.repository;
    responses["https://api.github.com/repos/s1gh/RLOverlay/releases/latest"] =
        appResponse;
    responses["https://raw.githubusercontent.com/s1gh/RLOverlay/main/registry/"
              "plugins.json"] = catalog({entry});
    const QString tagUrl =
        "https://api.github.com/repos/owner/starter/releases/tags/v1.10.0";
    widgetRelease["tag_name"] = "v1.10.0";
    widgetRelease["prerelease"] = false;
    widgetRelease["body"] = "- Plugin changes";
    responses[tagUrl] = QJsonDocument(widgetRelease).toJson();
    Updates updates(manager, std::move(github), tmp.path(), bin);
    auto wait = [&] {
      CHECK(QTest::qWaitFor([&] { return !updates.busy(); }, 3000));
    };
    const auto published = responses;
    for (auto &response : responses)
      response = QByteArray();
    updates.check();
    wait();
    CHECK(updates.lastCheck.isValid() && !updates.checking);
    CHECK(updates.appIssue.isEmpty() && updates.app.version.isEmpty());
    CHECK(updates.registryIssue == "Plugin registry unavailable.");
    CHECK(!updates.status.contains("https://") &&
          !updates.status.contains("up to date"));
    responses["https://raw.githubusercontent.com/s1gh/RLOverlay/main/registry/"
              "plugins.json"] = catalog({});
    updates.check();
    wait();
    CHECK(updates.registryIssue.isEmpty() && updates.appIssue.isEmpty());
    CHECK(updates.count() == 0 && updates.status == "No updates available");
    responses["https://api.github.com/repos/s1gh/RLOverlay/releases/latest"] =
        R"({"tag_name":"v2.0.0","assets":[]})";
    updates.check();
    wait();
    CHECK(updates.appIssue.isEmpty() && updates.count() == 0);
    CHECK(updates.status == "No updates available");
    responses = published;
    updates.check();
    wait();
    CHECK(updates.appIssue.isEmpty() && !updates.registryIssue.isEmpty());
    CHECK(updates.count() == 1 && updates.registry.isEmpty());
    widgetAsset["digest"] = "sha256:" + hash;
    widgetRelease["assets"] = QJsonArray{widgetAsset};
    responses[tagUrl] = QJsonDocument(widgetRelease).toJson();
    updates.check();
    wait();
    CHECK(updates.count() == 2 && updates.registryIssue.isEmpty());
    CHECK(updates.registry.value("starter").notes == "- Plugin changes");
    responses[release.url.toString()] = first;
    updates.download(updates.registry.value("starter"));
    wait();
    CHECK(updates.count() == 2 && read(store + "/starter.rlplugin") == first);
    CHECK(!updates.actionIssue.isEmpty() && updates.action.id == "starter");
    responses[release.url.toString()] = newer;
    updates.download(updates.registry.value("starter"));
    wait();
    CHECK(updates.count() == 1 && updates.app.version == "2.0.0");
    CHECK(updates.actionIssue.isEmpty());
    auto *good = manager.find("starter");
    CHECK(good &&
          good->visibilityOptions().overrides.value("freeplay").toBool());
    int launches = 0;
    updates.launch = [&](QProcess &process) {
      ++launches;
#ifdef Q_OS_WIN
      CHECK(process.program() == updates.ready);
      CHECK(process.arguments().contains("/SILENT"));
      CHECK(process.arguments().contains("/RELAUNCH=1"));
#else
      CHECK(read(process.program()) == "new launcher");
      CHECK(read(tmp.filePath("installed/rloverlay")) == "old");
#endif
      return launches == 2;
    };
    const auto url = updates.app.url.toString();
    responses[url] = core + "corrupt";
    updates.download(updates.app);
    wait();
    CHECK(!launches && updates.ready.isEmpty() && !updates.actionIssue.isEmpty());
    responses[url] = core;
    updates.download(updates.app);
    wait();
    CHECK(launches == 1 && read(updates.ready) == core && !updates.actionIssue.isEmpty());
    put(updates.ready, "changed after download");
    updates.installApp();
    CHECK(launches == 1 && updates.ready.isEmpty() && !updates.actionIssue.isEmpty());
    updates.download(updates.app);
    wait();
    CHECK(launches == 2 && updates.actionIssue.isEmpty());
    CHECK(read(store + "/starter.rlplugin") == newer);
    put(src.filePath("main.lua"), "broken syntax");
    CHECK(!manager.install(make("2.0.0")).isEmpty());
    CHECK(manager.find("starter") == good);
    CHECK(read(store + "/starter.rlplugin") == newer);
    CHECK(manager.load("starter", false).isEmpty());
  }
  Plugins again(QDir("plugins"), config, api, motion, {}, store);
  CHECK(again.load().isEmpty());
  CHECK(again.catalog().value("starter").version == "1.10.0" &&
        !again.find("starter"));
  CHECK(!again.install(first).isEmpty());
  CHECK(again.uninstall("starter").isEmpty() &&
        !again.installedIds().contains("starter"));
  CHECK(!again.uninstall("session").isEmpty());
  const auto official = tmp.filePath("shots.rlplugin");
  CHECK(PluginPackage::pack(QDir("plugins/shots").absolutePath(), official)
            .isEmpty());
  CHECK(!again.install(read(official)).isEmpty());
}

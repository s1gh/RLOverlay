#include "gamesetup.h"
#include "check.h"
#include "feed.h"
#include "setupview.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QWebSocketServer>
#include <QtTest/QTest>

using namespace GameSetup;
static void put(const QString &path, const QByteArray &bytes) {
  CHECK(QDir().mkpath(QFileInfo(path).absolutePath()));
  QFile f(path);
  CHECK(f.open(QIODevice::WriteOnly));
  CHECK(f.write(bytes) == bytes.size());
}

#ifdef Q_OS_WIN
static void testHandshakeRetries() {
  HandshakeRetries retries;
  const auto closed = QAbstractSocket::RemoteHostClosedError;
  int total = 0;
  for (int i = 0; i < 8; ++i)
    total += retries.delayMs(true, closed);
  CHECK(total == 1000);
  for (int delay : {250, 500, 1000, 2000, 2000})
    CHECK(retries.delayMs(true, closed) == delay);
  CHECK(retries.delayMs(true, QAbstractSocket::ConnectionRefusedError) == 2000);
  CHECK(retries.delayMs(true, closed) == 125);
  CHECK(retries.delayMs(false, closed) == 2000);
  CHECK(retries.delayMs(false, QAbstractSocket::SocketAccessError) == 2000);
}

static int retryTest() {
  // Close each WebSocket upgrade like a game that isn't ready yet. Waiting
  // for two OS-level connection refusals can exceed the entire test deadline.
  QTcpServer server;
  if (!server.listen(QHostAddress::LocalHost))
    return 77;
  int requests = 0;
  int failures = 0;
  QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
    auto *peer = server.nextPendingConnection();
    QObject::connect(peer, &QTcpSocket::readyRead, peer, [&, peer] {
      if (!peer->canReadLine() || peer->state() != QAbstractSocket::ConnectedState)
        return;
      CHECK(peer->readLine().startsWith("GET "));
      ++requests;
      peer->disconnectFromHost();
    });
  });
  Feed feed;
  feed.connectionChanged = [&](bool connected) {
    CHECK(!connected);
    ++failures;
  };
  feed.receive = [](const QByteArray &) {};
  feed.live(server.serverPort());
  CHECK(QTest::qWaitFor([&] { return requests >= 2 && failures >= 2; }, 10000));
  CHECK(feed.progress().attempt >= 2);
  CHECK(feed.progress().elapsedMs > 0);
  return 0;
}
#endif

static int reconnectTest() {
  QWebSocketServer first("one", QWebSocketServer::NonSecureMode);
  QWebSocketServer second("two", QWebSocketServer::NonSecureMode);
  if (!first.listen(QHostAddress::LocalHost) ||
      !second.listen(QHostAddress::LocalHost)) {
    qWarning("Loopback sockets unavailable");
    return 77;
  }
  Feed feed;
  feed.connectionChanged = [](bool) {};
  feed.receive = [](const QByteArray &) {};
  feed.live(first.serverPort());
  CHECK(QTest::qWaitFor(
      [&] { return feed.connected() && first.hasPendingConnections(); }));
  CHECK(feed.progress().attempt == 1);
  feed.setPort(second.serverPort());
  CHECK(QTest::qWaitFor(
      [&] { return feed.connected() && second.hasPendingConnections(); }));
  return 0;
}

int main(int argc, char **argv) {
  QApplication app(argc, argv);
#ifdef Q_OS_WIN
  testHandshakeRetries();
  if (app.arguments().contains("--retry"))
    return retryTest();
#endif
  if (app.arguments().contains("--socket"))
    return reconnectTest();
  QTemporaryDir temp;
  CHECK(temp.isValid());
  const auto home = temp.path();
  const auto config = home + "/config", data = home + "/data";
  const auto library = home + "/Second Disk/steamapps/";
  put(data + "/Steam/steamapps/libraryfolders.vdf",
      "\"path\" \"" + (home + "/Second Disk").toUtf8() + "\"");
  put(library + "appmanifest_252950.acf", "\"installdir\" \"Custom RL\"");
  const auto root = library + "common/Custom RL";
  const auto file = root + "/TAGame/Config/DefaultStatsAPI.ini";
  const QByteArray section = "[TAGame.MatchStatsExporter_TA]";
  const auto original = "\xef\xbb\xbf" + section +
                        "\r\n; game\r\nPort=49123\r\nWebPort = 0 ; "
                        "web\r\nPacketSendRate=0\r\n[Other]\r\nWebPort=22";
  put(file, original);
  CHECK(configFile(root) == file);
  CHECK(inspect(file, 49123).error.contains("TCP"));
  auto plan = inspect(file, 49124);
  CHECK(!plan.ready && !plan.canRestore && plan.error.isEmpty());
  CHECK(apply(plan).isEmpty());
  auto enabled = inspect(file, 49124);
  CHECK(enabled.ready && enabled.canRestore);
  CHECK(enabled.original == QByteArray(original)
                                .replace(" = 0 ;", " = 49124 ;")
                                .replace("Rate=0", "Rate=60"));
  CHECK(!apply(plan).isEmpty());
  put(file, enabled.original + "\r\n; external edit");
  CHECK(!restore(enabled).isEmpty() && !inspect(file, 49124).canRestore);
  put(file, enabled.original);
  CHECK(restore(enabled).isEmpty());
  CHECK(inspect(file, 49124).original == original);
  put(file, section);
  CHECK(apply(inspect(file, 50000)).isEmpty());
  CHECK(inspect(file, 50000).ready);
  CHECK(restore(inspect(file, 50000)).isEmpty());
  put(file, section + "\nPacketSendRate=120\nWebPort=0");
  CHECK(inspect(file, 49124).updated.contains("PacketSendRate=120"));
  put(file, section + "\nwebport=1\nWebPort=2");
  CHECK(!inspect(file, 49124).error.isEmpty());
  put(file, "[Other]\nPort=1");
  CHECK(!inspect(file, 49124).error.isEmpty());
  put(file, section);
  put(file + ".rloverlay.bak", "existing");
  CHECK(!apply(inspect(file, 49124)).isEmpty());
  CHECK(inspect(file, 49124).original == section);
  const auto ini = QString("/TAGame/Config/TAStatsAPI.ini");
  put(root + ini, section);
  CHECK(configFile(root) == root + ini);
  put(library +
          "compatdata/252950/pfx/drive_c/users/steamuser/Documents/My "
          "Games/Rocket League" +
          ini,
      section);
  put(config + "/heroic/legendaryConfig/legendary/installed.json",
      "{\"Sugar\":{\"install_path\":\"" + home.toUtf8() + "/Custom Epic\"}}");
  put(home + "/Custom Epic" + ini, section);
  put(data + "/lutris/games/rocket.yml",
      "game:\n  prefix: " + home.toUtf8() +
          "/wine\n  exe: drive_c/RL/Binaries/Win64/RocketLeague.exe");
  put(home + "/wine/drive_c/RL" + ini, section);
  auto games = detect(home, config, data);
  CHECK(games.size() == 4);
  CHECK(games[0].file == root + ini && games[1].launcher.contains("prefix"));
  CHECK(games[2].launcher == "Heroic" && games[3].launcher == "Lutris");

  // Steam escapes backslashes in libraryfolders.vdf. Epic uses JSON paths.
  auto libraryPath = (home + "/Second Disk").replace("/", "\\\\");
  put(data + "/Steam/steamapps/libraryfolders.vdf",
      "\"path\" \"" + libraryPath.toUtf8() + "\"");
  put(data + "/Epic/EpicGamesLauncher/Data/Manifests/rl.item",
      "{\"AppName\":\"Sugar\",\"InstallLocation\":\"" +
          (home + "/Custom Epic").replace("/", "\\\\").toUtf8() + "\"}");
  auto windows = detectWindows({data + "/Steam"}, data, home);
  CHECK(windows.size() == 2 && windows[0].file == root + ini);
  CHECK(windows[1].launcher == "Epic Games" &&
        windows[1].file == home + "/Custom Epic" + ini);

  // Test the actual form with an isolated configuration and a manual path.
  const auto prefs = home + "/game.json";
  QPushButton advanced;
  advanced.setCheckable(true);
  Connection c;
  {
    std::unique_ptr<QWidget> none(view(prefs, c, &advanced, {}));
    none->show();
    CHECK(none->findChild<QPushButton *>("chooseGame")->isVisible());
    CHECK(!none->findChild<QListWidget *>("gameFiles")->isVisible());
    CHECK(!none->findChild<QLineEdit *>("webPort")->isVisible());
    none->findChild<QPushButton *>("chooseGame")->click();
    CHECK(none->findChild<QLineEdit *>("configPath")->isVisible());
    advanced.setChecked(false);
  }
  {
    std::unique_ptr<QWidget> one(view(prefs, c, &advanced, {windows[1]}));
    one->show();
    CHECK(!one->findChild<QListWidget *>("gameFiles")->isVisible());
    CHECK(!one->findChild<QPushButton *>("saveConnection")->isVisible());
    advanced.setChecked(true);
    CHECK(!one->findChild<QPushButton *>("saveConnection")->isVisible());
    CHECK(!one->findChild<QPushButton *>("restoreOptions")->isVisible());
    advanced.setChecked(false);
    auto *enable = one->findChild<QPushButton *>("applyGame");
    CHECK(enable->isVisible() && enable->text() == "Enable live stats");
    CHECK(!one->findChild<QLabel *>("setupDetail")->text().contains("49124"));
    enable->click();
    CHECK(inspect(windows[1].file, 49124).ready && load(prefs).seen);
    CHECK(!enable->isVisible());
    CHECK(one->findChild<QLabel *>("fileStatus")->text().contains("Game configured"));
    CHECK(!one->findChild<QPushButton *>("restoreGame")->isVisible());
    CHECK(restore(inspect(windows[1].file, 49124)).isEmpty());
    CHECK(QFile::remove(prefs));
  }
  c = {root + ini, 49124};
  int reconnected = 0;
  std::unique_ptr<QWidget> panel(view(prefs, c, &advanced, windows, [&] { reconnected = c.port; }));
  panel->show();
  auto *list = panel->findChild<QListWidget *>("gameFiles");
  CHECK(list->isVisible() && list->count() == 2);
  list->setCurrentRow(1);
  advanced.setChecked(true);
  auto *path = panel->findChild<QLineEdit *>("configPath");
  auto *port = panel->findChild<QLineEdit *>("webPort");
  auto *save = panel->findChild<QPushButton *>("saveConnection");
  auto *applyGame = panel->findChild<QPushButton *>("applyGame");
  auto *undo = panel->findChild<QPushButton *>("restoreGame");
  auto *more = panel->findChild<QPushButton *>("restoreOptions");
  CHECK(path->text() == windows[1].file && save->isVisible());
  path->setText(home + "/Custom Epic");
  port->setText("65536");
  save->click();
  CHECK(!load(prefs).seen);
  port->setText("50111");
  save->click();
  CHECK(reconnected == 50111 && !save->isVisible());
  port->setText("50112");
  CHECK(save->isVisible());
  port->setText("50111");
  CHECK(!save->isVisible());
  auto saved = load(prefs);
  CHECK(saved.seen && saved.path == home + "/Custom Epic" + ini &&
        saved.port == 50111);
  CHECK(inspect(saved.path, c.port).original == section);
  CHECK(!GameSetup::save(home, c, c.path, 49211));
  CHECK(c.port == 50111 && c.path == saved.path);
  CHECK(GameSetup::save(prefs, c, c.path, 49211));
  CHECK(load(prefs).path == saved.path && load(prefs).port == 49211);
  CHECK(inspect(saved.path, c.port).original == section);
  port->setText("50100");
  emit port->editingFinished();
  applyGame->click();
  CHECK(inspect(saved.path, 50100).ready && !save->isVisible());
  CHECK(more->isVisible() && !undo->isVisible());
  CHECK(!applyGame->isEnabled());
  CHECK(panel->findChild<QLabel *>("configuredRate")
            ->text()
            .contains("on port 50100."));
  port->setText("50101");
  emit port->editingFinished();
  applyGame->click();
  CHECK(inspect(saved.path, 50101).ready);
  panel->resize(620, 500);
  QCoreApplication::processEvents();
  const auto height = panel->heightForWidth(panel->width());
  const auto position = more->pos();
  auto checkStable = [&] {
    QCoreApplication::processEvents();
    CHECK(height > 0 && panel->heightForWidth(panel->width()) == height);
    CHECK(more->pos() == position);
  };
  more->click();
  checkStable();
  CHECK(undo->isVisible());
  CHECK(!panel->findChild<QLabel *>("configuredRate")->isVisible());
  undo->click();
  checkStable();
  CHECK(undo->isChecked());
  more->click();
  checkStable();
  CHECK(panel->findChild<QLabel *>("configuredRate")->isVisible());
  CHECK(!undo->isVisible() && !undo->isChecked());
  more->click();
  undo->click();
  CHECK(inspect(saved.path, 50101).ready);
  undo->click();
  CHECK(inspect(saved.path, 50101).original == section);
  CHECK(!more->isVisible() && !undo->isVisible() && c.port == 50101);
  CHECK(inspect(root + ini, 49124).original == section);
}

#include "applog.h"
#include "check.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

static QStringList terminal;
static void capture(QtMsgType, const QMessageLogContext &, const QString &msg) {
  terminal << msg;
}

int main(int argc, char **argv) {
  QCoreApplication app(argc, argv);
  QTemporaryDir tmp;
  CHECK(tmp.isValid());
  const auto path = tmp.filePath("logs");
  qInstallMessageHandler(capture);
  AppLog::start(path, argc > 1);
  qInfo("startup");
  qWarning("warning");
  qCritical("critical");
  CHECK(terminal.size() == (argc > 1 ? 3 : 1));
  CHECK(terminal.last() == "critical");
  QFile log(path + "/rloverlay.log");
  CHECK(log.open(QIODevice::ReadOnly));
  auto contents = log.readAll();
  CHECK(contents.contains("INFO startup") &&
        contents.contains("WARN warning") &&
        contents.contains("ERROR critical"));
  log.close();
  for (int i = 0; i < 6; ++i) {
    CHECK(log.open(QIODevice::Append));
    CHECK(log.resize(2 * 1024 * 1024));
    log.close();
    qInfo("rotation %d", i);
  }
  CHECK(QDir(path).entryList({"*.log"}, QDir::Files).size() == 5);
  CHECK(log.open(QIODevice::ReadOnly));
  CHECK(log.readAll().contains("rotation 5"));
  QFile oldest(path + "/rloverlay.4.log");
  CHECK(oldest.open(QIODevice::ReadOnly));
  CHECK(oldest.readLine().contains("rotation 1"));
  // A blocked log directory must not swallow diagnostics.
  oldest.close();
  log.close();
  CHECK(QDir(tmp.path()).rename("logs", "archived"));
  QFile blocked(path);
  CHECK(blocked.open(QIODevice::WriteOnly));
  blocked.close();
  qWarning("fallback");
  CHECK(terminal.last() == "fallback");
  qInstallMessageHandler(nullptr);
}

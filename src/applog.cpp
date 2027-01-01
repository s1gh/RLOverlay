#include "applog.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QLockFile>
#include <QMutex>
#include <QStandardPaths>
#include <cstdio>

namespace AppLog {
QString directory() {
#ifdef Q_OS_WIN
  const auto root =
      QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
  return root.isEmpty() ? QString() : root + "/logs";
#else
  auto root = qEnvironmentVariable("XDG_STATE_HOME");
  if (!QDir::isAbsolutePath(root))
    root = QDir::homePath() + "/.local/state";
  return root + "/rloverlay/logs";
#endif
}

namespace {
constexpr int maxBytes = 2 * 1024 * 1024;
constexpr int archives = 4;
QMutex mutex;
QString folder;
bool verbose = false;
QtMessageHandler previous = nullptr;

QString filename(int index) {
  return folder + (index ? QString("/rloverlay.%1.log").arg(index)
                         : QString("/rloverlay.log"));
}

bool append(QByteArray line) {
  if (folder.isEmpty() || !QDir().mkpath(folder))
    return false;
  // A second launcher can start briefly while the first is still running.
  QLockFile lock(folder + "/.write.lock");
  // Fall back to the terminal instead of blocking the game event loop.
  if (!lock.tryLock(0))
    return false;
  if (line.size() >= maxBytes)
    line = line.left(maxBytes - 5) + "...";
  line += '\n';
  QFile file(filename(0));
  if (QFileInfo(file).isSymLink())
    return false;
  if (file.size() + line.size() > maxBytes) {
    if (QFile::exists(filename(archives)) && !QFile::remove(filename(archives)))
      return false;
    for (int i = archives - 1; i >= 0; --i)
      if (QFile::exists(filename(i)) &&
          !QFile::rename(filename(i), filename(i + 1)))
        return false;
  }
  return file.open(QIODevice::WriteOnly | QIODevice::Append,
                   QFileDevice::ReadOwner | QFileDevice::WriteOwner) &&
         file.write(line) == line.size() && file.flush();
}

void handle(QtMsgType type, const QMessageLogContext &context,
            const QString &message) {
  const char *level = type == QtDebugMsg      ? "DEBUG"
                      : type == QtInfoMsg     ? "INFO"
                      : type == QtWarningMsg  ? "WARN"
                      : type == QtCriticalMsg ? "ERROR"
                                              : "FATAL";
  bool echo;
  QtMessageHandler terminal;
  {
    QMutexLocker guard(&mutex);
    auto line =
        QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs).toUtf8() +
        " " + level + " ";
    if (context.category && qstrcmp(context.category, "default") != 0)
      line += QByteArray(context.category) + ": ";
    echo = !append(line + message.toUtf8()) || verbose ||
           type == QtCriticalMsg || type == QtFatalMsg;
    terminal = previous;
  }
  if (echo) {
    if (terminal)
      terminal(type, context, message);
    else
      std::fprintf(
          stderr, "%s\n",
          qFormatLogMessage(type, context, message).toLocal8Bit().constData());
  }
}
} // namespace

void start(const QString &path, bool echo) {
  QMutexLocker guard(&mutex);
  folder = path;
  verbose = echo;
  auto old = qInstallMessageHandler(handle);
  if (old != handle)
    previous = old;
}
} // namespace AppLog

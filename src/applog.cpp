#include "applog.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QLockFile>
#include <QMutex>
#include <QScopeGuard>
#include <QSemaphore>
#include <QStandardPaths>
#include <QThreadPool>
#include <cstdio>
#include <memory>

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
std::unique_ptr<QThreadPool> writer;
QSemaphore capacity(512);
thread_local bool inWriter = false;
QString folder;
bool verbose = false;
QtMessageHandler previous = nullptr;

QString filename(const QString &folder, int index) {
  return folder + (index ? QString("/rloverlay.%1.log").arg(index)
                         : QString("/rloverlay.log"));
}

bool append(const QString &folder, QByteArray line) {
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
  QFile file(filename(folder, 0));
  if (QFileInfo(file).isSymLink())
    return false;
  if (file.size() + line.size() > maxBytes) {
    if (QFile::exists(filename(folder, archives)) &&
        !QFile::remove(filename(folder, archives)))
      return false;
    for (int i = archives - 1; i >= 0; --i)
      if (QFile::exists(filename(folder, i)) &&
          !QFile::rename(filename(folder, i), filename(folder, i + 1)))
        return false;
  }
  return file.open(QIODevice::WriteOnly | QIODevice::Append,
                   QFileDevice::ReadOwner | QFileDevice::WriteOwner) &&
         file.write(line) == line.size() && file.flush();
}

void output(QtMessageHandler terminal, QtMsgType type,
            const QMessageLogContext &context, const QString &message) {
  if (terminal)
    terminal(type, context, message);
  else
    std::fprintf(
        stderr, "%s\n",
        qFormatLogMessage(type, context, message).toLocal8Bit().constData());
}

void handle(QtMsgType type, const QMessageLogContext &context,
            const QString &message) {
  // Avoid recursively queueing warnings from the filesystem or log handler.
  if (inWriter)
    return output(nullptr, type, context, message);
  const char *level = type == QtDebugMsg      ? "DEBUG"
                      : type == QtInfoMsg     ? "INFO"
                      : type == QtWarningMsg  ? "WARN"
                      : type == QtCriticalMsg ? "ERROR"
                                              : "FATAL";
  const auto time = QDateTime::currentDateTimeUtc();
  QMutexLocker guard(&mutex);
  const auto terminal = previous;
  // Bound the queue if the disk stalls. Never wait for a worker slot.
  if (!writer || !capacity.tryAcquire()) {
    guard.unlock();
    return output(terminal, type, context, message);
  }
  const bool echo = verbose || type == QtCriticalMsg || type == QtFatalMsg;
  // Qt's source and category pointers are only valid during this call.
  writer->start([path = folder, time, level, message, type, terminal, echo,
                 file = QByteArray(context.file), line = context.line,
                 function = QByteArray(context.function),
                 category = QByteArray(context.category)] {
    inWriter = true;
    const auto done = qScopeGuard([] {
      capacity.release();
      inWriter = false;
    });
    auto text = time.toString(Qt::ISODateWithMs).toUtf8() + " " + level + " ";
    if (!category.isEmpty() && category != "default")
      text += category + ": ";
    if (!append(path, text + message.toUtf8()) || echo) {
      const QMessageLogContext source(
          file.constData(), line, function.constData(), category.constData());
      output(terminal, type, source, message);
    }
  });
  // Qt aborts immediately after a fatal handler returns.
  if (type == QtFatalMsg)
    writer->waitForDone();
}
} // namespace

void start(const QString &path, bool echo) {
  QMutexLocker guard(&mutex);
  if (!writer) {
    writer = std::make_unique<QThreadPool>();
    writer->setMaxThreadCount(1);
  }
  folder = path;
  verbose = echo;
  auto old = qInstallMessageHandler(handle);
  if (old != handle)
    previous = old;
}

void stop() {
  std::unique_ptr<QThreadPool> pending;
  {
    QMutexLocker guard(&mutex);
    if (!writer)
      return;
    qInstallMessageHandler(previous);
    pending = std::move(writer);
  }
  pending->waitForDone();
}
} // namespace AppLog

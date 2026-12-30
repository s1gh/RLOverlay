#include "preview.h"
#include <QDirIterator>

Preview::Preview() {
  debounce.setSingleShot(true);
  debounce.setInterval(150);
  auto changed = [this] { debounce.start(); };
  QObject::connect(&files, &QFileSystemWatcher::fileChanged, &debounce,
                   changed);
  QObject::connect(&files, &QFileSystemWatcher::directoryChanged, &debounce,
                   changed);
  QObject::connect(&debounce, &QTimer::timeout, [this] { reload(); });
}

void Preview::watch(const QString &path) {
  debounce.stop();
  const auto old = files.files() + files.directories();
  if (!old.isEmpty())
    files.removePaths(old);
  if (path.isEmpty())
    return;
  // Editors often replace a file on save, invalidating its old watch.
  QStringList paths{path};
  QDirIterator entries(path, QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot,
                       QDirIterator::Subdirectories);
  while (entries.hasNext()) {
    const auto entry = entries.nextFileInfo();
    if (entry.isDir() || QStringList{"lua", "qss", "svg", "json"}.contains(
                             entry.suffix().toLower()))
      paths << entry.filePath();
  }
  if (!files.addPaths(paths).isEmpty())
    qWarning() << "Could not watch all preview files in" << path;
}

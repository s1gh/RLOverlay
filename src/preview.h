#pragma once
#include <QFileSystemWatcher>
#include <QMap>
#include <QTimer>
#include <functional>

// One watched directory, only while developing a widget.
class Preview {
public:
  std::function<void()> reload;
  Preview();
  static const QMap<QString, QString> scenarios;
  void watch(const QString &path);

private:
  QFileSystemWatcher files;
  QTimer debounce;
};

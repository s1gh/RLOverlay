#pragma once
#include <QFileSystemWatcher>
#include <QTimer>
#include <functional>

// One watched directory, only while developing a widget.
class Preview {
public:
  std::function<void()> reload;
  Preview();
  void watch(const QString &path);

private:
  QFileSystemWatcher files;
  QTimer debounce;
};

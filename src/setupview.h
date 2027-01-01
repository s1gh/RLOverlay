#pragma once
#include "appearance.h"
#include "gamesetup.h"
#include <QString>
#include <functional>

class QWidget;
class QPushButton;
namespace GameSetup {
struct Connection {
  QString path;
  int port = 49124;
  bool seen = false;
};

Connection load(const QString &file);
bool save(const QString &file, Connection &current, const QString &path,
          int port);
QList<Target> installations();
QWidget *view(const QString &file, Connection &connection,
              QPushButton *advanced, const QList<Target> &targets,
              std::function<void()> reconnect = {},
              const Theme &theme = themes[0], bool desktop = false);
} // namespace GameSetup

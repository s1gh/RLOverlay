#pragma once
#include "appearance.h"
#include <QString>
#include <functional>

class QWidget;
namespace GameSetup {
struct Connection {
  QString path;
  int port = 49124;
  bool seen = false;
};

Connection load(const QString &file);
bool save(const QString &file, Connection &current, const QString &path, int port);
QWidget *view(const QString &file, Connection &connection,
              std::function<void()> reconnect = {},
              const Theme &theme = themes[0], bool desktop = false);
bool welcome(const QString &file, Connection &connection);
} // namespace GameSetup

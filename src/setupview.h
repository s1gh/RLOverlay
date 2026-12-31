#pragma once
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
QWidget *view(const QString &file, Connection &connection,
              std::function<void()> reconnect = {});
bool welcome(const QString &file, Connection &connection);
} // namespace GameSetup

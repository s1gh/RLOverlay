#pragma once
#include <QLocalServer>
#include <QMenu>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QWidget>

class Overlay;
class Settings;
class QLabel;
class QPushButton;
struct Theme;

class Launcher final : public QWidget {
public:
  explicit Launcher(Overlay &session);
  bool claim();
  void start();
  void restore();
  void updatesChanged();
  void connectionChanged();
  Settings *options = nullptr;

protected:
  void closeEvent(QCloseEvent *event) override;
  void changeEvent(QEvent *event) override;
  void showEvent(QShowEvent *event) override;
  void hideEvent(QHideEvent *event) override;

private:
  Overlay &app;
  QLocalServer instance;
  QMenu menu;
  QSystemTrayIcon tray;
  QTimer refresh;
  QLabel *status, *detail, *summary, *pulse, *port;
  QLabel *keys[3];
  QPushButton *updates, *minimize;
  const Theme *theme = nullptr;
  void refreshStatus();
  Settings *openSettings();
  void minimizeToTray();
  void applyTheme();
};

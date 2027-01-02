#pragma once
#include <QLocalServer>
#include <QMenu>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QWidget>

class Overlay;
class Settings;
class QHBoxLayout;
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
  void updatePlayers();
  void minimizeToTray();
  Settings *options = nullptr;

protected:
  bool eventFilter(QObject *object, QEvent *event) override;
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
  QTimer firstShow;
  void showInitialPage();
  class ConnectionDot;
  ConnectionDot *pulse;
  QWidget *card;
  QLabel *status, *detail;
  QPushButton *port;
  class HudPreview;
  HudPreview *preview;
  QLabel *preset, *details;
  QLabel *keys[3];
  QPushButton *updates, *minimize;
  const Theme *theme = nullptr;
  void refreshStatus();
  void addPortEditor(QHBoxLayout *line);
  QWidget *dashboard();
  void applyTheme();
};

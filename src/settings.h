#pragma once
#include "platform.h"
#include <functional>
#include <memory>

class Overlay;
class Plugin;
class LayoutStore;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

class Settings final : public QWidget {
public:
  static constexpr QSize preferredSize{1280, 860};
  explicit Settings(Overlay &session, QWidget *desktopOwner = nullptr,
                    QWidget *dashboard = nullptr);
  void openPlugins();
  void openLayout();
  void openShortcuts();
  void openHome();
  void openUpdates();
  void open();
  void fit();
  void suspend();
  void releaseInput();
  void updatePlayers();
  void updatesChanged();
  std::function<void()> bingoUpdate;
  void refreshBingo() { if (bingoUpdate) bingoUpdate(); }
  void updatePlayerNotice(bool reposition);
  bool playerNoticeVisible() const;
  bool captureShortcut(int id);

protected:
  void keyPressEvent(QKeyEvent *event) override;
  void hideEvent(QHideEvent *event) override;
  void showEvent(QShowEvent *event) override;
  void resizeEvent(QResizeEvent *event) override;

private:
  enum Page {
    PluginsPage,
    LayoutPage,
    KeysPage,
    PlayerPage,
    DataPage,
    AppearancePage,
    UpdatesPage,
    HomePage
  };
  Overlay &app;
  const bool desktop;
  bool spacious = false;
  QWidget *home;
  PanelInput panelInput{*this};
  bool suspending = false;
  Page page = PluginsPage;
  QString selected, selectedRelease;
  bool editingVisibility = false;
  QWidget *tabs, *surface;
  class ResizeGrip;
  ResizeGrip *grip = nullptr;
  void fitPanel(QSize requested);
  void applyStyle();
  void appearancePage(QVBoxLayout *body);
  QScrollArea *scroll;
  QLabel *message;
  QPushButton *done, *backToGame, *confirm, *cancel;
  std::function<void()> pending;

  void clearPage();
  void refresh(const QString &notice = {});
  void ask(const QString &question, std::function<void()> action);
  void refreshPluginOptions(const QString &notice);
  void pluginPage(QVBoxLayout *body);
  void overviewCommand(const QString &name);
  void resizePluginPage(QWidget *content);
  bool keepBingoSetup() const;
  std::function<void()> maskBingo;
  void bingoPage(QVBoxLayout *body, QHBoxLayout *actions, const Plugin &plugin);
  void updatesPage(QVBoxLayout *body);
  QPushButton *autoCheck = nullptr;
  QPushButton *automaticUpdatesButton();
  void installPackage();
  void visibilityPage(QVBoxLayout *body, QHBoxLayout *views,
                      const Plugin &plugin, bool enabled);
  // Reserve room for navigation, the preset heading and animation controls.
  int presetMapHeight() const { return qBound(164, height() - 375, qMax(300, height() / 2)); }
  void layoutPage(QVBoxLayout *body);
  void activatePreset(LayoutStore next, const QString &notice);
  void deletePreset(const QString &name);
  void copyPreset(const QString &source, const QString &name);
  std::function<bool(bool enabled)> saveChat;
  bool commitChat();
  void chatPage(QVBoxLayout *body, QHBoxLayout *heading);
  QPropertyNotifier shortcutUpdates;
  void shortcutPage(QVBoxLayout *body);
  struct Roster {
    bool connected, replay, inMatch;
    QList<QPair<QString, QString>> accounts;
    QString selected;
    bool operator==(const Roster &) const = default;
  };
  Roster roster() const;
  Roster displayed{};
  bool waitingForPlayer = false;
  std::unique_ptr<QWidget> playerNotice;
  void playerSetup(QVBoxLayout *body);
  void arrangeSetup(QWidget *content);
  void playerPage(QVBoxLayout *body);
  void connectionStatus(QHBoxLayout *line, QPushButton *advanced);
  void accountPage(QVBoxLayout *body, QWidget *controls = nullptr);
  bool switchingAccount = false;
  std::function<void()> refreshPlayer;
  void selectPlayer(const QString &id);
  QVBoxLayout *selectedAccount(QVBoxLayout *body, QWidget *controls);
  bool allAccounts = false;
  void dataPage(QVBoxLayout *body);
  void pluginStoragePage(QVBoxLayout *body);
};

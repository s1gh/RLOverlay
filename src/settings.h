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
  static constexpr QSize preferredSize{936, 660};
  explicit Settings(Overlay &session, QWidget *desktopOwner = nullptr,
                    QWidget *dashboard = nullptr);
  void openPlugins();
  void openLayout();
  void openShortcuts();
  void openHome();
  void openUpdates();
  void openGameSetup();
  void open();
  void fit();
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
    GamePage,
    HomePage
  };
  Overlay &app;
  const bool desktop;
  QWidget *home;
  PanelInput panelInput{*this};
  Page page = PluginsPage;
  QString selected;
  bool editingVisibility = false;
  QWidget *tabs, *surface;
  void applyStyle();
  void appearancePage(QVBoxLayout *body);
  QScrollArea *scroll;
  QLabel *message, *setupStatus;
  QPushButton *done, *backToGame, *confirm, *cancel;
  std::function<void()> pending;

  void clearPage();
  void refresh(const QString &notice = {});
  void ask(const QString &question, std::function<void()> action);
  void refreshPluginOptions(const QString &notice);
  void pluginPage(QVBoxLayout *body);
  void bingoPage(QVBoxLayout *body);
  void updatesPage(QVBoxLayout *body);
  QPushButton *autoCheck = nullptr;
  QPushButton *automaticUpdatesButton();
  void installPackage();
  void visibilityPage(QVBoxLayout *body, const Plugin &plugin, bool enabled);
  // Reserve room for navigation, the preset heading and animation controls.
  int presetMapHeight() const { return qBound(164, height() - 375, 300); }
  void layoutPage(QVBoxLayout *body);
  void activatePreset(LayoutStore next, const QString &notice);
  void deletePreset(const QString &name);
  void copyPreset(const QString &source, const QString &name);
  std::function<bool(bool enabled)> saveChat;
  bool commitChat();
  void chatPage(QVBoxLayout *body);
  QPropertyNotifier shortcutUpdates;
  void shortcutPage(QVBoxLayout *body);
  struct Roster {
    bool connected, replay, inMatch;
    QList<QPair<QString, QString>> accounts;
    bool operator==(const Roster &) const = default;
  };
  Roster roster() const;
  Roster displayed{};
  bool waitingForPlayer = false;
  std::unique_ptr<QWidget> playerNotice;
  void playerSetup(QVBoxLayout *body);
  void playerPage(QVBoxLayout *body);
  void connectionStatus(QHBoxLayout *line);
  void connectionHelp(QVBoxLayout *body);
  void selectPlayer(const QString &id);
  QVBoxLayout *selectedAccount(QVBoxLayout *body);
  bool allAccounts = false;
  void dataPage(QVBoxLayout *body);
  void pluginStoragePage(QVBoxLayout *body);
};

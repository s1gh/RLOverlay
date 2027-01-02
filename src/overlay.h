#pragma once
#include "bingo.h"
#include "boostmonitor.h"
#include "chat.h"
#include "console.h"
#include "events.h"
#include "eventtrace.h"
#include "feed.h"
#include "focus.h"
#include "layout.h"
#include "metrics.h"
#include "platform.h"
#include "plugins.h"
#include "preview.h"
#include "settings.h"
#include "setupview.h"
#include "updates.h"
#include "launcher.h"
#include <QCommandLineParser>
#include <QPointer>
#include <QTimer>
#include <map>

// One session owns the HUD, its inputs and the application callbacks.
class Overlay {
public:
  Overlay(const QCommandLineParser &options, Profile &player, QScreen *screen,
          const QString &layoutPath, bool liveGame);
  int run();
  void action(int id);
  static void listMonitors();
  static QScreen *initialScreen(const QCommandLineParser &options);

private:
  const QCommandLineParser &cli;
  Profile &profile;
  QString mode;
  const bool live, listener, dev, noMotion;
  const QString file, configDir;
  QPointer<QScreen> target;
  QRect gameClient; // Monitor-relative logical pixels. Empty uses the monitor.
  QSize hudSize() const {
    return gameClient.isEmpty() ? target->size() : gameClient.size();
  }
  LayoutStore store;
  std::unique_ptr<PanelSurface> panelSurface;
  Console console;
  static constexpr int openSettings = -1;
  static constexpr int resumeConsole = -2;
  int pendingAction = 0;
  ShortcutSettings shortcuts;
  Chat chat;
  bool chatAvailable() const { return live && !cli.isSet("preview"); }
  bool chatEnabled() const { return chatAvailable() && chat.config.enabled; }
  Motion animator;
  QString rendering;
  bool motion = false;
  HudState unfocused;
  Plugins manager;
  Bingo bingo;
  bool bingoConsoleClicks = false;
  bool inGameMenu() const;
  void bingoInput(Plugin &plugin);
  // Coalesce panel handoffs and wait until Qt has updated isVisible().
  struct PanelChanges final : QTimer {
    bool eventFilter(QObject *, QEvent *event) override;
  } panelChanges;
  Updates updates{manager};
  Events events;
  QTimer goalTimer;
  QList<Event> goalBatch;
  void flushGoal();
  void publish(const QList<Event> &batch, const QJsonObject &match,
               bool phaseChanged, bool wasReady, const QString &event);
  std::unique_ptr<EventTrace> trace;
  Feed feed;
  GameSetup::Connection connection;
  SnapshotRate rate;
  BoostMonitor boostMonitor;
  Metrics metrics;
  qint64 packets = 0, invalid = 0;
  QString watched;
  QStringList visibilityHistory;
  bool gameReady = false;
  bool trackPlayers = false, trackRoster = false, visible = true;
  QPointer<Plugin> demoTracker;
  std::optional<Preview> preview;
  QString previewId;
  bool reloadPending = false;
  Editor *editor = nullptr;
  QPointer<Editor> closingEditor;
  std::map<QScreen *, std::unique_ptr<Editor>> drafts;
  Focus::Gate focus;
  ShortcutSwitch enableShortcuts;
  std::unique_ptr<QObject> shortcutOwner;
  QObject focusOwner;
  friend class Settings;
  std::unique_ptr<Settings> settings;
  friend class Launcher;
  std::unique_ptr<Launcher> launcher;
  QString applyProfile(const QString &name);
  QString applyShortcut(const QString &args);
  void identityChanged(const QString &previous);
  bool clearHistory();

  void configureMotion(const QString &name);
  void updateSubscriptions();
  void updatePluginCommands();
  void installShortcuts();
  void suspendEditor();
  void refitEditor();
  void edit();
  bool enabled(const Plugin &plugin) const;
  QWidget *openPanel();
  void showHud();
  void arrange(bool display = true);
  QList<Event> observe(const QString &event, const QJsonObject &data);
  int validatePlugin(const QString &id);
  void playScenario(const QString &name);
  void send(const QString &event, const QJsonObject &data);
  QString stats() const;
  bool saveMetrics();
  int capture();

  void watchMonitors();
  void watchScreen(QScreen *screen);
  void selectScreen(QScreen *screen, QRect client = {});
  static QJsonObject screenInfo(const QScreen *screen);

  QMap<QString, QString> arguments(const QStringList &words);
  QString gameInfo() const;
  QString confirmation(const QString &cmd);
  void execute(const QString &cmd);
};

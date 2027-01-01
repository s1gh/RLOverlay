#include "animationprofiles.h"
#include "overlay.h"
#include "settings.h"
#include "shortcutrecorder.h"
#include "widgetpreview.h"
#include <QApplication>
#include <QButtonGroup>
#include <QFontDatabase>
#include <QIcon>
#include <QKeyEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QSlider>
#include <QVBoxLayout>
#include <algorithm>

#include "settingscontrols.h"

using namespace SettingsControls;

Settings::Roster Settings::roster() const {
  auto players = app.profile.accounts();
  // Keep the rows under the pointer stable if the game reorders its scoreboard.
  std::sort(players.begin(), players.end());
  return {!app.live || app.feed.connected(), app.profile.inReplay(),
          !app.profile.api.state.isEmpty(), players};
}

bool Settings::playerNoticeVisible() const {
  return playerNotice && playerNotice->isVisible();
}

void Settings::updatePlayerNotice(bool reposition) {
  if (!waitingForPlayer && !playerNotice)
    return;
  const auto &key = app.shortcuts.bindings().front();
  const auto &api = app.profile.api;
  if (!api.player.isEmpty() || key.key.isEmpty() ||
      app.cli.isSet("no-shortcuts")) {
    waitingForPlayer = false;
    playerNotice.reset();
    return;
  }

  const bool canShow = app.focus.active && app.visible && app.target &&
                       !app.editor && !app.console.isVisible();
  if (!canShow) {
    if (playerNotice)
      playerNotice->hide();
    return;
  }
  const auto next = roster();
  if (!next.connected || next.accounts.isEmpty() || api.phase == "ended" ||
      api.phase == "podium") {
    playerNotice.reset();
    return;
  }

  if (waitingForPlayer) {
    waitingForPlayer = false;
    playerNotice =
        makePlayerNotice(key.text(), *app.console.appearance().theme);
    // Roster changes must never restart the shortcut override.
    QTimer::singleShot(10000, playerNotice.get(),
                       [this] { playerNotice.reset(); });
  }

  if (next != displayed) {
    displayed = next;
    const bool single = next.accounts.size() == 1;
    const auto &[id, name] = next.accounts.front();
    auto *title = playerNotice->findChild<QLabel *>("detected");
    auto *account = playerNotice->findChild<QLabel *>("accountName");
    auto *platform = playerNotice->findChild<QLabel *>("platform");
    title->setText(single ? "Player detected" : "Player setup");
    platform->setText(single ? platform->fontMetrics().elidedText(
                                   id.section('|', 0, 0), Qt::ElideRight, 104)
                             : QString());
    const auto text =
        single ? (name.isEmpty() ? "Unnamed player" : name.simplified())
               : QString("%1 players detected").arg(next.accounts.size());
    account->setText(account->fontMetrics().elidedText(
        text, Qt::ElideRight, playerNotice->width() - 38));
    playerNotice->findChild<QLabel *>("review")->setText(
        single ? "Review account" : "Choose your account");
  }

  if (reposition || !playerNoticeVisible()) {
    const int x = app.hudSize().width() - playerNotice->width() - 24;
    positionWindow(*playerNotice, {qMax(0, x), 24}, false);
    playerNotice->show();
  }
}

void Settings::updatePlayers() {
  if (!isVisible())
    return updatePlayerNotice(false);
  if (page == PlayerPage && !pending && roster() != displayed)
    refresh();
}

void Settings::playerSetup(QVBoxLayout *body) {
  body->setContentsMargins(0, 0, 0, 0);
  auto *steps = playerIntro(body, width());
  steps->setSpacing(0);
  auto *title = label("Choose your account", "setupTitle");
  title->setWordWrap(false);
  steps->addWidget(title);
  auto step = [steps](int number, const QString &heading,
                      const QString &detail) {
    steps->addSpacing(number == 1 ? 26 : 24);
    auto *line = row(steps);
    line->setSpacing(14);
    auto *digit = label(QString::number(number),
                        number == 1 ? "firstStep" : "stepNumber");
    digit->setFixedSize(28, 28);
    digit->setAlignment(Qt::AlignCenter);
    line->addWidget(digit, 0, Qt::AlignTop);
    auto *info = new QVBoxLayout;
    info->setSpacing(5);
    info->addWidget(label(heading, "stepTitle"));
    info->addWidget(label(detail, "stepDetail"));
    line->addLayout(info);
  };

  const auto &shortcut = app.shortcuts.bindings().front();
  const bool hasKey = !shortcut.key.isEmpty() && !app.cli.isSet("no-shortcuts");
  step(1, "Enter Free Play", "A private match with bots works too.");
  step(2, "Return to player setup",
       hasKey ? "Press " + shortcut.text() + " when prompted."
              : "Open the console and choose Settings.");
  step(3, "Confirm your account", "Select “This is me” beside your name.");
  steps->addStretch();

  if (!desktop) {
    done->hide();
    backToGame->show();
  }
  if (app.live) {
    setupStatus->show();
    message->setText("Port " + QString::number(app.connection.port));
  }
}

// Use the same platform marks as Déjà Vu, even when that plugin is disabled.
struct PlayerPlatform {
  QString brand;
  QIcon icon;
};

static PlayerPlatform playerPlatform(const QString &id) {
  const auto platform = id.section('|', 0, 0);
  static const QMap<QString, QString> aliases{
      {"psn", "playstation"},      {"ps4", "playstation"},
      {"ps5", "playstation"},      {"sony", "playstation"},
      {"xboxone", "xbox"},         {"xbl", "xbox"},
      {"xboxseries", "xbox"},      {"xsx", "xbox"},
      {"nswitch", "switch"},       {"nintendo", "switch"},
      {"nintendoswitch", "switch"}};
  static const QMap<QString, QString> names{{"steam", "Steam"},
                                            {"epic", "Epic Games"},
                                            {"switch", "Nintendo Switch"},
                                            {"playstation", "PlayStation"},
                                            {"xbox", "Xbox"}};
  const auto key = aliases.value(platform.toLower(), platform.toLower());
  return {names.value(key, platform),
          names.contains(key) ? QIcon(":/assets/platforms/" + key + ".svg")
                              : QIcon()};
}

static QWidget *playerBadge(const QString &id, const QString &name,
                            bool large) {
  const auto [brand, mark] = playerPlatform(id);
  auto *badge = new QWidget;
  badge->setToolTip(id);
  auto *line = new QHBoxLayout(badge);
  line->setContentsMargins(0, 0, 0, 0);
  line->setSpacing(large ? 14 : 10);
  const int size = large ? 54 : 34;
  auto *icon = label({}, "playerBadge");
  icon->setFixedSize(size, size);
  icon->setAlignment(Qt::AlignCenter);
  icon->setAccessibleName(brand);
  if (!mark.isNull())
    icon->setPixmap(mark.pixmap(size - 14, size - 14));
  else
    icon->setText(brand.left(1).toUpper());
  line->addWidget(icon);
  auto *details = new QVBoxLayout;
  details->setSpacing(2);
  const auto title = name.isEmpty() ? brand + " account" : name;
  auto *heading = label(title, large ? "playerName" : "rowTitle");
  heading->setMinimumWidth(0);
  heading->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  details->addWidget(heading);
  if (!name.isEmpty())
    details->addWidget(label(brand, "hint"));
  line->addLayout(details, 1);
  return badge;
}

// Render the emblem once when the selected account changes.
static QPixmap accountEmblem(const PlayerPlatform &platform, int width,
                             qreal scale, const Theme &theme) {
  QPixmap art(QSize(width, 190) * scale);
  art.setDevicePixelRatio(scale);
  art.fill(Qt::transparent);
  QPainter painter(&art);
  painter.setPen(QColor(theme.hover));
  for (int x = 14; x < width - 8; x += 14)
    for (int y = 14; y < 190; y += 14)
      painter.drawPoint(x, y);
  painter.setRenderHint(QPainter::Antialiasing);
  painter.translate(width / 2, 106);
  painter.setBrush(QColor(theme.base));
  painter.setPen(QPen(QColor(theme.border), 1.3));
  painter.drawEllipse(QPoint(), 66, 66);
  painter.setPen(QPen(QColor(theme.accent), 3));
  painter.drawArc(QRect(-66, -66, 132, 132), 36 * 16, 72 * 16);
  const QRect mark(-45, -45, 90, 90);
  if (!platform.icon.isNull())
    platform.icon.paint(&painter, mark);
  else {
    painter.setFont(QFont("Fira Sans", 32, QFont::Bold));
    painter.drawText(mark, Qt::AlignCenter, platform.brand.left(1).toUpper());
  }
  return art;
}

static QWidget *accountCard(const QString &id, const QString &name, int width,
                            QPushButton *plugins, QPushButton *clear,
                            const Theme &theme) {
  const auto platform = playerPlatform(id);
  auto *card = new QFrame;
  card->setObjectName("playerCard");
  card->setFixedSize(width, 430);
  card->setToolTip(id);
  auto *box = new QVBoxLayout(card);
  box->setContentsMargins(6, 4, 6, 40);
  box->setSpacing(0);
  auto *icon = label({}, "accountEmblem");
  icon->setPixmap(
      accountEmblem(platform, width - 16, card->devicePixelRatioF(), theme));
  icon->setAccessibleName(platform.brand);
  box->addWidget(icon, 0, Qt::AlignHCenter);
  const auto title = name.isEmpty() ? platform.brand + " account" : name;
  auto *heading = label({}, "playerName");
  auto font = heading->font();
  font.setPixelSize(28);
  font.setBold(true);
  heading->setFont(font);
  heading->setText(
      heading->fontMetrics().elidedText(title, Qt::ElideRight, width - 32));
  heading->setToolTip(title + "\n" + id);
  heading->setWordWrap(false);
  box->addSpacing(6);
  box->addWidget(heading, 0, Qt::AlignHCenter);
  box->addSpacing(6);
  box->addWidget(label("Selected account", "connected"), 0, Qt::AlignHCenter);
  box->addStretch();
  for (auto *control : {plugins, clear}) {
    control->setFixedSize(qMin(245, width - 32), 38);
    box->addWidget(control, 0, Qt::AlignHCenter);
    box->addSpacing(6);
  }
  return card;
}

void Settings::selectPlayer(const QString &id) {
  const auto current = app.profile.api.player;
  const auto error = app.profile.selectAccount(id);
  if (!error.isEmpty())
    return refresh(error);
  app.identityChanged(current);
  refresh(id.isEmpty() ? "Selection cleared. Saved records are unchanged."
          : app.live   ? "Account saved on this device."
                       : "Player selected for this test session.");
}

void Settings::connectionStatus(QHBoxLayout *head) {
  const bool online = displayed.connected;
  const auto port = QString::number(app.connection.port);
  head->addWidget(label(online ? "●  Connected" : "●  Connecting",
                        online ? "connected" : "waiting"));
  head->addWidget(label("Port " + port, "hint"));
  if (online && displayed.inMatch) {
    // A silent connection must also update its age. Stop with the page.
    auto *status = label({}, "hint");
    status->setWordWrap(false);
    // Reserve three digits and a decimal, but let longer connection messages
    // grow.
    status->setMinimumWidth(
        status->fontMetrics().horizontalAdvance("888.8 Hz"));
    status->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    head->addWidget(status);
    auto *timer = new QTimer(status);
    auto updateRate = [this, status] {
      const auto text = app.rate.description(app.metrics.elapsed());
      if (text != status->text())
        status->setText(text);
    };
    connect(timer, &QTimer::timeout, status, updateRate);
    timer->start(1000);
    updateRate();
  }
}

void Settings::connectionHelp(QVBoxLayout *body) {
#ifdef Q_OS_LINUX
  if (app.live) {
    body->addWidget(label("Waiting for Rocket League", "stepTitle"));
    body->addWidget(label("Start Rocket League or check the port in Game "
                          "setup. RLOverlay retries every two seconds."));
    body->addWidget(button(
                        "Open game setup", "openGameSetup",
                        [this] { openGameSetup(); },
                        "primary"),
                    0, Qt::AlignLeft);
    return;
  }
#endif
  body->addWidget(label("Check your Stats API settings", "rowTitle"));
  body->addWidget(
      label("Close Rocket League. In the installation folder, open "
            "TAGame/Config/TAStatsAPI.ini. "
            "If it’s missing, open DefaultStatsAPI.ini in the same folder."));
  body->addWidget(
      label("Try 60 Hz for live widgets and match WebPort to the overlay. "
            "Keep Port and WebPort different."));
  auto *config =
      label("[TAGame.MatchStatsExporter_TA]\nPacketSendRate=60\nWebPort=" +
                QString::number(app.connection.port),
            "config");
  config->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
  config->setTextInteractionFlags(Qt::TextSelectableByMouse);
  body->addWidget(config);
  body->addWidget(label("Restart Rocket League after editing. RLOverlay "
                        "retries every two seconds."));
}

// Return the space beside the account card for the roster or setup guidance.
QVBoxLayout *Settings::selectedAccount(QVBoxLayout *body) {
  const auto current = app.profile.api.player;
  auto *clear = button(
      "Clear selection", "clearPlayer",
      [this] {
        ask("Clear the selected account? Saved records will be kept.",
            [this] { selectPlayer({}); });
      },
      "quiet");
  auto *plugins = button(
      "Choose plugins", "choosePlugins",
      [this] { tabs->findChild<QPushButton *>("page-0")->click(); }, "primary");
  auto *split = new QBoxLayout(width() >= 760 ? QBoxLayout::LeftToRight
                                              : QBoxLayout::TopToBottom);
  body->addLayout(split);
  split->setSpacing(width() >= 900 ? 44 : 24);
  const int cardWidth = qBound(270, width() * 37 / 100, 346);
  split->addWidget(accountCard(current, app.profile.playerName(), cardWidth,
                               plugins, clear, *app.console.appearance().theme),
                   0, Qt::AlignTop | Qt::AlignHCenter);
  auto *right = new QVBoxLayout;
  right->setSpacing(12);
  split->addLayout(right, 1);
  // Keep connection details below the instructions or the live roster.
  auto *content = new QVBoxLayout;
  content->setSpacing(12);
  right->addLayout(content);
  right->addStretch();
  if (app.live) {
    separator(right);
    connectionStatus(row(right, "Stats API"));
    right->addSpacing(16);
  }
  return content;
}

void Settings::playerPage(QVBoxLayout *body) {
  displayed = roster();
  const auto current = app.profile.api.player;
  const bool setup = current.isEmpty();
  if (setup && displayed.connected && !displayed.inMatch && !displayed.replay)
    return playerSetup(body);

  const bool single = displayed.connected && !displayed.replay &&
                      displayed.accounts.size() == 1 &&
                      (setup || displayed.accounts.first().first == current);
  if (setup) {
    auto *head = row(body);
    head->addWidget(label("Choose your account", "title"), 1);
    if (app.live)
      connectionStatus(head);
    body->addWidget(label(app.live
                              ? "Track your results, personal bests and "
                                "previous opponents on this device."
                              : "Choose a sample player to try personal stats. "
                                "Your live account stays unchanged."));
    separator(body);
  } else {
    body = selectedAccount(body);
  }
  if (!displayed.connected) {
#ifdef Q_OS_LINUX
    if (setup && app.live) {
      auto *intro = playerIntro(body, width());
      connectionHelp(intro);
      intro->addStretch();
      return;
    }
#endif
    return connectionHelp(body);
  }
  const bool showIntro =
      single || displayed.accounts.isEmpty() || displayed.replay;
  if (!setup && showIntro) {
    auto *pitch = label({}, "playerField");
    const int w = qBound(250, width() * 36 / 100, 337);
    pitch->setPixmap(
        QIcon(":/assets/player-field.svg").pixmap(w, w * 230 / 360));
    body->addWidget(pitch, 0, Qt::AlignHCenter);
    body->addWidget(label("Switch accounts", "switchTitle"));
    const auto hint =
        displayed.replay ? "You can switch accounts when live play resumes."
        : displayed.inMatch
            ? "Other accounts will appear here when they join the match."
            : "Enter Free Play or join a match, then return here to select a "
              "different player.";
    body->addWidget(label(hint, "switchDetail"));
    return;
  }
  auto choose = [this, setup, current, single](const QString &id,
                                               const QString &name) {
    const bool isCurrent = id == current;
    auto *pick = button(
        isCurrent ? "Selected"
        : setup   ? "This is me"
                  : "Switch",
        "player-" + id, [this, id] { selectPlayer(id); },
        single && setup ? "primary" : "");
    pick->setAccessibleName(pick->text() + " " + name + " " + id);
    pick->setMinimumWidth(118);
    pick->setEnabled(!isCurrent);
    return pick;
  };
  if (showIntro) {
    auto *copy = playerIntro(body, width());
    if (displayed.replay) {
      copy->addWidget(label("Replay in progress", "waitingTitle"));
      copy->addWidget(label("You can choose a player when live play resumes.",
                            "waitingText"));
    } else if (single) {
      const auto &[id, name] = displayed.accounts.first();
      copy->addWidget(label("IS THIS YOU?", "section"));
      copy->addWidget(playerBadge(id, name, true));
      auto *actions = row(copy);
      actions->addWidget(choose(id, name));
      actions->addStretch();
    } else {
      copy->addWidget(label("Waiting for players", "waitingTitle"));
      copy->addWidget(label(
          "Players will appear when Rocket League sends their account details.",
          "waitingText"));
    }
    copy->addStretch();
    return;
  }
  body->addWidget(label("PLAYERS IN THIS MATCH", "section"));
  for (const auto &[id, name] : displayed.accounts) {
    auto *line = row(body);
    line->addWidget(playerBadge(id, name, false), 1);
    line->addWidget(choose(id, name));
  }
}

void Settings::dataPage(QVBoxLayout *body) {
  auto *head = row(body);
  head->addWidget(
      label(allAccounts ? "All accounts" : "Player records", "title"));
  const auto account = app.profile.api.player;
  if (!allAccounts && !account.isEmpty()) {
    const auto name = app.profile.playerName();
    auto *player =
        label(name.isEmpty() ? account.section('|', 0, 0) + " account"
                             : name + "  ·  " + account.section('|', 0, 0),
              "connected");
    player->setToolTip(account);
    head->addWidget(player);
  }
  head->addStretch();
  head->addWidget(
      button(allAccounts ? "Back to player records" : "Manage all accounts",
             "dataScope", [this] {
               allAccounts = !allAccounts;
               refresh();
             }));
  if (allAccounts)
    return pluginStoragePage(body);
  if (account.isEmpty()) {
    auto *intro = playerIntro(body, width());
    intro->addWidget(label("Choose a player first", "waitingTitle"));
    intro->addWidget(label(
        "Select your Rocket League account to view or clear its saved records.",
        "waitingText"));
    intro->addWidget(
        button(
            "Choose player", "chooseDataPlayer",
            [this] { tabs->findChild<QPushButton *>("page-3")->click(); },
            "primary"),
        0, Qt::AlignLeft);
    intro->addStretch();
    return;
  }
  body->addWidget(label(app.live ? "Only this player’s records will change. "
                                   "Your HUD and plugin settings stay the same."
                                 : "These are test records for this player. "
                                   "Your live data stays the same."));

  // Keep each plugin's actions together, with the broadest reset last.
  auto section = [body](const QString &name) {
    separator(body);
    auto *line = row(body);
    auto *heading = label(name, "stepTitle");
    heading->setFixedWidth(186);
    heading->setMinimumHeight(35);
    line->addWidget(heading, 0, Qt::AlignTop);
    auto *actions = new QVBoxLayout;
    actions->setSpacing(7);
    line->addLayout(actions, 1);
    return actions;
  };
  auto addAction = [](QVBoxLayout *group, const QString &detail,
                      QPushButton *action) {
    auto *line = row(group);
    line->addWidget(label(detail), 1);
    action->setMinimumWidth(174);
    line->addWidget(action);
  };
  addAction(
      section("Encounter history"), "Forget past opponents. Keep your notes.",
      button(
          "Clear history", "clearHistory",
          [this, account] {
            ask("Clear encounter history for this player? Opponent notes will "
                "be kept.",
                [this, account] {
                  refresh(account == app.profile.api.player &&
                                  app.clearHistory()
                              ? "History cleared. Notes were kept."
                              : "Could not clear history.");
                });
          },
          "danger"));

  for (const auto &plugin : app.manager.active) {
    if (!plugin->error.isEmpty() || !plugin->consoleCommands.contains("reset"))
      continue;
    const auto command = plugin->commandName("reset");
    const auto title = plugin->title;
    const auto description = plugin->consoleCommands.value("reset");
    auto choices = plugin->complete("reset", {});
    choices.remove(""); // Console hints aren't reset actions.
    auto *group = section(title);
    auto args = choices.keys();
    if (args.isEmpty())
      args << QString();
    if (args.removeOne("all"))
      args << "all";
    for (const auto &arg : args) {
      const auto cmd = (command + " " + arg).trimmed();
      const auto detail = choices.value(arg, description);
      auto *reset = button(
          plugin->resetButton(arg), "reset-" + cmd,
          [this, cmd, title, detail, account] {
            ask(title + "   /   " + detail + "? This can’t be undone.",
                [this, cmd, account] {
                  if (app.profile.api.player != account)
                    return refresh("Player changed. Nothing was cleared.");
                  auto reply = app.manager.execute(cmd);
                  app.updatePluginCommands();
                  refresh(reply);
                });
          },
          "danger");
      addAction(group, detail + ".", reset);
    }
  }
}

void Settings::pluginStoragePage(QVBoxLayout *body) {
  body->addWidget(label(app.live ? "Clearing a plugin deletes its saved data "
                                   "for every player on this device."
                                 : "Clearing a plugin deletes test data for "
                                   "every player. Live records stay the same.",
                        "waiting"));
  body->addWidget(label("Player selection, encounter history, plugin settings "
                        "and HUD presets are kept."));
  separator(body);
  const auto plugins = app.manager.catalog();
  for (auto [id, info] : plugins.asKeyValueRange()) {
    const auto title = info.title.isEmpty() ? id : info.title;
    const bool empty = app.manager.storageFor(id).isEmpty();
    auto *line = row(body, title);
    line->addWidget(label(empty ? "No saved data" : "Saved data", "hint"));
    auto *clear = button(
        "Clear data", "clear-" + id,
        [this, id, title] {
          const auto scope = app.live ? " data" : " test data";
          ask("Delete " + title + scope +
                  " for all accounts? This can’t be undone.",
              [this, id, title] {
                auto error = app.manager.load(id, {}, true);
                refresh(error.isEmpty()
                            ? title + " data cleared for all accounts."
                            : error);
                raise();
              });
        },
        "danger");
    clear->setEnabled(!empty);
    line->addWidget(clear);
  }
}

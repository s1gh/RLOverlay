#include "animationprofiles.h"
#include "applog.h"
#include <QDesktopServices>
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
          !app.profile.api.state.isEmpty(), players, app.profile.api.player};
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
        makePlayerNotice(key.display(), *app.console.appearance().theme);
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
  if (page == PlayerPage && !pending && roster() != displayed) {
    if (refreshPlayer)
      refreshPlayer();
    else
      refresh();
  }
}

void Settings::playerSetup(QVBoxLayout *body) {
  auto *steps = playerIntro(body);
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
  if (!desktop)
    step(2, "Return to player setup",
         hasKey ? "Press " + shortcut.display() + " when prompted."
                : "Open the console and choose Settings.");
  step(desktop ? 2 : 3, "Confirm your account",
       "Select “This is me” when your name appears here.");
  steps->addStretch();

  if (!desktop) {
    done->hide();
    backToGame->show();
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

// The painting is decorative. All identity and action controls remain native.
class StadiumProfile final : public QWidget {
  const QPixmap stadium{":/assets/player-stadium.png"};
  const PlayerPlatform platform;
  QLabel *mark, *name;
  QVBoxLayout *column;
  QPushButton *details;
  QLineEdit *identifier;
  QHBoxLayout *actions;
  QString title;
  int verticalInset = 0;

  bool eventFilter(QObject *object, QEvent *event) override {
    if (event->type() == QEvent::Resize)
      setFixedHeight(
          qMax(300, static_cast<QWidget *>(object)->height() - verticalInset));
    return QWidget::eventFilter(object, event);
  }

  void paintEvent(QPaintEvent *) override {
    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.fillRect(rect(), QColor("#041124"));
    if (stadium.isNull())
      return;
    // Anchor the car on the right and keep the wheels visible on wide screens.
    const auto size =
        stadium.size().scaled(this->size(), Qt::KeepAspectRatioByExpanding);
    QRect target((width() - size.width()) * 2 / 5,
                 (height() - size.height()) * 3 / 4, size.width(),
                 size.height());
    p.drawPixmap(target, stadium);
    QLinearGradient shade(0, 0, width() * .6, 0);
    shade.setColorAt(0, QColor(2, 13, 29, 225));
    shade.setColorAt(.62, QColor(2, 13, 29, 155));
    shade.setColorAt(1, Qt::transparent);
    p.fillRect(rect(), shade);
  }

  void resizeEvent(QResizeEvent *) override {
    const int inset = qBound(18, width() / 20, 128);
    const int available = qMax(310, width() * 42 / 100);
    const int unit = qBound(14, qMin(width() / 61, height() / 24), 32);
    column->setContentsMargins(inset, 16, width() - available - inset, 16);
    column->setSpacing(unit / 2);
    actions->setSpacing(unit);
    const int icon = unit * 2;
    mark->setPixmap(
        platform.icon.pixmap(QSize(icon, icon), devicePixelRatioF()));
    int px = 4 * unit;
    auto font = name->font();
    font.setBold(true);
    do {
      font.setPixelSize(px);
      if (QFontMetrics(font).horizontalAdvance(title) <= available)
        break;
      px -= 2;
    } while (px >= 2 * unit);
    const auto style = QString(R"(
      QLabel#playerName {color:white;font-size:%1px;font-weight:700;}
      QLabel#accountPlatform {color:white;font-size:%2px;font-weight:700;letter-spacing:2px;}
      QPushButton {font-size:%2px;font-weight:600;}
      QPushButton#accountDetails {color:#b8cee5;padding:4px 0;text-align:left;}
      QPushButton#accountDetails:hover {color:white;background:transparent;}
      QPushButton#switchPlayer {background:rgba(3,17,30,185);color:white;border:2px solid #7ce5ce;}
      QPushButton#switchPlayer:hover {background:#20424d;}
      QPushButton#switchPlayer:focus {border-color:white;}
    )")
                           .arg(font.pixelSize())
                           .arg(unit);
    if (styleSheet() != style)
      setStyleSheet(style);
    name->setText(
        name->fontMetrics().elidedText(title, Qt::ElideRight, available));
    for (int i = 0; i < actions->count(); ++i)
      actions->itemAt(i)->widget()->setFixedHeight(unit * 3);
  }

public:
  // The editor adds scrollable content below the full viewport-sized banner.
  void followViewport(QWidget *viewport, QMargins margins) {
    verticalInset = margins.top() + margins.bottom();
    setFixedHeight(qMax(300, viewport->height() - verticalInset));
    viewport->installEventFilter(this);
  }

  StadiumProfile(const QString &id, const QString &displayName,
                 QPushButton *plugins, QPushButton *change, QWidget *controls)
      : platform(playerPlatform(id)) {
    setObjectName("playerCard");
    setMinimumHeight(300);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *frame = new QVBoxLayout(this);
    frame->setContentsMargins(0, 0, 0, 0);
    frame->setSpacing(0);
    column = new QVBoxLayout;
    frame->addLayout(column, 1);
    if (controls) {
      auto *footer = row(frame);
      footer->setContentsMargins(12, 0, 16, 14);
      footer->addStretch();
      footer->addWidget(controls);
    }
    frame->setSizeConstraint(QLayout::SetNoConstraint);
    setMinimumWidth(340);
    column->addStretch();
    auto *brand = row(column);
    mark = label({}, "playerPlatformIcon");
    brand->addWidget(mark);
    // Showing a parentless label briefly opens a separate window.
    mark->setVisible(!platform.icon.isNull());
    brand->addWidget(label(platform.brand.toUpper(), "accountPlatform"));
    brand->addStretch();
    title = displayName.isEmpty() ? "Name pending" : displayName;
    name = label(title, "playerName");
    name->setWordWrap(false);
    name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    name->setToolTip(title);
    name->setAccessibleName(title);
    column->addWidget(name);
    if (displayName.isEmpty())
      column->addWidget(label("Enter Free Play to update your display name."));
    details = button("Account details  ›", "accountDetails", {}, "quiet");
    details->setCheckable(true);
    column->addWidget(details, 0, Qt::AlignLeft);
    identifier = new QLineEdit;
    identifier->setObjectName("accountId");
    identifier->setAccessibleName("Rocket League player ID");
    identifier->setReadOnly(true);
    identifier->hide();
    column->addWidget(identifier);
    connect(details, &QPushButton::toggled, this, [this, id](bool open) {
      details->setText(open ? "Hide account details  ‹" : "Account details  ›");
      identifier->setText(open ? id : QString());
      identifier->setCursorPosition(0);
      identifier->setVisible(open);
    });
    column->addSpacing(16);
    actions = row(column);
    actions->addWidget(plugins, 1);
    actions->addWidget(change, 1);
    column->addStretch();
  }
};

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

void Settings::connectionStatus(QHBoxLayout *head, QPushButton *advanced) {
  const bool online = displayed.connected;
  auto *state = label(online ? "●  Connected" : "●  Connecting",
                      online ? "connected" : "waiting");
  state->setWordWrap(false);
  head->addWidget(state);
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
    status->setVisible(advanced->isChecked());
    connect(advanced, &QPushButton::toggled, status, &QLabel::setVisible);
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

// Keep the switcher open as the live roster changes.
QVBoxLayout *Settings::selectedAccount(QVBoxLayout *body, QWidget *controls) {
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
  auto *change = button("Switch account", "switchPlayer", {});
  auto *hero = new StadiumProfile(current, app.profile.playerName(), plugins,
                                  change, controls);
  body->addWidget(hero, 1);
  auto *picker = new QWidget;
  body->addWidget(picker);
  auto *list = new QVBoxLayout(picker);
  list->setContentsMargins(0, desktop ? 12 : 0, 0, 0);
  list->setSpacing(12);
  auto *head = row(list, "Switch account");
  head->addWidget(clear);
  auto *back = button("Back to profile", "backToProfile", {});
  head->addWidget(back);
  auto show = [this, hero, picker](bool switching) {
    switchingAccount = switching;
    if (switching) {
      hero->findChild<QPushButton *>("accountDetails")->setChecked(false);
      if (auto *edit = hero->findChild<QPushButton *>("editConnection"))
        edit->setChecked(false);
    }
    hero->setVisible(!switching);
    picker->setVisible(switching);
  };
  show(switchingAccount);
  connect(change, &QPushButton::clicked, picker, [show, back] {
    show(true);
    back->setFocus();
  });
  connect(back, &QPushButton::clicked, hero, [show, change] {
    show(false);
    change->setFocus();
  });
  return list;
}

// Keep the form alive when resizing or receiving a new roster.
void Settings::arrangeSetup(QWidget *content) {
  auto *column = content->findChild<QWidget *>("setupSteps");
  if (!column)
    return;
  const bool onboarding = !displayed.connected && displayed.selected.isEmpty();
  auto *line = content->findChild<QHBoxLayout *>("setupLine");
  column->setMaximumWidth(onboarding ? 660 : QWIDGETSIZE_MAX);
  line->setAlignment(column, onboarding ? Qt::AlignVCenter : Qt::Alignment());
  auto *pitch = content->findChild<QLabel *>("setupField");
  const bool illustrate = onboarding && width() >= 1180;
  pitch->setVisible(illustrate);
  if (illustrate) {
    line->setSpacing(qBound(40, width() / 18, 96));
    const int w = qMin(680, width() * 36 / 100);
    if (pitch->width() != w || pitch->pixmap().isNull()) {
      pitch->setFixedWidth(w);
      pitch->setPixmap(
          QIcon(":/assets/player-field.svg").pixmap(w, w * 230 / 360));
    }
  }
}

void Settings::playerPage(QVBoxLayout *body) {
  displayed = roster();
  if (!app.live) {
    accountPage(body);
    return;
  }

  auto *line = new QHBoxLayout;
  line->setObjectName("setupLine");
  body->addLayout(line);
  auto *column = new QWidget;
  column->setObjectName("setupSteps");
  line->addStretch();
  line->addWidget(column, 1);
  auto *pitch = label({}, "setupField");
  pitch->setAlignment(Qt::AlignCenter);
  line->addWidget(pitch);
  line->addStretch();
  auto *steps = new QVBoxLayout(column);
  steps->setContentsMargins(0, 0, 0, 0);
  steps->setSpacing(12);
  const bool profile = !displayed.selected.isEmpty();
  auto *controls = new QWidget;
  auto *header = new QHBoxLayout(controls);
  header->setContentsMargins(0, 0, 0, 0);
  header->setSpacing(10);
  auto *title = profile ? nullptr : label({}, "title");
  if (profile) {
    controls->setObjectName("profileConnection");
    controls->setAttribute(Qt::WA_StyledBackground);
    controls->setStyleSheet(R"(
      #profileConnection {background:rgba(3,17,30,230);border-radius:8px;}
      #profileConnection QLabel {font-size:14px;color:#bed0e6;}
      #profileConnection #connected {color:#7ce5ce;}
      #profileConnection #waiting {color:#ffcf80;}
      #profileConnection #editConnection {font-size:14px;color:white;background:transparent;border:1px solid transparent;border-radius:6px;padding:7px 10px;}
      #profileConnection #editConnection:hover, #profileConnection #editConnection:checked {background:#193a40;color:#7ce5ce;}
      #profileConnection #editConnection:focus {border-color:#7ce5ce;}
    )");
    header->setContentsMargins(14, 4, 4, 4);
    header->setSizeConstraint(QLayout::SetFixedSize);
  } else {
    steps->addWidget(controls);
    header->addWidget(title, 1);
  }
  auto *status = new QHBoxLayout;
  status->setSpacing(10);
  header->addLayout(status);
  auto *toggle = button("Connection settings", "editConnection", {}, "quiet");
  toggle->setCheckable(true);
  header->addWidget(toggle);
  auto *editor = new QWidget;
  auto *form = new QVBoxLayout(editor);
  form->setContentsMargins(0, 0, 0, 0);
  if (!profile) {
    steps->addWidget(editor);
    separator(steps);
  }
  auto *account = new QVBoxLayout;
  steps->addLayout(account, 1);
  if (profile) {
    steps->addWidget(editor);
    toggle->setText("Connection settings  ▾");
    connect(toggle, &QPushButton::toggled, toggle, [toggle](bool open) {
      toggle->setText(open ? "Connection settings  ▴"
                           : "Connection settings  ▾");
    });
  }
  auto expand = [this, editor, form, toggle](bool open) {
    if (open && !form->count()) {
      form->addWidget(GameSetup::view(
          app.configDir + "/game.json", app.connection, toggle,
          GameSetup::installations(),
          [this] {
            app.feed.setPort(app.connection.port);
            if (app.launcher)
              app.launcher->connectionChanged();
            if (refreshPlayer)
              refreshPlayer();
          },
          *app.console.appearance().theme, desktop));
    }
    editor->setVisible(open);
  };
  auto showEditor = [this, expand, toggle] {
    expand(toggle->isChecked() ||
           (!displayed.connected && displayed.selected.isEmpty()));
  };
  connect(toggle, &QPushButton::toggled, editor, showEditor);
  if (profile) {
    auto *bar = scroll->verticalScrollBar();
    connect(bar, &QScrollBar::rangeChanged, editor,
            [this, editor, toggle, bar](int, int maximum) {
              if (maximum && !bar->value() && toggle->isChecked() &&
                  editor->isVisible())
                bar->setValue(
                    qMin(maximum,
                         toggle->mapTo(scroll->viewport(), QPoint()).y() - 12));
            });
  }
  refreshPlayer = [this, account, status, title, showEditor, toggle, body,
                   controls, profile] {
    displayed = roster();
    showEditor();
    if (title)
      title->setText(!displayed.connected && displayed.selected.isEmpty()
                         ? "1. Connect to Rocket League"
                         : "Rocket League");
    // Replace the two live sections without disturbing a path or port draft.
    auto clear = [](QBoxLayout *layout) {
      while (auto *old = layout->takeAt(0)) {
        old->widget()->hide();
        old->widget()->deleteLater();
        delete old;
      }
    };
    clear(status);
    connectionStatus(status, toggle);
    done->show();
    backToGame->hide();
    clear(account);
    auto *container = new QWidget;
    account->addWidget(container);
    auto *section = new QVBoxLayout(container);
    section->setContentsMargins(0, 0, 0, 0);
    section->setSpacing(12);
    accountPage(section, profile ? controls : nullptr);
    if (profile) {
      if (auto *hero = dynamic_cast<StadiumProfile *>(
              container->findChild<QWidget *>("playerCard")))
        hero->followViewport(scroll, body->contentsMargins());
    }
    arrangeSetup(body->parentWidget());
  };
  refreshPlayer();
}

void Settings::accountPage(QVBoxLayout *body, QWidget *controls) {
  const auto current = app.profile.api.player;
  const bool setup = current.isEmpty();
  if (setup && !displayed.connected) {
    body->addWidget(label("2. Choose your account", "title"));
    body->addWidget(label("Enter Free Play in Rocket League. When your name "
                          "appears here, select “This is me”."));
    return;
  }
  if (setup && !displayed.inMatch && !displayed.replay)
    return playerSetup(body);

  const bool single = displayed.connected && !displayed.replay &&
                      displayed.accounts.size() == 1 &&
                      (setup || displayed.accounts.first().first == current);
  const bool showIntro =
      single || displayed.accounts.isEmpty() || displayed.replay;
  if (!setup) {
    body = selectedAccount(body, controls);
  } else if (!showIntro) {
    body->addWidget(label("Choose your account", "title"));
    body->addWidget(label(app.live
                              ? "Track your results, personal bests and "
                                "previous opponents on this device."
                              : "Choose a sample player to try personal stats. "
                                "Your live account stays unchanged."));
    separator(body);
  }
  if (!displayed.connected) {
    body->addWidget(label("Waiting for Rocket League", "stepTitle"));
    body->addWidget(
        label("Start the game to use this account. To switch accounts, enter "
              "Free Play and select your name here."));
    body->addStretch();
    return;
  }
  if (!setup && showIntro) {
    const auto hint =
        displayed.replay ? "You can switch accounts when live play resumes."
        : displayed.inMatch
            ? "Other accounts will appear here when they join the match."
            : "Enter Free Play or join a match, then return here to select a "
              "different player.";
    body->addWidget(label(hint));
    body->addStretch();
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
    auto *copy = playerIntro(body);
    if (displayed.replay) {
      copy->addWidget(label("Replay in progress", "waitingTitle"));
      copy->addWidget(label("You can choose a player when live play resumes.",
                            "waitingText"));
    } else if (single) {
      const auto &[id, name] = displayed.accounts.first();
      copy->addWidget(label(app.live ? "Is this your account?" : "Sample player",
                            "confirmTitle"));
      copy->addWidget(playerBadge(id, name, true));
      copy->addWidget(label(app.live
                                ? "Use this account to track your results and "
                                  "personal bests on this device."
                                : "Try personal stats with this sample player. "
                                  "Your live account stays unchanged.",
                            "stepDetail"));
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
  body->addStretch();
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
  head->addWidget(button("Open logs folder", "openLogs", [this] {
    const auto folder = AppLog::directory();
    if (folder.isEmpty() || !QDir().mkpath(folder) ||
        !QDesktopServices::openUrl(QUrl::fromLocalFile(folder)))
      message->setText("Could not open the logs folder. " + folder);
  }, "quiet"));
  head->addWidget(
      button(allAccounts ? "Back to player records" : "Manage all accounts",
             "dataScope", [this] {
               allAccounts = !allAccounts;
               refresh();
             }));
  if (allAccounts)
    return pluginStoragePage(body);
  if (account.isEmpty()) {
    auto *intro = playerIntro(body);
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

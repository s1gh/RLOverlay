#include "overlay.h"
#include "overviewform.h"
#include "settingscontrols.h"
#include "widgetpreview.h"
#include <QApplication>
#include <QButtonGroup>
#include <QClipboard>
#include <QFile>
#include <QGridLayout>
#include <QJsonArray>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QSettings>
#include <QTimeLine>
#include <QStyle>

using namespace SettingsControls;

namespace {
class BingoLobby final : public QFrame {
  struct Seat {
    QFrame *tile;
    QLabel *badge, *name, *role;
  };
  QList<Seat> seats;
  QLabel *count, *heading, *rules, *art, *instruction;
  QPushButton *start;
  QString currentMode;

public:
  explicit BingoLobby(Bingo &client) {
    setObjectName("bingoLobby");
    auto *panel = new QVBoxLayout(this);
    panel->setContentsMargins(18, 16, 18, 16);
    panel->setSpacing(14);
    auto *head = row(panel);
    auto *copy = new QVBoxLayout;
    copy->setSpacing(5);
    count = label({}, "overviewEyebrow");
    heading = label({}, "bingoRoomName");
    rules = label({}, "hint");
    copy->addWidget(count);
    copy->addWidget(heading);
    copy->addWidget(rules);
    head->addLayout(copy, 1);
    art = label({});
    art->setFixedSize(82, 82);
    head->addWidget(art);

    auto *players = row(panel);
    players->setSpacing(8);
    for (int i = 0; i < 3; ++i) {
      auto *tile = new QFrame;
      tile->setObjectName("bingoSeat");
      auto *line = new QHBoxLayout(tile);
      line->setContentsMargins(10, 10, 10, 10);
      line->setSpacing(9);
      auto *badge = label({}, "bingoInitial");
      badge->setFixedSize(34, 34);
      badge->setAlignment(Qt::AlignCenter);
      line->addWidget(badge);
      auto *identity = new QVBoxLayout;
      identity->setSpacing(2);
      auto *name = elidedLabel({}, "rowTitle");
      auto *role = label({}, "hint");
      identity->addWidget(name);
      identity->addWidget(role);
      line->addLayout(identity, 1);
      players->addWidget(tile, 1);
      seats.append({tile, badge, name, role});
    }
    separator(panel);
    auto *footer = row(panel);
    instruction = label({}, "hint");
    footer->addWidget(instruction, 1);
    start = button(
        "Start game", "startBingo", [&client] { client.start(); }, "primary");
    start->setMinimumWidth(138);
    footer->addWidget(start);
  }

  void present(const Bingo &client, const OverviewForm &form,
               const QString &title, const QString &playlist,
               const QString &level) {
    const auto &state = client.state();
    const auto mode = state.value("mode").toString();
    const auto roster = state.value("players").toArray();
    const int capacity = mode == "coop" ? 3 : 2;
    count->setText(
        QString("%1 OF %2 BINGO PLAYERS").arg(roster.size()).arg(capacity));
    heading->setText(title);
    QStringList settings;
    if (!playlist.isEmpty())
      settings << playlist + " playlist";
    if (!level.isEmpty())
      settings << level + " difficulty";
    rules->setText(settings.join("   ·   "));
    rules->setVisible(!settings.isEmpty());
    if (currentMode != mode) {
      currentMode = mode;
      const auto image = form.modeArtwork(mode);
      art->setVisible(!image.isNull());
      if (!image.isNull())
        art->setPixmap(image.scaled(art->size() * 2, Qt::KeepAspectRatio,
                                    Qt::SmoothTransformation));
    }
    bool hasOffline = false;
    for (int i = 0; i < seats.size(); ++i) {
      const auto &seat = seats[i];
      seat.tile->setVisible(i < capacity);
      const bool open = i >= roster.size();
      const auto player = roster.at(i).toObject();
      const auto name =
          open ? QString("Open slot") : player.value("name").toString();
      const bool online = player.value("connected").toBool(true);
      hasOffline |= !open && !online;
      const bool you = !open && i == client.playerIndex();
      seat.badge->setText(
          open || name.isEmpty()
              ? "+"
              : name.left(name.at(0).isHighSurrogate() ? 2 : 1).toUpper());
      seat.name->setAccessibleName(name);
      seat.name->setText(seat.name->fontMetrics().elidedText(
          name, Qt::ElideRight, seat.name->width()));
      seat.name->setToolTip(seat.name->text() == name ? QString() : name);
      QStringList role;
      if (open)
        role << (i == 2 ? "Optional" : "Waiting to join");
      else {
        if (you)
          role << "You";
        if (i == 0)
          role << "Host";
        if (!online)
          role << "Offline";
        else if (role.isEmpty())
          role << "Joined";
      }
      seat.role->setText(role.join(" · "));
      const QString kind = open      ? "open"
                           : !online ? "offline"
                           : you     ? "self"
                                     : "joined";
      if (seat.tile->property("seat").toString() != kind) {
        seat.tile->setProperty("seat", kind);
        for (QWidget *part :
             QList<QWidget *>{seat.tile, seat.badge, seat.name, seat.role}) {
          part->style()->unpolish(part);
          part->style()->polish(part);
          part->update();
        }
      }
    }
    start->setVisible(client.host());
    start->setEnabled(client.canStart());
    instruction->setText(
        !client.host() ? "Waiting for the host to start the game."
        : hasOffline   ? "A player is offline. Give them time to reconnect."
        : roster.size() < 2
            ? "Share the room code with a friend to get started."
        : roster.size() < capacity
            ? "Start with two or invite a third player now."
            : "Start when everyone is ready.");
  }
};

// The launcher uses the live HUD widget so both views share the same claims.
class BingoPlay final : public QWidget {
  WidgetPreview *card;
  QBoxLayout *split, *info;
  QWidget *guide, *divider;
  QLabel *game, *rules, *art, *section, *action, *description;
  QList<QLabel *> names, values;
  QString currentMode, instructions;
  bool wide = false;

  void explain(const QString &tip = {}) {
    action->setText(tip.isEmpty() ? "YOUR CARD" : "SQUARE DETAILS");
    description->setText(tip.isEmpty() ? instructions : tip);
  }

  bool eventFilter(QObject *target, QEvent *event) override {
    if (wide && !guide->isHidden()) {
      auto *cell = static_cast<QLabel *>(target);
      if (event->type() == QEvent::ToolTip)
        return true;
      if (event->type() == QEvent::Enter ||
          (event->type() == QEvent::ToolTipChange && cell->underMouse()))
        explain(cell->toolTip());
      else if (event->type() == QEvent::Leave)
        explain();
    }
    return false;
  }

  void resizeEvent(QResizeEvent *) override {
    const auto size = card->sample().original.size();
    const int gap = 16;
    wide = width() >= size.width() + gap + 192;
    split->setDirection(wide ? QBoxLayout::LeftToRight
                             : QBoxLayout::BottomToTop);
    info->setDirection(wide ? QBoxLayout::TopToBottom
                            : QBoxLayout::LeftToRight);
    info->setContentsMargins(16, wide ? 16 : 10, 16, wide ? 16 : 10);
    divider->setVisible(wide);
    guide->setVisible(wide);
    art->setVisible(wide && !art->pixmap().isNull());
    const int w =
        wide ? qBound(size.width(), width() * 64 / 100, width() - gap - 192)
             : qMin(width(), size.width());
    card->setMaximumWidth(wide ? w : QWIDGETSIZE_MAX);
    card->setFixedHeight(qRound(double(w) * size.height() / size.width()));
  }

public:
  explicit BingoPlay(WidgetPreview *preview) : card(preview) {
    setObjectName("bingoPlay");
    setMaximumWidth(900);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    split = new QBoxLayout(QBoxLayout::LeftToRight, this);
    split->setContentsMargins(0, 0, 0, 0);
    split->setSpacing(16);
    split->addWidget(card, 2, Qt::AlignTop);
    auto *panel = new QFrame;
    panel->setObjectName("bingoInfo");
    split->addWidget(panel, 1);
    info = new QBoxLayout(QBoxLayout::TopToBottom, panel);
    info->setSpacing(12);
    auto *heading = row(info);
    auto *copy = new QVBoxLayout;
    copy->setSpacing(4);
    game = label({}, "bingoGame");
    rules = label({}, "hint");
    game->setWordWrap(false);
    rules->setWordWrap(false);
    copy->addWidget(game);
    copy->addWidget(rules);
    heading->addLayout(copy, 1);
    art = label({});
    art->setFixedSize(42, 42);
    heading->addWidget(art);
    divider = new QWidget;
    divider->setObjectName("separator");
    divider->setFixedHeight(1);
    info->addWidget(divider);
    auto *scores = new QGridLayout;
    scores->setVerticalSpacing(6);
    scores->setHorizontalSpacing(8);
    scores->setColumnStretch(0, 1);
    section = label({}, "section");
    scores->addWidget(section, 0, 0, 1, 2);
    for (int i = 0; i < 3; ++i) {
      names << elidedLabel({}, "rowTitle");
      values << label({}, "bingoWins");
      values.last()->setWordWrap(false);
      scores->addWidget(names.last(), i + 1, 0);
      scores->addWidget(values.last(), i + 1, 1, Qt::AlignRight);
    }
    info->addLayout(scores, 1);
    guide = new QWidget;
    auto *help = new QVBoxLayout(guide);
    help->setContentsMargins(0, 0, 0, 0);
    help->setSpacing(8);
    separator(help);
    action = label({}, "overviewEyebrow");
    description = label({}, "hint");
    help->addWidget(action);
    help->addWidget(description, 1, Qt::AlignTop);
    guide->setMinimumHeight(100);
    info->addWidget(guide);
    explain();
    for (auto *cell : card->findChildren<QLabel *>())
      if (cell->objectName().startsWith("cell"))
        cell->installEventFilter(this);
  }

  void present(const Bingo &client, const OverviewForm &form,
               const QString &playlist, const QString &level) {
    const auto &state = client.state();
    const auto mode = state.value("mode").toString();
    const auto roster = state.value("players").toArray();
    const int round = state.value("round").toInt();
    QString help;
    if (client.finished())
      help = "This is the final card. Hover over a square to review it.";
    else if (!client.interactive())
      help = "Reconnecting to the room…";
    else if (state.value("canCorrect").toBool())
      help = "Click to claim. Right-click to undo. If a counter missed a play, "
             "middle-click to complete it.";
    else
      help = "Click to claim. Right-click to undo. Update the server to "
             "correct counters.";
    if (instructions != help) {
      instructions = help;
      explain();
    }
    game->setText(round ? QString("Game %1").arg(round) : "Bingo");
    rules->setText(level.isEmpty() ? playlist : playlist + "   ·   " + level);
    rules->setVisible(!playlist.isEmpty());
    if (currentMode != mode) {
      currentMode = mode;
      auto icon = form.modeArtwork(mode);
      art->setPixmap(icon.isNull() ? icon
                                   : icon.scaled(84, 84, Qt::KeepAspectRatio,
                                                 Qt::SmoothTransformation));
      art->setVisible(wide && !icon.isNull());
    }
    const bool series = mode == "versus" || mode == "lockout";
    section->setText(series ? "SERIES WINS" : "SQUARES CLAIMED");
    for (int i = 0; i < names.size(); ++i) {
      names[i]->setVisible(i < roster.size());
      values[i]->setVisible(i < roster.size());
      if (i >= roster.size())
        continue;
      const int index = (i + client.playerIndex()) % roster.size();
      const auto player = roster.at(index).toObject();
      auto name = player.value("name").toString();
      if (!player.value("connected").toBool(true))
        name.prepend("Offline · ");
      else if (i == 0)
        name += "  (you)";
      names[i]->setAccessibleName(name);
      names[i]->setText(names[i]->fontMetrics().elidedText(name, Qt::ElideRight,
                                                           names[i]->width()));
      names[i]->setToolTip(names[i]->text() == name ? QString() : name);
      const int count = series ? player.value("wins").toInt()
                               : player.value("automatic").toInt() +
                                     player.value("manual").toInt();
      values[i]->setText(QString::number(count));
    }
  }
};

class ResultBanner final : public QWidget {
  QTimeLine intro{470};
  QPixmap badge;
  bool victory = false;
  QString heading, context;

public:
  ResultBanner() {
    setFixedHeight(104);
    intro.setEasingCurve(QEasingCurve::OutCubic);
    connect(&intro, &QTimeLine::valueChanged, this, [this] { update(); });
  }
  void present(bool won, QString title, QString mode, bool animate) {
    victory = won;
    heading = title;
    context = mode;
    setAccessibleName(context + " · " + heading);
    badge =
        QIcon(won ? ":/plugins/bingo/cup.svg" : ":/plugins/bingo/shield.svg")
            .pixmap(200, 180);
    intro.stop();
    if (animate)
      intro.start();
    update();
  }

private:
  void paintEvent(QPaintEvent *) override {
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const double t =
        intro.state() == QTimeLine::Running ? intro.currentValue() : 1;
    const QColor accent(victory ? "#ffda81" : "#ff939a");
    QPainterPath clip;
    clip.addRoundedRect(QRectF(0, 0, width(), height() + 14), 11, 11);
    p.setClipPath(clip);
    const QPointF center(width() - 82, 52);
    QRadialGradient light(center, 215);
    light.setColorAt(0, victory ? QColor("#365e85") : QColor("#852b42"));
    light.setColorAt(1, victory ? QColor("#101f35") : QColor("#241925"));
    p.fillRect(rect(), light);
    p.save();
    p.translate(center);
    p.setPen(Qt::NoPen);
    for (int i = 0; i < 14; ++i) {
      p.setBrush(QColor(255, 255, 255, i % 2 ? 12 : 21));
      p.drawPolygon(QPolygonF{{0, 0}, {180, -9}, {180, 10}});
      p.rotate(360. / 14);
    }
    p.scale(.72 + .28 * t, .72 + .28 * t);
    for (int side : {-1, 1}) {
      p.save();
      p.scale(side, 1);
      p.setBrush(accent);
      for (int i = 0; i < 3; ++i) {
        double x = (73 - i * 9) * t, y = -9 + i * 10;
        p.drawPolygon(QPolygonF{{22, y}, {x, y}, {x - 7, y + 6}, {22, y + 6}});
      }
      p.restore();
    }
    p.drawPixmap(QRectF(-48, -43, 96, 86), badge, QRectF(badge.rect()));
    p.restore();
    p.setPen(accent);
    QFont small("Fira Sans");
    small.setPixelSize(12);
    small.setWeight(QFont::DemiBold);
    small.setLetterSpacing(QFont::AbsoluteSpacing, 1.2);
    p.setFont(small);
    p.drawText(QRect(18, 14, width() - 174, 22), Qt::AlignVCenter, context);
    QFont large("Fira Sans Condensed");
    large.setWeight(QFont::Black);
    large.setItalic(true);
    large.setPixelSize(40);
    p.setFont(large);
    p.setPen(victory ? QColor("#fff3cf") : QColor("#fff0f1"));
    p.drawText(QRect(17, 33, width() - 169, 58), Qt::AlignVCenter, heading);
  }
};
} // namespace

void Settings::bingoPage(QVBoxLayout *body, QHBoxLayout *actions,
                         const Plugin &plugin) {
  auto &client = app.bingo;
  const auto file = app.configDir + "/bingo.ini";
  const auto theme = *app.console.appearance().theme;
  QSettings saved(file, QSettings::IniFormat);
  // Preserve the original INI indices independently of display order.
  const QStringList levels{"casual", "standard", "challenging"};
  client.showActivity = saved.value("activity", true).toBool();
  client.claimAlerts = saved.value("claimAlerts", true).toBool();
  app.bingoConsoleClicks = saved.value("consoleClicks", false).toBool();
  auto initial = plugin.settings;
  initial["room.playlist"] =
      QString::number(qBound(0, saved.value("playlist", 1).toInt(), 2) + 1);
  initial["room.difficulty"] =
      levels.value(saved.value("difficulty", 1).toInt(), "standard");
  initial["room.activity"] = client.showActivity;
  auto *setup = new OverviewForm(
      plugin, theme, scroll, initial,
      [this, file, levels, &client](QString key, QString value) {
        QSettings prefs(file, QSettings::IniFormat);
        if (key == "room.playlist")
          prefs.setValue("playlist", value.toInt() - 1);
        else if (key == "room.difficulty")
          prefs.setValue("difficulty", int(levels.indexOf(value)));
        else if (key == "room.activity") {
          client.showActivity = value == "true";
          prefs.setValue("activity", client.showActivity);
          if (client.changed)
            client.changed();
        } else if (key != "room.mode")
          refreshPluginOptions(app.manager.setOption("bingo", key, value));
      },
      [this](QString name) { overviewCommand(name); });
  auto *content = setup->content;
  const auto joinLabel = plugin.overview.joinLabel;
  auto *joinToggle = button(" " + joinLabel, "bingo-join", {}, "quiet");
  joinToggle->setCheckable(true);
  QPixmap arrow(36, 36);
  arrow.setDevicePixelRatio(2);
  arrow.fill(Qt::transparent);
  QPainter icon(&arrow);
  icon.setRenderHint(QPainter::Antialiasing);
  icon.setPen(QPen(QColor(theme.accent), 1.7, Qt::SolidLine, Qt::RoundCap,
                   Qt::RoundJoin));
  icon.drawPolyline(QPolygonF{{10, 2}, {16, 2}, {16, 16}, {10, 16}});
  icon.drawLine(1, 9, 11, 9);
  icon.drawPolyline(QPolygonF{{7, 5}, {11, 9}, {7, 13}});
  icon.end();
  joinToggle->setIcon(QIcon(arrow));
  actions->addWidget(joinToggle);
  QStringList ids, titles;
  for (const auto &mode : plugin.overview.modes) {
    ids.append(mode.value);
    titles.append(mode.label);
  }
  auto mask = [](QHBoxLayout *line, QLineEdit *field) {
    field->setStyleSheet("QLineEdit { lineedit-password-mask-delay: 0; }");
    auto *reveal = button("Show", field->objectName() + "Reveal", {}, "quiet");
    reveal->setCheckable(true);
    reveal->setFixedWidth(62);
    auto update = [field, reveal](bool visible) {
      field->setEchoMode(visible ? QLineEdit::Normal : QLineEdit::Password);
      reveal->setText(visible ? "Hide" : "Show");
      reveal->setAccessibleName(reveal->text() + " " +
                                field->accessibleName().toLower());
    };
    update(false);
    QObject::connect(reveal, &QPushButton::toggled, field, update);
    line->addWidget(reveal);
    return reveal;
  };
  auto *codeRow = new QWidget;
  auto *codeLine = new QHBoxLayout(codeRow);
  codeLine->setContentsMargins(0, 0, 0, 0);
  auto *code = new QLineEdit;
  code->setObjectName("bingoCode");
  code->setAccessibleName("Room code");
  code->setMaxLength(6);
  code->setPlaceholderText("6 characters");
  code->setMaximumWidth(148);
  codeLine->addWidget(code);
  auto *showCode = mask(codeLine, code);
  codeLine->addStretch();
  setup->copy->addWidget(codeRow);
  constexpr int labelWidth = 168;
  separator(content);
  auto *connection = row(content);
  auto *identity = label({}, "rowTitle");
  connection->addWidget(identity);
  auto *edit = button("Edit connection", "editBingo", {}, "quiet");
  edit->setCheckable(true);
  connection->addWidget(edit);
  connection->addStretch();
  auto *fields = new QWidget;
  auto *inputs = new QVBoxLayout(fields);
  inputs->setContentsMargins(0, 0, 0, 0);
  auto input = [inputs](const QString &title, QString value, QString id) {
    auto *line = row(inputs);
    auto *caption = label(title, "rowTitle");
    line->setSpacing(6);
    caption->setFixedWidth(labelWidth);
    line->addWidget(caption);
    auto *edit = new QLineEdit(value);
    edit->setObjectName(id);
    edit->setAccessibleName(title);
    line->addWidget(edit, 1);
    return std::pair{edit, line};
  };
  auto *name = input("Display name",
                     saved.value("name", app.profile.playerName()).toString(),
                     "bingoName")
                   .first;
  name->setMaxLength(24);
  auto [address, addressLine] = input(
      "Server",
      saved.value("url", qEnvironmentVariable("RLO_BINGO_URL")).toString(),
      "bingoUrl");
  auto *showAddress = mask(addressLine, address);
  address->setPlaceholderText("bingo.example.com (wss:// by default)");
  // Never reuse the password if the URL changed outside the form.
  const auto server = Bingo::serverUrl(address->text());
  const bool sameServer = !server.isEmpty() &&
                          server == Bingo::serverUrl(saved.value("passwordUrl").toString());
  auto [password, passwordLine] = input(
      "Password", sameServer ? saved.value("password").toString() : QString(),
      "bingoPassword");
  auto *showPassword = mask(passwordLine, password);
  maskBingo = [showAddress, showPassword, showCode] {
    showAddress->setChecked(false);
    showPassword->setChecked(false);
    showCode->setChecked(false);
  };
  password->setMaxLength(128);
  password->setPlaceholderText("Server password · saved on this device");
  connect(address, &QLineEdit::textChanged, password,
          [password, previous = server](const QString &text) mutable {
            const auto next = Bingo::serverUrl(text);
            // A freshly typed or pasted password belongs to the form being
            // filled in. Only a recalled password is tied to the old server.
            if (!password->isModified() && previous != next)
              password->clear();
            previous = next;
          });
  inputs->addWidget(label("All modes use a server. Only connect to one you "
                          "trust with your name, match totals and claims.",
                          "hint"));
  content->addWidget(fields);
  auto updateConnection = [=] {
    const bool open = edit->isChecked();
    if (!open) {
      showAddress->setChecked(false);
      showPassword->setChecked(false);
    }
    fields->setVisible(open);
    const bool missing =
        name->text().trimmed().isEmpty() || address->text().trimmed().isEmpty();
    identity->setText(open      ? "Connection"
                      : missing ? "Connection incomplete"
                                : "Playing as " + name->text().trimmed());
    edit->setText(open ? "Done" : "Edit connection");
  };
  edit->setChecked(name->text().trimmed().isEmpty() ||
                   address->text().trimmed().isEmpty());
  updateConnection();
  auto saveConnection = [=] {
    QSettings config(file, QSettings::IniFormat);
    const auto url = address->text().trimmed();
    config.setValue("url", url);
    config.setValue("name", name->text().trimmed());
    if (url.isEmpty() || password->text().isEmpty()) {
      config.remove("password");
      config.remove("passwordUrl");
      return;
    }
#ifdef Q_OS_UNIX
    // Restrict existing INI files before writing the first password.
    if (!QFile::exists(file))
      config.sync();
    if (!QFile::setPermissions(file, QFile::ReadOwner | QFile::WriteOwner)) {
      qWarning("Could not make bingo.ini private. Password was not saved.");
      return;
    }
#endif
    config.setValue("passwordUrl", url);
    config.setValue("password", password->text());
    password->setModified(false);
  };
  connect(edit, &QPushButton::clicked, setup, [=] {
    if (!edit->isChecked())
      saveConnection();
    updateConnection();
  });
  auto enter = [=, &client](QString mode) {
    client.enter(address->text(), name->text(), mode, code->text(),
                 setup->value("room.playlist").toInt(),
                 setup->value("room.difficulty"), password->text());
    if (client.active()) {
      showCode->setChecked(false);
      saveConnection();
      edit->setChecked(false);
      updateConnection();
    } else if (mode != "join" || code->text().trimmed().size() == 6) {
      edit->setChecked(true);
      updateConnection();
    }
  };
  auto *create = setup->primary;
  create->setObjectName("createBingo");
  connect(create, &QPushButton::clicked, setup,
          [=] { enter(setup->value("room.mode")); });
  auto *join =
      button(joinLabel, "joinBingo", [=] { enter("join"); }, "primary");
  create->setMinimumWidth(148);
  join->setMinimumWidth(148);
  connection->addWidget(create);
  connection->addWidget(join);
  connect(code, &QLineEdit::returnPressed, join, &QPushButton::click);
  codeRow->hide();
  join->hide();
  connect(joinToggle, &QPushButton::toggled, setup, [=](bool joining) {
    setup->setJoining(joining);
    showCode->setChecked(false);
    codeRow->setVisible(joining);
    join->setVisible(joining);
    joinToggle->setText(joining ? "Cancel" : " " + joinLabel);
    joinToggle->setIcon(joining ? QIcon() : QIcon(arrow));
    if (joining)
      code->setFocus();
    else
      code->clear();
  });
  body->addWidget(setup);
  auto *room = new QWidget;
  auto *layout = new QVBoxLayout(room);
  layout->setContentsMargins(0, 0, 0, 0);
  auto *lobby = new BingoLobby(client);
  layout->addWidget(lobby);
  auto *copy = button(
      "Copy code", "copyBingo",
      [&client] {
        QApplication::clipboard()->setText(
            client.state().value("code").toString());
      },
      "quiet");
  actions->addWidget(copy);
  auto *alerts = button(" Claim alerts", "bingoClaimAlerts", {}, "switch");
  alerts->setCheckable(true);
  alerts->setIcon(switchIcon(theme));
  alerts->setIconSize({36, 20});
  alerts->setToolTip("Show a banner when someone claims a square. Turning it "
                     "off keeps the markers.");
  actions->addWidget(alerts);
  connect(alerts, &QPushButton::clicked, alerts, [file, &client](bool on) {
    client.claimAlerts = on;
    QSettings(file, QSettings::IniFormat).setValue("claimAlerts", on);
    if (client.changed)
      client.changed();
  });
  auto *copied = new QTimer(copy);
  copied->setSingleShot(true);
  connect(copy, &QPushButton::clicked, copy, [copy, copied] {
    copy->setText("Copied ✓");
    copied->start(1800);
  });
  connect(copied, &QTimer::timeout, copy,
          [copy] { copy->setText("Copy code"); });
  auto *leave =
      button("Leave", "leaveBingo", [&client] { client.leave(); }, "quiet");
  auto *card =
      new WidgetPreview(app.manager, "bingo", app.profile.api.display,
                        app.rendering, app.console.appearance(), false);
  card->setObjectName("bingoCard");
  card->setAccessibleName("Bingo card");
  auto *play = new BingoPlay(card);
  layout->addWidget(play);
  auto *again = button(
      "Play again", "bingoAgain",
      [=, &client] {
        if (client.supportsRematch())
          return client.rematch();
        client.leave();
        enter("solo");
      },
      "primary");

  auto *review = button("Final card", "bingoReview", {}, "quiet");
  review->setCheckable(true);
  actions->addWidget(review);
  actions->addWidget(leave);
  auto *summary = new QFrame;
  summary->setObjectName("bingoResult");
  auto *stack = new QVBoxLayout(summary);
  stack->setContentsMargins(1, 1, 1, 1);
  stack->setSpacing(0);
  auto *banner = new ResultBanner;
  stack->addWidget(banner);
  auto *recap = new QVBoxLayout;
  stack->addLayout(recap);
  recap->setContentsMargins(17, 12, 17, 14);
  recap->setSpacing(7);
  auto *playLine = row(recap);
  auto *finish = label({}, "stepTitle");
  auto *timing = label({}, "hint");
  playLine->addWidget(finish, 1);
  playLine->addWidget(timing);
  auto *detail = label({}, "hint");
  recap->addWidget(detail);
  separator(recap);
  auto *soloStats = new QWidget;
  auto *statsLine = new QHBoxLayout(soloStats);
  statsLine->setContentsMargins(0, 3, 0, 3);
  QList<QLabel *> counters;
  for (auto name : {"Squares", "Automatic", "Manual", "Free"}) {
    auto *stat = new QVBoxLayout;
    stat->setSpacing(2);
    auto *amount = label({}, counters.isEmpty() ? "bingoTotal" : "bingoCount");
    amount->setAccessibleName(name);
    stat->addWidget(amount);
    stat->addWidget(label(name, "hint"));
    statsLine->addLayout(stat, 1);
    counters.append(amount);
  }
  recap->addWidget(soloStats);
  auto *table = new QWidget;
  auto *grid = new QGridLayout(table);
  grid->setContentsMargins(0, 0, 0, 0);
  grid->setColumnStretch(0, 1);
  grid->setHorizontalSpacing(14);
  grid->setVerticalSpacing(4);
  recap->addWidget(table);
  const QStringList columns{"Player", "Auto", "Manual", "Claimed"};
  for (int j = 0; j < 4; ++j)
    grid->addWidget(label(columns[j], "hint"), 2, j,
                    j ? Qt::AlignRight : Qt::AlignLeft);
  QList<QLabel *> cells;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 4; ++j) {
      auto *value = label({}, j == 0 || j == 3 ? "rowTitle" : "hint");
      grid->addWidget(value, i + 3, j, j ? Qt::AlignRight : Qt::AlignLeft);
      cells.append(value);
    }
  layout->addWidget(summary);
  separator(recap);
  auto *replay = row(recap);
  replay->setContentsMargins(0, 5, 0, 0);
  again->setMinimumWidth(138);
  replay->addWidget(again);
  auto *series = label({}, "hint");
  series->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  replay->addWidget(series, 1);
  connect(review, &QPushButton::toggled, room, [=, &client](bool show) {
    review->setText(show ? "Results" : "Final card");
    play->setVisible(show || (client.playing() && !client.finished()));
    summary->setVisible(!show && client.finished());
    if (show)
      client.render(card->sample(), false);
  });
  body->addWidget(room);
  auto *status = label({}, "waiting");
  body->addWidget(status);
  auto *clicks = button(" Click HUD tiles with the console open",
                        "bingoConsoleClicks", {}, "switch");
  clicks->setCheckable(true);
  clicks->setIcon(switchIcon(theme));
  clicks->setIconSize({36, 20});
  clicks->setToolTip("Open the RLOverlay console during a match to mark visible "
                     "Bingo tiles. Close the console to return to play.");
  body->addWidget(clicks, 0, Qt::AlignLeft);
  connect(clicks, &QPushButton::clicked, clicks, [this, file, &client](bool on) {
    app.bingoConsoleClicks = on;
    QSettings(file, QSettings::IniFormat).setValue("consoleClicks", on);
    if (client.changed)
      client.changed();
  });
  body->addStretch();
  bingoUpdate = [=, this, &client, showingCard = false,
                 complete = false]() mutable {
    const auto &state = client.state();
    if (!state.isEmpty())
      code->clear();
    joinToggle->setVisible(!client.active());
    if (client.active() && client.playing())
      joinToggle->setChecked(false);
    setup->setVisible(!client.active());
    room->setVisible(client.active());
    leave->setVisible(client.active());
    const int mode = ids.indexOf(state.value("mode").toString());
    const bool solo = state.value("mode") == "solo";

    const bool waiting = !solo && !state.isEmpty() && !client.playing();
    lobby->setVisible(waiting);
    const auto roomName = mode < 0 ? QString("Bingo") : titles[mode] + " room";
    copy->setVisible(waiting);
    clicks->setChecked(app.bingoConsoleClicks);
    alerts->setChecked(client.claimAlerts);
    alerts->setVisible(!solo && client.playing() && !client.finished() && client.showActivity);
    const auto roster = state.value("players").toArray();
    const bool coop = state.value("mode") == "coop";
    const auto roundNumber = state.value("round").toInt();
    const int side = state.value("teamSize").toInt();
    QString level = state.value("difficulty").toString();
    if (!level.isEmpty())
      level[0] = level.at(0).toUpper();
    QStringList details;
    const auto playlist = side > 0 ? QString("%1v%1").arg(side) : QString();
    if (!playlist.isEmpty())
      details << playlist;
    if (!level.isEmpty())
      details << level;
    if (roundNumber > 0)
      details << QString("Game %1").arg(roundNumber);
    if (client.playing())
      play->present(client, *setup, playlist, level);
    if (waiting)
      lobby->present(client, *setup, roomName, playlist, level);
    QStringList names, wins;
    for (const auto p : roster) {
      const auto entry = p.toObject();
      const auto name = entry.value("name").toString() +
                        (entry.value("connected").toBool() ? "" : " (offline)");
      names << name;
      wins << QString::number(entry.value("wins").toInt());
    }
    const auto score =
        !coop && names.size() == 2 && roundNumber > 0
            ? QString("Series    %1   %2 – %3   %4")
                  .arg(names.first(), wins.first(), wins.last(), names.last())
            : QString();
    if (desktop && complete != client.finished())
      done->setStyleSheet(
          client.finished()
              ? theme.style(
                    "QPushButton#done "
                    "{background:transparent;color:@muted;border:1px solid "
                    "@border;}"
                    "QPushButton#done:hover, QPushButton#done:focus "
                    "{background:@hover;color:@text;border-color:@accent;}")
              : QString());
    const auto result = state.value("result").toObject();
    if (!client.finished())
      review->setChecked(false);
    review->setVisible(client.finished());
    summary->setVisible(client.finished() && !review->isChecked());
    if (client.finished()) {
      if (!complete) {
        auto caption = titles.value(mode).toUpper();
        if (roundNumber > 0)
          caption += "   /   GAME " + QString::number(roundNumber);
        banner->present(client.won(),
                        client.won() ? (coop ? "TEAM WIN" : "VICTORY")
                                     : "DEFEAT",
                        caption, app.motion);
      }
      const auto tiles = state.value("card").toArray();
      QStringList labels;
      for (const auto index : result.value("winningTiles").toArray())
        labels
            << tiles.at(index.toInt(-1)).toObject().value("label").toString();
      finish->setText(labels.isEmpty() ? "Round complete" : labels.join(" + "));
      const int seconds = result.value("elapsedSeconds").toInt();
      const int matches = result.value("matches").toInt();
      timing->setText(QString("%1:%2   ·   %3 %4")
                          .arg(seconds / 60)
                          .arg(seconds % 60, 2, 10, QChar('0'))
                          .arg(matches)
                          .arg(matches == 1 ? "match" : "matches"));
      timing->setVisible(!result.isEmpty());
      auto roundDetails = details;
      if (roundNumber > 0)
        roundDetails.removeLast();
      roundDetails.prepend(coop   ? "Team’s winning play"
                           : solo ? "Winning play"
                                  : state.value("winner").toString() + " won");
      detail->setText(roundDetails.join("   ·   "));
      const auto first = roster.at(0).toObject();
      const int automatic = first.value("automatic").toInt(),
                claimed = first.value("manual").toInt();
      soloStats->setVisible(solo && !result.isEmpty());
      counters[0]->setText(QString("%1 / 25").arg(automatic + claimed + 1));
      counters[1]->setText(QString::number(automatic));
      counters[2]->setText(QString::number(claimed));
      counters[3]->setText("1");
      table->setVisible(!solo && !result.isEmpty());
      series->setText(score);
      for (int i = 0; i < 3; ++i) {
        const auto entry = roster.at(i).toObject();
        int autoCount = entry.value("automatic").toInt(),
            manual = entry.value("manual").toInt();
        const QStringList values{
            entry.value("name").toString(), QString::number(autoCount),
            QString::number(manual), QString::number(autoCount + manual)};
        for (int j = 0; j < 4; ++j) {
          auto *cell = cells.at(i * 4 + j);
          cell->setVisible(i < roster.size());
          cell->setText(values[j]);
        }
      }
    }
    play->setVisible(client.playing() &&
                     (!client.finished() || review->isChecked()));
    again->setVisible((solo && client.finished()) || client.supportsRematch());
    again->setEnabled(client.supportsRematch() ? client.canRematch() : solo);
    const int invite = state.value("rematchBy").toInt(-1);
    again->setText(solo                        ? "Play again"
                   : invite < 0                ? "Rematch"
                   : client.requestedRematch() ? "Cancel invite"
                                               : "Accept rematch");
    if (coop && client.supportsRematch() && invite >= 0) {
      series->setText(QString("Rematch   ·   %1 of %2 ready")
                          .arg(state.value("rematchVotes").toArray().size())
                          .arg(names.size()));
      again->setText(client.requestedRematch() ? "Cancel" : "Play again");
    } else if (client.supportsRematch() && invite >= 0)
      series->setText(client.requestedRematch()
                          ? "Waiting for your opponent to accept…"
                          : names.value(invite) + " wants a rematch.");
    // Keep the result visible without moving the page on every stats update.
    if (client.playing() && (!showingCard || complete != client.finished())) {
      QTimer::singleShot(0, room, [this, room, &client] {
        if (!room->isVisible() || !scroll->isAncestorOf(room))
          return;
        if (client.finished())
          scroll->verticalScrollBar()->setValue(0);
        else
          scroll->ensureWidgetVisible(room, 0, 6);
      });
    }
    showingCard = client.playing();
    complete = client.finished();
    if (client.playing() && !play->isHidden())
      client.render(card->sample(), app.motion && !client.finished());
    const auto text = client.status();
    status->setTextFormat(Qt::PlainText);
    status->setText(text);
    status->setVisible(!text.isEmpty());
  };
  refreshBingo();
}

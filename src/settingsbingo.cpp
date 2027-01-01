#include "overlay.h"
#include "settingscontrols.h"
#include "widgetpreview.h"
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QGridLayout>
#include <QJsonArray>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QSettings>
#include <QTimeLine>

using namespace SettingsControls;

// Illustrate the win condition without loading a live plugin or making a fake
// deal.
static QPixmap exampleBoard(const Theme &theme, const QString &mode) {
  const bool lockout = mode == "lockout";
  QPixmap image(248, 248);
  image.setDevicePixelRatio(2);
  image.fill(Qt::transparent);
  QPainter painter(&image);
  painter.setRenderHint(QPainter::Antialiasing);
  for (int i = 0; i < 25; ++i) {
    const QRectF tile(4 + (i % 5) * 24, 4 + (i / 5) * 24, 20, 20);
    const bool line = i % 6 == 0;
    const bool mine =
        lockout ? (i * 7 % 25) < 13 : line || i == 2 || i == 9 || i == 15;
    const bool other =
        lockout ? !mine
                : mode == "versus" && (i == 5 || i == 10 || i == 16 || i == 23);
    painter.setPen(Qt::NoPen);
    painter.setBrush(
        QColor(other  ? theme.error
               : mine ? (line || lockout ? theme.accent : theme.selected)
                      : theme.hover));
    painter.drawRoundedRect(tile, 4, 4);
    if (mine || other) {
      painter.setPen(
          QPen(QColor(other || line || lockout ? theme.base : theme.accent),
               1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      painter.save();
      painter.translate(tile.center());
      if (other) {
        painter.drawLine(-3, -3, 3, 3);
        painter.drawLine(-3, 3, 3, -3);
      } else if (!lockout && i == 12) {
        painter.drawLine(-4, 0, 4, 0);
        painter.drawLine(0, -4, 0, 4);
      } else if (mode == "coop" && i % 12 == 6) {
        painter.drawEllipse(QPointF(), 3.5, 3.5);
      } else
        painter.drawPolyline(QPolygonF{{-4, 0}, {-1, 3}, {4, -3}});
      painter.restore();
    }
  }
  return image;
}

namespace {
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

void Settings::bingoPage(QVBoxLayout *body, QHBoxLayout *actions) {
  auto &client = app.bingo;
  const auto file = app.configDir + "/bingo.ini";
  const auto theme = *app.console.appearance().theme;
  QSettings saved(file, QSettings::IniFormat);
  auto *setup = new QWidget;
  auto *form = new QVBoxLayout(setup);
  form->setContentsMargins(0, 0, 0, 0);
  form->setSpacing(12);
  auto *joinToggle = button(" Join room", "bingo-join", {}, "quiet");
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
  auto *modeRow = new QWidget;
  auto *modes = new QHBoxLayout(modeRow);
  modes->setContentsMargins(0, 0, 0, 0);
  form->addWidget(modeRow);
  modes->setSpacing(6);
  auto *group = new QButtonGroup(setup);
  const QStringList ids{"coop", "versus", "lockout", "solo"};
  const QStringList titles{"Co-op", "Versus", "Lockout", "Solo"};
  const QStringList headings{"Complete a line together",
                             "Race to the first line", "Claim 13 squares first",
                             "Play at your own pace"};
  const QStringList sizes{"2–3 PLAYERS", "2 PLAYERS", "2 PLAYERS", "1 PLAYER"};
  const QStringList rules{
      "Share one card. Everyone’s progress counts toward the same row, column "
      "or diagonal.",
      "You each get the same card. Finish a row, column or diagonal before "
      "your opponent.",
      "Share one card. Claim a square to lock your opponent out of it.",
      "Finish a row, column or diagonal on a private card. The center is "
      "free."};
  auto *panel = new QFrame;
  panel->setObjectName("bingoSetup");
  auto *main = new QHBoxLayout(panel);
  main->setContentsMargins(20, 17, 20, 17);
  main->setSpacing(20);
  auto *copyBox = new QVBoxLayout;
  main->addLayout(copyBox, 1);
  copyBox->setSpacing(5);
  auto *sizeLabel = label({}, "bingoSize");
  auto *heading = label({}, "title");
  auto *description = label({});
  copyBox->addWidget(sizeLabel);
  copyBox->addWidget(heading);
  copyBox->addWidget(description);
  copyBox->addSpacing(8);
  auto *play = row(copyBox);
  auto mask = [](QLineEdit *field) {
    field->setEchoMode(QLineEdit::Password);
    field->setStyleSheet("QLineEdit { lineedit-password-mask-delay: 0; }");
  };
  auto *code = new QLineEdit;
  mask(code);
  code->setObjectName("bingoCode");
  code->setAccessibleName("Room code");
  code->setMaxLength(6);
  code->setPlaceholderText("6 characters");
  code->setMaximumWidth(148);
  play->addWidget(code);
  auto *example = label({});
  example->setFixedSize(124, 124);
  main->addWidget(example, 0, Qt::AlignVCenter);
  form->addWidget(panel);
  auto *options = new QWidget;
  auto *choices = new QVBoxLayout(options);
  choices->setContentsMargins(0, 0, 0, 0);
  choices->setSpacing(6);
  auto pick = [&](QString key, QString caption, QStringList values) {
    auto *buttons = new QButtonGroup(options);
    auto *line = row(choices);
    line->setSpacing(6);
    auto *text = label(caption, "rowTitle");
    text->setFixedWidth(90);
    line->addWidget(text);
    for (int i = 0; i < values.size(); ++i) {
      auto *item =
          button(values[i], "bingo-" + values[i].toLower(), {}, "bingoMode");
      item->setCheckable(true);
      item->setAccessibleName(caption + " " + values[i]);
      buttons->addButton(item, i);
      line->addWidget(item, 1);
    }
    buttons
        ->button(qBound(0, saved.value(key, 1).toInt(), int(values.size() - 1)))
        ->setChecked(true);
    connect(buttons, &QButtonGroup::idClicked, options, [file, key](int index) {
      QSettings(file, QSettings::IniFormat).setValue(key, index);
    });
    return buttons;
  };
  auto *playlist = pick("playlist", "Playlist", {"1v1", "2v2", "3v3"});
  auto *difficulty =
      pick("difficulty", "Difficulty", {"Casual", "Standard", "Challenging"});
  form->addWidget(options);
  auto *connection = row(form);
  auto *identity = label({}, "rowTitle");
  auto *host = label({}, "hint");
  host->setWordWrap(false);
  host->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  connection->addWidget(identity);
  connection->addWidget(host, 1);
  auto *edit = button("Edit connection", "editBingo", {}, "quiet");
  edit->setCheckable(true);
  connection->addWidget(edit);
  auto *fields = new QWidget;
  auto *inputs = new QVBoxLayout(fields);
  inputs->setContentsMargins(0, 0, 0, 0);
  auto input = [inputs](const QString &title, QString value, QString id) {
    auto *line = row(inputs);
    auto *caption = label(title, "rowTitle");
    caption->setMinimumWidth(104);
    line->addWidget(caption);
    auto *edit = new QLineEdit(value);
    edit->setObjectName(id);
    edit->setAccessibleName(title);
    line->addWidget(edit, 1);
    return edit;
  };
  auto *name = input("Display name",
                     saved.value("name", app.profile.playerName()).toString(),
                     "bingoName");
  name->setMaxLength(24);
  auto *address = input(
      "Server",
      saved.value("url", qEnvironmentVariable("RLO_BINGO_URL")).toString(),
      "bingoUrl");
  mask(address);
  address->setPlaceholderText("wss://your-server/v1/ws");
  auto *password = input("Password", {}, "bingoPassword");
  mask(password);
  password->setMaxLength(128);
  password->setPlaceholderText("Server password · kept in memory only");
  connect(address, &QLineEdit::textChanged, password, &QLineEdit::clear);
  inputs->addWidget(label("All modes use a server. Only connect to one you "
                          "trust with your name, match totals and claims.",
                          "hint"));
  form->addWidget(fields);
  auto updateConnection = [=] {
    const bool open = edit->isChecked();
    fields->setVisible(open);
    identity->setText(open ? "Connection" : name->text().trimmed());
    host->setText(open || address->text().isEmpty() ? ""
                                                    : "Server address hidden");
    edit->setText(open ? "Done" : "Edit connection");
  };
  edit->setChecked(name->text().trimmed().isEmpty() ||
                   address->text().trimmed().isEmpty());
  updateConnection();
  connect(edit, &QPushButton::clicked, setup, [=] {
    if (!edit->isChecked()) {
      QSettings config(file, QSettings::IniFormat);
      config.setValue("url", address->text().trimmed());
      config.setValue("name", name->text().trimmed());
    }
    updateConnection();
  });
  auto enter = [=, &client](QString mode) {
    client.enter(address->text(), name->text(), mode, code->text(),
                 playlist->checkedId() + 1,
                 difficulty->checkedButton()->text().toLower(),
                 password->text());
    if (client.active()) {
      QSettings config(file, QSettings::IniFormat);
      config.setValue("url", address->text().trimmed());
      config.setValue("name", name->text().trimmed());
      edit->setChecked(false);
      updateConnection();
    } else if (mode != "join" || code->text().trimmed().size() == 6) {
      edit->setChecked(true);
      updateConnection();
    }
  };
  auto *create = button(
      "Create room", "createBingo", [=] { enter(ids[group->checkedId()]); },
      "primary");
  auto *join =
      button("Join room", "joinBingo", [=] { enter("join"); }, "primary");
  create->setMinimumWidth(148);
  play->addWidget(create);
  play->addWidget(join);
  play->addStretch();
  connect(code, &QLineEdit::returnPressed, join, &QPushButton::click);
  for (int i = 0; i < ids.size(); ++i) {
    auto *choice = button(titles[i], "bingo-" + ids[i], {}, "bingoMode");
    choice->setAccessibleName(titles[i]);
    choice->setAccessibleDescription(rules[i]);
    choice->setCheckable(true);
    group->addButton(choice, i);
    modes->addWidget(choice, 1);
    connect(choice, &QPushButton::toggled, setup, [=](bool on) {
      choice->setText(on ? "✓  " + titles[i] : titles[i]);
      if (!on)
        return;
      sizeLabel->setText(sizes[i]);
      heading->setText(headings[i]);
      description->setText(rules[i]);
      example->setPixmap(exampleBoard(theme, ids[i]));
      create->setText(ids[i] == "solo" ? "Start solo" : "Create room");
    });
  }
  group->button(0)->setChecked(true);
  code->hide();
  join->hide();
  connect(joinToggle, &QPushButton::toggled, setup, [=](bool joining) {
    const int i = group->checkedId();
    modeRow->setVisible(!joining);
    options->setVisible(!joining);
    example->setVisible(!joining);
    create->setVisible(!joining);
    code->setVisible(joining);
    join->setVisible(joining);
    joinToggle->setText(joining ? "Cancel" : " Join room");
    joinToggle->setIcon(joining ? QIcon() : QIcon(arrow));
    sizeLabel->setText(joining ? "ROOM CODE" : sizes[i]);
    heading->setText(joining ? "Join a friend" : headings[i]);
    description->setText(joining ? "Use the same server as your friend and "
                                   "enter their six-character code."
                                 : rules[i]);
    if (joining)
      code->setFocus();
    else
      code->clear();
  });
  body->addWidget(setup);
  auto *room = new QWidget;
  auto *layout = new QVBoxLayout(room);
  layout->setContentsMargins(0, 0, 0, 0);
  auto *line = row(layout);
  auto *title = label({}, "stepTitle");
  line->addWidget(title, 1);
  auto *copy = button(
      "Copy code", "copyBingo",
      [&client] {
        QApplication::clipboard()->setText(
            client.state().value("code").toString());
      },
      "quiet");
  line->addWidget(copy);
  auto *leave =
      button("Leave", "leaveBingo", [&client] { client.leave(); }, "quiet");
  auto *rulesLabel = label({}, "hint");
  layout->addWidget(rulesLabel);
  auto *players = label({});
  layout->addWidget(players);
  auto *start =
      button("Start game", "startBingo", [&client] { client.start(); });
  layout->addWidget(start);
  auto *card =
      new WidgetPreview(app.manager, "bingo", app.profile.api.display,
                        app.rendering, app.console.appearance(), false);
  card->setObjectName("bingoCard");
  card->setAccessibleName("Bingo card");
  card->setFixedHeight(card->sample().original.height());
  layout->addWidget(card);
  auto *hint = label({}, "hint");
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
  layout->addWidget(hint);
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
    card->setVisible(show || client.interactive());
    summary->setVisible(!show && client.finished());
    if (show)
      client.render(card->sample(), false);
  });
  body->addWidget(room);
  auto *alerts = new QCheckBox("Show friend activity on the card");
  alerts->setObjectName("bingoActivity");
  client.showActivity = saved.value("activity", true).toBool();
  alerts->setChecked(client.showActivity);
  connect(alerts, &QCheckBox::toggled, alerts, [file, &client](bool enabled) {
    QSettings(file, QSettings::IniFormat).setValue("activity", enabled);
    client.showActivity = enabled;
    if (client.changed)
      client.changed();
  });
  inputs->addWidget(alerts);
  auto *status = label({}, "waiting");
  body->addWidget(status);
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

    title->setVisible(!solo && !client.finished());
    title->setText(mode < 0 ? "Bingo" : titles[mode] + " room");
    copy->setVisible(!solo && !state.isEmpty() && !client.finished());
    const auto roster = state.value("players").toArray();
    const bool coop = state.value("mode") == "coop";
    const auto roundNumber = state.value("round").toInt();
    const int side = state.value("teamSize").toInt();
    QString level = state.value("difficulty").toString();
    if (!level.isEmpty())
      level[0] = level.at(0).toUpper();
    QStringList details;
    if (side > 0)
      details << QString("%1v%1").arg(side) << level;
    if (roundNumber > 0)
      details << QString("Game %1").arg(roundNumber);
    rulesLabel->setText(details.join("   ·   "));
    rulesLabel->setVisible(!details.isEmpty() && !client.finished());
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
    players->setVisible(!solo && !client.finished());
    players->setText(score.isEmpty() ? names.join("   ·   ") : score);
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
    start->setVisible(client.host() && !client.playing() && !state.isEmpty());
    start->setEnabled(names.size() >= 2);
    card->setVisible(client.playing() &&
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
    hint->setText(
        side == 0
            ? "Update the Bingo server to use playlist and difficulty settings."
            : "Click a blue square to claim it. Right-click to undo. Tracking "
              "starts next match.");
    hint->setVisible(client.interactive() && (!solo || side == 0));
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
    if (client.playing() && !card->isHidden())
      client.render(card->sample(), app.motion && !client.finished());
    QString text = client.status();
    if (text.isEmpty() && client.active() && !client.playing())
      text = client.host() ? "Share the code before starting. Starting closes "
                             "the room to new players."
                           : "Waiting for the host to start.";
    status->setTextFormat(Qt::PlainText);
    status->setText(text);
    status->setVisible(!text.isEmpty());
  };
  refreshBingo();
}

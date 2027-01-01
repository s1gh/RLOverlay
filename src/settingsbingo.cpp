#include "overlay.h"
#include "settingscontrols.h"
#include "widgetpreview.h"
#include <QApplication>
#include <QButtonGroup>
#include <QClipboard>
#include <QJsonArray>
#include <QSettings>

using namespace SettingsControls;

void Settings::bingoPage(QVBoxLayout *body) {
  auto &client = app.bingo;
  const auto file = app.configDir + "/bingo.ini";
  QSettings saved(file, QSettings::IniFormat);
  auto *setup = new QWidget;
  auto *form = new QVBoxLayout(setup);
  form->setContentsMargins(0, 0, 0, 0);
  form->setSpacing(10);
  auto input = [form](const QString &title, QString value, QString id) {
    auto *line = row(form);
    auto *caption = label(title, "rowTitle");
    caption->setMinimumWidth(104);
    line->addWidget(caption);
    auto *edit = new QLineEdit(value);
    edit->setObjectName(id);
    edit->setAccessibleName(title);
    line->addWidget(edit, 1);
    return edit;
  };
  auto *address = input(
      "Server",
      saved.value("url", qEnvironmentVariable("RLO_BINGO_URL")).toString(),
      "bingoUrl");
  address->setPlaceholderText("wss://your-server/v1/ws");
  auto *name = input("Display name",
                     saved.value("name", app.profile.playerName()).toString(),
                     "bingoName");
  name->setMaxLength(24);
  form->addWidget(label("Only use a server you trust. Joining shares your "
                        "display name, match totals and square claims.",
                        "hint"));
  separator(form);
  form->addWidget(label("GAME MODE", "section"));
  auto *modes = row(form);
  auto *group = new QButtonGroup(setup);
  auto *hostRow = row(form);
  auto *description = label({}, "hint");
  hostRow->addWidget(description, 1);
  const QStringList ids{"coop", "versus", "lockout", "solo"};
  const QStringList titles{"Co-op", "Versus", "Lockout", "Solo"};
  const QStringList rules{
      "2–3 players share a card and complete a line together.",
      "2 players race to complete a line on separate cards.",
      "2 players compete for the same squares. First to 13 wins.",
      "Complete a row, column or diagonal on your own. Requires a server."};
  for (int i = 0; i < ids.size(); ++i) {
    auto *choice = button(titles[i], "bingo-" + ids[i], {});
    choice->setAccessibleName(titles[i]);
    choice->setAccessibleDescription(rules[i]);
    choice->setCheckable(true);
    group->addButton(choice, i);
    modes->addWidget(choice, 1);
    connect(choice, &QPushButton::toggled, choice,
            [choice, description, title = titles[i], rule = rules[i]](bool on) {
              choice->setText(on ? "✓  " + title : title);
              if (on)
                description->setText(rule);
            });
  }
  group->button(0)->setChecked(true);
  separator(form);
  auto *joinRow = row(form);
  joinRow->addWidget(label("Room code", "rowTitle"));
  auto *code = new QLineEdit;
  code->setObjectName("bingoCode");
  code->setAccessibleName("Room code");
  joinRow->addWidget(code, 1);
  code->setMaxLength(6);
  code->setPlaceholderText("6 characters");
  auto enter = [=, &client](QString mode) {
    client.enter(address->text(), name->text(), mode, code->text());
    if (client.active()) {
      QSettings config(file, QSettings::IniFormat);
      config.setValue("url", address->text().trimmed());
      config.setValue("name", name->text().trimmed());
    }
  };
  auto *create = button(
      "Create room", "createBingo", [=] { enter(ids[group->checkedId()]); },
      "primary");
  hostRow->addWidget(create);
  connect(group->button(ids.indexOf("solo")), &QPushButton::toggled, create,
          [create](bool solo) {
            create->setText(solo ? "Start solo" : "Create room");
          });
  auto *join = button("Join room", "joinBingo", [=] { enter("join"); });
  connect(code, &QLineEdit::returnPressed, join, &QPushButton::click);
  joinRow->addWidget(join);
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
  line->addWidget(
      button("Leave", "leaveBingo", [&client] { client.leave(); }, "quiet"));
  auto *players = label({});
  layout->addWidget(players);
  auto *start =
      button("Start game", "startBingo", [&client] { client.start(); });
  layout->addWidget(start);
  auto *card = new WidgetPreview(app.manager, "bingo", app.profile.api.display,
                                 app.rendering, app.console.appearance());
  card->setFixedHeight(340);
  layout->addWidget(card);
  auto *hint = label("Click an amber square to claim it. Right-click your own "
                     "claim to undo. Automatic totals start next match.",
                     "hint");
  layout->addWidget(hint);
  body->addWidget(room);
  auto *status = label({}, "waiting");
  body->addWidget(status);
  body->addStretch();
  bingoUpdate = [=, &client] {
    const auto &state = client.state();
    setup->setVisible(!client.active());
    room->setVisible(client.active());
    const int mode = ids.indexOf(state.value("mode").toString());
    const bool solo = state.value("mode") == "solo";
    title->setText(solo ? "Solo Bingo"
                   : state.isEmpty()
                       ? "Bingo"
                       : "Room " + state.value("code").toString() +
                             (mode < 0 ? QString() : "  ·  " + titles[mode]));
    copy->setVisible(!solo && !state.isEmpty());
    QStringList names;
    for (const auto p : state.value("players").toArray()) {
      auto entry = p.toObject();
      names << entry.value("name").toString() +
                   (entry.value("connected").toBool() ? "" : " (offline)");
    }
    players->setVisible(!solo);
    players->setText(names.join("   ·   "));
    start->setVisible(client.host() && !client.playing() && !state.isEmpty());
    start->setEnabled(names.size() >= 2);
    card->setVisible(client.playing());
    hint->setVisible(client.playing());
    if (client.playing())
      client.render(card->sample());
    QString text = client.status();
    if (text.isEmpty() && client.active() && !client.playing())
      text = client.host() ? "Share the code before starting. Starting closes "
                             "the room to new players."
                           : "Waiting for the host to start.";
    status->setText(text);
    status->setVisible(!text.isEmpty());
  };
  refreshBingo();
}

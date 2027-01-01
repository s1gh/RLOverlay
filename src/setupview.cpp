#include "setupview.h"
#include "gamesetup.h"
#include "jsonfile.h"
#include <QDialog>
#include <QFileDialog>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace GameSetup {
Connection load(const QString &file) {
  QFile input(file);
  if (!input.open(QIODevice::ReadOnly))
    return {};
  auto doc = QJsonDocument::fromJson(input.readAll()).object();
  auto port = doc["port"].toInt();
  return {doc["path"].toString(), port > 0 && port <= 65535 ? port : 49124,
          doc["seen"].toBool()};
}

bool save(const QString &file, Connection &current, const QString &path, int port) {
  if (port < 1 || port > 65535 ||
      !saveJson(file, {{"path", path}, {"port", port}, {"seen", true}}))
    return false;
  current = {path, port, true};
  return true;
}

static QLabel *label(QString text, QString name = {}) {
  auto *l = new QLabel(text);
  l->setObjectName(name);
  l->setWordWrap(true);
  l->setTextFormat(Qt::PlainText);
  return l;
}

static QString description(const QString &name, const Plan &info) {
  auto detail =
      info.rate ? QString("%1 Hz  ·  Port %2").arg(info.rate).arg(info.webPort)
                : QString("Disabled");
  return name + "     " + (info.error.isEmpty() ? detail : "Check file");
}

static QListWidget *installations(QVBoxLayout *body, int port) {
  auto targets = detect(
      QDir::homePath(),
      QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation),
      QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
  if (targets.isEmpty()) {
    body->addWidget(label("Enter the Rocket League folder or "
                          "Stats API file below."));
    return nullptr;
  }
  body->addWidget(label("Select your Rocket League installation or enter a "
                        "configuration path below."));
  auto *list = new QListWidget;
  list->setObjectName("gameFiles");
  for (const auto &target : targets) {
    const auto info = inspect(target.file, port);
    auto *item = new QListWidgetItem(description(target.launcher, info), list);
    item->setSizeHint({0, 34});
    item->setIcon(QIcon(target.launcher.startsWith("Steam")
                            ? ":/assets/platforms/steam.svg"
                            : ":/assets/platforms/epic.svg"));
    item->setData(Qt::UserRole + 1, target.launcher);
    item->setData(Qt::UserRole, target.file);
  }
  list->setFixedHeight(qBound(54, int(targets.size()) * 34 + 14, 158));
  body->addWidget(list);
  return list;
}

QWidget *view(const QString &file, Connection &connection,
              std::function<void()> reconnect, const Theme &theme, bool desktop) {
  auto *panel = new QWidget;
  panel->setObjectName("gameSetup");
  panel->setStyleSheet(theme.style(R"(
    #gameSetup QLabel {color:@muted;font-size:14px;}
    #gameSetup #setupHeading {color:@text;font-size:21px;font-weight:700;}
    #gameSetup #caption {color:@text;font-weight:600;}
    #gameSetup QListWidget, #gameSetup QLineEdit {color:@text;font-size:14px;background:@base;border:1px solid @border;border-radius:7px;padding:5px;}
    #gameSetup QListWidget::item {padding:6px 10px;border-radius:4px;}
    #gameSetup QListWidget::item:selected {background:@selected;color:@accent;}
    #gameSetup QLineEdit {padding:8px 14px;}
    #gameSetup #fileActions {background:@surface;border:1px solid @border;border-radius:9px;}
    #gameSetup #fileStatus {color:@text;font-weight:600;}
    #gameSetup QLineEdit:focus {border-color:@accent;}
    #gameSetup QPushButton {font-size:14px;font-weight:600;padding:8px 14px;color:@text;border:1px solid @border;background:@surface;border-radius:7px;}
    #gameSetup #applyGame {background:@accent;color:@base;}
    #gameSetup QPushButton:hover, #gameSetup QPushButton:focus {border-color:@accent;}
    #gameSetup #applyGame:hover, #gameSetup #applyGame:focus {border-color:@text;}
    #gameSetup #applyGame:disabled {background:@surface;color:@muted;}
    #gameSetup #result {color:@accent;}
  )"));
  auto *body = new QVBoxLayout(panel);
  body->setContentsMargins(0, 0, 0, 0);
  body->setSpacing(12);
  body->addWidget(label("Game setup", "setupHeading"));
  auto *list = installations(body, connection.port);

  auto *fields = new QHBoxLayout;
  auto *location = new QVBoxLayout;
  auto *path = new QLineEdit(connection.path);
  path->setObjectName("configPath");
  path->setPlaceholderText(
      "Rocket League folder, TAGame/Config or Stats API .ini file");
  path->setAccessibleName("Game configuration path");
  location->addWidget(label("Game configuration", "caption"));
  location->addWidget(path);
  fields->addLayout(location, 1);
  // Native file pickers take focus away from an in-game layer surface.
  if (!reconnect || desktop) {
    auto *browse = new QPushButton("Browse…");
    browse->setObjectName("browseConfig");
    fields->addWidget(browse, 0, Qt::AlignBottom);
    QObject::connect(browse, &QPushButton::clicked, panel, [=] {
      auto folder = QFileDialog::getExistingDirectory(
          panel, "Choose Rocket League or TAGame/Config",
          QFileInfo(path->text()).absolutePath());
      if (!folder.isEmpty()) {
        if (list)
          list->setCurrentRow(-1);
        path->setText(folder);
        emit path->editingFinished();
      }
    });
  }
  auto *ports = new QVBoxLayout;
  auto *port = new QLineEdit(QString::number(connection.port));
  port->setObjectName("webPort");
  port->setAccessibleName("WebSocket port");
  port->setValidator(new QIntValidator(1, 65535, port));
  port->setFixedWidth(110);
  ports->addWidget(label("Port", "caption"));
  ports->addWidget(port);
  fields->addLayout(ports);
  body->addLayout(fields);
  auto *group = new QFrame;
  group->setObjectName("fileActions");
  auto *fileActions = new QVBoxLayout(group);
  fileActions->setContentsMargins(16, 14, 16, 14);
  fileActions->setSpacing(12);
  body->addWidget(group);
  auto *status = label({}, "fileStatus");
  fileActions->addWidget(status);
  auto *actions = new QHBoxLayout;
  auto *applyButton = new QPushButton("Apply to game");
  applyButton->setObjectName("applyGame");
  auto *saveOnly = new QPushButton("Save overlay only");
  saveOnly->setObjectName("saveConnection");
  auto *undo = new QPushButton("Restore backup");
  undo->setObjectName("restoreGame");
  undo->setCheckable(true);
  actions->addWidget(applyButton);
  actions->addWidget(saveOnly);
  actions->addStretch();
  actions->addWidget(undo);
  fileActions->addLayout(actions);
  auto *result = label({}, "result");
  fileActions->addWidget(result);
  result->hide();
  auto report = [result, theme](const QString &text, bool ok = false) {
    result->setStyleSheet("color:" + (ok ? theme.accent : theme.warning));
    result->setText(text);
    result->show();
  };
  auto selected = [path] {
    auto text = path->text().trimmed();
    if (text.startsWith("~/"))
      text = QDir::homePath() + text.mid(1);
    return configFile(text);
  };
  auto refresh = [=] {
    const auto number = port->text().toInt();
    auto plan = inspect(selected(), number);
    undo->setChecked(false);
    undo->setText("Restore backup");
    undo->setVisible(plan.canRestore);
    result->hide();
    if (number < 1 || number > 65535)
      status->setText("Enter a port from 1 to 65535.");
    else if (plan.file.isEmpty())
      status->setText("Choose TAStatsAPI.ini or DefaultStatsAPI.ini. You can "
                      "save just the port without a game file.");
    else if (!plan.error.isEmpty())
      status->setText(plan.error);
    else {
      path->setText(plan.file);
      path->setCursorPosition(path->text().size());
      status->setText(
          plan.ready
              ? QString("Rocket League is configured for %1 Hz on port %2.")
                    .arg(plan.rate)
                    .arg(plan.webPort)
              : QString("Apply %1 Hz on port %2 to Rocket League. We’ll back "
                        "up the file first. Restart the game afterward.")
                    .arg(plan.rate ? plan.rate : 60)
                    .arg(port->text()));
    }
    applyButton->setEnabled(!plan.ready && plan.error.isEmpty());
    if (list && list->currentItem() &&
        list->currentItem()->data(Qt::UserRole) == plan.file) {
      auto *item = list->currentItem();
      item->setText(description(item->data(Qt::UserRole + 1).toString(), plan));
    }
  };
  if (list) {
    QObject::connect(
        list, &QListWidget::currentRowChanged, panel, [=](int index) {
          if (index >= 0) {
            path->setText(list->item(index)->data(Qt::UserRole).toString());
            refresh();
          }
        });
    for (int i = 0; i < list->count(); ++i)
      if (connection.path.isEmpty() ||
          connection.path == list->item(i)->data(Qt::UserRole).toString()) {
        list->setCurrentRow(i);
        break;
      }
    QObject::connect(path, &QLineEdit::textEdited, panel,
                     [list] { list->setCurrentRow(-1); });
  }
  auto editing = [=] {
    undo->setChecked(false);
    undo->hide();
    applyButton->setEnabled(true);
    result->hide();
    status->setText("Apply to game updates both Rocket League and RLOverlay. "
                    "Save overlay only leaves the game file unchanged.");
  };
  QObject::connect(path, &QLineEdit::textEdited, panel, editing);
  QObject::connect(port, &QLineEdit::textEdited, panel, editing);
  QObject::connect(path, &QLineEdit::editingFinished, panel, refresh);
  QObject::connect(port, &QLineEdit::editingFinished, panel, refresh);
  auto commit = [=, &connection](bool editGame) {
    auto number = port->text().toInt();
    if (number < 1 || number > 65535)
      return report("Enter a port from 1 to 65535.");
    auto target = selected();
    if (target.isEmpty() && (editGame || !path->text().trimmed().isEmpty()))
      return report("Choose a game folder or a valid Stats API file.");
    if (editGame) {
      auto plan = inspect(target, number);
      if (!plan.error.isEmpty())
        return report(plan.error);
      auto error = apply(plan);
      if (!error.isEmpty())
        return report(error);
    }
    if (!save(file, connection, target, number))
      return report(editGame ? "Game settings applied, but the overlay "
                               "settings could not be saved."
                             : "Could not save overlay settings.");
    refresh();
    report(editGame ? "Settings saved. Restart Rocket League to use the new "
                      "configuration."
                    : "Overlay settings saved. Game files are unchanged.",
           true);
    if (reconnect)
      reconnect();
  };
  QObject::connect(applyButton, &QPushButton::clicked, panel,
                   [commit] { commit(true); });
  QObject::connect(saveOnly, &QPushButton::clicked, panel,
                   [commit] { commit(false); });
  QObject::connect(undo, &QPushButton::clicked, panel, [=](bool confirming) {
    if (confirming) {
      undo->setText("Confirm restore");
      return report("Restore the original game file? The overlay port will "
                    "stay unchanged.");
    }
    auto error = restore(inspect(selected(), port->text().toInt()));
    refresh();
    if (!error.isEmpty())
      return report(error);
    report("Original configuration restored. Restart Rocket League.", true);
  });
  refresh();
  return panel;
}

bool welcome(const QString &file, Connection &connection) {
  QDialog dialog;
  dialog.setWindowTitle("RLOverlay · Game setup");
  const auto &theme = themes[0];
  dialog.setStyleSheet(theme.style("QDialog {background:@base;color:@text;}"));
  auto *body = new QVBoxLayout(&dialog);
  body->setContentsMargins(26, 22, 26, 22);
  body->setSpacing(16);
  auto *brand = label("❯❯   RLOverlay");
  brand->setStyleSheet(
      theme.style("color:@accent;font-size:21px;font-weight:700;"));
  body->addWidget(brand);
  body->addWidget(view(file, connection));
  auto *next = label("Next, open Rocket League and enter Free Play. Choose "
                     "“This is me” next to your name in Settings → Player.");
  next->setStyleSheet(theme.style("color:@muted;font-size:14px;"));
  body->addWidget(next);
  auto *start = new QPushButton("Continue to overlay");
  start->setStyleSheet(
      theme.style("background:@accent;color:@base;padding:8px "
                  "14px;font-size:14px;border-radius:7px;font-weight:600;"));
  body->addWidget(start, 0, Qt::AlignRight);
  QObject::connect(start, &QPushButton::clicked, &dialog, &QDialog::accept);
  for (auto *button : dialog.findChildren<QPushButton *>())
    button->setAutoDefault(false);
  dialog.resize(780, 550);
  if (dialog.exec() != QDialog::Accepted)
    return false;
  if (!connection.seen && !saveJson(file, {{"seen", true}}))
    qWarning("Could not remember game setup completion");
  return true;
}
} // namespace GameSetup

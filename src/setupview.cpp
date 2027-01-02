#include "setupview.h"
#include "jsonfile.h"
#include <QFileDialog>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QStackedLayout>
#include <QStandardPaths>
#include <QStyle>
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

bool save(const QString &file, Connection &current, const QString &path,
          int port) {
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

QList<Target> installations() {
#ifdef Q_OS_WIN
  QSettings steam("HKEY_CURRENT_USER\\Software\\Valve\\Steam",
                  QSettings::NativeFormat);
  QStringList roots;
  const auto installed = steam.value("SteamPath").toString();
  if (!installed.isEmpty())
    roots << QDir::fromNativeSeparators(installed);
  for (const auto *key : {"ProgramFiles(x86)", "ProgramFiles"})
    if (!qEnvironmentVariableIsEmpty(key))
      roots << QDir::fromNativeSeparators(qEnvironmentVariable(key)) + "/Steam";
  return detectWindows(roots, qEnvironmentVariable("ProgramData"),
                       qEnvironmentVariable("ProgramFiles"));
#else
  return detect(
      QDir::homePath(),
      QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation),
      QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
#endif
}

QWidget *view(const QString &file, Connection &connection,
              QPushButton *advanced, const QList<Target> &targets,
              std::function<void()> reconnect, const Theme &theme,
              bool desktop) {
  auto *panel = new QWidget;
  panel->setObjectName("gameSetup");
  panel->setStyleSheet(theme.style(R"(
    #gameSetup QLabel {color:@muted;font-size:14px;}
    #gameSetup #caption {color:@text;font-weight:600;}
    #gameSetup QListWidget, #gameSetup QLineEdit {color:@text;font-size:14px;background:@base;border:1px solid @border;border-radius:7px;padding:5px;}
    #gameSetup QListWidget::item {padding:6px 10px;border-radius:4px;}
    #gameSetup QListWidget::item:selected {background:@selected;color:@accent;}
    #gameSetup QLineEdit {padding:8px 14px;}
    #gameSetup #fileActions {background:@surface;border:1px solid @border;border-radius:9px;}
    #gameSetup #fileStatus {color:@text;font-size:17px;font-weight:700;}
    #gameSetup #fileStatus[ready="true"] {color:@success;}
    #gameSetup QLineEdit:focus {border-color:@accent;}
    #gameSetup QPushButton {font-size:14px;font-weight:600;padding:8px 14px;color:@text;border:1px solid @border;background:@surface;border-radius:7px;}
    #gameSetup #chooseGame, #gameSetup #applyGame {background:@accent;color:@base;}
    #gameSetup QPushButton:hover, #gameSetup QPushButton:focus {border-color:@accent;}
    #gameSetup #applyGame:hover, #gameSetup #applyGame:focus {border-color:@text;}
    #gameSetup #applyGame:disabled {background:@surface;color:@muted;}
    #gameSetup #result {color:@accent;}
  )"));
  auto *body = new QVBoxLayout(panel);
  body->setContentsMargins(0, 0, 0, 0);
  body->setSpacing(9);
  body->setAlignment(Qt::AlignTop);
  auto *list = new QListWidget;
  list->setObjectName("gameFiles");
  list->setAccessibleName("Rocket League installations");
  for (const auto &target : targets) {
    auto *item = new QListWidgetItem(target.launcher, list);
    item->setSizeHint({0, 34});
    item->setIcon(QIcon(target.launcher.startsWith("Steam")
                            ? ":/assets/platforms/steam.svg"
                            : ":/assets/platforms/epic.svg"));
    item->setData(Qt::UserRole, target.file);
    item->setToolTip(QDir::toNativeSeparators(target.file));
  }
  list->setFixedHeight(qMin(int(targets.size()) * 34 + 14, 150));
  if (targets.size() > 1)
    body->addWidget(label("Which installation do you use?"));
  body->addWidget(list);
  list->setVisible(targets.size() > 1);

  auto *group = new QFrame;
  group->setObjectName("fileActions");
  auto *summary = new QVBoxLayout(group);
  summary->setContentsMargins(18, 16, 18, 16);
  summary->setSpacing(9);
  body->addWidget(group);
  auto *status = label({}, "fileStatus");
  auto *detail = label({}, "setupDetail");
  summary->addWidget(status);
  summary->addWidget(detail);
  auto *applyButton = new QPushButton("Enable live stats");
  applyButton->setObjectName("applyGame");
  summary->addWidget(applyButton, 0, Qt::AlignLeft);
  auto *choose =
      new QPushButton(desktop ? "Choose game folder…" : "Enter game path");
  choose->setObjectName("chooseGame");
  summary->addWidget(choose, 0, Qt::AlignLeft);

  auto *options = new QWidget;
  options->setObjectName("advancedSettings");
  auto *advancedBody = new QVBoxLayout(options);
  advancedBody->setContentsMargins(0, 4, 0, 0);
  advancedBody->setSpacing(9);
  body->addWidget(options);
  options->setVisible(advanced->isChecked());
  QObject::connect(advanced, &QPushButton::toggled, options,
                   &QWidget::setVisible);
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
  if (!desktop) {
    QObject::connect(choose, &QPushButton::clicked, panel, [=] {
      advanced->setChecked(true);
      path->setFocus();
      path->selectAll();
    });
  } else {
    auto *browse = new QPushButton("Browse…");
    browse->setObjectName("browseConfig");
    fields->addWidget(browse, 0, Qt::AlignBottom);
    QObject::connect(choose, &QPushButton::clicked, browse,
                     &QPushButton::click);
    QObject::connect(browse, &QPushButton::clicked, panel, [=] {
      auto folder = QFileDialog::getExistingDirectory(
          panel, "Choose Rocket League or TAGame/Config",
          QFileInfo(path->text()).absolutePath());
      if (!folder.isEmpty()) {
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
  ports->addWidget(label("WebSocket port", "caption"));
  ports->addWidget(port);
  fields->addLayout(ports);
  advancedBody->addLayout(fields);
  // Keep the player card below the form at the same size during disclosure.
  auto *messages = new QStackedLayout;
  // The stack shows its first label immediately, so attach it first.
  advancedBody->addLayout(messages);
  auto *rate = label({}, "configuredRate");
  auto *warning = label("Restoring may turn off live stats. RLOverlay keeps "
                        "its current port.");
  auto *confirm = label("Replace the game configuration with the backup? "
                        "Restart Rocket League afterward.");
  messages->addWidget(rate);
  messages->addWidget(warning);
  messages->addWidget(confirm);
  auto *saveOnly = new QPushButton("Save connection settings");
  saveOnly->setObjectName("saveConnection");
  advancedBody->addWidget(saveOnly, 0, Qt::AlignLeft);
  auto *actions = new QHBoxLayout;
  advancedBody->addLayout(actions);
  auto *more = new QPushButton("Advanced options ▸");
  more->setObjectName("restoreOptions");
  more->setCheckable(true);
  actions->addWidget(more);
  auto *undo = new QPushButton("Restore original game configuration");
  undo->setObjectName("restoreGame");
  undo->setCheckable(true);
  actions->addWidget(undo);
  actions->addStretch();
  undo->hide();
  auto *result = label({}, "result");
  body->addWidget(result);
  result->hide();
  auto report = [result, theme](const QString &text, bool ok = false) {
    result->setStyleSheet("color:" + (ok ? theme.accent : theme.warning));
    result->setText(text);
    result->show();
  };
  QObject::connect(more, &QPushButton::toggled, panel, [=](bool open) {
    more->setText(open ? "Advanced options ▾" : "Advanced options ▸");
    messages->setCurrentWidget(open ? warning : rate);
    undo->setVisible(open);
    if (!open && undo->isChecked()) {
      undo->setChecked(false);
      undo->setText("Restore original game configuration");
    }
  });
  // An automatically selected installation is the initial value, not an edit.
  auto updateSave = [=, &connection] {
    const bool changed =
        path->text().trimmed() != path->property("savedPath").toString() ||
        port->text().toInt() != connection.port;
    saveOnly->setVisible(changed);
    saveOnly->setEnabled(port->hasAcceptableInput());
  };
  QObject::connect(path, &QLineEdit::textChanged, panel, updateSave);
  QObject::connect(port, &QLineEdit::textChanged, panel, updateSave);
  auto selected = [path] {
    auto text = path->text().trimmed();
    if (text.startsWith("~/"))
      text = QDir::homePath() + text.mid(1);
    return configFile(text);
  };
  auto refresh = [=, &connection] {
    const auto number = port->text().toInt();
    auto plan = inspect(selected(), number);
    more->setChecked(false);
    more->setVisible(plan.canRestore);
    updateSave();
    result->hide();
    const bool validPort = number >= 1 && number <= 65535;
    const bool missing = plan.file.isEmpty();
    const bool ready = validPort && plan.ready;
    status->setProperty("ready", ready);
    status->style()->unpolish(status);
    status->style()->polish(status);
    applyButton->setVisible(!ready && plan.error.isEmpty());
    applyButton->setEnabled(!ready && plan.error.isEmpty());
    choose->setVisible(missing || (!plan.error.isEmpty() && validPort));
    rate->setText(
        plan.rate > 0
            ? QString("Rocket League sends %1 updates per second on port %2.")
                  .arg(plan.rate)
                  .arg(plan.webPort)
        : plan.error.isEmpty()
            ? "Enabling live stats sets the packet rate to 60 Hz."
            : "Leave the path empty to save only the overlay port.");
    if (!validPort) {
      status->setText("Check the connection port");
      detail->setText("Enter a port from 1 to 65535 in Connection settings.");
    } else if (missing) {
      status->setText("Find Rocket League");
      detail->setText(
          path->text().isEmpty()
              ? "Choose the folder where Rocket League is installed so we can "
                "set up live stats."
              : "We couldn’t find the game configuration there. Choose the "
                "Rocket League or TAGame/Config folder.");
    } else if (!plan.error.isEmpty()) {
      status->setText("Check the game configuration");
      detail->setText(plan.error);
    } else {
      if (path->text() != plan.file)
        path->setText(plan.file);
      path->setCursorPosition(path->text().size());
      const auto launcher =
          list->currentItem() ? list->currentItem()->text() : QString();
      if (ready) {
        status->setText("✓  Game configured");
        detail->setText(
            number == connection.port
                ? "Live stats are enabled for this installation."
                : "Save the new overlay port in Connection settings to connect.");
      } else {
        status->setText(launcher.isEmpty()
                            ? "Enable live stats"
                            : "Enable live stats for " + launcher);
        detail->setText(
            "Let Rocket League share match data with RLOverlay. "
            "We’ll back up your game settings before updating them. "
            "Restart Rocket League afterward.");
      }
    }
  };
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
  auto editing = [=] {
    more->setChecked(false);
    more->hide();
    result->hide();
    status->setProperty("ready", false);
    status->setText("Review connection settings");
    detail->setText("Saving connection settings leaves game files unchanged.");
    rate->clear();
    applyButton->setVisible(true);
    applyButton->setEnabled(true);
    choose->hide();
  };
  QObject::connect(path, &QLineEdit::textEdited, panel, editing);
  QObject::connect(port, &QLineEdit::textEdited, panel, editing);
  QObject::connect(advanced, &QPushButton::toggled, panel,
                   [refresh](bool open) {
                     if (!open)
                       refresh();
                   });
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
    path->setProperty("savedPath", target);
    port->setModified(false);
    path->setModified(false);
    refresh();
    if (editGame)
      detail->setText(
          "Restart Rocket League to apply the new settings.");
    else
      report("Overlay settings saved. Game files are unchanged.", true);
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
      return messages->setCurrentWidget(confirm);
    }
    undo->setText("Restore original game configuration");
    auto error = restore(inspect(selected(), port->text().toInt()));
    refresh();
    if (!error.isEmpty())
      return report(error);
    report("Original configuration restored. Restart Rocket League.", true);
  });
  refresh();
  path->setProperty("savedPath", path->text());
  updateSave();
  return panel;
}

} // namespace GameSetup

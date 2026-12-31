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

static QLabel *presetMap(const LayoutStore &preset, const Plugins &plugins,
                         QSize screen, QSize monitor, bool active,
                         const Theme &theme) {
  // Draw saved bounds only. Opening Settings never runs extra plugin instances.
  QPixmap map(84, 48);
  map.fill(Qt::transparent);
  QPainter painter(&map);
  const QColor accent(active ? theme.accent : theme.muted);
  painter.setPen(QColor(theme.border));
  painter.setBrush(QColor(theme.base));
  painter.drawRoundedRect(map.rect().adjusted(0, 0, -1, -1), 4, 4);
  painter.setPen(Qt::NoPen);
  painter.setBrush(accent);
  for (const auto &widget : plugins.active) {
    const auto base = Placement::fitBase(widget->original, monitor, screen);
    auto placement = preset.get(widget->id, base, screen, widget->resizeMode);
    if (placement.hidden || !widget->error.isEmpty())
      continue;
    auto bounds = placement.rect(screen, base.size());
    const int w = qMax(4, bounds.width() * 76 / screen.width());
    const int h = qMax(2, bounds.height() * 40 / screen.height());
    painter.drawRect(4 + qRound(placement.x * (76 - w)),
                     4 + qRound(placement.y * (40 - h)), w, h);
  }
  painter.end();
  auto *preview = label({});
  preview->setPixmap(map);
  return preview;
}

static QString displayName(const QString &name) {
  return name.isEmpty() ? QString("Primary display") : name;
}

void Settings::activatePreset(LayoutStore next, const QString &notice) {
  app.drafts.clear();
  app.store = std::move(next);
  app.arrange();
  refresh(notice);
  raise();
}

void Settings::deletePreset(const QString &name) {
  const auto current = app.store.name();
  auto question = QString("Delete “%1” from %2?")
                      .arg(name, displayName(app.target->name()));
  if (current == name)
    question += " This will switch to default.";
  ask(question, [this, current, name] {
    auto next = app.store.forPreset(name);
    if (!next.removePreset()) {
      message->setText("Could not delete the preset.");
      return;
    }
    const auto notice = "Deleted “" + name + "”.";
    if (current == name)
      activatePreset(next.forPreset("default"), notice);
    else {
      app.store = next.forPreset(current);
      refresh(notice);
    }
  });
}

void Settings::copyPreset(const QString &source, const QString &name) {
  auto next = app.store.forPreset(name);
  if (!next.copyFrom(source)) {
    message->setText("Could not copy the preset.");
    return;
  }
  activatePreset(next, "Copied “" + name + "” to this monitor.");
}

void Settings::layoutPage(QVBoxLayout *body) {
  const auto screen = app.target->name();
  const auto display = displayName(screen);
  const auto size = app.hudSize();
  const auto current = app.store.name();
  auto sources = app.store.presets();
  const auto saved = sources.take(screen);
  auto names = saved;
  names.removeAll("default");
  names.prepend("default");
  if (!names.contains(current))
    names << current;

  auto *head = row(body);
  head->addWidget(label("HUD presets", "title"), 1);
  head->addWidget(label(display, "connected"));
  head->addWidget(
      label(QString("%1 × %2").arg(size.width()).arg(size.height())));
  body->addWidget(
      label("Moving the game keeps the preset name. Widget positions, sizes "
            "and visibility are saved per monitor."));

  for (const auto &name : names) {
    const bool active = name == current;
    auto *entry = new QFrame;
    entry->setObjectName(active ? "activePreset" : "preset");
    auto *line = new QHBoxLayout(entry);
    line->setContentsMargins(12, 9, 12, 9);
    line->setSpacing(14);
    line->addWidget(presetMap(app.store.forPreset(name), app.manager, size,
                              app.target->size(), active,
                              *app.console.appearance().theme));
    auto *title = label(name, "stepTitle");
    title->setMinimumWidth(0);
    title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    title->setToolTip(name);
    line->addWidget(title, 1);
    if (active) {
      line->addWidget(label(name != "default" && !saved.contains(name)
                                ? "Using default positions"
                                : "Active",
                            "connected"));
      if (desktop) {
        const auto &key = app.shortcuts.bindings()[2];
        line->addWidget(label(key.key.isEmpty() ? "Assign a HUD shortcut"
                                               : key.text() + " in game"));
      } else {
        auto *edit = button(
            "Customize HUD", "customize", [this] { app.edit(); }, "primary");
        edit->setEnabled(!app.manager.active.empty());
        line->addWidget(edit);
      }
    } else {
      line->addWidget(button("Use preset", "layout-" + name, [this, name] {
        activatePreset(app.store.forPreset(name),
                       "Using “" + name + "” for this session.");
      }));
    }
    if (name != "default" && saved.contains(name)) {
      auto *remove = button(
          "Delete", "deleteLayout-" + name,
          [this, name] { deletePreset(name); }, "removePreset");
      remove->setAccessibleName("Delete preset " + name);
      line->addWidget(remove);
    }
    body->addWidget(entry);
  }

  auto *create = row(body);
  auto *input = field(
      create, {}, "layoutName", "Create preset", [this, names](QString name) {
        name = name.trimmed();
        if (name.isEmpty() || name.contains('/')) {
          message->setText("Enter a preset name without slashes.");
          return;
        }
        if (names.contains(name)) {
          message->setText("This preset already exists.");
          return;
        }
        auto next = app.store.forPreset(name);
        if (!next.save({}, app.store.profile())) {
          message->setText("Could not save the preset.");
          return;
        }
        activatePreset(next,
                       "Created “" + name + "” with default widget positions.");
      });
  input->setPlaceholderText("New preset name");
  input->setAccessibleName("New preset name");
  input->setMaxLength(48);
  create->addStretch();

  if (!sources.isEmpty()) {
    auto *list = new QWidget;
    auto *options = new QVBoxLayout(list);
    options->setContentsMargins(0, 0, 0, 0);
    auto *toggle =
        button("Copy from another monitor ▾", "copyLayouts", {}, "quiet");
    toggle->setCheckable(true);
    create->addWidget(toggle);
    connect(toggle, &QPushButton::toggled, list, [list, toggle](bool open) {
      toggle->setText(open ? "Copy from another monitor ▴"
                           : "Copy from another monitor ▾");
      list->setVisible(open);
    });
    body->addWidget(list);
    list->hide();
    for (auto [source, presets] : sources.asKeyValueRange()) {
      for (const auto &name : presets) {
        const auto from = displayName(source);
        auto *line = row(options);
        line->addWidget(label(from, "hint"));
        line->addWidget(label(name, "rowTitle"), 1);
        const bool replace = saved.contains(name);
        line->addWidget(button(
            replace ? "Replace…" : "Copy and use",
            "copyLayout-" + source + "/" + name,
            [this, display, from, source, name, replace] {
              auto copy = [this, source, name] { copyPreset(source, name); };
              if (replace)
                ask(QString("Replace “%1” on %2 with the copy from %3?")
                        .arg(name, display, from),
                    copy);
              else
                copy();
            }));
      }
    }
  }
  body->addSpacing(4);
  separator(body);
  auto *animations = row(body);
  animations->addWidget(label("Widget animations", "stepTitle"), 1);
  auto *scope = label("All monitors and presets", "hint");
  scope->setWordWrap(false);
  animations->addWidget(scope);
  auto *modes = row(body);
  for (const auto &name : animationProfiles) {
    int fps = profileFps(name);
    auto *choice = button(
        profileTitle(name) + (fps ? QString("   %1 FPS").arg(fps) : "   Off"),
        "motion-" + name, [this, name] { refresh(app.applyProfile(name)); });
    choice->setCheckable(true);
    choice->setChecked(name == app.rendering);
    choice->setEnabled(!app.noMotion);
    modes->addWidget(choice, 1);
  }
  if (app.noMotion)
    body->addWidget(label("Animations were disabled at launch."));
}

bool Settings::captureShortcut(int id) {
  // A registered key may arrive from the desktop instead of a Qt key event.
  auto *recorder = dynamic_cast<ShortcutRecorder *>(focusWidget());
  const auto &bindings = app.shortcuts.bindings();
  if (!recorder || !recorder->isChecked() || id < 1 ||
      id > int(bindings.size()))
    return false;
  recorder->finish(bindings[id - 1].text());
  return true;
}

bool Settings::commitChat() {
  return !saveChat || saveChat(app.chat.config.enabled);
}

void Settings::chatPage(QVBoxLayout *body) {
  const auto &config = app.chat.config;
  auto *heading = row(body);
  heading->addWidget(label("Chat", "title"), 1);
  if (config.enabled)
    heading->addWidget(button("Shortcuts", "chatShortcuts", [this] {
      tabs->findChild<QPushButton *>("page-2")->click();
    }));
  heading->addWidget(enableSwitch(
      *app.console.appearance().theme, config.enabled ? "disableChat" : "enableChat",
      "Chat", config.enabled, [this] {
        if (saveChat(!app.chat.config.enabled))
          refresh();
      }));
  body->addWidget(
      label("Keep chat closed. The overlay opens it and presses Enter for you. "
            "It can’t tell if you’re already typing.",
            "hint"));
  separator(body);
  auto choices = [](QHBoxLayout *line, const QString &id,
                    const QStringList &names, int selected) {
    auto *group = new QButtonGroup(line);
    for (int i = 0; i < names.size(); ++i) {
      auto *choice = button(names.at(i), id + names.at(i), {});
      choice->setCheckable(true);
      choice->setChecked(i == selected);
      group->addButton(choice, i);
      line->addWidget(choice);
    }
    return group;
  };
  body->addWidget(label("MESSAGES", "section"));
  QList<QButtonGroup *> channels;
  QList<QLineEdit *> fields;
  for (int i = 0; i < config.messages.size(); ++i) {
    auto *line = row(body);
    auto *keyName = label(app.shortcuts.bindings()[3 + i].text(), "rowTitle");
    keyName->setFixedWidth(64);
    if (keyName->text() == "off") {
      keyName->setText(QString("Slot %1").arg(i + 1));
      keyName->setToolTip("No shortcut assigned");
    }
    line->addWidget(keyName);
    auto *input = new QLineEdit(config.messages.at(i));
    input->setObjectName(QString("chatMessage%1").arg(i + 1));
    input->setAccessibleName(QString("Chat message %1").arg(i + 1));
    input->setMaxLength(64);
    fields.append(input);
    line->addWidget(input, 1);
    channels.append(choices(line, QString("chatChannel%1").arg(i + 1),
                            {"All", "Team"}, config.channels.at(i) == "team"));
  }
  body->addWidget(label("Up to 64 characters per message. Symbols depend on "
                        "your keyboard layout.",
                        "hint"));
  separator(body);
  auto *automatic = row(body, "Auto GG");
  const QStringList destinations{"Off", "All", "Team"};
  auto *autoChannel =
      choices(automatic, "chatAuto", destinations,
              QStringList{"off", "all", "team"}.indexOf(config.autoChannel));
  body->addWidget(
      label("Send “gg” once at the end of each match you play.", "hint"));

  // Read the fields together when leaving the page, never on each keystroke.
  saveChat = [this, fields, channels, autoChannel, destinations](bool enabled) {
    auto next = app.chat.config;
    next.enabled = enabled;
    next.autoChannel = destinations.at(autoChannel->checkedId()).toLower();
    for (int i = 0; i < fields.size(); ++i) {
      next.messages[i] = fields[i]->text().trimmed();
      next.channels[i] = channels[i]->checkedId() == 1 ? "team" : "all";
    }
    if (next == app.chat.config)
      return true;
    const auto problem = next.validate();
    if (!problem.isEmpty()) {
      // Invalid drafts must never prevent disabling chat.
      if (enabled || !app.chat.config.enabled) {
        message->setText(problem);
        return false;
      }
      next = app.chat.config;
      next.enabled = false;
    }
    if (!next.save(app.configDir + "/chat.json")) {
      message->setText("Could not save chat settings.");
      return false;
    }
    app.chat.cancel();
    const bool changed = next.enabled != app.chat.config.enabled;
    app.chat.config = next;
    if (changed) {
      app.installShortcuts();
      app.updatePluginCommands();
    }
    return true;
  };
  body->addStretch();
}

void Settings::shortcutPage(QVBoxLayout *body) {
  auto *heading = row(body);
  heading->addWidget(label("Global shortcuts", "title"), 1);
  heading->addWidget(button("Restore defaults", "resetKeys", [this] {
    ask(app.confirmation("bind reset"),
        [this] { refresh(app.applyShortcut("reset")); });
  }));
  body->addWidget(
      label("Record or type a shortcut, then select Apply to save it."));
  body->setSpacing(10);
  auto *warning = label({}, "waiting");
  auto *status = label({}, "shortcutSummary");
  warning->hide();
  for (const auto &binding : app.shortcuts.bindings()) {
    if (binding.name.startsWith("chat") && !app.chatEnabled())
      continue;
    if (app.chatEnabled() &&
        (binding.name == "console" || binding.name == "chat1"))
      body->addWidget(
          label(binding.name == "console" ? "OVERLAY" : "CHAT", "section"));
    auto *line = row(body, binding.description);
    auto *input =
        field(line, binding.text(), "key-" + binding.name, "Apply",
              [this, warning, status, &binding](const QString &value) {
                const auto error =
                    app.applyShortcut(binding.name + " " + value);
                // Always show the saved shortcut, even when Apply rejects a
                // draft.
                findChild<QLineEdit *>("key-" + binding.name)
                    ->setText(binding.text());
                warning->setText(error);
                warning->setVisible(!error.isEmpty());
                status->setVisible(error.isEmpty());
                message->setText(error.isEmpty() ? "Shortcut saved."
                                                 : "Shortcut unchanged.");
              });
    connect(input, &QLineEdit::textChanged, warning, [warning, status] {
      warning->clear();
      warning->hide();
      status->show();
    });
    auto *record = new ShortcutRecorder(input, message);
    record->setObjectName("record-" + binding.name);
    record->setAccessibleName("Record shortcut for " + binding.description);
    line->insertWidget(2, record);
  }
  separator(body);
  body->addWidget(warning);
  body->addWidget(status);
  auto updateStatus = [this, status] {
    const auto &report = shortcutStatus.value();
    const auto &theme = *app.console.appearance().theme;
    const auto color = report.state == ShortcutStatus::Active    ? theme.accent
                       : report.state == ShortcutStatus::Warning ? theme.warning
                                                                 : theme.muted;
    status->setStyleSheet("font-weight:600;color:" + color);
    status->setText(report.state == ShortcutStatus::Active
                        ? "●  " + report.summary
                        : report.summary);
  };
  shortcutUpdates = shortcutStatus.addNotifier(updateStatus);
  updateStatus();
}

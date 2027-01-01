#include "animationprofiles.h"
#include "overlay.h"
#include "settings.h"
#include "shortcutrecorder.h"
#include "widgetpreview.h"
#include <QApplication>
#include <QButtonGroup>
#include <QFontDatabase>
#include <QGridLayout>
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

// Snapshot saved geometry without starting plugins or resizing live widgets.
class PresetMap final : public QWidget {
  QSize screen;
  Theme theme;
  QList<QRect> boxes;
  QStringList titles;

public:
  PresetMap(const LayoutStore &preset, const Plugins &plugins, QSize area,
            QSize monitor, const Theme &look)
      : screen(area), theme(look) {
    setObjectName("presetMap");
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    for (const auto &widget : plugins.active) {
      const auto base = widget->defaultBounds(monitor, screen);
      const auto placement =
          preset.get(widget->id, base, screen, widget->resizeMode);
      if (placement.hidden || !widget->error.isEmpty())
        continue;
      boxes << placement.rect(screen, base.size());
      titles << widget->title;
    }
    setAccessibleName("Active HUD preview");
    setAccessibleDescription(summary());
  }

  QString color(int index) const {
    return index % 3 == 0   ? theme.accent
           : index % 3 == 1 ? theme.text
                            : theme.warning;
  }

  void addLegend(QVBoxLayout *preview) const {
    if (titles.isEmpty())
      return;
    auto *legend = row(preview);
    legend->setSpacing(6);
    legend->addStretch();
    // Bound the legend width even for installations with many plugins.
    for (int i = 0; i < qMin(3, int(titles.size())); ++i) {
      if (i)
        legend->addSpacing(10);
      auto *dot = label("●", "hint");
      dot->setStyleSheet("color:" + color(i));
      legend->addWidget(dot);
      auto *name = elidedLabel(titles[i], "hint");
      name->ensurePolished();
      name->setMaximumWidth(name->fontMetrics().horizontalAdvance(titles[i]) +
                            2);
      legend->addWidget(name, 4);
    }
    if (titles.size() > 3) {
      auto *more = label(QString("+%1").arg(titles.size() - 3), "hint");
      more->setToolTip(titles.mid(3).join("\n"));
      more->setAccessibleDescription(more->toolTip());
      legend->addWidget(more);
    }
    legend->addStretch();
  }

  QString summary() const {
    return titles.isEmpty() ? QString("No visible widgets")
                            : titles.join("  ·  ");
  }

  void paintEvent(QPaintEvent *) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (screen.isEmpty())
      return;
    QSizeF size(screen);
    size.scale(width() - 2, height() - 2, Qt::KeepAspectRatio);
    QRectF field(QPointF(), size);
    field.moveCenter(QRectF(rect()).center());
    p.setPen(QColor(theme.border));
    p.setBrush(QColor(theme.surface));
    p.drawRoundedRect(field, 9, 9);
    if (boxes.isEmpty()) {
      p.setPen(QColor(theme.muted));
      p.drawText(field, Qt::AlignCenter, summary());
      return;
    }
    p.setClipRect(field);
    // Low-contrast pitch markings provide a centre and symmetric edge guides.
    const auto turf = field.adjusted(12, 12, -12, -12);
    const auto c = turf.center();
    const auto r = qMin(turf.width(), turf.height()) * .16;
    QColor ink(theme.muted);
    ink.setAlpha(64);
    p.setPen(ink);
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(turf, r, r);
    p.drawLine(QPointF(c.x(), turf.top()), QPointF(c.x(), turf.bottom()));
    p.drawEllipse(c, r, r);
    p.drawEllipse(c, r * .68, r * .68);
    p.setBrush(ink);
    p.drawEllipse(c, 2, 2);
    for (int x : {-1, 1})
      for (int y : {-1, 1}) {
        p.drawEllipse(
            c + QPointF(x * turf.width() * .37, y * turf.height() * .36), 2.5,
            2.5);
        p.drawEllipse(
            c + QPointF(x * turf.width() * .19, y * turf.height() * .21), 1.5,
            1.5);
      }
    p.setBrush(Qt::NoBrush);
    for (auto edge : {turf.left(), turf.right()}) {
      const qreal dx = edge == turf.left() ? r : -r;
      p.drawPolyline(QPolygonF{{edge, c.y() - r},
                               {edge + dx, c.y() - r},
                               {edge + dx, c.y() + r},
                               {edge, c.y() + r}});
    }
    p.translate(field.topLeft());
    const qreal scale = size.width() / screen.width();
    for (int i = 0; i < boxes.size(); ++i) {
      const auto box = QRectF(QPointF(boxes[i].topLeft()) * scale,
                              QSizeF(boxes[i].size()) * scale);

      const auto outline = QColor(color(i));
      auto fill = outline;
      fill.setAlpha(44);
      p.setPen(QPen(outline, 1.5));
      p.setBrush(fill);
      p.drawRoundedRect(box, 3, 3);
      if (box.height() >= fontMetrics().height() &&
          box.width() >= fontMetrics().horizontalAdvance(titles[i]) + 8) {
        p.setPen(outline);
        p.drawText(box, Qt::AlignCenter, titles[i]);
      }
    }
  }
};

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

  const bool compact = height() < 590;
  if (compact)
    body->setSpacing(8);
  // Keep the monitor caption, pitch and legend on the same centre line,
  // including when the monitor aspect ratio leaves space beside the pitch.
  auto *split = new QGridLayout;
  body->addLayout(split);
  split->setHorizontalSpacing(28);
  split->setVerticalSpacing(compact ? 8 : 12);
  split->setColumnStretch(0, 4);
  split->setColumnStretch(1, 5);
  split->addWidget(label("HUD presets", "title"), 0, 0);
  auto *caption = new QWidget;
  caption->setObjectName("presetDisplay");
  auto *monitor = new QHBoxLayout(caption);
  monitor->setContentsMargins(0, 0, 0, 0);
  monitor->setSpacing(10);
  monitor->addWidget(label(display, "connected"));
  monitor->addWidget(
      label(QString("%1 × %2").arg(size.width()).arg(size.height())));
  split->addWidget(caption, 0, 1, Qt::AlignCenter);
  auto *library = new QVBoxLayout;
  library->setSpacing(compact ? 8 : 12);
  split->addLayout(library, 1, 0);
  auto *preview = new QVBoxLayout;
  preview->setSpacing(8);
  split->addLayout(preview, 1, 1);
  auto *map = new PresetMap(app.store, app.manager, size, app.target->size(),
                            *app.console.appearance().theme);
  map->setFixedHeight(presetMapHeight());
  preview->addWidget(map);
  map->addLegend(preview);
  preview->addStretch();

  library->addWidget(label(
      "Each monitor saves its own widget positions, sizes and visibility.",
      "hint"));
  names.removeAll(current);
  names.prepend(current);
  for (const auto &name : names) {
    const bool active = name == current;
    auto *entry = new QFrame;
    entry->setObjectName(active ? "activePreset" : "preset");
    auto *line = new QHBoxLayout(entry);
    line->setContentsMargins(12, 6, 8, 6);
    line->setSpacing(8);
    auto *title =
        elidedLabel(name == "default" ? "Default" : name, "stepTitle");
    line->addWidget(title, 1);
    if (active) {
      line->addWidget(label("✓  Active", "connected"));
      line->addSpacing(4);
    } else {
      line->addWidget(button(
          "Use preset", "layout-" + name,
          [this, name] {
            activatePreset(app.store.forPreset(name),
                           "Using “" + name + "” for this session.");
          },
          "quiet"));
    }
    if (name != "default" && saved.contains(name)) {
      auto *remove = button(
          "Delete", "deleteLayout-" + name,
          [this, name] { deletePreset(name); }, "removePreset");
      remove->setAccessibleName("Delete preset " + name);
      line->addWidget(remove);
    }
    entry->setMinimumHeight(50);
    library->addWidget(entry);
  }
  if (current != "default" && !saved.contains(current))
    library->addWidget(
        label("Using default positions on this monitor.", "waiting"));
  auto *edit = row(library);
  if (desktop) {
    const auto &key = app.shortcuts.bindings()[2];
    if (key.key.isEmpty())
      edit->addWidget(button(
          "Assign an edit shortcut", "assignHudKey",
          [this] { openShortcuts(); }, "quiet"));
    else {
      edit->addWidget(label(key.text(), "consoleKey"));
      edit->addWidget(label("Edit HUD in game", "rowTitle"), 1);
    }
  } else {
    auto *customize =
        button("Customize HUD", "customize", [this] { app.edit(); }, "primary");
    customize->setEnabled(!app.manager.active.empty());
    edit->addWidget(customize);
    edit->addStretch();
  }
  library->addSpacing(4);
  separator(library);
  library->addWidget(
      label("New presets start with default positions.", "hint"));
  auto *create = row(library);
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
  input->setMaximumWidth(QWIDGETSIZE_MAX);
  input->setMinimumWidth(90);
  input->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  create->setStretch(0, 1);

  if (!sources.isEmpty()) {
    auto *list = new QWidget;
    auto *options = new QVBoxLayout(list);
    options->setContentsMargins(0, 0, 0, 0);
    auto *toggle =
        button("Copy from another monitor ▾", "copyLayouts", {}, "quiet");
    toggle->setCheckable(true);
    library->addWidget(toggle, 0, Qt::AlignLeft);
    connect(toggle, &QPushButton::toggled, list, [list, toggle](bool open) {
      toggle->setText(open ? "Copy from another monitor ▴"
                           : "Copy from another monitor ▾");
      list->setVisible(open);
    });
    library->addWidget(list);
    list->hide();
    for (auto [source, presets] : sources.asKeyValueRange()) {
      for (const auto &name : presets) {
        const auto from = displayName(source);
        auto *line = row(options);
        line->addWidget(label(from, "hint"));
        line->addWidget(elidedLabel(name, "rowTitle"), 1);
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
  separator(library);
  auto *scope = new QVBoxLayout;
  scope->setSpacing(4);
  scope->addWidget(label("Widget animations", "stepTitle"));
  scope->addWidget(label("All monitors and presets", "hint"));
  library->addLayout(scope);
  auto *profiles = row(library);
  profiles->setSpacing(5);
  auto *group = new QButtonGroup(body);
  for (const auto &name : animationProfiles) {
    int fps = profileFps(name);
    auto *choice = button(
        profileTitle(name) + (fps ? QString("\n%1 FPS").arg(fps) : "\nOff"),
        "motion-" + name, [this, name] { refresh(app.applyProfile(name)); });
    choice->setCheckable(true);
    choice->setChecked(name == app.rendering);
    choice->setEnabled(!app.noMotion);
    group->addButton(choice);
    choice->setProperty("kind", "motionProfile");
    choice->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    profiles->addWidget(choice, 1);
  }
  if (app.noMotion)
    library->addWidget(label("Animations were disabled at launch."));
  library->addStretch();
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

void Settings::chatPage(QVBoxLayout *body, QHBoxLayout *actions) {
  const auto &config = app.chat.config;
  if (config.enabled)
    actions->addWidget(button("Shortcuts", "chatShortcuts", [this] {
      tabs->findChild<QPushButton *>("page-2")->click();
    }, "quiet"));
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
  QList<QLabel *> keyLabels;
  int keyWidth = 64;
  for (int i = 0; i < config.messages.size(); ++i) {
    auto *line = row(body);
    auto *keyName = label(app.shortcuts.bindings()[3 + i].text(), "rowTitle");
    keyName->setWordWrap(false);
    keyLabels << keyName;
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
  for (auto *key : keyLabels) {
    key->ensurePolished();
    keyWidth = qMax(keyWidth, key->sizeHint().width());
  }
  for (auto *key : keyLabels)
    key->setFixedWidth(keyWidth);
  body->addWidget(label("Changes save when you leave this page. Up to 64 "
                        "characters per message. Symbols depend on "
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

namespace {
// Show the keys that are already in use, including bindings outside the
// standard function row. Draft text never changes this map until Apply.
class KeyMap final : public QWidget {
  const Bindings &keys;
  Theme theme;
  bool chat;

public:
  KeyMap(const Bindings &saved, const Theme &look, bool chatEnabled)
      : keys(saved), theme(look), chat(chatEnabled) {
    setObjectName("keyMap");
    setAccessibleName("Keys used by saved shortcuts");
  }
  void paintEvent(QPaintEvent *) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto &t = theme;
    QStringList used;
    for (const auto &binding : keys)
      if (!binding.key.isEmpty() && (chat || !binding.name.startsWith("chat")))
        used.append(binding.parts());
    QStringList rows = {"Esc F1 F2 F3 F4 F5 F6 F7 F8 F9 F10 F11 F12",
                        "Grave 1 2 3 4 5 6 7 8 9 0 - =",
                        "Tab Q W E R T Y U I O P [ ] Bar",
                        "Caps A S D F G H J K L ; ' Enter",
                        "Shift Z X C V B N M , . / Shift",
                        "Ctrl Super Alt Space Alt Super Ctrl"};
    for (int i = 13; i <= 24; ++i)
      if (used.contains("F" + QString::number(i))) {
        rows.prepend("F13 F14 F15 F16 F17 F18 F19 F20 F21 F22 F23 F24");
        break;
      }
    const qreal unit = qMin(width() / 15.5, height() / (rows.size() + 2.3));
    auto f = font();
    f.setPixelSize(qRound(unit * .36));
    f.setWeight(QFont::DemiBold);
    p.setFont(f);
    p.setPen(QColor(t.accent));
    p.drawText(QRectF(0, 0, width(), unit), Qt::AlignCenter,
               "Keys used by saved shortcuts");
    qreal y = unit * 1.45;
    for (const auto &line : rows) {
      const auto parts = line.split(' ');
      const qreal step = unit * 14 / parts.size();
      qreal x = (width() - unit * 14) / 2;
      for (const auto &key : parts) {
        const bool on = used.contains(key);
        QRectF cap(x + 3, y + 3, step - 6, unit - 7);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(on ? t.accent : t.border));
        p.drawRoundedRect(cap.translated(0, 3), 5, 5);
        p.setPen(QColor(on ? t.accent : t.border));
        p.setBrush(QColor(on ? t.selected : t.surface));
        p.drawRoundedRect(cap, 5, 5);
        p.setPen(QColor(on ? t.accent : t.muted));
        p.drawText(cap, Qt::AlignCenter,
                   key == "Grave" ? "`"
                   : key == "Bar" ? "|"
                                  : key);
        x += step;
      }
      y += unit;
    }
  }
};
} // namespace

void Settings::shortcutPage(QVBoxLayout *body) {
  auto *map = new KeyMap(app.shortcuts.bindings(),
                         *app.console.appearance().theme, app.chatEnabled());
  body = editorWithPreview(body, map);
  auto *heading = row(body);
  auto *status = label({}, "shortcutSummary");
  heading->addWidget(status, 1);
  heading->addWidget(button("Restore defaults", "resetKeys", [this] {
    ask(app.confirmation("bind reset"),
        [this] { refresh(app.applyShortcut("reset")); });
  }));
  body->addWidget(
      label("Record or type a shortcut, then select Apply to save it."));
  body->setSpacing(spacious ? 20 : 10);
  auto *warning = label({}, "waiting");
  warning->hide();
  for (const auto &binding : app.shortcuts.bindings()) {
    if (binding.name.startsWith("chat") && !app.chatEnabled())
      continue;
    if (app.chatEnabled() &&
        (binding.name == "console" || binding.name == "chat1"))
      body->addWidget(label(binding.name == "console"
                                ? "OVERLAY"
                                : "CHAT · F1–F24 ONLY, NO MODIFIERS",
                            "section"));
    auto *line = row(body, binding.description);
    line->itemAt(0)->widget()->setMaximumWidth(360);
    auto *input =
        field(line, binding.text(), "key-" + binding.name, "Apply",
              [this, body, line, warning, status, map,
               &binding](const QString &value) {
                const auto error =
                    app.applyShortcut(binding.name + " " + value);
                map->update();
                // Always show the saved shortcut, even when Apply rejects a
                // draft.
                findChild<QLineEdit *>("key-" + binding.name)
                    ->setText(binding.text());
                if (!error.isEmpty()) {
                  body->removeWidget(warning);
                  body->insertWidget(body->indexOf(line) + 1, warning);
                }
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
    auto *record =
        new ShortcutRecorder(input, message, binding.name.startsWith("chat"));
    record->setObjectName("record-" + binding.name);
    record->setAccessibleName("Record shortcut for " + binding.description);
    line->insertWidget(2, record);
    input->setMaximumWidth(QWIDGETSIZE_MAX);
    line->setStretch(1, 1);
  }
  separator(body);
  body->addWidget(warning);
  body->addWidget(label(
      "For overlay controls, use F1–F24, Grave, Pipe or a letter or digit with "
      "Ctrl, Alt or Super. Type “off” to clear a shortcut.",
      "hint"));
  auto updateStatus = [this, status] {
    const auto &report = shortcutStatus.value();
    const auto &theme = *app.console.appearance().theme;
    const auto color = report.state == ShortcutStatus::Active    ? theme.accent
                       : report.state == ShortcutStatus::Warning ? theme.warning
                                                                 : theme.muted;
    status->setStyleSheet("font-weight:600;color:" + color);
    status->setText(report.summary.isEmpty() ? "In-game shortcuts"
                    : report.state == ShortcutStatus::Active
                        ? "●  " + report.summary
                        : report.summary);
  };
  shortcutUpdates = shortcutStatus.addNotifier(updateStatus);
  updateStatus();
}

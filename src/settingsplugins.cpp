#include "animationprofiles.h"
#include "overlay.h"
#include "overviewform.h"
#include "settings.h"
#include "shortcutrecorder.h"
#include "widgetpreview.h"
#include <QApplication>
#include <QButtonGroup>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QIcon>
#include <QKeyEvent>
#include <QPainter>
#include <QPointer>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QSlider>
#include <QSignalBlocker>
#include <QSvgRenderer>
#include <QVBoxLayout>
#include <algorithm>

#include "settingscontrols.h"

using namespace SettingsControls;

static QIcon libraryIcon(const Theme &theme, bool install) {
  QPixmap image(36, 36);
  image.setDevicePixelRatio(2);
  image.fill(Qt::transparent);
  QPainter p(&image);
  p.setRenderHint(QPainter::Antialiasing);
  p.setPen(QPen(QColor(theme.accent), 1.6, Qt::SolidLine, Qt::RoundCap,
                Qt::RoundJoin));
  if (install) {
    p.drawLine(9, 2, 9, 11);
    p.drawPolyline(QPolygonF{{5, 7}, {9, 11}, {13, 7}});
    p.drawPolyline(QPolygonF{{2, 11}, {2, 15}, {16, 15}, {16, 11}});
  } else {
    p.drawArc(QRectF(2.5, 2.5, 13, 13), 30 * 16, 295 * 16);
    p.drawPolyline(QPolygonF{{15, 2}, {15, 6}, {11, 6}});
  }
  p.end();
  return QIcon(image);
}

// The plugin contributes only artwork. The launcher owns the tile, padding
// and scale, including for icons with non-square view boxes.
QLabel *SettingsControls::pluginMark(const Plugins &plugins, const QString &id,
                                     const Theme &theme, int size) {
  const auto path = id == "@chat" ? QString(":/assets/chat.svg")
                                  : QDir(plugins.path(id)).filePath("icon.svg");
  QFile file(path);
  const QFileInfo info(file);
  QSvgRenderer svg;
  constexpr int maxBytes = 64 * 1024;
  if (info.isFile() && !info.isSymLink() && info.size() <= maxBytes &&
      file.open(QIODevice::ReadOnly))
    svg.load(file.read(maxBytes));

  QPixmap pixmap(size * 2, size * 2);
  pixmap.setDevicePixelRatio(2);
  pixmap.fill(Qt::transparent);
  QPainter painter(&pixmap);
  painter.setRenderHint(QPainter::Antialiasing);
  painter.setBrush(QColor(theme.hover));
  painter.setPen(Qt::NoPen);
  painter.drawRoundedRect(QRectF(0, 0, size, size), size / 4., size / 4.);
  const auto box = svg.viewBoxF().size();
  if (svg.isValid() && !svg.animated() && !box.isEmpty()) {
    QRectF bounds(QPointF(),
                  box.scaled(size * .6, size * .6, Qt::KeepAspectRatio));
    bounds.moveCenter(QPointF(size / 2., size / 2.));
    svg.render(&painter, bounds);
  } else {
    painter.scale(size / 40., size / 40.);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(theme.accent), 1.8));
    for (int x : {11, 22})
      for (int y : {11, 22})
        painter.drawRoundedRect(QRectF(x, y, 7, 7), 1, 1);
  }
  painter.end();
  auto *icon = label({}, "pluginMark");
  icon->setPixmap(pixmap);
  icon->setFixedSize(size, size);
  return icon;
}

void Settings::resizePluginPage(QWidget *content) {
  auto *library = content->findChild<QWidget *>("pluginLibrary");
  if (!library)
    return;
  // Keep the in-game list compact so the extra space goes to the controls.
  const int share = desktop ? 35 : 25;
  const int listWidth = qMax(176, qMin(width() * share / 100, width() - 715));
  library->setFixedWidth(listWidth);
  const bool descriptions = listWidth >= 340;
  const int itemHeight = descriptions ? qBound(62, height() / 12, 98) : 42;
  for (auto *item : library->findChildren<QPushButton *>()) {
    item->setFixedHeight(itemHeight);
    item->findChild<QLabel *>("pluginDescription")->setVisible(descriptions);
    item->findChild<QLabel *>("pluginMark")->setVisible(listWidth >= 210);
  }
  auto *inspector = content->findChild<QWidget *>("pluginInspector");
  const int margin = qBound(10, (width() - 600) / 40, 32);
  inspector->layout()->setContentsMargins(margin, margin, margin, margin);
  if (auto *preview = inspector->findChild<QWidget *>("widgetPreview"))
    preview->setFixedHeight(qBound(200, height() * 28 / 100, 460));
}

static QString visibilityName(const QString &key) {
  static const QMap<QString, QString> names{{"match", "Matches"},
                                            {"goalReplay", "Goal replays"},
                                            {"postMatch", "After the match"},
                                            {"spectator", "While spectating"},
                                            {"freeplay", "Free Play"},
                                            {"training", "Custom Training"},
                                            {"savedReplay", "Saved replays"}};
  return names.value(key, key);
}

void Settings::overviewCommand(const QString &name) {
  QPointer<Plugin> plugin = app.manager.find(selected);
  if (!plugin || !plugin->consoleCommands.contains(name))
    return;
  const auto prompt = app.confirmation(plugin->commandName(name));
  auto run = [this, plugin, name] {
    if (plugin && app.manager.find(selected) == plugin)
      refreshPluginOptions(plugin->runCommand(name, {}));
  };
  if (prompt.isEmpty())
    run();
  else
    ask(prompt, run);
}

void Settings::pluginPage(QVBoxLayout *body) {
  auto plugins = app.manager.catalog();
  const QString chatId = "@chat";
  const auto firstWidget = plugins.isEmpty() ? chatId : plugins.firstKey();
  if (app.chatAvailable())
    plugins[chatId] = {
        "Chat", "Send messages with shortcuts or automatically at match end."};
  const auto &theme = *app.console.appearance().theme;
  if (!plugins.contains(selected))
    selected = firstWidget;
  auto *toolbar = row(body);
  toolbar->addWidget(
      label(QString("%1 installed  ·  %2 enabled")
                .arg(plugins.size())
                .arg(app.manager.active.size() + int(app.chatEnabled())),
            "stepTitle"));
  toolbar->addStretch();
  if (!app.manager.storePath().isEmpty()) {
    auto *install = button(
        "  Install from file", "installPlugin",
        [this] {
          if (commitChat())
            installPackage();
        },
        "libraryAction");
    auto *browse = button(
        "  Browse updates", "browseUpdates", [this] { openUpdates(); },
        "libraryAction");
    for (auto *action : {install, browse}) {
      action->setIcon(libraryIcon(theme, action == install));
      action->setIconSize({18, 18});
      toolbar->addWidget(action);
    }
  }

  auto *columns = row(body);
  columns->setSpacing(16);
  auto *library = new QWidget;
  library->setObjectName("pluginLibrary");
  auto *list = new QVBoxLayout(library);
  list->setContentsMargins(0, 0, 0, 0);
  list->setSpacing(0);
  columns->addWidget(library, 0, Qt::AlignTop);
  for (auto [id, info] : plugins.asKeyValueRange()) {
    auto name = info.title.isEmpty() ? id : info.title;
    auto *item = button(
        "", "plugin-" + id,
        [this, id] {
          if (!commitChat()) {
            findChild<QPushButton *>("plugin-" + id)
                ->setChecked(selected == id);
            return;
          }
          selected = id;
          refresh();
        },
        "item");
    item->setCheckable(true);
    item->setChecked(selected == id);
    item->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto *line = new QHBoxLayout(item);
    line->setContentsMargins(8, 0, 8, 0);
    line->setSpacing(8);
    line->addWidget(pluginMark(app.manager, id, theme, 32));
    auto *copy = new QVBoxLayout;
    copy->setSpacing(4);
    copy->setAlignment(Qt::AlignVCenter);
    copy->addWidget(elidedLabel(name, "rowTitle"));
    copy->addWidget(elidedLabel(info.description, "pluginDescription"));
    line->addLayout(copy, 1);
    const bool on = id == chatId ? app.chat.config.enabled
                                 : app.manager.find(id) != nullptr;
    const auto state = !info.error.isEmpty() ? "Failed" : on ? "On" : "Off";
    auto *status = label(QString("● ") + state, "hint");
    status->setWordWrap(false);
    const auto description = name + " · " + state;
    item->setToolTip(info.description.isEmpty() ? description
                                                : info.description);
    item->setAccessibleDescription(info.description);
    if (!info.error.isEmpty() || on)
      status->setStyleSheet(
          "color:" + (info.error.isEmpty() ? theme.accent : theme.warning));
    line->addWidget(status);
    item->setAccessibleName(description);
    list->addWidget(item);
  }
  auto *inspector = new QFrame;
  inspector->setObjectName("pluginInspector");
  auto *details = new QVBoxLayout(inspector);
  details->setSpacing(height() < 630 ? 7 : 10);
  columns->addWidget(inspector, 1, Qt::AlignTop);
  if (plugins.isEmpty()) {
    details->addWidget(
        label("No plugins found in " + app.cli.value("plugins")));
    return;
  }
  const auto id = selected;
  const auto info = plugins.value(id);
  const bool chat = id == chatId;
  auto *plugin = app.manager.find(id);
  const bool enabled = chat ? app.chat.config.enabled : plugin != nullptr;
  const auto title = info.title.isEmpty() ? id : info.title;
  auto *header = new QWidget;
  header->setObjectName("pluginHeader");
  auto *identity = new QHBoxLayout(header);
  identity->setContentsMargins(0, 0, 0, 0);
  identity->setSpacing(10);
  identity->addWidget(pluginMark(app.manager, id, theme, 48));
  auto *caption = new QVBoxLayout;
  caption->setSpacing(3);
  identity->addLayout(caption, 1);
  auto *heading = row(caption);
  auto *name = elidedLabel(title, "pluginName");
  name->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
  heading->addWidget(name);
  if (chat || !info.version.isEmpty())
    heading->addWidget(
        label(chat ? "Built-in" : "v" + info.version, "versionTag"), 0,
        Qt::AlignVCenter);
  heading->addStretch();
  const QString toggleId =
      chat ? (enabled ? "disableChat" : "enableChat") : "togglePlugin";
  heading->addWidget(
      enableSwitch(theme, toggleId, title, enabled, [this, id, enabled, chat] {
        if (chat) {
          if (saveChat(!enabled))
            refresh();
          return;
        }
        auto error = app.manager.load(id, !enabled);
        refresh(error);
        raise();
      }));
  caption->addWidget(elidedLabel(info.description, "pluginAbout"));
  header->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
  details->addWidget(header);

  auto *views = row(details);
  views->setSpacing(14);
  auto *strip = new QFrame;
  strip->setObjectName("pluginTabs");
  strip->setProperty("single", chat);
  strip->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
  auto *segments = new QHBoxLayout(strip);
  segments->setContentsMargins(3, 3, 3, 3);
  segments->setSpacing(3);
  views->addWidget(strip);
  auto *group = new QButtonGroup(strip);
  for (bool visibility : {false, true}) {
    if (chat && visibility)
      continue;
    auto *tab = button(
        visibility ? "Visibility" : "Overview",
        visibility ? "pluginVisibility" : "pluginOverview",
        [this, visibility, chat] {
          if (!chat && editingVisibility != visibility) {
            editingVisibility = visibility;
            refresh();
          }
        },
        "pluginTab");
    tab->setCheckable(true);
    tab->setChecked(chat || editingVisibility == visibility);
    tab->setEnabled(!chat);
    tab->setFocusPolicy(Qt::TabFocus);
    group->addButton(tab);
    segments->addWidget(tab, 1);
  }
  views->addStretch();
  if (chat) {
    chatPage(details, views);
    return;
  }
  auto addNotice = [&] {
    const bool needsPlayer =
        info.requiresPlayer && app.profile.api.player.isEmpty();
    if (!needsPlayer && !app.manager.isPackage(id))
      return;
    auto *notice = row(details);
    if (needsPlayer) {
      notice->addWidget(label("Personal stats need an account.", "waiting"), 1);
      notice->addWidget(button(
          "Choose account", "choosePlayer",
          [this] { tabs->findChild<QPushButton *>("page-3")->click(); },
          "quiet"));
    } else {
      notice->addStretch();
    }
    if (app.manager.isPackage(id))
      notice->addWidget(button(
          app.manager.isBundled(id) ? "Revert" : "Remove", "removePackage",
          [this, id] {
            ask("Remove the installed package for " + id +
                    "? Saved settings will be kept.",
                [this, id] {
                  auto e = app.manager.uninstall(id);
                  refresh(e.isEmpty() ? "Package removed." : e);
                  updatesChanged();
                });
          },
          "quiet"));
  };
  if (editingVisibility) {
    addNotice();
    if (plugin) {
      visibilityPage(details, views, *plugin, true);
    } else {
      // Use the same isolated sample as Overview, without enabling the HUD.
      WidgetPreview preview(app.manager, id, app.profile.api.display,
                            app.rendering, app.console.appearance());
      visibilityPage(details, views, preview.sample(), false);
    }
    details->addStretch();
    return;
  }
  if (plugin && plugin->overview.room() && plugin->error.isEmpty()) {
    addNotice();
    bingoPage(details, views, *plugin);
    return;
  }
  auto *preview = new WidgetPreview(app.manager, id, app.profile.api.display,
                                    app.rendering, app.console.appearance());
  const auto &sample = preview->sample();
  details->addWidget(preview);
  addNotice();
  if (!plugin) {
    if (!sample.settings.isEmpty())
      details->addWidget(
          label("Enable this plugin to customize its settings."));
  } else if (!plugin->error.isEmpty()) {
    details->addWidget(label(plugin->error));
  } else if (plugin->overview.custom() || !plugin->settings.isEmpty()) {
    separator(details);
    auto *options = row(details);
    options->addWidget(label("OPTIONS", "section"), 1);
    options->addWidget(button(
        "Restore defaults", "resetOptions",
        [this, id] {
          ask(app.confirmation("plugin.reset " + id), [this, id] {
            refreshPluginOptions(app.manager.resetOptions(id));
          });
        },
        "quiet"));
    if (plugin->overview.custom()) {
      details->addWidget(new OverviewForm(
          *plugin, theme, scroll, plugin->settings,
          [this, id](QString key, QString value) {
            refreshPluginOptions(app.manager.setOption(id, key, value));
          },
          [this](QString name) { overviewCommand(name); }));
    } else
      for (auto [key, option] :
           std::as_const(plugin->options).asKeyValueRange()) {
        const auto value = plugin->settings.value(key);
        auto change = [this, id, key, option](const QString &text) {
          if (option.color) {
            const auto error = option.validate(text);
            if (!error.isEmpty()) {
              message->setText(error);
              return;
            }
          }
          refreshPluginOptions(app.manager.setOption(id, key, text));
        };
        if (key == "style" && plugin->hasDesigns() &&
            option.choices.size() <= 5) {
          details->addWidget(label(option.label, "rowTitle"));
          auto *choices = row(details);
          choices->setSpacing(6);
          // Render the same sample match for every choice, without changing
          // the active HUD or calling into the live script.
          WidgetPreview thumbnails(app.manager, id, app.profile.api.display,
                                   "competitive", app.console.appearance(),
                                   false);
          auto &demo = thumbnails.sample();
          for (const auto &choice : option.choices) {
            demo.settings[key] = choice;
            demo.deliver("SettingsChanged", demo.settings, false);
            demo.place(demo.original);
            auto *pick = button(
                {}, "option-style-" + choice,
                [change, choice] { change(choice); }, "overviewChoice");
            pick->setCheckable(true);
            pick->setChecked(choice == value.toString());
            pick->setAccessibleName(choice);
            pick->setToolTip(choice);
            pick->setMinimumHeight(80);
            pick->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            auto *stack = new QVBoxLayout(pick);
            stack->setContentsMargins(3, 4, 3, 5);
            stack->setSpacing(3);
            auto *image = new QLabel;
            image->setAlignment(Qt::AlignCenter);
            auto icon = demo.grab().scaled(160, 72, Qt::KeepAspectRatio,
                                           Qt::SmoothTransformation);
            icon.setDevicePixelRatio(2);
            image->setPixmap(icon);
            stack->addWidget(image, 1);
            auto *caption = label(choice, "hint");
            caption->setAlignment(Qt::AlignCenter);
            stack->addWidget(caption);
            choices->addWidget(pick, 1);
          }
        } else {
          optionRow(details, scroll, key, option, value, change);
        }
      }
  }
  if (sample.error.isEmpty()) {
    auto *summary = new QFrame;
    summary->setObjectName("pluginSummary");
    auto *line = new QHBoxLayout(summary);
    line->setContentsMargins(14, 10, 14, 10);
    auto *copy = new QVBoxLayout;
    copy->setSpacing(3);
    copy->addWidget(label("Visibility", "rowTitle"));
    const auto &visibility = (plugin ? *plugin : sample).visibilityOptions();
    QStringList active;
    for (const auto &key : WidgetVisibility::keys)
      if (visibility.enabled(key))
        active.append(visibilityName(key));
    copy->addWidget(label(
        active.isEmpty() ? "Hidden everywhere" : active.join("  ·  "), "hint"));
    line->addLayout(copy, 1);
    line->addWidget(button(
        "Edit visibility →", "editVisibility",
        [this] {
          editingVisibility = true;
          refresh();
        },
        "quiet"));
    details->addWidget(summary);
  }
}

void Settings::visibilityPage(QVBoxLayout *body, QHBoxLayout *views,
                              const Plugin &plugin, bool enabled) {
  if (!plugin.error.isEmpty()) {
    body->addWidget(label(plugin.error));
    return;
  }
  const auto id = plugin.id;
  const auto options = plugin.visibilityOptions();
  if (!enabled)
    body->addWidget(
        label("These settings apply when you enable the plugin.", "hint"));
  auto *reset = button(
      "Reset visibility", "resetVisibility",
      [this, id] { refreshPluginOptions(app.manager.saveVisibility(id, {}, true)); },
      "quiet");
  views->addWidget(reset);
  auto updateReset = [this, id, reset, custom = !options.overrides.isEmpty()] {
    reset->setVisible(custom || app.manager.hasOpacityOverride(id));
  };
  updateReset();
  auto *opacity = row(body);
  auto *slider = new QSlider(Qt::Horizontal);
  slider->setObjectName("pluginOpacity");
  slider->setAccessibleName("Widget opacity");
  slider->setRange(10, 100);
  slider->setTracking(false);
  slider->setValue(app.manager.opacity(id));
  slider->setMinimumHeight(38);
  slider->setMaximumWidth(240);
  const auto hint = QString("Default opacity is %1%.")
                        .arg(app.manager.defaultOpacity(id));
  slider->setToolTip(hint);
  slider->setAccessibleDescription(hint);
  auto *percent = label({}, "rowTitle");
  percent->setFixedWidth(72);
  percent->setAlignment(Qt::AlignCenter);
  // Keep the value aligned with the visibility switches below.
  opacity->addWidget(label("Opacity", "rowTitle"), 1);
  opacity->addWidget(slider, 2);
  opacity->addWidget(percent);
  auto display = [percent](int value) {
    percent->setText(QString::number(value) + "%");
  };
  display(slider->value());
  connect(slider, &QSlider::sliderMoved, percent, display);
  connect(slider, &QSlider::valueChanged, slider,
          [this, id, slider, display, updateReset](int value) {
            const auto error = app.manager.saveOpacity(id, value);
            if (!error.isEmpty()) {
              const QSignalBlocker block(slider);
              slider->setValue(app.manager.opacity(id));
            }
            display(slider->value());
            updateReset();
            message->setText(error);
          });

  auto add = [this, body, id, options](const QString &key,
                                       const QString &hint = {}) {
    const auto name = visibilityName(key);
    auto *line = row(body);
    auto *copy = new QVBoxLayout;
    copy->setSpacing(2);
    copy->addWidget(label(name, "rowTitle"));
    if (!hint.isEmpty())
      copy->addWidget(label(hint, "hint"));
    line->addLayout(copy, 1);
    const bool on = options.enabled(key);
    const QString initial =
        options.defaultFor(key) ? "Default on" : "Default off";
    if (options.overrides.contains(key))
      line->addWidget(label(initial, "hint"));
    auto *toggle = button(
        on ? "On" : "Off", "visibility-" + key, [this, id, key, options, on] {
          auto next = options;
          next.set(key, !on);
          refreshPluginOptions(app.manager.saveVisibility(id, next.overrides));
        });
    toggle->setAccessibleName(name);
    toggle->setAccessibleDescription(hint + " " + initial);
    toggle->setToolTip(initial);
    toggle->setCheckable(true);
    toggle->setChecked(on);
    toggle->setMinimumWidth(72);
    line->addWidget(toggle);
  };
  separator(body);
  body->addWidget(label("LIVE MATCHES", "section"));
  add("match", "Includes countdowns, pauses and overtime.");
  add("goalReplay");
  add("postMatch", "Podium, final scoreboard and highlights.");
  add("spectator", "Use the same settings when you spectate.");
  separator(body);
  body->addWidget(label("PRACTICE AND REPLAYS", "section"));
  add("freeplay");
  add("training");
  add("savedReplay");

  if (plugin.hasVisibilityRule()) {
    QString hint = "This plugin controls when it appears in the selected modes.";
    if (id == "scoreboard")
      hint = "The scoreboard needs both the score and the game clock.";
    else if (id == "rivals")
      hint = "Déjà Vu appears when at least one other player is present.";
    body->addWidget(label(hint, "hint"));
  }
}

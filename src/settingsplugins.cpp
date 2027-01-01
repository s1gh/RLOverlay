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

static QIcon libraryIcon(const Theme &theme, bool install) {
  QPixmap image(36, 36);
  image.setDevicePixelRatio(2);
  image.fill(Qt::transparent);
  QPainter p(&image);
  p.setRenderHint(QPainter::Antialiasing);
  p.setPen(QPen(QColor(theme.accent), 1.6, Qt::SolidLine,
                Qt::RoundCap, Qt::RoundJoin));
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
  auto *columns = row(body);
  columns->setSpacing(24);
  auto *library = new QFrame;
  library->setObjectName("pluginLibrary");
  auto *list = new QVBoxLayout(library);
  list->setContentsMargins(9, 12, 9, 9);
  list->setSpacing(3);
  columns->addWidget(library, 1, Qt::AlignTop);
  auto *count = row(list);
  count->setContentsMargins(10, 2, 10, 6);
  count->addWidget(label("INSTALLED", "section"));
  count->addStretch();
  count->addWidget(
      label(QString("%1 of %2 enabled")
                .arg(app.manager.active.size() + int(app.chatEnabled()))
                .arg(plugins.size()),
            "hint"));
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
    item->setFixedHeight(height() < 630 ? 34 : 39);
    item->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto *line = new QHBoxLayout(item);
    line->setContentsMargins(10, 0, 12, 0);
    auto *text = label(name, "rowTitle");
    text->setWordWrap(false);
    text->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    line->addWidget(text, 1);
    const bool on = id == chatId ? app.chat.config.enabled
                                 : app.manager.find(id) != nullptr;
    auto *status = label(!plugins.value(id).error.isEmpty() ? "Failed"
                         : on                               ? "On"
                                                            : "Off",
                         "hint");
    item->setToolTip(name + (on ? " is enabled" : " is disabled"));
    if (!info.error.isEmpty() || on)
      status->setStyleSheet("color:" + (info.error.isEmpty() ? theme.accent : theme.warning));
    line->addWidget(status);
    item->setAccessibleName(name + (on ? ", enabled" : ", disabled"));
    list->addWidget(item);
  }
  if (!app.manager.storePath().isEmpty()) {
    list->addSpacing(6);
    separator(list);
    list->addSpacing(4);
    auto *install = button("  Install from file", "installPlugin", [this] {
      if (commitChat())
        installPackage();
    }, "libraryAction");
    auto *browse = button("  Browse updates", "browseUpdates",
                          [this] { openUpdates(); }, "libraryAction");
    for (auto *action : {install, browse}) {
      action->setIcon(libraryIcon(theme, action == install));
      action->setIconSize({18, 18});
      list->addWidget(action);
    }
  }

  auto *details = new QVBoxLayout;
  details->setSpacing(height() < 630 ? 7 : 9);
  columns->addLayout(details, 2);
  if (plugins.isEmpty()) {
    details->addWidget(label("No plugins found in " + app.cli.value("plugins")));
    return;
  }
  const auto id = selected;
  const auto info = plugins.value(id);
  if (id == chatId) {
    chatPage(details);
    return;
  }
  auto *plugin = app.manager.find(id);
  const bool enabled = plugin;
  // Size the header independently of the options below the preview. Reserve
  // room for a two-line title, the account prompt and the view controls.
  auto *header = new QWidget;
  auto *headerRows = new QVBoxLayout(header);
  headerRows->setContentsMargins(0, 0, 0, 0);
  headerRows->setSpacing(details->spacing());
  header->setMinimumHeight(52 + 32 + 32 + 2 * details->spacing());
  header->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
  details->addWidget(header);
  auto *heading = row(headerRows);
  const auto title = info.title.isEmpty() ? id : info.title;
  heading->addWidget(label(title, "title"));
  if (!info.version.isEmpty())
    heading->addWidget(label("v" + info.version, "versionTag"), 0, Qt::AlignVCenter);
  heading->addStretch();
  heading->addWidget(enableSwitch(theme, "togglePlugin", title, enabled,
      [this, id, enabled] {
        auto error = app.manager.load(id, !enabled);
        refresh(error);
        raise();
      }));
  auto *notice = row(headerRows);
  if (info.requiresPlayer && app.profile.api.player.isEmpty()) {
    notice->addWidget(label("Personal stats need an account.", "waiting"), 1);
    notice->addWidget(button(
        "Choose account", "choosePlayer",
        [this] { tabs->findChild<QPushButton *>("page-3")->click(); },
        "quiet"));
  } else {
    notice->addWidget(label(info.description), 1);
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
  auto *views = row(headerRows);
  views->setSpacing(5);
  auto *group = new QButtonGroup(views);
  for (bool visibility : {false, true}) {
    auto *tab = button(
        visibility ? "Visibility" : "Overview",
        visibility ? "pluginVisibility" : "pluginOverview",
        [this, visibility] {
          if (editingVisibility != visibility) {
            editingVisibility = visibility;
            refresh();
          }
        },
        "pluginTab");
    tab->setCheckable(true);
    tab->setChecked(editingVisibility == visibility);
    group->addButton(tab);
    views->addWidget(tab);
  }
  views->addStretch();
  if (editingVisibility) {
    if (plugin) {
      visibilityPage(details, *plugin, true);
    } else {
      // Use the same isolated sample as Overview, without enabling the HUD.
      WidgetPreview preview(app.manager, id, app.profile.api.display,
                            app.rendering, app.console.appearance());
      visibilityPage(details, preview.sample(), false);
    }
    details->addStretch();
    return;
  }
  if (id == "bingo" && enabled && plugin->error.isEmpty()) {
    bingoPage(details);
    return;
  }
  auto *preview = new WidgetPreview(app.manager, id, app.profile.api.display,
                                    app.rendering, app.console.appearance());
  const auto &sample = preview->sample();
  // Keep the preview frame stable when switching plugins or toggling options.
  preview->setFixedHeight(height() < 630 ? 248 : 272);
  details->addWidget(preview);
  if (sample.error.isEmpty()) {
    views->addWidget(label(QString("%1 × %2 px")
                               .arg(sample.original.width())
                               .arg(sample.original.height()),
                           "hint"));
    if (app.motion)
      views->addWidget(button(
          "▶   Replay animation", "replayPreview",
          [preview] { preview->replay(); }, "quiet"));
    else
      views->addWidget(label("Animations off", "hint"));
  }
  if (!plugin) {
    if (!sample.settings.isEmpty())
      details->addWidget(
          label("Enable this plugin to customize its settings."));
  } else if (!plugin->error.isEmpty()) {
    details->addWidget(label(plugin->error));
  } else if (!plugin->settings.isEmpty()) {
    separator(details);
    auto *options = row(details);
    options->addWidget(label("OPTIONS", "section"), 1);
    options->addWidget(button("Restore defaults", "resetOptions", [this, id] {
      ask(app.confirmation("plugin.reset " + id), [this, id] {
        refreshPluginOptions(app.manager.resetOptions(id));
      });
    }, "quiet"));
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
      optionRow(details, scroll, key, option, value, change);
    }
  }
  details->addStretch();
}

void Settings::visibilityPage(QVBoxLayout *body, const Plugin &plugin,
                              bool enabled) {
  if (!plugin.error.isEmpty()) {
    body->addWidget(label(plugin.error));
    return;
  }
  const auto id = plugin.id;
  const auto options = plugin.visibilityOptions();
  auto *head = row(body);
  head->addWidget(label("SHOW WIDGET", "section"));
  head->addStretch();
  auto *reset = button(
      "Reset visibility", "resetVisibility",
      [this, id] { refreshPluginOptions(app.manager.saveVisibility(id, {})); },
      "quiet");
  reset->setEnabled(!options.overrides.isEmpty());
  head->addWidget(reset);
  if (!enabled)
    body->addWidget(
        label("These choices take effect when you enable the plugin.", "hint"));
  if (plugin.hasVisibilityRule())
    body->addWidget(
        label("The plugin can also hide itself when its conditions aren't met.",
              "hint"));

  auto add = [this, body, id, options](const QString &key, const QString &name,
                                       const QString &hint = {}) {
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
  add("match", "Matches", "Includes countdowns, pauses and overtime.");
  add("goalReplay", "Goal replays");
  add("postMatch", "After the match",
      "Podium, final scoreboard and highlights.");
  add("spectator", "While spectating",
      "Extends the match choices above to spectators.");
  separator(body);
  add("freeplay", "Free Play");
  add("training", "Custom Training");
  add("savedReplay", "Saved replays");
}

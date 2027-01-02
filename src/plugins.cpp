#include "plugins.h"
#include "events.h"
#include "jsonfile.h"
#include "manifest.h"
#include "package.h"
#include <QtConcurrentRun>
#include <cmath>

Plugins::Plugins(QDir directory, QString configPath, Api &game,
                 Motion &animator, QStringList trustedPlugins,
                 QString packageDir)
    : root(directory), store(packageDir),
      configKey(store.isEmpty() ? directory.absolutePath()
                                : QString("installed")),
      file(configPath), api(game), motion(animator), allowed(trustedPlugins) {
  QFile input(file);
  if (input.exists()) {
    QJsonDocument parsed;
    if (input.open(QIODevice::ReadOnly))
      parsed = QJsonDocument::fromJson(input.readAll());
    document = parsed.object();
    valid = parsed.isObject() && (!document.contains(configKey) ||
                                  document.value(configKey).isObject());
    saved = document.value(configKey).toObject();
  }
  if (!store.isEmpty()) {
    const QDir dir(store);
    for (const auto &name :
         dir.entryList({"*.rlplugin"}, QDir::Files | QDir::NoSymLinks)) {
      QFile file(dir.filePath(name));
      if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << file.errorString();
        continue;
      }
      const auto id = QFileInfo(name).completeBaseName();
      if (auto err = stage(file.read(PluginPackage::maxSize + 1), id, true);
          !err.isEmpty())
        qWarning().noquote() << name << err;
    }
  }
  // Disk data can be filtered only after its persistence key has been
  // validated.
  for (const auto &id : installedIds()) {
    const auto info = PluginManifest::read(path(id));
    if (info.error.isEmpty() && !info.persistStorageWhen.isEmpty())
      persistenceOptions.insert(id, info.persistStorageWhen);
  }
  saved = persistentConfig(saved);
  timer.setSingleShot(true);
  timer.setInterval(750);
  QObject::connect(&timer, &QTimer::timeout, [this] {
    if (!valid || !dirty || writing)
      return;
    collectStorage();
    // The worker only receives a snapshot, never Lua or widget objects.
    dirty = false;
    writing = true;
    publication.superseded = false;
    writer.setFuture(QtConcurrent::run(
        [path = file, data = snapshot(saved), &state = publication] {
          QSaveFile output(path);
          const bool staged = stageJson(output, data);
          QMutexLocker guard(&state.mutex);
          // A newer explicit save can win while this copy is being written.
          return state.superseded || (staged && output.commit());
        }));
  });
  QObject::connect(&writer, &QFutureWatcher<bool>::finished, [this] {
    if (!writing || !writer.isFinished())
      return;
    const bool changedWhileWriting = dirty;
    finishWrite();
    if (changedWhileWriting && !timer.isActive())
      timer.start();
    if (!publication.superseded && !writer.result() && warning)
      warning("Could not save plugin data in " + this->file);
  });
}

// Only shutdown needs to wait for an unfinished worker.
void Plugins::finishWrite() {
  if (!writing)
    return;
  writer.waitForFinished();
  if (!publication.superseded && !writer.result())
    dirty = true;
  writing = false;
}

Plugins::~Plugins() {
  finishWrite();
  if (dirty && !save())
    qWarning() << "Cannot save plugin data" << file;
}

QStringList Plugins::installedIds() const {
  root.refresh();
  auto ids = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
  ids.removeIf(
      [this](const QString &id) { return !root.exists(id + "/plugin.json"); });
  for (const auto &id : packages.keys())
    if (!ids.contains(id))
      ids.append(id);
  ids.sort();
  return ids;
}

QMap<QString, Plugins::Info> Plugins::catalog() const {
  QMap<QString, Info> result;
  for (const auto &id : installedIds()) {
    auto meta = PluginManifest::read(path(id));
    result[id] = {meta.title, meta.description, meta.requiresPlayer,
                  failures.value(id, meta.error),
                  meta.spec.value("version").toString()};
  }
  return result;
}

QJsonObject Plugins::storageFor(const QString &id) const {
  // Active plugins can have changes waiting for the next save.
  if (auto *plugin = find(id))
    return plugin->storage;
  return saved.value(id).toObject()["storage"].toObject();
}

Plugin *Plugins::find(const QString &id) const {
  for (const auto &p : active)
    if (p->id == id)
      return p.get();
  return nullptr;
}

void Plugins::scheduleSave() {
  dirty = true;
  if (!timer.isActive())
    timer.start();
}

// Keep the full state in memory across reloads. Filter only the disk copy.
QJsonObject Plugins::persistentConfig(QJsonObject config) const {
  for (auto [id, key] : persistenceOptions.asKeyValueRange()) {
    auto plugin = config.value(id).toObject();
    if (plugin.contains("storage") &&
        !plugin.value("settings").toObject().value(key).toBool()) {
      plugin.remove("storage");
      config[id] = plugin;
    }
  }
  return config;
}

QJsonObject Plugins::snapshot(const QJsonObject &config) const {
  auto updated = document;
  updated[configKey] = persistentConfig(config);
  return updated;
}

bool Plugins::publishConfig(const QJsonObject &data) {
  QSaveFile output(file);
  if (!stageJson(output, data))
    return false;
  QMutexLocker guard(&publication.mutex);
  if (!output.commit())
    return false;
  publication.superseded = true;
  return true;
}

bool Plugins::writeConfig(const QJsonObject &config) {
  return publishConfig(snapshot(config));
}

void Plugins::collectStorage() {
  for (const auto &p : active) {
    auto config = saved.value(p->id).toObject();
    if (config.value("storage").toObject() != p->storage) {
      config["storage"] = p->storage;
      saved[p->id] = config;
    }
  }
}

bool Plugins::save() {
  if (!valid)
    return false;
  collectStorage();
  if (!writeConfig(saved))
    return false;
  timer.stop();
  dirty = false;
  return true;
}

bool Plugins::commit(const QString &id, const QJsonObject &config) {
  auto old = saved.value(id);
  saved[id] = config;
  if (save())
    return true;
  saved.insert(id, old);
  return false;
}

static void initialize(Plugin &plugin, const Api &api, bool animate = false) {
  plugin.deliver("Loaded", {}, false);
  if (!api.state.isEmpty())
    for (const auto &event : Events{}.updates(api))
      plugin.deliver(event.name, event.data, animate);
}

// Preview scripts can use saved preferences, but never real storage or
// commands.
std::unique_ptr<Plugin> Plugins::makePreview(const QString &id, Api &sample,
                                             Motion &animator,
                                             QWidget *parent) const {
  auto config = saved.value(id).toObject();
  config["enabled"] = true;
  config.remove("storage");
  auto widget = std::make_unique<Plugin>(path(id), sample, false, animator,
                                         config, PluginMemory{},
                                         logger.debug ? logger : PluginLog{});
  if (parent && widget->error.isEmpty()) {
    widget->setParent(parent);
    widget->show();
  }
  if (widget->error.isEmpty())
    widget->setHudOpacity(opacity(id));
  initialize(*widget, sample, parent != nullptr);
  widget->deliver("Preview", Events::match(sample), true);
  return widget;
}

QString Plugins::preview(const QString &id) {
  std::unique_ptr<Plugin> widget;
  if (id != "stop") {
    if (!installedIds().contains(id))
      return "Unknown plugin: " + id;
    widget = makePreview(id, api, motion);
    if (!widget->error.isEmpty())
      return id + " — " + widget->error;
  }
  active.clear();
  if (widget)
    active.push_back(std::move(widget));
  if (changed)
    changed();
  return {};
}

void Plugins::resetMatch() {
  for (auto &data : inactiveMemory)
    data.match = {};
  for (const auto &plugin : active)
    plugin->memory.match = {};
}

bool Plugins::resetAll() {
  if (!publishConfig({}))
    return false;
  timer.stop();
  dirty = false;
  inactiveMemory.clear();
  document = {};
  saved = {};
  active.clear();
  return true;
}

QString Plugins::load(QString id, std::optional<bool> enable,
                      bool clearStorage) {
  return loadImpl(id, enable, clearStorage, {});
}

QString Plugins::loadImpl(QString id, std::optional<bool> enable,
                          bool clearStorage, std::function<bool()> publish) {
  if (clearStorage && (id.isEmpty() || enable.has_value()))
    return "Select one plugin to clear";
  if (!valid)
    return "Invalid plugin data file: " + file;
  const auto ids = installedIds();
  const bool startup = !started && id.isEmpty();
  if (ids.isEmpty() && !root.exists())
    return "No plugins in " + root.absolutePath();
  if (!id.isEmpty() && !ids.contains(id))
    return "Unknown plugin: " + id;
  if (dirty && !save())
    return "Could not save plugin data";
  decltype(active) next;
  for (const auto &key : ids) {
    if (!id.isEmpty() && key != id)
      continue;
    auto config = saved.value(key).toObject();
    if (clearStorage) {
      config.remove("storage");
      if (!find(key))
        continue;
    }
    if (enable)
      config["enabled"] = *enable;
    if (!config.value("enabled").toBool(true)) {
      if (!enable && !id.isEmpty())
        return "Plugin disabled. Use plugin.enable " + id;
      continue;
    }
    const auto *previous = find(key);
    const auto memory = previous ? previous->memory : inactiveMemory.value(key);
    auto p = std::make_unique<Plugin>(path(key), api,
                                      allowed.contains(key) && !isPackage(key),
                                      motion, config, memory, logger);
    if (!p->enabled) {
      if (!id.isEmpty())
        return "Plugin disabled. Use plugin.enable " + id;
      continue;
    }
    // A previously installed room package may predate overview.json. Use
    // the bundled plugin's form for that case, without embedding it in Qt.
    if (isPackage(key) && !p->overview.custom() &&
        root.exists(key + "/overview.json")) {
      const auto bundled = PluginManifest::read(root.filePath(key));
      if (bundled.error.isEmpty() && bundled.overview.room())
        p->overview = bundled.overview;
    }
    initialize(*p, api);
    if (!p->error.isEmpty()) {
      const auto message = key + " - " + p->error;
      if (!startup)
        return message;
      failures[key] = p->error;
      qWarning().noquote() << message;
      if (warning)
        warning(message);
      continue;
    }
    p->setHudOpacity(opacity(key));
    next.push_back(std::move(p));
  }
  if (clearStorage) {
    // Build the replacement first. Leave the running Lua state intact on
    // failure.
    auto nextSaved = saved;
    auto config = nextSaved.value(id).toObject();
    config.remove("storage");
    nextSaved[id] = config;
    if (!writeConfig(nextSaved))
      return "Could not clear plugin data";
    saved = nextSaved;
    if (!find(id))
      return {};
  }
  // An in-place update should not rewrite or implicitly enable a plugin's
  // preferences.
  if (enable && !publish) {
    auto config = saved.value(id).toObject();
    config["enabled"] = *enable;
    if (!commit(id, config))
      return "Could not save plugin preferences";
  }
  if (publish && !publish())
    return "Could not save plugin package";
  // Keep transient values across disable/enable. A failed reload never
  // publishes the candidate's memory.
  for (const auto &p : active)
    if (id.isEmpty() || p->id == id)
      inactiveMemory[p->id] = p->memory;
  started = true;
  if (id.isEmpty()) {
    if (!startup)
      failures.clear();
    active.clear();
  } else
    std::erase_if(active, [&](const auto &p) { return p->id == id; });
  if (!id.isEmpty())
    failures.remove(id);
  for (auto &p : next) {
    inactiveMemory.remove(p->id);
    if (p->persistStorageWhen.isEmpty())
      persistenceOptions.remove(p->id);
    else
      persistenceOptions[p->id] = p->persistStorageWhen;
    p->storageChanged = [this] { scheduleSave(); };
    if (p->storage != saved.value(p->id).toObject().value("storage").toObject())
      scheduleSave();
    active.push_back(std::move(p));
  }
  if (changed)
    changed();
  return {};
}

QMap<QString, QString> Plugins::commands() const {
  QMap<QString, QString> result;
  for (const auto &p : active) {
    if (!p->error.isEmpty())
      continue;
    for (auto it = p->consoleCommands.cbegin(); it != p->consoleCommands.cend();
         ++it)
      result.insert(p->commandName(it.key()), it.value());
  }
  return result;
}

// Management commands use plugin.<action>, except for plugin.data.reset.
static bool isPluginCommand(const QString &key) {
  return key.startsWith("plugin.") && key.count('.') == 2 &&
         key != "plugin.data.reset";
}

QMap<QString, QString> Plugins::arguments(const QStringList &words) {
  const auto &cmd = words.first();
  QMap<QString, QString> result;
  if (isPluginCommand(cmd)) {
    auto *plugin = find(cmd.section('.', 1, 1));
    if (plugin)
      return plugin->complete(cmd.section('.', -1), words.mid(1).join(' '));
    return {};
  }
  if (words.size() == 1 &&
      (cmd == "plugin.data" || cmd == "plugin.data.reset")) {
    for (const auto &id : installedIds()) {
      const auto count = storageFor(id).size();
      result[id] =
          count == 1 ? "1 saved key" : QString("%1 saved keys").arg(count);
    }
  } else if (words.size() == 1 &&
             (cmd == "plugin.enable" || cmd == "plugin.preview")) {
    const auto plugins = catalog();
    for (auto [id, info] : plugins.asKeyValueRange()) {
      if (cmd == "plugin.enable" && find(id))
        continue;
      const auto &name = info.title;
      const auto &description = info.description;
      result[id] = name.isEmpty()          ? description
                   : description.isEmpty() ? name
                                           : name + "  ·  " + description;
    }
    if (cmd == "plugin.preview")
      result["stop"] = "Close the preview and stop watching files";
    else if (result.isEmpty())
      result[""] = "All installed plugins are enabled";
  } else if (words.size() == 1 && cmd != "plugin.list") {
    for (const auto &plugin : active) {
      if (cmd == "plugin.set" && plugin->settings.isEmpty())
        continue;
      result[plugin->id] = plugin->title;
    }
    if (result.isEmpty())
      result[""] = cmd == "plugin.set" ? "No enabled plugins have settings"
                                       : "No enabled plugins";
  } else if (cmd == "plugin.set") {
    auto *plugin = find(words.value(1));
    if (!plugin)
      return {};
    const auto &settings = plugin->settings;
    if (words.size() == 2) {
      for (auto it = settings.begin(); it != settings.end(); ++it)
        result[it.key()] = "Currently " + it.value().toVariant().toString();
    } else if (words.size() == 3 && settings.contains(words[2])) {
      auto value = settings.value(words[2]);
      if (value.isBool())
        return {{"true", "On"}, {"false", "Off"}};
      const auto option = plugin->options.value(words[2]);
      for (const auto &choice : option.choices)
        result[choice] = choice == value.toString() ? "Current" : option.label;
      if (!result.isEmpty())
        return result;
      QString hint = value.isDouble() ? "Enter a number" : "Enter text";
      if (option.slider())
        hint = QString("Enter a whole number from %1 to %2")
                   .arg(option.minimum)
                   .arg(option.maximum);
      if (option.color)
        hint = "Enter a color such as #7CEACF";
      result[""] = hint + ". Current value is " + value.toVariant().toString();
    }
  }
  return result;
}

QString Plugins::execute(const QString &line) {
  const auto command = line.section(' ', 0, 0);
  const auto id = line.section(' ', 1, 1);
  const bool dataCommand =
      command == "plugin.data" || command == "plugin.data.reset";
  if ((dataCommand || command == "plugin.reset" ||
       command == "plugin.settings") &&
      (id.isEmpty() || line.count(' ') != 1))
    return "Usage: " + command + " <id>";
  if (dataCommand) {
    if (!installedIds().contains(id))
      return "Unknown plugin: " + id;
    if (command == "plugin.data.reset") {
      auto error = load(id, {}, true);
      return error.isEmpty() ? "Cleared stored data for " + id : error;
    }
    const auto data = storageFor(id);
    return QString(data.size() == 1 ? "%1 has %2 saved key (%3 bytes)\n%4"
                                    : "%1 has %2 saved keys (%3 bytes)\n%4")
        .arg(id)
        .arg(data.size())
        .arg(QJsonDocument(data).toJson(QJsonDocument::Compact).size())
        .arg(file);
  }
  if (command == "plugin.list") {
    QStringList lines;
    for (auto key : installedIds()) {
      auto *p = find(key);
      lines << key + "\t" +
                   (!p                   ? failures.value(key, "Disabled")
                    : p->error.isEmpty() ? "Enabled"
                                         : p->error);
    }
    return lines.join('\n');
  }
  if (command == "plugin.reload" || command == "plugin.enable" ||
      command == "plugin.disable") {
    std::optional<bool> enable;
    if (command != "plugin.reload")
      enable = command == "plugin.enable";
    if ((enable && id.isEmpty()) || line.count(' ') > 1)
      return "Usage: " + command + " <id>";
    if (enable && *enable == (find(id) != nullptr) &&
        installedIds().contains(id))
      return "Already " + QString(*enable ? "enabled" : "disabled");
    auto error = load(id, enable);
    if (!error.isEmpty())
      return error;
    if (enable.value_or(false) && api.player.isEmpty() &&
        catalog().value(id).requiresPlayer)
      return "Enabled " + id + ". Choose your account in Settings → Player setup.";
    return (enable ? *enable ? "Enabled " : "Disabled " : "Reloaded ") +
           (id.isEmpty() ? QString("plugins") : id);
  }
  if (isPluginCommand(command)) {
    auto *p = find(command.section('.', 1, 1));
    if (!p)
      return "Unknown command";
    auto reply = p->runCommand(command.section('.', -1), line.section(' ', 1));
    if (dirty && command.endsWith(".reset") && !save())
      return "Reset in memory only. Could not save plugin data.";
    return reply;
  }
  auto *p = find(id);
  if (!p)
    return "Unknown or disabled plugin. Try plugin.list";
  if (command == "plugin.settings") {
    QStringList lines;
    for (auto it = p->settings.begin(); it != p->settings.end(); ++it)
      lines << it.key() + " = " + it.value().toVariant().toString();
    return lines.isEmpty() ? "No settings" : lines.join('\n');
  }
  if (command == "plugin.reset")
    return resetOptions(id);
  if (command == "plugin.set")
    return setOption(id, line.section(' ', 2, 2), line.section(' ', 3));
  return "Unknown plugin command";
}

void Plugins::setDefaultOpacity(int percent) {
  widgetOpacity = percent;
  for (const auto &plugin : active)
    plugin->setHudOpacity(opacity(plugin->id));
}

int Plugins::defaultOpacity(const QString &id) const {
  // The scoreboard covers Rocket League's own score and clock.
  return id == "scoreboard" ? 100 : widgetOpacity;
}

int Plugins::opacity(const QString &id) const {
  const int value = saved.value(id).toObject().value("opacity").toInt(-1);
  return value >= 10 && value <= 100 ? value : defaultOpacity(id);
}

bool Plugins::hasOpacityOverride(const QString &id) const {
  return saved.value(id).toObject().contains("opacity");
}

QString Plugins::saveOpacity(const QString &id, int percent) {
  auto *plugin = find(id);
  if (!plugin && !installedIds().contains(id))
    return "Unknown plugin: " + id;
  if (percent < 10 || percent > 100)
    return "Choose an opacity between 10% and 100%.";
  auto config = saved.value(id).toObject();
  if (percent == defaultOpacity(id))
    config.remove("opacity");
  else
    config["opacity"] = percent;
  if (!commit(id, config))
    return "Could not save widget opacity.";
  if (plugin)
    plugin->setHudOpacity(percent);
  return {};
}

QString Plugins::saveVisibility(const QString &id,
                                const QJsonObject &overrides, bool resetOpacity) {
  auto *p = find(id);
  if (!p && !installedIds().contains(id))
    return "Unknown plugin: " + id;
  for (auto it = overrides.begin(); it != overrides.end(); ++it)
    if (!WidgetVisibility::keys.contains(it.key()) || !it.value().isBool())
      return "Invalid visibility setting: " + it.key();
  auto config = saved.value(id).toObject();
  if (resetOpacity)
    config.remove("opacity");
  if (overrides.isEmpty())
    config.remove("visibility");
  else
    config["visibility"] = overrides;
  if (!commit(id, config))
    return "Could not save widget visibility.";
  if (p && resetOpacity)
    p->setHudOpacity(defaultOpacity(id));
  if (p && p->applyVisibility(overrides) && visibilityChanged)
    visibilityChanged();
  return {};
}

QString Plugins::resetOptions(const QString &id) {
  auto *p = find(id);
  return p ? saveSettings(*p, p->defaults, true) : "Plugin disabled";
}

QString Plugins::setOption(const QString &id, const QString &key,
                           const QString &text) {
  auto *p = find(id);
  if (!p)
    return "Plugin disabled";
  auto settings = p->settings;
  if (!settings.contains(key) || text.isEmpty())
    return "Use plugin.set " + id + " <setting> <value>";
  if (settings.value(key).isBool()) {
    if (text != "true" && text != "false")
      return "Expected true or false";
    settings[key] = text == "true";
  } else if (settings.value(key).isDouble()) {
    bool ok = false;
    double value = text.toDouble(&ok);
    if (!ok || !std::isfinite(value))
      return "Expected a number";
    settings[key] = value;
  } else
    settings[key] = text;
  const auto error = p->options.value(key).validate(settings.value(key));
  return error.isEmpty() ? saveSettings(*p, settings) : error;
}

QString Plugins::saveSettings(Plugin &plugin, const QJsonObject &settings,
                              bool resetVisibility) {
  const auto &id = plugin.id;
  auto config = saved.value(id).toObject();
  QJsonObject overrides;
  for (auto it = settings.begin(); it != settings.end(); ++it)
    if (plugin.defaults.value(it.key()) != it.value())
      overrides.insert(it.key(), it.value());
  config["settings"] = overrides;
  if (resetVisibility) {
    config.remove("visibility");
    config.remove("opacity");
  }
  if (!commit(id, config))
    return "Could not save plugin settings";
  const bool redesign = plugin.hasDesigns() && plugin.settings.value("style") !=
                                                   settings.value("style");
  plugin.settings = settings;
  const bool wasVisible = plugin.visibleInMatch();
  if (resetVisibility) {
    plugin.applyVisibility({});
    plugin.setHudOpacity(defaultOpacity(id));
  }
  plugin.deliver("SettingsChanged", settings, false);
  if (redesign && changed)
    changed();
  if (visibilityChanged && wasVisible != plugin.visibleInMatch())
    visibilityChanged();
  return plugin.error.isEmpty()
             ? "Settings saved for " +
                   (plugin.title.isEmpty() ? id : plugin.title)
             : plugin.error;
}

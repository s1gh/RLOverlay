#include "plugins.h"
#include "events.h"
#include "jsonfile.h"
#include <cmath>

Plugins::Plugins(QDir root, QString file, Api &api, Motion &motion,
                 QStringList allowed)
    : root(root), file(file), api(api), motion(motion), allowed(allowed) {
  QFile input(file);
  if (input.exists()) {
    QJsonDocument parsed;
    if (input.open(QIODevice::ReadOnly))
      parsed = QJsonDocument::fromJson(input.readAll());
    document = parsed.object();
    valid =
        parsed.isObject() && (!document.contains(root.absolutePath()) ||
                              document.value(root.absolutePath()).isObject());
    saved = document.value(root.absolutePath()).toObject();
    if (root.absolutePath() == QDir("plugins").absolutePath())
      renameBundledWidgets(saved);
  }
  timer.setSingleShot(true);
  timer.setInterval(750);
  QObject::connect(&timer, &QTimer::timeout, [this] {
    if (!save() && warning)
      warning("Could not save plugin data in " + this->file);
  });
}

Plugins::~Plugins() {
  if (dirty && !save())
    qWarning() << "Cannot save plugin data" << file;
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

bool Plugins::save() {
  if (!valid)
    return false;
  for (const auto &p : active) {
    auto config = saved.value(p->id).toObject();
    if (config.value("storage").toObject() != p->storage) {
      config["storage"] = p->storage;
      saved[p->id] = config;
    }
  }
  document[root.absolutePath()] = saved;
  if (!saveJson(file, document))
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

QString Plugins::preview(const QString &id) {
  std::unique_ptr<Plugin> widget;
  if (id != "stop") {
    root.refresh();
    if (!root.entryList(QDir::Dirs | QDir::NoDotAndDotDot).contains(id))
      return "Unknown plugin: " + id;
    auto config = saved.value(id).toObject();
    config["enabled"] = true;
    config.remove("storage");
    widget =
        std::make_unique<Plugin>(root.filePath(id), api, false, motion, config);
    const auto snapshot = Events::match(api);
    if (!api.state.isEmpty())
      widget->deliver("StateUpdated", snapshot, false);
    widget->deliver("Preview", snapshot, true);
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

bool Plugins::resetAll() {
  if (!saveJson(file, {}))
    return false;
  timer.stop();
  dirty = false;
  document = {};
  saved = {};
  active.clear();
  return true;
}

QString Plugins::load(QString id, std::optional<bool> enable,
                      bool clearStorage) {
  if (clearStorage && (id.isEmpty() || enable.has_value()))
    return "Select one plugin to clear";
  if (!valid)
    return "Invalid plugin data file: " + file;
  root.refresh();
  const auto ids =
      root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
  if (ids.isEmpty())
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
    auto p = std::make_unique<Plugin>(root.filePath(key), api,
                                      allowed.contains(key), motion, config);
    if (!p->enabled) {
      if (!id.isEmpty())
        return "Plugin disabled. Use plugin.enable " + id;
      continue;
    }
    if (!api.state.isEmpty())
      p->deliver("StateUpdated", Events::match(api), false);
    if (!p->error.isEmpty())
      return key + " — " + p->error;
    next.push_back(std::move(p));
  }
  if (clearStorage) {
    // Build the replacement first. Leave the running Lua state intact on
    // failure.
    auto nextSaved = saved;
    auto config = nextSaved.value(id).toObject();
    config.remove("storage");
    nextSaved[id] = config;
    auto updated = document;
    updated[root.absolutePath()] = nextSaved;
    if (!saveJson(file, updated))
      return "Could not clear plugin data";
    saved = nextSaved;
    document = updated;
    if (!find(id))
      return {};
  }
  if (enable) {
    auto config = saved.value(id).toObject();
    config["enabled"] = *enable;
    if (!commit(id, config))
      return "Could not save plugin preferences";
  }
  if (id.isEmpty())
    active.clear();
  else
    std::erase_if(active, [&](const auto &p) { return p->id == id; });
  for (auto &p : next) {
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
      result.insert(p->id + "." + it.key(), it.value());
  }
  return result;
}

QMap<QString, QString> Plugins::arguments(const QStringList &words) {
  const auto &cmd = words.first();
  QMap<QString, QString> result;
  if (!cmd.startsWith("plugin.")) {
    auto *plugin = find(cmd.section('.', 0, -2));
    if (plugin)
      return plugin->complete(cmd.section('.', -1), words.mid(1).join(' '));
    return {};
  }
  if (words.size() == 1 &&
      (cmd == "plugin.data" || cmd == "plugin.data.reset")) {
    root.refresh();
    for (const auto &id : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
      if (!root.exists(id + "/plugin.json"))
        continue;
      auto *p = find(id);
      auto data =
          p ? p->storage : saved.value(id).toObject()["storage"].toObject();
      result[id] = QString("%1 saved keys").arg(data.size());
    }
  } else if (words.size() == 1 &&
             (cmd == "plugin.enable" || cmd == "plugin.preview")) {
    root.refresh();
    for (const auto &id : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
      if (cmd == "plugin.enable" && find(id))
        continue;
      QFile manifest(root.filePath(id + "/plugin.json"));
      if (!manifest.open(QIODevice::ReadOnly))
        continue;
      const auto spec = QJsonDocument::fromJson(manifest.readAll()).object();
      const auto name = spec["name"].toString().simplified();
      const auto description = spec["description"].toString().simplified();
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
      result[""] = QString(value.isDouble() ? "Enter a number" : "Enter text") +
                   ". Current value is " + value.toVariant().toString();
    }
  }
  return result;
}

QString Plugins::execute(const QString &line) {
  const auto command = line.section(' ', 0, 0);
  const auto id = line.section(' ', 1, 1);
  if (command == "plugin.data" || command == "plugin.data.reset") {
    if (id.isEmpty() || line.count(' ') != 1)
      return "Usage: " + command + " <id>";
    if (!root.entryList(QDir::Dirs | QDir::NoDotAndDotDot).contains(id))
      return "Unknown plugin: " + id;
    if (command == "plugin.data.reset") {
      auto error = load(id, {}, true);
      return error.isEmpty() ? "Cleared stored data for " + id : error;
    }
    auto *plugin = find(id);
    auto data = plugin ? plugin->storage
                       : saved.value(id).toObject()["storage"].toObject();
    return QString(data.size() == 1 ? "%1 has %2 saved key (%3 bytes)\n%4"
                                    : "%1 has %2 saved keys (%3 bytes)\n%4")
        .arg(id)
        .arg(data.size())
        .arg(QJsonDocument(data).toJson(QJsonDocument::Compact).size())
        .arg(file);
  }
  if (command == "plugin.list") {
    root.refresh();
    QStringList lines;
    for (auto key :
         root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
      auto *p = find(key);
      lines << key + "\t" +
                   (!p                   ? "Disabled"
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
    if (enable && root.exists(id) && *enable == (find(id) != nullptr))
      return "Already " + QString(*enable ? "enabled" : "disabled");
    auto error = load(id, enable);
    if (!error.isEmpty())
      return error;
    return (enable ? *enable ? "Enabled " : "Disabled " : "Reloaded ") +
           (id.isEmpty() ? QString("plugins") : id);
  }
  if (!command.startsWith("plugin.")) {
    auto *p = find(command.section('.', 0, -2));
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
  auto config = saved.value(id).toObject();
  auto settings = p->settings;
  if (command == "plugin.reset")
    settings = p->defaults;
  else if (command == "plugin.set") {
    auto key = line.section(' ', 2, 2), text = line.section(' ', 3);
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
  } else
    return "Unknown plugin command";
  QJsonObject overrides;
  for (auto it = settings.begin(); it != settings.end(); ++it)
    if (p->defaults.value(it.key()) != it.value())
      overrides.insert(it.key(), it.value());
  config["settings"] = overrides;
  if (!commit(id, config))
    return "Could not save plugin settings";
  p->settings = settings;
  p->deliver("SettingsChanged", settings, false);
  return p->error.isEmpty() ? "Settings saved for " + id : p->error;
}

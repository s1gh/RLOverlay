#include "bindings.h"
#include "jsonfile.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <algorithm>

QProperty<ShortcutStatus> shortcutStatus;

ShortcutStatus ShortcutStatus::registration(QString detail, int count,
                                            const QStringList &failed) {
  if (!failed.isEmpty())
    return {detail,
            QString("Couldn’t activate %1. Try a different shortcut.")
                .arg(failed.join(", ")),
            Warning};
  if (!count)
    return {detail, "No shortcuts assigned"};
  return {detail,
          count == 1 ? QString("1 shortcut is active")
                     : QString("All %1 shortcuts are active").arg(count),
          Active};
}

Bindings defaultBindings() {
  return {{{"console", "Toggle console", "F2"},
           {"overlay", "Toggle HUD", "F3"},
           {"edit", "Customize HUD", "F4"},
           {"chat1", "Chat message 1", {}},
           {"chat2", "Chat message 2", {}},
           {"chat3", "Chat message 3", {}}}};
}

QStringList Binding::parts() const {
  QStringList result;
  if (modifiers & Ctrl)
    result << "Ctrl";
  if (modifiers & Alt)
    result << "Alt";
  if (modifiers & Shift)
    result << "Shift";
  if (modifiers & Super)
    result << "Super";
  result << key;
  return result;
}
QString Binding::text() const {
  if (key.isEmpty())
    return "off";
  auto tokens = parts();
  if (key == "Bar")
    tokens.last() = "Pipe";
  return tokens.join('+');
}
// Keep the on-disk names stable while showing the symbols on keycaps.
QString Binding::display() const {
  if (key != "Bar" && key != "Grave")
    return text();
  auto tokens = parts();
  tokens.last() = key == "Bar" ? "|" : "`";
  return tokens.join('+');
}

QString Binding::trigger() const {
  auto tokens = parts();
  tokens.removeLast();
  for (auto &token : tokens)
    token = token == "Super" ? "LOGO" : token.toUpper();
  tokens << (key.size() == 1 || key == "Grave" || key == "Bar" ? key.toLower()
                                                               : key);
  return tokens.join('+');
}

bool Binding::parse(QString value) {
  value = value.trimmed().toUpper();
  if (value == "OFF") {
    key.clear();
    modifiers = 0;
    return true;
  }
  auto tokens = value.split('+');
  auto last = tokens.takeLast().trimmed();
  if (last == "`")
    last = "GRAVE";
  if (last == "|" || last == "PIPE")
    last = "BAR";
  static const QRegularExpression allowed(
      "^(?:[A-Z0-9]|F[1-9]|F1[0-9]|F2[0-4]|GRAVE|BAR)\\z");
  if (!allowed.match(last).hasMatch())
    return false;
  int mask = 0;
  for (auto token : tokens) {
    token = token.trimmed();
    int bit = 0;
    if (token == "CTRL")
      bit = Ctrl;
    else if (token == "SHIFT")
      bit = Shift;
    else if (token == "ALT")
      bit = Alt;
    else if (token == "SUPER")
      bit = Super;
    if (!bit || (mask & bit))
      return false;
    mask |= bit;
  }
  // Bare typing keys would intercept gameplay and console input.
  if (last.size() == 1 && !(mask & (Ctrl | Alt | Super)))
    return false;
  modifiers = mask;
  key = last == "GRAVE" ? "Grave" : last == "BAR" ? "Bar" : last;
  return true;
}

static QString validate(const Bindings &keys, const QString &changed = {}) {
  QMap<QString, QString> used;
  for (const auto &binding : keys) {
    if (binding.key.isEmpty())
      continue;
    if (binding.name.startsWith("chat") && !binding.validForChat())
      return "Use an unmodified function key (F1–F24) for chat.";
    const auto shortcut = binding.display();
    if (used.contains(shortcut)) {
      const auto owner =
          binding.name == changed ? used.value(shortcut) : binding.description;
      return shortcut + " is already assigned to “" + owner + "”.";
    }
    used.insert(shortcut, binding.description);
  }
  return {};
}

ShortcutSettings::ShortcutSettings(QString file) : path(std::move(file)) {
  QFile input(path);
  if (!input.exists())
    return;
  if (input.open(QIODevice::ReadOnly)) {
    auto doc = QJsonDocument::fromJson(input.readAll());
    bool valid = doc.isObject();
    for (auto &binding : keys) {
      auto value = doc.object().value(binding.name);
      if (!value.isUndefined() && !binding.parse(value.toString()))
        valid = false;
    }
    if (valid && validate(keys).isEmpty())
      return;
  }
  qWarning() << "Invalid or unreadable shortcuts, using defaults" << path;
  keys = defaultBindings();
}

QString ShortcutSettings::list() const {
  QStringList lines;
  for (const auto &binding : keys)
    lines << binding.name + "\t" + binding.display();
  return lines.join('\n');
}

QMap<QString, QString>
ShortcutSettings::arguments(const QStringList &words) const {
  QMap<QString, QString> values;
  if (words.size() == 1) {
    values["reset"] = "Restore default shortcuts";
    for (const auto &binding : keys)
      values[binding.name] = binding.description + " (" + binding.display() + ")";
  } else if (words.size() == 2) {
    for (const auto &binding : keys) {
      if (words[1] != binding.name)
        continue;
      values["off"] = "Disable shortcut";
      if (binding.name.startsWith("chat")) {
        values[""] = "F1–F24";
        return values;
      }
      values["|"] = "Vertical bar";
      values["`"] = "Backtick";
      values[""] = "F1–F24 or a combination such as Alt+K";
      if (!binding.key.isEmpty())
        values[binding.display()] = "Current shortcut";
    }
  }
  return values;
}

QString ShortcutSettings::change(const QString &args) {
  auto next = defaultBindings();
  if (args != "reset") {
    next = keys;
    auto name = args.section(' ', 0, 0);
    auto it = std::find_if(next.begin(), next.end(),
                           [&](const Binding &b) { return b.name == name; });
    if (it == next.end())
      return "Use bind console, bind overlay, bind edit, bind chat1–chat3 or "
             "bind reset.";
    if (!it->parse(args.section(' ', 1)))
      return "Use Alt+K, Alt+1, F2, `, | or off.";
  }
  auto error = validate(next, args.section(' ', 0, 0));
  if (!error.isEmpty())
    return error;
  QJsonObject data;
  for (const auto &binding : next)
    data.insert(binding.name, binding.text());
  if (!saveJson(path, data))
    return "Could not save shortcuts. Previous bindings retained.";
  keys = next;
  return {};
}

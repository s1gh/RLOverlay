#include "console.h"
#include <algorithm>

const QList<Console::CommandSpec> Console::builtins = {
    {"help", "[command]", "Show commands or details for one command"},
    {"status", "", "Show connection, shortcuts and widget diagnostics"},
    {"game.info", "", "Inspect the latest game snapshot and start events"},
    {"settings", "", "Open overlay settings"},
    {"profile", "[competitive|balanced|quality]",
     "Show or change widget animations"},
    {"console.motion", "true|false",
     "Animate the console independently of widgets"},
    {"clear", "", "Clear the console log"},
    {"bind", "[action key | reset]",
     "List or change shortcuts. Try bind console F2 or "
     "bind edit off."},
    {"overlay.edit", "", "Move and resize widgets"},
    {"overlay.toggle", "", "Show or hide the HUD"},
    {"boost.info", "[start|stop]",
     "Check boost data and pickup packets during play"},
    {"events.watch", "Name", "Inspect one event while the console is open"},
    {"events.stop", "", "Stop inspecting event data"},
    {"events.list", "[filter]",
     "Browse events by topic. Try events.list boost or events.list all"},
    {"plugin.list", "", "List installed plugins and their status"},
    {"plugin.reload", "[id]", "Reload one or all enabled plugins"},
    {"plugin.enable", "id", "Enable a plugin"},
    {"plugin.disable", "id", "Disable a plugin"},
    {"plugin.settings", "id", "List a plugin's current settings"},
    {"plugin.set", "id key value", "Change a plugin setting"},
    {"plugin.data", "id", "Show saved key count, size and storage file"},
    {"plugin.data.reset", "id", "Clear one plugin's data for all accounts"},
    {"plugin.reset", "id", "Restore default settings for one plugin"},
    {"player.list", "", "List detected player accounts"},
    {"player.select", "N", "Select a row from player.list"},
    {"player.status", "", "Show the selected player"},
    {"player.opponents", "", "Show previous meetings with opponents"},
    {"player.history.reset", "",
     "Clear the selected player's encounter history"},
    {"factory.reset", "",
     "Reset RLOverlay and exit. Test modes reset test data only"},
    {"player.clear", "", "Clear the selected player"},
    {"console.width", "30–100", "Set centered width in percent"},
    {"console.height", "20–95", "Set height in percent"},
    {"console.opacity", "0.4–1", "Set background opacity"},
    {"console.font_size", "11–28", "Set text size in pixels"},
    {"console.fullwidth", "true|false", "Toggle edge-to-edge width"},
    {"quit", "", "Exit RLOverlay"}};

const QMap<QString, QString> &Console::choices(const QString &prefix) {
  if (argumentPrefix != prefix) {
    argumentPrefix = prefix;
    argumentChoices = loadChoices(prefix.split(' '));
  }
  return argumentChoices;
}

QMap<QString, QString> Console::loadChoices(const QStringList &words) const {
  QMap<QString, QString> result;
  const auto &key = words.first();
  const auto spec =
      std::find_if(commands.cbegin(), commands.cend(),
                   [&](const auto &cmd) { return cmd.name == key; });
  if (spec == commands.cend() || spec->args.isEmpty())
    return {};
  if (words.size() == 1 && key == "help") {
    for (const auto &cmd : commands)
      result[cmd.name] = cmd.description;
  } else if (words.size() == 1 && key.startsWith("console.")) {
    if (spec->args == "true|false")
      return {{"true", "On"}, {"false", "Off"}};
    result[""] = spec->description + "   " + spec->args;
  } else if (arguments) {
    result = arguments(words);
  }
  return result;
}

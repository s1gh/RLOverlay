#include "chat.h"
#include "chatkeyboard.h"
#include "jsonfile.h"
#include <QJsonArray>
#include <QRegularExpression>

QString ChatConfig::validate() const {
  static const QRegularExpression key("^[a-z]\\z");
  static const QRegularExpression phrase("^[a-z0-9 .,]{1,64}\\z");
  if (keyMs != 20 && keyMs != 10 && keyMs != 5)
    return "Choose Normal, Fast or Turbo.";
  if (!key.match(allKey).hasMatch() || !key.match(teamKey).hasMatch() ||
      allKey == teamKey)
    return "All and Team chat need different single-letter bindings.";
  if (channels.size() != messages.size() ||
      channels.count("all") + channels.count("team") != channels.size())
    return "Choose All or Team for each message.";
  if (messages.size() != 3)
    return "Expected three messages.";
  if (autoChannel != "off" && autoChannel != "all" && autoChannel != "team")
    return "Choose Off, All or Team for Auto GG.";
  for (const auto &text : messages + QStringList{autoMessage})
    if (text.trimmed().isEmpty() || !phrase.match(text).hasMatch())
      return "Use 1–64 lowercase letters, digits, spaces, commas or periods.";
  return {};
}

ChatConfig ChatConfig::load(const QString &path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return {};
  const auto data = QJsonDocument::fromJson(file.readAll()).object();
  ChatConfig config;
  config.enabled = data["enabled"].toBool();
  config.autoChannel = data["autoChannel"].toString("off");
  config.autoMessage = data["autoMessage"].toString("gg");
  config.messages = data["messages"].toVariant().toStringList();
  config.keyMs = data["keyMs"].toInt(data["fast"].toBool() ? 10 : 20);
  if (data.contains("channels")) {
    config.channels = data["channels"].toVariant().toStringList();
    config.allKey = data["allKey"].toString("t");
    config.teamKey = data["teamKey"].toString("y");
  } else {
    // Preserve the destination of every existing shortcut on upgrade.
    const auto oldKey = data["openKey"].toString();
    if (oldKey != config.teamKey)
      config.allKey = oldKey;
    config.channels.fill(oldKey == config.teamKey ? "team" : "all");
  }
  return config.validate().isEmpty() ? config : ChatConfig{};
}

bool ChatConfig::save(const QString &path) const {
  return validate().isEmpty() &&
         saveJson(path, {{"enabled", enabled},
                         {"autoChannel", autoChannel},
                         {"autoMessage", autoMessage},
                         {"channels", QJsonArray::fromStringList(channels)},
                         {"allKey", allKey},
                         {"teamKey", teamKey},
                         {"keyMs", keyMs},
                         {"messages", QJsonArray::fromStringList(messages)}});
}

ChatMacros::ChatMacros(const QString &file) : config(ChatConfig::load(file)) {
  timer.setSingleShot(true);
  timer.setTimerType(Qt::PreciseTimer);
  QObject::connect(&timer, &QTimer::timeout, [this] { advance(); });
}

ChatMacros::~ChatMacros() { cancel(); }

void ChatMacros::cancel() {
  timer.stop();
  if (keyboard)
    keyboard->cancel(index);
  keyboard.reset();
}

void ChatMacros::trigger(int slotIndex) {
  if (slotIndex < 0 || slotIndex >= config.messages.size())
    return;
  start(config.channels.value(slotIndex), config.messages.at(slotIndex));
}

void ChatMacros::matchEnded() {
  if (config.autoChannel != "off")
    start(config.autoChannel, config.autoMessage);
}

void ChatMacros::start(const QString &channel, const QString &message) {
  if (!config.enabled || keyboard || !allowed || !allowed() ||
      !config.validate().isEmpty())
    return;
  // Resolve every key before opening chat. Only this code adds Enter.
  const auto &openKey = channel == "team" ? config.teamKey : config.allKey;
  const QString sequence = openKey + message + '\r';
  index = 0;
  auto next = std::make_unique<ChatKeyboard>(sequence, config.keyMs, true);
  if (!next->prepare() || !next->start()) {
    warning("Chat Macros could not prepare the keyboard. Check the keyboard "
            "layout and desktop support.");
    return;
  }
  keyboard = std::move(next);
  // Leave time for the shortcut to be released.
  timer.start(100);
}

void ChatMacros::advance() {
  if (!allowed()) {
    cancel();
    return;
  }
  if (!keyboard->advance(index)) {
    cancel();
    warning("Chat Macros stopped because keyboard input failed.");
    return;
  }
  if (index == keyboard->message.size()) {
    cancel();
    return;
  }
  // The game handles the chat key and Enter separately from text input.
  // Hold each across several frames and let the field settle before typing.
  const bool submit = index == keyboard->message.size() - 1;
  if (keyboard->down)
    timer.start(index == 0 || submit ? 80 : keyboard->holdMs);
  else if (index == 1)
    timer.start(100);
  else
    timer.start(submit ? 100 : keyboard->holdMs);
}

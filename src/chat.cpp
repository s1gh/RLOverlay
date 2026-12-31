#include "chat.h"
#include "chatkeyboard.h"
#include "jsonfile.h"
#include <QJsonArray>
#include <QRegularExpression>

QString ChatConfig::validate() const {
  static const QRegularExpression key("^[a-z]\\z");
  static const QRegularExpression phrase("^[a-z0-9 .,]{1,64}\\z");
  if (!key.match(openKey).hasMatch())
    return "Use one letter for the in-game chat key.";
  if (messages.size() != 3)
    return "Expected three messages.";
  for (const auto &text : messages)
    if (text.trimmed().isEmpty() || !phrase.match(text).hasMatch())
      return "Use 1–64 lowercase letters, digits, spaces, commas or periods.";
  return {};
}

ChatConfig ChatConfig::load(const QString &path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return {};
  const auto data = QJsonDocument::fromJson(file.readAll()).object();
  ChatConfig config{data["enabled"].toBool(), data["openKey"].toString(),
                    data["messages"].toVariant().toStringList()};
  return config.validate().isEmpty() ? config : ChatConfig{};
}

bool ChatConfig::save(const QString &path) const {
  return validate().isEmpty() &&
         saveJson(path, {{"enabled", enabled},
                         {"openKey", openKey},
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
    keyboard->cancel(index, elapsed);
  keyboard.reset();
}

void ChatMacros::trigger(int slotIndex) {
  if (!config.enabled || keyboard || !allowed || !allowed() || slotIndex < 0 ||
      slotIndex >= config.messages.size() || !config.validate().isEmpty())
    return;
  // Resolve every key before opening chat. Only this code adds Enter.
  const QString sequence =
      config.openKey + config.messages.at(slotIndex) + '\r';
  index = 0;
  auto next = std::make_unique<ChatKeyboard>(sequence, 20, true);
  if (!next->prepare() || !next->start()) {
    warning("Chat Macros could not prepare the keyboard. Check the keyboard "
            "layout and desktop support.");
    return;
  }
  keyboard = std::move(next);
  elapsed.start();
  timer.start(20);
}

void ChatMacros::advance() {
  if (!allowed()) {
    cancel();
    return;
  }
  if (!keyboard->advance(index, elapsed.elapsed())) {
    cancel();
    warning("Chat Macros stopped because keyboard input failed.");
    return;
  }
  if (index == keyboard->message.size()) {
    cancel();
    return;
  }
  // Give the game time to open its chat field after releasing the chat key.
  const int gap = index == 1 ? 250 : ChatKeyboard::gapMs;
  timer.start(keyboard->down ? keyboard->holdMs : gap);
}

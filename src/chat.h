#pragma once
#include <QTimer>
#include <functional>
#include <memory>

struct ChatKeyboard;

struct ChatConfig {
  bool enabled = false;
  QString autoChannel = "off", autoMessage = "gg";
  QString allKey = "t", teamKey = "y";
  QStringList channels{"all", "all", "team"};
  int keyMs = 10; // Equal press and gap durations for message text.
  QStringList messages{"gg", "good luck have fun", "nice shot"};

  bool operator==(const ChatConfig &) const = default;
  QString validate() const;
  static ChatConfig load(const QString &path);
  bool save(const QString &path) const;
};

// Native only. Lua callbacks cannot generate keyboard input.
class ChatMacros {
public:
  explicit ChatMacros(const QString &file);
  ~ChatMacros();
  ChatConfig config;
  std::function<bool()> allowed;
  std::function<void(QString)> warning;
  void trigger(int slotIndex);
  void matchEnded();
  void cancel();

private:
  std::unique_ptr<ChatKeyboard> keyboard;
  QTimer timer;
  int index = 0;
  void start(const QString &channel, const QString &message);
  void advance();
};

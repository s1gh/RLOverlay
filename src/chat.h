#pragma once
#include <QTimer>
#include <functional>
#include <memory>

struct ChatKeyboard;

struct ChatConfig {
  bool enabled = false;
  QString autoChannel = "off";
  QString allKey = "t", teamKey = "y";
  QStringList channels{"all", "all", "team"};
  QStringList messages{"gg", "good luck have fun", "nice shot"};

  bool operator==(const ChatConfig &) const = default;
  QString validate() const;
  static ChatConfig load(const QString &path);
  bool save(const QString &path) const;
};

// Native only. Lua callbacks cannot generate keyboard input.
class Chat {
public:
  explicit Chat(const QString &file);
  ~Chat();
  ChatConfig config;
  bool apply(const ChatConfig &next);
  std::function<bool()> allowed;
  std::function<void(QString)> warning;
  void trigger(int slotIndex);
  void matchEnded();
  void cancel();

private:
  const QString path;
  std::unique_ptr<ChatKeyboard> keyboard;
  QTimer timer;
  int index = 0;
  void start(const QString &channel, const QString &message);
  void advance();
};

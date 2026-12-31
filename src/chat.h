#pragma once
#include <QElapsedTimer>
#include <QTimer>
#include <functional>
#include <memory>

struct ChatKeyboard;

struct ChatConfig {
  bool enabled = false;
  QString openKey = "t";
  QStringList messages{"gg", "good luck have fun", "nice shot"};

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
  void cancel();

private:
  std::unique_ptr<ChatKeyboard> keyboard;
  QTimer timer;
  QElapsedTimer elapsed;
  int index = 0;
  void advance();
};

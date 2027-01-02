#pragma once
#include <QPushButton>
#include <functional>

class QLabel;

class ShortcutRecorder final : public QPushButton {
public:
  ShortcutRecorder(QLabel *notice, bool chat,
                   std::function<void(QString)> save);
  void finish(const QString &value = {});

private:
  std::function<void(QString)> save;
  QLabel *message;
  const bool chatOnly;
  QString previous;
  void keyPressEvent(QKeyEvent *event) override;
  void focusOutEvent(QFocusEvent *event) override;
};

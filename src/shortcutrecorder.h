#pragma once
#include <QPushButton>

class QLabel;
class QLineEdit;

// Recording edits the draft only. Apply uses the same validation as bind.
class ShortcutRecorder final : public QPushButton {
public:
  ShortcutRecorder(QLineEdit *target, QLabel *notice, bool chat);
  void finish(const QString &value = {});

private:
  QLineEdit *input;
  QLabel *message;
  const bool chatOnly;
  QString previous;
  void keyPressEvent(QKeyEvent *event) override;
  void focusOutEvent(QFocusEvent *event) override;
};

#pragma once
#include <QPushButton>

class QLabel;
class QLineEdit;

// Recording edits the draft only. Apply uses the same validation as bind.
class ShortcutRecorder final : public QPushButton {
public:
  ShortcutRecorder(QLineEdit *target, QLabel *notice);
  void finish(const QString &value = {});

private:
  QLineEdit *input;
  QLabel *message;
  QString previous;
  void keyPressEvent(QKeyEvent *event) override;
  void focusOutEvent(QFocusEvent *event) override;
};

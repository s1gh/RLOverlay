#include "shortcutrecorder.h"
#include "bindings.h"
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>

ShortcutRecorder::ShortcutRecorder(QLineEdit *target, QLabel *notice, bool chat)
    : QPushButton("Record"), input(target), message(notice), chatOnly(chat) {
  setCheckable(true);
  setCursor(Qt::PointingHandCursor);
  setMinimumWidth(112);
  connect(this, &QPushButton::clicked, this, [this](bool recording) {
    if (!recording)
      return finish();
    previous = message->text();
    setFocus();
    setText("Listening…");
    message->setText(chatOnly ? "Press F1–F24 alone. Escape cancels and Delete "
                                "disables the shortcut."
                              : "Press a shortcut. Escape cancels and Delete "
                                "disables the shortcut.");
  });
}

void ShortcutRecorder::finish(const QString &value) {
  // Registered shortcuts can arrive directly from the desktop as well.
  Binding draft;
  if (chatOnly && !value.isEmpty() &&
      (!draft.parse(value) || !draft.validForChat())) {
    message->setText("Chat requires F1–F24 without Ctrl, Alt, Shift or Super.");
    return;
  }
  setChecked(false);
  setText("Record");
  if (value.isEmpty()) {
    message->setText(previous);
    return;
  }
  input->setText(value);
  message->setText("Press Enter or click Apply to save.");
  input->setFocus();
}

void ShortcutRecorder::focusOutEvent(QFocusEvent *event) {
  if (isChecked())
    finish();
  QPushButton::focusOutEvent(event);
}

void ShortcutRecorder::keyPressEvent(QKeyEvent *event) {
  if (!isChecked())
    return QPushButton::keyPressEvent(event);
  const auto key = event->key();
  if (event->isAutoRepeat() || key == Qt::Key_Shift || key == Qt::Key_Control ||
      key == Qt::Key_Alt || key == Qt::Key_Meta || key == Qt::Key_AltGr)
    return;
  if (key == Qt::Key_Escape)
    return finish();
  if (key == Qt::Key_Delete || key == Qt::Key_Backspace)
    return finish("off");
  Binding draft;
  const auto mods = event->modifiers();
  draft.modifiers = (mods & Qt::ControlModifier ? Binding::Ctrl : 0) |
                    (mods & Qt::AltModifier ? Binding::Alt : 0) |
                    (mods & Qt::ShiftModifier ? Binding::Shift : 0) |
                    (mods & Qt::MetaModifier ? Binding::Super : 0);
  if (key == Qt::Key_Bar || event->text() == "|")
    draft.key = "Bar";
  else if (key == Qt::Key_QuoteLeft || key == Qt::Key_Dead_Grave)
    draft.key = "Grave";
  else if (key >= Qt::Key_F1 && key <= Qt::Key_F24)
    draft.key = "F" + QString::number(key - Qt::Key_F1 + 1);
  else if ((key >= Qt::Key_A && key <= Qt::Key_Z) ||
           (key >= Qt::Key_0 && key <= Qt::Key_9))
    draft.key = QChar(key);
  if (draft.key.isEmpty() || mods.testFlag(Qt::KeypadModifier) ||
      !draft.parse(draft.text())) {
    message->setText(
        chatOnly ? "Chat requires F1–F24 without Ctrl, Alt, Shift or Super."
                 : "Use F1–F24, Grave, Pipe (|) or a letter or digit with "
                   "Ctrl, Alt or Super.");
    return;
  }
  finish(draft.text());
}

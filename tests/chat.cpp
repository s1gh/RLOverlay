#include "chat.h"
#include "check.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QLineEdit>
#include <QTemporaryDir>
#include <QtTest/QTest>

// A closed chat ignores text. Only the configured key opens it, and
// submission requires a separate Return press after the message.
class ChatField : public QLineEdit {
public:
  bool open = false;
  int submits = 0;
  QElapsedTimer held;
  qint64 openingMs = 0, enterMs = 0;

  void keyPressEvent(QKeyEvent *event) override {
    if (!open) {
      if (event->key() == Qt::Key_T)
        held.start();
      return;
    }
    if (event->key() == Qt::Key_Return)
      held.start();
    QLineEdit::keyPressEvent(event);
  }

  void keyReleaseEvent(QKeyEvent *event) override {
    if (!open && event->key() == Qt::Key_T && held.isValid()) {
      openingMs = held.elapsed();
      open = true;
    } else if (open && event->key() == Qt::Key_Return && held.isValid()) {
      enterMs = held.elapsed();
      open = false;
    }
    QLineEdit::keyReleaseEvent(event);
  }
};

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QTemporaryDir tmp;
  CHECK(tmp.isValid());
  const auto file = tmp.filePath("chat.json");
  ChatConfig saved;
  CHECK(!saved.enabled);
  saved.enabled = true;
  saved.openKey = "y";
  saved.messages[0] = "good luck have fun";
  CHECK(saved.save(file));
  ChatMacros chat(file);
  CHECK(chat.config.enabled && chat.config.openKey == "y");
  CHECK(chat.config.messages == saved.messages);
  for (const auto &invalid :
       QStringList{"", " ", "hello\n", "gg\r", "a\tb", QString(65, 'a')}) {
    saved.messages[0] = invalid;
    CHECK(!saved.save(file));
  }
  saved = chat.config;
  saved.openKey = "enter";
  CHECK(!saved.save(file));
  CHECK(ChatConfig::load(file).messages == chat.config.messages);
  chat.warning = [](const QString &s) { qFatal("%s", qPrintable(s)); };
  chat.allowed = [] { return false; };
  chat.trigger(0);
  chat.allowed = [] { return true; };
  chat.config.enabled = false;
  chat.trigger(0);
  chat.config.enabled = true;
  chat.trigger(-1);
  chat.trigger(3);

  // Desktop input is opt-in. Run only on a disposable, isolated display.
  if (!app.arguments().contains("--input"))
    return 0;
  chat.config.openKey = "t";
  ChatField field;
  field.show();
  field.activateWindow();
  field.setFocus();
  CHECK(QTest::qWaitForWindowActive(&field));
  chat.allowed = [&] { return field.isActiveWindow() && field.hasFocus(); };
  QObject::connect(&field, &QLineEdit::returnPressed, [&] { ++field.submits; });
  chat.trigger(0);
  chat.trigger(1);
  CHECK(
      QTest::qWaitFor([&] { return field.submits == 1 && !field.open; }, 3000));
  CHECK(field.text() == "good luck have fun");
  CHECK(field.openingMs >= 50 && field.enterMs >= 50);
  QTest::qWait(100);
  field.clear();
  chat.trigger(1);
  CHECK(QTest::qWaitFor([&] { return field.open; }, 1000));
  chat.cancel();
  QTest::qWait(500);
  CHECK(field.text().isEmpty() && field.submits == 1);
}

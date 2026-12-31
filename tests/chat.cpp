#include "chat.h"
#include "check.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QLineEdit>
#include <QTemporaryDir>
#include <QtTest/QTest>

// A closed chat ignores text. Only the configured key opens it, and
// submission requires a separate Return press after the message.
class ChatField : public QLineEdit {
public:
  bool open = false;
  int submits = 0;
  int channel = 0;
  QElapsedTimer held, typing;
  qint64 typingMs = 0;
  qint64 openingMs = 0, enterMs = 0;

  void keyPressEvent(QKeyEvent *event) override {
    if (!open) {
      if (event->key() == Qt::Key_T || event->key() == Qt::Key_Y) {
        channel = event->key();
        held.start();
      }
      return;
    }
    if (event->key() == Qt::Key_Return)
      held.start();
    else {
      if (text().isEmpty())
        typing.start();
      typingMs = typing.elapsed();
    }
    QLineEdit::keyPressEvent(event);
  }

  void keyReleaseEvent(QKeyEvent *event) override {
    if (!open && event->key() == channel && held.isValid()) {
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
  QFile old(file);
  CHECK(old.open(QIODevice::WriteOnly));
  old.write(
      R"({"enabled":true,"openKey":"y","messages":["gg","nice shot","good luck"]})");
  old.close();
  const auto migrated = ChatConfig::load(file);
  CHECK(migrated.enabled && migrated.channels.count("team") == 3 &&
        !migrated.fast);
  saved.fast = true;
  saved.channels = {"all", "team", "all"};
  saved.messages[0] = "good luck have fun";
  CHECK(saved.save(file));
  ChatMacros chat(file);
  CHECK(chat.config.enabled && chat.config.fast &&
        chat.config.channels == saved.channels);
  CHECK(chat.config.messages == saved.messages);
  for (const auto &invalid :
       QStringList{"", " ", "hello\n", "gg\r", "a\tb", QString(65, 'a')}) {
    saved.messages[0] = invalid;
    CHECK(!saved.save(file));
  }
  saved = chat.config;
  saved.channels[0] = "unknown";
  CHECK(!saved.save(file));
  saved = chat.config;
  saved.allKey = "enter";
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
  chat.config.messages[1] = chat.config.messages[0];
  ChatField field;
  field.show();
  field.activateWindow();
  field.setFocus();
  CHECK(QTest::qWaitForWindowActive(&field));
  chat.allowed = [&] { return field.isActiveWindow() && field.hasFocus(); };
  QObject::connect(&field, &QLineEdit::returnPressed, [&] { ++field.submits; });
  for (int i = 0; i < 2; ++i) {
    chat.config.fast = i == 1;
    chat.trigger(i);
    chat.trigger(1 - i);
    CHECK(QTest::qWaitFor([&] { return field.submits == i + 1 && !field.open; },
                          3000));
    CHECK(field.channel == (i == 0 ? Qt::Key_T : Qt::Key_Y));
    CHECK(field.text() == "good luck have fun");
    CHECK(field.openingMs >= 50 && field.enterMs >= 50);
    qInfo() << (i == 0 ? "Normal" : "Fast") << field.typingMs
            << "ms from first to last character";
    field.clear();
  }
  chat.trigger(1);
  CHECK(QTest::qWaitFor([&] { return field.open; }, 1000));
  chat.cancel();
  QTest::qWait(500);
  CHECK(field.text().isEmpty() && field.submits == 2);
}

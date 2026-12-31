#include "chat.h"
#include "check.h"
#include <QApplication>
#include <QLineEdit>
#include <QTemporaryDir>
#include <QtTest/QTest>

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
  QLineEdit field;
  field.show();
  field.activateWindow();
  field.setFocus();
  CHECK(QTest::qWaitForWindowActive(&field));
  chat.allowed = [&] { return field.isActiveWindow() && field.hasFocus(); };
  int submits = 0;
  QObject::connect(&field, &QLineEdit::returnPressed, [&] { ++submits; });
  chat.trigger(0);
  chat.trigger(1);
  CHECK(QTest::qWaitFor([&] { return submits == 1; }, 3000));
  CHECK(field.text() == "ygood luck have fun");
  QTest::qWait(100);
  field.clear();
  chat.trigger(1);
  CHECK(QTest::qWaitFor([&] { return field.text() == "y"; }, 200));
  chat.cancel();
  QTest::qWait(500);
  CHECK(field.text() == "y" && submits == 1);
}

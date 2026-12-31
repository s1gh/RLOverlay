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
  QEventLoop cycle;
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
      cycle.quit();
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
  CHECK(!saved.enabled && saved.autoChannel == "off" &&
        saved.autoMessage == "gg");
  saved.enabled = true;
  QFile old(file);
  CHECK(old.open(QIODevice::WriteOnly));
  old.write(
      R"({"enabled":true,"openKey":"y","messages":["gg","nice shot","good luck"]})");
  old.close();
  const auto migrated = ChatConfig::load(file);
  CHECK(migrated.autoChannel == "off");
  CHECK(migrated.enabled && migrated.channels.count("team") == 3 &&
        migrated.keyMs == 20);
  CHECK(saved.keyMs == 10);
  CHECK(old.open(QIODevice::WriteOnly));
  old.write(
      R"({"fast":true,"openKey":"t","messages":["gg","nice shot","good luck"]})");
  old.close();
  CHECK(ChatConfig::load(file).keyMs == 10);
  saved.keyMs = 0;
  CHECK(!saved.save(file));
  saved.keyMs = 5;
  saved.autoChannel = "invalid";
  CHECK(!saved.save(file));
  saved.autoChannel = "team";
  saved.autoMessage = "gg\r";
  CHECK(!saved.save(file));
  saved.autoMessage = "gg well played";
  saved.channels = {"all", "team", "all"};
  saved.messages[0] = "good luck have fun";
  CHECK(saved.save(file));
  ChatMacros chat(file);
  CHECK(chat.config.enabled && chat.config.keyMs == 5 &&
        chat.config.channels == saved.channels);
  CHECK(chat.config.messages == saved.messages);
  CHECK(chat.config.autoChannel == "team" &&
        chat.config.autoMessage == "gg well played");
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
  chat.matchEnded();
  chat.allowed = [] { return true; };
  chat.config.enabled = false;
  chat.trigger(0);
  chat.matchEnded();
  chat.config.enabled = true;
  chat.trigger(-1);
  chat.trigger(3);

  // Desktop input is opt-in. Run only on a disposable, isolated display.
  if (!app.arguments().contains("--input"))
    return 0;
  chat.config.messages.fill("good luck have fun");
  ChatField field;
  field.show();
  field.activateWindow();
  field.setFocus();
  CHECK(QTest::qWaitForWindowActive(&field));
  chat.allowed = [&] { return field.isActiveWindow() && field.hasFocus(); };
  QElapsedTimer total;
  qint64 submitMs = 0;
  QObject::connect(&field, &QLineEdit::returnPressed, [&] {
    submitMs = total.elapsed();
    ++field.submits;
  });
  const QList<int> timings{20, 10, 5};
  for (int i = 0; i < timings.size(); ++i) {
    chat.config.keyMs = timings[i];
    total.start();
    chat.trigger(i);
    chat.trigger((i + 1) % 3);
    // Run the event loop directly so a polling delay cannot cap the 5 ms test.
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &field.cycle,
                     &QEventLoop::quit);
    timeout.start(3000);
    field.cycle.exec();
    CHECK(timeout.isActive() && field.submits == i + 1 && !field.open);
    CHECK(field.channel == (i == 1 ? Qt::Key_Y : Qt::Key_T));
    CHECK(field.text() == "good luck have fun");
    CHECK(field.openingMs >= 50 && field.enterMs >= 50);
    qInfo() << timings[i] << "ms hold and gap," << field.typingMs
            << "ms from first to last character," << submitMs
            << "ms from trigger to Enter";
    field.clear();
  }
  chat.config.autoChannel = "off";
  chat.matchEnded();
  QTest::qWait(250);
  CHECK(!field.open && field.submits == 3);
  chat.config.autoChannel = "team";
  chat.matchEnded();
  CHECK(
      QTest::qWaitFor([&] { return field.submits == 4 && !field.open; }, 2000));
  CHECK(field.channel == Qt::Key_Y && field.text() == "gg well played");
  field.clear();
  chat.trigger(1);
  CHECK(QTest::qWaitFor([&] { return field.open; }, 1000));
  chat.cancel();
  QTest::qWait(500);
  CHECK(field.text().isEmpty() && field.submits == 4);
}

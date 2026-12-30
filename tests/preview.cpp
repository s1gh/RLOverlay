#include "console.h"
#include "focus.h"
#include "platform.h"
#include "plugin.h"
#include <QApplication>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QtTest/QTest>

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition))                                                          \
      qFatal("Line %d: %s", __LINE__, #condition);                             \
  } while (false)

// Link the real application entry point without touching desktop shortcuts.
void Focus::watch(QObject &, Gate &) {
  qFatal("Developer mode watched the game");
}
ShortcutSwitch registerKeys(QObject &, const Bindings &,
                            std::function<void(int)>) {
  qFatal("Shortcuts should be disabled");
}

static void testPreview() {
  auto *dir = new QTemporaryDir;
  CHECK(dir->isValid());
  for (auto id : {"scoreboard", "shots", "demos", "session", "rivals"}) {
    QDir src(QString("plugins/") + id);
    CHECK(QDir().mkpath(dir->filePath(src.path())));
    for (const auto &name : src.entryList(QDir::Files))
      CHECK(QFile::copy(src.filePath(name), dir->filePath(src.filePath(name))));
  }
  auto cwd = QDir::currentPath();
  CHECK(QDir::setCurrent(dir->path()));
  QObject::connect(qApp, &QCoreApplication::aboutToQuit, [dir, cwd] {
    QDir::setCurrent(cwd);
    delete dir;
  });
  QTimer::singleShot(0, qApp, [] {
    Console *console = nullptr;
    for (auto *w : QApplication::topLevelWidgets())
      if (auto *c = dynamic_cast<Console *>(w))
        console = c;
    CHECK(console && console->isVisible());
    auto *input = console->findChild<QLineEdit *>("command");
    auto *log = console->findChild<QPlainTextEdit *>("log");
    auto enter = [input](QString cmd) {
      input->setText(cmd);
      QTest::keyClick(input, Qt::Key_Return);
    };
    auto widget = []() -> Plugin * {
      Plugin *result = nullptr;
      for (auto *w : QApplication::topLevelWidgets())
        if (auto *p = dynamic_cast<Plugin *>(w)) {
          CHECK(!result);
          result = p;
        }
      return result;
    };
    auto text = [&](const char *label) {
      CHECK(widget() && widget()->findChild<QLabel *>(label));
      return widget()->findChild<QLabel *>(label)->text();
    };
    CHECK(!widget());
    CHECK(log->toPlainText().contains(
        "Type plugin.preview and press Tab to choose a widget."));
    CHECK(!log->toPlainText().contains("Developer mode"));
    enter("plugin.preview demos");
    CHECK(text("combo") == "×8");
    enter(
        R"(events.emit StatfeedEvent {"EventName":"Demolish","MainTarget":{"PrimaryId":"Steam|123|0"},"SecondaryTarget":{"PrimaryId":"Epic|456|0"}})");
    CHECK(text("combo") == "×9");
    enter("plugin.preview session");
    CHECK(text("heading") == "PREVIEW" && text("streak") == "5");
    enter("plugin.preview rivals");
    CHECK(text("name1") == "River");
    enter("plugin.preview shots");
    CHECK(text("left") == "7");
    enter("events.emit GoalReplayStart");
    CHECK(!widget()->isVisible());
    enter("events.emit GoalReplayEnd");
    CHECK(widget()->isVisible());
    enter("events.emit MatchDestroyed");
    CHECK(!widget()->isVisible());
    enter("plugin.preview shots");
    CHECK(widget()->isVisible() && text("left") == "7");
    enter("plugin.preview scoreboard");
    CHECK(text("clock") == "5:00");
    enter("events.emit UpdateState {broken}");
    CHECK(text("clock") == "5:00");
    enter(R"(events.emit UpdateState {"Game":{"TimeSeconds":83}})");
    CHECK(text("clock") == "1:23");
    auto save = [](const QString &file, const QByteArray &data) {
      QSaveFile out("plugins/scoreboard/" + file);
      CHECK(out.open(QIODevice::WriteOnly) && out.write(data) == data.size() &&
            out.commit());
    };
    enter("plugin.preview missing");
    CHECK(text("clock") == "1:23");
    QPointer<Plugin> previous = widget();
    save("main.lua", "local x = 1\ninvalid syntax");
    CHECK(QTest::qWaitFor(
        [&] { return log->toPlainText().contains("scoreboard/main.lua:2"); },
        2000));
    CHECK(previous && text("clock") == "1:23");
    save("main.lua",
         R"(rl.on("Preview", function() return {clock="fixed"} end))");
    CHECK(QTest::qWaitFor([&] { return !previous; }, 2000));
    CHECK(text("clock") == "fixed");
    for (auto file : {"plugin.json", "style.qss", "panel.svg"}) {
      previous = widget();
      QFile in(QString("plugins/scoreboard/") + file);
      CHECK(in.open(QIODevice::ReadOnly));
      auto data = in.readAll();
      in.close();
      save(file, data + "\n");
      CHECK(QTest::qWaitFor([&] { return !previous; }, 2000));
      CHECK(text("clock") == "fixed");
    }
    enter("plugin.preview stop");
    CHECK(!widget());
    save("main.lua", "broken");
    QTest::qWait(250);
    CHECK(!widget());
    QCoreApplication::quit();
  });
}
Q_COREAPP_STARTUP_FUNCTION(testPreview)

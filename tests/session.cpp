// Link the application's real entry point to deterministic desktop events.
#include "console.h"
#include "feed.h"
#include "focus.h"
#include "layout.h"
#include "platform.h"
#include "plugin.h"
#include <QApplication>
#include <QtTest/QTest>

static std::function<void(int)> shortcut;
static bool registered = false;
static Bindings assigned;
ShortcutSwitch registerKeys(QObject &, const Bindings &keys,
                            std::function<void(int)> action) {
  assigned = keys;
  shortcut = std::move(action);
  return [](bool enabled) {
    if (registered == enabled)
      qFatal("Duplicate shortcut registration change");
    registered = enabled;
  };
}

template <typename T> static T *window() {
  for (auto *w : QApplication::topLevelWidgets())
    if (auto *match = dynamic_cast<T *>(w))
      return match;
  return nullptr;
}
#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition))                                                          \
      qFatal("Line %d: %s", __LINE__, #condition);                             \
  } while (false)

static void testDisplays(Focus::Gate &gate, Plugin *hud, Console *console) {
  using namespace Focus;
  auto *main = qApp->primaryScreen();
  auto *side = screenForWindow({-1800, 100, 1600, 900});
  CHECK(main && side && side != main);
  CHECK(screenForWindow({-200, 100, 1600, 900}) == main);
  CHECK(!screenForWindow({-3000, 0, 40, 40}));
  bool pinned = qApp->arguments().contains("--monitor");
  auto *expected = pinned ? main : side;
  auto verify = [&](QScreen *screen) {
    CHECK(qApp->property("targetMonitor").toString() == screen->name());
    CHECK(hud->isVisible() && console->isVisible());
    CHECK(hud->screen() == screen && console->screen() == screen);
    CHECK(console->width() == qRound(screen->size().width() * .65));
    CHECK(hud->pos() == screen->geometry().topLeft() + hud->placed.topLeft());
    if (screen == main)
      CHECK(hud->placed == hud->original);
    else {
      CHECK(hud->placed.size() == hud->original.size() * 1.5);
      CHECK(hud->placed.bottomRight() ==
            QRect(QPoint(), screen->size()).bottomRight());
    }
  };
  gate.update(Window::Game, side);
  verify(expected);
  gate.update(Window::Game, main);
  verify(main);
  gate.update(Window::Game, side);
  verify(expected);
  shortcut(3);
  auto *editor = window<Editor>();
  CHECK(editor && editor->isVisible() && editor->size() == expected->size());
  CHECK(editor->screen() == expected);
  QTest::keyClick(editor, Qt::Key_Left);
  gate.update(Window::Game, main);
  CHECK(editor->isVisible() == pinned);
  CHECK(!hud->isVisible());
  bool editingMain = false;
  for (auto *w : qApp->topLevelWidgets())
    if (dynamic_cast<Editor *>(w) && w->isVisible() && w->screen() == main)
      editingMain = true;
  CHECK(editingMain);
  gate.update(Window::Game, side);
  CHECK(editor->isVisible() && editor->screen() == expected);
  editor->finish(false);
  QCoreApplication::quit();
}

static void testDemoStreak() {
  // Enabling at 9s used to miss three hits. Cover every possible start
  // including the last minute, where a new simulated match is needed.
  for (int start = 0; start <= 300; ++start) {
    DemoTimeline demo;
    for (int i = 0; i < start; ++i)
      demo.advance();
    demo.restartStreak();
    const int match = demo.tick / 301;
    for (int i = 0; i < 79; ++i) {
      CHECK(demo.advance() == (i < 60 && i % 3 == 0));
      CHECK(demo.tick / 301 == match);
    }
  }
}

void Focus::watch(QObject &owner, Gate &gate) {
  testDemoStreak();
  QTimer::singleShot(0, &owner, [&gate] {
    auto *console = window<Console>();
    auto *hud = window<Plugin>();
    CHECK(hud && console && !registered);
    CHECK(!hud->isVisible() && !console->isVisible());
    if (qEnvironmentVariableIsSet("TEST_TWO_MONITORS"))
      return testDisplays(gate, hud, console);
    for (int id : {1, 2, 3})
      shortcut(id);
    CHECK(!console->isVisible() && !window<Editor>());

    gate.update(Window::Game);
    CHECK(registered && hud->isVisible() && console->isVisible());
    auto *input = console->findChild<QLineEdit *>("command");
    auto enter = [input](const QString &cmd) {
      input->setText(cmd);
      QTest::keyClick(input, Qt::Key_Return);
    };
    auto *log = console->findChild<QPlainTextEdit *>("log");
    auto *selector = console->findChild<QPushButton *>("profile");
    CHECK(selector->text().startsWith("Balanced"));
    enter("profile quality");
    CHECK(selector->text().startsWith("Quality"));
    enter("profile invalid");
    CHECK(selector->text().startsWith("Quality"));
    enter("profile competitive");
    CHECK(selector->text().startsWith("Competitive"));
    enter("profile");
    CHECK(log->toPlainText().contains("Animation profile is competitive"));
    enter("events.list");
    CHECK(log->toPlainText().contains("PlayerDemolished"));
    enter("events.watch GoalScored");
    CHECK(log->toPlainText().contains("Watching GoalScored"));
    enter("events.stop");
    CHECK(log->toPlainText().contains("Stopped watching events"));
    auto *menu = console->findChild<QListWidget *>("suggestions");
    auto tab = [input](QString text) {
      input->setText(text);
      QTest::keyClick(input, Qt::Key_Tab);
    };
    tab("plugin.enable");
    CHECK(input->text() == "plugin.enable " && menu->count() == 3);
    CHECK(menu->item(0)->data(Qt::UserRole) == "plugin.enable demos");
    CHECK(menu->item(0)->text().contains(
        "Demolitions, combos and personal bests"));
    CHECK(menu->item(0)->text().contains("Demolition Derby"));
    CHECK(menu->item(1)->text().contains("Déjà Vu"));
    tab("plugin.enable ri");
    CHECK(input->text() == "plugin.enable rivals");
    QTest::keyClick(input, Qt::Key_Return);
    tab("plugin.enable");
    CHECK(menu->count() == 2);
    tab("plugin.set");
    CHECK(menu->count() == 1 &&
          menu->item(0)->data(Qt::UserRole) == "plugin.set rivals");
    QTest::keyClick(input, Qt::Key_Tab);
    QTest::keyClick(input, Qt::Key_Tab);
    CHECK(input->text() == "plugin.set rivals " && menu->count() == 2);
    tab("plugin.set rivals showNotes");
    CHECK(menu->count() == 2);
    tab("plugin.set rivals showNotes t");
    CHECK(input->text() == "plugin.set rivals showNotes true");
    tab("profile");
    CHECK(menu->count() == 3);
    tab("events.watch goaLsco");
    CHECK(input->text() == "events.watch GoalScored");
    tab("bind");
    CHECK(menu->count() == 4);
    tab("bind edit");
    CHECK(menu->count() >= 2);
    tab("player.select");
    CHECK(menu->item(0)->text().contains("player.list"));
    tab("help rivals.l");
    CHECK(input->text() == "help rivals.list");
    enter("help rivals.list");
    CHECK(log->toPlainText().contains("List current opponents"));
    QTest::keyClicks(input, "rivals.l");
    QTest::keyClick(input, Qt::Key_Tab);
    CHECK(input->text() == "rivals.list");
    QTest::keyClick(input, Qt::Key_Return);
    CHECK(log->toPlainText().contains("No identified opponents"));
    enter("plugin.set rivals showNotes false");
    enter("plugin.reset rivals");
    CHECK(log->toPlainText().contains("Type confirm"));
    enter("plugin.settings rivals");
    enter("confirm");
    CHECK(log->toPlainText().contains("No pending confirmation"));
    enter("plugin.data.reset rivals");
    CHECK(log->toPlainText().contains("across all accounts"));
    enter("confirm");
    CHECK(log->toPlainText().contains("Cleared stored data for rivals"));
    enter("plugin.settings rivals");
    CHECK(log->toPlainText().contains("showNotes = false"));
    enter("plugin.reset rivals");
    enter("confirm");
    enter("plugin.settings rivals");
    CHECK(log->toPlainText().contains("showNotes = true"));
    enter("factory.reset");
    CHECK(log->toPlainText().contains("Erase all test plugin data"));
    enter("cancel");
    enter("plugin.disable rivals");
    enter("rivals.list");
    CHECK(log->toPlainText().contains("Unknown command"));
    enter("bind console |");
    CHECK(registered && assigned[0].trigger() == "bar");
    enter("bind console F2");
    CHECK(registered && assigned[0].text() == "F2");
    enter("bind overlay F2");
    CHECK(registered && assigned[1].text() == "Ctrl+Shift+O");
    enter("bind edit off");
    CHECK(registered && assigned[2].key.isEmpty());
    enter("bind reset");
    CHECK(assigned[0].text() == "F2");
    enter("cancel");
    enter("confirm");
    CHECK(assigned[0].text() == "F2");
    enter("bind reset");
    enter("confirm");
    CHECK(registered && assigned[0].text() == "Ctrl+Shift+K");
    gate.update(Window::Overlay);
    CHECK(registered && console->isVisible());
    enter("bind console F2");
    enter("bind reset");
    // Leave during the console's opening animation.
    gate.update(Window::Other);
    CHECK(!registered && !hud->isVisible() && !console->isVisible());
    QTest::qWait(220);
    CHECK(!console->isVisible());
    gate.update(Window::Game);
    CHECK(hud->isVisible() && !console->isVisible());
    shortcut(1);
    enter("confirm");
    CHECK(assigned[0].text() == "F2");
    enter("bind reset");
    enter("confirm");
    console->dismiss();
    shortcut(2);
    CHECK(!hud->isVisible());
    for (int i = 0; i < 25; ++i) {
      gate.update(Window::Other);
      shortcut(2);
      gate.update(Window::Game);
      gate.update(Window::Game);
      CHECK(!hud->isVisible());
    }
    shortcut(2);
    shortcut(3);
    auto *editor = window<Editor>();
    CHECK(editor && editor->isVisible() && !hud->isVisible());
    QTest::keyClick(editor, Qt::Key_Right);
    gate.update(Window::Other);
    CHECK(!editor->isVisible() && !registered);
    shortcut(3);
    gate.update(Window::Game);
    CHECK(!editor->isVisible() && hud->isVisible());
    shortcut(3);
    CHECK(editor->isVisible());
    editor->finish(false);
    CHECK(hud->isVisible());
    QTest::qWait(30);
    auto paints = hud->paints;
    for (int i = 0; i < 100; ++i)
      gate.update(Window::Game);
    QTest::qWait(30);
    CHECK(hud->paints == paints);
    for (int i = 0; i < 25; ++i) {
      gate.update(Window::Passive);
      CHECK(!registered && hud->isVisible());
      shortcut(1);
      shortcut(2);
      shortcut(3);
      CHECK(!console->isVisible() && hud->isVisible());
      gate.update(Window::Game);
      CHECK(registered && hud->isVisible());
    }
    QTest::qWait(30);
    CHECK(hud->paints == paints);
    shortcut(1);
    gate.update(Window::Passive);
    CHECK(!registered && hud->isVisible() && !console->isVisible());
    gate.update(Window::Other);
    CHECK(!registered && !hud->isVisible());
    QCoreApplication::quit();
  });
}

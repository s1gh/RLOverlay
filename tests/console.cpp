#include "console.h"
#include "check.h"
#include <QApplication>
#ifdef Q_OS_WIN
#include <QBackingStore>
#endif
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QtTest/QTest>

// Exercise the game-sized Windows and Wayland panels on the test desktop.
static void testSharedSurface(const QString &file) {
  PanelSurface surface;
  Console console(file, &surface);
  QWidget settings(&surface);
  settings.hide();
  PanelInput settingsInput(settings);
  QPushButton done(&settings);
  const auto screen = qApp->primaryScreen()->size();
  qApp->setProperty("targetMonitor", qApp->primaryScreen()->name());
  console.fit(screen);
  auto *log = console.findChild<QPlainTextEdit *>("log");
  CHECK(!surface.isVisible() && !console.isVisible());
  CHECK(log->width() > console.width() / 2);
  console.toggle(false);
  CHECK(QTest::qWaitForWindowActive(&surface));
  CHECK(surface.size() == screen && console.isVisible() &&
        !settings.isVisible());
  auto *input = console.findChild<QLineEdit *>("command");
  auto outside = surface.rect().bottomRight() - QPoint(5, 5);
  CHECK(!console.geometry().contains(outside));
  const int outsideAlpha = surface.grab().toImage().pixelColor(outside).alpha();
#ifdef Q_OS_WIN
  CHECK(outsideAlpha == 1);
#else
  CHECK(outsideAlpha == 0);
#endif
  QTest::mouseMove(input);
  QTest::mouseMove(&surface, outside);
  QTest::mouseClick(&surface, Qt::LeftButton, {}, outside);
  CHECK(QApplication::focusWidget() == input);
  QTest::keyClick(QGuiApplication::focusWindow(), Qt::Key_A);
  CHECK(input->text() == "a");
  const QPoint consoleOrigin = console.pos();
  QSignalSpy hidden(surface.windowHandle(), &QWindow::visibleChanged);
#ifdef Q_OS_WIN
  // The input surface must leave the title bar and surrounding desktop free.
  const QRect client(41, 56, 700, 480);
  qApp->setProperty("gameOffset", client.topLeft());
  console.fit(client.size());
  QCoreApplication::processEvents();
  CHECK(surface.geometry() ==
        client.translated(qApp->primaryScreen()->geometry().topLeft()));
  CHECK(surface.rect().contains(console.geometry()));
  CHECK(input->hasFocus() && input->text() == "a");
  qApp->setProperty("gameOffset", QPoint());
  console.fit(screen);
  QCoreApplication::processEvents();
  CHECK(surface.geometry() == qApp->primaryScreen()->geometry());
  CHECK(hidden.isEmpty());
  QSignalSpy resized(surface.windowHandle(), &QWindow::heightChanged);
  QSignalSpy moved(surface.windowHandle(), &QWindow::xChanged);
  int returnsToGame = 0;
  QWidget game;
  surface.returnToGame = [&](WId closing) {
    CHECK(closing == surface.winId() && surface.isVisible());
    CHECK(!console.isVisible() && !settings.isVisible());
    ++returnsToGame;
    if (game.isVisible())
      game.activateWindow();
  };
#endif
  auto checkMenu = [&](QWidget &panel) {
#ifdef Q_OS_WIN
    CHECK(surface.size() == screen && !panel.geometry().contains(outside));
    CHECK(surface.grab().toImage().pixelColor(outside).alpha() == 0);
#else
    CHECK(surface.rect() == panel.geometry());
    CHECK(!surface.rect().contains(outside));
#endif
  };
  PanelInput::setMenuClickThrough(surface, true);
  checkMenu(console);
#ifdef Q_OS_WIN
  // Connecting during play delivers the first game snapshot with the
  // console already open. Change hit testing without moving the window.
  console.setConnection("Connected");
  console.write("Connected to the Stats API.");
  PanelInput::setMenuClickThrough(surface, false);
  QCoreApplication::processEvents();
  CHECK(resized.isEmpty() && moved.isEmpty() && hidden.isEmpty());
  CHECK(console.pos() == consoleOrigin && input->hasFocus() &&
        input->text() == "a");
  CHECK(surface.grab().toImage().pixelColor(outside).alpha() == 1);
  PanelInput::setMenuClickThrough(surface, true);
#endif
  console.execute = [&](QString cmd) {
    CHECK(cmd == "settings");
    settings.setFixedSize(300, 200);
    settingsInput.place(screen, {100, 100});
    settingsInput.open(&done);
    console.dismiss();
  };
  auto *open = console.findChild<QPushButton *>("openSettings");
  QTest::mouseMove(open);
  QTest::mouseClick(open, Qt::LeftButton);
  CHECK(settings.isVisible() && !console.isVisible() && hidden.isEmpty());
  checkMenu(settings);
  settingsInput.place(screen, {130, 120});
  checkMenu(settings);
  QTest::mouseMove(&surface, outside);
  CHECK(done.hasFocus());
  PanelInput::setMenuClickThrough(surface, false);
  CHECK(surface.size() == screen && !settings.geometry().contains(outside));
  QTest::mouseClick(&surface, Qt::LeftButton, {}, outside);
  CHECK(done.hasFocus() && settings.isVisible());
  PanelInput::setMenuClickThrough(surface, true);
  checkMenu(settings);
  QTest::mouseMove(&done);
  QObject::connect(&done, &QPushButton::clicked, &settings, &QWidget::hide);
#ifdef Q_OS_WIN
  CHECK(returnsToGame == 0); // Switching to Settings kept the surface open.
  // A grab() would repaint and hide stale pixels. Inspect the raster buffer
  // retained between closing Settings and showing the sliding console.
  settings.setStyleSheet("background:#ff0000;");
  surface.repaint();
  auto lastPixel = [&] {
    auto *device = surface.backingStore()->paintDevice();
    CHECK(device && device->devType() == QInternal::Image);
    const auto *image = static_cast<QImage *>(device);
    const auto point = settings.geometry().center() * image->devicePixelRatio();
    return image->pixelColor(point);
  };
  CHECK(lastPixel() == QColor(Qt::red));
#endif
  QTest::mouseClick(&done, Qt::LeftButton);
  CHECK(!surface.isVisible());
#ifdef Q_OS_WIN
  CHECK(returnsToGame == 1);
  // Offscreen uses RGB32. Windows layered windows retain the alpha channel.
  CHECK(lastPixel() == QColor(Qt::transparent) || lastPixel() == QColor(Qt::black));
  console.toggle(true);
  CHECK(console.isVisible() && !settings.isVisible());
  console.dismiss();
  PanelInput::setMenuClickThrough(surface, false);
  settingsInput.open(&done);
  CHECK(QTest::qWaitForWindowExposed(&surface));
  // The buffer stays the same size across modes. Wait for the Settings
  // frame itself before checking the pixels retained on close.
  CHECK(QTest::qWaitFor([&] { return lastPixel() == QColor(Qt::red); }));
  QTest::mouseClick(&done, Qt::LeftButton);
  CHECK(!surface.isVisible());
  CHECK(lastPixel() == QColor(0, 0, 0, 1) || lastPixel() == QColor(Qt::black));
  PanelInput::setMenuClickThrough(surface, true);
#endif
  settingsInput.open(&done);
  CHECK(settings.isVisible() && !console.isVisible());
  console.toggle(false);
  settings.hide();
  CHECK(console.isVisible() && surface.isVisible());
  checkMenu(console);
  PanelInput::setMenuClickThrough(surface, false);
  CHECK(surface.size() == screen && surface.isVisible());
  CHECK(console.pos() == consoleOrigin);
#ifdef Q_OS_WIN
  // Return directly from a second app, close via the shortcut and reopen.
  game.show();
  QWidget other;
  other.show();
  other.activateWindow();
  CHECK(QTest::qWaitForWindowActive(&other));
  surface.activateWindow();
  CHECK(QTest::qWaitForWindowActive(&surface));
  const auto beforeClose = returnsToGame;
  console.toggle(true);
  CHECK(QTest::qWaitFor([&] { return !surface.isVisible(); }));
  CHECK(returnsToGame == beforeClose + 1);
  CHECK(QTest::qWaitForWindowActive(&game));
  console.toggle(false);
  CHECK(QTest::qWaitForWindowActive(&surface));
  CHECK(input->hasFocus());
  QTest::keyClick(QGuiApplication::focusWindow(), Qt::Key_B);
  CHECK(input->text().endsWith("b"));
#endif
  console.dismiss();
  CHECK(!surface.isVisible());
}

static void testBacklog(const QString &file) {
  Console console(file);
  console.fit({1280, 720});
  auto *log = console.findChild<QPlainTextEdit *>("log");
  QSignalSpy changes(log, &QPlainTextEdit::textChanged);
  for (int i = 0; i < 250; ++i)
    console.write(QString("Message %1").arg(i));
  console.write("Plugin unavailable", Console::Warning);
  console.write("Plugin unavailable", Console::Warning);
  CHECK(changes.isEmpty());
  console.toggle(false);
  CHECK(changes.size() == 1);
  CHECK(log->blockCount() == 19);
  CHECK(log->document()->firstBlock().text().endsWith("Message 232"));
  CHECK(log->toPlainText().endsWith("Plugin unavailable  ×2"));
  for (int i = 0; i < 110; ++i)
    console.write(QString("Line %1").arg(i));
  CHECK(log->blockCount() == 100);
  CHECK(log->document()->firstBlock().text().endsWith("Line 10"));
  auto *scroll = log->verticalScrollBar();
  CHECK(scroll->maximum() > 0 && scroll->value() == scroll->maximum());
}

static void testHelpLayout(const QString &file) {
  Console c(file);
  c.fit({2560, 1440});
  c.toggle(false);
  auto *input = c.findChild<QLineEdit *>("command");
  auto *log = c.findChild<QPlainTextEdit *>("log");
  auto enter = [&](const QString &command) {
    input->setText(command);
    QTest::keyClick(input, Qt::Key_Return);
    QCoreApplication::processEvents();
  };
  auto checkLayout = [&](bool stacked) {
    enter("clear");
    enter("help");
    int column = -1;
    for (const auto &description :
         {"Set height in percent", "Toggle edge-to-edge width",
          "Show or change widget animations", "Clear the console log"}) {
      const auto block = log->document()->find(description).block();
      CHECK(block.isValid() && block.text().startsWith("  "));
      const auto row = block.text();
      CHECK(row.contains(QChar::LineSeparator) == stacked);
      if (!stacked) {
        if (column < 0)
          column = row.indexOf(description);
        CHECK(column > 0 && row.indexOf(description) == column);
      }
    }
  };
  checkLayout(false);
  c.fit({800, 600});
  checkLayout(true);
  c.fit({1920, 1080});
  enter("console.font_size 28");
  checkLayout(true);
  enter("console.font_size 11");
  checkLayout(false);
}

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QTemporaryDir tmp;
  CHECK(tmp.isValid());
  testSharedSurface(tmp.filePath("shared.ini"));
  if (app.arguments().contains("--shared-surface"))
    return 0;
  testBacklog(tmp.filePath("backlog.ini"));
  testHelpLayout(tmp.filePath("help.ini"));
  auto path = tmp.filePath("console.ini");
  Console c(path);
  CHECK(c.appearance().consoleOpacity == .90);
  CHECK(c.appearance().settingsOpacity == 95);
  CHECK(c.appearance().widgetOpacity == 95);
  c.fit({2560, 1440});
  CHECK(c.size() == QSize(1664, 648));
  CHECK(c.pos() == QPoint(448, 0));
  c.setPlugins(2);
  c.setConnection("Connected");
  c.write("Type `help` to see commands or press `Tab` to complete one.",
          Console::Guide);
  c.write("Connected to the Stats API.");
  c.write("MatchCreated", Console::Event);
  c.toggle(false);
  QTest::qWait(30);
  auto *input = c.findChild<QLineEdit *>("command");
  auto *search = c.findChild<QLineEdit *>("search");
  auto *log = c.findChild<QPlainTextEdit *>("log");
  CHECK(input->hasFocus());
  CHECK(input->placeholderText().contains("type help"));
  CHECK(log->toPlainText().contains("Type help to see commands or press Tab"));
  CHECK(!log->toPlainText().contains("INFO"));
  auto prose = log->document()->find("Type").charFormat();
  auto token = log->document()->find("help").charFormat();
  CHECK(prose.foreground() != token.foreground());
  CHECK(prose.fontFamilies() != token.fontFamilies());
  QString command;
  c.execute = [&](QString text) { command = text; };
  auto enter = [&](QString cmd) {
    input->setText(cmd);
    QTest::keyClick(input, Qt::Key_Return);
    QCoreApplication::processEvents();
  };
  auto *footer = c.findChild<QLabel *>("hint");
  auto *suggestions = c.findChild<QListWidget *>("suggestions");
  const auto shortcuts = footer->text();
  const auto outputRect = log->geometry();
  const auto promptRect = input->geometry();
  c.write("GoalScored {}", Console::Event);
  c.write("GoalScored {}", Console::Event);
  CHECK(log->toPlainText().contains("MatchCreated\n"));
  CHECK(log->toPlainText().count("GoalScored {}") == 2);
  input->setText("console.width");
  QTest::keyClick(input, Qt::Key_Tab);
  CHECK(input->text() == "console.width " && suggestions->isVisible());
  CHECK(suggestions->item(0)->text().contains("30–100"));
  QTest::keyClick(input, Qt::Key_Tab);
  CHECK(input->text() == "console.width ");
  input->setText("console.motion");
  QTest::keyClick(input, Qt::Key_Tab);
  CHECK(suggestions->isVisible() && suggestions->count() == 2);
  CHECK(suggestions->currentRow() == -1 &&
        suggestions->selectedItems().isEmpty());
  QTest::keyClick(input, Qt::Key_Backtab);
  CHECK(input->text() == "console.motion true" &&
        suggestions->currentRow() == 1);
  CHECK(command.isEmpty() && footer->text() == shortcuts);
  input->clear();
  QTest::keyClicks(input, "sta");
  CHECK(!suggestions->isVisible() && input->text() == "sta");
  CHECK(footer->text() == shortcuts && log->geometry() == outputRect);
  QTest::keyClick(input, Qt::Key_Tab);
  CHECK(input->text() == "status");
  c.setPluginCommands({{"plugin.session.preview", "Show sample results"}});
  input->setText("s");
  CHECK(suggestions->isVisible());
  QTest::mouseClick(suggestions->viewport(), Qt::LeftButton, {},
                    suggestions->visualItemRect(suggestions->item(0)).center());
  CHECK(input->text() == "status" && !suggestions->isVisible());
  CHECK(input->hasFocus() && input->geometry() == promptRect &&
        footer->text() == shortcuts);
  input->clear();
  QTest::keyClicks(input, "p");
  auto rowColor = [&](int index) {
    const auto rect = suggestions->visualItemRect(suggestions->item(index));
    return suggestions->viewport()
        ->grab(QRect(rect.left() + 5, rect.center().y(), 1, 1))
        .toImage()
        .pixelColor(0, 0);
  };
  QTest::mouseMove(suggestions->viewport(),
                   suggestions->visualItemRect(suggestions->item(0)).center());
  QCoreApplication::processEvents();
  CHECK(rowColor(0) == rowColor(1));
  QTest::keyClicks(input, "l");
  CHECK(rowColor(0) == rowColor(1));
  CHECK(suggestions->isVisible() && suggestions->currentRow() == -1);
  CHECK(suggestions->selectedItems().isEmpty() && input->text() == "pl");
  QTest::keyClick(input, Qt::Key_Tab);
  CHECK(input->text() == "plugin.list" && suggestions->currentRow() == 0);
  CHECK(rowColor(0) != rowColor(1));
  QTest::keyClick(input, Qt::Key_Backspace);
  CHECK(suggestions->currentRow() == -1 &&
        suggestions->selectedItems().isEmpty());
  input->clear();
  QTest::keyClicks(input, "plugin.");
  CHECK(suggestions->isVisible() && suggestions->count() > 4);
  CHECK(footer->text() == shortcuts);
  QTest::keyClick(input, Qt::Key_Tab);
  CHECK(input->text() == "plugin.list");
  CHECK(suggestions->isVisible() && suggestions->currentRow() == 0);
  QTest::keyClick(input, Qt::Key_Backtab);
  CHECK(input->text() == "plugin.session.preview");
  CHECK(suggestions->isVisible() &&
        suggestions->currentRow() == suggestions->count() - 1);
  CHECK(suggestions->viewport()->rect().intersects(
      suggestions->visualItemRect(suggestions->currentItem())));
  QTest::keyClick(input, Qt::Key_Tab);
  CHECK(input->text() == "plugin.list" && suggestions->currentRow() == 0);
  QTest::keyClick(input, Qt::Key_Tab);
  CHECK(input->text() == "plugin.reload");
  CHECK(suggestions->isVisible() && suggestions->currentRow() == 1);
  QTest::keyClick(input, Qt::Key_Space);
  CHECK(!suggestions->isVisible());
  QTest::keyClick(input, Qt::Key_Return);
  CHECK(command == "plugin.reload");
  QTest::keyClicks(input, "test");
  QTest::keyClick(input, Qt::Key_Up);
  CHECK(input->text() == "plugin.reload");
  QTest::keyClick(input, Qt::Key_Down);
  CHECK(input->text() == "test");
  enter("help console.height");
  CHECK(log->toPlainText().contains("Set height"));
  QTest::keyClick(input, Qt::Key_F, Qt::ControlModifier);
  CHECK(search->hasFocus());
  QTest::keyClicks(search, "height");
  CHECK(log->textCursor().selectedText() == "height");
  auto pos = log->textCursor().selectionStart();
  QTest::keyClick(search, Qt::Key_Return);
  CHECK(log->textCursor().selectionStart() != pos);
  QTest::keyClick(search, Qt::Key_Escape);
  CHECK(input->hasFocus() && !search->isVisible());
  CHECK(!log->textCursor().hasSelection());
  QCoreApplication::processEvents();
  enter("help");
  CHECK(log->toPlainText().contains("PLUGIN\n  plugin.list"));
  CHECK(log->toPlainText().contains("SESSION\n  plugin.session.preview"));
  CHECK(log->toPlainText().contains("PLAYER\n  player.list"));
  CHECK(!log->toPlainText().contains("true|falseToggle"));
  QTest::keyClicks(input, "plugin.");
  if (argc >= 2)
    CHECK(c.grab().save(argv[1]));
  c.arguments = [](const QStringList &words) -> QMap<QString, QString> {
    if (words != QStringList{"plugin.enable"})
      return {};
    return {
        {"demos",
         "Demolition Derby  ·  Demolitions, combos and personal bests"},
        {"rivals", "Déjà Vu  ·  Past matches and notes about opponents"},
        {"session", "Session Tracker  ·  Wins, losses, win rate and streaks"}};
  };
  input->setText("plugin.enable ");
  QCoreApplication::processEvents();
  CHECK(suggestions->isVisible() && suggestions->width() < 660);
  if (argc >= 3)
    CHECK(c.grab().save(argv[2]));
  QTest::keyClicks(input, "de");
  CHECK(!suggestions->isVisible() && input->text() == "plugin.enable de");
  if (argc >= 4)
    CHECK(c.grab().save(argv[3]));
  QTest::mouseClick(input, Qt::LeftButton, {},
                    {input->fontMetrics().horizontalAdvance(input->text()) + 8,
                     input->height() / 2});
  CHECK(input->text() == "plugin.enable demos");
  CHECK(footer->text() == shortcuts && log->geometry() == outputRect);
  QTest::keyClick(input, Qt::Key_L, Qt::ControlModifier);
  CHECK(log->toPlainText().isEmpty());
  command.clear();
  enter("plugin.setting");
  CHECK(log->toPlainText().endsWith(
      "Unknown command. Did you mean “plugin.settings”?"));
  CHECK(command.isEmpty());
  for (const auto *typo :
       {"player.stats", "player.stattus", "player.statxs", "player.stauts",
        "PLAYER.STATS", "help player.stats"}) {
    enter(typo);
    CHECK(log->toPlainText().endsWith(
        "Unknown command. Did you mean “player.status”?"));
    CHECK(command.isEmpty());
  }
  enter("plugin.session.preveiw");
  CHECK(log->toPlainText().endsWith(
      "Unknown command. Did you mean “plugin.session.preview”?"));
  c.setPluginCommands({{"demo.cat", "First"}, {"demo.cut", "Second"}});
  enter("demo.cot");
  CHECK(log->toPlainText().endsWith(
      "Unknown command. Type “help” to see available commands."));
  enter("plugin.");
  CHECK(log->toPlainText().contains(
      "Unknown command. Several commands start this way."));
  enter("help console.wid");
  CHECK(log->toPlainText().endsWith(
      "Unknown command. Did you mean “console.width”?"));
  enter("console.nonsense");
  CHECK(log->toPlainText().contains("Unknown command. Type “help”"));
  CHECK(log->toPlainText().count("console.nonsense") == 1);
  CHECK(command.isEmpty());
  QTest::keyClick(input, Qt::Key_F11);
  CHECK(c.width() == 2560 && c.x() == 0);
  QTest::keyClick(input, Qt::Key_F11);
  CHECK(c.width() == 1664 && c.x() == 448);
  enter("console.width 50");
  enter("console.height 40");
  CHECK(c.size() == QSize(1280, 576));
  enter("console.height 99");
  CHECK(c.height() == 576 && log->toPlainText().contains("Usage"));
  auto *selector = c.findChild<QPushButton *>("profile");
  CHECK(selector && selector->text().startsWith("Balanced"));
  auto *menu = c.findChild<QListWidget *>("profiles");
  CHECK(menu && menu->count() == 3 && !menu->isWindow());
  c.setProfile("competitive");
  QCoreApplication::processEvents();
  const auto anchor = selector->mapTo(&c, selector->rect().center());
  auto clickProfile = [&] {
    QTest::mouseClick(c.windowHandle(), Qt::LeftButton, {}, anchor);
  };
  for (int i = 0; i < 3; ++i) {
    clickProfile();
    CHECK(menu->isVisible() && menu->currentRow() == 0);
    clickProfile();
    CHECK(!menu->isVisible() && input->hasFocus());
  }
  clickProfile();
  const auto middle = menu->visualItemRect(menu->item(1));
  QTest::mouseMove(menu->viewport(), middle.center());
  CHECK(menu->currentRow() == 0 &&
        menu->visualItemRect(menu->item(1)) == middle);
  CHECK(menu->viewport()->rect().contains(menu->visualItemRect(menu->item(2))));
  if (argc >= 5)
    CHECK(menu->grab().save(argv[4]));
  QTest::keyClick(menu, Qt::Key_Down);
  QTest::keyClick(menu, Qt::Key_Return);
  CHECK(command == "profile balanced" && !menu->isVisible() &&
        input->hasFocus());
  clickProfile();
  QTest::keyClick(menu, Qt::Key_Escape);
  CHECK(!menu->isVisible() && c.isVisible());
  clickProfile();
  QTest::mouseClick(menu->viewport(), Qt::LeftButton, {},
                    menu->visualItemRect(menu->item(2)).center());
  CHECK(command == "profile quality" && !menu->isVisible());
  c.setProfile("competitive", true);
  CHECK(!selector->isEnabled());
  c.setProfile("quality");
  selector->click();
  CHECK(selector->isEnabled() && menu->currentRow() == 2);
  QTest::mouseClick(log->viewport(), Qt::LeftButton);
  CHECK(!menu->isVisible());
  enter("console.motion false");
  c.dismiss();
  c.toggle(true);
  CHECK(c.findChild<QWidget *>("surface")->y() == 0);
  c.toggle(true);
  CHECK(!c.isVisible());
  c.toggle(false);
  enter("console.motion true");
  enter("console.opacity 0.8");
  enter("console.font_size 20");
  CHECK(log->font().pixelSize() == 20);
  auto *grip = c.findChild<QWidget *>("grip");
  QPoint from = grip->rect().center();
  QTest::mousePress(grip, Qt::LeftButton, {}, from);
  QTest::mouseMove(grip, from + QPoint(0, 144));
  QTest::mouseRelease(grip, Qt::LeftButton, {}, from);
  CHECK(c.height() == 720);
  QTest::keyClick(input, Qt::Key_Escape);
  CHECK(!c.isVisible());
  // Open over another active window and type through the window, without
  // directing test keystrokes to the line edit or clicking the console.
  QLineEdit game;
  game.show();
  game.activateWindow();
  CHECK(QTest::qWaitForWindowActive(&game));
  if (QGuiApplication::platformName() == "offscreen")
    QCursor::setPos(c.geometry().bottomLeft() + QPoint(0, 20));
  for (bool animate : {true, false}) {
    c.toggle(animate);
    CHECK(QTest::qWaitForWindowActive(&c));
    CHECK(QApplication::focusWidget() == input);
    QTest::keyClick(QGuiApplication::focusWindow(), Qt::Key_S);
    CHECK(input->text() == "s" && game.text().isEmpty());
    input->clear();
    log->setFocus();
    c.dismiss();
    game.activateWindow();
    CHECK(QTest::qWaitForWindowActive(&game));
  }
  auto look = c.appearance();
  CHECK(look.consoleOpacity == .8);
  look.theme = &themes[2];
  look.widgetOpacity = 60;
  look.settingsOpacity = 75;
  c.write("appearance probe", Console::Command);
  c.toggle(false);
  auto history = log->toPlainText();
  c.setAppearance(look);
  CHECK(log->toPlainText() == history);
  auto probe = log->document()->find("appearance probe");
  CHECK(probe.charFormat().foreground().color() == QColor(look.theme->accent));
  c.dismiss();
  Console restored(path);
  CHECK(restored.appearance().theme == look.theme);
  CHECK(restored.appearance().widgetOpacity == 60);
  CHECK(restored.appearance().settingsOpacity == 75);
  CHECK(restored.appearance().consoleOpacity == .8);
  restored.fit({2560, 1440});
  CHECK(restored.size() == QSize(1280, 720));
  restored.fit({3840, 2160});
  CHECK(restored.width() == 1800);
  restored.fit({800, 600});
  CHECK(restored.width() == 620);
  restored.setProfile("competitive");
  restored.toggle(true);
  CHECK(restored.findChild<QWidget *>("surface")->y() < 0);
  QTest::qWait(240);
  CHECK(restored.isVisible() &&
        restored.findChild<QWidget *>("surface")->y() == 0);
  restored.toggle(true);
  QTest::qWait(240);
  CHECK(!restored.isVisible());
}

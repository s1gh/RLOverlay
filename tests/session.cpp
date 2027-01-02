// Link the application's real entry point to deterministic desktop events.
#include "check.h"
#include "chat.h"
#include "console.h"
#include "feed.h"
#include "hyprfocus.h"
#include "launcher.h"
#include "layout.h"
#include "platform.h"
#include "plugin.h"
#include "plugins.h"
#include "settings.h"
#include "settingscontrols.h"
#include "setupview.h"
#include "updates.h"
#include <QApplication>
#include <QFileInfo>
#include <QGraphicsOpacityEffect>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLayout>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimeLine>
#include <QWebSocket>
#include <QWebSocketServer>
#ifdef Q_OS_WIN
#include <QPainter>
#include <QStyleOptionFocusRect>
#endif

static void isolateProfile() {
  QStandardPaths::setTestModeEnabled(true);
}
Q_COREAPP_STARTUP_FUNCTION(isolateProfile)
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalSpy>
#include <QSlider>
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

// A widget shown before it joins its layout can disappear from
// topLevelWidgets() before the click returns. Catch the show event itself.
static void clickWithoutNewWindow(QPushButton *button) {
  CHECK(button);
  struct WindowGuard final : QObject {
    bool eventFilter(QObject *object, QEvent *event) override {
      if (event->type() == QEvent::Show) {
        auto *widget = qobject_cast<QWidget *>(object);
        if (widget && widget->windowType() == Qt::Window)
          qFatal("Unexpected top-level %s '%s' during settings navigation",
                 widget->metaObject()->className(),
                 qPrintable(widget->objectName()));
      }
      return false;
    }
  } guard;
  qApp->installEventFilter(&guard);
  button->click();
  qApp->removeEventFilter(&guard);
}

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
    if (screen == main) {
      auto expectedBounds = hud->original;
      if (hud->id == "scoreboard")
        expectedBounds.moveTopLeft({(screen->size().width() - 676) / 2, 0});
      CHECK(hud->placed == expectedBounds);
    } else {
      CHECK(hud->placed.size() == hud->original.size() * 1.5);
      CHECK(hud->placed.bottomRight() ==
            QRect(QPoint(), screen->size()).bottomRight());
    }
  };
#ifdef Q_OS_WIN
  // Manually opening in windowed mode consumes the pending --console.
  // The subsequent resize must leave the console open.
  QRect client(320, 180, 1280, 720);
  gate.update(Window::WindowedGame, main, client);
  CHECK(registered && !console->isVisible());
  shortcut(1);
  CHECK(console->isVisible());
  CHECK(client.contains(hud->geometry()));
  CHECK(hud->size() == hud->original.size() * .5);
  CHECK(console->width() == qRound(client.width() * .65));
  CHECK(console->y() == client.y());
  const auto initialHud = hud->geometry();
  const auto initialConsole = console->geometry();
  client.translate(190, 57);
  gate.update(Window::WindowedGame, main, client);
  CHECK(hud->geometry() == initialHud.translated(190, 57));
  CHECK(console->geometry() == initialConsole.translated(190, 57));
  client.setSize({1600, 900});
  gate.update(Window::WindowedGame, main, client);
  CHECK(client.contains(hud->geometry()) &&
        client.contains(console->geometry()));
  CHECK(console->width() == qRound(client.width() * .65));
  gate.update(Window::WindowedGame, side, client);
  if (pinned) {
    verify(main);
  } else {
    CHECK(hud->geometry().bottomRight() ==
          side->geometry().topLeft() + client.bottomRight());
  }
#endif
  gate.update(Window::Game, side);
  verify(expected);
  gate.update(Window::Game, main);
  verify(main);
  gate.update(Window::Game, side);
  verify(expected);
  console->findChild<QPushButton *>("openSettings")->click();
  auto *settings = window<Settings>();
  CHECK(settings && settings->isVisible() && settings->screen() == expected);
  CHECK(settings->size() == Settings::preferredSize.boundedTo(expected->size()));
  gate.update(Window::Game, main);
  CHECK(settings->isVisible() && settings->screen() == main);
  gate.update(Window::Game, side);
  CHECK(settings->isVisible() && settings->screen() == expected);
  CHECK(settings->geometry().center() == expected->geometry().center());
#ifdef Q_OS_WIN
  client = QRect(97, 131, 1280, 720);
  gate.update(Window::WindowedGame, expected, client);
  const auto desktop = client.translated(expected->geometry().topLeft());
  CHECK(settings->size() == Settings::preferredSize.boundedTo(client.size()));
  CHECK(settings->geometry().center() == desktop.center());
  CHECK(desktop.contains(hud->geometry()));
  gate.update(Window::Game, expected);
  CHECK(settings->geometry().center() == expected->geometry().center());
#endif
  // Returning from the terminal must not remap Settings or rebuild its page.
  auto *scroll = settings->findChild<QScrollArea *>();
  CHECK(scroll && scroll->widget());
  QPointer<QWidget> page = scroll->widget();
  QSignalSpy visibility(settings->window()->windowHandle(),
                        &QWindow::visibleChanged);
  QJsonArray clients{QJsonObject{{"class", "RocketLeague.exe"},
                                 {"mapped", true},
                                 {"workspace", QJsonObject{{"name", "game"}}},
                                 {"focusHistoryID", 1}}};
  for (int i = 0; i < 20; ++i) {
    gate.update(workspaceFocus({"game", false}, clients, true, true));
    CHECK(!registered && settings->isVisible());
    if (i % 2 == 0)
      gate.update(workspaceFocus({"game", true}, clients, true, false));
    gate.update(workspaceFocus({"game", true}, clients, true, true));
    QCoreApplication::processEvents();
    CHECK(registered && visibility.isEmpty() && page &&
          page == scroll->widget());
  }
  gate.update(Window::Passive);
  CHECK(settings->isVisible() && settings->screen() == expected);
  CHECK(hud->isVisible() && !registered);
  gate.update(Window::Other);
  CHECK(!settings->isVisible() && !hud->isVisible());
  gate.update(Window::Game, side);
  CHECK(settings->isVisible() && settings->screen() == expected);
  CHECK(!settings->findChild<QPushButton *>("replayPreview"));
  // Copy each connection field from another window before ever connecting.
  auto button = [settings](QString id) {
    auto *item = settings->findChild<QPushButton *>(id);
    CHECK(item);
    return item;
  };
  auto field = [settings](QString id) {
    auto *input = settings->findChild<QLineEdit *>(id);
    CHECK(input && input->isVisible());
    return input;
  };
  button("plugin-bingo")->click();
  const bool wasEnabled = button("togglePlugin")->isChecked();
  if (!wasEnabled)
    button("togglePlugin")->click();
  QCoreApplication::processEvents();
  if (auto path = qEnvironmentVariable("TEST_INGAME_PNG"); !path.isEmpty())
    CHECK(settings->grab().save(path));
  CHECK(settings->findChild<QLabel *>("pluginName")->text() == "Bingo");
  auto *grip = settings->findChild<QWidget *>("settingsGrip");
  CHECK(grip && grip->isVisible());
  CHECK(settings->childAt(settings->rect().bottomRight() - QPoint(10, 10)) ==
        grip);
  auto drag = [grip](QPoint distance) {
    const QPoint start = grip->rect().center();
    QTest::mousePress(grip, Qt::LeftButton, {}, start);
    QMouseEvent move(QEvent::MouseMove, start + distance,
                     grip->mapToGlobal(start + distance), Qt::NoButton,
                     Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(grip, &move);
    QTest::mouseRelease(grip, Qt::LeftButton, {}, start);
    QCoreApplication::processEvents();
  };
  drag({80, 40});
  const QSize chosen = Settings::preferredSize + QSize(160, 80);
  CHECK(settings->size() == chosen);
  CHECK(settings->geometry().center() == expected->geometry().center());
  button("bingo-versus")->click();
  if (!button("editBingo")->isChecked())
    button("editBingo")->click();
  field("bingoName")->setText("Alex");
  field("bingoUrl")->setText("wss://test.invalid");
  button("bingoUrlReveal")->click();
  gate.update(Window::Other);
  CHECK(!settings->isVisible());
  gate.update(Window::Game, side);
  CHECK(settings->size() == chosen);
  CHECK(field("bingoUrl")->text() == "wss://test.invalid");
  CHECK(field("bingoUrl")->echoMode() == QLineEdit::Password);
  CHECK(field("bingoName")->text() == "Alex");
  CHECK(button("bingo-versus")->isChecked());
  field("bingoPassword")->setText("test-only-secret");
  button("bingoPasswordReveal")->click();
  gate.update(Window::Passive);
  CHECK(field("bingoPassword")->echoMode() == QLineEdit::Password);
  gate.update(Window::Game, main);
  CHECK(field("bingoPassword")->text() == "test-only-secret");
  button("bingo-join")->click();
  field("bingoCode")->setText("ABC234");
  button("bingoCodeReveal")->click();
  gate.update(Window::Other);
  gate.update(Window::Game, side);
  CHECK(field("bingoCode")->text() == "ABC234");
  CHECK(field("bingoCode")->echoMode() == QLineEdit::Password);
  CHECK(field("bingoPassword")->text() == "test-only-secret");
  field("bingoUrl")->setText("wss://another.invalid");
  CHECK(field("bingoPassword")->text().isEmpty());
  field("bingoPassword")->setText("discard-on-close");
  button("done")->click();
  CHECK(!settings->isVisible());
  settings->open();
  CHECK(settings->size() == chosen);
  drag({-600, -450});
  CHECK(settings->size() == QSize(960, 660));
  QTest::mouseDClick(grip, Qt::LeftButton);
  CHECK(settings->size() == Settings::preferredSize);
  settings->fit();
  CHECK(settings->size() == Settings::preferredSize);
  if (!button("editBingo")->isChecked())
    button("editBingo")->click();
  CHECK(field("bingoPassword")->text().isEmpty());
  CHECK(field("bingoUrl")->text() != "wss://another.invalid");
  CHECK(!button("bingo-join")->isChecked());
  button("bingo-join")->click();
  CHECK(field("bingoCode")->text().isEmpty());
  field("bingoName")->setText("Alex");
  // A user can paste the password first, then type the address in stages.
  field("bingoUrl")->clear();
  field("bingoPassword")->insert("  demo @ password,=  ");
  gate.update(Window::Other);
  gate.update(Window::Game, side);
  QTest::keyClicks(field("bingoUrl"), "saved.invalid");
  CHECK(field("bingoPassword")->text() == "  demo @ password,=  ");
  button("editBingo")->click();
  button("done")->click();
  settings->open();
  button("editBingo")->click();
  CHECK(field("bingoUrl")->text() == "saved.invalid");
  CHECK(field("bingoPassword")->echoMode() == QLineEdit::Password);
  CHECK(field("bingoPassword")->text() == "  demo @ password,=  ");
  button("bingoPasswordReveal")->click();
  CHECK(field("bingoPassword")->echoMode() == QLineEdit::Normal);
  button("bingoPasswordReveal")->click();
  field("bingoUrl")->setText("wss://saved.invalid/v1/ws");
  CHECK(field("bingoPassword")->text() == "  demo @ password,=  ");
  field("bingoUrl")->setText("other.invalid");
  CHECK(field("bingoPassword")->text().isEmpty());
  const auto args = qApp->arguments();
  const auto layout = args.at(args.indexOf("--layout-file") + 1);
  const auto file = QFileInfo(layout).absolutePath() + "/bingo.ini";
#ifdef Q_OS_UNIX
  CHECK(!(QFile::permissions(file) & (QFile::ReadGroup | QFile::ReadOther)));
#endif
  QSettings(file, QSettings::IniFormat).setValue("url", "wss://changed.invalid");
  button("plugin-bingo")->click();
  button("editBingo")->click();
  CHECK(field("bingoUrl")->text() == "wss://changed.invalid");
  CHECK(field("bingoPassword")->text().isEmpty());
  button("editBingo")->click();
  CHECK(!QSettings(file, QSettings::IniFormat).contains("password"));
  if (!wasEnabled)
    button("togglePlugin")->click();
  settings->findChild<QPushButton *>("page-1")->click();
  CHECK(!settings->findChild<QPushButton *>("motion-quality")->isEnabled());
  shortcut(3);
  CHECK(!settings->isVisible());
  auto *editor = window<Editor>();
  CHECK(editor && editor->isVisible() && editor->size() == expected->size());
  CHECK(editor->screen() == expected);
#ifdef Q_OS_WIN
  QSignalSpy editorVisibility(editor->windowHandle(), &QWindow::visibleChanged);
  gate.update(Window::WindowedGame, expected, client);
  CHECK(editor->isVisible() && editor->geometry() == desktop);
  gate.update(Window::WindowedGame, expected, client.translated(32, 10));
  CHECK(editor->geometry() == desktop.translated(32, 10));
  gate.update(Window::Game, expected);
  CHECK(editor->geometry() == expected->geometry());
  CHECK(editorVisibility.isEmpty());
#endif
  CHECK(QTest::qWaitFor([hud] { return !hud->isVisible(); }));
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

static void testSettings(Focus::Gate &gate, Console *console) {
  using namespace Focus;
  CHECK(!window<Settings>());
  console->findChild<QPushButton *>("openSettings")->click();
  auto *panel = window<Settings>();
  CHECK(panel && panel->isVisible() && !console->isVisible());
  auto click = [panel](QString id) {
    auto *button = panel->findChild<QPushButton *>(id);
    CHECK(button && button->isVisible() && button->isEnabled());
    button->click();
    QCoreApplication::processEvents();
  };
  auto text = [panel](QString id, QString value) {
    auto *input = panel->findChild<QLineEdit *>(id);
    CHECK(input && input->isVisible());
    input->setText(value);
    QTest::keyClick(input, Qt::Key_Return);
    QCoreApplication::processEvents();
  };
  auto plugin = [](QString id) -> Plugin * {
    for (auto *w : QApplication::topLevelWidgets())
      if (auto *p = dynamic_cast<Plugin *>(w); p && p->id == id)
        return p;
    return nullptr;
  };
  click("page-6");
  CHECK(panel->findChild<QPushButton *>("checkUpdates")->isVisible());
  auto *automatic = panel->findChild<QPushButton *>("automaticUpdates");
  CHECK(automatic && automatic->isVisible() && automatic->isCheckable());
  auto *updateGroup = panel->findChild<QWidget *>("updateGroup");
  CHECK(updateGroup && updateGroup->isVisible());
  CHECK(updateGroup->findChildren<QLabel *>("versionTag").size() == 8);
  click("release-velocity");
  // Leave room beside a scrolling registry, then reclaim it on a short list.
  auto *updatesArea = panel->findChild<QScrollArea *>();
  auto *updatesBody = updatesArea->widget()->layout();
  auto *updatesBar = updatesArea->verticalScrollBar();
  CHECK(QTest::qWaitFor([&] {
    return updatesBar->maximum() == 0 && updatesBody->contentsMargins().right() == 0;
  }));
  const int minHeight = updateGroup->minimumHeight();
  updateGroup->setMinimumHeight(panel->height());
  CHECK(QTest::qWaitFor([&] {
    return updatesBar->maximum() > 0 && updatesBody->contentsMargins().right() >= 12;
  }));
  updateGroup->setMinimumHeight(minHeight);
  CHECK(QTest::qWaitFor([&] {
    return updatesBar->maximum() == 0 && updatesBody->contentsMargins().right() == 0;
  }));
  click("page-5");
  CHECK(!automatic->isVisible());
  click("theme-rose-pine");
  CHECK(console->appearance().theme->id == "rose-pine");
#ifdef Q_OS_WIN
  // The theme provides its own focus cues. The native focus primitive
  // must not draw a second dotted rectangle, even after a theme change.
  auto checkFocusFrame = [](QWidget *control) {
    CHECK(control);
    QStyleOptionFocusRect option;
    option.initFrom(control);
    option.state |= QStyle::State_HasFocus | QStyle::State_KeyboardFocusChange;
    option.rect = QRect(4, 4, 72, 24);
    QImage blank(80, 32, QImage::Format_ARGB32_Premultiplied);
    blank.fill(Qt::black);
    QImage painted = blank;
    QPainter painter(&painted);
    control->style()->drawPrimitive(QStyle::PE_FrameFocusRect, &option,
                                    &painter, control);
    painter.end();
    CHECK(painted == blank);
  };
  checkFocusFrame(panel->findChild<QPushButton *>("page-5"));
  checkFocusFrame(panel->findChild<QPushButton *>("done"));
  checkFocusFrame(panel->findChild<QSlider *>("settingsOpacity"));
#endif
  auto opacity = [panel](QString id, int value) {
    auto *slider = panel->findChild<QSlider *>(id);
    CHECK(slider && slider->isVisible());
    slider->setValue(value);
  };
  opacity("settingsOpacity", 82);
  opacity("consoleOpacity", 74);
  opacity("widgetOpacity", 55);
  CHECK(console->appearance().settingsOpacity == 82);
  CHECK(console->appearance().consoleOpacity == .74);
  // A newly created HUD must use the current opacity too.
  click("done");
  shortcut(1);
  console->execute("plugin.reload shots");
  console->findChild<QPushButton *>("openSettings")->click();
  CHECK(QTest::qWaitForWindowActive(panel));
  auto *shotsPanel = plugin("shots")->findChild<QWidget *>("panel");
  auto *effect =
      qobject_cast<QGraphicsOpacityEffect *>(shotsPanel->graphicsEffect());
  CHECK(effect && effect->opacity() == .55);
  auto background = panel->grab().toImage().pixelColor(340, 36);
  CHECK(qAbs(background.alphaF() - .82) < .01);
  click("page-1");
  CHECK(panel->findChild<QPushButton *>("motion-competitive")->text() ==
        "Competitive");
  CHECK(panel->findChild<QPushButton *>("motion-balanced")->text() ==
        "Balanced");
  CHECK(panel->findChild<QPushButton *>("motion-quality")->text() ==
        "Quality");
  click("motion-balanced");
  click("page-0");
  click("plugin-demos");
  CHECK(!panel->findChild<QPushButton *>("replayPreview"));
  CHECK(!panel->grab().isNull());
  click("page-1");
  click("motion-competitive");
  click("page-5");
  click("theme-mocha");
  CHECK(console->appearance().theme->id == "mocha");

  click("resetAppearance");
  click("cancel");
  CHECK(console->appearance().theme->id == "mocha");
  click("resetAppearance");
  click("confirm");
  effect = qobject_cast<QGraphicsOpacityEffect *>(shotsPanel->graphicsEffect());
  CHECK(effect && effect->opacity() == .95);
  CHECK(console->appearance().theme->id == "default");
  CHECK(console->appearance().consoleOpacity == .90);
  CHECK(console->appearance().settingsOpacity == 95);
  CHECK(console->appearance().widgetOpacity == 95);

  click("page-0");
  click("plugin-demos");
  CHECK(!plugin("demos"));
  click("choosePlayer");
  CHECK(panel->findChild<QPushButton *>("page-3")->isChecked());
  click("page-0");
  click("page-4");
  CHECK(panel->findChild<QPushButton *>("openLogs"));
  CHECK(!panel->findChild<QPushButton *>("clear-demos"));
  click("dataScope");
  CHECK(!panel->findChild<QPushButton *>("clear-demos")->isEnabled());
  click("page-0");
  CHECK(!panel->findChild<QPushButton *>("replayPreview"));
  QTest::keyClick(panel, Qt::Key_Tab, Qt::ControlModifier);
  click("motion-balanced");
  QTest::keyClick(panel, Qt::Key_Tab, Qt::ControlModifier | Qt::ShiftModifier);
  auto stage = [panel] { return panel->findChild<QWidget *>("widgetPreview"); };
  auto previewLayout = [&] {
    QMap<QString, QRect> bounds;
    auto *content = stage()->parentWidget();
    for (const auto *name : {"title", "togglePlugin", "choosePlayer",
                             "resetOptions", "pluginOverview", "widgetPreview"}) {
      if (auto *control = content->findChild<QWidget *>(name))
        bounds.insert(name, QRect(control->mapTo(content, QPoint()), control->size()));
    }
    return bounds;
  };
  const auto initialLayout = previewLayout();
  const auto previewFrame = stage()->geometry();
  // Effects require a visible parent when the sample events arrive.
  // Exercise them independently of the settings page's initial layout.
  QTemporaryDir previewDir;
  CHECK(previewDir.isValid());
  Api sample;
  sample.state = Feed::sample(87);
  sample.me = sample.state["Players"].toArray().first().toObject();
  sample.player = sample.me["PrimaryId"].toString();
  sample.opponents = {{"Epic|456|0", 3}};
  sample.phase = "live";
  sample.mode = "match";
  Motion previewMotion;
  previewMotion.setProfile("balanced");
  Plugins previews(QDir("plugins"), previewDir.filePath("plugins.json"), sample,
                   previewMotion, {});
  const QMap<QString, QString> animated{{"demos", "combo"},
                                        {"scoreboard", "blue"},
                                        {"shots", "left"},
                                        {"rivals", "count5"},
                                        {"velocity", "goal"}};
  for (auto [id, label] : animated.asKeyValueRange()) {
    click("plugin-" + id);
    if (stage()->geometry() != previewFrame)
      qWarning() << id << "preview layout changed from" << initialLayout
                 << "to" << previewLayout();
    CHECK(stage()->geometry() == previewFrame);
    CHECK(stage()->findChild<QLabel *>(label));
    auto animatedSample =
        previews.makePreview(id, sample, previewMotion, stage());
    auto *field = animatedSample->findChild<QLabel *>(label);
    CHECK(field && field->graphicsEffect() &&
          field->graphicsEffect()->isEnabled());
  }
  click("plugin-session");
  CHECK(stage() && stage()->geometry() == previewFrame && !plugin("session"));
  auto *streak = stage()->findChild<QLabel *>("streak");
  CHECK(streak && streak->text() == "5");
  auto animatedSession =
      previews.makePreview("session", sample, previewMotion, stage());
  auto *impact = dynamic_cast<LabelEffect *>(
      animatedSession->findChild<QLabel *>("streak")->graphicsEffect());
  CHECK(impact && impact->preset == Preset::Bounce && impact->isEnabled());
  CHECK(QTest::qWaitFor([impact] { return !impact->isEnabled(); }, 1500));
  CHECK(!plugin("session"));
  animatedSession.reset();
  QPointer<QWidget> old = stage();
  click("page-1");
  CHECK(!old || !old->isVisible());
  click("page-0");
  auto previewRect = [&] {
    return QRect(stage()->mapTo(panel, QPoint()), stage()->size());
  };
  const auto sessionPreview = previewRect();
  click("togglePlugin");
  auto *session = plugin("session");
  CHECK(session && session->storage.isEmpty() && session->isVisible());
  CHECK(previewRect() == sessionPreview);

  CHECK(panel->findChild<QWidget *>("pluginSummary"));
  click("editVisibility");
  CHECK(panel->findChild<QPushButton *>("pluginVisibility")->isChecked());
  auto visibilityOption = [panel](QString key) {
    auto *control = panel->findChild<QPushButton *>("visibility-" + key);
    CHECK(control && control->isVisible() &&
          !control->accessibleName().isEmpty());
    return control->isChecked();
  };
  for (const auto &key : WidgetVisibility::keys)
    CHECK(visibilityOption(key) ==
          session->visibilityOptions().defaultFor(key));
  auto resetVisible = [panel] {
    return panel->findChild<QPushButton *>("resetVisibility")->isVisible();
  };
  CHECK(!resetVisible());
  auto widgetOpacity = [panel] {
    return panel->findChild<QSlider *>("pluginOpacity")->value();
  };
  CHECK(widgetOpacity() == 95);
  opacity("pluginOpacity", 65);
  CHECK(resetVisible());
  opacity("pluginOpacity", 95);
  CHECK(!resetVisible());
  opacity("pluginOpacity", 65);
  click("visibility-match");
  CHECK(!visibilityOption("match") && !session->isVisible());
  click("visibility-freeplay");
  CHECK(visibilityOption("freeplay") && !session->isVisible());
  CHECK(plugin("session") == session && session->storage.isEmpty());
  click("plugin-shots");
  CHECK(widgetOpacity() == 95);
  CHECK(visibilityOption("match") && !visibilityOption("freeplay"));
  click("plugin-scoreboard");
  CHECK(widgetOpacity() == 100);
  auto *opacitySlider = panel->findChild<QSlider *>("pluginOpacity");
  CHECK(opacitySlider->accessibleDescription().contains("100%"));
  if (auto path = qEnvironmentVariable("TEST_VISIBILITY_PNG"); !path.isEmpty())
    CHECK(panel->grab().save(path));
  click("plugin-session");
  CHECK(!visibilityOption("match") && visibilityOption("freeplay"));
  CHECK(widgetOpacity() == 65);
  click("resetVisibility");
  CHECK(widgetOpacity() == 95 && !resetVisible());
  CHECK(session->isVisible() &&
        session->visibilityOptions().overrides.isEmpty());
  click("plugin-velocity");
  CHECK(!plugin("velocity") && !visibilityOption("postMatch"));
  opacity("pluginOpacity", 73);
  click("visibility-postMatch");
  CHECK(!plugin("velocity") && visibilityOption("postMatch"));
  click("togglePlugin");
  CHECK(plugin("velocity")->visibilityOptions().enabled("postMatch"));
  CHECK(widgetOpacity() == 73);
  opacity("pluginOpacity", 95);
  CHECK(resetVisible());
  click("visibility-postMatch");
  CHECK(!resetVisible());
  CHECK(plugin("velocity")->visibilityOptions().overrides.isEmpty());
  click("togglePlugin");
  click("plugin-session");
  click("pluginOverview");
  CHECK(previewRect() == sessionPreview);

  // Toggling an unrelated plugin must never unmap the live HUD.
  QSignalSpy visibility(session->windowHandle(), &QWindow::visibleChanged);
  for (const auto *id : {"velocity", "scoreboard"}) {
    click(QString("plugin-") + id);
    const auto preview = previewRect();
    click("togglePlugin");
    CHECK(previewRect() == preview);
    click("togglePlugin");
    CHECK(previewRect() == preview);
  }
  CHECK(visibility.isEmpty() && plugin("session") == session &&
        session->isVisible());
  for (const auto *style : {"Pinstripe", "Pit Wall", "Ticket", "Floodlight", "Goal Ribbon"}) {
    const QString choice = QString("option-style-") + style;
    click(choice);
    CHECK(plugin("scoreboard")->settings.value("style") == style);
    CHECK(panel->findChild<QPushButton *>(choice)->isChecked());
    if (auto dir = qEnvironmentVariable("TEST_STYLE_DIR"); !dir.isEmpty())
      CHECK(panel->grab().save(dir + "/panel-" + style + ".png"));
  }
  click("plugin-session");
  auto *slider = panel->findChild<QSlider *>("option-recentGames");
  CHECK(slider && slider->minimum() == 1 && slider->maximum() == 8);
  slider->setValue(4);
  CHECK(session->settings["recentGames"].toInt() == 4);
  CHECK(stage()->findChild<QLabel *>("r4")->text().isEmpty());
  auto *pageScroll = panel->findChild<QScrollArea *>();
  auto *pageBar = pageScroll->verticalScrollBar();
  pageBar->setValue(pageBar->maximum());
  const auto originalRange = pageBar->maximum();
  const auto initialPreview = previewRect();
  auto openPicker = [&](QString key) {
    auto *opener = panel->findChild<QPushButton *>("option-" + key);
    const auto position = opener->mapTo(panel, QPoint());
    QTest::mouseClick(opener, Qt::LeftButton);
    QCoreApplication::processEvents();
    auto *picker = panel->findChild<QWidget *>("picker-" + key);
    CHECK(picker && picker->isVisible());
    auto *viewport = pageScroll->viewport();
    const QRect area(picker->mapTo(viewport, QPoint()), picker->size());
    CHECK(viewport->rect().contains(area));
    CHECK(!area.intersects(
        QRect(opener->mapTo(viewport, QPoint()), opener->size())));
    CHECK(opener->mapTo(panel, QPoint()) == position);
    CHECK(pageBar->maximum() == originalRange &&
          pageBar->value() == originalRange);
    CHECK(previewRect() == initialPreview);
  };
  openPicker("summary");
  QTest::keyClick(panel, Qt::Key_Escape);
  CHECK(panel->isVisible() &&
        !panel->findChild<QWidget *>("picker-summary")->isVisible());
  openPicker("summary");
  click("option-summary-Games played");
  CHECK(stage()->findChild<QLabel *>("rate")->text() == "8");
  CHECK(session->findChild<QLabel *>("rateLabel")->text() == "GAMES");
  openPicker("winColor");
  click("option-winColor#ffdc86");
  CHECK(
      session->findChild<QWidget *>("panel")->styleSheet().contains("#ffdc86"));
  openPicker("winColor");
  auto *hexInput = panel->findChild<QLineEdit *>("option-winColor-hex");
  QTest::mouseClick(hexInput, Qt::LeftButton);
  CHECK(hexInput->isVisible() && pageBar->value() == originalRange);
  text("option-winColor-hex", "#oops");
  CHECK(session->settings["winColor"] == "#ffdc86");
  text("option-winColor-hex", "#abcdef");
  CHECK(session->settings["winColor"] == "#abcdef");
  CHECK(session->storage.isEmpty());
  click("resetOptions");
  click("confirm");
  CHECK(session->settings == session->defaults);
  click("togglePlugin");
  click("plugin-velocity");
  click("togglePlugin");
  const auto velocityPreview = previewRect();
  auto checkUnits = [&](QString choice, QString unit) {
    click("option-units-" + choice);
    CHECK(previewRect() == velocityPreview);
    CHECK(
        panel->findChild<QPushButton *>("option-units-" + choice)->isChecked());
    CHECK(stage()->findChild<QLabel *>("unit")->text() == unit);
    CHECK(plugin("velocity")->findChild<QLabel *>("unit")->text() == unit);
  };
  checkUnits("mph", "MPH");
  checkUnits("km/h", "KM/H");
  click("togglePlugin");
  click("plugin-rivals");
  click("togglePlugin");
  CHECK(plugin("rivals"));
  CHECK(stage()->geometry() == previewFrame);
  auto *bar = panel->findChild<QScrollArea *>()->verticalScrollBar();
  const int barLeft = bar->mapTo(panel, QPoint()).x();
  for (auto *control : {stage(), panel->findChild<QWidget *>("togglePlugin")}) {
    const int right = control->mapTo(panel, QPoint()).x() + control->width();
    CHECK(barLeft - right >= 12);
  }
  const int position = bar->maximum() - 5;
  CHECK(position > 0);
  bar->setValue(position);
  auto *toggle = panel->findChild<QPushButton *>("option-hideSelf");
  CHECK(toggle && toggle->accessibleName() == "Hide myself");
  QTest::mouseClick(toggle, Qt::LeftButton);
  QCoreApplication::processEvents();
  CHECK(plugin("rivals")->settings["hideSelf"].toBool());
  CHECK(bar->value() == position);
  const auto bannerSize = stage()->findChild<QLabel *>("banner")->size();
  click("option-returningOnly");
  CHECK(stage()->geometry() == previewFrame);
  auto *banner = stage()->findChild<QLabel *>("banner");
  auto *lastRow = stage()->findChild<QLabel *>("row2");
  CHECK(banner->size() == bannerSize && lastRow->isVisible());
  CHECK(!stage()->findChild<QLabel *>("row3")->isVisible());
  const int top = banner->mapTo(stage(), QPoint()).y();
  const int bottom = lastRow->mapTo(stage(), QPoint()).y() + lastRow->height();
  CHECK(qAbs(top - (stage()->height() - bottom)) <= 1);
  click("option-returningOnly");
  CHECK(stage()->findChild<QLabel *>("banner")->size() == bannerSize);
  click("option-showNotes");
  CHECK(bar->value() == position);
  CHECK(!plugin("rivals")->settings["showNotes"].toBool());
  click("resetOptions");
  QTest::keyClick(panel, Qt::Key_Escape);
  CHECK(panel->isVisible() &&
        !plugin("rivals")->settings["showNotes"].toBool());
  click("resetOptions");
  click("confirm");
  CHECK(plugin("rivals")->settings["showNotes"].toBool());
  click("page-3");
  click("player-Steam|123|0");
  auto *rivals = plugin("rivals");
  rivals->runCommand("list", {});
  rivals->runCommand("note", "1 test");
  CHECK(rivals->storage.size() == 1);
  click("page-4");
  click("clearHistory");
  click("confirm");
  CHECK(rivals->storage.size() == 1);
  CHECK(panel->findChild<QPushButton *>("reset-plugin.rivals.reset notes")
            ->text() == "Delete notes");
  click("reset-plugin.rivals.reset notes");
  CHECK(panel->findChild<QLabel *>("notice")->text().contains("Déjà Vu"));
  click("cancel");
  CHECK(rivals->storage.size() == 1);
  click("reset-plugin.rivals.reset notes");
  click("confirm");
  CHECK(rivals->storage.isEmpty());
  rivals->runCommand("list", {});
  rivals->runCommand("note", "1 test");
  CHECK(rivals->storage.size() == 1);
  click("page-0");
  click("togglePlugin");
  CHECK(!plugin("rivals"));
  click("page-4");
  click("dataScope");
  click("clear-rivals");
  click("confirm");
  CHECK(!plugin("rivals") &&
        !panel->findChild<QPushButton *>("clear-rivals")->isEnabled());
  click("page-3");
  click("switchPlayer");
  click("clearPlayer");
  click("confirm");
  CHECK(!panel->findChild<QPushButton *>("clearPlayer"));
  click("page-2");
  auto *summary = panel->findChild<QLabel *>("shortcutSummary");
  CHECK(summary);
  shortcutStatus =
      ShortcutStatus::registration("Hyprland 6/6 confirmed", 6, {});
  CHECK(summary->text() == "●  All 6 shortcuts are active");
  shortcutStatus =
      ShortcutStatus::registration("Windows unavailable", 2, {"F2"});
  CHECK(summary->text().contains("F2") && !summary->text().contains("Windows"));
  shortcutStatus = ShortcutStatus::registration("Registered", 1, {});
  CHECK(summary->text() == "●  1 shortcut is active");
  auto *draft = panel->findChild<QLineEdit *>("key-overlay");
  auto *record = panel->findChild<QPushButton *>("record-overlay");
  click("record-overlay");
  QTest::keyClick(record, Qt::Key_X, Qt::ControlModifier);
  CHECK(draft->text() == "Ctrl+X" && !record->isChecked());
  CHECK(!panel->findChild<QPushButton *>("apply-key-overlay"));
  CHECK(assigned[1].text() == "Ctrl+X");
  text("key-overlay", "F3");
  click("record-overlay");
  QTest::keyClick(record, Qt::Key_G);
  CHECK(record->isChecked());
  QTest::keyClick(record, Qt::Key_G, Qt::ControlModifier | Qt::ShiftModifier);
  CHECK(draft->text() == "Ctrl+Shift+G" && !record->isChecked());
  CHECK(assigned[1].text() == "Ctrl+Shift+G");
  click("record-overlay");
  QTest::keyClick(record, Qt::Key_Escape);
  CHECK(panel->isVisible() && !record->isChecked() &&
        draft->text() == "Ctrl+Shift+G");
  click("record-overlay");
  shortcut(1);
  CHECK(panel->isVisible() && draft->text() == "Ctrl+Shift+G");
  click("record-overlay");
  QTest::keyClick(record, Qt::Key_Bar);
  CHECK(draft->text() == "|" && assigned[1].text() == "Pipe");
  click("record-overlay");
  QTest::keyClick(record, Qt::Key_Delete);
  CHECK(draft->text().isEmpty() && assigned[1].key.isEmpty());
  CHECK(draft->placeholderText() == "Disabled");
  text("key-overlay", "F6");
  text("key-overlay", "");
  CHECK(draft->text().isEmpty() && assigned[1].key.isEmpty());
  click("record-overlay");
  QTest::keyClick(record, Qt::Key_F7);
  text("key-console", "F8");
  CHECK(panel->findChild<QLineEdit *>("key-overlay")->text() == "F7");
  CHECK(assigned[0].text() == "F8");
  text("key-overlay", "F8");
  CHECK(assigned[1].text() == "F7" && draft->text() == "F7");
  auto *warning = panel->findChild<QLabel *>("waiting");
  CHECK(warning && warning->text().contains("Toggle console"));
  panel->activateWindow();
  CHECK(QTest::qWaitForWindowActive(panel));
  draft->setFocus();
  draft->selectAll();
  QTest::keyClicks(draft, "f6");
  CHECK(assigned[1].text() == "F7");
  record->setFocus();
  CHECK(assigned[1].text() == "F6" && draft->text() == "F6");
  draft->setFocus();
  draft->selectAll();
  QTest::keyClick(draft, Qt::Key_Backspace);
  CHECK(assigned[1].text() == "F6");
  record->setFocus();
  CHECK(draft->text().isEmpty() && assigned[1].key.isEmpty());
  text("key-overlay", "f7");
  CHECK(assigned[1].text() == "F7" && draft->text() == "F7");
  CHECK(warning->text().isEmpty());
  text("key-overlay", "F8");
  CHECK(assigned[1].text() == "F7" && draft->text() == "F7");
  click("resetKeys");
  gate.update(Window::Passive);
  CHECK(panel->isVisible() && !registered);
  CHECK(!panel->findChild<QPushButton *>("confirm")->isVisible());
  CHECK(panel->findChild<QLineEdit *>("key-overlay") == draft);
  gate.update(Window::Game);
  CHECK(panel->isVisible() && registered);
  click("resetKeys");
  gate.update(Window::Other);
  CHECK(!panel->isVisible() && !registered);
  gate.update(Window::Game);
  CHECK(panel->isVisible() && registered);
  CHECK(!panel->findChild<QPushButton *>("confirm")->isVisible());
  CHECK(assigned[0].text() == "F8");
  click("done");
  gate.update(Window::Other);
  gate.update(Window::Game);
  CHECK(!panel->isVisible());
  shortcut(1);
  auto *input = console->findChild<QLineEdit *>("command");
  input->setText("settings");
  QTest::keyClick(input, Qt::Key_Return);
  CHECK(panel->isVisible() &&
        !panel->findChild<QPushButton *>("confirm")->isVisible());
  CHECK(assigned[0].text() == "F8");
  click("resetKeys");
  click("confirm");
  CHECK(assigned[0].text() == "F2");
  click("page-1");
  click("motion-balanced");
  CHECK(console->findChild<QPushButton *>("profile")->text().startsWith(
      "Balanced"));
  auto *shots = plugin("shots");
  CHECK(shots);
  const auto original = shots->placed;
  if (panel->findChild<QPushButton *>("layout-test"))
    click("layout-test");
  else
    text("layoutName", "test");

  // Reopen without restarting the host or reloading the plugins.
  auto openEditor = [&] {
    if (panel->isVisible())
      click("customize");
    else
      shortcut(3);
    CHECK(QTest::qWaitFor([shots] { return !shots->isVisible(); }));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    auto *editor = window<Editor>();
    CHECK(editor && editor->isVisible());
    QTest::mouseClick(editor, Qt::LeftButton, {}, shots->placed.center());
    return editor;
  };
  auto *editor = openEditor();
  const auto before = shots->placed;
  QTest::keyClick(editor, Qt::Key_R, Qt::ShiftModifier);
  QTest::keyClick(editor, Qt::Key_Right, Qt::ShiftModifier);
  QTest::keyClick(editor, Qt::Key_Plus);
  CHECK(shots->placed == before);
  auto *tools = editor->findChild<QWidget *>("widgetTools");
  const auto draftGeometry = tools->geometry();
  const auto paintsBeforeSave = shots->paints;
  QPointer<Editor> closing = editor;
  editor->finish(true);
  CHECK(closing && closing->isVisible() && shots->isVisible());
  CHECK(QTest::qWaitFor(
      [&closing] { return !closing || !closing->isVisible(); }));
  CHECK(shots->paints > paintsBeforeSave);
  const auto saved = shots->placed;
  CHECK(saved.x() != original.x() && saved.size() != original.size());
  CHECK(shots->isVisible() && shots->geometry() == saved);
  editor = openEditor();
  CHECK(editor->findChild<QWidget *>("widgetTools")->geometry() ==
        draftGeometry);
  QTest::keyClick(editor, Qt::Key_Left);
  closing = editor;
  editor->finish(false);
  CHECK(closing && closing->isVisible());
  CHECK(QTest::qWaitFor(
      [&closing] { return !closing || !closing->isVisible(); }));
  CHECK(shots->geometry() == saved);

  // Moving without resizing should also survive a layout switch.
  editor = openEditor();
  QTest::keyClick(editor, Qt::Key_Right);
  editor->setProfile("quality");
  editor->findChild<QPushButton *>("save")->click();
  const auto moved = saved.translated(1, 0);
  CHECK(shots->geometry() == moved);

  shortcut(1);
  const auto messages = console->findChild<QPlainTextEdit *>("log")->toPlainText();
  CHECK(messages.contains("Layout saved.\n"));
  CHECK(messages.contains("Layout saved. Animation profile set to quality."));
  console->findChild<QPushButton *>("openSettings")->click();
  click("page-1");
  click("layout-default");
  CHECK(shots->geometry() == original);
  click("layout-test");
  CHECK(shots->geometry() == moved);
  CHECK(!panel->findChild<QPushButton *>("deleteLayout-default"));
  click("deleteLayout-test");
  click("cancel");
  CHECK(shots->geometry() == moved);
  click("deleteLayout-test");
  click("confirm");
  CHECK(shots->geometry() == original);
  CHECK(!panel->findChild<QPushButton *>("layout-test"));
  text("layoutName", "extra");
  click("layout-default");
  click("deleteLayout-extra");
  click("confirm");
  CHECK(!panel->findChild<QPushButton *>("layout-extra"));
  CHECK(shots->geometry() == original);
  click("done");
  shortcut(1);
  CHECK(console->isVisible());
}

static void testSnapshotRate() {
  SnapshotRate rate;
  CHECK(rate.description(0).contains("Waiting"));
  for (int frame = 0; frame <= 60; ++frame)
    rate.observe(frame * 1000 / 60);
  CHECK(rate.description(1000) == "60.0 Hz");
  CHECK(rate.description(4000) == "No updates for 3 s");
  rate.observe(4500);
  CHECK(rate.description(4500).contains("Measuring"));
  rate.observe(5500);
  CHECK(rate.description(5500) == "1.0 Hz");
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
    for (int i = 0; i < 78; ++i) {
      CHECK(demo.advance() == (i < 60 && i % 3 == 0));
      CHECK(demo.tick / 301 == match);
    }
  }
}

static void testBingoCard(Launcher *launcher, QWebSocket *game) {
  QWebSocketServer server("Bingo", QWebSocketServer::NonSecureMode);
  if (!server.listen(QHostAddress::LocalHost, 0))
    return;
  auto *panel = launcher->options;
  auto button = [panel](QString id) {
    return panel->findChild<QPushButton *>(id);
  };
  panel->findChild<QLineEdit *>("bingoUrl")
      ->setText(QString("ws://127.0.0.1:%1/v1/ws").arg(server.serverPort()));
  panel->findChild<QLineEdit *>("bingoName")->setText("Alex");
  auto *password = panel->findChild<QLineEdit *>("bingoPassword");
  CHECK(password && password->echoMode() == QLineEdit::Password);
  password->setText("test-bingo-password");
  button("bingo-solo")->click();
  button("bingo-room.playlist-1")->click();
  button("bingo-room.difficulty-challenging")->click();
  QJsonObject claim, opening;
  QWebSocket *peer = nullptr;
  int connections = 0;
  QObject::connect(&server, &QWebSocketServer::newConnection, &server, [&] {
    auto *connection = server.nextPendingConnection();
    peer = connection;
    ++connections;
    QObject::connect(connection, &QWebSocket::textMessageReceived, &server,
                     [&](const QString &text) {
                       auto message =
                           QJsonDocument::fromJson(text.toUtf8()).object();
                       if (message["type"] == "create")
                         opening = message;
                       if (message["type"] == "manual")
                         claim = message;
                     });
    connection->setParent(&server);
  });
  button("createBingo")->click();
  CHECK(QTest::qWaitFor([&] { return !opening.isEmpty(); }, 1500));
  CHECK(opening["password"] == "test-bingo-password");
  CHECK(opening["teamSize"] == 1 && opening["difficulty"] == "challenging");
  auto send = [&](QJsonObject message) {
    peer->sendTextMessage(QString::fromUtf8(
        QJsonDocument(message).toJson(QJsonDocument::Compact)));
  };
  send({{"type", "session"},
        {"seq", 0},
        {"id", 0},
        {"code", "ABC234"},
        {"token", "test"}});
  QJsonArray card, progress;
  for (int i = 0; i < 25; ++i) {
    const bool manual = i % 4 == 0 && i != 12;
    const QString stat = i == 12 ? "free" : manual ? "manual" : "goals";
    card.append(QJsonObject{{"label", "Wall goal"},
                            {"stat", stat},
                            {"target", manual || i == 12 ? 1 : i + 1}});
    progress.append(i == 12 || i == 0 ? 1 : i < 4 ? i + 1 : 0);
  }
  auto update = [&](bool finished) {
    QJsonObject me{{"id", 0},
                   {"name", "Alex"},
                   {"manual", finished ? 2 : 1},
                   {"automatic", 3},
                   {"wins", finished ? 1 : 0},
                   {"connected", true},
                   {"claims", QJsonArray{0}},
                   {"progress", progress}};
    send({{"type", "state"},
          {"code", "ABC234"},
          {"mode", "solo"},
          {"round", 1},
          {"teamSize", 1},
          {"difficulty", "challenging"},
          {"result",
           finished ? QJsonValue(QJsonObject{{"elapsedSeconds", 247},
                                             {"matches", 2},
                                             {"winningTiles", QJsonArray{4}}})
                    : QJsonValue(QJsonValue::Null)},
          {"players", QJsonArray{me}},
          {"winner",
           finished ? QJsonValue("Alex") : QJsonValue(QJsonValue::Null)},
          {"card", card},
          {"owners", QJsonObject{}}});
  };
  send({{"type", "state"},
        {"code", "ABC234"},
        {"mode", "versus"},
        {"players", QJsonArray{QJsonObject{{"name", "Alex"}}}},
        {"card", QJsonArray{}}});
  CHECK(
      QTest::qWaitFor([&] { return button("copyBingo")->isVisible(); }, 1500));
  for (auto *label : panel->findChildren<QLabel *>()) {
    CHECK(!label->text().contains("ABC234"));
    CHECK(!label->toolTip().contains("127.0.0.1"));
  }
  auto *lobby = panel->findChild<QFrame *>("bingoLobby");
  CHECK(lobby && lobby->isVisible() && !button("startBingo")->isEnabled());
  auto *count = lobby->findChild<QLabel *>("overviewEyebrow");
  CHECK(count->text() == "1 OF 2 BINGO PLAYERS");
  auto lobbyState = [&](QString mode, QJsonArray players) {
    send({{"type", "state"},
          {"code", "ABC234"},
          {"mode", mode},
          {"teamSize", 2},
          {"difficulty", "casual"},
          {"players", players},
          {"card", QJsonArray{}}});
  };
  QJsonArray members{QJsonObject{{"name", "Alex"}, {"connected", true}},
                     QJsonObject{{"name", "Player 2"}, {"connected", true}}};
  lobbyState("versus", members);
  CHECK(QTest::qWaitFor([&] { return button("startBingo")->isEnabled(); }));
  CHECK(count->text() == "2 OF 2 BINGO PLAYERS");
  auto captureLobby = [&](QString file) {
    const auto dir = qEnvironmentVariable("TEST_BINGO_LOBBY_DIR");
    if (dir.isEmpty())
      return;
    const auto previous = launcher->size();
    for (auto size : {QSize(936, 660), QSize(1280, 800), QSize(1920, 1080)}) {
      launcher->resize(size);
      QCoreApplication::processEvents();
      CHECK(launcher->grab().save(dir + "/" + file +
                                  QString::number(launcher->width()) + ".png"));
    }
    launcher->resize(previous);
  };
  captureLobby("versus");
  lobbyState("coop", members);
  CHECK(
      QTest::qWaitFor([&] { return count->text() == "2 OF 3 BINGO PLAYERS"; }));
  CHECK(button("startBingo")->isEnabled());
  captureLobby("coop");
  members.append(
      QJsonObject{{"name", "Another long player name"}, {"connected", false}});
  lobbyState("coop", members);
  CHECK(
      QTest::qWaitFor([&] { return count->text() == "3 OF 3 BINGO PLAYERS"; }));
  captureLobby("offline");
  auto *stage = panel->findChild<QWidget *>("bingoCard");
  auto *info = panel->findChild<QFrame *>("bingoInfo");
  QJsonArray duelCard = card, start;
  for (int i = 0; i < 25; ++i)
    start.append(i == 12 ? 1 : 0);
  duelCard[23] = card.at(0);
  auto play = [&](QString name, bool claimed) {
    auto other = start;
    other[23] = int(claimed);
    auto left = QJsonObject{{"name", "Alex"},
                            {"id", 0},
                            {"connected", true},
                            {"progress", start},
                            {"wins", 1}};
    auto right = QJsonObject{{"name", name},
                             {"id", 1},
                             {"connected", true},
                             {"progress", other},
                             {"wins", 0}};
    send({{"type", "state"},
          {"code", "ABC234"},
          {"mode", "versus"},
          {"round", 2},
          {"teamSize", 2},
          {"difficulty", "casual"},
          {"canCorrect", true},
          {"players", QJsonArray{left, right}},
          {"card", duelCard},
          {"owners", QJsonObject{}}});
  };
  play("Player 2", false);
  CHECK(
      QTest::qWaitFor([&] { return stage->isVisible() && info->isVisible(); }));
  CHECK(!button("copyBingo")->isVisible());
  CHECK(info->findChild<QLabel *>("bingoGame")->text() == "Game 2");
  play("Player 2", true);
  CHECK(QTest::qWaitFor(
      [&] { return stage->findChild<QLabel *>("claimTitle")->isVisible(); }));
  captureLobby("active");
  auto *alerts = button("bingoClaimAlerts");
  CHECK(alerts && alerts->isVisible() && alerts->isChecked());
  alerts->click();
  CHECK(!stage->findChild<QLabel *>("claimTitle")->isVisible());
  CHECK(stage->findChild<QLabel *>("markRival3_5")->isVisible());
  captureLobby("quiet");
  const auto before = launcher->size();
  launcher->resize(1280, 800);
  QCoreApplication::processEvents();
  CHECK(info->x() >= stage->x() + stage->width());
  auto *late = stage->findChild<QLabel *>("cell23");
  QEnterEvent enter({1, 1}, {1, 1}, late->mapToGlobal(QPoint(1, 1)));
  QApplication::sendEvent(late, &enter);
  CHECK(info->findChild<QLabel *>("overviewEyebrow")->text() ==
        "SQUARE DETAILS");
  QEvent leave(QEvent::Leave);
  QApplication::sendEvent(late, &leave);
  launcher->resize(before);
  alerts->click();
  update(false);
  auto *tile = stage->findChild<QLabel *>("cell4");
  CHECK(QTest::qWaitFor(
      [&] {
        return tile->isVisible() && tile->property("state") == "claimPoint";
      },
      1500));
  CHECK(!lobby->isVisible());
  // A fresh connection in the menu has not sent MatchDestroyed yet.
  Plugin *hud = nullptr;
  Console *console = nullptr;
  for (auto *w : QApplication::allWidgets()) {
    if (auto *p = dynamic_cast<Plugin *>(w);
        p && p->isWindow() && p->id == "bingo")
      hud = p;
    if (auto *c = dynamic_cast<Console *>(w))
      console = c;
  }
  CHECK(hud && console);
  auto clickable = [&] {
    return hud->isVisible() &&
           !hud->windowFlags().testFlag(Qt::WindowTransparentForInput);
  };
  CHECK(QTest::qWaitFor(clickable));
  console->toggle(false);
  CHECK(QTest::qWaitFor([&] { return !clickable(); }));
  console->dismiss();
  CHECK(QTest::qWaitFor(clickable));
  game->sendTextMessage(
      R"({"Event":"MatchCreated","Data":{"MatchGuid":"bingo"}})");
  CHECK(QTest::qWaitFor([&] { return !clickable(); }));
  game->sendTextMessage(
      R"({"Event":"MatchInitialized","Data":{"MatchGuid":"bingo"}})");
  game->sendTextMessage(
      R"({"Event":"RoundStarted","Data":{"MatchGuid":"bingo"}})");
  game->sendTextMessage(
      R"({"Event":"UpdateState","Data":{"MatchGuid":"bingo","Game":{"PlaylistId":13,"TimeSeconds":234},"Players":[{"Name":"Alex","TeamNum":0,"PrimaryId":"Steam|123|0"}]}})");
  CHECK(QTest::qWaitFor([&] { return hud->isVisible() && !clickable(); }));
  auto *clicks = button("bingoConsoleClicks");
  CHECK(clicks && !clicks->isChecked());
  console->toggle(false);
  QCoreApplication::processEvents();
  CHECK(!clickable());
  clicks->click();
  CHECK(QTest::qWaitFor(clickable));
  // Exercise the shared input surface even on the offscreen Qt backend.
  {
    PanelSurface surface;
    surface.resize(400, 320);
    QWidget cover(&surface);
    cover.setGeometry(0, 0, 100, 100);
    surface.show();
    auto *target = hud->findChild<QLabel *>("cell16");
    CHECK(target);
    int hits = 0;
    surface.hudTarget = [&](QPoint) {
      ++hits;
      return target;
    };
    QTest::mouseClick(&surface, Qt::LeftButton, {}, {40, 40});
    CHECK(hits == 0);
    QTest::mouseClick(&surface, Qt::LeftButton, {}, {140, 140});
    CHECK(QTest::qWaitFor([&] { return claim["index"] == 16; }, 1500));
    send({{"type", "ack"}, {"seq", 1}});
    claim = {};
  }
  console->dismiss();
  CHECK(QTest::qWaitFor([&] { return !clickable(); }));
  console->toggle(false);
  CHECK(QTest::qWaitFor(clickable));
  clicks->click();
  CHECK(QTest::qWaitFor([&] { return !clickable(); }));
  console->dismiss();
  game->sendTextMessage(
      R"({"Event":"MatchDestroyed","Data":{"MatchGuid":"bingo"}})");
  CHECK(QTest::qWaitFor(clickable));
  auto *square = hud->findChild<QLabel *>("cell8");
  CHECK(square &&
        hud->childAt(square->mapTo(hud, square->rect().center())) == square);
  QTest::mouseClick(square, Qt::LeftButton);
  CHECK(QTest::qWaitFor([&] { return claim["index"] == 8; }, 1500));
  CHECK(claim["checked"].toBool());
  send({{"type", "ack"}, {"seq", 2}});
  claim = {};
  auto *area = panel->findChild<QScrollArea *>();
  area->ensureWidgetVisible(tile);
  auto *hit = launcher->childAt(tile->mapTo(launcher, tile->rect().center()));
  CHECK(hit == tile && hit->cursor().shape() == Qt::PointingHandCursor);

  QTest::mouseClick(hit, Qt::LeftButton);
  CHECK(QTest::qWaitFor([&] { return !claim.isEmpty(); }, 1500));
  CHECK(claim["type"] == "manual" && claim["index"] == 4 &&
        claim["checked"].toBool());
  send({{"type", "ack"}, {"seq", 3}});
  progress[4] = 1;
  update(true);
  CHECK(
      QTest::qWaitFor([&] { return button("bingoAgain")->isVisible(); }, 1500));
  CHECK(!stage->isVisible());
  button("bingoReview")->click();
  CHECK(stage->isVisible() && tile->cursor().shape() == Qt::ArrowCursor);
  button("bingoReview")->click();
  CHECK(!stage->isVisible());
  auto *summary = panel->findChild<QFrame *>("bingoResult");
  CHECK(summary && summary->isVisible());
  CHECK(
      summary->findChild<QLabel *>("stepTitle")->text().contains("Wall goal"));
  if (auto path = qEnvironmentVariable("TEST_BINGO_RESULT"); !path.isEmpty()) {
    QTest::qWait(900);
    CHECK(area->verticalScrollBar()->value() == 0);
    CHECK(launcher->grab().save(path));
  }
  // A competitive loss keeps both players' contributions visible.
  update(false);
  CHECK(QTest::qWaitFor([&] { return stage->isVisible(); }, 1500));
  auto mine = progress;
  mine[4] = 0;
  QJsonObject alex{{"connected", true}, {"id", 0},     {"name", "Alex"},
                   {"progress", mine},  {"manual", 1}, {"automatic", 3},
                   {"wins", 1}};
  QJsonObject nova{{"connected", true}, {"id", 1},
                   {"name", "Nova"},    {"progress", progress},
                   {"manual", 2},       {"automatic", 3},
                   {"wins", 2}};
  send({{"type", "state"},
        {"code", "ABC234"},
        {"mode", "versus"},
        {"round", 3},
        {"teamSize", 2},
        {"difficulty", "standard"},
        {"winner", "Nova"},
        {"rematchBy", -1},
        {"players", QJsonArray{alex, nova}},
        {"card", card},
        {"owners", QJsonObject{}},
        {"result", QJsonObject{{"elapsedSeconds", 353},
                               {"matches", 2},
                               {"winningTiles", QJsonArray{4}}}}});
  CHECK(QTest::qWaitFor(
      [&] {
        return summary->isVisible() &&
               button("bingoAgain")->text() == "Rematch";
      },
      1500));
  if (auto path = qEnvironmentVariable("TEST_BINGO_LOSS"); !path.isEmpty()) {
    QTest::qWait(600);
    CHECK(launcher->grab().save(path));
  }
  update(false);
  CHECK(QTest::qWaitFor([&] { return stage->isVisible(); }, 1500));
  update(true);
  CHECK(QTest::qWaitFor(
      [&] {
        return summary->isVisible() &&
               button("bingoAgain")->text() == "Play again";
      },
      1500));
  button("bingoAgain")->click();
  CHECK(QTest::qWaitFor([&] { return connections == 2; }, 1500));
  button("leaveBingo")->click();
  // Starting a game saves the connection even without clicking Done first.
  button("plugin-bingo")->click();
  auto *savedPassword = panel->findChild<QLineEdit *>("bingoPassword");
  CHECK(savedPassword && savedPassword->text() == "test-bingo-password");
  button("editBingo")->click();
  savedPassword->clear();
  button("editBingo")->click();
  button("plugin-bingo")->click();
  CHECK(panel->findChild<QLineEdit *>("bingoPassword")->text().isEmpty());
}

static void testUpdates(Launcher *launcher) {
  QTemporaryDir temp;
  Api api;
  Motion motion;
  Plugins plugins(QDir("plugins"), temp.filePath("config.json"), api, motion,
                  {}, temp.filePath("store"));
  Updates updates(plugins);
  updates.lastCheck = QDateTime::currentDateTime();
  updates.app.version = qApp->applicationVersion();
  updates.app.repository = "s1gh/RLOverlay";
  Release velocity;
  velocity.id = "velocity";
  velocity.notes = "- Updated speed display";
  velocity.version = "1.0.2";
  velocity.repository = updates.app.repository;
  if (!velocity.newerThan(plugins.catalog().value(velocity.id).version))
    velocity.version = "999.0.0";
  updates.registry.insert(velocity.id, velocity);

  // Render deterministic responses in the real launcher without starting
  // transfers.
  auto *area = launcher->options->findChild<QScrollArea *>();
  auto *original = area->takeWidget();
  QString requested, selection;
  auto render = [&] {
    auto *page = new QWidget;
    auto *body = new QVBoxLayout(page);
    body->setContentsMargins(0, 20, 0, 20);
    SettingsControls::updateContent(
        body, updates, plugins, *window<Console>()->appearance().theme,
        [&](Release r) { requested = r.id; }, selection);
    body->addStretch();
    area->setWidget(page);
    page->show();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
    return page;
  };
  auto *page = render();
  CHECK(page->findChild<QPushButton *>("update-velocity"));
  CHECK(page->findChild<QPushButton *>("source-velocity"));
  CHECK(std::ranges::any_of(
      page->findChildren<QLabel *>("hint"), [](QLabel *item) {
        return item->isVisible() && item->text() == "Updated speed display";
      }));
  CHECK(area->horizontalScrollBar()->maximum() == 0);
  if (auto path = qEnvironmentVariable("TEST_UPDATES_PNG"); !path.isEmpty())
    CHECK(launcher->grab().save(path));
  auto *appRow = page->findChild<QPushButton *>("release-@app");
  auto *pluginRow = page->findChild<QPushButton *>("release-velocity");
  CHECK(pluginRow && pluginRow->isChecked() && appRow);
  appRow->click();
  CHECK(!page->findChild<QPushButton *>("update-velocity")->isVisible());
  CHECK(page->findChild<QPushButton *>("appReleases")->isVisible());
  pluginRow->click();
  CHECK(page->findChild<QPushButton *>("update-velocity")->isVisible());
  updates.action = velocity;
  updates.actionIssue = "Checksum mismatch";
  Release optional = velocity;
  optional.id = "starter";
  updates.registry.insert(optional.id, optional);
  page = render();
  CHECK(page->findChild<QLabel *>("updateIssue")->text() ==
        updates.actionIssue);
  CHECK(page->findChild<QLabel *>("updateSummary")->text() ==
        "One update available");
  page->findChild<QPushButton *>("update-starter")->click();
  CHECK(requested == optional.id);
  updates.action = {};
  updates.actionIssue.clear();
  for (int i = 0; i < 12; ++i) {
    optional.id = "example-" + QString::number(i);
    updates.registry.insert(optional.id, optional);
  }
  page = render();
  CHECK(area->verticalScrollBar()->maximum() > 0);
  CHECK(area->horizontalScrollBar()->maximum() == 0);
  updates.checking = true;
  CHECK(updates.count() == 0);
  page = render();
  CHECK(!page->findChild<QPushButton *>("update-velocity"));
  CHECK(!page->findChild<QWidget *>("availableReleases"));
  updates.checking = false;
  updates.registry.clear();
  selection.clear();
  const auto current = updates.app.version;
  updates.app.version = "9999.0.0";
  page = render();
  CHECK(page->findChild<QPushButton *>("applyUpdate")->isVisible());
  CHECK(area->horizontalScrollBar()->maximum() == 0);
  updates.app.version = current;
  page = render();
  CHECK(!page->findChild<QPushButton *>("applyUpdate"));
  CHECK(page->findChild<QPushButton *>("appReleases")->isVisible());
  if (const auto dir = qEnvironmentVariable("TEST_ACCOUNT_DIR");
      !dir.isEmpty()) {
    const auto previous = launcher->size();
    for (auto size : {previous, QSize(1280, 800), QSize(2520, 1220)}) {
      launcher->resize(size);
      QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
      CHECK(launcher->grab().save(
          dir + QString("/checked-%1.png").arg(size.width())));
    }
    launcher->resize(previous);
  }
  area->setWidget(original);
  original->show();
}

void Focus::watch(QObject &owner, Gate &gate) {
  if (qEnvironmentVariableIsSet("TEST_ONBOARDING")) {
    auto *launcher = window<Launcher>();
    CHECK(launcher && !registered && !qApp->arguments().contains("--setup"));
    // The first connection attempt hasn't started. Don't expose Home or
    // build the offline form before we know which setup view to display.
    CHECK(!launcher->isVisible());
    CHECK(launcher->findChild<QPushButton *>("page-3")->isChecked());
    CHECK(!launcher->findChild<QWidget *>("gameSetup"));
    QTimer::singleShot(0, launcher, [launcher] {
      CHECK(
          QTest::qWaitFor([launcher] { return launcher->isVisible(); }, 1000));
      // Qt dispatches window shortcuts only after the first activation event.
      CHECK(QTest::qWaitForWindowActive(launcher));
      auto *player = launcher->findChild<QPushButton *>("page-3");
      CHECK(player->isChecked() && launcher->focusWidget() == player);
      CHECK(!launcher->findChild<QWidget *>("dashboard")->isVisible());
      CHECK(launcher->findChild<QWidget *>("gameSetup")->isVisible());
      CHECK(launcher->findChild<QLineEdit *>("webPort")->text() == "49211");
      CHECK(launcher->findChild<QLabel *>("setupField"));
      QTest::keyClick(player, Qt::Key_Tab, Qt::ControlModifier);
      auto *data = launcher->findChild<QPushButton *>("page-4");
      CHECK(data->isChecked());
      CHECK(launcher->focusWidget() == data);
      launcher->options->openHome();
      CHECK(launcher->focusWidget() ==
            launcher->findChild<QPushButton *>("page-7"));
      CHECK(launcher->findChild<QWidget *>("dashboard")->isVisible());
      qApp->quit();
    });
    return;
  }
  if (qEnvironmentVariableIsSet("TEST_LAUNCHER")) {
    auto *launcher = window<Launcher>();
    CHECK(launcher && launcher->isVisible() && !registered);
    CHECK(launcher->findChild<QPushButton *>("page-3")->isChecked());
    CHECK(launcher->findChild<QWidget *>("gameSetup")->isVisible());
    launcher->options->openHome();
    const auto initialSize = QSize(1280, 800).boundedTo(
        launcher->screen()->availableGeometry().size() - QSize(20, 50));
    CHECK(launcher->minimumSize() == initialSize);
    launcher->resize(initialSize - QSize(100, 100));
    CHECK(launcher->size() == initialSize);
    CHECK(launcher->windowFlags().testFlag(Qt::WindowMaximizeButtonHint));
    CHECK(!launcher->windowIcon().pixmap(32).isNull());
    const auto hasText = [launcher](const QString &id, const QString &value) {
      auto *label = launcher->findChild<QLabel *>(id);
      return label && label->text().contains(value);
    };
    CHECK(hasText("status", "Connecting"));
    auto *badge = launcher->findChild<QPushButton *>("port");
    CHECK(badge && badge->text().contains("49124"));
    auto *card = launcher->findChild<QWidget *>("connection");
    CHECK(card && card->toolTip().isEmpty());
    for (auto *label : card->findChildren<QLabel *>()) {
      CHECK(!label->text().contains("Attempt"));
      CHECK(!label->text().contains("elapsed"));
    }
    auto *dot = card->findChild<QWidget *>("connectionDot");
    CHECK(dot && dot->toolTip().contains("Attempt"));
    auto *pulse = dot->findChild<QTimeLine *>();
    const bool motion = !qApp->arguments().contains("--no-motion");
    CHECK(pulse && (pulse->state() == QTimeLine::Running) == motion);
    if (motion) {
      pulse->setCurrentTime(0);
      const auto first = dot->grab().toImage();
      pulse->setCurrentTime(pulse->duration() / 2);
      CHECK(first != dot->grab().toImage());
    }
    auto *key = launcher->findChild<QLabel *>("consoleKey");
    CHECK(key && key->width() >= key->fontMetrics().horizontalAdvance(key->text()) + 16);
    QCoreApplication::processEvents();
    CHECK(card->height() >= initialSize.height() / 3);
    if (auto path = qEnvironmentVariable("TEST_LAUNCHER_PNG"); !path.isEmpty())
      CHECK(launcher->grab().save(path));
    auto *home = launcher->findChild<QWidget *>("dashboard");
    CHECK(home && home->isVisible());
    auto *preview = home->findChild<QWidget *>("hudPreview");
    CHECK(preview && preview->isVisible() && preview->width() > 100);
    CHECK(preview->accessibleDescription().contains("Scoreboard"));
    if (auto path = qEnvironmentVariable("TEST_HUD_HOME"); !path.isEmpty()) {
      launcher->resize(1280, 800);
      QCoreApplication::processEvents();
      CHECK(launcher->grab().save(path));
      launcher->resize(initialSize);
      QCoreApplication::processEvents();
    }
    auto *input = home->findChild<QLineEdit *>("homePort");
    auto *savePort = home->findChild<QPushButton *>("savePort");
    auto *cancelPort = home->findChild<QPushButton *>("cancelPort");
    CHECK(input && savePort && cancelPort && !input->isVisible());
    badge->click();
    QCoreApplication::processEvents();
    CHECK(input->isVisible() && input->selectedText() == "49124");
    if (auto path = qEnvironmentVariable("TEST_PORT_PNG"); !path.isEmpty())
      CHECK(launcher->grab().save(path));
    for (auto value : {"", "0", "65536", "-1", "49abc", "491240"}) {
      input->setText(value);
      CHECK(!savePort->isEnabled());
      QTest::keyClick(input, Qt::Key_Return);
      CHECK(input->isVisible());
    }
    input->setText("65535");
    CHECK(savePort->isEnabled());
    launcher->connectionChanged();
    CHECK(input->text() == "65535");
    cancelPort->click();
    CHECK(badge->isVisible() && badge->text().contains("49124"));
    badge->click();
    CHECK(input->text() == "49124");
    input->setText("1");
    CHECK(savePort->isEnabled());
    QTest::keyClick(input, Qt::Key_Escape);
    CHECK(badge->isVisible() && badge->text().contains("49124"));
    const auto args = qApp->arguments();
    const int layoutArg = args.indexOf("--layout-file");
    CHECK(layoutArg >= 0);
    const auto prefs = QFileInfo(args.at(layoutArg + 1)).absolutePath() + "/game.json";
    badge->click();
    input->setText("49211");
    QTest::keyClick(input, Qt::Key_Return);
    CHECK(badge->isVisible() && badge->text().contains("49211"));
    CHECK(GameSetup::load(prefs).port == 49211);
    badge->click();
    input->setText("49124");
    savePort->click();
    CHECK(GameSetup::load(prefs).port == 49124);
    badge->click();
    input->setText("49213");
    auto *manage = launcher->findChild<QPushButton *>("settingsButton");
    CHECK(manage);
    manage->click();
    CHECK(!badge->isChecked());
    CHECK(pulse->state() == QTimeLine::NotRunning);
    auto *options = launcher->options;
    CHECK(options && options->isVisible() && options->window() == launcher);
    CHECK(options->size() == initialSize);
    CHECK(!home->isVisible() && !gate.active);
    CHECK(options->findChild<QWidget *>("pluginLibrary"));
    options->openHome();
    home->findChild<QPushButton *>("editLayout")->click();
    QCoreApplication::processEvents();
    auto *map = options->findChild<QWidget *>("presetMap");
    CHECK(map && map->isVisible() && map->width() > 240);
    CHECK(map->accessibleDescription().contains("Scoreboard"));
    CHECK(map->toolTip().isEmpty());
    auto *caption = options->findChild<QWidget *>("presetDisplay");
    CHECK(caption && qAbs(caption->geometry().center().x() -
                          map->geometry().center().x()) <= 1);
    for (auto *name : map->parentWidget()->findChildren<QLabel *>("hint"))
      if (name->text() == "Scoreboard" || name->text() == "Shot Tracker")
        CHECK(name->toolTip().isEmpty());
    CHECK(options->findChild<QWidget *>("activePreset"));
    if (auto path = qEnvironmentVariable("TEST_HUD_PNG"); !path.isEmpty())
      CHECK(launcher->grab().save(path));
    options->openPlugins();
    auto *player = launcher->findChild<QPushButton *>("page-3");
    CHECK(player && player->text() == "Player setup");
    player->click();
    QCoreApplication::processEvents();
    auto *form = options->findChild<QWidget *>("gameSetup");
    auto *toggleConnection =
        options->findChild<QPushButton *>("editConnection");
    CHECK(form && form->isVisible() && toggleConnection);
    CHECK(hasText("title", "Connect to Rocket League"));
    if (auto path = qEnvironmentVariable("TEST_SETUP_PNG"); !path.isEmpty())
      CHECK(launcher->grab().save(path));
    for (auto size : {QSize(1920, 1080), initialSize}) {
      launcher->resize(size);
      QCoreApplication::processEvents();
      auto *column = options->findChild<QWidget *>("setupSteps");
      auto *field = options->findChild<QLabel *>("setupField");
      CHECK(column && field && column->isAncestorOf(form));
      CHECK(field->isVisible() == (options->width() >= 1180));
      CHECK(column->width() <= 660);
      if (field->isVisible()) {
        CHECK(column->geometry().right() < field->x());
        if (auto path = qEnvironmentVariable("TEST_SETUP_WIDE_PNG"); !path.isEmpty())
          CHECK(launcher->grab().save(path));
      }
    }
    CHECK(options->findChild<QPushButton *>("browseConfig"));
    auto *port = options->findChild<QLineEdit *>("webPort");
    auto *save = options->findChild<QPushButton *>("saveConnection");
    CHECK(!port->isVisible() && !save->isVisible());
    toggleConnection->click();
    CHECK(port->isVisible() && !save->isVisible());
    port->setText("49212");
    CHECK(save->isVisible());
    toggleConnection->click();
    CHECK(form->isVisible() && !port->isVisible());
    toggleConnection->click();
    CHECK(port->isVisible() && port->text() == "49212");
    save->click();
    CHECK(badge->text().contains("49212"));
    port->setText("49124");
    save->click();
    options->findChild<QPushButton *>("page-0")->click();
    CHECK(options->findChild<QPushButton *>("plugin-scoreboard"));
    auto *library = options->findChild<QWidget *>("pluginLibrary");
    CHECK(library && options->findChild<QPushButton *>("installPlugin"));
    CHECK(options->findChild<QPushButton *>("browseUpdates"));
    auto *toggle = options->findChild<QPushButton *>("togglePlugin");
    auto *inspector = options->findChild<QWidget *>("pluginInspector");
    CHECK(toggle && toggle->isCheckable() && inspector && inspector->isAncestorOf(toggle));
    auto *description = library->findChild<QLabel *>("pluginDescription");
    CHECK(description && description->isVisible() == (library->width() >= 340));
    auto *area = options->findChild<QScrollArea *>();
    for (auto size : {QSize(1746, 956), QSize(2530, 1384), initialSize}) {
      launcher->resize(size);
      QCoreApplication::processEvents();
      CHECK(description->isVisible() == (library->width() >= 340));
      CHECK(library->geometry().right() < inspector->geometry().left());
      CHECK(library->y() == inspector->y());
      CHECK(area->horizontalScrollBar()->maximum() == 0);
    }
    if (auto path = qEnvironmentVariable("TEST_PLUGINS_PNG"); !path.isEmpty()) {
      QCoreApplication::processEvents();
      CHECK(launcher->grab().save(path));
    }
    // Plugin-specific controls must never move or restyle the shared header.
    const auto dir = qEnvironmentVariable("TEST_ACCOUNT_DIR");
    for (auto size : {QSize(1746, 956), QSize(1280, 800), initialSize}) {
      launcher->resize(size);
      QList<QPoint> reference;
      for (auto id : {"scoreboard", "@chat", "session", "velocity", "demos",
                      "shots", "rivals", "bingo"}) {
        options->findChild<QPushButton *>("plugin-" + QString(id))->click();
        QCoreApplication::processEvents();
        auto *panel = options->findChild<QWidget *>("pluginInspector");
        auto *header = panel->findChild<QWidget *>("pluginHeader");
        auto *icon = header->findChild<QLabel *>("pluginMark");
        auto *name = header->findChild<QLabel *>("pluginName");
        auto *about = header->findChild<QLabel *>("pluginAbout");
        auto *enable = header->findChild<QPushButton *>();
        auto *tab = panel->findChild<QPushButton *>("pluginOverview");
        CHECK(icon && icon->size() == QSize(48, 48));
        CHECK(name && name->font().pixelSize() == 22 && !name->text().isEmpty());
        CHECK(about && about->font().pixelSize() == 14 && !about->text().isEmpty());
        CHECK(enable && tab && tab->isChecked());
        QList<QPoint> positions;
        for (QWidget *part : QList<QWidget *>{icon, name, about, enable, tab})
          positions.append(part->mapTo(panel, QPoint()));
        if (reference.isEmpty())
          reference = positions;
        CHECK(positions == reference);
        CHECK(area->horizontalScrollBar()->maximum() == 0);
        if (size == QSize(1280, 800) && QString(id) == "@chat") {
          CHECK(area->verticalScrollBar()->maximum() == 0);
          if (!dir.isEmpty())
            CHECK(launcher->grab().save(dir + "/chat-minimum.png"));
        }
        if (!dir.isEmpty() && size == QSize(1746, 956))
          CHECK(launcher->grab().save(dir + "/inspector-" + id + ".png"));
      }
    }
    auto *enableBingo = options->findChild<QPushButton *>("togglePlugin");
    if (!enableBingo->isChecked())
      enableBingo->click();
    const auto visibleText = [options](const QString &text) {
      for (auto *label : options->findChildren<QLabel *>())
        if (label->isVisible() && label->text().contains(text))
          return true;
      return false;
    };
    CHECK(visibleText("Play solo, share a card"));
    options->findChild<QPushButton *>("pluginVisibility")->click();
    CHECK(visibleText("Play solo, share a card"));
    options->findChild<QPushButton *>("pluginOverview")->click();
    CHECK(options->findChild<QLineEdit *>("bingoUrl"));
    CHECK(options->findChild<QPushButton *>("joinBingo"));
    auto *coop = options->findChild<QPushButton *>("bingo-coop");
    auto *versus = options->findChild<QPushButton *>("bingo-versus");
    auto *lockout = options->findChild<QPushButton *>("bingo-lockout");
    auto *create = options->findChild<QPushButton *>("createBingo");
    CHECK(coop && versus && lockout && create && coop->isChecked());
    auto *solo = options->findChild<QPushButton *>("bingo-solo");
    CHECK(solo);
    solo->click();
    CHECK(solo->isChecked() && create->text() == "Start solo");
    auto *codeField = options->findChild<QLineEdit *>("bingoCode");
    auto *joinButton = options->findChild<QPushButton *>("joinBingo");
    CHECK(codeField->echoMode() == QLineEdit::Password);
    CHECK(options->findChild<QLineEdit *>("bingoUrl")->echoMode() ==
          QLineEdit::Password);
    CHECK(!codeField->isVisible() && !joinButton->isVisible());
    auto capture = [=](const char *key) {
      if (auto path = qEnvironmentVariable(key); !path.isEmpty()) {
        auto size = launcher->size();
        launcher->resize(1280, 800);
        QCoreApplication::processEvents();
        CHECK(launcher->grab().save(path));
        launcher->resize(size);
        QCoreApplication::processEvents();
      }
    };
    auto *editBingo = options->findChild<QPushButton *>("editBingo");
    if (!editBingo->isChecked())
      editBingo->click();
    capture("TEST_BINGO_FIELDS");
    options->findChild<QLineEdit *>("bingoName")->setText("Alex");
    auto *serverUrl = options->findChild<QLineEdit *>("bingoUrl");
    serverUrl->setText("wss://bingo-old.example.com");
    auto *secret = options->findChild<QLineEdit *>("bingoPassword");
    auto reveal = [options](QLineEdit *field) {
      auto *toggle =
          options->findChild<QPushButton *>(field->objectName() + "Reveal");
      CHECK(toggle && toggle->isVisible() && toggle->text() == "Show");
      CHECK(field->echoMode() == QLineEdit::Password);
      toggle->click();
      CHECK(field->echoMode() == QLineEdit::Normal && toggle->text() == "Hide");
    };
    secret->setText("do-not-forward-to-a-different-host");
    reveal(serverUrl);
    CHECK(secret->echoMode() == QLineEdit::Password);
    reveal(secret);
    serverUrl->setText("wss://bingo-new.example.com");
    CHECK(secret->text().isEmpty());
    editBingo->click();
    CHECK(serverUrl->echoMode() == QLineEdit::Password);
    CHECK(secret->echoMode() == QLineEdit::Password);
    CHECK(visibleText("Playing as Alex"));
    CHECK(!visibleText("bingo-new.example.com"));
    capture("TEST_BINGO_SOLO");
    coop->click();
    auto *activity = options->findChild<QPushButton *>("option-room.activity");
    CHECK(activity && activity->isVisible() && !activity->icon().isNull());
    const bool enabled = activity->isChecked();
    activity->click();
    CHECK(activity->isChecked() != enabled);
    activity->click();
    capture("TEST_BINGO_COOP");
    solo->click();
    options->findChild<QPushButton *>("bingo-join")->click();
    CHECK(codeField->isVisible() && joinButton->isVisible() &&
          !create->isVisible());
    capture("TEST_BINGO_JOIN");
    reveal(codeField);
    CHECK(solo->isChecked());
    options->findChild<QPushButton *>("bingo-join")->click();
    CHECK(solo->isChecked() && create->isVisible() && !joinButton->isVisible());
    CHECK(!activity->isVisible() &&
          codeField->echoMode() == QLineEdit::Password);
    editBingo->click();
    CHECK(options->findChild<QLineEdit *>("bingoUrl")->isVisible() ==
          editBingo->isChecked());
    editBingo->click();
    versus->click();
    CHECK(!solo->isChecked() && create->text() == "Create room");
    auto *triples = options->findChild<QPushButton *>("bingo-room.playlist-3");
    triples->click();
    CHECK(triples->isChecked() && visibleText("2 BINGO PLAYERS"));
    CHECK(visibleText("Rocket League playlist"));
    capture("TEST_BINGO_VERSUS");
    CHECK(!coop->isChecked() && versus->isChecked() && !lockout->isChecked());
    lockout->click();
    CHECK(!versus->isChecked() && lockout->isChecked() && create->isVisible());
    CHECK(lockout->text().contains("✓") && !versus->text().contains("✓"));
    if (auto path = qEnvironmentVariable("TEST_BINGO_PNG"); !path.isEmpty()) {
      QCoreApplication::processEvents();
      CHECK(launcher->grab().save(path));
    }
    options->findChild<QPushButton *>("togglePlugin")->click();
    options->findChild<QPushButton *>("done")->click();
    CHECK(home->isVisible() && launcher->isVisible());
    CHECK((pulse->state() == QTimeLine::Running) == motion);
    auto *shortcuts = home->findChild<QPushButton *>("editShortcuts");
    CHECK(shortcuts && shortcuts->isVisible());
    shortcuts->click();
    CHECK(!home->isVisible() && options->size() == initialSize);
    CHECK(options->findChild<QPushButton *>("page-2")->isChecked());
    QTest::keyClick(options, Qt::Key_Escape);
    CHECK(home->isVisible());
    launcher->resize(initialSize + QSize(100, 40));
    const auto resized = launcher->size();
    launcher->findChild<QPushButton *>("updates")->click();
    auto *check = options->findChild<QPushButton *>("checkUpdates");
    CHECK(!home->isVisible() && check && check->window() == launcher);
    CHECK(options->size() == resized && launcher->size() == resized);
    launcher->resize(initialSize);
    testUpdates(launcher);
    for (auto size : {initialSize, QSize(1280, 800)}) {
      launcher->resize(size);
      for (int index : {7, 0, 1, 2, 3, 4, 5, 6}) {
        clickWithoutNewWindow(options->findChild<QPushButton *>(
            "page-" + QString::number(index)));
        QCoreApplication::processEvents();
        auto *area = options->findChild<QScrollArea *>();
        CHECK(index == 7 || area->horizontalScrollBar()->maximum() == 0);
        if (index == 2 || index == 5)
          CHECK(options
                    ->findChild<QWidget *>(index == 2 ? "keyMap"
                                                      : "appearancePreview")
                    ->isVisible() == (area->viewport()->width() >= 1100));
        if (!dir.isEmpty())
          CHECK(launcher->grab().save(dir +
                                      QString("/%1-%2.png").arg(size.width()).arg(index)));
      }
    }
    launcher->resize(2520, 1220);
    auto *footer = options->findChild<QWidget *>("pageFooter");
    auto *viewport = options->findChild<QScrollArea *>();
    for (int index : {7, 0, 1, 2, 3, 4, 5, 6}) {
      options->findChild<QPushButton *>("page-" + QString::number(index))
          ->click();
      QCoreApplication::processEvents();
      auto *content = index == 7 ? home : viewport;
      CHECK(content->width() >= launcher->width() * 9 / 10);
      CHECK(content->mapTo(launcher, QPoint()).y() < 160);
      auto *bottom = index == 7 ? home : footer;
      CHECK(bottom->mapTo(launcher, bottom->rect().bottomLeft()).y() >
            launcher->height() - 60);
      CHECK(index == 7 || viewport->horizontalScrollBar()->maximum() == 0);
      if (index == 7) {
        auto *deck = home->findChild<QWidget *>("homeDeck");
        CHECK(deck && deck->height() < card->height());
        CHECK(deck->width() == card->width());
        CHECK(home->findChild<QPushButton *>("editLayout")->isVisible());
      }
      if (auto dir = qEnvironmentVariable("TEST_ACCOUNT_DIR"); !dir.isEmpty())
        CHECK(launcher->grab().save(dir + "/page-" + QString::number(index) +
                                    ".png"));
    }
    launcher->resize(resized);
    options->findChild<QPushButton *>("done")->click();
    CHECK(home->isVisible() && launcher->size() == resized);
    launcher->findChild<QPushButton *>("minimize")->click();
    CHECK(launcher->isMinimized() || !launcher->isVisible());
    launcher->restore();
    CHECK(launcher->isVisible() && !launcher->isMinimized());
    // The live feed starts after Focus::watch returns. Exercise both states
    // with a loopback Stats API when the test environment allows sockets.
    QTimer::singleShot(0, launcher, [=, &gate] {
      QWebSocketServer api("Test Stats API", QWebSocketServer::NonSecureMode);
      if (api.listen(QHostAddress::LocalHost, 0)) {
        const auto waiting = dot->grab().toImage().pixelColor(8, 8);
        badge->click();
        input->setText(QString::number(api.serverPort()));
        savePort->click();
        CHECK(
            QTest::qWaitFor([&] { return hasText("status", "Connected to"); }));
        CHECK(pulse->state() == QTimeLine::NotRunning);
        const auto green = dot->grab().toImage().pixelColor(8, 8);
        CHECK(green.green() > green.red() && green.green() > green.blue());
        if (auto path = qEnvironmentVariable("TEST_CONNECTED_PNG");
            !path.isEmpty())
          CHECK(launcher->grab().save(path));
        if (auto dir = qEnvironmentVariable("TEST_ACCOUNT_DIR"); !dir.isEmpty()) {
          const auto previous = launcher->size();
          for (auto size : {initialSize, QSize(2530, 1384)}) {
            launcher->resize(size);
            QCoreApplication::processEvents();
            CHECK(launcher->grab().save(dir + "/night-" +
                                        QString::number(size.width()) + ".png"));
          }
          launcher->resize(previous);
        }
        auto *peer = api.nextPendingConnection();
        CHECK(peer);
        gate.update(Window::Game);
        options->openPlugins();
        options->findChild<QPushButton *>("plugin-bingo")->click();
        options->findChild<QPushButton *>("togglePlugin")->click();
        testBingoCard(launcher, peer);
        options->findChild<QPushButton *>("togglePlugin")->click();
        gate.update(Window::Other);
        player->click();
        CHECK(hasText("setupTitle", "Choose your account"));
        CHECK(!options->findChild<QWidget *>("gameSetup"));
        const auto beforeIntro = launcher->size();
        for (auto size :
             {QSize(1280, 800), QSize(2527, 1383), QSize(1280, 800)}) {
          launcher->resize(size);
          QCoreApplication::processEvents();
          QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
          if (auto dir = qEnvironmentVariable("TEST_PLAYER_INTRO_DIR");
              !dir.isEmpty())
            CHECK(launcher->grab().save(
                dir + "/setup-" + QString::number(size.width()) + ".png"));
          auto *title = options->findChild<QLabel *>("setupTitle");
          auto *field = options->findChild<QLabel *>("playerField");
          CHECK(title && field && field->isVisible());
          const auto bounds = [&](QWidget *widget) {
            return QRect(widget->mapTo(viewport, QPoint()), widget->size());
          };
          const auto group = bounds(title).united(bounds(field));
          CHECK(qAbs(group.center().x() - viewport->rect().center().x()) < 4);
          CHECK(qAbs(group.center().y() - viewport->rect().center().y()) < 60);
          CHECK(viewport->rect().contains(group));
          CHECK(viewport->horizontalScrollBar()->maximum() == 0);
        }
        launcher->resize(beforeIntro);
        auto *edit = options->findChild<QPushButton *>("editConnection");
        edit->click();
        auto *draft = options->findChild<QLineEdit *>("webPort");
        CHECK(draft && draft->isVisible());
        draft->selectAll();
        QTest::keyClicks(draft, "49217");
        peer->sendTextMessage(
            R"({"Event":"UpdateState","Data":{"Players":[{"Name":"Alex","PrimaryId":"Steam|123|0"}]}})");
        QPushButton *pick = nullptr;
        CHECK(QTest::qWaitFor([&] {
          pick = options->findChild<QPushButton *>("player-Steam|123|0");
          return pick && pick->isVisible();
        }));
        CHECK(options->findChild<QLineEdit *>("webPort") == draft &&
              draft->text() == "49217");
        edit->click();
        QCoreApplication::processEvents();
        if (auto path = qEnvironmentVariable("TEST_PICK_PNG"); !path.isEmpty())
          CHECK(launcher->grab().save(path));
        CHECK(!options->findChild<QPushButton *>("clearPlayer"));
        clickWithoutNewWindow(pick);
        CHECK(options->findChild<QPushButton *>("clearPlayer"));
        CHECK(options->findChild<QPushButton *>("editConnection"));
        options->openHome();
        QCoreApplication::processEvents();
        const int homeTop = card->mapTo(launcher, QPoint()).y();
        clickWithoutNewWindow(player);
        QCoreApplication::processEvents();
        auto *profile = options->findChild<QWidget *>("playerCard");
        CHECK(profile && profile->mapTo(launcher, QPoint()).y() == homeTop);
        const auto previous = launcher->size();
        for (const auto size :
             {initialSize, QSize(1280, 800), QSize(2520, 1220),
              QSize(2530, 1384), initialSize}) {
          launcher->resize(size);
          QCoreApplication::processEvents();
          auto *card = options->findChild<QWidget *>("playerCard");
          CHECK(card &&
                card->findChild<QLabel *>("playerName")->text() == "Alex");
          auto *details = card->findChild<QPushButton *>("accountDetails");
          auto *id = card->findChild<QLineEdit *>("accountId");
          CHECK(details && id && id->text().isEmpty() && !id->isVisible());
          CHECK(QTest::qWaitFor(
              [card] {
                return card->visibleRegion().boundingRect() == card->rect();
              },
              500));
          if (auto dir = qEnvironmentVariable("TEST_ACCOUNT_DIR");
              !dir.isEmpty())
            CHECK(launcher->grab().save(
                dir + "/account-" + QString::number(size.width()) + ".png"));
          CHECK(card->width() > size.width() * 0.9);
          CHECK(card->height() > size.height() / 2);
          auto *connection = card->findChild<QPushButton *>("editConnection");
          CHECK(connection && connection->isVisible());
          CHECK(card->findChild<QLabel *>("connected"));
          const int bannerHeight = card->height();
          CHECK(bannerHeight ==
                viewport->height() -
                    viewport->widget()->layout()->contentsMargins().bottom());
          connection->click();
          QCoreApplication::processEvents();
          auto *port = options->findChild<QLineEdit *>("webPort");
          CHECK(port && port->isVisible());
          CHECK(QTest::qWaitFor(
              [&] { return viewport->verticalScrollBar()->value() > 0; }, 500));
          CHECK(card->height() == bannerHeight);
          CHECK(port->mapTo(options, QPoint()).y() >=
                card->mapTo(options, QPoint()).y() + card->height());
          if (auto dir = qEnvironmentVariable("TEST_ACCOUNT_DIR");
              !dir.isEmpty())
            CHECK(launcher->grab().save(
                dir + "/connection-" + QString::number(size.width()) + ".png"));
          connection->click();
          CHECK(!port->isVisible());
          CHECK(QTest::qWaitFor(
              [&] {
                return viewport->verticalScrollBar()->value() == 0 &&
                       card->height() == bannerHeight;
              },
              500));
          details->click();
          CHECK(id->isVisible() && id->text() == "Steam|123|0");
          details->click();
        }
        options->findChild<QPushButton *>("switchPlayer")->click();
        CHECK(options->findChild<QPushButton *>("clearPlayer")->isVisible());
        options->findChild<QPushButton *>("backToProfile")->click();
        CHECK(options->findChild<QWidget *>("playerCard")->isVisible());
        launcher->resize(previous);
        options->openHome();
        badge->click();
        input->setText("49124");
        savePort->click();
        CHECK(QTest::qWaitFor([&] { return hasText("status", "Connecting"); }));
        CHECK(dot->grab().toImage().pixelColor(8, 8) == waiting);
        CHECK((pulse->state() == QTimeLine::Running) == motion);
      }
      qApp->quit();
    });
    return;
  }
  if (qEnvironmentVariableIsSet("TEST_CHAT")) {
    gate.update(Window::Game);
    auto *panel = window<Settings>();
    CHECK(panel && panel->isVisible());
    auto click = [panel](QString id) {
      auto *button = panel->findChild<QPushButton *>(id);
      CHECK(button);
      button->click();
    };
    click("page-0");
    click("plugin-@chat");
    panel->findChild<QLineEdit *>("chatMessage1")->setText("Good Luck");
    click("chatChannel1Team");
    click("chatChannel2All");
    click("chatAutoOff");
    click("chatAutoAll");
    CHECK(!panel->findChild<QLineEdit *>("chatAutoMessage"));
    CHECK(!panel->findChild<QPushButton *>("chatSpeedTurbo"));
    click("enableChat");
    CHECK(!panel->findChild<QPushButton *>("saveChat"));
    auto *draftMessage = panel->findChild<QLineEdit *>("chatMessage1");
    draftMessage->clear();
    const auto args = qApp->arguments();
    const auto chatFile =
        QFileInfo(args.at(args.indexOf("--layout-file") + 1)).absolutePath() +
        "/chat.json";
    // A running game can use a shortcut without leaving the launcher page.
    click("chatChannel1All");
    click("chatAutoTeam");
    auto liveChat = ChatConfig::load(chatFile);
    CHECK(liveChat.enabled && liveChat.channels.at(0) == "all");
    CHECK(liveChat.autoChannel == "team" &&
          liveChat.messages.at(0) == "Good Luck");
    CHECK(draftMessage->text().isEmpty());
    // A failed write must leave the checked button on the active channel.
    const auto backup = chatFile + ".bak";
    CHECK(QFile::rename(chatFile, backup));
    CHECK(QDir().mkdir(chatFile));
    click("chatChannel1Team");
    const bool reverted =
        panel->findChild<QPushButton *>("chatChannel1All")->isChecked();
    CHECK(QDir().rmdir(chatFile));
    CHECK(QFile::rename(backup, chatFile));
    CHECK(reverted);
    auto *second = panel->findChild<QLineEdit *>("chatMessage2");
    second->selectAll();
    QTest::keyClicks(second, "Well played");
    CHECK(ChatConfig::load(chatFile).messages.at(1) == "Well played");
    CHECK(ChatConfig::load(chatFile).messages.at(0) == "Good Luck");
    click("chatChannel1Team");
    click("chatAutoOff");
    CHECK(ChatConfig::load(chatFile).channels.at(0) == "team");
    CHECK(ChatConfig::load(chatFile).autoChannel == "off");
    click("done");
    CHECK(panel->isVisible());
    panel->findChild<QLineEdit *>("chatMessage1")->setText("Good Luck");
    click("chatAutoTeam");
    click("done");
    CHECK(!panel->isVisible());
    panel->open();
    CHECK(panel->findChild<QPushButton *>("chatAutoTeam")->isChecked());
    CHECK(panel->findChild<QLineEdit *>("chatMessage1")->text() == "Good Luck");
    click("chatAutoAll");
    click("chatShortcuts");
    auto *record = panel->findChild<QPushButton *>("record-chat1");
    auto *draft = panel->findChild<QLineEdit *>("key-chat1");
    const auto previous = draft->text();
    click("record-chat1");
    QTest::keyClick(record, Qt::Key_X, Qt::ControlModifier);
    CHECK(record->isChecked() && draft->text() == previous);
    QTest::keyClick(record, Qt::Key_F8);
    CHECK(!record->isChecked() && draft->text() == "F8");
    CHECK(assigned[3].text() == "F8");
    draft->clear();
    QTest::keyClick(draft, Qt::Key_Return);
    CHECK(assigned[3].key.isEmpty() && draft->text().isEmpty());
    click("record-chat1");
    QTest::keyClick(record, Qt::Key_F8);
    CHECK(assigned[3].text() == "F8");
    click("page-0");
    CHECK(panel->findChild<QLineEdit *>("chatMessage1")->text() == "Good Luck");
    for (auto name : {"chatAutoAll", "chatChannel1Team", "chatChannel2All"})
      CHECK(panel->findChild<QPushButton *>(name)->isChecked());
    click("disableChat");
    CHECK(assigned[3].key.isEmpty());
    QTimer::singleShot(0, qApp, &QCoreApplication::quit);
    return;
  }
  if (qApp->arguments().contains("--settings")) {
    // Open the player page before the demo source sends its first snapshot.
    gate.update(Window::Game);
    auto *panel = window<Settings>();
    CHECK(panel && panel->isVisible());
    panel->findChild<QPushButton *>("page-3")->click();
    CHECK(!panel->findChild<QPushButton *>("player-Steam|123|0"));
    CHECK(panel->findChild<QLabel *>("setupTitle")->text() ==
          "Choose your account");
    CHECK(
        panel->findChild<QLabel *>("stepTitle")->text().contains("Free Play"));
    auto steps = panel->findChildren<QLabel *>("stepDetail");
    CHECK(steps.size() == 3 && steps[1]->text().contains(assigned[0].text()));
    if (panel->width() >= 800) {
      auto *field = panel->findChild<QLabel *>("playerField");
      CHECK(field && !field->pixmap().isNull());
    }
    // The second monitor gets input. Only leaving the game workspace
    // should hide the page, including when input is already elsewhere.
    for (auto away : {Window::Passive, Window::Other}) {
      gate.update(Window::Passive);
      CHECK(panel->isVisible() && !registered);
      gate.update(away);
      CHECK(panel->isVisible() == (away == Window::Passive));
      gate.update(Window::Game);
      CHECK(panel->isVisible() && registered);
      CHECK(panel->findChild<QPushButton *>("page-3")->isChecked());
    }
    auto *back = panel->findChild<QPushButton *>("backToGame");
    CHECK(back && back->isVisible());
    CHECK(!panel->findChild<QPushButton *>("done")->isVisible());
    back->click();
    CHECK(!panel->isVisible());
    QTimer::singleShot(0, &owner, [panel, &gate] {
      // The roster arrived while the player was using the game menu.
      CHECK(!panel->isVisible() && !window<Console>()->isVisible());
      CHECK(QTest::qWaitFor([panel] { return panel->playerNoticeVisible(); },
                            1000));
      QWidget *notice = nullptr;
      for (auto *w : QApplication::topLevelWidgets())
        if (w->objectName() == "playerNotice")
          notice = w;
      CHECK(notice &&
            notice->windowFlags().testFlag(Qt::WindowTransparentForInput));
      CHECK(notice->windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus));
      CHECK(notice->testAttribute(Qt::WA_ShowWithoutActivating));
      CHECK(notice->findChild<QLabel *>("noticeKey")->text() ==
            assigned[0].text());
      const bool single = qApp->arguments().contains("--replay");
      CHECK(notice->grab().toImage().pixelColor(5, 40).alpha() == 255);
      CHECK(notice->geometry().right() ==
            notice->screen()->geometry().right() - 24);
      CHECK(!panel->isVisible() && !window<Console>()->isVisible());
      CHECK(notice->findChild<QLabel *>("accountName")->text() ==
            (single ? "Alex" : "2 players detected"));
      CHECK(notice->findChild<QLabel *>("platform")->text() ==
            (single ? "Steam" : ""));
      shortcut(2);
      CHECK(!panel->playerNoticeVisible());
      shortcut(2);
      CHECK(panel->playerNoticeVisible());
      gate.update(Window::Other);
      CHECK(!panel->playerNoticeVisible());
      gate.update(Window::Game);
      CHECK(panel->playerNoticeVisible());
      shortcut(1);
      CHECK(!panel->playerNoticeVisible() && !window<Console>()->isVisible());
      CHECK(panel->isVisible() &&
            panel->findChild<QPushButton *>("page-3")->isChecked());
      CHECK(!panel->findChild<QPushButton *>("backToGame")->isVisible());
      CHECK(!panel->findChild<QLabel *>("setupTitle"));
      auto player = [panel] {
        return panel->findChild<QPushButton *>("player-Steam|123|0");
      };
      CHECK(player() && player()->isEnabled());
      auto *badge = panel->findChild<QLabel *>("playerBadge");
      CHECK(badge && !badge->pixmap().isNull());
      for (auto *item : panel->findChildren<QLabel *>())
        CHECK(!item->text().contains("Steam|123|0"));
      CHECK(panel->findChild<QPushButton *>("done")->isVisible());
      CHECK(!panel->findChild<QPushButton *>("clearPlayer"));
      // A changing clock must not recreate the row or steal keyboard focus.
      QPointer<QPushButton> original = player();
      original->setFocus();
      QTest::qWait(1150);
      CHECK(original && original == player());
      CHECK(panel->focusWidget() == original);
      clickWithoutNewWindow(player());
      CHECK(panel->findChild<QPushButton *>("clearPlayer"));
      CHECK(panel->findChild<QLabel *>("playerName")->text() == "Alex");
      auto *mark = panel->findChild<QLabel *>("playerPlatformIcon");
      CHECK(mark && mark->isVisible() && !mark->pixmap().isNull());
      if (!single)
        CHECK(player() && !player()->isEnabled());
      panel->findChild<QPushButton *>("choosePlugins")->click();
      CHECK(panel->findChild<QPushButton *>("page-0")->isChecked());
      panel->findChild<QPushButton *>("done")->click();
      shortcut(1);
      CHECK(window<Console>()->isVisible() && !panel->isVisible());
      QCoreApplication::quit();
    });
    return;
  }
  testSnapshotRate();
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

#ifdef Q_OS_WIN
    // The titled startup window has focus before it fills the monitor.
    gate.update(Window::WindowedGame);
    CHECK(registered && !console->isVisible());
#endif
    gate.update(Window::Game);
    CHECK(registered && hud->isVisible() && console->isVisible());
    auto *input = console->findChild<QLineEdit *>("command");
    auto enter = [input](const QString &cmd) {
      input->setText(cmd);
      QTest::keyClick(input, Qt::Key_Return);
    };
    auto *log = console->findChild<QPlainTextEdit *>("log");
    // A new HUD window must not remap the console or interrupt typing.
    QSignalSpy remapped(console->window()->windowHandle(),
                        &QWindow::visibleChanged);
    enter("plugin.enable shots");
    for (const auto &command : {"plugin.reload shots", "plugin.reload"}) {
      enter(command);
      hud = window<Plugin>();
      CHECK(hud && hud->isVisible());
      CHECK(console->isVisible() && remapped.isEmpty());
      CHECK(console->focusWidget() == input);
      CHECK(log->toPlainText().contains(QString(command).endsWith("shots")
                                            ? "Reloaded shots"
                                            : "Reloaded plugins"));
    }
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
    enter("help game.info");
    CHECK(log->toPlainText().contains("Inspect the latest game snapshot"));
    enter("game.info");
    CHECK(
        log->toPlainText().simplified().contains("2 total, 1 blue, 1 orange"));
    enter("events.list");
    const auto index =
        log->toPlainText().section("events.list", 1).simplified();
    CHECK(index.contains("boost 5 Pad pickups"));
    CHECK(!index.contains("PlayerDemolished"));
    CHECK(log->toPlainText().contains("events.list all"));
    enter("events.list BoOsT");
    const auto boostList =
        log->toPlainText().section("events.list BoOsT", -1).simplified();
    CHECK(boostList.contains("BoostPickedUp Spectator only"));
    for (const auto &event :
         {"BoostGained", "BoostConsumed", "BoostDepleted", "BoostFull"})
      CHECK(boostList.contains(QString(event) + " Needs boost data"));
    CHECK(!boostList.contains("PlayerDemolished"));
    enter("events.list spectator");
    const auto limited =
        log->toPlainText().section("events.list spectator", -1);
    CHECK(limited.contains("BoostPickedUp") && !limited.contains("BoostFull"));
    enter("events.list nonexistent");
    CHECK(log->toPlainText().contains("No matching events"));
    enter("events.watch BoostPickedUp");
    CHECK(
        log->toPlainText().contains("Watching BoostPickedUp · Spectator only"));
    enter("events.watch BoostFull");
    CHECK(log->toPlainText().contains("Watching BoostFull · Needs boost data"));
    enter("events.watch Shot");
    CHECK(log->toPlainText().contains("Watching Shot · Stat award"));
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
    CHECK(input->text() == "plugin.enable " && menu->count() == 5);
    CHECK(menu->item(0)->data(Qt::UserRole) == "plugin.enable bingo");
    CHECK(menu->item(1)->data(Qt::UserRole) == "plugin.enable demos");
    CHECK(menu->item(1)->text().contains(
        "Demolitions, combos and personal bests"));
    CHECK(menu->item(1)->text().contains("Demolition Derby"));
    CHECK(menu->item(2)->text().contains("Déjà Vu"));
    tab("plugin.enable ri");
    CHECK(input->text() == "plugin.enable rivals");
    QTest::keyClick(input, Qt::Key_Return);
    tab("plugin.enable");
    CHECK(menu->count() == 4);
    tab("plugin.set");
    CHECK(menu->count() == 2 &&
          menu->item(0)->data(Qt::UserRole) == "plugin.set rivals" &&
          menu->item(1)->data(Qt::UserRole) == "plugin.set scoreboard");
    tab("plugin.set rivals");
    CHECK(input->text() == "plugin.set rivals " && menu->count() == 3);
    tab("plugin.set rivals hideSelf t");
    CHECK(input->text() == "plugin.set rivals hideSelf true");
    tab("plugin.set rivals showNotes");
    CHECK(menu->count() == 2);
    tab("plugin.set rivals showNotes t");
    CHECK(input->text() == "plugin.set rivals showNotes true");
    tab("profile");
    CHECK(menu->count() == 3);
    tab("events.list boo");
    CHECK(input->text() == "events.list boost");
    tab("events.watch goaLsco");
    CHECK(input->text() == "events.watch GoalScored");
    tab("bind");
    CHECK(menu->count() == 4);
    tab("bind edit");
    CHECK(menu->count() >= 2);
    tab("player.select");
    CHECK(menu->item(0)->text().contains("player.list"));
    tab("help plugin.rivals.l");
    CHECK(input->text() == "help plugin.rivals.list");
    enter("help plugin.rivals.list");
    CHECK(log->toPlainText().contains("List current opponents"));
    QTest::keyClicks(input, "plugin.rivals.l");
    QTest::keyClick(input, Qt::Key_Tab);
    CHECK(input->text() == "plugin.rivals.list");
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
    enter("plugin.rivals.list");
    CHECK(log->toPlainText().contains("Unknown command"));
    enter("bind reset");
    enter("confirm");
    enter("bind console |");
    CHECK(registered && assigned[0].trigger() == "bar");
    enter("bind console F6");
    CHECK(registered && assigned[0].text() == "F6");
    enter("bind overlay F6");
    CHECK(registered && assigned[1].text() == "F3");
    enter("bind edit off");
    CHECK(registered && assigned[2].key.isEmpty());
    enter("bind reset");
    CHECK(assigned[0].text() == "F6");
    enter("cancel");
    enter("confirm");
    CHECK(assigned[0].text() == "F6");
    enter("bind reset");
    enter("confirm");
    CHECK(registered && assigned[0].text() == "F2");
    gate.update(Window::Overlay);
    CHECK(registered && console->isVisible());
    enter("bind console F6");
    enter("bind reset");
    input->setText("plugin.rivals.");
    QSignalSpy visibility(console->window()->windowHandle(),
                          &QWindow::visibleChanged);
    gate.update(Window::Passive);
    CHECK(!registered && hud->isVisible() && console->isOpen());
    gate.update(Window::Game);
    CHECK(registered && visibility.isEmpty() &&
          input->text() == "plugin.rivals.");
    enter("confirm");
    CHECK(assigned[0].text() == "F6");
    enter("bind reset");
    input->setText("plugin.rivals.");
    gate.update(Window::Passive);
    // Leaving the game workspace should still hide the entire overlay.
    gate.update(Window::Other);
    CHECK(!registered && !hud->isVisible() && !console->isVisible());
    QTest::qWait(220);
    CHECK(!console->isVisible());
    gate.update(Window::Game);
    CHECK(hud->isVisible() && console->isOpen() && registered);
    auto *surface = console->findChild<QWidget *>("surface");
    CHECK(surface && surface->y() == 0);
    CHECK(input->text() == "plugin.rivals." && console->focusWidget() == input);
    enter("confirm");
    CHECK(assigned[0].text() == "F6");
    enter("bind reset");
    enter("confirm");
    shortcut(1);
    gate.update(Window::Other);
    gate.update(Window::Game);
    CHECK(!console->isVisible());
    shortcut(1);
    CHECK(surface->y() < 0); // Only an explicit open should slide down.
    gate.update(Window::Other);
    gate.update(Window::Game);
    CHECK(console->isOpen() && surface->y() == 0);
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
    // The live HUD must survive until the editor has painted its replacement.
    CHECK(editor && editor->isVisible() && hud->isVisible());
    CHECK(QTest::qWaitFor([hud] { return !hud->isVisible(); }));
    CHECK(editor->isVisible());
    auto *tools = editor->findChild<QWidget *>("widgetTools");
    CHECK(tools && tools->isVisible());
    const auto savedPosition = tools->pos();
    QTest::keyClick(editor, Qt::Key_Right);
    const auto draft = tools->geometry();
    CHECK(draft.topLeft() != savedPosition);
    gate.update(Window::Passive);
    CHECK(editor->isVisible() && !hud->isVisible() && !registered);
    CHECK(tools->geometry() == draft);
    gate.update(Window::Game);
    CHECK(editor->isVisible() && !hud->isVisible() && registered);
    CHECK(tools->geometry() == draft);
    // Changing workspaces from the second monitor must still suspend editing.
    gate.update(Window::Passive);
    gate.update(Window::Other);
    CHECK(!editor->isVisible() && !registered);
    shortcut(3);
    gate.update(Window::Game);
    CHECK(editor->isVisible() && !hud->isVisible() && registered);
    CHECK(tools->geometry() == draft);
    gate.update(Window::Other);
    CHECK(!editor->isVisible() && !hud->isVisible());
    gate.update(Window::Game);
    CHECK(editor->isVisible() && !hud->isVisible());
    CHECK(tools->geometry() == draft);
    editor->finish(false);
    CHECK(hud->isVisible());
    gate.update(Window::Other);
    gate.update(Window::Game);
    CHECK(hud->isVisible() && !editor->isVisible());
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
    testSettings(gate, console);
    hud = window<Plugin>(); // Settings toggled and recreated the scoreboard.
    CHECK(hud);
    gate.update(Window::Passive);
    CHECK(!registered && hud->isVisible() && console->isOpen());
    gate.update(Window::Other);
    CHECK(!registered && !hud->isVisible() && !console->isVisible());
    QCoreApplication::quit();
  });
}

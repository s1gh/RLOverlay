// Standalone typing test. Only --game registers a desktop shortcut.
#include "chatkeyboard.h"
#include "focus.h"
#include "platform.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QShortcut>
#include <QTimer>
#include <QVBoxLayout>

namespace {
const QString sample = "Amazing Save!";

// The Stats API cannot tell us whether chat is open. Require a manual
// shortcut, never send Enter, and exit after a single attempt.
int gameTest(QApplication &app, ChatKeyboard &keyboard) {
  Focus::Gate gate;
  QTimer step;
  step.setTimerType(Qt::PreciseTimer);
  QElapsedTimer elapsed;
  int sent = 0;
  QObject owner;
  Bindings keys{};
  keys[0] = {"console", "Run the one-shot chat test", "F8"};
  auto enable = registerKeys(owner, keys, [&](int action) {
    if (action != 1 || !gate.active || step.isActive())
      return;
    if (!keyboard.start()) {
      if (!keyboard.unsupported.isNull())
        qCritical() << "Keyboard layout cannot type" << keyboard.unsupported;
      else
        qCritical("Could not prepare keyboard input");
      app.exit(1);
      return;
    }
    qInfo().noquote() << "F8 received. Testing" << keyboard.message;
    elapsed.start();
    step.start(250); // Let the user release F8 before typing.
  });
  if (!enable)
    return 1;
  gate.changed = [&](bool active) {
    if (!active && step.isActive()) {
      step.stop();
      keyboard.cancel(sent);
      qWarning("Stopped - Rocket League lost focus");
      app.exit(1);
    }
    enable(active);
  };
  QObject::connect(&step, &QTimer::timeout, &owner, [&] {
    if (sent == keyboard.message.size()) {
      step.stop();
      qInfo("Requested %d characters. Check chat and press Esc to discard.",
            sent);
      app.quit();
      return;
    }
    const auto ms = elapsed.elapsed();
    const auto letter = keyboard.message.at(sent);
    if (!gate.active || !keyboard.advance(sent)) {
      qWarning("Stopped - Game focus or input unavailable");
      app.exit(1);
      return;
    }
    step.start(keyboard.down ? keyboard.holdMs : ChatKeyboard::gapMs);
    qInfo().noquote() << (letter.isSpace() ? QStringLiteral("Space")
                                           : QString(letter))
                      << (keyboard.down ? "down" : "up") << ms << "ms";
  });
  QTimer::singleShot(60000, &owner, [&] {
    if (step.isActive()) // F8 was pressed before the deadline.
      return;
    qWarning("Test timed out");
    app.exit(1);
  });
  qInfo("Open Rocket League chat manually and press F8 within 60 seconds. No "
        "Enter key will be sent.");
  Focus::watch(owner, gate);
  const int result = app.exec();
  keyboard.cancel(sent);
  return result;
}
} // namespace

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QCommandLineParser parser;
  parser.addHelpOption();
  parser.addOption(
      {"game", "Test gg once in manually opened Rocket League chat."});
  parser.addOption({"phrase", "Use the fixed sample \"Good Luck, Have Fun!\"."});
#ifdef Q_OS_WIN
  parser.addOption({"scan", "Use Windows scan codes with --game or --game --phrase."});
#endif
  parser.addOption(
      {"hold", "Key hold in milliseconds (20, 30 or 40). The gap is 20 ms.",
       "ms", "20"});
  parser.process(app);
  const bool game = parser.isSet("game");
  const int hold = parser.value("hold").toInt();
  if (hold != 20 && hold != 30 && hold != 40) {
    qCritical("Use --hold 20, 30 or 40.");
    return 1;
  }
  const QString text = parser.isSet("phrase")
                           ? QStringLiteral("Good Luck, Have Fun!")
                           : (game ? QStringLiteral("gg") : sample);
  ChatKeyboard keyboard{text, hold};
#ifdef Q_OS_WIN
  if (parser.isSet("scan")) {
    if (!game) {
      qCritical("--scan requires --game.");
      return 2;
    }
    keyboard.scanText = true;
    qInfo("Testing keyboard scan codes with a %d ms hold.", hold);
  }
#endif
  if (!keyboard.prepare()) {
    qCritical("Virtual keyboard unavailable or layout cannot type the sample.");
    return 1;
  }
  if (game)
    return gameTest(app, keyboard);
  const auto &message = keyboard.message;
  QWidget window;
  window.setWindowTitle("RLOverlay · Typing test");
  window.setStyleSheet(R"(
    QWidget { background:#101a2a; color:#adc0d9; font-size:14px; }
    #title { color:#eaf1fc; font-size:22px; font-weight:700; }
    QLineEdit { background:#0b1320; color:#eaf1fc; border:1px solid #7ceacf; border-radius:7px; padding:12px; font-size:22px; }
    #result { color:#7ceacf; }
  )");
  QVBoxLayout layout(&window);
  layout.setContentsMargins(24, 24, 24, 24);
  layout.setSpacing(14);
  QLabel title("Keyboard typing test");
  title.setObjectName("title");
  QLabel hint("Press F8 here to type “" + message + "”. Switch focus to stop.");
  QLineEdit field;
  field.setPlaceholderText("Waiting for F8");
  field.setContextMenuPolicy(Qt::NoContextMenu);
  QLabel result("Ready · No Enter key or clipboard");
  result.setObjectName("result");
  for (QWidget *item : QList<QWidget *>{&title, &hint, &field, &result})
    layout.addWidget(item);

  QTimer timer;
  timer.setSingleShot(true);
  timer.setTimerType(Qt::PreciseTimer);
  QElapsedTimer elapsed;
  int sent = 0;
  auto finish = [&](QString status) {
    timer.stop();
    keyboard.cancel(sent);
    elapsed.invalidate();
    result.setText(status);
    // The Windows terminal and Qt can use different code pages.
    qInfo().noquote() << status.replace(QChar(0x00b7), QLatin1Char('-'));
  };
  auto focused = [&] {
#ifdef Q_OS_WIN
    if (GetForegroundWindow() != reinterpret_cast<HWND>(window.winId()))
      return false;
#endif
    auto modifiers = QApplication::keyboardModifiers();
    // The sample uses Shift for capitals and punctuation.
    if (keyboard.down)
      modifiers.setFlag(Qt::ShiftModifier, false);
    return window.isActiveWindow() && field.hasFocus() && !modifiers;
  };
  QObject::connect(&app, &QApplication::focusChanged, &timer, [&] {
    if (elapsed.isValid() && !focused())
      finish("Stopped · Focus changed");
  });
  QObject::connect(&timer, &QTimer::timeout, &window, [&] {
    // The desktop routes input by focus. Only continue when this field received
    // the entire previous prefix, and never queue the rest of the message.
    if (!focused())
      return finish("Stopped · Focus or modifiers changed");
    if (!keyboard.down && field.text() != message.left(sent))
      return finish("Stopped · Unexpected input or missing character");
    if (sent == message.size())
      return finish(QString("Passed · %1 characters in %2 ms")
                        .arg(sent)
                        .arg(elapsed.elapsed()));
    if (!keyboard.advance(sent))
      return finish("Stopped · Keyboard input failed");
    timer.start(keyboard.down ? keyboard.holdMs : ChatKeyboard::gapMs);
  });
  QShortcut shortcut(Qt::Key_F8, &field);
  shortcut.setAutoRepeat(false);
  QObject::connect(&shortcut, &QShortcut::activated, &window, [&] {
    if (elapsed.isValid() || !focused())
      return;
    if (!keyboard.start())
      return finish("Could not create the virtual keyboard");
    field.clear();
    result.setText("Typing…");
    sent = 0;
    elapsed.start();
    timer.start(80);
  });
  window.show();
  field.setFocus();
  const int code = app.exec();
  keyboard.cancel(sent);
  return code;
}

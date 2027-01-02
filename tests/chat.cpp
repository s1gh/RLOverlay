#include "chat.h"
#include "chatkeyboard.h"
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
#ifdef Q_OS_WIN
  // Inspect the probe events without inserting any input into the desktop.
  ChatKeyboard probe{"gg", 20};
  CHECK(!probe.scanText);
  const HKL layout = GetKeyboardLayout(0);
  CHECK(!chatTextScan(L'\r', layout).scan);
  CHECK(!chatTextScan(L'g', nullptr).scan);
  ChatKeyboard embedded{"tg\rg\r", 20, true};
  CHECK(embedded.scanText);
  CHECK(!embedded.resolve(layout) && embedded.scans.isEmpty());
  ChatKeyboard noSubmit{"tgg", 20, true};
  CHECK(!noSubmit.resolve(layout));
  if (chatTextScan(L'g', layout).scan) {
    for (const auto binding : {QChar('t'), QChar('y')}) {
      ChatKeyboard live{binding + QStringLiteral("gg\r"), 20, true};
      CHECK(live.scanText && live.resolve(layout));
      CHECK(live.scans.size() == 4);
      CHECK(live.scans.first().scan ==
            MapVirtualKeyExW(binding.toUpper().unicode(), MAPVK_VK_TO_VSC_EX,
                             layout));
      CHECK(!live.scans.first().shift && !live.scans.last().shift);
      CHECK(live.scans[1].scan == chatTextScan(L'g', layout).scan);
      CHECK(live.scans[2].scan == live.scans[1].scan);
      CHECK(live.scans.last().scan ==
            MapVirtualKeyExW(VK_RETURN, MAPVK_VK_TO_VSC_EX, layout));
    }
  }
  for (const auto c : QStringLiteral("gg Good Luck, Have Fun!")) {
    const auto key = chatTextScan(c.unicode(), layout);
    const SHORT vk = VkKeyScanExW(c.unicode(), layout);
    if (vk == -1 || HIBYTE(vk) > 1) {
      CHECK(!key.scan);
      continue;
    }
    CHECK(key.scan && MapVirtualKeyExW(key.scan, MAPVK_VSC_TO_VK_EX, layout) ==
                          LOBYTE(vk));
    CHECK(bool(key.shift) == bool(HIBYTE(vk)));
    if (key.shift)
      CHECK(MapVirtualKeyExW(key.shift, MAPVK_VSC_TO_VK_EX, layout) == VK_LSHIFT);
    INPUT press[2]{}, release[2]{};
    const UINT count = chatScanEvents(key, true, press);
    CHECK(count == (key.shift ? 2u : 1u));
    CHECK(chatScanEvents(key, false, release) == count);
    CHECK(release[0].ki.wScan == key.scan);
    if (key.shift)
      CHECK(press[0].ki.wScan == key.shift);
    for (UINT i = 0; i < count; ++i) {
      const auto &up = release[count - 1 - i];
      CHECK(press[i].type == INPUT_KEYBOARD && !press[i].ki.wVk);
      CHECK(press[i].ki.dwFlags == KEYEVENTF_SCANCODE);
      CHECK(up.ki.dwFlags == (KEYEVENTF_SCANCODE | KEYEVENTF_KEYUP));
      CHECK(press[i].ki.wScan == up.ki.wScan);
    }
  }
#endif
#ifdef Q_OS_LINUX
  QTemporaryFile sharedMap;
  CHECK(sharedMap.open() && sharedMap.write("layout") == 6 &&
        sharedMap.flush());
  CHECK(ChatKeyboard::readKeymap(sharedMap.handle(), 6) == "layout");
  CHECK(ChatKeyboard::readKeymap(sharedMap.handle(), 6) == "layout");
  CHECK(ChatKeyboard::readKeymap(sharedMap.handle(), 7).isEmpty());

  // Norwegian punctuation and letters exercise plain keys, Shift and AltGr.
  auto *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
  CHECK(context);
  xkb_rule_names names{};
  names.layout = "no";
  auto *map =
      xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
  CHECK(map);
  ChatKeyboard sample{"Gg!?@æØå", 5};
  CHECK(sample.resolve(map));
  CHECK(sample.keys[0].code == sample.keys[1].code);
  CHECK(sample.keys[0].modifier && !sample.keys[1].modifier);
  CHECK(sample.keys[2].modifier == sample.keys[0].modifier);
  CHECK(sample.keys[4].modifier &&
        sample.keys[4].modifier != sample.keys[0].modifier);
  ChatKeyboard symbols{"ÆØÅ æøå @ # <3", 5};
  CHECK(symbols.resolve(map));
  CHECK(symbols.keys[10].code == xkb_keymap_key_by_name(map, "AE03"));
  CHECK(symbols.keys[10].modifier == xkb_keymap_key_by_name(map, "LFSH"));
  ChatKeyboard faces{":) :(", 5};
  CHECK(faces.resolve(map));
  CHECK(faces.keys[1].code == xkb_keymap_key_by_name(map, "AE09"));
  CHECK(faces.keys[4].code == xkb_keymap_key_by_name(map, "AE08"));
  CHECK(faces.keys[1].modifier == sample.keys[0].modifier &&
        faces.keys[4].modifier == sample.keys[0].modifier);
  ChatKeyboard missing{"Hi ★", 5};
  CHECK(!missing.resolve(map) && missing.unsupported == QChar(0x2605));
  xkb_keymap_unref(map);
  names.layout = "us";
  map = xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
  CHECK(map);
  ChatKeyboard smile{"Good Luck, Have Fun! :)", 5};
  CHECK(smile.resolve(map));
  CHECK(smile.keys.last().code == xkb_keymap_key_by_name(map, "AE10"));
  CHECK(smile.keys.last().modifier == xkb_keymap_key_by_name(map, "LFSH"));
  xkb_keymap_unref(map);
  xkb_context_unref(context);
#endif
  QTemporaryDir tmp;
  CHECK(tmp.isValid());
  const auto file = tmp.filePath("chat.json");
  ChatConfig saved;
  CHECK(!saved.enabled && saved.autoChannel == "off");
  saved.enabled = true;
  saved.autoChannel = "invalid";
  CHECK(!saved.save(file));
  saved.autoChannel = "team";
  saved.channels = {"all", "team", "all"};
  saved.messages = {"Good Luck, Have Fun! :)", "GG :) <3", "2 Fast 4 Me?"};
  CHECK(saved.save(file));
  Chat chat(file);
  CHECK(chat.config.enabled && chat.config.channels == saved.channels);
  CHECK(chat.config.messages == saved.messages);
  CHECK(chat.config.autoChannel == "team");
  for (const auto &invalid : QStringList{"", " ", "hello\n", "gg\r", "a\tb",
                                         "a\u2028b", QString(65, 'a')}) {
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
  auto next = chat.config;
  next.channels[1] = "all";
  next.autoChannel = "all";
  CHECK(chat.apply(next) && chat.config == next &&
        ChatConfig::load(file) == next);
  Chat blocked(tmp.path());
  const auto before = blocked.config;
  CHECK(!blocked.apply(next) && blocked.config == before);
  next.channels[1] = "team";
  next.autoChannel = "team";
  CHECK(chat.apply(next) && chat.config == next);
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
  for (int i = 0; i < chat.config.messages.size(); ++i) {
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
    CHECK(field.text() == chat.config.messages.at(i));
    CHECK(field.openingMs >= 50 && field.enterMs >= 50);
    qInfo() << field.typingMs << "ms from first to last character," << submitMs
            << "ms from trigger to Enter";
    field.clear();
  }
  // Change the same slot on the existing sender without restarting.
  next.channels[1] = "all";
  CHECK(chat.apply(next));
  chat.trigger(1);
  CHECK(
      QTest::qWaitFor([&] { return field.submits == 4 && !field.open; }, 2000));
  CHECK(field.channel == Qt::Key_T && field.text() == next.messages.at(1));
  field.clear();
  chat.config.autoChannel = "off";
  chat.matchEnded();
  QTest::qWait(250);
  CHECK(!field.open && field.submits == 4);
  chat.config.autoChannel = "team";
  chat.matchEnded();
  CHECK(
      QTest::qWaitFor([&] { return field.submits == 5 && !field.open; }, 2000));
  CHECK(field.channel == Qt::Key_Y && field.text() == "gg");
  field.clear();
  chat.trigger(1);
  CHECK(QTest::qWaitFor([&] { return field.open; }, 1000));
  chat.cancel();
  QTest::qWait(500);
  CHECK(field.text().isEmpty() && field.submits == 5);
}

#include "plugin.h"
#include "platform.h"
#include <QApplication>
#include <QtTest/QTest>

static bool hasPixels(QWidget &widget) {
  auto image = widget.grab().toImage();
  for (int y = 0; y < image.height(); ++y)
    for (int x = 0; x < image.width(); ++x)
      if (qAlpha(image.pixel(x, y)))
        return true;
  return false;
}

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  Api api;
  Motion motion;
  Plugin scoreboard("plugins/scoreboard", api, false, motion);
  if (!scoreboard.error.isEmpty())
    qFatal("Cannot load scoreboard plugin");
  scoreboard.place(scoreboard.original);
  auto *clock = scoreboard.findChild<QLabel *>("clock");
  auto bounds = clock->geometry();
  scoreboard.place({0, 0, scoreboard.width() * 2, scoreboard.height()});
  if (clock->geometry() !=
      QRect(bounds.x() * 2, bounds.y(), bounds.width() * 2, bounds.height()))
    qFatal("Free resize changed the wrong axis");
  scoreboard.place(scoreboard.original);
  for (auto state : {HudState::Hidden, HudState::Transparent}) {
    bool keep = state == HudState::Transparent;
    scoreboard.setHudState(HudState::Visible);
    QTest::qWait(20);
    if (!hasPixels(scoreboard))
      qFatal("Missing HUD");
    scoreboard.setHudState(state);
    if (scoreboard.isVisible() != keep || (keep && hasPixels(scoreboard)))
      qFatal("HUD leaked after focus loss");
    scoreboard.setHudState(HudState::Visible);
    if (!hasPixels(scoreboard))
      qFatal("Missing HUD on return");
    scoreboard.setHudState(HudState::Hidden);
    if (scoreboard.isVisible())
      qFatal("Manual hide was ignored");
  }
}

#include "check.h"
#include "hyprfocus.h"
using namespace Focus;

int main() {
  CHECK(hyprEvent("activewindow>>RocketLeague.exe,Rocket League") ==
        Event::Game);
  CHECK(hyprEvent("activewindow>>steam_app_252950,Title, with commas") ==
        Event::Game);
  CHECK(hyprEvent("activewindow>>rocketleague,") == Event::Game);
  CHECK(hyprEvent("activewindow>>firefox,RocketLeague.exe") == Event::Other);
  CHECK(hyprEvent("activewindow>>RocketLeague.exe.backup,") == Event::Other);
  CHECK(hyprEvent("activewindow>>,") == Event::Empty);
  CHECK(hyprEvent("activewindowv2>>123") == Event::Ignore);
  CHECK(hyprEvent("workspace>>3") == Event::Workspace);
  CHECK(hyprEvent("focusedmon>>DP-3,4") == Event::Monitor);
  CHECK(hyprEvent("closewindow>>123") == Event::Clients);
  QJsonObject monitor{{"name", "DP-2"},
                      {"focused", false},
                      {"activeWorkspace", QJsonObject{{"name", "game"}}}};
  QJsonObject rocket{{"class", "RocketLeague.exe"},
                     {"mapped", true},
                     {"workspace", QJsonObject{{"name", "game"}}},
                     {"focusHistoryID", 1}};
  auto other = rocket;
  other["class"] = "terminal";
  other["focusHistoryID"] = 2;
  monitor["id"] = 7;
  CHECK(outputName({monitor}, 7) == "DP-2");
  CHECK(outputName({monitor}, 0).isEmpty());
  CHECK(outputName({monitor}, -1).isEmpty());
  auto workspace = visibleWorkspace({monitor}, "DP-2");
  CHECK(workspace.name == "game" && !workspace.focused);
  CHECK(gameOnWorkspace({other, rocket}, workspace.name));
  CHECK(!gameOnWorkspace({rocket}, "another"));
  CHECK(!gameOnWorkspace({}, workspace.name));
  other["focusHistoryID"] = 0;
  CHECK(!gameOnWorkspace({rocket, other}, workspace.name));
  rocket["hidden"] = true;
  CHECK(!gameOnWorkspace({rocket}, workspace.name));
  rocket["hidden"] = false;
  monitor["focused"] = true;
  const auto returning = visibleWorkspace({monitor}, "DP-2");
  CHECK(returning.focused && returning.name == "game");
  // A foreground terminal on the game workspace must still hide Settings.
  CHECK(workspaceFocus(returning, {rocket, other}, true, true) ==
        Window::Other);
  CHECK(workspaceFocus(returning, {rocket}, false, false) == Window::Other);
  CHECK(workspaceFocus({"desktop", true}, {rocket}, true, true) ==
        Window::Other);
  CHECK(workspaceFocus(workspace, {rocket}, false, false) == Window::Passive);
  CHECK(workspaceFocus(returning, {rocket}, true, false) == Window::Passive);
  CHECK(workspaceFocus(returning, {rocket}, true, true) == Window::Game);
  monitor["focused"] = false;
  monitor["specialWorkspace"] = QJsonObject{{"name", "special:term"}};
  CHECK(visibleWorkspace({monitor}, "DP-2").name.isEmpty());
  CHECK(visibleWorkspace({monitor}, "DP-3").name.isEmpty());

  Gate gate;
  int changes = 0;
  gate.changed = [&](bool) { ++changes; };
  gate.update(Window::Overlay);
  CHECK(!gate.active && changes == 0);
  auto stale = gate.revision;
  gate.update(Window::Other);
  gate.reply(stale, true);
  CHECK(!gate.active);
  gate.reply(gate.revision, true);
  gate.update(Window::Overlay);
  gate.update(Window::Game);
  CHECK(gate.active && changes == 1);
  gate.update(Window::Other);
  gate.update(Window::Overlay);
  CHECK(!gate.active && changes == 2);
  gate.update(Window::Passive);
  CHECK(!gate.hudVisible);
  gate.update(Window::Game);
  gate.update(Window::Passive);
  CHECK(!gate.active && gate.hudVisible);
  auto pending = gate.revision;
  gate.update(Window::Game);
  gate.reply(pending, false);
  CHECK(gate.active && gate.hudVisible);
  gate.update(Window::Passive);
  gate.update(Window::Other);
  CHECK(!gate.active && !gate.hudVisible);
#ifdef Q_OS_WIN
  const QRect display(-1920, 0, 1920, 1080);
  const QRect splash(-1360, 320, 800, 440);
  CHECK(windowsGameWindow(u"SplashScreen", true, splash, display) == Window::Other);
  CHECK(windowsGameWindow(u"Popup", false, splash, display) == Window::Other);
  CHECK(windowsGameWindow(u"Game", false, display.translated(400, 0), display) ==
        Window::Other);
  CHECK(windowsGameWindow(u"Game", false, display, display) == Window::Game);
  CHECK(windowsGameWindow(u"Game", true, {}, display) == Window::Other);
  CHECK(logicalClient({-1795, 75, 1600, 900}, display.topLeft(), 1.25) ==
        QRect(100, 60, 1280, 720));
  CHECK(logicalClient({-2010, 0, 1920, 1080}, display.topLeft(), 1.5) ==
        QRect(-60, 0, 1280, 720));
  const auto startup = windowsGameWindow(u"Game", true, {-1600, 180, 1280, 720}, display);
  CHECK(startup == Window::WindowedGame);
  int opens = 0;
  gate.redraw = [&] { opens += gate.autoOpenPanels; };
  gate.update(windowsFocus(startup, false, false));
  CHECK(gate.active && !gate.autoOpenPanels && opens == 0);
  const int beforeResize = changes;
  gate.update(windowsFocus(Window::Game, false, false));
  gate.update(windowsFocus(Window::Game, false, false));
  CHECK(opens == 1 && changes == beforeResize);
  gate.update(windowsFocus(Window::Overlay, true, false));
  CHECK(gate.active && gate.hudVisible);
  const int beforeSwitch = changes;
  gate.update(windowsFocus(Window::Other, true, true));
  gate.update(windowsFocus(Window::Other, true, true));
  CHECK(!gate.active && gate.hudVisible && changes == beforeSwitch + 1);
  // Clicking directly back into the panel restores the overlay shortcuts.
  gate.update(windowsFocus(Window::Overlay, true, false));
  CHECK(gate.active && gate.hudVisible && changes == beforeSwitch + 2);
  gate.update(windowsFocus(Window::Other, true, false));
  CHECK(!gate.active && !gate.hudVisible);
  gate.update(windowsFocus(Window::Other, true, true));
  CHECK(!gate.hudVisible);
  gate.update(windowsFocus(Window::Game, false, false));
  gate.update(windowsFocus(Window::Other, true, true));
  // The game was minimized while the other display still had focus.
  gate.update(windowsFocus(Window::Other, false, true));
  CHECK(!gate.active && !gate.hudVisible);
#endif
  return 0;
}

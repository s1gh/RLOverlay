#include "hyprfocus.h"
#include <cstdio>
using namespace Focus;
#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      fprintf(stderr, "Failed at line %d: %s\n", __LINE__, #condition);        \
      return 1;                                                                \
    }                                                                          \
  } while (false)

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
  auto workspace = passiveWorkspace({monitor}, "DP-2");
  CHECK(workspace == "game");
  CHECK(gameOnWorkspace({other, rocket}, workspace));
  CHECK(!gameOnWorkspace({rocket}, "another"));
  CHECK(!gameOnWorkspace({}, workspace));
  other["focusHistoryID"] = 0;
  CHECK(!gameOnWorkspace({rocket, other}, workspace));
  rocket["hidden"] = true;
  CHECK(!gameOnWorkspace({rocket}, workspace));
  monitor["focused"] = true;
  CHECK(passiveWorkspace({monitor}, "DP-2").isEmpty());
  monitor["focused"] = false;
  monitor["specialWorkspace"] = QJsonObject{{"name", "special:term"}};
  CHECK(passiveWorkspace({monitor}, "DP-2").isEmpty());
  CHECK(passiveWorkspace({monitor}, "DP-3").isEmpty());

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
  return 0;
}

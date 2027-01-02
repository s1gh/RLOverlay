#include "plugin.h"
#include "platform.h"
#include <QApplication>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>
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
  app.setApplicationVersion(RLO_VERSION);
  Api api;
  Motion motion;
  for (const auto &id :
       {"scoreboard", "shots", "session", "demos", "rivals", "velocity"}) {
    Plugin widget(QString("plugins/") + id, api, true, motion,
                  {{"enabled", true}});
    if (!widget.error.isEmpty() || widget.resizeMode != ResizeMode::Responsive)
      qFatal("Failed to load responsive widget %s", id);
    widget.deliver("Preview", {}, false);
    const auto base = widget.original.size();
    for (const QSize size :
         {QSize(qRound(base.width() * .5), base.height() * 3),
          QSize(base.width() * 3, qRound(base.height() * .5)), QSize(180, 160),
          base}) {
      widget.place({QPoint(), size});
      if (!widget.error.isEmpty() || widget.size() != size ||
          !hasPixels(widget))
        qFatal("Failed to render %s at %dx%d", id, size.width(), size.height());
      auto box = [&](const char *name) {
        return widget.findChild<QLabel *>(name)->geometry();
      };
      if (widget.id == "velocity" && size == QSize(972, 48)) {
        if (box("speed").right() >= box("bolt").left() ||
            box("peak").right() >= box("target").left() ||
            box("peak").center().y() != box("goal").center().y() ||
            box("track").width() != size.width() ||
            box("track").bottom() != size.height() - 1)
          qFatal("Wide Velocity should show one row above a full-width meter");
      }
      if (widget.id == "rivals" &&
          (box("row8").right() != size.width() - 1 ||
           box("steam1").width() != box("steam1").height()))
        qFatal("Roster should span the frame and keep square icons");
      if (widget.id == "rivals" && size == QSize(972, 157)) {
        if (box("row1").top() != box("row2").top() ||
            box("row2").left() <= box("row1").right() ||
            box("row3").top() <= box("row1").bottom() ||
            box("row8").height() < 30 || box("row8").bottom() >= size.height())
          qFatal("Wide roster should fit two columns of four readable rows");
        // An odd roster leaves a vacant slot beside an occupied one.
        const auto last = box("row8");
        for (auto *label : widget.findChildren<QLabel *>())
          if (last.contains(label->geometry().center()))
            label->hide();
        const auto point = last.center();
        if (widget.grab().toImage().pixelColor(point).alpha() ||
            !widget.editorImage().toImage().pixelColor(point).alpha())
          qFatal("Editor should show a placeholder beside the last player");
        widget.deliver("Preview", {}, false);
      }
      if (widget.id == "rivals" && size == QSize(162, 942) &&
          box("platform1").top() - box("steam1").bottom() > 4)
        qFatal("Platform caption separated from its icon");
      if (widget.id == "rivals" && size == QSize(162, 942)) {
        if (box("banner").height() > 50 ||
            box("count1").top() <= box("name1").bottom())
          qFatal(
              "Tall roster should stack player details under a short header");
        if (box("banner").top() != 0 || box("row1").height() > 55 ||
            box("row8").bottom() > 492 || box("row8").height() < 53)
          qFatal("Tall roster should stay top-aligned with compact rows");
        widget.deliver("MatchReset", {}, false);
        const auto point = box("row8").center();
        if (widget.grab().toImage().pixelColor(point).alpha() ||
            !widget.editorImage().toImage().pixelColor(point).alpha())
          qFatal("Reserved roster slots should only appear in edit mode");
        widget.deliver("Preview", {}, false);
      }
      if (widget.id == "session" && size == QSize(162, 360)) {
        const auto heading = box("flag").united(box("heading"));
        if (qAbs(heading.center().x() - widget.rect().center().x()) > 1 ||
            box("wins").bottom() >= box("losses").top() ||
            box("losses").bottom() >= box("rate").top() ||
            box("rate").bottom() >= box("shield").top() ||
            box("shield").width() < 135 ||
            box("caption").bottom() >= box("strip").top() ||
            size.height() - box("strip").bottom() > 8)
          qFatal("Portrait session should stack stats above the badge and "
                 "history");
      }
      if (widget.id == "session" && size == QSize(972, 60) &&
          (box("flag").left() < 12 || box("cup").left() < 12 ||
           box("r1").left() <= box("caption").right() ||
           box("r5").top() <= box("r1").bottom()))
        qFatal("Wide results should sit beside the streak in two rows");
      if (widget.id == "session" && box("r1").intersects(box("r5")))
        qFatal("Overlapping results in Session Tracker");
      if (widget.id == "demos" && box("rank").intersects(box("last")))
        qFatal("Overlapping rank and victim in Demolition Derby");
      if (widget.id == "shots" &&
          qAbs(box("target").right() - box("title").left()) > 8)
        qFatal("Shot Tracker heading separated from its icon");
      if (widget.id == "shots" && size == QSize(132, 132) &&
          (box("left").center().y() - box("title").center().y() > 30 ||
           box("rail").bottom() < size.height() - 9 ||
           widget.findChild<QLabel *>("left")->font().pixelSize() < 25))
        qFatal("Compact shots should group large totals with their heading");
      if (widget.id == "shots" && size == QSize(792, 22)) {
        widget.deliver("TeamShotsChanged", {{"blue", 2}, {"orange", 4}}, false);
        const auto bar = box("rail");
        if (widget.findChild<QLabel *>("left")->font().pixelSize() < 18 ||
            widget.findChild<QLabel *>("title")->font().pixelSize() < 12 ||
            bar.height() < 4 || bar.left() != 0 ||
            bar.width() != size.width() || bar.bottom() != size.height() - 1 ||
            box("track") != bar || box("share").left() != 0 ||
            box("share").width() != 264 || box("title").bottom() >= bar.top())
          qFatal("Wide shot totals and heading should fit above the full-width "
                 "bar");
        // The panel must reach both ends of the bar, even at its bottom edge.
        const auto image = widget.grab().toImage();
        const int y = qRound(bar.top() * image.devicePixelRatio()) - 1;
        if (image.pixelColor(0, y).alpha() < 230 ||
            image.pixelColor(image.width() - 1, y).alpha() < 230)
          qFatal("Wide shot bar extends beyond its background");
        widget.deliver("TeamShotsChanged", {{"blue", 0}, {"orange", 0}}, false);
        if (box("share").width() || box("track").width())
          qFatal("Empty shot totals should leave only the neutral rail");
      }
      if (widget.id == "shots") {
        widget.deliver("TeamShotsChanged", {{"blue", 1}, {"orange", 3}}, false);
        if (box("rail") != box("track") ||
            box("share").x() != box("rail").x() ||
            box("share").width() != qRound(box("rail").width() * .25))
          qFatal("Shot share lost its alignment");
      }
      if (widget.id == "shots" && box("target").intersects(box("right")))
        qFatal("Overlapping Shot Tracker icon and total");
    }
  }
  Plugin scoreboard("plugins/scoreboard", api, false, motion);
  if (!scoreboard.error.isEmpty())
    qFatal("Cannot load scoreboard plugin");
  scoreboard.place(scoreboard.original);
  auto *clock = scoreboard.findChild<QLabel *>("clock");
  auto *phase = scoreboard.findChild<QLabel *>("phase");
  auto *blue = scoreboard.findChild<QLabel *>("blue");
  auto *orange = scoreboard.findChild<QLabel *>("orange");
  const auto field = [&](const char *name) {
    return scoreboard.findChild<QLabel *>(name);
  };
  if (scoreboard.defaultBounds({1920, 1080}, {1920, 1080}) !=
          QRect(622, 0, 676, 131) ||
      scoreboard.defaultBounds({1920, 1080}, {960, 540}) !=
          QRect(311, 0, 338, 66))
    qFatal("Scoreboard should follow the top center of the game area");
  const QJsonObject scorer{{"team", 0}, {"name", "Alex"}};
  api.state = {{"Game", QJsonObject{{"TimeSeconds", 156.7}}},
               {"Players", QJsonArray{QJsonObject{{"TeamNum", 0}, {"Shots", 5}},
                                      QJsonObject{{"TeamNum", 0}, {"Shots", 4}},
                                      QJsonObject{{"TeamNum", 1}, {"Saves", 5}}}}};
  scoreboard.deliver("MatchChanged", {{"seconds", 156}}, false);
  scoreboard.deliver("GoalScored",
                     {{"ball", QJsonObject{{"speed", 113.7}}},
                      {"scorer", scorer},
                      {"scoringTeam", scorer["team"]}},
                     false);
  if (!scoreboard.error.isEmpty() || field("stamp")->text() != "2:36" ||
      field("speed")->text() != "114" || field("scorer")->text() != "Alex" ||
      field("blueShots")->text() != "9" || field("orangeSaves")->text() != "5" ||
      field("goal1")->isHidden() || field("latest")->geometry().center().x() !=
                                       field("goal1")->geometry().center().x())
    qFatal("Goal detail incorrect: %s", qPrintable(scoreboard.error));
  const auto marker = field("goal1")->geometry();
  api.state["Game"] = QJsonObject{{"TimeSeconds", 140}};
  scoreboard.deliver("GoalScored",
                     {{"ball", QJsonObject{}},
                      {"scoringTeam", 1},
                      {"scorer", QJsonObject{{"team", 1}, {"name", "River"}}}},
                     false);
  if (field("goal2")->isHidden() || field("goal2")->x() <= marker.x() ||
      field("stamp")->text() != "2:20" || field("scorer")->text() != "River" ||
      !scoreboard.error.isEmpty())
    qFatal("Second goal did not advance the timeline");
  Plugin restored("plugins/scoreboard", api, false, motion, {}, scoreboard.memory);
  restored.deliver("Loaded", {}, false);
  if (!restored.error.isEmpty() ||
      restored.findChild<QLabel *>("goal1")->isHidden() ||
      restored.findChild<QLabel *>("scorer")->text() != "River")
    qFatal("Reload lost goal history");
  api.state = {};
  scoreboard.deliver("MatchChanged", {{"seconds", 134}, {"isReplay", true}}, false);
  if (field("blueShots")->text() != "9" || marker != field("goal1")->geometry() ||
      field("cursor")->x() <= marker.right())
    qFatal("Goal replay changed totals or moved an existing goal");
  scoreboard.place({0, 0, 792, 41});
  if (!field("goal1")->geometry().isEmpty())
    qFatal("Timeline leaked into score-only view");
  scoreboard.deliver("MatchChanged", {{"seconds", 705}, {"isOvertime", true}},
                     false);
  if (clock->text() != "11:45" || clock->font().pixelSize() < 30 ||
      clock->palette().color(QPalette::WindowText) != QColor("#ffdc76") ||
      phase->height() > 2 || blue->font().pixelSize() < 35 ||
      blue->geometry().center().x() < 200 ||
      orange->geometry().center().x() > 592)
    qFatal(
        "Wide scoreboard should group large scores around the overtime clock");
  scoreboard.place({0, 0, 132, 246});
  if (phase->height() < 15 || phase->text() != "OVERTIME" ||
      clock->palette().color(QPalette::WindowText) == QColor("#ffdc76"))
    qFatal("Switching to portrait should restore the regular clock and phase");
  if (orange->y() <= clock->y())
    qFatal("Portrait scoreboard did not stack scores");
  scoreboard.place(scoreboard.original);
  if (field("goal1")->geometry() != marker)
    qFatal("Goal marker did not survive a resize");
  scoreboard.deliver("MatchReset", {}, false);
  if (!field("goal1")->isHidden() || !field("stamp")->text().isEmpty() ||
      !field("latest")->isHidden() || !scoreboard.error.isEmpty())
    qFatal("Scoreboard history survived a reset");

  // A goal at 4:32 used to land six pixels ahead of the clock cursor.
  scoreboard.memory.match = {};
  int slot = 0;
  for (int seconds : {300, 272, 150, 28, 0}) {
    api.state = {{"Game", QJsonObject{{"TimeSeconds", seconds + 0.3}}}};
    scoreboard.deliver("MatchChanged", {{"seconds", seconds}}, false);
    scoreboard.deliver("GoalScored",
                       {{"ball", QJsonObject{}},
                        {"scorer", scorer},
                        {"scoringTeam", scorer["team"]}},
                       false);
    auto *goal = scoreboard.findChild<QLabel *>(QString("goal%1").arg(++slot));
    for (QSize size : {QSize(676, 131), QSize(845, 164), QSize(760, 131)}) {
      scoreboard.place({QPoint(), size});
      const int center = field("cursor")->geometry().center().x();
      if (!goal || goal->isHidden() || goal->geometry().center().x() != center ||
          field("latest")->geometry().center().x() != center ||
          qAbs(field("elapsed")->geometry().right() - center) > 1 ||
          field("start")->isHidden() || field("end")->isHidden() ||
          (seconds == 272 && field("stamp")->text() != "4:32"))
        qFatal("Goal cursor mismatch at %d seconds, width %d", seconds,
               size.width());
    }
  }
  // A crowded rail and long names must leave the goal time and speed intact.
  scoreboard.place(scoreboard.original);
  scoreboard.memory.match = {};
  scoreboard.deliver("MatchReset", {}, false);
  if (field("empty")->isHidden() || !field("scorer")->isHidden())
    qFatal("Empty scoreboard showed stale goal details");

  api.state["Players"] = QJsonArray{QJsonObject{{"TeamNum", 1}, {"Saves", 2}}};
  const QString playerName = "RoundhouseKickEnthusiast";
  auto goalBy = [&](const QString &name) {
    scoreboard.deliver("GoalScored",
                       {{"scorer", QJsonObject{{"name", name}}},
                        {"scoringTeam", 0},
                        {"ball", QJsonObject{{"speed", 98}}}},
                       false);
  };
  for (int seconds : {294, 282, 269, 256, 244, 232, 219, 207, 194}) {
    api.state["Game"] = QJsonObject{{"TimeSeconds", seconds}};
    goalBy(playerName);
  }
  scoreboard.deliver(
      "MatchChanged",
      {{"seconds", 170}, {"score", QJsonObject{{"blue", 9}, {"orange", 0}}}},
      false);
  scoreboard.deliver("TeamShotsChanged", {{"blue", 11}, {"orange", 0}}, false);
  if (!field("empty")->isHidden() || field("scorer")->isHidden() ||
      field("scorer")->text() != playerName ||
      field("stamp")->text() != "3:14" || field("speed")->text() != "98" ||
      field("rail")->width() < 480 || field("scorer")->width() < 300 ||
      !scoreboard.error.isEmpty())
    qFatal("Goal ribbon lost match details: %s", qPrintable(scoreboard.error));
  if (auto path = qEnvironmentVariable("TEST_RIBBON_PNG"); !path.isEmpty())
    if (!scoreboard.grab().save(path))
      qFatal("Could not save scoreboard preview");
  const auto stamp = field("stamp")->geometry();
  goalBy(QString(64, 'W'));
  if (!field("scorer")->text().endsWith(QChar(0x2026)) ||
      field("stamp")->geometry() != stamp)
    qFatal("Long scorer displaced the goal time");
  for (QSize size :
       {QSize(338, 66), QSize(676, 131), QSize(760, 131), QSize(845, 164)}) {
    scoreboard.place({QPoint(), size});
    if (field("scorer")->y() <= field("goal1")->geometry().bottom() ||
        field("scorer")->geometry().right() >= field("stamp")->x() ||
        field("stamp")->geometry().right() >= field("speed")->x() ||
        field("scorer")->fontMetrics().horizontalAdvance(
            field("scorer")->text()) > field("scorer")->width())
      qFatal("Goal ribbon overlap at width %d", size.width());
  }
  api.state = {};
  scoreboard.place(scoreboard.original);

  QTemporaryDir dir;
  auto write = [&](QString name, QByteArray contents) {
    QFile file(dir.filePath(name));
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(contents) != contents.size())
      qFatal("Failed to create test plugin");
  };
  write("style.qss", "");
  write("main.lua", "rl.on('MatchChanged', function() end)");
  write(
      "plugin.json",
      R"({"api":1,"width":100,"height":80,"labels":[{"id":"icon","w":20,"h":20}]})");
  Plugin basic(dir.path(), api, false, motion);
  basic.place({0, 0, 200, 80});
  if (!basic.error.isEmpty() || basic.size() != QSize(100, 80))
    qFatal("Default resize distorted the widget");
  write("plugin.json", R"({
    "api":1,"width":120,"height":60,"resizeMode":"responsive",
    "layout":{"padding":4,"gap":2,"children":[{"id":"a"},{"id":"b","grow":2}]},
    "portrait":{"width":60,"height":120,"layout":{"direction":"column"}}
  })");
  Plugin flow(dir.path(), api, false, motion);
  if (!flow.error.isEmpty())
    qFatal("%s", qPrintable(flow.error));
  auto *a = flow.findChild<QLabel *>("a");
  auto *b = flow.findChild<QLabel *>("b");
  if (a->geometry() != QRect(4, 4, 37, 52) ||
      b->geometry() != QRect(43, 4, 73, 52))
    qFatal("Row failed to distribute remaining space");
  flow.place({0, 0, 60, 120});
  if (a->geometry() != QRect(4, 4, 52, 37) ||
      b->geometry() != QRect(4, 43, 52, 73))
    qFatal("Direction override did not preserve weights");
  flow.place({0, 0, 240, 60});
  if (b->geometry().right() != 235 || b->x() != a->geometry().right() + 3)
    qFatal("Row failed to expand at fixed height");
  write("plugin.json", R"({
    "api":1,"width":120,"height":60,"resizeMode":"responsive",
    "layout":{"children":[{"group":"pair","children":[{"id":"points","repeat":2}]}]},
    "portrait":{"width":60,"height":120,"layout":{"children":[{"use":"pair","direction":"column"}]}}
  })");
  Plugin pair(dir.path(), api, false, motion);
  auto *second = pair.findChild<QLabel *>("points2");
  if (!pair.error.isEmpty() || !second ||
      second->geometry() != QRect(60, 0, 60, 60))
    qFatal("Repeated labels should have numbered IDs");
  pair.place({0, 0, 60, 120});
  if (second->geometry() != QRect(0, 60, 60, 60))
    qFatal("Reusing a group should preserve IDs and accept overrides");
  for (auto children :
       {R"(["a","a"])", R"([{"id":"a","size":200}])", R"([])",
        R"([{"use":"missing"}])",
        R"([{"direction":"column","columns":2,"children":["a"]}])",
        R"([{"id":"x","repeat":33}])",
        R"([{"repeat":2,"children":[{"id":"x","repeat":2}]}])"}) {
    write("plugin.json",
          QByteArray(
              R"({"api":1,"width":100,"height":50,"layout":{"children":)") +
              children + "}}");
    Plugin bad(dir.path(), api, false, motion);
    if (!bad.error.startsWith("plugin.json:"))
      qFatal("Invalid layout accepted");
  }
  write("plugin.json", R"({
    "api":1,"width":120,"height":60,"resizeMode":"responsive",
    "layout":{"children":["score","title"]},
    "wide":{"above":4,"layout":{"children":["scroe","title"]}}
  })");
  Plugin typo(dir.path(), api, false, motion);
  if (!typo.error.contains("wide: Unknown label scroe"))
    qFatal("Layout errors should identify the variant and misspelled ID");

  write(
      "plugin.json",
      R"({"api":1,"width":120,"height":60,"layout":{"children":["score","title"]}})");
  write("main.lua", R"(
    rl.on("Loaded", function() return {score=5.0, title="01"} end)
    rl.on("Preview", function() return {scroe=6} end)
  )");
  Plugin updates(dir.path(), api, false, motion);
  updates.deliver("Loaded", {}, false);
  if (updates.findChild<QLabel *>("score")->text() != "5" ||
      updates.findChild<QLabel *>("title")->text() != "01")
    qFatal(
        "Numeric counters and explicitly formatted text should stay distinct");
  updates.deliver("Preview", {}, false);
  if (!updates.error.contains("Preview") || !updates.error.contains("scroe"))
    qFatal("Lua errors should identify the handler and misspelled label");
  write("main.lua", "rl.on('MatchChanged', function() end)");
  for (QByteArray mode : {"stretch", "responsive", "invalid"}) {
    const QByteArray portrait =
        mode == "responsive" ? R"(,"portrait":[40,10,20,20])" : "";
    write("plugin.json",
          R"({"api":1,"width":100,"height":80,"resizeMode":")" + mode +
              R"(","labels":[{"id":"icon","x":10,"y":30,"w":20,"h":20)" +
              portrait + "}]}");
    Plugin test(dir.path(), api, false, motion);
    if (mode == "invalid") {
      if (!test.error.contains("resizeMode"))
        qFatal("Invalid resize mode accepted");
      continue;
    }
    if (!test.error.isEmpty())
      qFatal("%s", qPrintable(test.error));
    auto *icon = test.findChild<QLabel *>("icon");
    test.place({0, 0, 100, 160});
    if (icon->geometry() !=
        (mode == "stretch" ? QRect(10, 60, 20, 40) : QRect(40, 30, 20, 20)))
      qFatal("Incorrect portrait layout");
    test.place({0, 0, 200, 80});
    if (icon->geometry() !=
        (mode == "stretch" ? QRect(20, 30, 40, 20) : QRect(30, 30, 20, 20)))
      qFatal("Incorrect landscape layout");
  }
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

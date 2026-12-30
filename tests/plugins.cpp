#include "plugins.h"
#include "jsonfile.h"
#include <QApplication>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QtTest/QTest>

#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      qFatal("Line %d: %s", __LINE__, #x);                                     \
  } while (false)

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QTemporaryDir tmp;
  CHECK(tmp.isValid());
  auto file = tmp.filePath("plugins.json");
  Motion motion;
  Profile profile(":memory:");
  auto &api = profile.api;
  api.player = "Steam|123|0";
  QJsonObject me{{"PrimaryId", api.player}, {"TeamNum", 0}};
  QJsonObject rival{
      {"PrimaryId", "Epic|456|0"}, {"TeamNum", 1}, {"Name", "River"}};
  QJsonObject state{{"MatchGuid", "one"}, {"Players", QJsonArray{me, rival}}};
  profile.observe("UpdateState", state);
  {
    auto legacy = tmp.filePath("legacy.json");
    QJsonObject old{
        {"encounters",
         QJsonObject{{"enabled", true},
                     {"storage", QJsonObject{{"Steam|123|0/Epic|456|0",
                                              "Fast kickoffs"}}}}},
        {"pressure", QJsonObject{{"enabled", false}}},
        {"score", QJsonObject{{"enabled", false}}},
        {"scoreboard", QJsonObject{{"enabled", true}}}};
    CHECK(saveJson(legacy, {{QDir("plugins").absolutePath(), old}}));
    Plugins m(QDir("plugins"), legacy, api, motion, {});
    CHECK(m.load().isEmpty());
    CHECK(m.execute("rivals.list").contains("Fast kickoffs"));
    CHECK(m.arguments({"plugin.disable"})["rivals"] == "Déjà Vu");
    CHECK(m.arguments({"plugin.disable"}).contains("scoreboard"));
    CHECK(m.arguments({"plugin.enable"}).contains("shots"));
  }
  {
    Plugins m(QDir("plugins"), file, api, motion, {});
    CHECK(m.load().isEmpty());
    CHECK(m.active.size() == 2 && m.commands().isEmpty());
    auto *original = m.active.front().get();
    CHECK(m.execute("plugin.enable rivals") == "Enabled rivals");
    CHECK(m.commands().contains("rivals.list"));
    CHECK(m.arguments({"rivals.note"}).contains(""));
    CHECK(m.execute("rivals.list").contains("River (0 previous matches)"));
    CHECK(m.arguments({"rivals.note"})["1"] == "River");
    CHECK(m.arguments({"rivals.note", "1"}).contains("-"));
    CHECK(m.execute("rivals.note 1 Fast kickoffs") == "Note updated");
    CHECK(m.execute("plugin.set rivals returningOnly true")
              .startsWith("Settings saved"));
    CHECK(m.execute("plugin.set rivals returningOnly 1") ==
          "Expected true or false");
    CHECK(m.execute("plugin.reload rivals") == "Reloaded rivals");
    CHECK(m.active.front().get() == original);
    CHECK(m.execute("rivals.list").contains("Fast kickoffs"));
    CHECK(m.execute("plugin.disable rivals") == "Disabled rivals");
    CHECK(m.active.size() == 2 && !m.commands().contains("rivals.list"));
    CHECK(m.execute("plugin.enable ../scoreboard").startsWith("Unknown"));
  }
  {
    state["MatchGuid"] = "two";
    profile.observe("UpdateState", state);
    Plugins m(QDir("plugins"), file, api, motion, {});
    CHECK(m.load().isEmpty() && m.active.size() == 2);
    CHECK(m.execute("plugin.enable rivals") == "Enabled rivals");
    CHECK(m.execute("plugin.settings rivals").contains("returningOnly = true"));
    CHECK(m.execute("rivals.list")
              .contains("River (1 previous match) — Fast kickoffs"));
    auto *widget = m.active.back().get();
    CHECK(widget->findChild<QLabel *>("note1")->text() == "Fast kickoffs");
    CHECK(m.execute("plugin.set rivals showNotes false")
              .startsWith("Settings saved"));
    CHECK(widget->findChild<QLabel *>("note1")->text().isEmpty());
    m.execute("plugin.reset rivals");
    CHECK(widget->findChild<QLabel *>("note1")->text() == "Fast kickoffs");
    CHECK(m.execute("rivals.note 1 -") == "Note cleared");
    CHECK(widget->findChild<QLabel *>("note1")->text().isEmpty());
    CHECK(m.execute("rivals.note").startsWith("Run rivals.list"));
  }
  {
    Plugins m(QDir("plugins"), file, api, motion, {});
    CHECK(m.load().isEmpty() && m.active.size() == 3);
    CHECK(!m.execute("rivals.list").contains("Fast kickoffs"));
    CHECK(m.execute("rivals.note 1 Defends").contains("updated"));
    CHECK(m.execute("plugin.data rivals").contains("1 saved"));
    CHECK(m.execute("rivals.reset notes").contains("Cleared 1"));
    CHECK(!m.execute("rivals.list").contains("Defends"));
    CHECK(m.execute("rivals.note 1 Another").contains("updated"));
    CHECK(m.execute("plugin.set rivals showNotes false").contains("saved"));
    CHECK(m.execute("plugin.data.reset rivals").startsWith("Cleared"));
    CHECK(m.execute("plugin.settings rivals").contains("showNotes = false"));
    CHECK(!m.execute("rivals.list").contains("Another"));
    CHECK(m.execute("rivals.note 1 Again").contains("updated"));
    m.execute("plugin.disable rivals");
    CHECK(m.execute("plugin.data rivals").contains("1 saved"));
    CHECK(m.execute("plugin.data.reset rivals").startsWith("Cleared"));
    CHECK(!m.commands().contains("rivals.list"));
    CHECK(m.execute("plugin.data rivals").contains("0 saved"));
    CHECK(m.execute("plugin.data.reset rivals extra").startsWith("Usage"));
  }
  {
    Plugins m(QDir("plugins"), file, api, motion, {});
    CHECK(m.load().isEmpty() && m.active.size() == 2);
    CHECK(m.execute("plugin.enable rivals") == "Enabled rivals");
    CHECK(!m.execute("rivals.list").contains("Again"));
    CHECK(m.execute("plugin.settings rivals").contains("showNotes = false"));
    CHECK(m.execute("rivals.note 1 Test").contains("updated"));
    CHECK(m.resetAll());
    CHECK(m.active.empty());
  }
  {
    Plugins m(QDir("plugins"), file, api, motion, {});
    CHECK(m.load().isEmpty() && m.active.size() == 2);
    CHECK(m.execute("plugin.data rivals").contains("0 saved"));
  }

  {
    api.phase = "live";
    Plugin demos("plugins/demos", api, false, motion, {{"enabled", true}});
    CHECK(demos.error.isEmpty());
    auto label = [&](QString name) { return demos.findChild<QLabel *>(name); };
    auto tick = [&](int seconds, QString phase = "live",
                    bool overtime = false) {
      demos.deliver("StateUpdated",
                    {{"matchId", "test"},
                     {"phase", phase},
                     {"seconds", seconds},
                     {"isOvertime", overtime}},
                    false);
    };
    auto hit = [&](bool mine, bool self = false) {
      demos.deliver("PlayerDemolished",
                    {{"matchId", "test"},
                     {"attacker", QJsonObject{{"isMe", mine}}},
                     {"victim", QJsonObject{{"name", "River"},
                                            {"id", "Epic|456|0"},
                                            {"isMe", self}}}},
                    false);
    };
    tick(150);
    hit(false);
    hit(true, true);
    CHECK(label("total")->text() == "0");
    hit(true);
    tick(140);
    CHECK(label("meter")->height() == 42);
    demos.place(QRect(0, 0, 648, 216));
    CHECK(label("meter")->height() == 84);
    tick(120, "replay");
    tick(110, "countdown");
    tick(100, "paused");
    CHECK(label("meter")->height() == 84);
    tick(91);
    hit(true);
    CHECK(label("rank")->text() == "DOUBLE TAP");
    for (int i = 0; i < 3; ++i)
      hit(true);
    CHECK(label("combo")->property("state") == "flare");
    CHECK(label("rank")->text() == "UNREAL");
    tick(0, "live", true);
    tick(20, "live", true);
    CHECK(label("meter")->height() == 0);
    CHECK(label("rank")->text() == "UNREAL");
    tick(21, "live", true);
    CHECK(label("rank")->text() == "READY");
    hit(true);
    CHECK(label("combo")->text() == "×1");
    CHECK(demos.runCommand("stats", "").contains("6 demolitions   Best ×5"));
    tick(41, "live", true);
    hit(true); // A hit during the hold starts a fresh streak.
    CHECK(label("combo")->text() == "×1" &&
          label("rank")->text() == "IGNITION");
    const QStringList titles{
        "DOUBLE TAP",   "TRIFECTA",         "RAMPAGE",  "UNREAL",
        "NO MERCY",     "FORFEIT INCOMING", "MASSACRE", "ROAD RAGE",
        "BLACKLISTED",  "MENACE",           "TOXIC",    "BAD OMEN",
        "NEMESIS",      "VENDETTA",         "UNHINGED", "CALAMITY",
        "ANNIHILATION", "EXTINCTION",       "WAR CRIME"};
    demos.show();
    QSet<QString> lateStages;
    for (const auto &title : titles) {
      if (title == "WAR CRIME") {
        demos.deliver("PlayerDemolished",
                      {{"matchId", "test"},
                       {"attacker", QJsonObject{{"isMe", true}}},
                       {"victim", QJsonObject{{"name", "River"}}}},
                      true);
        auto *effect =
            dynamic_cast<LabelEffect *>(label("combo")->graphicsEffect());
        CHECK(effect && effect->impact == 4 && effect->isEnabled());
        CHECK(!demos.grab().isNull());
      } else
        hit(true);
      CHECK(label("rank")->text() == title);
      CHECK(label("finale")->isVisible() == (title == "WAR CRIME"));
      if (title == "BLACKLISTED" || !lateStages.isEmpty())
        lateStages.insert(label("combo")->property("state").toString());
    }
    CHECK(lateStages.size() == 11 && label("combo")->text() == "×20");
    const QString longName = "RocketLeagueChampion_ReallyLongName_123456789";
    demos.deliver("PlayerDemolished",
                  {{"matchId", "test"},
                   {"attacker", QJsonObject{{"isMe", true}}},
                   {"victim", QJsonObject{{"name", longName}}}},
                  false);
    CHECK(label("rank")->text() == "WAR CRIME");
    CHECK(label("last")->text().endsWith("…"));
    CHECK(label("last")->fontMetrics().horizontalAdvance(
              label("last")->text()) <= label("last")->width());
    auto largeText = label("last")->text();
    demos.place(demos.original);
    CHECK(label("last")->text().endsWith("…"));
    CHECK(label("last")->text() == label("last")->fontMetrics().elidedText(
                                       longName, Qt::ElideRight, 125));
    demos.place(QRect(0, 0, 648, 216));
    CHECK(label("last")->font().pixelSize() == 24);
    CHECK(label("last")->text() == largeText);
    demos.show();
    demos.deliver("MatchPhaseChanged", {{"phase", "live"}}, true);
    CHECK(QTest::qWaitFor([&] { return label("meter")->height() < 168; }, 500));
    const int frozen = label("meter")->height();
    demos.deliver("MatchPhaseChanged", {{"phase", "paused"}}, true);
    QTest::qWait(180);
    CHECK(label("meter")->height() == frozen);
    demos.deliver("MatchDestroyed", {}, false);
    CHECK(label("total")->text() == "0");
    CHECK(label("last")->text().isEmpty() && label("finale")->isHidden());
    CHECK(demos.error.isEmpty());
    const auto prefix = api.player + "/";
    const auto lifetime = demos.storage.value(prefix + "total").toInt();
    CHECK(lifetime > 0 && demos.storage.value(prefix + "best").toInt() == 21);
    demos.storage["Steam|987|0/best"] = 17;
    CHECK(demos.runCommand("reset", "best").contains("cleared"));
    CHECK(label("best")->text() == "BEST   ×0");
    CHECK(demos.storage.value(prefix + "total").toInt() == lifetime);
    hit(true);
    CHECK(demos.runCommand("reset", "total").contains("cleared"));
    CHECK(demos.storage.value(prefix + "best").toInt() == 1);
    CHECK(!demos.storage.contains(prefix + "total"));
    CHECK(demos.storage.contains(prefix + "rival/Epic|456|0"));
    CHECK(demos.runCommand("reset", "all").contains("cleared"));
    CHECK(demos.storage.size() == 1 &&
          demos.storage["Steam|987|0/best"].toInt() == 17);
    CHECK(label("total")->text() == "0");

    Plugin session("plugins/session", api, false, motion, {{"enabled", true}});
    CHECK(session.complete("preview", "").contains("off"));
    CHECK(session.complete("preview", "WW").isEmpty());
    CHECK(session.complete("reset", "").isEmpty());
    CHECK(session.error.isEmpty());
    session.show();
    auto field = [&](QString id) { return session.findChild<QLabel *>(id); };
    auto outcome = [&](int n, bool win) {
      session.deliver("MatchEnded",
                      {{"matchId", QString::number(n)}, {"won", win}}, true);
    };
    outcome(1, true);
    outcome(1, false);
    CHECK(field("wins")->text() == "1" && field("losses")->text() == "0");
    CHECK(field("r8")->text() == "W" && field("r7")->text().isEmpty());
    auto saved = session.storage;
    CHECK(session.runCommand("preview", "WLWWWWW").startsWith("Preview"));
    CHECK(field("heading")->text() == "PREVIEW" && field("storm")->isVisible());
    CHECK(field("rate")->text() == "86%" &&
          field("best")->text() == "BEST   5");
    CHECK(session.runCommand("preview", "invalid").startsWith("Use "));
    CHECK(session.storage == saved);
    session.runCommand("preview", "off");
    CHECK(field("heading")->text() == "SESSION" &&
          field("wins")->text() == "1");
    for (int n = 2; n <= 10; ++n) {
      outcome(n, true);
      QString stage = n >= 10  ? "crown"
                      : n >= 7 ? "flame"
                      : n >= 5 ? "storm"
                      : n >= 3 ? "wings"
                               : "shield";
      CHECK(field(stage)->isVisible());
      CHECK(field("streak")->text() == QString::number(n));
    }
    CHECK(field("r1")->text() == "W");
    session.runCommand("preview", "LL");
    outcome(11, false);
    CHECK(field("heading")->text() == "SESSION");
    CHECK(field("r8")->text() == "L" && field("r7")->text() == "W");
    CHECK(field("rate")->text() == "91%" &&
          field("best")->text() == "BEST   10");
    CHECK(field("shield")->isVisible() && field("crown")->isHidden());
    CHECK(field("caption")->text() == "LOSS STREAK");
    auto originalId = api.player;
    api.player = "Steam|888|0";
    session.deliver("IdentityChanged", {}, false);
    CHECK(field("wins")->text() == "0" &&
          field("caption")->text() == "NO STREAK");
    api.player = originalId;
    session.deliver("IdentityChanged", {}, false);
    CHECK(field("wins")->text() == "10" && field("losses")->text() == "1");
    CHECK(session.runCommand("reset", "") == "Session reset");
    CHECK(field("wins")->text() == "0" && field("losses")->text() == "0");
    CHECK(session.storage.isEmpty());
  }

  QDir root(tmp.filePath("scripts"));
  auto write = [&](QString name, QByteArray content) {
    QFile f(root.filePath(name));
    CHECK(f.open(QIODevice::WriteOnly) && f.write(content) == content.size());
  };
  for (QString id : {"alpha", "beta"}) {
    CHECK(root.mkpath(id));
    write(id + "/style.qss", "");
    write(
        id + "/plugin.json",
        R"({"api":1,"width":120,"height":30,"settings":{"count":1,"name":"test"},"labels":[{"id":"title","w":120,"h":30}]})");
    write(id + "/main.lua", R"(
      rl.registerCommand("write","Record text",function(args)
        rl.store.set("value",args)
        rl.store.set("count",rl.setting("count"))
        rl.store.set("flag",false)
        return {title=args}
      end)
      rl.registerCommand("read","Read text",function()
        return rl.store.get("value") or "empty"
      end)
      rl.registerCommand("check","Check values",function()
        assert(rl.store.get("count")==3 and rl.store.get("flag")==false)
        return rl.setting("name")
      end)
    )");
  }
  Plugins m(root, file, api, motion, {});
  CHECK(m.load().isEmpty());
  CHECK(m.execute("plugin.set alpha count nan") == "Expected a number");
  m.execute("plugin.set alpha count 3");
  m.execute("plugin.set alpha name new name");
  m.execute("alpha.write hello");
  CHECK(m.active.front()->findChild<QLabel *>("title")->text() == "hello");
  CHECK(m.execute("beta.read") == "empty");
  CHECK(m.execute("plugin.reload alpha") == "Reloaded alpha");
  CHECK(m.execute("alpha.check") == "new name");
  CHECK(m.execute("alpha.read") == "hello");
  write("alpha/main.lua", "rl.store.set('value','bad')\nerror('broken')");
  CHECK(m.execute("plugin.reload alpha").contains("broken"));
  CHECK(m.execute("plugin.reload").contains("broken"));
  CHECK(m.execute("alpha.read") == "hello");
  CHECK(m.execute("plugin.disable alpha") == "Disabled alpha");
  CHECK(m.load().isEmpty());
  CHECK(m.execute("plugin.enable alpha").contains("broken"));
  CHECK(!m.commands().contains("alpha.read"));
}

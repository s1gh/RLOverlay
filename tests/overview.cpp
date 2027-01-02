#include "check.h"
#include "manifest.h"
#include "overviewform.h"
#include "package.h"
#include "plugins.h"
#include <QApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>

static QByteArray read(const QString &path) {
  QFile file(path);
  CHECK(file.open(QIODevice::ReadOnly));
  return file.readAll();
}
static void write(const QString &path, const QByteArray &data) {
  QFile file(path);
  CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
  CHECK(file.write(data) == data.size());
}
static void copyPlugin(const QString &source, const QDir &dest) {
  CHECK(dest.mkpath("."));
  for (const auto &file : QDir(source).entryList(QDir::Files))
    CHECK(QFile::copy(QDir(source).filePath(file), dest.filePath(file)));
}

static void upgrade() {
  QTemporaryDir tmp;
  CHECK(tmp.isValid());
  QDir source(tmp.filePath("bingo"));
  copyPlugin("plugins/bingo", source);
  auto spec =
      QJsonDocument::fromJson(read(source.filePath("plugin.json"))).object();
  spec["version"] = "999.0.0";
  spec["settings"] = QJsonObject{{"highlight", true}};
  write(source.filePath("plugin.json"), QJsonDocument(spec).toJson());
  const auto path = source.filePath("overview.json");
  auto overview = QJsonDocument::fromJson(read(path)).object();
  auto components = overview["components"].toArray();
  auto selector = components[0].toObject();
  auto modes = selector["options"].toArray();
  auto extra = modes.first().toObject();
  extra["value"] = "newmode";
  extra["label"] = "New mode";
  auto card = extra["card"].toObject();
  card["title"] = "A new challenge";
  extra["card"] = card;
  modes.append(extra);
  selector["options"] = modes;
  components[0] = selector;
  auto playlist = components[1].toObject();
  auto options = playlist["options"].toArray();
  auto doubles = options.takeAt(1).toObject();
  doubles["label"] = "Doubles";
  options.prepend(doubles);
  playlist["options"] = options;
  components[1] = playlist;
  overview["components"] = components;
  const auto data = QJsonDocument(overview).toJson();
  write(path, data);
  const auto archive = tmp.filePath("bingo.rlplugin");
  CHECK(PluginPackage::pack(source.path(), archive).isEmpty());
  const auto store = tmp.filePath("store");
  CHECK(QDir().mkpath(store));
  Api api;
  Motion motion;
  Plugins host(QDir("plugins"), tmp.filePath("prefs.json"), api, motion, {},
               store);
  CHECK(host.load("bingo", true).isEmpty());
  CHECK(host.find("bingo")->overview.modes.size() == 4);
  CHECK(host.install(read(archive), "bingo", "999.0.0").isEmpty());
  const auto &updated = *host.find("bingo");
  CHECK(updated.overview.modes.size() == 5);
  QScrollArea scroll;
  auto values = updated.settings;
  values["room.playlist"] = "2";
  values["room.difficulty"] = "standard";
  OverviewForm form(
      updated, themes[0], &scroll, values, [](QString, QString) {},
      [](QString) {});
  form.show();
  auto *pick = form.findChild<QPushButton *>("bingo-room.playlist-2");
  CHECK(pick && pick->isChecked() && pick->text() == "Doubles");
  CHECK(form.value("room.playlist") == "2");
  CHECK(form.findChild<QPushButton *>("option-highlight"));
  form.findChild<QPushButton *>("bingo-newmode")->click();
  CHECK(form.value("room.mode") == "newmode");
  CHECK(form.findChild<QLabel *>("overviewHeading")->text() ==
        "A new challenge");
  CHECK(!form.findChild<QPushButton *>("option-room.activity")->isVisible());
  form.setJoining(true);
  CHECK(form.findChild<QPushButton *>("option-room.activity")->isVisible());
  CHECK(form.primary->isHidden());
  for (const auto &bad :
       {QByteArray(data).replace("coop.svg", "../coop.svg"),
        QByteArray(data).replace("coop.svg", "missing.svg"),
        QByteArray(data).replace("room.activity", "room.password"),
        QByteArray(data).replace("createRoom", "runProcess"),
        QByteArray(data).replace("newmode", "coop"), QByteArray(65537, ' ')}) {
    write(path, bad);
    CHECK(PluginPackage::pack(source.path(), archive)
              .startsWith("overview.json:"));
    CHECK(!PluginManifest::read(source.path()).error.isEmpty());
  }
  CHECK(QFile::remove(path));
  CHECK(QFile::remove(source.filePath("coop.svg")));
  spec["version"] = "999.0.1";
  write(source.filePath("plugin.json"), QJsonDocument(spec).toJson());
  CHECK(PluginPackage::pack(source.path(), archive).isEmpty());
  CHECK(host.install(read(archive), "bingo", "999.0.1").isEmpty());
  CHECK(host.find("bingo")->overview.modes.size() == 4);
}

static void ordinaryWidget() {
  QTemporaryDir tmp;
  QDir source(tmp.filePath("starter"));
  copyPlugin("examples/starter", source);
  auto spec =
      QJsonDocument::fromJson(read(source.filePath("plugin.json"))).object();
  spec["settings"] =
      QJsonObject{{"show", false},
                  {"mode", QJsonObject{{"default", "a"},
                                       {"choices", QJsonArray{"a", "b"}}}}};
  write(source.filePath("plugin.json"), QJsonDocument(spec).toJson());
  const auto path = source.filePath("overview.json");
  const QByteArray data = R"({"version":1,"components":[
    {"type":"modeSelector","setting":"mode","options":[
      {"value":"a","label":"A","card":{"title":"First","description":"Mode A"}},
      {"value":"b","label":"B","card":{"title":"Second","description":"Mode B"}}]},
    {"type":"toggle","setting":"show","label":"Show score","when":["b"]},
    {"type":"action","action":"set","label":"Default mode","setting":"mode","value":"a"},
    {"type":"action","action":"command","label":"Count","command":"count"}
  ]})";
  write(path, data);
  write(
      source.filePath("main.lua"),
      R"(rl.registerCommand("count","Count",function() return "counted" end))");
  Api api;
  Motion motion;
  Plugins host(QDir(tmp.path()), tmp.filePath("prefs.json"), api, motion, {});
  CHECK(host.load("starter", true).isEmpty());
  auto *plugin = host.find("starter");
  CHECK(plugin && plugin->overview.custom() && !plugin->overview.room());
  QScrollArea scroll;
  QString result;
  OverviewForm form(
      *plugin, themes[0], &scroll, plugin->settings,
      [&](QString key, QString v) { host.setOption("starter", key, v); },
      [&](QString name) { result = plugin->runCommand(name, {}); });
  form.show();
  auto *toggle = form.findChild<QPushButton *>("option-show");
  CHECK(toggle && !toggle->isVisible());
  form.findChild<QPushButton *>("starter-b")->click();
  CHECK(toggle->isVisible() && plugin->settings["mode"] == "b");
  toggle->click();
  CHECK(plugin->settings["show"] == true);
  form.findChild<QPushButton *>("action-mode")->click();
  CHECK(plugin->settings["mode"] == "a");
  form.findChild<QPushButton *>("action-count")->click();
  CHECK(result == "counted");
  for (const auto &bad : {QByteArray(data).replace("count", "factory.reset"),
                          QByteArray(data).replace("show", "room.activity"),
                          QByteArray(data).replace("toggle", "qml")}) {
    write(path, bad);
    CHECK(!PluginManifest::read(source.path()).error.isEmpty());
  }
}

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  app.setApplicationVersion(RLO_VERSION);
  upgrade();
  ordinaryWidget();
}

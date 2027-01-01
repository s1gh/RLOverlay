#include "gamesetup.h"
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <cmath>

namespace GameSetup {
namespace {
// Launcher manifests may point to removable or obsolete installations.
QByteArray read(const QString &path, qint64 limit = 4 * 1024 * 1024) {
  QFile f(path);
  if (!QFileInfo(path).isFile() || !f.open(QIODevice::ReadOnly) ||
      f.size() > limit)
    return {};
  const auto bytes = f.readAll();
  return f.error() == QFile::NoError ? bytes : QByteArray{};
}

QJsonObject json(const QString &path) {
  return QJsonDocument::fromJson(read(path)).object();
}

QString resolve(QString path, const QString &base) {
  if (path.isEmpty())
    return {};
  path.replace('\\', '/');
  if (path.startsWith("C:/", Qt::CaseInsensitive))
    path = "drive_c/" + path.mid(3);
  return QDir(base).absoluteFilePath(path);
}

struct SteamGame {
  QString root, prefix;
};

QList<SteamGame> steamGames(const QStringList &steamRoots) {
  QList<SteamGame> games;
  const QRegularExpression paths(R"vdf("path"\s*"([^"]+)")vdf");
  const QRegularExpression install(R"vdf("installdir"\s*"([^"]+)")vdf");
  auto libraries = steamRoots;
  for (const auto &root : steamRoots) {
    auto text = QString::fromUtf8(read(root + "/steamapps/libraryfolders.vdf"));
    auto matches = paths.globalMatch(text);
    while (matches.hasNext())
      libraries.append(
          QDir::cleanPath(matches.next().captured(1).replace('\\', '/')));
  }
  libraries.removeDuplicates();
  for (const auto &root : std::as_const(libraries)) {
    const auto apps = root + "/steamapps/";
    const auto manifest =
        QString::fromUtf8(read(apps + "appmanifest_252950.acf"));
    auto name = install.match(manifest).captured(1);
    games.append({apps + "common/" + (name.isEmpty() ? "rocketleague" : name),
                  apps + "compatdata/252950/pfx"});
  }
  return games;
}
} // namespace

QString configFile(const QString &folder) {
  if (folder.isEmpty())
    return {};
  QFileInfo direct(folder);
  if ((direct.fileName() == "TAStatsAPI.ini" ||
       direct.fileName() == "DefaultStatsAPI.ini") &&
      direct.isFile() && !direct.isSymLink())
    return direct.canonicalFilePath();
  for (const auto &sub : {"/TAGame/Config/", "/"}) {
    for (const auto &name : {"TAStatsAPI.ini", "DefaultStatsAPI.ini"}) {
      QFileInfo file(folder + sub + name);
      if (file.isFile() && !file.isSymLink())
        return file.canonicalFilePath();
    }
  }
  return {};
}

QList<Target> detectWindows(const QStringList &steamRoots,
                            const QString &programData,
                            const QString &programFiles) {
  QList<Target> result;
  auto add = [&](const QString &launcher, QString root) {
    root.replace('\\', '/');
    if (!QDir::isAbsolutePath(root))
      return;
    auto file = configFile(root);
    if (file.isEmpty())
      return;
    for (const auto &target : result)
      if (!target.file.compare(file, Qt::CaseInsensitive))
        return;
    result.append({launcher, file});
  };
  for (const auto &game : steamGames(steamRoots))
    add("Steam", game.root);
  if (!programData.isEmpty()) {
    QDir manifests(programData + "/Epic/EpicGamesLauncher/Data/Manifests");
    for (const auto &item : manifests.entryList({"*.item"}, QDir::Files)) {
      const auto game = json(manifests.filePath(item));
      if (game["AppName"] == "Sugar")
        add("Epic Games", game["InstallLocation"].toString());
    }
  }
  if (!programFiles.isEmpty())
    add("Epic Games", programFiles + "/Epic Games/rocketleague");
  return result;
}

QList<Target> detect(const QString &home, const QString &config,
                     const QString &data) {
  QList<Target> result;
  QStringList seen;
  auto add = [&](const QString &launcher, const QString &root) {
    if (!QDir::isAbsolutePath(root))
      return;
    auto file = configFile(root);
    if (file.isEmpty() || seen.contains(file))
      return;
    seen << file;
    result.append({launcher, file});
  };
  // Prefix copies are separate targets. Never silently edit both files.
  auto prefix = [&](const QString &launcher, const QString &path) {
    if (path.isEmpty() || !QDir::isAbsolutePath(path))
      return;
    for (const auto &users : {"/drive_c/users", "/pfx/drive_c/users"}) {
      QDir dir(path + users);
      for (const auto &user : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        add(launcher + " · " + user + " (prefix)",
            dir.filePath(user + "/Documents/My Games/Rocket League"));
    }
  };

  const QStringList steamRoots{
      data + "/Steam", home + "/.steam/steam", home + "/.steam/root",
      home + "/.var/app/com.valvesoftware.Steam/.local/share/Steam"};
  for (const auto &game : steamGames(steamRoots)) {
    add("Steam", game.root);
    prefix("Steam", game.prefix);
  }

  for (const auto &root :
       {config + "/heroic",
        home + "/.var/app/com.heroicgameslauncher.hgl/config/heroic"}) {
    auto games = json(root + "/legendaryConfig/legendary/installed.json");
    add("Heroic", games["Sugar"].toObject()["install_path"].toString());
    auto game = json(root + "/GamesConfig/Sugar.json")["Sugar"].toObject();
    prefix("Heroic", game["winePrefix"].toString());
  }
  add("Epic · Legendary", json(config + "/legendary/installed.json")["Sugar"]
                              .toObject()["install_path"]
                              .toString());
  add("Heroic", home + "/Games/Heroic/rocketleague");

  // Lutris stores the executable and Wine prefix as simple YAML fields.
  for (const auto &root :
       {data + "/lutris", config + "/lutris",
        home + "/.var/app/net.lutris.Lutris/data/lutris",
        home + "/.var/app/net.lutris.Lutris/config/lutris"}) {
    QDir games(root + "/games");
    for (const auto &name : games.entryList({"*.yml", "*.yaml"}, QDir::Files)) {
      const auto text = QString::fromUtf8(read(games.filePath(name)));
      auto field = [&](const QString &key) {
        QRegularExpression re("(?m)^\\s*" + key + ":\\s*([^\\r\\n]+)");
        auto value = re.match(text).captured(1).trimmed();
        if (value.startsWith('"') || value.startsWith('\''))
          value = value.mid(1, value.size() - 2);
        if (value.startsWith("~/"))
          value = home + value.mid(1);
        return value;
      };
      auto wine = field("prefix");
      auto exe = resolve(field("exe"), wine);
      if (exe.endsWith("/RocketLeague.exe", Qt::CaseInsensitive))
        add("Lutris",
            QDir::cleanPath(QFileInfo(exe).absolutePath() + "/../.."));
      if (!QDir::isAbsolutePath(wine))
        continue;
      add("Lutris", wine + "/drive_c/Program Files/Epic Games/rocketleague");
      QDir manifests(
          wine + "/drive_c/ProgramData/Epic/EpicGamesLauncher/Data/Manifests");
      for (const auto &item : manifests.entryList({"*.item"}, QDir::Files)) {
        auto game = json(manifests.filePath(item));
        if (game["AppName"] == "Sugar")
          add("Lutris", resolve(game["InstallLocation"].toString(), wine));
      }
      prefix("Lutris", wine);
    }
  }
  return result;
}

namespace {
QString backup(const QString &file) { return file + ".rloverlay.bak"; }

// Edit only the exporter section. QSettings would rewrite comments and
// encoding.
Plan prepare(const QString &file, const QByteArray &bytes, int port) {
  Plan plan;
  plan.file = file;
  plan.original = bytes;
  plan.error = "Cannot read a valid Stats API configuration.";
  if (bytes.isEmpty() || bytes.contains('\0') || port < 1 || port > 65535)
    return plan;
  auto lines = bytes.split('\n');
  const QByteArray cr = bytes.contains("\r\n") ? "\r" : "";
  int section = -1, rate = -1, web = -1, tcp = 49123;
  bool active = false, hasTcp = false;
  for (int i = 0; i < lines.size(); ++i) {
    auto line = lines[i].trimmed().toLower();
    if (!i && line.startsWith("\xef\xbb\xbf"))
      line.remove(0, 3);
    if (line.startsWith('[')) {
      active = line == "[tagame.matchstatsexporter_ta]";
      if (active) {
        if (section >= 0)
          return plan;
        section = i;
      }
      continue;
    }
    if (!active || !line.contains('='))
      continue;
    const auto key = line.left(line.indexOf('=')).trimmed();
    if (key == "port") {
      bool ok;
      tcp = line.mid(line.indexOf('=') + 1)
                .split(';')
                .first()
                .trimmed()
                .toInt(&ok);
      if (!ok || hasTcp || tcp < 0 || tcp > 65535)
        return plan;
      hasTcp = true;
    } else if (key == "webport" || key == "packetsendrate") {
      int &slot = key == "webport" ? web : rate;
      if (slot >= 0)
        return plan;
      slot = i;
    }
  }
  if (section < 0)
    return plan;
  if (tcp == port) {
    plan.error = "TCP already uses this port. Enter a different WebPort.";
    return plan;
  }
  auto value = [&](int i) {
    return lines[i].mid(lines[i].indexOf('=') + 1).split(';').first().trimmed();
  };
  const double hz = rate < 0 ? 0 : value(rate).toDouble();
  plan.rate = std::isfinite(hz) && hz > 0 ? hz : 0;
  plan.webPort = web < 0 ? 49124 : value(web).toInt();
  plan.ready = plan.rate > 0 && plan.webPort == port;
  auto replace = [&](int i, QByteArray key, QByteArray number) {
    if (i < 0) {
      lines[section] =
          lines[section].chopped(lines[section].endsWith('\r') ? 1 : 0) + cr +
          "\n" + key + "=" + number +
          (section + 1 < lines.size() ? cr : QByteArray{});
      return;
    }
    auto &line = lines[i];
    int start = line.indexOf('=') + 1;
    while (start < line.size() && (line[start] == ' ' || line[start] == '\t'))
      ++start;
    line.replace(start, value(i).size(), number);
  };
  if (!plan.rate)
    replace(rate, "PacketSendRate", "60");
  if (web < 0 || value(web).toInt() != port)
    replace(web, "WebPort", QByteArray::number(port));
  plan.updated = lines.join('\n');
  plan.error.clear();
  return plan;
}

QString write(const Plan &plan, const QByteArray &bytes) {
  QSaveFile out(plan.file);
  if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() ||
      !out.commit())
    return "Could not save the game configuration. " + out.errorString();
  return {};
}

bool unchanged(const Plan &plan) {
  return plan.error.isEmpty() && !plan.original.isEmpty() &&
         !QFileInfo(plan.file).isSymLink() &&
         read(plan.file, 65536) == plan.original;
}
} // namespace

Plan inspect(const QString &file, int port) {
  auto plan = prepare(file, read(file, 65536), port);
  const auto saved = backup(file);
  if (QFileInfo::exists(saved) && !QFileInfo(saved).isSymLink()) {
    auto before = prepare(file, read(saved, 65536), plan.webPort);
    plan.backupBytes = before.original;
    plan.canRestore = before.error.isEmpty() &&
                      before.updated == plan.original &&
                      before.original != plan.original;
  }
  return plan;
}

QString apply(const Plan &plan) {
  if (!unchanged(plan))
    return "The configuration changed. Refresh and try again.";
  if (plan.ready)
    return {};
  const auto saved = backup(plan.file);
  if (!plan.canRestore && !QFile::copy(plan.file, saved))
    return "Cannot create a backup. Check permissions or an existing "
           ".rloverlay.bak file.";
  if (read(saved, 65536) !=
          (plan.canRestore ? plan.backupBytes : plan.original) ||
      !unchanged(plan))
    return "The configuration changed during backup. No settings were applied.";
  auto error = write(plan, plan.updated);
  if (!error.isEmpty() && !plan.canRestore)
    QFile::remove(saved);
  return error;
}

QString restore(const Plan &plan) {
  if (!plan.canRestore || !unchanged(plan))
    return "The configuration changed. Restore cancelled.";
  const auto saved = backup(plan.file);
  auto original = read(saved, 65536);
  if (QFileInfo(saved).isSymLink() || original != plan.backupBytes)
    return "The backup changed. Restore cancelled.";
  auto error = write(plan, original);
  if (error.isEmpty() && !QFile::remove(saved))
    return "Restored. Remove the remaining .rloverlay.bak file manually.";
  return error;
}
} // namespace GameSetup

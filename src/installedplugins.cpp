#include "manifest.h"
#include "package.h"
#include "plugins.h"
#include <QLockFile>
#include <QSaveFile>
#include <QVersionNumber>

QString Plugins::path(const QString &id) const {
  const auto unpacked = packages.value(id);
  return unpacked ? unpacked->filePath(id) : root.filePath(id);
}

bool Plugins::isBundled(const QString &id) const {
  return root.exists(id + "/plugin.json");
}

QString Plugins::install(const QByteArray &bytes, const QString &reviewedId,
                         const QString &reviewedVersion) {
  if (store.isEmpty() || !QDir().mkpath(store))
    return "Plugin installation is unavailable in this mode.";
  QLockFile lock(store + "/.install.lock");
  if (!lock.tryLock())
    return "Another installation is in progress.";
  return stage(bytes, reviewedId, false, reviewedVersion);
}

// Keep just the package on disk. Extract into a fresh private directory for
// this process. A crashed or failed update cannot leave a half-written plugin.
QString Plugins::stage(const QByteArray &bytes, const QString &expectedId,
                       bool startup, const QString &reviewedVersion) {
  PluginPackage package;
  if (auto problem = package.read(bytes); !problem.isEmpty())
    return problem;
  const auto id = package.id;
  if ((startup || !expectedId.isEmpty()) && id != expectedId)
    return "Package ID mismatch";
  if (!reviewedVersion.isEmpty() && package.version != reviewedVersion)
    return "Package version mismatch";
  const bool bundled = isBundled(id);
  if (bundled && !startup && reviewedVersion.isEmpty())
    return "Bundled widgets can only be updated from the registry.";
  const auto current = PluginManifest::read(path(id)).spec;
  if ((bundled || isPackage(id)) &&
      QVersionNumber::fromString(current.value("version").toString()) >=
          QVersionNumber::fromString(package.version))
    return startup ? QString() : QString("Already installed or newer: ") + id;
  auto unpacked = std::make_shared<QTemporaryDir>();
  if (!unpacked->isValid())
    return unpacked->errorString();
  if (auto problem = package.extract(unpacked->filePath(id));
      !problem.isEmpty())
    return problem;
  if (startup) {
    packages.insert(id, unpacked);
    return {};
  }

  const QString dest = QDir(store).filePath(id + ".rlplugin");
  if (QFile::exists(dest) && !isPackage(id) && !bundled)
    return "Existing unreadable package. Inspect " + dest;
  QSaveFile file(dest);
  if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size())
    return file.errorString();
  const auto previous = packages.value(id);
  packages.insert(id, unpacked);
  // Run with sample state and no outbound permissions before promotion.
  Api sample;
  Motion sampleMotion;
  auto probe = makePreview(id, sample, sampleMotion);
  QString error = probe->error;
  if (error.isEmpty()) {
    const auto candidate = PluginManifest::read(path(id));
    const auto prefs = saved.value(id).toObject();
    const bool enabled =
        find(id) || (!bundled && !previous &&
                     prefs.value("enabled").toBool(
                         candidate.spec.value("enabled").toBool(true)));
    if (enabled)
      error = loadImpl(id, true, false, [&] { return file.commit(); });
    else if (!file.commit())
      error = file.errorString();
  }
  if (!error.isEmpty()) {
    if (previous)
      packages[id] = previous;
    else
      packages.remove(id);
    return error;
  }
  failures.remove(id);
  if (probe->persistStorageWhen.isEmpty())
    persistenceOptions.remove(id);
  else
    persistenceOptions[id] = probe->persistStorageWhen;
  return {};
}

QString Plugins::uninstall(const QString &id) {
  if (!isPackage(id))
    return "No installed package for " + id;
  QLockFile lock(store + "/.install.lock");
  if (!lock.tryLock())
    return "Another installation is in progress.";
  if (find(id)) {
    if (auto error = load(id, false); !error.isEmpty())
      return error;
  }
  QFile archive(QDir(store).filePath(id + ".rlplugin"));
  if (!archive.remove())
    return archive.errorString();
  packages.remove(id);
  failures.remove(id);
  persistenceOptions.remove(id);
  inactiveMemory.remove(id);
  return {};
}

#include "package.h"
#include "manifest.h"
#include <QDataStream>
#include <QDirIterator>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QtEndian>
#include <zlib.h>

namespace {
constexpr int maxFiles = 128;
constexpr quint32 localHeader = 0x04034b50, directoryHeader = 0x02014b50,
                  endHeader = 0x06054b50;

bool portable(const QString &part) {
  static const QRegularExpression reserved(
      R"(^(con|prn|aux|nul|com[0-9]|lpt[0-9])(\.|$))",
      QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression segment(
      R"(\A[A-Za-z0-9_][A-Za-z0-9_.-]{0,79}\z)");
  return segment.match(part).hasMatch() && !part.endsWith('.') &&
         !reserved.match(part).hasMatch();
}

bool allowedFile(const QString &name) {
  const auto parts = name.split('/');
  if (parts.size() > 6 || name.size() > 160)
    return false;
  for (const auto &part : parts)
    if (!portable(part))
      return false;
  return name == "plugin.json" || name == "overview.json" || name == "main.lua" || name == "style.qss" ||
         name == "LICENSE" || name == "LICENSE.txt" || name.endsWith(".svg");
}
} // namespace

bool PluginPackage::validId(const QString &id) {
  static const QRegularExpression pattern(R"(\A[a-z][a-z0-9_-]{0,47}\z)");
  return pattern.match(id).hasMatch() && portable(id) && id != "stop";
}
bool PluginPackage::validVersion(const QString &version) {
  static const QRegularExpression pattern(
      R"(\A(0|[1-9][0-9]{0,5})(\.(0|[1-9][0-9]{0,5})){2}\z)");
  return pattern.match(version).hasMatch();
}

// Deterministic ZIP, stored entries only. One canonical encoding lets the
// reader check CRCs, offsets, filenames and the whole directory in one pass.
QByteArray PluginPackage::zip() const {
  QByteArray out, index;
  QDataStream body(&out, QIODevice::WriteOnly),
      central(&index, QIODevice::WriteOnly);
  body.setByteOrder(QDataStream::LittleEndian);
  central.setByteOrder(QDataStream::LittleEndian);
  for (auto [name, bytes] : files.asKeyValueRange()) {
    quint32 offset = out.size(), size = bytes.size();
    quint32 crc = crc32(0, reinterpret_cast<const Bytef *>(bytes.data()), size);
    body << localHeader;
    central << directoryHeader << quint16(20);
    for (auto *s : {&body, &central})
      *s << quint16(20) << quint16(0) << quint16(0) << quint16(0) << quint16(33)
         << crc << size << size << quint16(name.size()) << quint16(0);
    central << quint16(0) << quint16(0) << quint16(0) << quint32(0) << offset;
    central.writeRawData(name.data(), name.size());
    body.writeRawData(name.data(), name.size());
    body.writeRawData(bytes.data(), bytes.size());
  }
  quint32 offset = out.size();
  body.writeRawData(index.data(), index.size());
  body << endHeader << quint16(0) << quint16(0) << quint16(files.size())
       << quint16(files.size()) << quint32(index.size()) << offset
       << quint16(0);
  return out;
}

QString PluginPackage::validate() {
  PluginManifest manifest;
  manifest.spec = QJsonDocument::fromJson(files.value("plugin.json")).object();
  if (auto e = manifest.validate(); !e.isEmpty())
    return "plugin.json: " + e;
  id = manifest.spec.value("id").toString();
  version = manifest.spec.value("version").toString();
  if (!validId(id) || !validVersion(version))
    return "A package requires a lowercase id and version X.Y.Z";
  if (files.contains("overview.json")) {
    const auto error = manifest.overview.parse(files.value("overview.json"), manifest,
        [this](const QString &name) { return files.value(name.toLatin1()); });
    if (!error.isEmpty())
      return "overview.json: " + error;
  }
  if (!files.contains("main.lua") || !files.contains("style.qss"))
    return "Missing main.lua or style.qss";
  return {};
}

QString PluginPackage::pack(const QString &directory, const QString &output) {
  QDir root(directory);
  PluginPackage package;
  QDirIterator it(directory, QDir::Files | QDir::NoSymLinks,
                  QDirIterator::Subdirectories);
  qint64 total = 0;
  while (it.hasNext()) {
    QFile f(it.next());
    const auto name = root.relativeFilePath(f.fileName());
    if (!allowedFile(name)) {
      if (name.endsWith(".svg"))
        return "Invalid asset path: " + name;
      continue;
    }
    if (!f.open(QIODevice::ReadOnly))
      return f.errorString();
    const auto data = f.read(maxSize + 1);
    total += data.size();
    if (total > maxSize || package.files.size() >= maxFiles ||
        f.error() != QFile::NoError)
      return "Package exceeds size or file limit, or file could not be read";
    package.files.insert(name.toLatin1(), data);
  }
  if (auto e = package.validate(); !e.isEmpty())
    return e;
  if (package.id != root.dirName())
    return "Plugin id must match its directory name";
  auto bytes = package.zip();
  PluginPackage checked;
  if (auto e = checked.read(bytes); !e.isEmpty())
    return e;
  if (!output.endsWith(".rlplugin"))
    return "Use a .rlplugin output file";
  QSaveFile file(output);
  if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() ||
      !file.commit())
    return "Cannot write " + output;
  return {};
}

QString PluginPackage::read(const QByteArray &archive) {
  *this = {};
  if (archive.size() > maxSize)
    return "Plugin package exceeds 8 MiB";
  QSet<QByteArray> names;
  qsizetype pos = 0;
  while (archive.size() - pos >= 30) {
    const auto *p = archive.constData() + pos;
    if (qFromLittleEndian<quint32>(p) != localHeader)
      break;
    quint32 size = qFromLittleEndian<quint32>(p + 18);
    quint16 length = qFromLittleEndian<quint16>(p + 26);
    pos += 30;
    if (length > 160 || size > maxSize ||
        pos + length + size > archive.size() || files.size() >= maxFiles)
      return "Invalid plugin ZIP entry";
    const auto name = archive.mid(pos, length);
    pos += length;
    if (!allowedFile(QString::fromLatin1(name)) ||
        names.contains(name.toLower()))
      return "Unsafe or duplicate package path";
    names.insert(name.toLower());
    files.insert(name, archive.mid(pos, size));
    pos += size;
  }
  if (files.isEmpty() || zip() != archive)
    return "Invalid or damaged package. Use --pack-plugin to create it.";
  return validate();
}

QString PluginPackage::extract(const QString &directory) const {
  for (auto [name, bytes] : files.asKeyValueRange()) {
    QFile file(QDir(directory).filePath(QString::fromLatin1(name)));
    if (!QDir().mkpath(QFileInfo(file).absolutePath()) ||
        !file.open(QIODevice::WriteOnly | QIODevice::NewOnly) ||
        file.write(bytes) != bytes.size() || !file.flush())
      return "Could not extract " + file.fileName();
  }
  return {};
}

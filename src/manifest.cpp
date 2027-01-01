#include "manifest.h"
#include "plugin.h"
#include "package.h"
#include <QCoreApplication>
#include <QVersionNumber>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

static QString validateVisibility(const QJsonValue &value) {
  if (!value.isObject())
    return "Expected a visibility object";
  const auto &keys = WidgetVisibility::keys;
  const auto fields = value.toObject();
  for (auto it = fields.begin(); it != fields.end(); ++it) {
    if (!keys.contains(it.key()))
      return "Unknown visibility." + it.key() + ". Expected one of " +
             keys.join(", ");
    if (!it.value().isBool())
      return "Expected a boolean for visibility." + it.key();
  }
  return {};
}

PluginManifest PluginManifest::read(const QString &directory) {
  PluginManifest manifest;
  QFile input(QDir(directory).filePath("plugin.json"));
  if (!input.open(QIODevice::ReadOnly)) {
    manifest.error = "plugin.json: " + input.errorString();
    return manifest;
  }
  const auto bytes = input.readAll();
  QJsonParseError parse;
  auto doc = QJsonDocument::fromJson(bytes, &parse);
  if (parse.error != QJsonParseError::NoError) {
    const auto line = bytes.left(parse.offset).count('\n') + 1;
    manifest.error =
        QString("plugin.json:%1: %2").arg(line).arg(parse.errorString());
    return manifest;
  }
  manifest.spec = doc.object();
  auto problem =
      doc.isObject() ? manifest.validate() : QString("Expected a JSON object");
  if (!problem.isEmpty())
    manifest.error = "plugin.json: " + problem;
  if (!manifest.error.isEmpty())
    return manifest;
  QDir root(directory);
  if (!root.exists("overview.json"))
    return manifest;
  if (manifest.spec["id"] == "bingo" && root.dirName() != "bingo") {
    manifest.error = "overview.json: Room controls require the bingo directory";
    return manifest;
  }
  auto read = [&](const QString &name) {
    QFile file(root.filePath(name));
    const QFileInfo info(file);
    if (!info.isFile() || info.isSymLink() || !file.open(QIODevice::ReadOnly))
      return QByteArray{};
    return file.read(PluginOverview::limit + 1);
  };
  problem = manifest.overview.parse(read("overview.json"), manifest, read);
  if (!problem.isEmpty())
    manifest.error = "overview.json: " + problem;
  return manifest;
}

// Share field names and basic scalar types with editor completions. The
// option, layout and widget loaders check the cross-field constraints.
static QString checkFields(const QJsonObject &value, const QJsonObject &fields,
                           const QString &path) {
  for (auto it = value.begin(); it != value.end(); ++it) {
    if (!fields.contains(it.key()))
      return "Unknown field " + path + it.key();
    const auto rule = fields.value(it.key()).toObject();
    const auto type = rule.value("type").toString();
    if ((type == "boolean" && !it.value().isBool()) ||
        (type == "string" && !it.value().isString()) ||
        (type == "object" && !it.value().isObject()) ||
        (type == "array" && !it.value().isArray()) ||
        (type == "number" && !it.value().isDouble()) ||
        (type == "integer" && (!it.value().isDouble() ||
                               it.value().toDouble() != it.value().toInt())))
      return "Expected " + type + " for " + path + it.key();
    if (it.value().isDouble() &&
        (it.value().toDouble() <
             rule.value("minimum").toDouble(it.value().toDouble()) ||
         it.value().toDouble() >
             rule.value("maximum").toDouble(it.value().toDouble())))
      return "Out of range: " + path + it.key();
  }
  return {};
}

static QString checkNode(const QJsonObject &node, const QJsonObject &fields,
                         const QString &path) {
  auto error = checkFields(node, fields, path);
  if (!error.isEmpty())
    return error;
  int i = 0;
  for (const auto &child : node.value("children").toArray()) {
    const auto next = path + QString("children[%1].").arg(i++);
    if (child.isString())
      continue;
    if (!child.isObject())
      return next + "expected a label or group";
    error = checkNode(child.toObject(), fields, next);
    if (!error.isEmpty())
      return error;
  }
  return {};
}

QString PluginManifest::validate() {
  static const auto schema = [] {
    QFile file(":/sdk/plugin.schema.json");
    if (!file.open(QIODevice::ReadOnly))
      return QJsonObject{};
    return QJsonDocument::fromJson(file.readAll()).object();
  }();
  if (schema.isEmpty())
    return "Missing embedded plugin schema";
  const auto fields = schema.value("properties").toObject();
  const auto defs = schema.value("definitions").toObject();
  const auto node =
      defs.value("node").toObject().value("properties").toObject();
  if (auto e = checkFields(spec, fields, {}); !e.isEmpty())
    return e;
  if (spec.contains("minCore")) {
    const auto minimum = spec.value("minCore").toString();
    if (!PluginPackage::validVersion(minimum))
      return "Invalid minCore version";
    if (QVersionNumber::fromString(QCoreApplication::applicationVersion()) <
        QVersionNumber::fromString(minimum))
      return "Requires RLOverlay " + minimum + " or newer";
  }
  for (auto key : {"portrait", "compact", "wide", "rows"}) {
    const auto group = spec.value(key).toObject();
    const auto props =
        fields.value(key).toObject().value("properties").toObject();
    if (auto e = checkFields(group, props, QString(key) + "."); !e.isEmpty())
      return e;
    if (auto e = checkNode(group.value("layout").toObject(), node,
                           QString(key) + ".layout.");
        !e.isEmpty())
      return e;
  }
  if (spec.contains("layout") && !spec.value("layout").isObject())
    return "Expected a layout object";
  if (auto e = checkNode(spec.value("layout").toObject(), node, "layout.");
      !e.isEmpty())
    return e;
  for (const auto &list :
       {spec.value("labels"), spec.value("rows").toObject().value("labels")})
    for (const auto &label : list.toArray())
      if (auto e = checkFields(label.toObject(), node, "label."); !e.isEmpty())
        return e;
  for (const auto key : {"id", "version"}) {
    if (spec.contains(key) &&
        !QRegularExpression(fields.value(key).toObject()["pattern"].toString())
             .match(spec.value(key).toString())
             .hasMatch())
      return QString("Invalid plugin %1").arg(key);
  }
  title = spec.value("name").toString().simplified();
  description = spec.value("description").toString().simplified();
  requiresPlayer = spec.value("requiresPlayer").toBool();
  if (spec.value("api").toInt() != 1)
    return "Set api to 1";
  const auto width = spec.value("width").toInt(),
             height = spec.value("height").toInt();
  if (width < 1 || height < 1 || width > 2048 || height > 1024)
    return "Expected width 1–2048 and height 1–1024";
  if (spec.contains("visibility")) {
    auto problem = validateVisibility(spec.value("visibility"));
    if (!problem.isEmpty())
      return problem;
  }
  const auto declarations = spec.value("settings").toObject();
  for (auto it = declarations.begin(); it != declarations.end(); ++it) {
    const auto key = it.key();
    const auto fields =
        defs.value("setting").toObject().value("properties").toObject();
    if (auto e =
            checkFields(it.value().toObject(), fields, "settings." + key + ".");
        !e.isEmpty())
      return e;
    QJsonValue initial;
    if (key.isEmpty() || key.contains(' ') ||
        !options[key].read(it.value(), initial))
      return "Invalid setting " + key;
    defaults[key] = initial;
  }
  if (spec.contains("persistStorageWhen")) {
    const auto key = spec.value("persistStorageWhen").toString();
    if (key.isEmpty() || !defaults.value(key).isBool() ||
        defaults.value(key).toBool())
      return "persistStorageWhen must name a boolean setting that defaults to "
             "false";
    persistStorageWhen = key;
  }
  return {};
}

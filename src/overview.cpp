#include "overview.h"
#include "manifest.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QSvgRenderer>

namespace {
bool fields(const QJsonObject &object, const QStringList &allowed) {
  for (auto it = object.begin(); it != object.end(); ++it)
    if (!allowed.contains(it.key()))
      return false;
  return true;
}

bool text(const QJsonValue &v, int limit) {
  const auto s = v.toString();
  return !s.isEmpty() && s == s.simplified() && s.size() <= limit;
}
} // namespace

QString PluginOverview::parse(const QByteArray &json,
                              const PluginManifest &manifest,
                              const Reader &read) {
  if (json.size() > limit)
    return "Overview exceeds 64 KiB";
  QJsonParseError error;
  const auto root = QJsonDocument::fromJson(json, &error).object();
  if (error.error != QJsonParseError::NoError)
    return error.errorString();
  const auto components = root["components"].toArray();
  if (!fields(root, {"$schema", "version", "components"}) ||
      (root.contains("$schema") && !root["$schema"].isString()) ||
      root["version"] != 1 || components.isEmpty() || components.size() > 32)
    return "Expected version 1 and 1–32 components";
  const bool bingo = manifest.spec["id"] == "bingo";
  auto card = [&](QJsonObject obj, Card &out) {
    if (!fields(obj, {"eyebrow", "title", "description", "illustration",
                      "actionLabel"}) ||
        !text(obj["title"], 90) || !text(obj["description"], 360) ||
        (obj.contains("eyebrow") && !text(obj["eyebrow"], 48)) ||
        (obj.contains("actionLabel") &&
         (!bingo || !text(obj["actionLabel"], 28))))
      return false;
    out.eyebrow = obj["eyebrow"].toString();
    out.title = obj["title"].toString();
    out.description = obj["description"].toString();
    out.actionLabel = obj["actionLabel"].toString();
    if (obj.contains("illustration")) {
      const auto name = obj["illustration"].toString();
      static const QRegularExpression safe(R"(\A[A-Za-z0-9_-]{1,64}\.svg\z)");
      if (!safe.match(name).hasMatch())
        return false;
      out.artwork = read(name);
      if (out.artwork.isEmpty() || out.artwork.size() > limit)
        return false;
      QSvgRenderer svg(out.artwork);
      if (!svg.isValid() || svg.animated() || svg.viewBoxF().isEmpty())
        return false;
    }
    return true;
  };

  QSet<QString> bound;
  QStringList modeValues;
  for (auto entry : components) {
    const auto obj = entry.toObject();
    Control control;
    const auto type = control.type = obj["type"].toString();
    const auto key = control.setting = obj["setting"].toString();
    const auto label = control.label = obj["label"].toString();
    control.hint = obj["hint"].toString();
    if (obj.contains("hint") && !text(obj["hint"], 240))
      return "Invalid hint";
    if (type == "featureCard") {
      if (components.first() != entry || !feature.title.isEmpty() ||
          !fields(obj, {"type", "card"}) ||
          !card(obj["card"].toObject(), feature))
        return "Invalid featureCard or illustration";
      continue;
    }
    if (type == "action" && obj["action"] == "createRoom") {
      if (!bingo || room() ||
          !fields(obj, {"type", "action", "label", "joinLabel", "joinCard"}) ||
          !text(obj["label"], 28) || !text(obj["joinLabel"], 28) ||
          !card(obj["joinCard"].toObject(), join))
        return "Invalid room action";
      createLabel = label;
      joinLabel = obj["joinLabel"].toString();
      continue;
    }
    if (obj.contains("when")) {
      const auto conditions = obj["when"].toArray();
      if (conditions.isEmpty() || conditions.size() > 16)
        return "Invalid mode condition";
      for (auto condition : conditions) {
        if (!modeValues.contains(condition.toString()) &&
            !(bingo && condition == "join"))
          return "Unknown mode in condition";
        control.when.append(condition.toString());
      }
    }
    if (type == "action" && obj["action"] == "command") {
      const auto command = obj["command"].toString();
      static const QRegularExpression local("^[a-z][a-z0-9_]{0,47}$");
      if (!fields(obj, {"type", "action", "command", "label", "when"}) ||
          !text(obj["label"], 36) || !local.match(command).hasMatch())
        return "Invalid plugin command";
      control.type = "command";
      control.value = command;
      controls.append(control);
      continue;
    }
    const bool native = key.startsWith("room.");
    if (native ? !bingo : !manifest.options.contains(key))
      return "Unknown overview setting: " + key;
    if (type == "action") {
      if (native ||
          !fields(obj,
                  {"type", "action", "setting", "label", "value", "when"}) ||
          obj["action"] != "set" || !text(obj["label"], 36) ||
          obj["value"].type() != manifest.defaults.value(key).type() ||
          !manifest.options.value(key).validate(obj["value"]).isEmpty())
        return "Invalid setting action";
      control.value = obj["value"].toVariant().toString();
      if (control.value.isEmpty())
        return "Empty action value";
      controls.append(control);
      continue;
    }
    if (bound.contains(key))
      return "Duplicate setting: " + key;
    bound.insert(key);
    if (type == "setting") {
      if (native || !fields(obj, {"type", "setting", "when"}))
        return "Invalid setting component";
    } else if (type == "toggle") {
      if (!fields(obj, {"type", "setting", "label", "hint", "when"}) ||
          !text(obj["label"], 72) ||
          (native ? key != "room.activity"
                  : !manifest.defaults.value(key).isBool()))
        return "Invalid toggle";
    } else if (type == "modeSelector" || type == "segmentedControl") {
      const bool selector = type == "modeSelector";
      if (selector ? (components.first() != entry || !modeKey.isEmpty() ||
                      !fields(obj, {"type", "setting", "options"}))
                   : (!fields(obj, {"type", "setting", "label", "hint",
                                    "options", "when"}) ||
                      !text(obj["label"], 56)))
        return "Invalid selector";
      QStringList expected = manifest.options.value(key).choices;
      if (native) {
        if (selector && key == "room.mode") {
          // The server decides which new mode IDs it supports.
        } else if (!selector && key == "room.playlist")
          expected = {"1", "2", "3"};
        else if (!selector && key == "room.difficulty")
          expected = {"casual", "standard", "challenging"};
        else
          return "Unknown room binding";
      } else if (expected.isEmpty())
        return "A selector needs a choice setting";
      const auto options = obj["options"].toArray();
      if (options.isEmpty() || options.size() > 12)
        return "Expected 1–12 options";
      QStringList values;
      for (auto option : options) {
        const auto item = option.toObject();
        Choice choice;
        choice.value = item["value"].toString();
        choice.label = item["label"].toString();
        if (!fields(item, {"value", "label", "card"}) ||
            !text(item["value"], 48) || !text(item["label"], 24) ||
            values.contains(choice.value) ||
            (!expected.isEmpty() && !expected.contains(choice.value)) ||
            (key == "room.mode" && (choice.value == "join" ||
                                    !QRegularExpression("^[a-z][a-z0-9_-]*$")
                                         .match(choice.value)
                                         .hasMatch())) ||
            (selector ? !card(item["card"].toObject(), choice.card)
                      : item.contains("card")))
          return "Invalid option or illustration for " + key;
        values.append(choice.value);
        control.choices.append(choice);
      }
      if (!expected.isEmpty() && values.size() != expected.size())
        return "Incomplete choices for " + key;
      if (selector) {
        modeValues = values;
        modeKey = key;
        modes = control.choices;
        continue;
      }
    } else
      return "Unknown component: " + type;
    controls.append(control);
  }
  if (bingo &&
      (!room() || modeKey != "room.mode" || !bound.contains("room.playlist") ||
       !bound.contains("room.difficulty") || !bound.contains("room.activity")))
    return "Bingo requires room controls and createRoom";
  return {};
}

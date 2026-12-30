#include "option.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>

bool PluginOption::read(const QJsonValue &spec, QJsonValue &initial) {
  const auto fields = spec.toObject();
  initial = spec.isObject() ? fields["default"] : spec;
  if (!initial.isBool() && !initial.isDouble() && !initial.isString())
    return false;
  label = fields["label"].toString().simplified();
  description = fields["description"].toString().simplified();
  if (fields.contains("type")) {
    if (fields["type"] != "color" || !initial.isString())
      return false;
    color = true;
  }
  if (fields.contains("min") || fields.contains("max")) {
    minimum = fields["min"].toInt();
    maximum = fields["max"].toInt();
    if (!initial.isDouble() || fields["min"] != minimum ||
        fields["max"] != maximum || !slider())
      return false;
  }
  if (fields.contains("choices")) {
    if (!initial.isString() || color)
      return false;
    for (auto entry : fields["choices"].toArray()) {
      auto text = entry.toString();
      if (text.isEmpty() || text != text.simplified() || choices.contains(text))
        return false;
      choices.append(text);
    }
    if (choices.isEmpty())
      return false;
  }
  return validate(initial).isEmpty();
}

QString PluginOption::validate(const QJsonValue &value) const {
  if (slider() && (value != value.toInt() || value.toInt() < minimum ||
                   value.toInt() > maximum))
    return QString("Enter a whole number from %1 to %2.")
        .arg(minimum)
        .arg(maximum);
  if (!choices.isEmpty() && !choices.contains(value.toString()))
    return "Choose one of " + choices.join(", ") + ".";
  if (color) {
    static const QRegularExpression rgb(R"(^#[0-9a-fA-F]{6}\z)");
    if (!rgb.match(value.toString()).hasMatch())
      return "Use a six-digit hex color such as #7CEACF.";
  }
  return {};
}

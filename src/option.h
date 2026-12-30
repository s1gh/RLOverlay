#pragma once
#include <QJsonValue>
#include <QStringList>

// Metadata is optional. Lua and the preferences file only see the scalar value.
struct PluginOption {
  QString label, description;
  QStringList choices;
  int minimum = 0, maximum = 0;
  bool color = false;

  bool slider() const { return minimum < maximum; }
  bool read(const QJsonValue &spec, QJsonValue &initial);
  QString validate(const QJsonValue &value) const;
};

#pragma once
#include "option.h"
#include "overview.h"
#include <QJsonObject>
#include <QMap>

// Discovery and runtime loading use the same validated metadata. Layout
// geometry and artwork are checked when a widget is instantiated.
struct PluginManifest {
  QJsonObject spec, defaults;
  QMap<QString, PluginOption> options;
  PluginOverview overview;
  QString title, description, persistStorageWhen, error;
  bool requiresPlayer = false;
  static PluginManifest read(const QString &directory);
  QString validate();
};

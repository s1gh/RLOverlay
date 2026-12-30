#pragma once
#include "bindings.h"
#include <QJsonArray>
#include <QString>
#include <functional>

namespace WaylandKeys {
QString layerScript();
bool disableLayerAnimations();
std::function<void(bool)> start(QObject &owner, const Bindings &keys,
                                std::function<void(int)> action);
void reload();
QString installScript(const QJsonArray &bindings, QStringList &conflicts,
                      const Bindings &keys);
QString cleanupScript();
int actionId(const QString &name);
} // namespace WaylandKeys

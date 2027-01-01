#pragma once
#include "appearance.h"
#include "plugins.h"

// This child widget never joins the HUD or receives live match events.
class WidgetPreview final : public QWidget {
public:
  WidgetPreview(Plugins &plugins, QString id, const QJsonObject &display,
                QString profile, Appearance appearance);
  void replay();
  Plugin &sample() { return *widget; }
  const Plugin &sample() const { return *widget; }

private:
  Plugins &manager;
  const QString pluginId, rendering;
  Appearance look;
  Api game;
  Motion motion;
  std::unique_ptr<Plugin> widget;
  void center();
  void paintEvent(QPaintEvent *) override;
  void resizeEvent(QResizeEvent *) override { center(); }
  void hideEvent(QHideEvent *) override { motion.setProfile(rendering); }
};

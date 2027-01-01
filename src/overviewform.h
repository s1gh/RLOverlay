#pragma once
#include "overview.h"
#include "settingscontrols.h"

class Plugin;

// Only public settings and selector values enter this form. Connection
// credentials and network actions stay with the host's room controller.
class OverviewForm final : public QWidget {
public:
  using Change = std::function<void(QString, QString)>;
  OverviewForm(const Plugin &plugin, const Theme &theme, QScrollArea *scroll,
               QJsonObject initial, Change change,
               std::function<void(QString)> run);
  QVBoxLayout *content, *copy;
  QPushButton *primary = nullptr;
  QString value(const QString &key) const {
    return values.value(key).toString();
  }
  void setJoining(bool joining);
  QPixmap modeArtwork(const QString &mode) const;

private:
  PluginOverview spec;
  QJsonObject values;
  QWidget *selector;
  QLabel *eyebrow, *title, *description, *illustration;
  QList<QPair<QWidget *, QStringList>> rows;
};

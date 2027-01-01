#pragma once
#include <QJsonObject>
#include <QMap>
#include <QStringList>
#include <functional>

struct PluginManifest;

// A fixed set of native components. Keys and wire values never come from
// translated display labels. No code, URLs or style sheets are evaluated.
struct PluginOverview {
  struct Card {
    QString eyebrow, title, description, actionLabel;
    QByteArray artwork;
  };
  struct Choice {
    QString value, label;
    Card card;
  };
  struct Control {
    QString type, setting, label, hint, value;
    QStringList when;
    QList<Choice> choices;
  };
  QList<Choice> modes;
  QString modeKey;
  Card feature, join;
  QList<Control> controls;
  QString createLabel, joinLabel;
  bool room() const { return !createLabel.isEmpty(); }
  bool custom() const {
    return !controls.isEmpty() || !modes.isEmpty() || !feature.title.isEmpty();
  }
  using Reader = std::function<QByteArray(const QString &)>;
  QString parse(const QByteArray &json, const PluginManifest &manifest,
                const Reader &read);
  static constexpr int limit = 64 * 1024;
};

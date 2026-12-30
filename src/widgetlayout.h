#pragma once
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QRect>
#include <QSet>

// Expand named groups and repeated rows once, before calculating any sizes.
struct LayoutGroups {
  QJsonObject expand(QJsonObject node, QString suffix = {});
  QString error;

private:
  QHash<QString, QJsonObject> groups;
};

// Resolve a plugin's layout on load and resize. Lua only sees ordinary labels.
struct WidgetLayout {
  QJsonArray labels;
  QHash<QString, QRect> boxes;
  QString error;
  WidgetLayout(const QJsonObject &root, QSize size, double scale = 1,
               QSet<QString> collapsed = {});

private:
  QSet<QString> collapsed;
  void arrange(const QJsonObject &group, QRectF area, double scale);
};

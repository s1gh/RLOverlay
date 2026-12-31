#include "animationprofiles.h"
#include "jsonfile.h"
#include "layout.h"
#include <algorithm>

Placement Placement::fromRect(QRect r, QSize screen, QSize base, bool hidden) {
  // Normalize within the available travel. Opposite edges stay pinned.
  auto fraction = [](int n, int travel) {
    return travel > 0 ? qBound(0., double(n) / travel, 1.) : 0.;
  };
  return {fraction(r.x(), screen.width() - r.width()),
          fraction(r.y(), screen.height() - r.height()),
          double(r.width()) / base.width(), double(r.height()) / base.height(),
          hidden};
}

QRect Placement::fitBase(QRect original, QSize monitor, QSize area) {
  if (area == monitor || monitor.isEmpty())
    return original;
  // Scale the reference size, never the user's saved scale. This keeps
  // adjacent widgets together when the entire game window shrinks.
  const auto factor = std::min({1., double(area.width()) / monitor.width(),
                                double(area.height()) / monitor.height()});
  auto base = (original.size() * factor).expandedTo({1, 1});
  return fromRect(original, monitor, original.size()).rect(area, base);
}

void Placement::multiplyScale(double factor) {
  factor = qBound(.5 / std::min(scale, scaleY), factor,
                  3. / std::max(scale, scaleY));
  scale *= factor;
  scaleY *= factor;
}

QRect Placement::rect(QSize screen, QSize base) const {
  QSize size(qMax(1, qRound(base.width() * qBound(.5, scale, 3.))),
             qMax(1, qRound(base.height() * qBound(.5, scaleY, 3.))));
  if (size.width() > screen.width() || size.height() > screen.height())
    size = size.scaled(screen, Qt::KeepAspectRatio).expandedTo({1, 1});
  return {{qRound(qBound(0., x, 1.) * (screen.width() - size.width())),
           qRound(qBound(0., y, 1.) * (screen.height() - size.height()))},
          size};
}

LayoutStore::LayoutStore(QString file, QString monitor, QString name)
    : path(file), monitor(monitor), preset(name) {
  QFile f(path);
  if (!f.exists())
    return;
  if (!f.open(QIODevice::ReadOnly)) {
    valid = false;
    return;
  }
  auto doc = QJsonDocument::fromJson(f.readAll());
  data = doc.object();
  valid = doc.isObject() && data["version"].toInt() == 1;
}
Placement LayoutStore::get(QString id, QRect original, QSize screen,
                           ResizeMode mode) const {
  auto widgets = data.value(key()).toObject();
  auto saved = widgets.value(id).toObject();
  auto p = Placement::fromRect(original, screen, original.size());
  if (saved.isEmpty())
    return p;
  double scale = qBound(.5, saved["scale"].toDouble(1), 3.);
  return {saved["x"].toDouble(p.x), saved["y"].toDouble(p.y), scale,
          mode == ResizeMode::Proportional
              ? scale
              : qBound(.5, saved["scaleY"].toDouble(scale), 3.),
          saved["hidden"].toBool()};
}
QMap<QString, QStringList> LayoutStore::presets() const {
  QMap<QString, QStringList> result;
  for (auto it = data.begin(); it != data.end(); ++it) {
    const auto split = it.key().lastIndexOf('/');
    if (split >= 0 && it.value().isObject())
      result[it.key().left(split)] << it.key().mid(split + 1);
  }
  return result;
}

// Browsing another preset shares the JSON snapshot until a write succeeds.
LayoutStore LayoutStore::forPreset(const QString &name) const {
  auto next = *this;
  next.preset = name;
  return next;
}

bool LayoutStore::copyFrom(const QString &sourceMonitor) {
  const auto source = data.value(sourceMonitor + "/" + preset);
  if (sourceMonitor == monitor || !source.isObject())
    return false;
  auto next = data;
  next[key()] = source;
  return write(next);
}

bool LayoutStore::removePreset() {
  if (preset == "default" || !data.contains(key()))
    return false;
  auto next = data;
  next.remove(key());
  return write(next);
}

bool LayoutStore::write(const QJsonObject &next) {
  if (!valid || !saveJson(path, next))
    return false;
  data = next;
  return true;
}

QString LayoutStore::profile() const {
  auto p = data["profile"].toString();
  return animationProfiles.contains(p) ? p : "balanced";
}
// Changing global motion settings must not create a monitor preset.
bool LayoutStore::saveProfile(const QString &name) {
  auto next = data;
  next["version"] = 1;
  next["profile"] = name;
  return write(next);
}

bool LayoutStore::resetAll() { return write({{"version", 1}}); }
bool LayoutStore::save(const QList<Item> &items, QString profile) {
  auto copy = data;
  auto widgets = copy[key()].toObject();
  for (const auto &item : items) {
    auto p = item.place;
    widgets[item.id] = QJsonObject{{"x", p.x},
                                   {"y", p.y},
                                   {"scale", p.scale},
                                   {"scaleY", p.scaleY},
                                   {"hidden", p.hidden}};
  }
  copy[key()] = widgets;
  copy["version"] = 1;
  copy["profile"] = profile;
  return write(copy);
}

#pragma once
#include <QStringList>

inline const QStringList animationProfiles{"competitive", "balanced",
                                           "quality"};

inline QString profileTitle(QString name) {
  if (!name.isEmpty())
    name[0] = name[0].toUpper();
  return name;
}

inline int profileFps(const QString &name) {
  return name == "competitive" ? 0 : name == "quality" ? 60 : 30;
}

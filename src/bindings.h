#pragma once
#include <QMap>
#include <QStringList>
#include <array>

struct Binding {
  // X11 and Hyprland use the same modifier bits.
  enum Modifier { Shift = 1, Ctrl = 4, Alt = 8, Super = 64 };
  QString name, description, key;
  int modifiers = 0;
  QStringList parts() const;
  QString text() const;
  QString trigger() const;
  bool parse(QString value);
};

using Bindings = std::array<Binding, 3>;
Bindings defaultBindings();

class ShortcutSettings {
  QString path;
  Bindings keys = defaultBindings();

public:
  explicit ShortcutSettings(QString file);
  const Bindings &bindings() const { return keys; }
  QString list() const;
  QMap<QString, QString> arguments(const QStringList &words) const;
  // An empty result means the new bindings were saved.
  QString change(const QString &args);
};

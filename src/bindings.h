#pragma once
#include <QString>
#include <array>

struct Binding {
  // X11 and Hyprland use the same modifier bits.
  enum Modifier { Shift = 1, Ctrl = 4, Alt = 8, Super = 64 };
  QString name, description, key;
  int modifiers = Ctrl | Shift;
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
  // An empty result means the new bindings were saved.
  QString change(const QString &args);
};

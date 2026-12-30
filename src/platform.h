#pragma once
#include "bindings.h"
#include <QWidget>
#include <functional>
enum class HudState { Visible, Hidden, Transparent };
HudState configureHudTransitions();
bool setLayerKeyboardExclusive(QWidget &widget, bool exclusive);
void positionWindow(QWidget &widget, QPoint origin, bool interactive);
// Desktop portals own their session bindings. Native grabs can be released
// whenever the game loses focus.
using ShortcutSwitch = std::function<void(bool)>;
ShortcutSwitch registerKeys(QObject &owner, const Bindings &bindings,
                            std::function<void(int)> action);

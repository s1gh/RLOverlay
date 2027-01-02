#pragma once
#include "bindings.h"
#include <QTimer>
#include <QWidget>
#include <functional>
enum class HudState { Visible, Hidden, Transparent };
HudState configureHudTransitions();
void showHudWindow(QWidget &widget, QWidget *openPanel);
// Keep one window mapped when switching between Console and Settings.
class PanelSurface final : public QWidget {
  QWidget *targetAt(QPoint pos);
  void mousePressEvent(QMouseEvent *event) override;
  void mouseMoveEvent(QMouseEvent *event) override;
#ifdef Q_OS_WIN
  void paintEvent(QPaintEvent *) override;
#endif

public:
  PanelSurface() { setMouseTracking(true); }
  std::function<QWidget *(QPoint)> hudTarget;
#ifdef Q_OS_WIN
  std::function<void(WId)> returnToGame;
#endif
};

class PanelInput final : public QTimer {
  QWidget &panel;
  QWidget &surface;
  QSize displaySize;
  QPoint panelOrigin;
  void fitSurface();
  bool eventFilter(QObject *source, QEvent *event) override;

public:
  explicit PanelInput(QWidget &widget);
  static void setMenuClickThrough(QWidget &surface, bool enabled);
  void place(QSize screen, QPoint origin);
  void open(QWidget *focus);
  void release();
};
void positionWindow(QWidget &widget, QPoint origin, bool interactive);
// Desktop portals own their session bindings. Native grabs can be released
// whenever the game loses focus.
using ShortcutSwitch = std::function<void(bool)>;
ShortcutSwitch registerKeys(QObject &owner, const Bindings &bindings,
                            std::function<void(int)> action);

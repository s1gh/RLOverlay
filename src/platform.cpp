#include "platform.h"
#include <QApplication>
#include <QScreen>
#include <QWindow>
#ifdef Q_OS_WIN
#include <windows.h>

#include <dwmapi.h>
#else
#include "waylandkeys.h"
#include <LayerShellQt/Window>
#endif

HudState configureHudTransitions() {
#ifndef Q_OS_WIN
  auto platform = QGuiApplication::platformName();
  if (platform == "xcb" || (platform.startsWith("wayland") &&
                            !WaylandKeys::disableLayerAnimations()))
    return HudState::Transparent;
#endif
  return HudState::Hidden;
}

bool setLayerKeyboardExclusive(QWidget &widget, bool exclusive) {
#ifndef Q_OS_WIN
  if (QGuiApplication::platformName().startsWith("wayland") &&
      widget.windowHandle()) {
    using Layer = LayerShellQt::Window;
    Layer::get(widget.windowHandle())
        ->setKeyboardInteractivity(exclusive
                                       ? Layer::KeyboardInteractivityExclusive
                                       : Layer::KeyboardInteractivityOnDemand);
    // Layer-shell keyboard changes take effect on the next surface commit.
    widget.update();
    return true;
  }
#else
  Q_UNUSED(widget)
  Q_UNUSED(exclusive)
#endif
  return false;
}

void positionWindow(QWidget &widget, QPoint origin, bool interactive) {
  widget.setWindowFlags(Qt::Tool | Qt::FramelessWindowHint |
                        Qt::WindowStaysOnTopHint);
  widget.setAttribute(Qt::WA_TranslucentBackground);
  if (!interactive) {
    widget.setWindowFlag(Qt::WindowTransparentForInput);
    widget.setWindowFlag(Qt::WindowDoesNotAcceptFocus);
    widget.setAttribute(Qt::WA_ShowWithoutActivating);
  }
  auto *target = widget.screen();
  for (auto *screen : QGuiApplication::screens()) {
    if (screen->name() == qApp->property("targetMonitor").toString()) {
      target = screen;
      break;
    }
  }
  if (target != widget.screen()) {
    // Wayland binds a layer surface to its output when it is mapped.
    widget.hide();
    widget.setScreen(target);
  }
  widget.move(target->geometry().topLeft() + origin);
#ifdef Q_OS_WIN
  const BOOL disabled = TRUE;
  DwmSetWindowAttribute(reinterpret_cast<HWND>(widget.winId()),
                        DWMWA_TRANSITIONS_FORCEDISABLED, &disabled,
                        sizeof(disabled));
#else
  if (QGuiApplication::platformName().startsWith("wayland")) {
    widget.winId();
    using Layer = LayerShellQt::Window;
    auto *surface = Layer::get(widget.windowHandle());
    surface->setScope("rloverlay");
    surface->setCloseOnDismissed(false);
#ifdef HAVE_LAYER_SCREEN
    surface->setScreen(target);
#endif
    surface->setLayer(Layer::LayerOverlay);
    surface->setAnchors(Layer::Anchors(Layer::AnchorLeft) | Layer::AnchorTop);
    surface->setExclusiveZone(-1);
    surface->setMargins({origin.x(), origin.y(), 0, 0});
    surface->setKeyboardInteractivity(interactive
                                          ? Layer::KeyboardInteractivityOnDemand
                                          : Layer::KeyboardInteractivityNone);
  }
#endif
}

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

static bool setLayerKeyboardExclusive(QWidget &widget, bool exclusive) {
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

PanelInput::PanelInput(QWidget &widget)
    : panel(widget), surface(*widget.window()) {
  if (&panel != &surface)
    panel.installEventFilter(this);
  surface.installEventFilter(this);
  setSingleShot(true);
  connect(this, &QTimer::timeout, this,
          [this] { setLayerKeyboardExclusive(surface, false); });
}

// Keep the shared surface mapped during panel handoffs. On Wayland its
// mask tells the compositor which part should receive pointer input.
void PanelInput::setMenuClickThrough(QWidget &surface, bool enabled) {
  surface.setProperty("menuClickThrough", enabled);
  if (enabled) {
    for (auto *child : surface.findChildren<QWidget *>(
             QString(), Qt::FindDirectChildrenOnly)) {
      if (!child->isHidden()) {
        surface.setMask(child->geometry());
        return;
      }
    }
  }
  surface.clearMask();
}

void PanelInput::place(QSize screen, QPoint origin) {
  if (&panel == &surface) {
    positionWindow(panel, origin, true);
    return;
  }
  panel.move(origin);
  // A hidden console may be refitted while Settings is changing screens.
  if (panel.isHidden() && surface.isVisible())
    return;
  surface.setFixedSize(screen);
  if (!panel.isHidden() && surface.property("menuClickThrough").toBool())
    surface.setMask(panel.geometry());
  if (!surface.isVisible() ||
      surface.screen()->name() != qApp->property("targetMonitor").toString())
    positionWindow(surface, {}, true);
}

void PanelInput::open(QWidget *focus) {
  // One mapped surface keeps the game from taking the pointer between
  // panels. Only initial activation needs a temporary keyboard request.
  if (!surface.isVisible() && setLayerKeyboardExclusive(surface, true))
    start(250);
  focus->setFocus(Qt::ShortcutFocusReason);
  if (&panel != &surface && surface.property("menuClickThrough").toBool())
    surface.setMask(panel.geometry());
  panel.show();
  panel.raise();
  if (&panel != &surface)
    surface.show();
  surface.activateWindow();
  focus->setFocus(Qt::ShortcutFocusReason);
}

void PanelInput::release() {
  if (isActive()) {
    stop();
    setLayerKeyboardExclusive(surface, false);
  }
}

bool PanelInput::eventFilter(QObject *source, QEvent *event) {
  if (source == &panel && &panel != &surface && event->type() == QEvent::Hide &&
      panel.isHidden()) {
    // A handoff shows the next panel before hiding the previous one.
    for (auto *child :
         surface.findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
      if (!child->isHidden())
        return false;
    surface.hide();
  }
  if (source == &surface &&
      (event->type() == QEvent::Hide ||
       event->type() == QEvent::WindowDeactivate ||
       (event->type() == QEvent::WindowActivate && surface.underMouse()) ||
       (event->type() == QEvent::Enter && surface.isActiveWindow())))
    release();
  return false;
}

void showHudWindow(QWidget &widget, QWidget *openPanel) {
  if (widget.isVisible())
    return;
  if (!openPanel) {
    widget.show();
    return;
  }

  auto *surface = openPanel->window();
#ifndef Q_OS_WIN
  if (QGuiApplication::platformName().startsWith("wayland")) {
    // Same-layer windows have no guaranteed order. Only lower newly mapped
    // widgets, and keep them below the shared Console/Settings surface.
    using Layer = LayerShellQt::Window;
    auto *layer = Layer::get(widget.windowHandle());
    if (layer->layer() != Layer::LayerTop) {
      layer->setLayer(Layer::LayerTop);
      QObject::connect(
          surface->windowHandle(), &QWindow::visibleChanged, layer,
          [layer, &widget] {
            layer->setLayer(Layer::LayerOverlay);
            widget.update();
          },
          Qt::SingleShotConnection);
    }
    widget.show();
    return;
  }
#endif
  widget.show();
  // Raise without activating the panel or changing keyboard focus.
  surface->raise();
}

void positionWindow(QWidget &widget, QPoint origin, bool interactive) {
  // Changing flags hides a visible Qt window. Apply the complete set at once
  // so repositioning a HUD never temporarily removes its click-through flags.
  auto flags = Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint;
  if (!interactive)
    flags |= Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus;
  widget.setWindowFlags(flags);
  widget.setAttribute(Qt::WA_TranslucentBackground);
  if (!interactive)
    widget.setAttribute(Qt::WA_ShowWithoutActivating);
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
    if (!widget.isVisible())
      surface->setLayer(Layer::LayerOverlay);
    surface->setAnchors(Layer::Anchors(Layer::AnchorLeft) | Layer::AnchorTop);
    surface->setExclusiveZone(-1);
    const QMargins margins(origin.x(), origin.y(), 0, 0);
    if (surface->margins() != margins) {
      surface->setMargins(margins);
      // A position-only layout change needs a surface commit even when
      // the widget's content stays unchanged.
      widget.update();
    }
    surface->setKeyboardInteractivity(interactive
                                          ? Layer::KeyboardInteractivityOnDemand
                                          : Layer::KeyboardInteractivityNone);
  }
#endif
}

#include "platform.h"
#include <QApplication>
#include <QDynamicPropertyChangeEvent>
#include <QScreen>
#include <QMouseEvent>
#include <QWindow>
#ifdef Q_OS_WIN
#include <QPainter>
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

QWidget *PanelSurface::targetAt(QPoint pos) {
  // Ignored events can bubble up from the console or Settings.
  if (!hudTarget || childAt(pos) || property("menuClickThrough").toBool())
    return nullptr;
  return hudTarget(pos);
}

void PanelSurface::mouseMoveEvent(QMouseEvent *event) {
  auto *target = targetAt(event->position().toPoint());
  const auto shape = target ? target->cursor().shape() : Qt::ArrowCursor;
  if (cursor().shape() != shape)
    setCursor(shape);
  QWidget::mouseMoveEvent(event);
}

void PanelSurface::mousePressEvent(QMouseEvent *event) {
  if (auto *target = targetAt(event->position().toPoint())) {
    QMouseEvent press(QEvent::MouseButtonPress, target->rect().center(),
                      event->globalPosition(), event->button(), event->buttons(),
                      event->modifiers());
    QApplication::sendEvent(target, &press);
    event->accept();
    return;
  }
  QWidget::mousePressEvent(event);
}

#ifdef Q_OS_WIN
void PanelSurface::paintEvent(QPaintEvent *) {
  // Windows passes clicks through zero-alpha pixels of layered windows.
  // Use the smallest nonzero alpha only while covering the game display.
  const int alpha = property("menuClickThrough").toBool() ? 0 : 1;
  QPainter painter(this);
  painter.setCompositionMode(QPainter::CompositionMode_Source);
  painter.fillRect(rect(), QColor(0, 0, 0, alpha));
}
#endif

PanelInput::PanelInput(QWidget &widget)
    : panel(widget), surface(*widget.window()) {
  if (&panel != &surface)
    panel.installEventFilter(this);
  surface.installEventFilter(this);
  setSingleShot(true);
  connect(this, &QTimer::timeout, this,
          [this] { setLayerKeyboardExclusive(surface, false); });
}

void PanelInput::setMenuClickThrough(QWidget &surface, bool enabled) {
  surface.setProperty("menuClickThrough", enabled);
}

void PanelInput::fitSurface() {
#ifdef Q_OS_WIN
  // Resizing a visible layered window on the first game snapshot can flash
  // its old frame. PanelSurface uses alpha for hit testing instead.
  panel.move(panelOrigin);
  surface.setFixedSize(displaySize);
  positionWindow(surface, {}, true);
#else
  // Leave the menu outside the layer entirely. In a match, cover the
  // display so Rocket League cannot recapture the pointer between panels.
  const bool compact = surface.property("menuClickThrough").toBool();
  const QPoint origin = compact ? panelOrigin : QPoint();
  panel.move(panelOrigin - origin);
  surface.setFixedSize(compact ? panel.size() : displaySize);
  positionWindow(surface, origin, true);
#endif
}

void PanelInput::place(QSize screen, QPoint origin) {
  if (&panel == &surface) {
    positionWindow(panel, origin, true);
    return;
  }
  displaySize = screen;
  panelOrigin = origin;
  // A hidden console may be refitted while Settings is changing screens.
  if (!panel.isHidden() || !surface.isVisible())
    fitSurface();
}

void PanelInput::open(QWidget *focus) {
  if (&panel != &surface)
    fitSurface();
  // One mapped surface keeps the game from taking the pointer between
  // panels. Only initial activation needs a temporary keyboard request.
  if (!surface.isVisible() && setLayerKeyboardExclusive(surface, true))
    start(250);
  focus->setFocus(Qt::ShortcutFocusReason);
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
  if (source == &surface && &panel != &surface && !panel.isHidden() &&
      event->type() == QEvent::DynamicPropertyChange &&
      static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() ==
          "menuClickThrough") {
#ifdef Q_OS_WIN
    surface.update();
#else
    fitSurface();
#endif
  }
  if (source == &panel && &panel != &surface && event->type() == QEvent::Hide &&
      panel.isHidden()) {
    // A handoff shows the next panel before hiding the previous one.
    for (auto *child :
         surface.findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
      if (!child->isHidden())
        return false;
#ifdef Q_OS_WIN
    // Windows can show the last layered frame before Qt paints on reopen.
    // Flush the empty surface while it is still mapped.
    surface.repaint();
    if (auto *shared = dynamic_cast<PanelSurface *>(&surface);
        shared && shared->isVisible() && shared->returnToGame)
      shared->returnToGame(shared->winId());
#endif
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
#ifdef Q_OS_WIN
  origin += qApp->property("gameOffset").toPoint();
#endif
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

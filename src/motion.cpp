#include "motion.h"
#include <QPainter>
#include <cmath>
#include <numbers>

Preset animationPreset(const QString &name) {
  static const QHash<QString, Preset> presets{
      {"fade", Preset::Fade},           {"pop", Preset::Pop},
      {"slam", Preset::Slam},           {"shake", Preset::Shake},
      {"pulse", Preset::Pulse},         {"flash", Preset::Flash},
      {"slideIn", Preset::SlideIn},     {"bounce", Preset::Bounce},
      {"shockwave", Preset::Shockwave}, {"glow", Preset::Glow},
      {"burst", Preset::Burst}};
  return presets.value(name, Preset::None);
}

static int duration(Preset preset) {
  switch (preset) {
  case Preset::Shockwave:
    return 540;
  case Preset::Burst:
    return 460;
  case Preset::Glow:
  case Preset::Bounce:
    return 400;
  default:
    return 240;
  }
}

// Fixed paths keep sparks deterministic and require no per-particle timers.
static void sparks(QPainter *p, double t, double radius, bool quality) {
  const int count = quality ? 18 : 8;
  p->save();
  p->setRenderHint(QPainter::Antialiasing);
  p->setOpacity(1 - t);
  QLineF lines[9];
  for (int group = 0; group < 2; ++group) {
    for (int i = 0; i < count / 2; ++i) {
      const int n = 2 * i + group;
      const double angle = 2 * std::numbers::pi * n / count;
      const QPointF dir(std::cos(angle), std::sin(angle));
      const double distance = radius * (.18 + t * (.55 + .12 * (n % 3)));
      lines[i] =
          QLineF(dir * distance, dir * (distance + radius * .2 * (1 - t)));
    }
    p->setPen(QPen(group ? QColor(255, 170, 67) : QColor(255, 242, 172),
                   1 + (1 - t) * radius * .055, Qt::SolidLine, Qt::FlatCap));
    p->drawLines(lines, count / 2);
  }
  p->restore();
}

void LabelEffect::draw(QPainter *p) {
  QPoint offset;
  const auto image = sourcePixmap(Qt::LogicalCoordinates, &offset);
  const auto box = sourceBoundingRect();
  const auto center = box.center();
  const double t = 1 - remaining;
  const double decay = remaining * remaining;
  const double wave = std::sin(t * std::numbers::pi);
  const double radius = qMin(box.width(), box.height()) * .49;
  p->save();
  p->setRenderHint(QPainter::SmoothPixmapTransform);
  p->translate(center);
  double scale = 1;
  switch (preset) {
  case Preset::Fade:
    p->setOpacity(1 - .65 * decay);
    break;
  case Preset::Pop:
    scale += .16 * std::sin(t * 5) * remaining;
    break;
  case Preset::Slam:
    scale += .32 * decay - .55 * qMax(0., 1 - t * 6);
    p->translate(0, -.14 * box.height() * decay * std::cos(t * 14));
    break;
  case Preset::Shake:
    p->translate(radius * .14 * remaining * std::sin(t * 32), 0);
    p->rotate(10 * remaining * std::sin(t * 20));
    break;
  case Preset::Pulse:
    scale += .09 * wave;
    break;
  case Preset::SlideIn:
    p->translate(-qMin(box.width() * .28, box.height()) * decay, 0);
    p->setOpacity(1 - decay);
    break;
  case Preset::Bounce:
    p->translate(0,
                 -.25 * box.height() * remaining * std::abs(std::sin(t * 8)));
    break;
  case Preset::Shockwave:
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setOpacity(decay);
    p->setPen(QPen(QColor("#fff4af"), 1 + 3 * decay));
    p->drawEllipse(QPointF(), radius * (1 - .8 * decay),
                   radius * (1 - .8 * decay));
    p->restore();
    scale += .22 * decay - .55 * qMax(0., 1 - t * 6);
    break;
  case Preset::Glow:
  case Preset::Flash: {
    QColor color =
        preset == Preset::Flash ? QColor(255, 100, 75) : QColor(255, 201, 85);
    color.setAlphaF(preset == Preset::Flash ? .85 * decay : .65 * wave);
    QRadialGradient light(QPointF(), 1);
    light.setColorAt(0, color);
    color.setAlpha(0);
    light.setColorAt(1, color);
    p->save();
    p->scale(box.width() * .5, box.height() * .5);
    p->fillRect(QRectF(-1, -1, 2, 2), light);
    p->restore();
    break;
  }
  case Preset::Burst:
  case Preset::None:
    break;
  }
  p->save();
  p->scale(scale, scale);
  p->translate(-center);
  p->drawPixmap(offset, image);
  p->restore();
  if (preset == Preset::Shockwave || preset == Preset::Burst)
    sparks(p, t, radius, quality);
  p->restore();
}

void LabelEffect::step(double value) {
  remaining = value;
  setEnabled(value > 0);
  update();
}

Motion::Motion() {
  clock.start();
  timer.setTimerType(Qt::PreciseTimer);
  QObject::connect(&timer, &QTimer::timeout, [this] { tick(); });
}

void Motion::startTimer() {
  if (!timer.isActive())
    timer.start((1000 + fps - 1) / fps);
}

void Motion::tick() {
  const auto now = clock.elapsed();
  active.removeIf([now](const Animation &f) {
    if (!f.effect || !f.label)
      return true;
    if (!f.label->isVisible()) {
      f.effect->step(0);
      return true;
    }
    if (now < f.start)
      return false;
    const double t = qMin(1., double(now - f.start) / f.duration);
    f.effect->step(1 - t);
    return t >= 1;
  });
  meters.removeIf([now](const Meter &m) {
    if (!m.label)
      return true;
    if (!m.label->isVisible()) {
      if (!m.draining)
        m.paint(m.to);
      return true;
    }
    // A drain predicts at most one game clock tick between snapshots.
    auto elapsed = now - m.start;
    if (m.draining) {
      double fill =
          qMax(0., m.from - double(qMin<qint64>(elapsed, 1000)) / m.duration);
      m.paint(fill);
      return elapsed >= 1000 || fill == 0;
    }
    const double t = qMin(1., double(elapsed) / m.duration);
    m.paint(std::lerp(m.from, m.to, t * (2 - t)));
    return t >= 1;
  });
  if (active.isEmpty() && meters.isEmpty())
    timer.stop();
}

void Motion::setProfile(QString name) {
  for (auto &f : active)
    if (f.effect)
      f.effect->step(0);
  for (auto &m : meters)
    if (m.label && !m.draining)
      m.paint(m.to);
  active.clear();
  meters.clear();
  timer.stop();
  fps = profileFps(name);
}

void Motion::meter(QLabel *label, double target, int drainMs, int smoothMs,
                   std::function<void(double)> paint) {
  const double current = label->property("fill").toDouble();
  const bool smooth = fps && label->isVisible() && smoothMs && !drainMs;
  for (const auto &m : meters)
    if (smooth && m.label == label && !m.draining && m.to == target &&
        m.duration == smoothMs)
      return;
  meters.removeIf([label](const Meter &m) { return m.label == label; });
  if (smooth && current != target)
    meters.append({label, clock.elapsed(), current, target, smoothMs, false,
                   std::move(paint)});
  else {
    if (current != target)
      paint(target);
    if (!fps || !drainMs || target <= 0 || !label->isVisible())
      return;
    meters.append(
        {label, clock.elapsed(), target, 0., drainMs, true, std::move(paint)});
  }
  startTimer();
}

void Motion::play(QLabel *label, Preset preset, int durationMs, int delayMs) {
  if (!fps || !label->isVisible())
    return;
  auto *effect = dynamic_cast<LabelEffect *>(label->graphicsEffect());
  if (!effect) {
    effect = new LabelEffect;
    label->setGraphicsEffect(effect);
  }
  active.removeIf([effect](const Animation &f) { return f.effect == effect; });
  effect->preset = preset;
  effect->quality = fps == 60;
  effect->step(delayMs && preset != Preset::SlideIn ? 0 : 1);
  active.append({label, effect, clock.elapsed() + delayMs,
                 durationMs ? durationMs : duration(preset)});
  startTimer();
}

void Motion::stop(QLabel *label) {
  active.removeIf([label](const Animation &f) {
    if (f.label != label)
      return false;
    if (f.effect)
      f.effect->step(0);
    return true;
  });
}

#include "motion.h"
#include <QPainter>
#include <QPainterPath>
#include <cmath>
#include <numbers>

Preset animationPreset(const QString &name) {
  static const QHash<QString, Preset> presets{
      {"fade", Preset::Fade},           {"pop", Preset::Pop},
      {"slam", Preset::Slam},           {"shake", Preset::Shake},
      {"pulse", Preset::Pulse},         {"flash", Preset::Flash},
      {"slideIn", Preset::SlideIn},     {"bounce", Preset::Bounce},
      {"shockwave", Preset::Shockwave}, {"glow", Preset::Glow},
      {"burst", Preset::Burst},         {"embers", Preset::Embers}};
  return presets.value(name, Preset::None);
}

static int duration(Preset preset) {
  switch (preset) {
  case Preset::Embers:
    return 2000;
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

// Shoot tapered shards out to the sides, leaving the centre legible.
static void sparks(QPainter *p, double t, QSizeF size, bool quality) {
  p->save();
  p->setRenderHint(QPainter::Antialiasing);
  p->setPen(Qt::NoPen);
  p->setOpacity(1 - t * t);
  for (int i = 0; i < (quality ? 18 : 8); ++i) {
    // A fixed scatter pattern keeps each shard on the same path across frames.
    double y = ((i * 7 + 3) % 19 - 9) / 10.;
    double x = (i % 2 ? 1 : -1) * (1 - .46 * y * y);
    QPointF ray(x * size.width() * .49, y * size.height() * .49);
    double travel = 1 - std::pow(1 - t, 3);
    QPointF tip = ray * (.32 + travel * (.44 + .06 * (i % 5)));
    QPointF tail = tip - ray * ((.18 + .06 * (i % 4)) * (1 - t));
    QPointF edge = QPointF(-y, x) * (size.height() * .04 * (1 - t));
    p->setBrush(i % 3 ? QColor(255, 193, 74) : QColor(255, 249, 207));
    p->drawPolygon(QPolygonF{tip, tail + edge, tail - edge});
  }
  p->restore();
}

// Mirror each tapered arc around the label. A fainter gold pair trails the
// first.
static void splitWave(QPainter *p, double t, QSizeF size) {
  p->save();
  p->setRenderHint(QPainter::Antialiasing);
  p->setPen(Qt::NoPen);
  for (int i = 0; i < 2; ++i) {
    const double progress = (t - .06 - i * .12) / .82;
    if (progress <= 0 || progress >= 1)
      continue;
    const double travel = 1 - std::pow(1 - progress, 3);
    const double x = size.width() * (.16 + .33 * travel);
    const double y = size.height() * (.15 + .30 * travel);
    const double bend = y * .55;
    const double thickness = size.height() * (.11 - .105 * progress);
    QPainterPath arc;
    arc.moveTo(x - bend, -y);
    arc.quadTo(x + bend, 0, x - bend, y);
    arc.quadTo(x + bend - 2 * thickness, 0, x - bend, -y);
    const double opacity = qMin(1., progress * 10) * (1 - progress * progress);
    p->setOpacity(i ? opacity * .62 : opacity);
    p->setBrush(i ? QColor(255, 177, 56) : QColor(255, 245, 200));
    p->drawPath(arc);
    p->scale(-1, 1);
    p->drawPath(arc);
    p->scale(-1, 1);
  }
  p->restore();
}

// SourceIn limits the highlight to the opaque pixels of the text or SVG.
static QPixmap glowMask(const QPixmap &image) {
  const auto small = (image.size() / 6).expandedTo(QSize(1, 1));
  auto result =
      image.scaled(small, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  QPainter painter(&result);
  painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
  painter.fillRect(QRectF({}, result.deviceIndependentSize()),
                   QColor(255, 182, 49));
  painter.end();
  return result.scaled((small * .6).expandedTo(QSize(1, 1)),
                       Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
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
  case Preset::Shockwave: {
    // Compress briefly, then rebound as the two wave fronts separate.
    const double hit = qMax(0., (t - .09) / .91);
    const double compression = qMax(0., 1 - t / .09);
    const double punch = .16 * std::exp(-6 * hit) * std::cos(hit * 14) -
                         .36 * compression * compression;
    scale += punch;
    p->translate(0, -box.height() * .25 * punch);
    splitWave(p, t, box.size());
    break;
  }
  case Preset::Glow: {
    // Downsample the silhouette for a soft halo without a full-size blur.
    const auto halo = glowMask(image);
    p->save();
    p->setOpacity(wave * .74);
    for (double factor : {1.12, 1.30}) {
      QSizeF size = box.size() * factor;
      p->drawPixmap(QRectF(-size.width() / 2, -size.height() / 2, size.width(),
                           size.height()),
                    halo, halo.rect());
    }
    p->restore();
    break;
  }
  case Preset::Flash: {
    const double w = box.width();
    const double x = w * (1.6 * t - .3);
    QLinearGradient streak(x - .3 * w, 0, x + .3 * w, .18 * w);
    streak.setColorAt(0, Qt::transparent);
    streak.setColorAt(.5, QColor(255, 255, 255, 185));
    streak.setColorAt(1, Qt::transparent);
    auto lit = image;
    QPainter sweep(&lit);
    sweep.setCompositionMode(QPainter::CompositionMode_SourceAtop);
    sweep.fillRect(QRectF({}, lit.deviceIndependentSize()), streak);
    sweep.end();
    p->drawPixmap(offset - center, lit);
    p->restore();
    return;
  }
  case Preset::Embers:
    p->drawPixmap(offset - center, image);
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(Qt::NoPen);
    for (int i = 0; i < (quality ? 24 : 12); ++i) {
      double u = (t - .03 * (i % 7)) / (.62 + .04 * (i % 5));
      if (u <= 0 || u >= 1)
        continue;
      p->save();
      p->translate(
          (i % 2 ? 1 : -1) *
              (.25 + .011 * (i * 13 % 20) + .03 * std::sin(i + u * 5)) *
              box.width(),
          (u * (.45 + .55 * u) - .5) * box.height());
      p->rotate(22 * std::sin(i + u * 6));
      p->setOpacity(std::sin(u * std::numbers::pi));
      p->setBrush(i % 3 ? QColor(255, 82, 73) : QColor(255, 184, 115));
      p->drawPolygon(QPolygonF{{0, -6}, {1.4, 0}, {0, 3}, {-1.4, 0}});
      p->restore();
    }
    p->restore();
    return;
  case Preset::Burst:
    sparks(p, t, box.size(), quality);
    break;
  case Preset::None:
    break;
  }
  p->save();
  p->scale(scale, scale);
  p->translate(-center);
  p->drawPixmap(offset, image);
  p->restore();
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

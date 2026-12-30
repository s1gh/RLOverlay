#pragma once
#include <QElapsedTimer>
#include <QGraphicsEffect>
#include <QLabel>
#include <QPainter>
#include <QPointer>
#include <QTimer>
#include <cmath>
#include <functional>

// Transform the cached label without moving the HUD surface or its neighbours.
class LabelEffect final : public QGraphicsEffect {
public:
  double remaining = 0;
  int impact = 0;
  void draw(QPainter *p) override {
    QPoint offset;
    const auto image = sourcePixmap(Qt::LogicalCoordinates, &offset);
    p->save();
    double amount = remaining * remaining;
    if (impact == 4) {
      // A single expanding shockwave behind the number, then settle.
      const auto box = sourceBoundingRect();
      const auto center = box.center();
      const double t = 1 - remaining;
      const double radius = box.width() * (.10 + .46 * (1 - amount));
      p->setRenderHint(QPainter::Antialiasing);
      p->translate(center);
      p->save();
      p->setOpacity(amount);
      p->setPen(QPen(QColor("#fff4af"), 1 + 3 * amount));
      p->drawEllipse(QPointF(), radius, radius);
      for (int i = 0; i < 18; ++i) {
        p->rotate(20);
        p->drawLine(QPointF(radius + 4, 0),
                    QPointF(radius + (i % 2 ? 10 : 19), 0));
      }
      p->restore();
      double zoom = 1 + .22 * amount - .55 * qMax(0., 1 - t * 6);
      p->scale(zoom, zoom);
      p->translate(-center);
    } else if (impact) {
      auto center = sourceBoundingRect().center();
      double zoom = 1 + .07 * impact * amount;
      p->translate(center.x() + impact * amount * std::sin(remaining * 18),
                   center.y());
      p->scale(zoom, zoom);
      p->translate(-center);
    } else {
      p->setOpacity(1 - .65 * amount);
    }
    p->drawPixmap(offset, image);
    p->restore();
  }
  void step(double value) {
    remaining = value;
    setEnabled(value > 0);
    update();
  }
};

// One clock runs only while labels are animating.
class Motion {
  struct Animation {
    QPointer<LabelEffect> effect;
    qint64 start;
    int duration;
  };
  struct Drain {
    QPointer<QLabel> label;
    qint64 start;
    double fill;
    int duration;
    std::function<void(double)> paint;
  };
  QList<Drain> drains;
  QList<Animation> active;
  QTimer timer;
  QElapsedTimer clock;
  int fps = 30;

public:
  Motion() {
    clock.start();
    timer.setTimerType(Qt::PreciseTimer);
    QObject::connect(&timer, &QTimer::timeout, [this] {
      auto now = clock.elapsed();
      active.removeIf([now](const Animation &f) {
        if (!f.effect)
          return true;
        auto t = qMin(1., double(now - f.start) / f.duration);
        f.effect->step(1 - t);
        return t >= 1;
      });
      drains.removeIf([now](const Drain &d) {
        if (!d.label || !d.label->isVisible())
          return true;
        // Predict at most one clock tick if the game stops sending data.
        auto elapsed = qMin<qint64>(now - d.start, 1000LL);
        double fill = qMax(0., d.fill - double(elapsed) / d.duration);
        d.paint(fill);
        return elapsed == 1000 || fill == 0;
      });
      if (active.isEmpty() && drains.isEmpty())
        timer.stop();
    });
  }
  void setProfile(QString name) {
    for (auto &fade : active)
      if (fade.effect)
        fade.effect->step(0);
    active.clear();
    drains.clear();
    timer.stop();
    fps = name == "competitive" ? 0 : name == "quality" ? 60 : 30;
  }
  void drain(QLabel *label, double fill, int duration,
             std::function<void(double)> paint) {
    drains.removeIf([label](const Drain &d) { return d.label == label; });
    if (!fps || duration <= 0 || fill <= 0 || !label->isVisible())
      return;
    drains.append({label, clock.elapsed(), fill, duration, std::move(paint)});
    if (!timer.isActive())
      timer.start((1000 + fps - 1) / fps);
  }
  void play(QLabel *label, int ms, int impact) {
    if (!fps || !ms)
      return;
    auto *effect = dynamic_cast<LabelEffect *>(label->graphicsEffect());
    if (!effect) {
      effect = new LabelEffect;
      label->setGraphicsEffect(effect);
    }
    active.removeIf(
        [effect](const Animation &f) { return f.effect == effect; });
    effect->impact = impact;
    effect->step(1);
    active.append({effect, clock.elapsed(), ms});
    if (!timer.isActive())
      timer.start((1000 + fps - 1) / fps);
  }
};

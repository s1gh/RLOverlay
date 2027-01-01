#pragma once
#include "animationprofiles.h"
#include <QElapsedTimer>
#include <QGraphicsEffect>
#include <QLabel>
#include <QPointer>
#include <QTimer>
#include <functional>

enum class Preset {
  None,
  Fade,
  Pop,
  Slam,
  Shake,
  Pulse,
  Flash,
  SlideIn,
  Bounce,
  Shockwave,
  Glow,
  Burst,
  Embers
};

Preset animationPreset(const QString &name);

// Transform a cached label without moving its layout box or its neighbours.
class LabelEffect final : public QGraphicsEffect {
public:
  double remaining = 0;
  Preset preset = Preset::None;
  bool quality = false;
  void draw(QPainter *p) override;
  void step(double value);
};

// One clock runs only while labels or meters are animating.
class Motion {
  struct Animation {
    QPointer<QLabel> label;
    QPointer<LabelEffect> effect;
    qint64 start;
    int duration;
  };
  struct Meter {
    QPointer<QLabel> label;
    qint64 start;
    double from, to;
    int duration;
    bool draining;
    std::function<void(double)> paint;
  };
  QList<Meter> meters;
  QList<Animation> active;
  QTimer timer;
  QElapsedTimer clock;
  int fps = 30;

  void startTimer();
  void tick();

public:
  Motion();
  void setProfile(QString name);
  void meter(QLabel *label, double target, int drainMs, int smoothMs,
             std::function<void(double)> paint);
  void play(QLabel *label, Preset preset, int durationMs = 0, int delayMs = 0);
  void stop(QLabel *label);
};

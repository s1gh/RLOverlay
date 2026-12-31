#include "metrics.h"
#include "plugins.h"

Metrics::Widget &Metrics::widget(Plugin &plugin) {
  auto &item = widgets[plugin.id];
  // Reloading reuses the ID, but starts a new set of widget counters.
  if (item.instance != &plugin) {
    item = {};
    item.instance = &plugin;
  }
  return item;
}

void Metrics::finishWarmup(const Plugins &plugins) {
  startMs = elapsed();
  recording = true;
  for (const auto &p : plugins.active) {
    auto &item = widget(*p);
    item.updates = p->updates;
    item.paints = p->paints;
    item.callbacks = p->callbacks;
    item.animations = p->animations;
  }
}

void Metrics::decoded(qint64 start, bool valid) {
  if (!recording)
    return;
  if (valid)
    decode.add(now() - start);
  else
    ++invalid;
}

qint64 Metrics::beginDispatch(const QString &event) {
  if (!recording)
    return 0;
  const auto start = now();
  if (event == "UpdateState") {
    if (ticks)
      gaps.add(start - lastTick);
    else
      firstTick = start;
    lastTick = start;
    ++ticks;
  } else if (event == "Disconnected") {
    ++disconnects;
  }
  return start;
}

void Metrics::delivered(Plugin &plugin, qint64 start) {
  if (recording)
    widget(plugin).delivery.add(now() - start);
}

void Metrics::dispatched(qint64 start) {
  if (recording)
    dispatch.add(now() - start);
}

void Metrics::lostFocus() {
  if (recording)
    ++focusLosses;
}

QJsonObject Metrics::report(const Plugins &plugins) {
  const auto duration = recording ? elapsed() - startMs : 0;
  QJsonObject details;
  for (const auto &p : plugins.active) {
    auto &item = widget(*p);
    details[p->id] = QJsonObject{{"updates", p->updates - item.updates},
                                 {"paints", p->paints - item.paints},
                                 {"callbacks", p->callbacks - item.callbacks},
                                 {"animations", p->animations - item.animations},
                                 {"error", p->error},
                                 {"x", p->placed.x()},
                                 {"y", p->placed.y()},
                                 {"width", p->placed.width()},
                                 {"height", p->placed.height()},
                                 {"hidden", p->hiddenByUser},
                                 {"visibleInMatch", p->visibleInMatch()},
                                 {"delivery", item.delivery.report()}};
  }
  return {{"measured_ms", duration},
          {"focus_losses", focusLosses},
          {"ticks", ticks},
          {"invalid", invalid},
          {"disconnects", disconnects},
          {"tick_span_ms", (lastTick - firstTick) / 1e6},
          {"decode", decode.report()},
          {"dispatch", dispatch.report()},
          {"tick_gaps", gaps.report()},
          {"plugins", details}};
}

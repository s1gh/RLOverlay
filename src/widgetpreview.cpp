#include "widgetpreview.h"
#include "feed.h"
#include <QJsonArray>
#include <QPainter>

WidgetPreview::WidgetPreview(Plugins &plugins, QString id,
                             const QJsonObject &display, QString profile,
                             Appearance appearance)
    : manager(plugins), pluginId(id), rendering(profile), look(appearance) {
  setObjectName("widgetPreview");
  game.display = display;
  game.state = Feed::sample(87);
  game.me = game.state["Players"].toArray().first().toObject();
  game.player = game.me["PrimaryId"].toString();
  game.opponents = {{"Epic|456|0", 3}};
  game.phase = "live";
  game.mode = "match";
  replay();
  setAccessibleName(widget->title + " preview");
}

void WidgetPreview::replay() {
  // Start fresh so even a repeated value can trigger a real label impact.
  motion.setProfile(rendering);
  widget = manager.makePreview(pluginId, game, motion, this);
  widget->setHudOpacity(look.widgetOpacity);
  if (!widget->error.isEmpty())
    widget->hide();
  else
    center();
  update();
}

void WidgetPreview::center() {
  if (!widget || !widget->error.isEmpty())
    return;
  const auto room = (size() - QSize(40, 28)).expandedTo({1, 1});
  auto bounds = widget->original;
  if (bounds.width() > room.width() || bounds.height() > room.height())
    bounds.setSize(
        bounds.size().scaled(room, Qt::KeepAspectRatio).expandedTo({1, 1}));
  bounds.moveCenter(rect().center());
  widget->place(bounds);
  // Keep the scale fixed, but center only the rows the preview actually shows.
  const auto content = widget->contentBounds();
  if (!content.isEmpty())
    widget->move(rect().center() - content.center());
}

void WidgetPreview::paintEvent(QPaintEvent *) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  p.setPen(QColor(look.theme->border));
  p.setBrush(QColor(look.theme->base).darker(125));
  p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 9, 9);
  if (!widget->error.isEmpty()) {
    p.setPen(QColor(look.theme->error));
    p.drawText(rect().adjusted(16, 10, -16, -10),
               Qt::AlignCenter | Qt::TextWordWrap, widget->error);
    return;
  }
  p.setPen(QColor(look.theme->surface));
  for (int x = 12; x < width() - 8; x += 16)
    for (int y = 12; y < height() - 8; y += 16)
      p.drawPoint(x, y);
  p.setPen(QPen(QColor(look.theme->border), 1.5));
  for (int x : {-1, 1})
    for (int y : {-1, 1}) {
      QPoint corner(x < 0 ? 13 : width() - 13, y < 0 ? 13 : height() - 13);
      p.drawLine(corner, corner - QPoint(8 * x, 0));
      p.drawLine(corner, corner - QPoint(0, 8 * y));
    }
}

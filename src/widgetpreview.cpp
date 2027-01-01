#include "widgetpreview.h"
#include "feed.h"
#include <QJsonArray>
#include <QPainter>

WidgetPreview::WidgetPreview(Plugins &plugins, QString id,
                             const QJsonObject &display, QString profile,
                             Appearance appearance, bool showFrame)
    : rendering(profile), framed(showFrame), look(appearance) {
  setObjectName("widgetPreview");
  game.display = display;
  game.state = Feed::sample(87);
  game.me = game.state["Players"].toArray().first().toObject();
  game.player = game.me["PrimaryId"].toString();
  game.opponents = {{"Epic|456|0", 3}};
  game.phase = "live";
  game.mode = "match";
  motion.setProfile(rendering);
  widget = plugins.makePreview(id, game, motion, this);
  widget->setHudOpacity(look.widgetOpacity);
  setAccessibleName(widget->title + " preview");
  if (!widget->error.isEmpty())
    widget->hide();
  else
    center();
}

void WidgetPreview::center() {
  if (!widget || !widget->error.isEmpty())
    return;
  const auto room =
      (framed ? size() - QSize(40, 28) : size()).expandedTo({1, 1});
  auto bounds = widget->original;
  if (!framed || bounds.width() > room.width() ||
      bounds.height() > room.height())
    bounds.setSize(
        bounds.size().scaled(room, Qt::KeepAspectRatio).expandedTo({1, 1}));
  bounds.moveCenter(rect().center());
  widget->place(bounds);
  if (!framed)
    return;
  // Keep the scale fixed, but center only the rows the preview actually shows.
  const auto content = widget->contentBounds();
  if (!content.isEmpty())
    widget->move(rect().center() - content.center());
}

void WidgetPreview::paintEvent(QPaintEvent *) {
  if (!framed && widget->error.isEmpty())
    return;
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  p.setPen(QColor(look.theme->border));
  QRadialGradient light(width() / 2., 0, qMax(width() / 2., double(height())));
  light.setColorAt(0, QColor(look.theme->hover));
  light.setColorAt(1, QColor(look.theme->base).darker(115));
  p.setBrush(light);
  p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 9, 9);
  if (!widget->error.isEmpty()) {
    p.setPen(QColor(look.theme->error));
    p.drawText(rect().adjusted(16, 10, -16, -10),
               Qt::AlignCenter | Qt::TextWordWrap, widget->error);
    return;
  }
  const auto title = QStringLiteral("HUD PREVIEW");
  auto font = p.font();
  font.setPixelSize(11);
  font.setBold(true);
  font.setLetterSpacing(QFont::AbsoluteSpacing, 1);
  p.setFont(font);
  const auto caption = p.fontMetrics().boundingRect(title).translated(18, 26);
  if (!widget->geometry().intersects(caption.adjusted(-8, -8, 8, 8))) {
    p.setPen(QColor(look.theme->muted));
    p.drawText(18, 26, title);
  }
}

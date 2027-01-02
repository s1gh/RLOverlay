#include "bingotile.h"
#include <QPainter>
#include <QPixmapCache>
#include <QSvgRenderer>

namespace {
// Match the distinctive part of a challenge first. Custom server labels
// without a known motif still get a manual claim symbol.
QString symbol(const QString &name) {
  static const std::pair<QString, QString> rules[] = {
      {"Rule 1", "link"},       {"Open net", "net"},   {"Sorry", "chat"},
      {"Own goal", "own"},      {"What a", "chat"},    {"gg", "chat"},
      {"Double tap", "double"}, {"0:00", "time"},      {"Late", "time"},
      {"5s", "time"},           {"OT goal", "time"},   {"Instant OT", "time"},
      {"km/h", "speed"},        {"whiff", "miss"},     {"miss", "miss"},
      {"pinch", "pinch"},       {"Kuxir", "pinch"},    {"boost", "boost"},
      {"demo", "demo"},         {"save", "save"},      {"block", "save"},
      {"clear", "save"},        {"Wave dash", "wave"}, {"Pool shot", "pool"},
      {"flick", "flick"},       {"wall", "wall"},      {"post", "bar"},
      {"bar", "bar"},           {"backboard", "bar"},  {"kickoff", "kick"},
      {"aerial", "air"},        {"air", "air"},        {"ceiling", "air"},
      {"reset", "bounce"},      {"bounce", "bounce"},  {"pogo", "bounce"},
      {"win", "win"},           {"MVP", "win"},        {"goal", "goal"},
      {"score", "goal"}};
  for (const auto &[word, key] : rules)
    if (name.contains(word, Qt::CaseInsensitive))
      return key;
  return "play";
}

QPixmap icon(const QString &key, QColor color, int pixels) {
  const auto id = "bingo/" + key + color.name() + QString::number(pixels);
  QPixmap image;
  if (QPixmapCache::find(id, &image))
    return image;
  static const QHash<QString, QString> paths{
      {"wall", "M3 3v18m4-3 6-5 1-8m-4 4 4-5 3 6"},
      {"link",
       "M9 15l6-6M7 11l-2 2a4 4 0 0 0 6 6l2-2m-2-10 2-2a4 4 0 0 1 6 6l-2 2"},
      {"air", "M2 13 22 3l-7 18-4-7zM11 14 22 3"},
      {"bar", "M3 18V5h18v13M9 11a3 3 0 1 0 6 0 3 3 0 1 0-6 0"},
      {"double", "M3 15l6-6-6-6m9 12 6-6-6-6M3 20h16"},
      {"own", "M4 10h11a6 6 0 0 1 0 12h-3M10 4l-6 6 6 6"},
      {"boost", "M14 2 4 14h7l-1 8 10-13h-7z"},
      {"save", "M12 2 3 6v5q0 7 9 11 9-4 9-11V6zM8 12l3 3 5-6"},
      {"star", "M12 2l3 6 7 1-5 5 1 7-6-3-6 3 1-7-5-5 7-1z"},
      {"wave", "M2 15q3-8 6-3t6-1 7-3M15 5l6 3-2 6"},
      {"time", "M21 13a9 9 0 1 1-18 0 9 9 0 1 1 18 0M12 8v5l4 2M10 1h4"},
      {"pinch", "M1 12h6m-4-4 4 4-4 4m20-4h-6m4-4-4 4 4 4M12 5v14"},
      {"miss", "M5 5l14 14M5 19 19 5"},
      {"pool", "M2 19l8-8m-6 0h6v6M21 7a4 4 0 1 1-8 0 4 4 0 1 1 8 0"},
      {"flick", "M3 19Q14 19 17 4m-7 5 7-5 3 8"},
      {"demo", "M10 8l3-6 2 6 7-3-4 8 4 4-7-1-3 6-3-6-7 1 4-5-4-7z"},
      {"check", "M4 12l5 5L20 6"},
      {"net", "M2 19V5h16v14M6 10l7 7m0-7-7 7M22 4v2"},
      {"goal", "M3 20V5h18v15M8 14l3 3 6-7"},
      {"chat", "M3 4h18v13H11l-6 4v-4H3zM8 10h8"},
      {"win",
       "M6 3h12v4q0 8-6 8T6 7zM6 5H2q0 7 6 7m10-7h4q0 7-6 7m-4 3v6m-5 0h10"},
      {"play", "M12 2l10 10-10 10L2 12zM9 12h6"},
      {"speed", "M2 17a10 10 0 0 1 20 0M12 17l5-8M6 17h1m10 0h1"},
      {"bounce", "M2 20h20M3 5l8 11 8-12m-6 1 6-1 1 6"},
      {"kick", "M3 12h18M12 3v18M18 12a6 6 0 1 1-12 0 6 6 0 1 1 12 0"},
  };
  QSvgRenderer svg(
      QString(
          R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="%1" fill="none" stroke="%2" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round"/></svg>)")
          .arg(paths.value(key), color.name())
          .toUtf8());
  image = QPixmap(pixels, pixels);
  image.fill(Qt::transparent);
  QPainter painter(&image);
  svg.render(&painter);
  painter.end();
  QPixmapCache::insert(id, image);
  return image;
}
} // namespace

void BingoTile::paintEvent(QPaintEvent *event) {
  const auto state = property("state").toString();
  // Keep the original layout where the flag, stripe or final result needs it.
  if (text().isEmpty() || text() == "·" || state.endsWith("Point") ||
      state.endsWith("Top") || state == "win" || state == "rival" ||
      state == "inactive")
    return HudLabel::paintEvent(event);

  QFrame::paintEvent(event);
  QPainter p(this);
  auto area = contentsRect();
  const auto scale = qMin(width() / 71., height() / 42.);
  const int gap = qMax(1, qRound(2 * scale));
  area.adjust(gap, 0, -gap, 0);
  const auto lines = text().split('\n');
  const bool counter = lines.size() == 2 && lines.last().contains('/') &&
                       lines.last().at(0).isDigit();
  const auto name = counter ? lines.first() : lines.join(" ");
  const bool done = state == "done" || state == "duelDone" || state == "shared";
  const bool locked = state == "locked";
  const bool free = name == "FREE";
  const auto ink = palette().color(QPalette::WindowText);
  auto draw = [&](const QRect &box, const QString &value, int size,
                  QColor color) {
    auto face = font();
    face.setPixelSize(qMax(1, qRound(size * scale)));
    const int width = QFontMetrics(face).horizontalAdvance(value);
    if (width > box.width())
      face.setStretch(qMax(1, 100 * box.width() / width));
    p.setFont(face);
    p.setPen(color);
    p.drawText(box, Qt::AlignCenter, value);
  };
  QRect top = area;
  top.setHeight(qRound(area.height() * .54));
  QRect bottom = area;
  bottom.setTop(top.bottom() - gap);
  bottom.adjust(0, 0, 0, -gap);
  // Very long challenges keep the server's two-line break alongside the icon.
  const bool longName =
      !counter && lines.size() == 2 &&
      QFontMetrics(font()).horizontalAdvance(name) > area.width() * 1.38;
  if (longName) {
    top = area;
    top.setWidth(qRound(16 * scale));
    bottom = area;
    bottom.setLeft(top.right() + gap);
  }
  if (counter && !done && !locked) {
    draw(top, lines.last(), 15, Qt::white);
  } else {
    const auto key = free     ? "star"
                     : done   ? "check"
                     : locked ? "miss"
                              : symbol(name);
    const QColor color = done || locked ? ink : QColor("#75caff");
    const int side = qMax(1, qRound((longName ? 14 : 18) * scale));
    QRect target(0, 0, side, side);
    target.moveCenter(top.center());
    p.drawPixmap(target,
                 icon(key, color, qMax(1, qRound(side * devicePixelRatioF()))));
  }
  if (longName) {
    auto row = bottom;
    row.setHeight(bottom.height() / 2);
    draw(row, lines.first(), 11, ink);
    row.translate(0, row.height() - gap);
    draw(row, lines.last(), 11, ink);
  } else
    draw(bottom, name, 12, ink);
}

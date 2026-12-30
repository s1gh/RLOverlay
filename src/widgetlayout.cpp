#include "widgetlayout.h"

QJsonObject LayoutGroups::expand(QJsonObject node, QString suffix) {
  if (node.contains("use")) {
    const auto name = node.take("use").toString();
    if (!groups.contains(name)) {
      error = "Unknown layout group " + name;
      return {};
    }
    auto result = groups.value(name);
    for (auto it = node.begin(); it != node.end(); ++it)
      result[it.key()] = it.value();
    node = result;
  }
  const auto name = node.take("group").toString();
  if (node.contains("children")) {
    QJsonArray children;
    for (const auto child : node.value("children").toArray()) {
      auto item =
          child.isString() ? QJsonObject{{"id", child}} : child.toObject();
      const bool repeated = item.contains("repeat");
      const int count = repeated ? item.take("repeat").toInt() : 1;
      if (count < 1 || count > 32 || (repeated && !suffix.isEmpty())) {
        error = "Use 1–32 repeats without nesting";
        return {};
      }
      for (int i = 1; i <= count; ++i) {
        children.append(expand(item, repeated ? QString::number(i) : suffix));
        if (!error.isEmpty())
          return {};
      }
    }
    // Turn a grid into ordinary rows once, after numbering repeated labels.
    if (node.contains("columns")) {
      const int columns = node.take("columns").toInt();
      if (node["direction"] != "column" || columns < 1 || children.isEmpty() ||
          children.size() % columns != 0) {
        error = "Use columns on a column group with complete rows";
        return {};
      }
      QJsonArray rows;
      for (int i = 0; i < children.size(); i += columns) {
        QJsonArray cells;
        for (int j = 0; j < columns; ++j)
          cells.append(children.at(i + j));
        rows.append(QJsonObject{{"direction", "row"},
                                {"gap", node.value("gap")},
                                {"children", cells}});
      }
      children = rows;
    }
    node["children"] = children;
  } else if (!suffix.isEmpty() && !node.value("id").toString().isEmpty()) {
    node["id"] = node.value("id").toString() + suffix;
  }
  if (!name.isEmpty()) {
    if (groups.contains(name) || !suffix.isEmpty()) {
      error = "Use unique group names outside repeated rows: " + name;
      return {};
    }
    groups.insert(name, node);
  }
  return node;
}

WidgetLayout::WidgetLayout(const QJsonObject &root, QSize size, double scale,
                           QSet<QString> hidden)
    : collapsed(std::move(hidden)) {
  arrange(root, QRectF(QPointF(), size), scale);
}

void WidgetLayout::arrange(const QJsonObject &group, QRectF area,
                           double scale) {
  const auto direction =
      group.contains("direction") ? group["direction"].toString() : "row";
  const bool row = direction == "row", stack = direction == "stack";
  const auto children = group["children"].toArray();
  const auto align =
      group.contains("align") ? group["align"].toString() : "center";
  if (children.isEmpty())
    error = "Expected a nonempty children array";
  else if (!row && !stack && direction != "column")
    error = "Expected direction row, column or stack";
  else if (align != "center" && align != "start" && align != "end")
    error = "Expected align start, center or end";
  if (!error.isEmpty())
    return;
  auto number = [&](QJsonValue value, double fallback = 0.) {
    if (value.isUndefined())
      return fallback;
    if (!value.isDouble() || value.toDouble() < 0 || value.toDouble() > 4096)
      error = "Layout dimensions and weights must be numbers from 0 to 4096";
    return value.toDouble();
  };
  const double padding = number(group["padding"]) * scale;
  const double gap = number(group["gap"]) * scale;
  area.adjust(padding, padding, -padding, -padding);
  const double length = row ? area.width() : area.height();
  const double breadth = row ? area.height() : area.width();

  // Reserve fixed sizes first, then share the remaining space by weight.
  struct Cell {
    QJsonObject node;
    double length, breadth, grow;
  };
  QList<Cell> cells;
  double remaining = length, weights = 0;
  for (auto child : children) {
    const auto node = child.toObject();
    const auto id = node.value("id").toString();
    if (collapsed.contains(id)) {
      boxes.insert(id, QRect());
      continue;
    }
    if (!cells.isEmpty())
      remaining -= gap;
    const double size = number(node.value("size"));
    const double main = number(node.value(row ? "w" : "h"), size) * scale;
    const double cross = number(node.value(row ? "h" : "w"), size) * scale;
    const double grow = number(node.value("grow"), main ? 0 : 1);
    cells.append({node, main, cross, grow});
    remaining -= main;
    weights += grow;
  }
  if (!error.isEmpty())
    return;
  if (area.isEmpty() || (!stack && remaining < -0.001)) {
    error = "Layout exceeds its container. Reduce padding, gaps or fixed sizes";
    return;
  }

  double cursor = !stack && !weights ? remaining / 2 : 0;
  for (const auto &cell : cells) {
    double main = cell.length;
    if (stack)
      main = main ? main : length;
    else if (weights)
      main += remaining * cell.grow / weights;
    const double cross = cell.breadth ? cell.breadth : breadth;
    if (main <= 0 || cross > breadth + 0.001 || main > length + 0.001) {
      error = "Layout child does not fit its container";
      return;
    }
    const double alignment = align == "start" ? 0 : align == "end" ? 1 : .5;
    const double offset = (breadth - cross) * alignment;
    const double pos = stack ? (length - main) * alignment : cursor;
    QRectF box = row ? QRectF(pos, offset, main, cross)
                     : QRectF(offset, pos, cross, main);
    box.translate(area.topLeft());
    cursor += main + gap;
    if (cell.node["spacer"].toBool())
      continue;
    if (cell.node.contains("children")) {
      arrange(cell.node, box, scale);
      if (!error.isEmpty())
        return;
      continue;
    }
    const auto id = cell.node["id"].toString();
    if (id.isEmpty() || boxes.contains(id)) {
      error =
          id.isEmpty() ? "Each label needs an id" : "Duplicate label id " + id;
      return;
    }
    labels.append(cell.node);
    auto rect = box.toRect();
    if (cell.node.contains("size"))
      rect.setSize({qRound(box.width()), qRound(box.height())});
    boxes.insert(id, rect);
  }
}

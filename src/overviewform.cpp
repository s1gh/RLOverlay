#include "overviewform.h"
#include "plugin.h"
#include <QButtonGroup>
#include <QPainter>
#include <QSvgRenderer>

using namespace SettingsControls;

namespace {
QPixmap artwork(const QByteArray &source) {
  QSvgRenderer svg(source);
  QPixmap image(248, 248);
  image.setDevicePixelRatio(2);
  image.fill(Qt::transparent);
  QPainter painter(&image);
  QRectF bounds(QPointF(),
                svg.viewBoxF().size().scaled(124, 124, Qt::KeepAspectRatio));
  bounds.moveCenter(QPointF(62, 62));
  svg.render(&painter, bounds);
  painter.end();
  return image;
}

// Keep longer selectors usable in the compact launcher.
QButtonGroup *segments(QWidget *parent,
                       const QList<PluginOverview::Choice> &choices,
                       const QString &prefix, const QString &selected,
                       bool mode) {
  auto *group = new QButtonGroup(parent);
  auto *grid = new QGridLayout(parent);
  grid->setContentsMargins(0, 0, 0, 0);
  grid->setSpacing(6);
  const int columns = mode ? 4 : 3;
  for (int i = 0; i < choices.size(); ++i) {
    const auto &choice = choices[i];
    auto *item =
        button(choice.label, prefix + choice.value, {}, "overviewChoice");
    item->setCheckable(true);
    item->setAccessibleName(choice.label);
    item->setAccessibleDescription(choice.card.description);
    item->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    group->addButton(item, i);
    grid->addWidget(item, i / columns, i % columns);
    grid->setColumnStretch(i % columns, 1);
    if (mode)
      QObject::connect(item, &QPushButton::toggled, item,
                       [item, label = choice.label](bool on) {
                         item->setText(on ? "✓  " + label : label);
                       });
    item->setChecked(choice.value == selected);
  }
  if (!group->checkedButton())
    group->button(0)->setChecked(true);
  return group;
}
} // namespace

QPixmap OverviewForm::modeArtwork(const QString &mode) const {
  for (const auto &choice : spec.modes)
    if (choice.value == mode && !choice.card.artwork.isEmpty())
      return artwork(choice.card.artwork);
  return {};
}

OverviewForm::OverviewForm(const Plugin &plugin, const Theme &theme,
                           QScrollArea *scroll, QJsonObject initial,
                           Change change, std::function<void(QString)> run)
    : spec(plugin.overview), values(initial) {
  auto *form = new QVBoxLayout(this);
  form->setContentsMargins(0, 0, 0, 0);
  form->setSpacing(12);
  selector = new QWidget;
  form->addWidget(selector);
  auto remaining = plugin.options;
  if (!spec.modes.isEmpty()) {
    remaining.remove(spec.modeKey);
    auto *group = segments(selector, spec.modes, plugin.id + "-",
                           value(spec.modeKey), true);
    values[spec.modeKey] = spec.modes[group->checkedId()].value;
    connect(group, &QButtonGroup::idClicked, this, [this, change](int index) {
      const auto next = spec.modes[index].value;
      if (next == value(spec.modeKey))
        return;
      values[spec.modeKey] = next;
      setJoining(false);
      change(spec.modeKey, next);
    });
  }
  auto *panel = new QFrame;
  panel->setObjectName("overviewPanel");
  form->addWidget(panel);
  content = new QVBoxLayout(panel);
  content->setContentsMargins(20, 16, 20, 16);
  content->setSpacing(12);
  auto *feature = new QWidget;
  auto *main = new QHBoxLayout(feature);
  main->setContentsMargins(0, 0, 0, 0);
  main->setSpacing(20);
  copy = new QVBoxLayout;
  main->addLayout(copy, 1);
  main->setAlignment(copy, Qt::AlignVCenter);
  copy->setSpacing(7);
  copy->addWidget(eyebrow = label({}, "overviewEyebrow"));
  copy->addWidget(title = label({}, "overviewHeading"));
  copy->addWidget(description = label({}));
  illustration = label({});
  illustration->setFixedSize(124, 124);
  main->addWidget(illustration, 0, Qt::AlignVCenter);
  content->addWidget(feature);
  feature->setVisible(!spec.modes.isEmpty() || !spec.feature.title.isEmpty());
  if (spec.room()) {
    primary = button(spec.createLabel, "overviewPrimary", {}, "primary");
    primary->setParent(panel);
  }

  auto controls = spec.controls;
  for (const auto &control : spec.controls)
    if (control.type != "action")
      remaining.remove(control.setting);
  for (auto it = remaining.cbegin(); it != remaining.cend(); ++it) {
    PluginOverview::Control extra;
    extra.type = "setting";
    extra.setting = it.key();
    controls.append(extra);
  }
  for (const auto &control : controls) {
    const auto key = control.setting;
    auto *holder = new QWidget;
    auto *box = new QVBoxLayout(holder);
    box->setContentsMargins(0, 0, 0, 0);
    rows.append({holder, control.when});
    content->addWidget(holder);
    if (control.type == "segmentedControl") {
      auto *line = row(box);
      line->setSpacing(6);
      auto *caption = label(control.label, "rowTitle");
      caption->setFixedWidth(168);
      line->addWidget(caption);
      auto *buttons = new QWidget;
      line->addWidget(buttons, 1);
      auto *group = segments(buttons, control.choices,
                             plugin.id + "-" + key + "-", value(key), false);
      for (auto *choice : group->buttons()) {
        choice->setAccessibleName(control.label + " " + choice->text());
        choice->setToolTip(control.hint);
      }
      values[key] = control.choices[group->checkedId()].value;
      connect(group, &QButtonGroup::idClicked, this,
              [this, key, choices = control.choices, change](int i) {
                values[key] = choices[i].value;
                change(key, choices[i].value);
              });
    } else if (control.type == "toggle") {
      auto *toggle = button(" " + control.label, "option-" + key, {}, "switch");
      toggle->setIcon(switchIcon(theme));
      toggle->setIconSize({36, 20});
      toggle->setCheckable(true);
      toggle->setToolTip(control.hint);
      toggle->setChecked(values.value(key).toBool());
      connect(toggle, &QPushButton::clicked, this,
              [change, key](bool on) { change(key, on ? "true" : "false"); });
      box->addWidget(toggle, 0, Qt::AlignLeft);
    } else if (control.type == "command") {
      box->addWidget(button(control.label, "action-" + control.value,
                            [run, name = control.value] { run(name); }),
                     0, Qt::AlignRight);
    } else if (control.type == "action") {
      box->addWidget(
          button(control.label, "action-" + key,
                 [change, key, v = control.value] { change(key, v); }),
          0, Qt::AlignRight);
    } else {
      optionRow(box, scroll, key, plugin.options.value(key), values.value(key),
                [change, key](QString v) { change(key, v); });
    }
  }
  setJoining(false);
}

void OverviewForm::setJoining(bool joining) {
  selector->setVisible(!joining && !spec.modes.isEmpty());
  const auto mode = joining ? QString("join") : value(spec.modeKey);
  auto card = joining ? spec.join : spec.feature;
  for (const auto &choice : spec.modes)
    if (!joining && choice.value == mode)
      card = choice.card;
  eyebrow->setVisible(!card.eyebrow.isEmpty());
  eyebrow->setText(card.eyebrow);
  title->setText(card.title);
  description->setText(card.description);
  illustration->setVisible(!card.artwork.isEmpty());
  if (!card.artwork.isEmpty())
    illustration->setPixmap(artwork(card.artwork));
  for (const auto &[widget, when] : rows)
    widget->setVisible(when.isEmpty() ? !joining : when.contains(mode));
  if (primary) {
    primary->setVisible(!joining);
    primary->setText(card.actionLabel.isEmpty() ? spec.createLabel
                                                : card.actionLabel);
  }
}

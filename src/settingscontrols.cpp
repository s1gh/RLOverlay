#include "settingscontrols.h"
#include <QApplication>
#include <QButtonGroup>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSlider>
#include <algorithm>

namespace SettingsControls {

QIcon switchIcon(const Theme &theme) {
  QIcon icon;
  for (bool on : {false, true}) {
    QPixmap pixmap(72, 40);
    pixmap.setDevicePixelRatio(2);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(on ? theme.accent : theme.border));
    painter.drawRoundedRect(QRectF(0, 0, 36, 20), 10, 10);
    painter.setBrush(QColor(on ? theme.base : theme.text));
    painter.drawEllipse(QRectF(on ? 19 : 3, 3, 14, 14));
    painter.end();
    icon.addPixmap(pixmap, QIcon::Normal, on ? QIcon::On : QIcon::Off);
  }
  return icon;
}

QPushButton *enableSwitch(const Theme &theme, const QString &id,
                          const QString &name, bool enabled,
                          std::function<void()> change) {
  auto *toggle = button(enabled ? " Enabled" : " Disabled", id, {}, "switch");
  toggle->setIcon(switchIcon(theme));
  toggle->setIconSize({36, 20});
  toggle->setAccessibleName("Enable " + name);
  toggle->setCheckable(true);
  toggle->setChecked(enabled);
  toggle->setFixedWidth(124);
  // Only a successful save refreshes the page with a new switch state.
  QObject::connect(toggle, &QPushButton::clicked, toggle,
                   [toggle, enabled, change = std::move(change)] {
                     toggle->setChecked(enabled);
                     change();
                   });
  return toggle;
}

QLabel *elidedLabel(const QString &text, const QString &style) {
  class ElidedLabel final : public QLabel {
    QSize sizeHint() const override {
      // The first layout runs before resizeEvent sets the elided text.
      // Use the same line height for empty and populated labels.
      // Allow for fractional advances when elidedText measures the title.
      return {fontMetrics().horizontalAdvance(accessibleName()) + 1,
              fontMetrics().height()};
    }
    QSize minimumSizeHint() const override {
      return {0, fontMetrics().height()};
    }

    void resizeEvent(QResizeEvent *event) override {
      QLabel::resizeEvent(event);
      setText(fontMetrics().elidedText(accessibleName(), Qt::ElideRight,
                                       contentsRect().width()));
      setToolTip(text() == accessibleName() ? QString() : accessibleName());
    }
  };
  auto *out = new ElidedLabel;
  out->setTextFormat(Qt::PlainText);
  out->setAccessibleName(text);
  out->setObjectName(style);
  out->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  return out;
}

QLabel *label(const QString &text, const QString &style) {
  auto *out = new QLabel(text);
  out->setTextFormat(Qt::PlainText);
  out->setObjectName(style);
  out->setWordWrap(true);
  return out;
}

QPushButton *button(const QString &text, const QString &id,
                    std::function<void()> action, const QString &style) {
  auto *b = new QPushButton(text);
  b->setObjectName(id);
  b->setProperty("kind", style);
  b->setCursor(Qt::PointingHandCursor);
  if (action)
    QObject::connect(b, &QPushButton::clicked, b, std::move(action));
  return b;
}

QHBoxLayout *row(QBoxLayout *parent, const QString &title) {
  auto *line = new QHBoxLayout;
  line->setSpacing(10);
  if (!title.isEmpty())
    line->addWidget(label(title, "rowTitle"), 1);
  parent->addLayout(line);
  return line;
}

void separator(QBoxLayout *box) {
  auto *line = new QWidget;
  line->setFixedHeight(1);
  line->setObjectName("separator");
  box->addWidget(line);
}

void restoreDefaults(QVBoxLayout *body, const QString &id,
                     std::function<void()> reset) {
  separator(body);
  body->addWidget(button("Restore defaults", id, std::move(reset), "quiet"),
                  0, Qt::AlignLeft);
}

// On wide screens leave the controls at a comfortable working width. The
// preview can disappear while resizing without discarding an edited shortcut.
QVBoxLayout *editorWithPreview(QVBoxLayout *body, QWidget *preview) {
  class Split final : public QWidget {
    QWidget *visual;

  public:
    explicit Split(QWidget *preview) : visual(preview) {}
    void resizeEvent(QResizeEvent *) override {
      visual->setVisible(width() >= 1100);
      visual->setFixedHeight(qBound(330, width() / 4, 580));
    }
  };
  auto *split = new Split(preview);
  split->setObjectName("formSplit");
  body->addWidget(split);
  auto *columns = new QHBoxLayout(split);
  columns->setContentsMargins(0, 0, 0, 0);
  columns->setSpacing(40);
  auto *fields = new QVBoxLayout;
  fields->setObjectName("editorFields");
  fields->setSpacing(body->spacing());
  columns->addLayout(fields, 1);
  columns->setAlignment(fields, Qt::AlignTop);
  columns->addWidget(preview, 1, Qt::AlignTop);
  preview->hide();
  return fields;
}

// Center the instructions and pitch as a single group. Measure the viewport
// here so the same layout works in the launcher and the in-game panel.
QVBoxLayout *playerIntro(QVBoxLayout *body) {
  class Intro final : public QWidget {
  public:
    QWidget *copy = new QWidget;
    QLabel *pitch = label({}, "playerField");

    Intro() {
      setObjectName("playerIntro");
      // Let the viewport shrink past the previous illustration width.
      setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
      auto *line = new QHBoxLayout(this);
      line->setContentsMargins(0, 0, 0, 0);
      line->addStretch();
      line->addWidget(copy);
      line->addWidget(pitch, 0, Qt::AlignVCenter);
      line->addStretch();
      pitch->setAlignment(Qt::AlignCenter);
    }

    void resizeEvent(QResizeEvent *) override {
      const bool showPitch = width() >= 720;
      const int gap = qBound(24, width() / 18, 100);
      layout()->setSpacing(showPitch ? gap : 0);
      const int column = showPitch ? qBound(320, width() / 3, 510)
                                   : qMin(width(), 440);
      copy->setFixedWidth(column);
      pitch->setVisible(showPitch);
      if (!showPitch)
        return;
      const int w = qMin(780, width() * 44 / 100);
      if (pitch->width() != w || pitch->pixmap().isNull()) {
        pitch->setFixedWidth(w);
        pitch->setPixmap(QIcon(":/assets/player-field.svg")
                             .pixmap(w, qRound(w * 230. / 360)));
      }
    }
  };
  auto *intro = new Intro;
  body->addWidget(intro, 1);
  auto *copy = new QVBoxLayout(intro->copy);
  copy->setContentsMargins(0, 0, 0, 0);
  copy->setSpacing(12);
  copy->addStretch();
  return copy;
}

QLineEdit *field(QHBoxLayout *line, const QString &value, const QString &id,
                 const QString &action, std::function<void(QString)> apply) {
  auto *input = new QLineEdit(value);
  input->setObjectName(id);
  if (line->count()) {
    if (auto *title = qobject_cast<QLabel *>(line->itemAt(0)->widget()))
      title->setBuddy(input);
  }
  input->setMaximumWidth(230);
  line->addWidget(input);
  auto save = [input, apply] { apply(input->text()); };
  QObject::connect(input, &QLineEdit::returnPressed, input, save);
  line->addWidget(button(action, "apply-" + id, save));
  return input;
}

// Keep choice lists and color palettes on the layer surface. Native popup
// windows can take the keyboard away from the game on Wayland.
void optionRow(QVBoxLayout *box, QScrollArea *scroll, const QString &key,
               const PluginOption &option, const QJsonValue &value,
               std::function<void(QString)> change) {
  QString name = option.label;
  if (name.isEmpty()) {
    name = key;
    name.replace(QRegularExpression("([a-z])([A-Z])"), "\\1 \\2");
    name = name.replace('_', ' ').toLower();
    name[0] = name[0].toUpper();
  }
  const auto id = "option-" + key;
  auto *line = row(box);
  auto *copy = new QVBoxLayout;
  copy->setSpacing(3);
  copy->addWidget(label(name, "rowTitle"));
  if (!option.description.isEmpty())
    copy->addWidget(label(option.description, "hint"));
  line->addLayout(copy, 1);
  if (value.isBool()) {
    bool on = value.toBool();
    auto *toggle = button(on ? "On" : "Off", id,
                          [change, on] { change(on ? "false" : "true"); });
    toggle->setCheckable(true);
    toggle->setChecked(on);
    toggle->setAccessibleName(name);
    toggle->setMinimumWidth(72);
    line->addWidget(toggle);
  } else if (option.slider()) {
    auto *slider = new QSlider(Qt::Horizontal);
    slider->setObjectName(id);
    slider->setAccessibleName(name);
    slider->setRange(option.minimum, option.maximum);
    slider->setValue(value.toInt());
    slider->setFixedWidth(126);
    slider->setTracking(false);
    auto *number = label(QString::number(slider->value()), "rowTitle");
    number->setMinimumWidth(24);
    line->addWidget(slider);
    line->addWidget(number);
    QObject::connect(slider, &QSlider::sliderMoved, number,
                     qOverload<int>(&QLabel::setNum));
    QObject::connect(slider, &QSlider::valueChanged, slider,
                     [change](int n) { change(QString::number(n)); });
  } else if (option.choices.size() == 2 &&
             std::all_of(
                 option.choices.begin(), option.choices.end(),
                 [](const QString &text) { return text.size() <= 5; })) {
    // Short pairs fit in the same space as a closed picker.
    auto *group = new QButtonGroup(line);
    auto *pair = new QHBoxLayout;
    pair->setSpacing(6);
    line->addLayout(pair);
    for (const auto &choice : option.choices) {
      auto *pick = button(choice, id + "-" + choice, [change, choice, value] {
        if (choice != value.toString())
          change(choice);
      });
      pick->setAccessibleName(name + ", " + choice);
      pick->setCheckable(true);
      pick->setChecked(choice == value.toString());
      pick->setMinimumWidth(76);
      group->addButton(pick);
      pair->addWidget(pick);
    }
  } else if (!option.choices.isEmpty() || option.color) {
    auto *opener = button(value.toString() + "    ▾", id, {});
    opener->setMinimumWidth(158);
    opener->setAccessibleName(name + ", " + value.toString());
    opener->setCheckable(true);
    line->addWidget(opener);
    // Keep the picker out of the page layout so opening it cannot move rows.
    auto *picker = new QScrollArea(box->parentWidget());
    picker->setObjectName("picker-" + key);
    picker->setProperty("kind", "options");
    picker->setWidgetResizable(true);
    picker->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    picker->setFocusPolicy(Qt::NoFocus);
    picker->hide();
    auto *controls = new QWidget;
    opener->setProperty("kind", "picker");
    QObject::connect(
        opener, &QPushButton::toggled, picker,
        [scroll, picker, opener, controls](bool open) {
          if (!open)
            return picker->hide();
          for (auto *other : scroll->findChildren<QPushButton *>())
            if (other != opener && other->property("kind") == "picker")
              other->setChecked(false);

          // Nested overview rows are too small to contain a popup.
          if (picker->parentWidget() != scroll->widget())
            picker->setParent(scroll->widget());
          const auto *viewport = scroll->viewport();
          const QPoint pos = opener->mapTo(viewport, QPoint());
          const int above = pos.y() - 6;
          const int below = viewport->height() - pos.y() - opener->height() - 6;
          const auto size = controls->sizeHint() + QSize(2, 2);
          const bool up = below < size.height() && above > below;
          const int height = qMin(size.height(), up ? above : below);
          const int width = size.width() + (height < size.height() ? 12 : 0);
          const int x = qMax(0, pos.x() + opener->width() - width);
          const int y = up ? above - height : pos.y() + opener->height() + 6;
          picker->resize(qMin(width, viewport->width()), height);
          picker->move(picker->parentWidget()->mapFrom(viewport, QPoint(x, y)));
          picker->raise();
          picker->show();
        });
    QObject::connect(scroll->verticalScrollBar(), &QScrollBar::valueChanged,
                     opener, [opener] { opener->setChecked(false); });
    QObject::connect(qApp, &QApplication::focusChanged, picker,
                     [picker, opener](QWidget *, QWidget *next) {
                       if (picker->isVisible() && next != opener &&
                           !picker->isAncestorOf(next))
                         opener->setChecked(false);
                     });
    if (option.color) {
      QPixmap chip(16, 16);
      chip.fill(QColor(value.toString()));
      opener->setIcon(chip);
      auto *palette = new QHBoxLayout(controls);
      palette->setContentsMargins(12, 10, 12, 10);
      palette->setSpacing(6);
      for (QString hex : {"#85efd5", "#b4f28a", "#ffdc86", "#ff998c", "#ff79ac",
                          "#bcabff", "#79ceff", "#f3f8ff"}) {
        auto *swatch = button("", id + hex, [change, hex] { change(hex); });
        swatch->setAccessibleName(hex);
        swatch->setFixedSize(22, 22);
        swatch->setStyleSheet(
            "QPushButton {background:" + hex +
            ";padding:0;border:2px solid #101a2a;border-radius:11px;} "
            "QPushButton:focus,QPushButton:hover {border-color:#ecf6ff;}");
        palette->addWidget(swatch);
      }
      auto *input =
          field(palette, value.toString(), id + "-hex", "Save", change);
      input->setAccessibleName(name + " hex code");
      input->setMaxLength(7);
    } else {
      auto *choices = new QVBoxLayout(controls);
      choices->setContentsMargins(5, 5, 5, 5);
      choices->setSpacing(3);
      for (const auto &choice : option.choices) {
        auto *pick = button(choice, id + "-" + choice,
                            [change, choice] { change(choice); });
        pick->setCheckable(true);
        pick->setChecked(choice == value.toString());
        pick->setMinimumWidth(158);
        choices->addWidget(pick);
      }
    }
    picker->setWidget(controls);
  } else {
    field(line, value.toVariant().toString(), id, "Save", change)
        ->setAccessibleName(name);
  }
}

std::unique_ptr<QWidget> makePlayerNotice(const QString &shortcut,
                                          const Theme &theme) {
  auto notice = std::make_unique<QWidget>();
  notice->setObjectName("playerNotice");
  auto *outer = new QVBoxLayout(notice.get());
  outer->setContentsMargins(0, 0, 0, 0);
  auto *card = new QFrame;
  card->setObjectName("card");
  outer->addWidget(card);
  card->setStyleSheet(theme.style(R"(
      #card {background:@base;border:1px solid @border;border-radius:12px;}
      QLabel {color:@muted;font-size:14px;}
      #detected {color:@accent;font-size:13px;font-weight:700;}
      #accountName {color:@text;font-size:17px;font-weight:700;}
      #noticeKey {background:@surface;border:1px solid @border;border-radius:5px;padding:4px 8px;color:@text;font-weight:600;}
    )"));
  auto *box = new QVBoxLayout(card);
  box->setContentsMargins(17, 13, 17, 14);
  box->setSpacing(4);
  auto *heading = row(box);
  heading->addWidget(label("Player detected", "detected"), 1);
  heading->addWidget(label({}, "platform"));
  box->addWidget(label(" ", "accountName"));
  box->addSpacing(5);
  auto *hint = row(box);
  hint->addWidget(label(shortcut, "noticeKey"));
  hint->addWidget(label("Choose your account", "review"), 1);
  for (auto *text : card->findChildren<QLabel *>())
    text->setWordWrap(false);
  notice->ensurePolished();
  notice->setFixedSize(notice->sizeHint().expandedTo({304, 0}));
  return notice;
}
} // namespace SettingsControls

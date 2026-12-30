#include "settings.h"
#include "animationprofiles.h"
#include "overlay.h"
#include "shortcutrecorder.h"
#include "widgetpreview.h"
#include <QApplication>
#include <QButtonGroup>
#include <QFontDatabase>
#include <QGridLayout>
#include <QIcon>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QSlider>
#include <QVBoxLayout>
#include <algorithm>

namespace {
QLabel *label(const QString &text, const QString &style = {}) {
  auto *out = new QLabel(text);
  out->setTextFormat(Qt::PlainText);
  out->setObjectName(style);
  out->setWordWrap(true);
  return out;
}

QPushButton *button(const QString &text, const QString &id,
                    std::function<void()> action, const QString &style = {}) {
  auto *b = new QPushButton(text);
  b->setObjectName(id);
  b->setProperty("kind", style);
  b->setCursor(Qt::PointingHandCursor);
  if (action)
    QObject::connect(b, &QPushButton::clicked, b, std::move(action));
  return b;
}

QHBoxLayout *row(QBoxLayout *parent, const QString &title = {}) {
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

// Keep the illustration in place as the first account arrives.
QVBoxLayout *playerIntro(QVBoxLayout *body, int width) {
  body->addStretch();
  auto *center = row(body);
  center->setSpacing(0);
  center->addStretch();
  auto *copy = new QVBoxLayout;
  copy->addStrut(304);
  center->addLayout(copy);
  if (width >= 760) {
    const int w = qMin(404, width * 44 / 100);
    auto *pitch = label({}, "playerField");
    pitch->setPixmap(
        QIcon(":/assets/player-field.svg").pixmap(w, qRound(w * 230. / 360)));
    center->addSpacing(width >= 900 ? 56 : 28);
    center->addWidget(pitch, 0, Qt::AlignVCenter);
  }
  center->addStretch();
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
             std::all_of(option.choices.begin(), option.choices.end(),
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

std::unique_ptr<QWidget> makePlayerNotice(const QString &shortcut) {
  auto notice = std::make_unique<QWidget>();
  notice->setObjectName("playerNotice");
  auto *outer = new QVBoxLayout(notice.get());
  outer->setContentsMargins(0, 0, 0, 0);
  auto *card = new QFrame;
  card->setObjectName("card");
  outer->addWidget(card);
  card->setStyleSheet(R"(
      #card {background:#101a2a;border:1px solid #425571;border-radius:12px;}
      QLabel {color:#b7c8df;font-size:14px;}
      #detected {color:#7ceacf;font-size:13px;font-weight:700;}
      #accountName {color:#f3f7ff;font-size:19px;font-weight:700;}
      #noticeKey {background:#1d3045;border:1px solid #3c566e;border-radius:5px;padding:4px 8px;color:#d4edf7;font-weight:600;}
    )");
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
  hint->addWidget(label("Choose your player", "review"), 1);
  for (auto *text : card->findChildren<QLabel *>())
    text->setWordWrap(false);
  notice->ensurePolished();
  notice->setFixedSize(notice->sizeHint().expandedTo({304, 0}));
  return notice;
}
} // namespace

Settings::Settings(Overlay &session)
    : QWidget(session.panelSurface.get()), app(session) {
  if (app.live && app.profile.api.player.isEmpty())
    page = PlayerPage;
  setWindowTitle("RLOverlay Settings");
  auto *outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  auto *surface = new QFrame;
  surface->setObjectName("settings");
  outer->addWidget(surface);
  surface->setStyleSheet(R"(
    #settings {background:#101a2a;border:1px solid #425571;border-radius:15px;}
    QWidget {background:transparent;color:#eaf1fc;font-size:14px;}
    QLabel {color:#a3b5ce;}
    #brand, #title {font-size:21px;font-weight:700;color:#f3f7ff;}
    #mark {color:#79ebce;font-size:23px;font-weight:800;}
    #section {font-weight:600;font-size:12px;letter-spacing:1px;color:#91a6c3;}
    #rowTitle {font-weight:600;color:#e3edfc;}
    #separator {background:#2c3b52;}
    #connected {color:#7ceacf;font-weight:600;}
    #waiting {color:#ffcf89;font-weight:600;}
    #setupTitle {font-size:29px;font-weight:700;color:#f4f8ff;}
    #stepTitle {font-size:16px;font-weight:600;color:#f0f6ff;}
    #stepDetail {color:#acbfd8;}
    #stepNumber, #firstStep {background:#1c3048;color:#bed1e7;border-radius:14px;font-weight:700;}
    #firstStep {background:#7ceacf;color:#102730;}
    #setupStatus {font-size:13px;color:#79e5ca;font-weight:600;}
    #backToGame {font-size:15px;padding:11px 23px;border-radius:8px;}
    #waitingTitle {font-size:25px;font-weight:700;color:#f3f7ff;}
    #waitingText {font-size:15px;color:#bac9de;}
    #consoleKey {background:#1d3045;border:1px solid #3c566e;border-radius:5px;padding:4px 8px;color:#d4edf7;font-weight:600;}
    QScrollArea[kind="options"] {background:#152235;border:1px solid #435873;border-radius:9px;}
    #config {background:#0a1321;border-radius:8px;padding:12px 16px;color:#e3edfc;}
    #subtitle {font-size:17px;color:#b6c6db;}
    #hint {font-size:13px;color:#a0b4d0;}
    QSlider::groove:horizontal {height:5px;background:#34465e;border-radius:2px;}
    QSlider::sub-page:horizontal {background:#77dec7;border-radius:2px;}
    QSlider::handle:horizontal {background:#91f4dc;width:14px;margin:-5px 0;border-radius:7px;}
    QSlider::handle:horizontal:focus {background:#edfff9;}
    QLineEdit, QPushButton {border:1px solid #354760;border-radius:7px;padding:8px 14px;}
    QLineEdit {background:#0a1321;selection-background-color:#325b6c;}
    QPushButton {font-weight:600;background:#1b293f;}
    QPushButton[kind="nav"], QPushButton[kind="item"], #closeSettings {background:transparent;border-color:transparent;color:#b3c3da;}
    QPushButton[kind="item"] {text-align:left;padding:14px 12px;}
    QPushButton[kind="nav"] {border-radius:0;padding:12px 14px;border-bottom:2px solid transparent;}
    QPushButton[kind="quiet"] {padding:4px 8px;color:#89efda;background:transparent;border-color:transparent;}
    QPushButton:hover, QPushButton[kind="quiet"]:hover, QPushButton[kind="item"]:hover, QPushButton[kind="nav"]:hover {background:#24364c;color:#f6fbff;}
    QPushButton:pressed {background:#324960;}
    QPushButton:checked {background:#193a40;border-color:#36736e;color:#89f5d9;}
    QPushButton[kind="nav"]:checked {border-color:transparent;border-bottom:2px solid #7ceacf;color:#7ceacf;background:transparent;}
    QPushButton[kind="primary"] {background:#7ceacf;color:#10252e;border-color:#7ceacf;}
    QPushButton[kind="primary"]:hover {background:#a0f8e1;}
    QPushButton[kind="danger"] {color:#ffa9ad;}
    QPushButton:focus, QLineEdit:focus {border-color:#7ceacf;}
    QPushButton:disabled {color:#7c8fa9;background:#172437;}
    QScrollBar:vertical {background:transparent;width:7px;margin:6px 0;}
    QScrollBar::handle:vertical {background:#405674;border-radius:3px;min-height:22px;}
    QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {height:0;}
    QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {background:transparent;}
  )");
  auto *box = new QVBoxLayout(surface);
  box->setContentsMargins(24, 16, 24, 16);
  box->setSpacing(0);
  auto *head = row(box);
  head->addWidget(label("❯❯", "mark"));
  head->addWidget(label("RLOverlay", "brand"));
  head->addWidget(label("  /  Settings", "subtitle"));
  head->addStretch();
  head->addWidget(label(app.live ? "LIVE" : "TEST MODE", "section"));
  auto *closeButton = button("×", "closeSettings", [this] { hide(); });
  closeButton->setAccessibleName("Close settings");
  closeButton->setStyleSheet("font-size:22px;padding:3px 9px;");
  head->addWidget(closeButton);
  tabs = new QWidget;
  auto *nav = new QHBoxLayout(tabs);
  nav->setContentsMargins(0, 4, 0, 0);
  nav->setSpacing(6);
  auto *group = new QButtonGroup(tabs);
  const QStringList names{"Plugins", "HUD layout", "Shortcuts", "Player",
                          "Saved data"};
  for (int i = 0; i < names.size(); ++i) {
    auto *tab = button(
        names[i], "page-" + QString::number(i),
        [this, i] {
          page = Page(i);
          refresh();
        },
        "nav");
    tab->setCheckable(true);
    group->addButton(tab, i);
    tab->setChecked(i == page);
    nav->addWidget(tab);
  }
  auto cycle = [group](int step) {
    const int count = group->buttons().size();
    auto *next = group->button((group->checkedId() + step + count) % count);
    next->setFocus();
    next->click();
  };
  new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Tab), tabs,
                [cycle] { cycle(1); });
  new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab), tabs,
                [cycle] { cycle(-1); });
  nav->addStretch();
  box->addWidget(tabs);
  separator(box);
  scroll = new QScrollArea;
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setWidgetResizable(true);
  box->addWidget(scroll, 1);
  separator(box);
  auto *foot = row(box);
  foot->setContentsMargins(0, 14, 0, 0);
  setupStatus = label("●  Connected", "setupStatus");
  setupStatus->setWordWrap(false);
  foot->addWidget(setupStatus);
  message = label({});
  message->setObjectName("notice");
  foot->addWidget(message, 1);
  cancel = button("Cancel", "cancel", [this] {
    ask({}, {});
    updatePlayers();
  });
  confirm = button(
      "Confirm", "confirm",
      [this] {
        auto action = std::move(pending);
        ask({}, {});
        if (action)
          action();
      },
      "danger");
  done = button("Done", "done", [this] { hide(); }, "primary");
  done->setMinimumWidth(94);
  backToGame = button(
      "Back to game", "backToGame",
      [this] {
        waitingForPlayer = true;
        hide();
      },
      "primary");
  for (auto *b : {cancel, confirm, done, backToGame})
    foot->addWidget(b);
}

void Settings::open() {
  waitingForPlayer = false;
  playerNotice.reset();
  auto size = app.target->size();
  setFixedSize(QSize(936, 660).boundedTo(size));
  panelInput.place(
      size, {(size.width() - width()) / 2, (size.height() - height()) / 2});
  refresh();
  panelInput.open(
      tabs->findChild<QPushButton *>("page-" + QString::number(page)));
}

void Settings::releaseInput() {
  panelInput.release();
  if (pending)
    cancel->click();
  if (auto *recorder = dynamic_cast<ShortcutRecorder *>(focusWidget());
      recorder && recorder->isChecked())
    recorder->finish();
}

void Settings::hideEvent(QHideEvent *) {
  pending = {};
  clearPage();
}

void Settings::clearPage() {
  // A button on this page may still be handling its click.
  if (auto *old = scroll->takeWidget()) {
    old->hide();
    old->deleteLater();
  }
}

void Settings::keyPressEvent(QKeyEvent *event) {
  if (event->key() != Qt::Key_Escape)
    return QWidget::keyPressEvent(event);
  if (pending)
    return cancel->click();
  for (auto *opener : scroll->findChildren<QPushButton *>()) {
    if (opener->property("kind") == "picker" && opener->isChecked()) {
      opener->setChecked(false);
      opener->setFocus();
      return;
    }
  }
  hide();
}

void Settings::ask(const QString &question, std::function<void()> action) {
  if (action && question.isEmpty()) {
    message->setText("This action is unavailable.");
    return;
  }
  pending = std::move(action);
  const bool asking = bool(pending);
  tabs->setEnabled(!asking);
  scroll->setEnabled(!asking);
  confirm->setVisible(asking);
  cancel->setVisible(asking);
  done->setVisible(!asking);
  const bool shared = !app.live && (page == KeysPage || page == LayoutPage);
  const auto hint = shared ? "Changes here also apply during live play."
                           : "Ctrl+Tab   Switch page       Esc   Close";
  message->setText(question.isEmpty() ? hint : question);
  if (asking)
    cancel->setFocus();
}

void Settings::refresh(const QString &notice) {
  ask(notice, {});
  setupStatus->hide();
  backToGame->hide();
  QString focusName;
  if (focusWidget() && scroll->isAncestorOf(focusWidget()))
    focusName = focusWidget()->objectName();
  clearPage();
  auto *content = new QWidget;
  auto *body = new QVBoxLayout(content);
  const int inset = height() < 630 ? 12 : 20;
  // Leave a gutter even on desktops that overlay the 7 px scrollbar.
  body->setContentsMargins(2, inset, 20, inset);
  body->setSpacing(13);
  switch (page) {
  case PluginsPage:
    pluginPage(body);
    break;
  case LayoutPage:
    layoutPage(body);
    break;
  case KeysPage:
    shortcutPage(body);
    break;
  case PlayerPage:
    playerPage(body);
    break;
  case DataPage:
    dataPage(body);
    break;
  }
  body->addStretch();
  scroll->setWidget(content);
  if (!focusName.isEmpty()) {
    if (auto *next = content->findChild<QWidget *>(focusName))
      next->setFocus();
  }
}

void Settings::refreshPluginOptions(const QString &notice) {
  app.updatePluginCommands();
  // Rebuilding the preview replaces the scroll area's content.
  auto *bar = scroll->verticalScrollBar();
  const int position = bar->value();
  refresh(notice);
  bar->setValue(position);
}

void Settings::pluginPage(QVBoxLayout *body) {
  const auto plugins = app.manager.catalog();
  if (plugins.isEmpty()) {
    body->addWidget(label("No plugins found in " + app.cli.value("plugins")));
    return;
  }
  if (!plugins.contains(selected))
    selected = plugins.firstKey();
  auto *columns = row(body);
  columns->setSpacing(24);
  auto *list = new QVBoxLayout;
  list->setSpacing(6);
  columns->addLayout(list, 1);
  auto *count = row(list);
  count->addWidget(label("INSTALLED", "section"));
  count->addStretch();
  count->addWidget(label(QString("%1 of %2 enabled")
                             .arg(app.manager.active.size())
                             .arg(plugins.size()),
                         "hint"));
  list->addSpacing(4);
  for (auto [id, info] : plugins.asKeyValueRange()) {
    auto name = info.title.isEmpty() ? id : info.title;
    auto *item = button(
        "", "plugin-" + id,
        [this, id] {
          selected = id;
          refresh();
        },
        "item");
    item->setCheckable(true);
    item->setChecked(selected == id);
    item->setFixedHeight(48);
    item->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto *line = new QHBoxLayout(item);
    line->setContentsMargins(14, 0, 16, 0);
    auto *text = label(name, "rowTitle");
    text->setWordWrap(false);
    text->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    line->addWidget(text, 1);
    const bool on = app.manager.find(id);
    auto *status = label(on ? "On" : "Off", "hint");
    item->setToolTip(name + (on ? " is enabled" : " is disabled"));
    status->setStyleSheet(on ? "color:#7ceacf;" : "color:#899db8;");
    line->addWidget(status);
    item->setAccessibleName(name + (on ? ", enabled" : ", disabled"));
    list->addWidget(item);
  }
  list->addStretch();

  auto *details = new QVBoxLayout;
  details->setSpacing(height() < 630 ? 7 : 9);
  columns->addLayout(details, 2);
  const auto id = selected;
  const auto info = plugins.value(id);
  auto *plugin = app.manager.find(id);
  const bool enabled = plugin;
  auto *heading = row(details);
  heading->addWidget(label(info.title.isEmpty() ? id : info.title, "title"), 1);
  heading->addWidget(button(
      enabled ? "Disable" : "Enable", "togglePlugin",
      [this, id, enabled] {
        auto error = app.manager.load(id, !enabled);
        refresh(error);
        raise();
      },
      enabled ? "" : "primary"));
  if (info.requiresPlayer && app.profile.api.player.isEmpty()) {
    auto *notice = row(details);
    notice->addWidget(
        label("Select your player to track personal stats.", "waiting"), 1);
    notice->addWidget(button(
        "Choose player", "choosePlayer",
        [this] { tabs->findChild<QPushButton *>("page-3")->click(); },
        "quiet"));
  } else {
    auto *description = label(info.description);
    // Match the vertical padding and border of the Choose player button.
    description->setContentsMargins(0, 5, 0, 5);
    details->addWidget(description);
  }
  auto *preview = new WidgetPreview(app.manager, id, app.profile.api.display,
                                    app.rendering);
  const auto &sample = preview->sample();
  // Keep the preview frame stable when switching plugins or toggling options.
  preview->setFixedHeight(height() < 630 ? 248 : 272);
  details->addWidget(preview);
  auto *caption = row(details);
  caption->addWidget(label("PREVIEW", "section"));
  if (sample.error.isEmpty()) {
    caption->addWidget(label(QString("%1 × %2 px")
                                 .arg(sample.original.width())
                                 .arg(sample.original.height()),
                             "hint"));
    caption->addStretch();
    if (app.motion)
      caption->addWidget(button(
          "▶   Replay animation", "replayPreview",
          [preview] { preview->replay(); }, "quiet"));
    else
      caption->addWidget(label("Animations off", "hint"));
  }
  if (!plugin) {
    if (!sample.settings.isEmpty())
      details->addWidget(
          label("Enable this plugin to customize its settings."));
  } else if (!plugin->error.isEmpty()) {
    details->addWidget(label(plugin->error));
  } else if (!plugin->settings.isEmpty()) {
    separator(details);
    for (auto [key, option] :
         std::as_const(plugin->options).asKeyValueRange()) {
      const auto value = plugin->settings.value(key);
      auto change = [this, id, key, option](const QString &text) {
        if (option.color) {
          const auto error = option.validate(text);
          if (!error.isEmpty()) {
            message->setText(error);
            return;
          }
        }
        refreshPluginOptions(app.manager.setOption(id, key, text));
      };
      optionRow(details, scroll, key, option, value, change);
    }
    heading->insertWidget(
        1, button("Restore defaults", "resetOptions", [this, id] {
          ask(app.confirmation("plugin.reset " + id), [this, id] {
            refreshPluginOptions(app.manager.resetOptions(id));
          });
        }));
  }
  details->addStretch();
}

void Settings::layoutPage(QVBoxLayout *body) {
  auto *head = row(body);
  head->addWidget(label("Widget layout", "title"), 1);
  auto *edit =
      button("Customize HUD", "customize", [this] { app.edit(); }, "primary");
  edit->setEnabled(!app.manager.active.empty());
  head->addWidget(edit);
  auto screen = app.target->name();
  body->addWidget(label(QString("%1   ·   %2 × %3")
                            .arg(screen.isEmpty() ? "Primary display" : screen)
                            .arg(app.target->size().width())
                            .arg(app.target->size().height())));
  auto useLayout = [this, screen](QString name) {
    name = name.trimmed();
    if (name.isEmpty() || name.contains('/')) {
      message->setText("Enter a layout name without slashes.");
      return;
    }
    LayoutStore next(app.file, screen, name);
    if (!next.save({}, app.store.profile())) {
      message->setText("Could not save the layout.");
      return;
    }
    app.drafts.clear();
    app.store = std::move(next);
    app.layoutName = name;
    app.arrange();
    refresh("Using " + name + " for this session.");
    raise();
  };
  auto names = app.store.names(screen);
  if (!names.contains(app.layoutName))
    names << app.layoutName;
  for (const auto &name : names) {
    auto *line = row(body, name);
    if (name == app.layoutName)
      line->addWidget(label("Current"));
    else
      line->addWidget(button("Use layout", "layout-" + name,
                             [useLayout, name] { useLayout(name); }));
  }
  field(row(body, "New layout"), {}, "layoutName", "Create",
        [this, useLayout, names](QString name) {
          if (names.contains(name.trimmed()))
            message->setText("This layout already exists.");
          else
            useLayout(name);
        })
      ->setMaxLength(48);
  separator(body);
  body->addWidget(label("Widget animations", "title"));
  auto *modes = row(body);
  for (const auto &name : animationProfiles) {
    int fps = profileFps(name);
    auto *choice = button(
        profileTitle(name) + (fps ? QString("   %1 FPS").arg(fps) : "   Off"),
        "motion-" + name, [this, name] { refresh(app.applyProfile(name)); });
    choice->setCheckable(true);
    choice->setChecked(name == app.rendering);
    choice->setEnabled(!app.noMotion);
    modes->addWidget(choice, 1);
  }
  if (app.noMotion)
    body->addWidget(label("Animations were disabled at launch."));
}

bool Settings::captureShortcut(int id) {
  // A registered key may arrive from the desktop instead of a Qt key event.
  auto *recorder = dynamic_cast<ShortcutRecorder *>(focusWidget());
  const auto &bindings = app.shortcuts.bindings();
  if (!recorder || !recorder->isChecked() || id < 1 ||
      id > int(bindings.size()))
    return false;
  recorder->finish(bindings[id - 1].text());
  return true;
}

void Settings::shortcutPage(QVBoxLayout *body) {
  body->addWidget(label("Global shortcuts", "title"));
  body->addWidget(label("Click Record and press a shortcut, or type it in the "
                        "field. Apply saves one shortcut."));
  body->addSpacing(6);
  auto *status = label(qApp->property("shortcutStatus").toString());
  for (const auto &binding : app.shortcuts.bindings()) {
    auto *line = row(body, binding.description);
    auto *input =
        field(line, binding.text(), "key-" + binding.name, "Apply",
              [this, status, name = binding.name](const QString &value) {
                const auto error = app.applyShortcut(name + " " + value);
                message->setText(error.isEmpty() ? "Shortcut saved." : error);
                status->setText(qApp->property("shortcutStatus").toString());
              });
    auto *record = new ShortcutRecorder(input, message);
    record->setObjectName("record-" + binding.name);
    record->setAccessibleName("Record shortcut for " + binding.description);
    line->insertWidget(2, record);
  }
  separator(body);
  body->addWidget(button("Restore default shortcuts", "resetKeys",
                         [this] {
                           ask(app.confirmation("bind reset"),
                               [this] { refresh(app.applyShortcut("reset")); });
                         }),
                  0, Qt::AlignLeft);
  body->addWidget(status);
}

Settings::Roster Settings::roster() const {
  auto players = app.profile.accounts();
  // Keep the rows under the pointer stable if the game reorders its scoreboard.
  std::sort(players.begin(), players.end());
  return {!app.live || app.feed.connected(), app.profile.inReplay(),
          !app.profile.api.state.isEmpty(), players};
}

bool Settings::playerNoticeVisible() const {
  return playerNotice && playerNotice->isVisible();
}

void Settings::updatePlayerNotice(bool reposition) {
  if (!waitingForPlayer && !playerNotice)
    return;
  const auto &key = app.shortcuts.bindings().front();
  const auto &api = app.profile.api;
  if (!api.player.isEmpty() || key.key.isEmpty() ||
      app.cli.isSet("no-shortcuts")) {
    waitingForPlayer = false;
    playerNotice.reset();
    return;
  }

  const bool canShow = app.focus.active && app.visible && app.target &&
                       !app.editor && !app.console.isVisible();
  if (!canShow) {
    if (playerNotice)
      playerNotice->hide();
    return;
  }
  const auto next = roster();
  if (!next.connected || next.accounts.isEmpty() || api.phase == "ended" ||
      api.phase == "podium") {
    playerNotice.reset();
    return;
  }

  if (waitingForPlayer) {
    waitingForPlayer = false;
    playerNotice = makePlayerNotice(key.text());
    // Roster changes must never restart the shortcut override.
    QTimer::singleShot(10000, playerNotice.get(),
                       [this] { playerNotice.reset(); });
  }

  if (next != displayed) {
    displayed = next;
    const bool single = next.accounts.size() == 1;
    const auto &[id, name] = next.accounts.front();
    auto *title = playerNotice->findChild<QLabel *>("detected");
    auto *account = playerNotice->findChild<QLabel *>("accountName");
    auto *platform = playerNotice->findChild<QLabel *>("platform");
    title->setText(single ? "Player detected" : "Player setup");
    platform->setText(single ? platform->fontMetrics().elidedText(
                                   id.section('|', 0, 0), Qt::ElideRight, 104)
                             : QString());
    const auto text =
        single ? (name.isEmpty() ? "Unnamed player" : name.simplified())
               : QString("%1 players detected").arg(next.accounts.size());
    account->setText(account->fontMetrics().elidedText(
        text, Qt::ElideRight, playerNotice->width() - 38));
    playerNotice->findChild<QLabel *>("review")->setText(
        single ? "Review account" : "Choose your player");
  }

  if (reposition || !playerNoticeVisible()) {
    const int x = app.target->size().width() - playerNotice->width() - 24;
    positionWindow(*playerNotice, {qMax(0, x), 24}, false);
    playerNotice->show();
  }
}

void Settings::updatePlayers() {
  if (!isVisible())
    return updatePlayerNotice(false);
  if (page == PlayerPage && !pending && roster() != displayed)
    refresh();
}

void Settings::playerSetup(QVBoxLayout *body) {
  body->setContentsMargins(0, 0, 0, 0);
  auto *steps = playerIntro(body, width());
  steps->setSpacing(0);
  auto *title = label("Set up your player", "setupTitle");
  title->setWordWrap(false);
  steps->addWidget(title);
  auto step = [steps](int number, const QString &heading,
                      const QString &detail) {
    steps->addSpacing(number == 1 ? 26 : 24);
    auto *line = row(steps);
    line->setSpacing(14);
    auto *digit = label(QString::number(number),
                        number == 1 ? "firstStep" : "stepNumber");
    digit->setFixedSize(28, 28);
    digit->setAlignment(Qt::AlignCenter);
    line->addWidget(digit, 0, Qt::AlignTop);
    auto *info = new QVBoxLayout;
    info->setSpacing(5);
    info->addWidget(label(heading, "stepTitle"));
    info->addWidget(label(detail, "stepDetail"));
    line->addLayout(info);
  };

  const auto &shortcut = app.shortcuts.bindings().front();
  const bool hasKey = !shortcut.key.isEmpty() && !app.cli.isSet("no-shortcuts");
  step(1, "Enter Free Play", "A private match with bots works too.");
  step(2, "Return to player setup",
       hasKey ? "Press " + shortcut.text() + " when prompted."
              : "Open the console and choose Settings.");
  step(3, "Confirm your account", "Select “This is me” beside your name.");
  steps->addStretch();

  done->hide();
  backToGame->show();
  if (app.live) {
    setupStatus->show();
    message->setText("Port " + app.cli.value("port"));
  }
}

void Settings::playerPage(QVBoxLayout *body) {
  displayed = roster();
  const auto current = app.profile.api.player;
  const bool setup = current.isEmpty();
  if (setup && displayed.connected && !displayed.inMatch && !displayed.replay)
    return playerSetup(body);

  auto select = [this, current](const QString &id) {
    const auto error = app.profile.selectAccount(id);
    if (!error.isEmpty())
      return refresh(error);
    app.identityChanged(current);
    refresh(id.isEmpty() ? "Selection cleared. Saved records are unchanged."
            : app.live   ? "Account saved on this device."
                         : "Player selected for this test session.");
  };

  auto *head = row(body);
  head->addWidget(label(setup ? "Choose your player" : "Your player", "title"),
                  1);
  if (app.live) {
    const bool online = displayed.connected;
    const auto port = app.cli.value("port");
    head->addWidget(label(online ? "●  Connected" : "●  Connecting",
                          online ? "connected" : "waiting"));
    head->addWidget(label("Port " + port, "hint"));
    if (online && displayed.inMatch) {
      // A silent connection must also update its age. Stop with the page.
      auto *status = label({}, "hint");
      status->setWordWrap(false);
      head->addWidget(status);
      auto *timer = new QTimer(status);
      auto updateRate = [this, status] {
        const auto text = app.rate.description(app.metrics.elapsed());
        if (text != status->text())
          status->setText(text);
      };
      connect(timer, &QTimer::timeout, status, updateRate);
      timer->start(1000);
      updateRate();
    }
  }
  auto addControls = [this, &select](QBoxLayout *line) {
    line->addWidget(button("Clear selection", "clearPlayer", [this, select] {
      ask("Clear your player selection? Saved records will be kept.",
          [select] { select({}); });
    }));
    line->addWidget(button(
        "Choose plugins", "choosePlugins",
        [this] { tabs->findChild<QPushButton *>("page-0")->click(); },
        "primary"));
  };
  const bool single = displayed.connected && !displayed.replay &&
                      displayed.accounts.size() == 1 &&
                      (setup || displayed.accounts.first().first == current);
  if (setup) {
    body->addWidget(label(app.live
                              ? "Track your results, personal bests and "
                                "previous opponents on this device."
                              : "Choose a sample player to try personal stats. "
                                "Your live account stays unchanged."));
  } else if (!single) {
    auto *line = row(body);
    auto *identity = new QVBoxLayout;
    identity->setSpacing(4);
    const auto name = app.profile.api.me.value("Name").toString();
    identity->addWidget(
        label(name.isEmpty() ? "Selected account" : name, "rowTitle"));
    identity->addWidget(label(current, "hint"));
    line->addLayout(identity, 1);
    addControls(line);
  }
  separator(body);
  if (!displayed.connected) {
    body->addWidget(label("Check your Stats API settings", "rowTitle"));
    body->addWidget(
        label("Close Rocket League. In the installation folder, open "
              "TAGame/Config/TAStatsAPI.ini. "
              "If it’s missing, open DefaultStatsAPI.ini in the same folder."));
    body->addWidget(
        label("Try 60 Hz for live widgets and match WebPort to the overlay. "
              "Keep Port and WebPort different."));
    auto *config =
        label("[TAGame.MatchStatsExporter_TA]\nPacketSendRate=60\nWebPort=" +
                  app.cli.value("port"),
              "config");
    config->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    config->setTextInteractionFlags(Qt::TextSelectableByMouse);
    body->addWidget(config);
    body->addWidget(label("Restart Rocket League after editing. RLOverlay "
                          "retries every two seconds."));
    return;
  }
  auto choose = [select, setup, current, single](const QString &id,
                                                 const QString &name) {
    const bool isCurrent = id == current;
    auto *pick = button(
        isCurrent ? "Selected"
        : setup   ? "This is me"
                  : "Switch",
        "player-" + id, [select, id] { select(id); },
        single && setup ? "primary" : "");
    pick->setAccessibleName(pick->text() + " " + name + " " + id);
    pick->setMinimumWidth(118);
    pick->setEnabled(!isCurrent);
    return pick;
  };
  if (single || displayed.replay || displayed.accounts.isEmpty()) {
    auto *copy = playerIntro(body, width());
    if (displayed.replay) {
      copy->addWidget(label("Replay in progress", "waitingTitle"));
      copy->addWidget(label("You can choose a player when live play resumes.",
                            "waitingText"));
    } else if (single) {
      const auto &[id, name] = displayed.accounts.first();
      copy->addWidget(
          label(setup ? "IS THIS YOU?" : "YOUR ACCOUNT", "section"));
      copy->addWidget(
          label(name.isEmpty() ? "Unnamed player" : name, "waitingTitle"));
      copy->addWidget(label(id, "waitingText"));
      auto *actions = row(copy);
      if (setup) {
        actions->addWidget(choose(id, name));
      } else {
        addControls(actions);
      }
      actions->addStretch();
    } else if (displayed.inMatch) {
      copy->addWidget(label("Waiting for player IDs", "waitingTitle"));
      copy->addWidget(label(
          "Players will appear when Rocket League sends a unique account ID.",
          "waitingText"));
    } else {
      copy->addWidget(label("Account saved", "waitingTitle"));
      copy->addWidget(
          label("Enter Free Play or join a match to see available players "
                "or switch accounts.",
                "waitingText"));
      const auto &shortcut = app.shortcuts.bindings().front();
      if (!shortcut.key.isEmpty() && !app.cli.isSet("no-shortcuts")) {
        copy->addSpacing(8);
        auto *keys = row(copy);
        keys->addWidget(label("Reopen", "hint"));
        keys->addWidget(label(shortcut.text(), "consoleKey"));
        keys->addWidget(label("→   Settings   →   Player", "rowTitle"));
        keys->addStretch();
      }
    }
    copy->addStretch();
    return;
  }
  auto *table = new QGridLayout;
  table->setHorizontalSpacing(16);
  table->setVerticalSpacing(6);
  table->setColumnStretch(0, 1);
  table->setColumnStretch(1, 2);
  body->addLayout(table);
  table->addWidget(label("PLAYER", "section"), 0, 0);
  table->addWidget(label("ACCOUNT ID", "section"), 0, 1);
  int index = 1;
  for (const auto &[id, name] : displayed.accounts) {
    table->addWidget(label(name.isEmpty() ? "Unnamed player" : name,
                           id == current ? "connected" : "rowTitle"),
                     index, 0);
    table->addWidget(label(id, "hint"), index, 1);
    table->addWidget(choose(id, name), index++, 2);
  }
}

void Settings::dataPage(QVBoxLayout *body) {
  body->addWidget(label("Player records", "title"));
  auto *history = row(body, "Encounter history");
  auto account = app.profile.api.player;
  history->addWidget(
      label(account.isEmpty() ? "No account selected" : account));
  auto *clearHistory = button(
      "Clear history", "clearHistory",
      [this, account] {
        ask(app.confirmation("player.history.reset"), [this, account] {
          refresh(account == app.profile.api.player && app.clearHistory()
                      ? "History cleared. Notes were kept."
                      : "Could not clear history.");
        });
      },
      "danger");
  clearHistory->setEnabled(!account.isEmpty());
  history->addWidget(clearHistory);
  if (!account.isEmpty()) {
    // Plugin reset commands already describe their choices for the console.
    const auto commands = app.manager.commands();
    for (auto [command, description] : commands.asKeyValueRange()) {
      if (!command.endsWith(".reset"))
        continue;
      auto choices = app.manager.arguments({command});
      if (choices.isEmpty())
        choices.insert({}, description);
      for (auto [arg, title] : choices.asKeyValueRange()) {
        const auto cmd = (command + " " + arg).trimmed();
        row(body, title)
            ->addWidget(button(
                "Reset", "reset-" + cmd,
                [this, cmd, account] {
                  ask(app.confirmation(cmd), [this, cmd, account] {
                    if (app.profile.api.player == account) {
                      auto reply = app.manager.execute(cmd);
                      app.updatePluginCommands();
                      refresh(reply);
                    }
                  });
                },
                "danger"));
      }
    }
  }
  separator(body);
  body->addWidget(label("Plugin storage", "title"));
  body->addWidget(label(app.live ? "Clearing a plugin removes its data for all "
                                   "accounts. Settings and positions are kept."
                                 : "Clearing a plugin removes test data for "
                                   "all accounts. Live records are kept."));
  auto plugins = app.manager.catalog();
  for (auto [id, info] : plugins.asKeyValueRange()) {
    const auto storage = app.manager.storageFor(id);
    auto *line = row(body, info.title.isEmpty() ? id : info.title);
    line->addWidget(label(storage.isEmpty()
                              ? "Empty"
                              : QString("%1 %2   ·   %3 bytes")
                                    .arg(storage.size())
                                    .arg(storage.size() == 1 ? "key" : "keys")
                                    .arg(QJsonDocument(storage)
                                             .toJson(QJsonDocument::Compact)
                                             .size())));
    auto *clear = button(
        "Clear data", "clear-" + id,
        [this, id] {
          ask(app.confirmation("plugin.data.reset " + id), [this, id] {
            auto error = app.manager.load(id, {}, true);
            refresh(error.isEmpty() ? "Plugin data cleared." : error);
            raise();
          });
        },
        "danger");
    clear->setEnabled(!storage.isEmpty());
    line->addWidget(clear);
  }
}

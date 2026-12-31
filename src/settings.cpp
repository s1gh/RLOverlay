#include "settings.h"
#include "animationprofiles.h"
#include "overlay.h"
#include "shortcutrecorder.h"
#include "widgetpreview.h"
#include <QApplication>
#include <QButtonGroup>
#include <QFontDatabase>
#include <QIcon>
#include <QKeyEvent>
#include <QPainter>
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
} // namespace

void Settings::applyStyle() {
  const auto &look = app.console.appearance();
  QColor background(look.theme->base);
  background.setAlphaF(look.settingsOpacity / 100.);
  surface->setStyleSheet(look.theme
                             ->panelStyle(R"(
    #settings {background:%1;border:1px solid @border;border-radius:15px;}
    QWidget {background:transparent;color:@text;font-size:14px;}
    QLabel {color:@muted;}
    #playerCard {background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 @surface,stop:1 @base);border:1px solid @border;border-radius:14px;}
    #switchTitle {font-size:21px;font-weight:700;color:@text;}
    #switchDetail {font-size:16px;color:@muted;}
    #playerBadge {background:@hover;border-radius:10px;}
    #playerCard #playerName {font-size:28px;}
    #playerName {font-size:17px;font-weight:700;color:@text;}
    #brand, #title {font-size:21px;font-weight:700;color:@text;}
    #mark {color:@accent;font-size:21px;font-weight:800;}
    #section {font-weight:600;font-size:12px;letter-spacing:1px;color:@muted;}
    #rowTitle {font-weight:600;color:@text;}
    #preset, #activePreset {background:@surface;border:1px solid @border;border-radius:9px;}
    #activePreset {background:@selected;border-color:@border;}
    QPushButton[kind="removePreset"] {background:transparent;border-color:transparent;color:@error;padding:8px 6px;}
    QPushButton[kind="removePreset"]:hover {background:@hover;color:@text;border-color:@error;}
    #separator {background:@border;}
    #connected {color:@accent;font-weight:600;}
    #waiting {color:@warning;font-weight:600;}
    #setupTitle {font-size:28px;font-weight:700;color:@text;}
    #stepTitle {font-size:16px;font-weight:600;color:@text;}
    #stepDetail {color:@muted;}
    #stepNumber, #firstStep {background:@surface;color:@text;border-radius:14px;font-weight:700;}
    #firstStep {background:@accent;color:@base;}
    #setupStatus {font-size:13px;color:@accent;font-weight:600;}
    #backToGame {font-size:14px;padding:11px 23px;border-radius:8px;}
    #waitingTitle {font-size:21px;font-weight:700;color:@text;}
    #waitingText {font-size:14px;color:@muted;}
    #consoleKey {background:@surface;border:1px solid @border;border-radius:5px;padding:4px 8px;color:@text;font-weight:600;}
    QScrollArea[kind="options"] {background:@surface;border:1px solid @border;border-radius:9px;}
    #config {background:@base;border-radius:8px;padding:12px 16px;color:@text;}
    #subtitle {font-size:17px;color:@muted;}
    #hint {font-size:13px;color:@muted;}
    QSlider::groove:horizontal {height:5px;background:@border;border-radius:2px;}
    QSlider::sub-page:horizontal {background:@accent;border-radius:2px;}
    QSlider::handle:horizontal {background:@accent;width:14px;margin:-5px 0;border-radius:7px;}
    QSlider::handle:horizontal:focus {background:@text;}
    QLineEdit, QPushButton {border:1px solid @border;border-radius:7px;padding:8px 14px;}
    QLineEdit {background:@base;selection-background-color:@hover;}
    QPushButton {font-weight:600;background:@surface;}
    QPushButton[kind="nav"], QPushButton[kind="item"], #closeSettings {background:transparent;border-color:transparent;color:@muted;}
    QPushButton[kind="item"] {text-align:left;padding:14px 12px;}
    QPushButton[kind="nav"] {border-radius:0;padding:12px 14px;border-bottom:2px solid transparent;}
    QPushButton[kind="quiet"] {padding:4px 8px;color:@accent;background:transparent;border-color:transparent;}
    QPushButton:hover, QPushButton[kind="quiet"]:hover, QPushButton[kind="item"]:hover, QPushButton[kind="nav"]:hover {background:@hover;color:@text;}
    QPushButton:pressed {background:@hover;}
    QPushButton:checked {background:@selected;border-color:@border;color:@accent;}
    QPushButton[kind="nav"]:checked {border-color:transparent;border-bottom:2px solid @accent;color:@accent;background:transparent;}
    QPushButton[kind="pluginTab"] {padding:5px 10px;color:@muted;background:transparent;border-color:transparent;}
    QPushButton[kind="pluginTab"]:hover {background:@hover;color:@text;}
    QPushButton[kind="pluginTab"]:checked {background:@selected;border-color:@border;color:@accent;}
    QPushButton[kind="pluginTab"]:focus {border-color:@accent;}
    QPushButton[kind="primary"] {background:@accent;color:@base;border-color:@accent;}
    QPushButton[kind="primary"]:hover, QPushButton[kind="primary"]:focus {background:@accent;border-color:@text;}
    QPushButton[kind="danger"] {color:@error;}
    QPushButton[kind="danger"]:hover {color:@text;border-color:@error;}
    QPushButton:focus, QLineEdit:focus {border-color:@accent;}
    QPushButton:disabled {color:@muted;background:@surface;}
    QScrollBar:vertical {background:transparent;width:7px;margin:6px 0;}
    QScrollBar::handle:vertical {background:@border;border-radius:3px;min-height:22px;}
    QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {height:0;}
    QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {background:transparent;}
  )")
                             .arg(background.name(QColor::HexArgb)));
}

Settings::Settings(Overlay &session)
    : QWidget(session.panelSurface.get()), app(session) {
  if (app.live && app.profile.api.player.isEmpty())
    page = PlayerPage;
  setWindowTitle("RLOverlay Settings");
  auto *outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  surface = new QFrame;
  surface->setObjectName("settings");
  outer->addWidget(surface);
  applyStyle();
  auto *box = new QVBoxLayout(surface);
  box->setContentsMargins(24, 16, 24, 16);
  box->setSpacing(0);
  auto *head = row(box);
  head->addWidget(label("❯❯", "mark"));
  head->addWidget(label("RLOverlay", "brand"));
  head->addWidget(label("  /  Settings", "subtitle"));
  head->addStretch();
  if (!app.live)
    head->addWidget(label("TEST MODE", "section"));
  auto *closeButton = button("×", "closeSettings", [this] { done->click(); });
  closeButton->setAccessibleName("Close settings");
  closeButton->setStyleSheet("font-size:22px;padding:3px 9px;");
  head->addWidget(closeButton);
  tabs = new QWidget;
  auto *nav = new QHBoxLayout(tabs);
  nav->setContentsMargins(0, 4, 0, 0);
  nav->setSpacing(4);
  auto *group = new QButtonGroup(tabs);
  QStringList names{"Plugins", "HUD layout", "Shortcuts",
                    "Player",  "Saved data", "Appearance"};
#ifdef Q_OS_LINUX
  if (app.live)
    names << "Game setup";
#endif
  for (int i = 0; i < names.size(); ++i) {
    auto *tab = button(
        names[i], "page-" + QString::number(i),
        [this, i, group] {
          if (!commitChat()) {
            group->button(page)->setChecked(true);
            return;
          }
          allAccounts = false;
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
  done = button(
      "Done", "done",
      [this] {
        if (commitChat())
          hide();
      },
      "primary");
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
  allAccounts = false;
  editingVisibility = false;
  waitingForPlayer = false;
  playerNotice.reset();
  auto size = app.target->size();
  setFixedSize(QSize(936, 660).boundedTo(size));
  tabs->setStyleSheet(
      width() < 900 ? "QPushButton[kind=nav] {padding:12px 7px;}" : "");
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
  shortcutUpdates = {};
  saveChat = {};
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
  done->click();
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
#ifdef Q_OS_WIN
  // Reserve the scrollbar width before enabling a plugin adds more rows.
  scroll->setVerticalScrollBarPolicy(page == PluginsPage ? Qt::ScrollBarAlwaysOn
                                                         : Qt::ScrollBarAsNeeded);
#endif
  auto *content = new QWidget;
  auto *body = new QVBoxLayout(content);
  const int inset = height() < 630 ? 12 : 20;
  // Leave a gutter even on desktops that overlay the 7 px scrollbar.
  body->setContentsMargins(2, inset, 20, inset);
  body->setSpacing(12);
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
  case AppearancePage:
    appearancePage(body);
    break;
  case GamePage:
    body->addWidget(GameSetup::view(
        app.configDir + "/game.json", app.connection,
        [this] { app.feed.setPort(app.connection.port); },
        *app.console.appearance().theme));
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

void Settings::appearancePage(QVBoxLayout *body) {
  auto *heading = row(body);
  heading->addWidget(label("Appearance", "title"), 1);
  heading->addWidget(button("Restore defaults", "resetAppearance", [this] {
    app.console.setAppearance({});
    applyStyle();
    for (auto &plugin : app.manager.active)
      plugin->setHudOpacity(app.console.appearance().widgetOpacity);
    refresh();
  }));
  body->addWidget(label("Color theme", "rowTitle"));
  auto *choices = row(body);
  auto *group = new QButtonGroup(body);
  const auto &look = app.console.appearance();
  for (const auto &theme : themes) {
    auto *choice = button(theme.name, "theme-" + theme.id, [this, &theme] {
      auto next = app.console.appearance();
      next.theme = &theme;
      app.console.setAppearance(next);
      applyStyle();
    });
    choice->setCheckable(true);
    choice->setChecked(&theme == look.theme);
    group->addButton(choice);
    choice->setFixedHeight(56);
    QPixmap samples(60, 20);
    samples.fill(Qt::transparent);
    QPainter painter(&samples);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    int x = 0;
    for (const auto &color : {theme.border, theme.accent, theme.text}) {
      painter.setBrush(QColor(color));
      painter.drawEllipse(x, 2, 16, 16);
      x += 18;
    }
    painter.end();
    choice->setIcon(samples);
    choice->setIconSize(samples.size());
    choices->addWidget(choice, 1);
  }
  body->addWidget(label("Themes apply to Settings, the console and the HUD "
                        "editor. Widgets keep their own colors.",
                        "hint"));
  body->addSpacing(6);
  separator(body);
  body->addWidget(label("Opacity", "rowTitle"));
  auto slider = [this, body](QString title, QString id, int value, int minimum,
                             auto apply) {
    auto *line = row(body);
    auto *caption = label(title);
    caption->setFixedWidth(185);
    line->addWidget(caption);
    auto *control = new QSlider(Qt::Horizontal);
    control->setObjectName(id);
    control->setAccessibleName(title);
    control->setRange(minimum, 100);
    control->setValue(value);
    control->setTracking(false);
    control->setMinimumHeight(30);
    line->addWidget(control, 1);
    auto *percent = label(QString::number(value) + "%", "rowTitle");
    percent->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    percent->setFixedWidth(54);
    line->addWidget(percent);
    auto display = [percent](int v) {
      percent->setText(QString::number(v) + "%");
    };
    connect(control, &QSlider::sliderMoved, percent, display);
    connect(control, &QSlider::valueChanged, control,
            [this, display, apply](int v) {
              display(v);
              auto next = app.console.appearance();
              apply(next, v);
              const bool redraw = next.settingsOpacity !=
                                  app.console.appearance().settingsOpacity;
              app.console.setAppearance(next);
              if (redraw)
                applyStyle();
            });
  };
  slider("Console background", "consoleOpacity",
         qRound(look.consoleOpacity * 100), 40,
         [](Appearance &next, int v) { next.consoleOpacity = v / 100.; });
  slider("Settings background", "settingsOpacity", look.settingsOpacity, 40,
         [](Appearance &next, int v) { next.settingsOpacity = v; });
  slider("HUD widgets", "widgetOpacity", look.widgetOpacity, 10,
         [this](Appearance &next, int v) {
           next.widgetOpacity = v;
           for (auto &plugin : app.manager.active)
             plugin->setHudOpacity(v);
         });
  body->addWidget(label(
      "Widget opacity affects everything in the HUD, including text and icons.",
      "hint"));
}

void Settings::pluginPage(QVBoxLayout *body) {
  auto plugins = app.manager.catalog();
  const QString chatId = "@chat";
  const auto firstWidget = plugins.isEmpty() ? chatId : plugins.firstKey();
  if (app.chatAvailable())
    plugins[chatId] = {
        "Chat", "Send messages with shortcuts or automatically at match end."};
  if (plugins.isEmpty()) {
    body->addWidget(label("No plugins found in " + app.cli.value("plugins")));
    return;
  }
  if (!plugins.contains(selected))
    selected = firstWidget;
  auto *columns = row(body);
  columns->setSpacing(24);
  auto *list = new QVBoxLayout;
  list->setSpacing(6);
  columns->addLayout(list, 1);
  auto *count = row(list);
  count->addWidget(label("INSTALLED", "section"));
  count->addStretch();
  count->addWidget(
      label(QString("%1 of %2 enabled")
                .arg(app.manager.active.size() + int(app.chatEnabled()))
                .arg(plugins.size()),
            "hint"));
  list->addSpacing(4);
  for (auto [id, info] : plugins.asKeyValueRange()) {
    auto name = info.title.isEmpty() ? id : info.title;
    auto *item = button(
        "", "plugin-" + id,
        [this, id] {
          if (!commitChat()) {
            findChild<QPushButton *>("plugin-" + id)
                ->setChecked(selected == id);
            return;
          }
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
    const bool on = id == chatId ? app.chat.config.enabled
                                 : app.manager.find(id) != nullptr;
    auto *status = label(on ? "On" : "Off", "hint");
    item->setToolTip(name + (on ? " is enabled" : " is disabled"));
    if (on)
      status->setStyleSheet("color:" + app.console.appearance().theme->accent);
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
  if (id == chatId) {
    chatPage(details);
    return;
  }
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
        label("Select your account to track personal stats.", "waiting"), 1);
    notice->addWidget(button(
        "Choose account", "choosePlayer",
        [this] { tabs->findChild<QPushButton *>("page-3")->click(); },
        "quiet"));
  } else {
    auto *description = label(info.description);
    // Match the vertical padding and border of the Choose account button.
    description->setContentsMargins(0, 5, 0, 5);
    details->addWidget(description);
  }
  auto *views = row(details);
  views->setSpacing(5);
  auto *group = new QButtonGroup(views);
  for (bool visibility : {false, true}) {
    auto *tab = button(
        visibility ? "Visibility" : "Overview",
        visibility ? "pluginVisibility" : "pluginOverview",
        [this, visibility] {
          if (editingVisibility != visibility) {
            editingVisibility = visibility;
            refresh();
          }
        },
        "pluginTab");
    tab->setCheckable(true);
    tab->setChecked(editingVisibility == visibility);
    group->addButton(tab);
    views->addWidget(tab);
  }
  views->addStretch();
  if (editingVisibility) {
    if (plugin) {
      visibilityPage(details, *plugin, true);
    } else {
      // Use the same isolated sample as Overview, without enabling the HUD.
      WidgetPreview preview(app.manager, id, app.profile.api.display,
                            app.rendering, app.console.appearance());
      visibilityPage(details, preview.sample(), false);
    }
    details->addStretch();
    return;
  }
  auto *preview = new WidgetPreview(app.manager, id, app.profile.api.display,
                                    app.rendering, app.console.appearance());
  const auto &sample = preview->sample();
  // Keep the preview frame stable when switching plugins or toggling options.
  preview->setFixedHeight(height() < 630 ? 248 : 272);
  details->addWidget(preview);
  if (sample.error.isEmpty()) {
    views->addWidget(label(QString("%1 × %2 px")
                               .arg(sample.original.width())
                               .arg(sample.original.height()),
                           "hint"));
    if (app.motion)
      views->addWidget(button(
          "▶   Replay animation", "replayPreview",
          [preview] { preview->replay(); }, "quiet"));
    else
      views->addWidget(label("Animations off", "hint"));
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

void Settings::visibilityPage(QVBoxLayout *body, const Plugin &plugin,
                              bool enabled) {
  if (!plugin.error.isEmpty()) {
    body->addWidget(label(plugin.error));
    return;
  }
  const auto id = plugin.id;
  const auto options = plugin.visibilityOptions();
  auto *head = row(body);
  head->addWidget(label("SHOW WIDGET", "section"));
  head->addStretch();
  auto *reset = button(
      "Reset visibility", "resetVisibility",
      [this, id] { refreshPluginOptions(app.manager.saveVisibility(id, {})); },
      "quiet");
  reset->setEnabled(!options.overrides.isEmpty());
  head->addWidget(reset);
  if (!enabled)
    body->addWidget(
        label("These choices take effect when you enable the plugin.", "hint"));
  if (plugin.hasVisibilityRule())
    body->addWidget(
        label("The plugin can also hide itself when its conditions aren't met.",
              "hint"));

  auto add = [this, body, id, options](const QString &key, const QString &name,
                                       const QString &hint = {}) {
    auto *line = row(body);
    auto *copy = new QVBoxLayout;
    copy->setSpacing(2);
    copy->addWidget(label(name, "rowTitle"));
    if (!hint.isEmpty())
      copy->addWidget(label(hint, "hint"));
    line->addLayout(copy, 1);
    const bool on = options.enabled(key);
    const QString initial =
        options.defaultFor(key) ? "Default on" : "Default off";
    if (options.overrides.contains(key))
      line->addWidget(label(initial, "hint"));
    auto *toggle = button(
        on ? "On" : "Off", "visibility-" + key, [this, id, key, options, on] {
          auto next = options;
          next.set(key, !on);
          refreshPluginOptions(app.manager.saveVisibility(id, next.overrides));
        });
    toggle->setAccessibleName(name);
    toggle->setAccessibleDescription(hint + " " + initial);
    toggle->setToolTip(initial);
    toggle->setCheckable(true);
    toggle->setChecked(on);
    toggle->setMinimumWidth(72);
    line->addWidget(toggle);
  };
  separator(body);
  add("match", "Matches", "Includes countdowns, pauses and overtime.");
  add("goalReplay", "Goal replays");
  add("postMatch", "After the match", "Podium, final scoreboard and highlights.");
  add("spectator", "While spectating", "Extends the match choices above to spectators.");
  separator(body);
  add("freeplay", "Free Play");
  add("training", "Custom Training");
  add("savedReplay", "Saved replays");
}

static QLabel *presetMap(const LayoutStore &preset, const Plugins &plugins,
                         QSize screen, bool active, const Theme &theme) {
  // Draw saved bounds only. Opening Settings never runs extra plugin instances.
  QPixmap map(84, 48);
  map.fill(Qt::transparent);
  QPainter painter(&map);
  const QColor accent(active ? theme.accent : theme.muted);
  painter.setPen(QColor(theme.border));
  painter.setBrush(QColor(theme.base));
  painter.drawRoundedRect(map.rect().adjusted(0, 0, -1, -1), 4, 4);
  painter.setPen(Qt::NoPen);
  painter.setBrush(accent);
  for (const auto &widget : plugins.active) {
    auto placement =
        preset.get(widget->id, widget->original, screen, widget->resizeMode);
    if (placement.hidden || !widget->error.isEmpty())
      continue;
    auto bounds = placement.rect(screen, widget->original.size());
    const int w = qMax(4, bounds.width() * 76 / screen.width());
    const int h = qMax(2, bounds.height() * 40 / screen.height());
    painter.drawRect(4 + qRound(placement.x * (76 - w)),
                     4 + qRound(placement.y * (40 - h)), w, h);
  }
  painter.end();
  auto *preview = label({});
  preview->setPixmap(map);
  return preview;
}

static QString displayName(const QString &name) {
  return name.isEmpty() ? QString("Primary display") : name;
}

void Settings::activatePreset(LayoutStore next, const QString &notice) {
  app.drafts.clear();
  app.store = std::move(next);
  app.arrange();
  refresh(notice);
  raise();
}

void Settings::deletePreset(const QString &name) {
  const auto current = app.store.name();
  auto question = QString("Delete “%1” from %2?")
                      .arg(name, displayName(app.target->name()));
  if (current == name)
    question += " This will switch to default.";
  ask(question, [this, current, name] {
    auto next = app.store.forPreset(name);
    if (!next.removePreset()) {
      message->setText("Could not delete the preset.");
      return;
    }
    const auto notice = "Deleted “" + name + "”.";
    if (current == name)
      activatePreset(next.forPreset("default"), notice);
    else {
      app.store = next.forPreset(current);
      refresh(notice);
    }
  });
}

void Settings::copyPreset(const QString &source, const QString &name) {
  auto next = app.store.forPreset(name);
  if (!next.copyFrom(source)) {
    message->setText("Could not copy the preset.");
    return;
  }
  activatePreset(next, "Copied “" + name + "” to this monitor.");
}

void Settings::layoutPage(QVBoxLayout *body) {
  const auto screen = app.target->name();
  const auto display = displayName(screen);
  const auto size = app.target->size();
  const auto current = app.store.name();
  auto sources = app.store.presets();
  const auto saved = sources.take(screen);
  auto names = saved;
  names.removeAll("default");
  names.prepend("default");
  if (!names.contains(current))
    names << current;

  auto *head = row(body);
  head->addWidget(label("HUD presets", "title"), 1);
  head->addWidget(label(display, "connected"));
  head->addWidget(
      label(QString("%1 × %2").arg(size.width()).arg(size.height())));
  body->addWidget(
      label("Moving the game keeps the preset name. Widget positions, sizes "
            "and visibility are saved per monitor."));

  for (const auto &name : names) {
    const bool active = name == current;
    auto *entry = new QFrame;
    entry->setObjectName(active ? "activePreset" : "preset");
    auto *line = new QHBoxLayout(entry);
    line->setContentsMargins(12, 9, 12, 9);
    line->setSpacing(14);
    line->addWidget(presetMap(app.store.forPreset(name), app.manager, size,
                              active, *app.console.appearance().theme));
    auto *title = label(name, "stepTitle");
    title->setMinimumWidth(0);
    title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    title->setToolTip(name);
    line->addWidget(title, 1);
    if (active) {
      line->addWidget(label(name != "default" && !saved.contains(name)
                                ? "Using default positions"
                                : "Active",
                            "connected"));
      auto *edit = button(
          "Customize HUD", "customize", [this] { app.edit(); }, "primary");
      edit->setEnabled(!app.manager.active.empty());
      line->addWidget(edit);
    } else {
      line->addWidget(button("Use preset", "layout-" + name, [this, name] {
        activatePreset(app.store.forPreset(name),
                       "Using “" + name + "” for this session.");
      }));
    }
    if (name != "default" && saved.contains(name)) {
      auto *remove = button(
          "Delete", "deleteLayout-" + name,
          [this, name] { deletePreset(name); }, "removePreset");
      remove->setAccessibleName("Delete preset " + name);
      line->addWidget(remove);
    }
    body->addWidget(entry);
  }

  auto *create = row(body);
  auto *input = field(
      create, {}, "layoutName", "Create preset", [this, names](QString name) {
        name = name.trimmed();
        if (name.isEmpty() || name.contains('/')) {
          message->setText("Enter a preset name without slashes.");
          return;
        }
        if (names.contains(name)) {
          message->setText("This preset already exists.");
          return;
        }
        auto next = app.store.forPreset(name);
        if (!next.save({}, app.store.profile())) {
          message->setText("Could not save the preset.");
          return;
        }
        activatePreset(next,
                       "Created “" + name + "” with default widget positions.");
      });
  input->setPlaceholderText("New preset name");
  input->setAccessibleName("New preset name");
  input->setMaxLength(48);
  create->addStretch();

  if (!sources.isEmpty()) {
    auto *list = new QWidget;
    auto *options = new QVBoxLayout(list);
    options->setContentsMargins(0, 0, 0, 0);
    auto *toggle =
        button("Copy from another monitor ▾", "copyLayouts", {}, "quiet");
    toggle->setCheckable(true);
    create->addWidget(toggle);
    connect(toggle, &QPushButton::toggled, list, [list, toggle](bool open) {
      toggle->setText(open ? "Copy from another monitor ▴"
                           : "Copy from another monitor ▾");
      list->setVisible(open);
    });
    body->addWidget(list);
    list->hide();
    for (auto [source, presets] : sources.asKeyValueRange()) {
      for (const auto &name : presets) {
        const auto from = displayName(source);
        auto *line = row(options);
        line->addWidget(label(from, "hint"));
        line->addWidget(label(name, "rowTitle"), 1);
        const bool replace = saved.contains(name);
        line->addWidget(button(
            replace ? "Replace…" : "Copy and use",
            "copyLayout-" + source + "/" + name,
            [this, display, from, source, name, replace] {
              auto copy = [this, source, name] { copyPreset(source, name); };
              if (replace)
                ask(QString("Replace “%1” on %2 with the copy from %3?")
                        .arg(name, display, from),
                    copy);
              else
                copy();
            }));
      }
    }
  }
  body->addSpacing(4);
  separator(body);
  auto *animations = row(body);
  animations->addWidget(label("Widget animations", "stepTitle"), 1);
  auto *scope = label("All monitors and presets", "hint");
  scope->setWordWrap(false);
  animations->addWidget(scope);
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

bool Settings::commitChat() {
  return !saveChat || saveChat(app.chat.config.enabled);
}

void Settings::chatPage(QVBoxLayout *body) {
  const auto &config = app.chat.config;
  auto *heading = row(body);
  heading->addWidget(label("Chat", "title"), 1);
  if (config.enabled)
    heading->addWidget(button("Shortcuts", "chatShortcuts", [this] {
      tabs->findChild<QPushButton *>("page-2")->click();
    }));
  heading->addWidget(button(
      config.enabled ? "Disable" : "Enable",
      config.enabled ? "disableChat" : "enableChat",
      [this] {
        if (saveChat(!app.chat.config.enabled))
          refresh();
      },
      config.enabled ? "" : "primary"));
  body->addWidget(
      label("Keep chat closed. The overlay opens it and presses Enter for you. "
            "It can’t tell if you’re already typing.",
            "hint"));
  separator(body);
  auto choices = [](QHBoxLayout *line, const QString &id,
                    const QStringList &names, int selected) {
    auto *group = new QButtonGroup(line);
    for (int i = 0; i < names.size(); ++i) {
      auto *choice = button(names.at(i), id + names.at(i), {});
      choice->setCheckable(true);
      choice->setChecked(i == selected);
      group->addButton(choice, i);
      line->addWidget(choice);
    }
    return group;
  };
  body->addWidget(label("MESSAGES", "section"));
  QList<QButtonGroup *> channels;
  QList<QLineEdit *> fields;
  for (int i = 0; i < config.messages.size(); ++i) {
    auto *line = row(body);
    auto *keyName = label(app.shortcuts.bindings()[3 + i].text(), "rowTitle");
    keyName->setFixedWidth(64);
    if (keyName->text() == "off") {
      keyName->setText(QString("Slot %1").arg(i + 1));
      keyName->setToolTip("No shortcut assigned");
    }
    line->addWidget(keyName);
    auto *input = new QLineEdit(config.messages.at(i));
    input->setObjectName(QString("chatMessage%1").arg(i + 1));
    input->setAccessibleName(QString("Chat message %1").arg(i + 1));
    input->setMaxLength(64);
    fields.append(input);
    line->addWidget(input, 1);
    channels.append(choices(line, QString("chatChannel%1").arg(i + 1),
                            {"All", "Team"}, config.channels.at(i) == "team"));
  }
  body->addWidget(label("Up to 64 characters per message. Symbols depend on "
                        "your keyboard layout.",
                        "hint"));
  separator(body);
  auto *automatic = row(body, "Auto GG");
  const QStringList destinations{"Off", "All", "Team"};
  auto *autoChannel =
      choices(automatic, "chatAuto", destinations,
              QStringList{"off", "all", "team"}.indexOf(config.autoChannel));
  body->addWidget(
      label("Send “gg” once at the end of each match you play.", "hint"));

  // Read the fields together when leaving the page, never on each keystroke.
  saveChat = [this, fields, channels, autoChannel, destinations](bool enabled) {
    auto next = app.chat.config;
    next.enabled = enabled;
    next.autoChannel = destinations.at(autoChannel->checkedId()).toLower();
    for (int i = 0; i < fields.size(); ++i) {
      next.messages[i] = fields[i]->text().trimmed();
      next.channels[i] = channels[i]->checkedId() == 1 ? "team" : "all";
    }
    if (next == app.chat.config)
      return true;
    const auto problem = next.validate();
    if (!problem.isEmpty()) {
      // Invalid drafts must never prevent disabling chat.
      if (enabled || !app.chat.config.enabled) {
        message->setText(problem);
        return false;
      }
      next = app.chat.config;
      next.enabled = false;
    }
    if (!next.save(app.configDir + "/chat.json")) {
      message->setText("Could not save chat settings.");
      return false;
    }
    app.chat.cancel();
    const bool changed = next.enabled != app.chat.config.enabled;
    app.chat.config = next;
    if (changed) {
      app.installShortcuts();
      app.updatePluginCommands();
    }
    return true;
  };
  body->addStretch();
}

void Settings::shortcutPage(QVBoxLayout *body) {
  auto *heading = row(body);
  heading->addWidget(label("Global shortcuts", "title"), 1);
  heading->addWidget(button("Restore defaults", "resetKeys", [this] {
    ask(app.confirmation("bind reset"),
        [this] { refresh(app.applyShortcut("reset")); });
  }));
  body->addWidget(
      label("Record or type a shortcut, then select Apply to save it."));
  body->setSpacing(10);
  auto *warning = label({}, "waiting");
  auto *status = label({}, "shortcutSummary");
  warning->hide();
  for (const auto &binding : app.shortcuts.bindings()) {
    if (binding.name.startsWith("chat") && !app.chatEnabled())
      continue;
    if (app.chatEnabled() &&
        (binding.name == "console" || binding.name == "chat1"))
      body->addWidget(
          label(binding.name == "console" ? "OVERLAY" : "CHAT", "section"));
    auto *line = row(body, binding.description);
    auto *input =
        field(line, binding.text(), "key-" + binding.name, "Apply",
              [this, warning, status, &binding](const QString &value) {
                const auto error =
                    app.applyShortcut(binding.name + " " + value);
                // Always show the saved shortcut, even when Apply rejects a
                // draft.
                findChild<QLineEdit *>("key-" + binding.name)
                    ->setText(binding.text());
                warning->setText(error);
                warning->setVisible(!error.isEmpty());
                status->setVisible(error.isEmpty());
                message->setText(error.isEmpty() ? "Shortcut saved."
                                                 : "Shortcut unchanged.");
              });
    connect(input, &QLineEdit::textChanged, warning, [warning, status] {
      warning->clear();
      warning->hide();
      status->show();
    });
    auto *record = new ShortcutRecorder(input, message);
    record->setObjectName("record-" + binding.name);
    record->setAccessibleName("Record shortcut for " + binding.description);
    line->insertWidget(2, record);
  }
  separator(body);
  body->addWidget(warning);
  body->addWidget(status);
  auto updateStatus = [this, status] {
    const auto &report = shortcutStatus.value();
    const auto &theme = *app.console.appearance().theme;
    const auto color = report.state == ShortcutStatus::Active    ? theme.accent
                       : report.state == ShortcutStatus::Warning ? theme.warning
                                                                 : theme.muted;
    status->setStyleSheet("font-weight:600;color:" + color);
    status->setText(report.state == ShortcutStatus::Active
                        ? "●  " + report.summary
                        : report.summary);
  };
  shortcutUpdates = shortcutStatus.addNotifier(updateStatus);
  updateStatus();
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
    playerNotice =
        makePlayerNotice(key.text(), *app.console.appearance().theme);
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
        single ? "Review account" : "Choose your account");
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
  auto *title = label("Choose your account", "setupTitle");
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
    message->setText("Port " + QString::number(app.connection.port));
  }
}

// Use the same platform marks as Déjà Vu, even when that plugin is disabled.
struct PlayerPlatform {
  QString brand;
  QIcon icon;
};

static PlayerPlatform playerPlatform(const QString &id) {
  const auto platform = id.section('|', 0, 0);
  static const QMap<QString, QString> aliases{
      {"psn", "playstation"},      {"ps4", "playstation"},
      {"ps5", "playstation"},      {"sony", "playstation"},
      {"xboxone", "xbox"},         {"xbl", "xbox"},
      {"xboxseries", "xbox"},      {"xsx", "xbox"},
      {"nswitch", "switch"},       {"nintendo", "switch"},
      {"nintendoswitch", "switch"}};
  static const QMap<QString, QString> names{{"steam", "Steam"},
                                            {"epic", "Epic Games"},
                                            {"switch", "Nintendo Switch"},
                                            {"playstation", "PlayStation"},
                                            {"xbox", "Xbox"}};
  const auto key = aliases.value(platform.toLower(), platform.toLower());
  return {names.value(key, platform),
          names.contains(key) ? QIcon(":/plugins/rivals/" + key + ".svg")
                              : QIcon()};
}

static QWidget *playerBadge(const QString &id, const QString &name,
                            bool large) {
  const auto [brand, mark] = playerPlatform(id);
  auto *badge = new QWidget;
  badge->setToolTip(id);
  auto *line = new QHBoxLayout(badge);
  line->setContentsMargins(0, 0, 0, 0);
  line->setSpacing(large ? 14 : 10);
  const int size = large ? 54 : 34;
  auto *icon = label({}, "playerBadge");
  icon->setFixedSize(size, size);
  icon->setAlignment(Qt::AlignCenter);
  icon->setAccessibleName(brand);
  if (!mark.isNull())
    icon->setPixmap(mark.pixmap(size - 14, size - 14));
  else
    icon->setText(brand.left(1).toUpper());
  line->addWidget(icon);
  auto *details = new QVBoxLayout;
  details->setSpacing(2);
  const auto title = name.isEmpty() ? brand + " account" : name;
  auto *heading = label(title, large ? "playerName" : "rowTitle");
  heading->setMinimumWidth(0);
  heading->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  details->addWidget(heading);
  if (!name.isEmpty())
    details->addWidget(label(brand, "hint"));
  line->addLayout(details, 1);
  return badge;
}

// Render the emblem once when the selected account changes.
static QPixmap accountEmblem(const PlayerPlatform &platform, int width,
                             qreal scale, const Theme &theme) {
  QPixmap art(QSize(width, 190) * scale);
  art.setDevicePixelRatio(scale);
  art.fill(Qt::transparent);
  QPainter painter(&art);
  painter.setPen(QColor(theme.hover));
  for (int x = 14; x < width - 8; x += 14)
    for (int y = 14; y < 190; y += 14)
      painter.drawPoint(x, y);
  painter.setRenderHint(QPainter::Antialiasing);
  painter.translate(width / 2, 106);
  painter.setBrush(QColor(theme.base));
  painter.setPen(QPen(QColor(theme.border), 1.3));
  painter.drawEllipse(QPoint(), 66, 66);
  painter.setPen(QPen(QColor(theme.accent), 3));
  painter.drawArc(QRect(-66, -66, 132, 132), 36 * 16, 72 * 16);
  const QRect mark(-45, -45, 90, 90);
  if (!platform.icon.isNull())
    platform.icon.paint(&painter, mark);
  else {
    painter.setFont(QFont("Fira Sans", 32, QFont::Bold));
    painter.drawText(mark, Qt::AlignCenter, platform.brand.left(1).toUpper());
  }
  return art;
}

static QWidget *accountCard(const QString &id, const QString &name, int width,
                            QPushButton *plugins, QPushButton *clear,
                            const Theme &theme) {
  const auto platform = playerPlatform(id);
  auto *card = new QFrame;
  card->setObjectName("playerCard");
  card->setFixedSize(width, 430);
  card->setToolTip(id);
  auto *box = new QVBoxLayout(card);
  box->setContentsMargins(6, 4, 6, 40);
  box->setSpacing(0);
  auto *icon = label({}, "accountEmblem");
  icon->setPixmap(
      accountEmblem(platform, width - 16, card->devicePixelRatioF(), theme));
  icon->setAccessibleName(platform.brand);
  box->addWidget(icon, 0, Qt::AlignHCenter);
  const auto title = name.isEmpty() ? platform.brand + " account" : name;
  auto *heading = label({}, "playerName");
  auto font = heading->font();
  font.setPixelSize(28);
  font.setBold(true);
  heading->setFont(font);
  heading->setText(
      heading->fontMetrics().elidedText(title, Qt::ElideRight, width - 32));
  heading->setToolTip(title + "\n" + id);
  heading->setWordWrap(false);
  box->addSpacing(6);
  box->addWidget(heading, 0, Qt::AlignHCenter);
  box->addSpacing(6);
  box->addWidget(label("Selected account", "connected"), 0, Qt::AlignHCenter);
  box->addStretch();
  for (auto *control : {plugins, clear}) {
    control->setFixedSize(qMin(245, width - 32), 38);
    box->addWidget(control, 0, Qt::AlignHCenter);
    box->addSpacing(6);
  }
  return card;
}

void Settings::selectPlayer(const QString &id) {
  const auto current = app.profile.api.player;
  const auto error = app.profile.selectAccount(id);
  if (!error.isEmpty())
    return refresh(error);
  app.identityChanged(current);
  refresh(id.isEmpty() ? "Selection cleared. Saved records are unchanged."
          : app.live   ? "Account saved on this device."
                       : "Player selected for this test session.");
}

void Settings::connectionStatus(QHBoxLayout *head) {
  const bool online = displayed.connected;
  const auto port = QString::number(app.connection.port);
  head->addWidget(label(online ? "●  Connected" : "●  Connecting",
                        online ? "connected" : "waiting"));
  head->addWidget(label("Port " + port, "hint"));
  if (online && displayed.inMatch) {
    // A silent connection must also update its age. Stop with the page.
    auto *status = label({}, "hint");
    status->setWordWrap(false);
    // Reserve three digits and a decimal, but let longer connection messages
    // grow.
    status->setMinimumWidth(
        status->fontMetrics().horizontalAdvance("888.8 Hz"));
    status->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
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

void Settings::connectionHelp(QVBoxLayout *body) {
#ifdef Q_OS_LINUX
  if (app.live) {
    body->addWidget(label("Waiting for Rocket League", "rowTitle"));
    body->addWidget(label("Start Rocket League or check the port in Game "
                          "setup. RLOverlay retries every two seconds."));
    body->addWidget(button(
                        "Open game setup", "openGameSetup",
                        [this] {
                          tabs->findChild<QPushButton *>(
                                  "page-" + QString::number(GamePage))
                              ->click();
                        },
                        "primary"),
                    0, Qt::AlignLeft);
    return;
  }
#endif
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
                QString::number(app.connection.port),
            "config");
  config->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
  config->setTextInteractionFlags(Qt::TextSelectableByMouse);
  body->addWidget(config);
  body->addWidget(label("Restart Rocket League after editing. RLOverlay "
                        "retries every two seconds."));
}

// Return the space beside the account card for the roster or setup guidance.
QVBoxLayout *Settings::selectedAccount(QVBoxLayout *body) {
  const auto current = app.profile.api.player;
  auto *clear = button(
      "Clear selection", "clearPlayer",
      [this] {
        ask("Clear the selected account? Saved records will be kept.",
            [this] { selectPlayer({}); });
      },
      "quiet");
  auto *plugins = button(
      "Choose plugins", "choosePlugins",
      [this] { tabs->findChild<QPushButton *>("page-0")->click(); }, "primary");
  auto *split = new QBoxLayout(width() >= 760 ? QBoxLayout::LeftToRight
                                              : QBoxLayout::TopToBottom);
  body->addLayout(split);
  split->setSpacing(width() >= 900 ? 44 : 24);
  const int cardWidth = qBound(270, width() * 37 / 100, 346);
  split->addWidget(accountCard(current, app.profile.playerName(), cardWidth,
                               plugins, clear, *app.console.appearance().theme),
                   0, Qt::AlignTop | Qt::AlignHCenter);
  auto *right = new QVBoxLayout;
  right->setSpacing(12);
  split->addLayout(right, 1);
  // Keep connection details below the instructions or the live roster.
  auto *content = new QVBoxLayout;
  content->setSpacing(12);
  right->addLayout(content);
  right->addStretch();
  if (app.live) {
    separator(right);
    connectionStatus(row(right, "Stats API"));
    right->addSpacing(16);
  }
  return content;
}

void Settings::playerPage(QVBoxLayout *body) {
  displayed = roster();
  const auto current = app.profile.api.player;
  const bool setup = current.isEmpty();
  if (setup && displayed.connected && !displayed.inMatch && !displayed.replay)
    return playerSetup(body);

  const bool single = displayed.connected && !displayed.replay &&
                      displayed.accounts.size() == 1 &&
                      (setup || displayed.accounts.first().first == current);
  if (setup) {
    auto *head = row(body);
    head->addWidget(label("Choose your account", "title"), 1);
    if (app.live)
      connectionStatus(head);
    body->addWidget(label(app.live
                              ? "Track your results, personal bests and "
                                "previous opponents on this device."
                              : "Choose a sample player to try personal stats. "
                                "Your live account stays unchanged."));
    separator(body);
  } else {
    body = selectedAccount(body);
  }
  if (!displayed.connected)
    return connectionHelp(body);
  const bool showIntro =
      single || displayed.accounts.isEmpty() || displayed.replay;
  if (!setup && showIntro) {
    auto *pitch = label({}, "playerField");
    const int w = qBound(250, width() * 36 / 100, 337);
    pitch->setPixmap(
        QIcon(":/assets/player-field.svg").pixmap(w, w * 230 / 360));
    body->addWidget(pitch, 0, Qt::AlignHCenter);
    body->addWidget(label("Switch accounts", "switchTitle"));
    const auto hint =
        displayed.replay ? "You can switch accounts when live play resumes."
        : displayed.inMatch
            ? "Other accounts will appear here when they join the match."
            : "Enter Free Play or join a match, then return here to select a "
              "different player.";
    body->addWidget(label(hint, "switchDetail"));
    return;
  }
  auto choose = [this, setup, current, single](const QString &id,
                                               const QString &name) {
    const bool isCurrent = id == current;
    auto *pick = button(
        isCurrent ? "Selected"
        : setup   ? "This is me"
                  : "Switch",
        "player-" + id, [this, id] { selectPlayer(id); },
        single && setup ? "primary" : "");
    pick->setAccessibleName(pick->text() + " " + name + " " + id);
    pick->setMinimumWidth(118);
    pick->setEnabled(!isCurrent);
    return pick;
  };
  if (showIntro) {
    auto *copy = playerIntro(body, width());
    if (displayed.replay) {
      copy->addWidget(label("Replay in progress", "waitingTitle"));
      copy->addWidget(label("You can choose a player when live play resumes.",
                            "waitingText"));
    } else if (single) {
      const auto &[id, name] = displayed.accounts.first();
      copy->addWidget(label("IS THIS YOU?", "section"));
      copy->addWidget(playerBadge(id, name, true));
      auto *actions = row(copy);
      actions->addWidget(choose(id, name));
      actions->addStretch();
    } else {
      copy->addWidget(label("Waiting for players", "waitingTitle"));
      copy->addWidget(label(
          "Players will appear when Rocket League sends their account details.",
          "waitingText"));
    }
    copy->addStretch();
    return;
  }
  body->addWidget(label("PLAYERS IN THIS MATCH", "section"));
  for (const auto &[id, name] : displayed.accounts) {
    auto *line = row(body);
    line->addWidget(playerBadge(id, name, false), 1);
    line->addWidget(choose(id, name));
  }
}

void Settings::dataPage(QVBoxLayout *body) {
  auto *head = row(body);
  head->addWidget(
      label(allAccounts ? "All accounts" : "Player records", "title"));
  const auto account = app.profile.api.player;
  if (!allAccounts && !account.isEmpty()) {
    const auto name = app.profile.playerName();
    auto *player =
        label(name.isEmpty() ? account.section('|', 0, 0) + " account"
                             : name + "  ·  " + account.section('|', 0, 0),
              "connected");
    player->setToolTip(account);
    head->addWidget(player);
  }
  head->addStretch();
  head->addWidget(
      button(allAccounts ? "Back to player records" : "Manage all accounts",
             "dataScope", [this] {
               allAccounts = !allAccounts;
               refresh();
             }));
  if (allAccounts)
    return pluginStoragePage(body);
  if (account.isEmpty()) {
    body->addWidget(
        label("Choose your account on the Player tab to manage your records."));
    return;
  }
  body->addWidget(label(app.live ? "Only this player’s records will change. "
                                   "Your HUD and plugin settings stay the same."
                                 : "These are test records for this player. "
                                   "Your live data stays the same."));

  // Keep each plugin's actions together, with the broadest reset last.
  auto section = [body](const QString &name) {
    separator(body);
    auto *line = row(body);
    auto *heading = label(name, "stepTitle");
    heading->setFixedWidth(186);
    heading->setMinimumHeight(35);
    line->addWidget(heading, 0, Qt::AlignTop);
    auto *actions = new QVBoxLayout;
    actions->setSpacing(7);
    line->addLayout(actions, 1);
    return actions;
  };
  auto addAction = [](QVBoxLayout *group, const QString &detail,
                      QPushButton *action) {
    auto *line = row(group);
    line->addWidget(label(detail), 1);
    action->setMinimumWidth(174);
    line->addWidget(action);
  };
  addAction(
      section("Encounter history"), "Forget past opponents. Keep your notes.",
      button(
          "Clear history", "clearHistory",
          [this, account] {
            ask("Clear encounter history for this player? Opponent notes will "
                "be kept.",
                [this, account] {
                  refresh(account == app.profile.api.player &&
                                  app.clearHistory()
                              ? "History cleared. Notes were kept."
                              : "Could not clear history.");
                });
          },
          "danger"));

  for (const auto &plugin : app.manager.active) {
    if (!plugin->error.isEmpty() || !plugin->consoleCommands.contains("reset"))
      continue;
    const auto command = plugin->commandName("reset");
    const auto title = plugin->title;
    const auto description = plugin->consoleCommands.value("reset");
    auto choices = plugin->complete("reset", {});
    choices.remove(""); // Console hints aren't reset actions.
    auto *group = section(title);
    auto args = choices.keys();
    if (args.isEmpty())
      args << QString();
    if (args.removeOne("all"))
      args << "all";
    for (const auto &arg : args) {
      const auto cmd = (command + " " + arg).trimmed();
      const auto detail = choices.value(arg, description);
      auto *reset = button(
          plugin->resetButton(arg), "reset-" + cmd,
          [this, cmd, title, detail, account] {
            ask(title + "   /   " + detail + "? This can’t be undone.",
                [this, cmd, account] {
                  if (app.profile.api.player != account)
                    return refresh("Player changed. Nothing was cleared.");
                  auto reply = app.manager.execute(cmd);
                  app.updatePluginCommands();
                  refresh(reply);
                });
          },
          "danger");
      addAction(group, detail + ".", reset);
    }
  }
}

void Settings::pluginStoragePage(QVBoxLayout *body) {
  body->addWidget(label(app.live ? "Clearing a plugin deletes its saved data "
                                   "for every player on this device."
                                 : "Clearing a plugin deletes test data for "
                                   "every player. Live records stay the same.",
                        "waiting"));
  body->addWidget(label("Player selection, encounter history, plugin settings "
                        "and HUD presets are kept."));
  separator(body);
  const auto plugins = app.manager.catalog();
  for (auto [id, info] : plugins.asKeyValueRange()) {
    const auto title = info.title.isEmpty() ? id : info.title;
    const bool empty = app.manager.storageFor(id).isEmpty();
    auto *line = row(body, title);
    line->addWidget(label(empty ? "No saved data" : "Saved data", "hint"));
    auto *clear = button(
        "Clear data", "clear-" + id,
        [this, id, title] {
          const auto scope = app.live ? " data" : " test data";
          ask("Delete " + title + scope +
                  " for all accounts? This can’t be undone.",
              [this, id, title] {
                auto error = app.manager.load(id, {}, true);
                refresh(error.isEmpty()
                            ? title + " data cleared for all accounts."
                            : error);
                raise();
              });
        },
        "danger");
    clear->setEnabled(!empty);
    line->addWidget(clear);
  }
}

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

#include "settingscontrols.h"

using namespace SettingsControls;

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
  fit();
  refresh();
  panelInput.open(
      tabs->findChild<QPushButton *>("page-" + QString::number(page)));
}

void Settings::fit() {
  auto size = app.hudSize();
  setFixedSize(QSize(936, 660).boundedTo(size));
  tabs->setStyleSheet(
      width() < 900 ? "QPushButton[kind=nav] {padding:12px 7px;}" : "");
  panelInput.place(
      size, {(size.width() - width()) / 2, (size.height() - height()) / 2});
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
  scroll->setVerticalScrollBarPolicy(
      page == PluginsPage ? Qt::ScrollBarAlwaysOn : Qt::ScrollBarAsNeeded);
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

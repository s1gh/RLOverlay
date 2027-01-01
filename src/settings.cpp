#include "settings.h"
#include "animationprofiles.h"
#include "overlay.h"
#include "shortcutrecorder.h"
#include "widgetpreview.h"
#include <QApplication>
#include <QButtonGroup>
#include <QFileInfo>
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

static constexpr int launcherInset = 10;

void Settings::applyStyle() {
  const auto &look = app.console.appearance();
  QColor background(look.theme->base);
  if (!desktop && !app.cli.isSet("updates"))
    background.setAlphaF(look.settingsOpacity / 100.);
  surface->setStyleSheet(look.theme
                             ->panelStyle(R"(
    #settings {background:%1;border:1px solid @border;border-radius:15px;}
    #desktopSurface {background:@base;}
    #status {color:@text;font-size:25px;font-weight:700;}
    #dashboard #section {color:@accent;}
    #dashboard #consoleKey {background:@base;padding:3px 10px;}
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
    #activePreset {background:@selected;border-color:@accent;}
    QPushButton[kind="removePreset"] {background:transparent;border-color:transparent;color:@error;padding:8px 6px;}
    QPushButton[kind="removePreset"]:hover {background:@hover;color:@text;border-color:@error;}
    #bingoSetup, #bingoResult {background:@surface;border:1px solid @border;border-radius:12px;}
    #bingoTotal, #bingoCount {font-size:20px;font-weight:700;color:@text;}
    #bingoTotal {color:@accent;}
    #bingoSize {font-size:12px;font-weight:700;letter-spacing:1px;color:@accent;}
    #bingoSetup QLineEdit {font-weight:700;letter-spacing:2px;}
    QPushButton[kind="bingoMode"] {padding:8px 4px;}
    QPushButton[kind="bingoMode"]:checked {border-color:@accent;background:@selected;color:@accent;}
    #updateSummary {font-size:22px;font-weight:700;color:@text;}
    #updateGroup {background:@surface;border:1px solid @border;border-radius:13px;}
    #updateName {color:@text;font-size:16px;font-weight:600;}
    #versionTag, #port {color:@text;background:@hover;border-radius:5px;padding:2px 7px;font-size:12px;font-weight:600;}
    #port {border:1px solid transparent;padding:4px 9px;}
    #port:hover, #port:focus {border-color:@accent;color:@accent;}
    #portEditor QLineEdit, #portEditor QPushButton {padding:4px 9px;font-size:13px;}
    #updateSuccess {color:@success;}
    #updateIssue {font-size:13px;color:@warning;}
    #pendingReleases {background:@surface;border:1px solid @border;border-radius:12px;}
    #availableReleases {background:@base;border:1px solid @border;border-radius:12px;}
    #releaseName {color:@text;font-size:18px;font-weight:700;}
    #releaseFrom {color:@muted;font-size:14px;}
    #releaseTo {color:@accent;font-size:14px;font-weight:600;}
    #updatesContent #updateGroup {background:transparent;border-radius:10px;}
    #updatesContent #updateName {font-size:15px;}
    #updatesContent QPushButton[kind="quiet"] {padding:6px 8px;}
    #updatesContent #showVersions:checked {background:transparent;border-color:transparent;}
    #updatesContent #showVersions:focus {border-color:@accent;}
    #updateGroup QPushButton[kind="quiet"] {padding:6px 8px;}
    #automaticUpdates {background:transparent;color:@muted;border:1px solid transparent;padding:5px 2px;}
    #automaticUpdates:hover {color:@text;}
    #automaticUpdates:focus {border-color:@accent;}
    #separator {background:@border;}
    #connected {color:@accent;font-weight:600;}
    #waiting {color:@warning;font-weight:600;}
    #setupTitle {font-size:28px;font-weight:700;color:@text;}
    #stepTitle {font-size:16px;font-weight:600;color:@text;}
    #stepDetail {color:@muted;}
    #stepNumber, #firstStep {background:@surface;color:@text;border-radius:14px;font-weight:700;}
    #firstStep {background:@accent;color:@base;}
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
    #pluginLibrary {background:@surface;border:1px solid @border;border-radius:12px;}
    #pluginLibrary QPushButton[kind="item"]:checked {background:@selected;border-color:@accent;}
    QPushButton[kind="libraryAction"] {background:transparent;border:1px solid transparent;color:@text;text-align:left;padding:7px 10px;}
    QPushButton[kind="libraryAction"]:hover {background:@hover;}
    QPushButton[kind="switch"] {color:@muted;background:transparent;border-color:transparent;padding:6px 4px;}
    QPushButton[kind="switch"]:checked {color:@accent;background:transparent;border-color:transparent;}
    QPushButton[kind="switch"]:hover {background:@hover;}
    QPushButton[kind="libraryAction"]:focus, QPushButton[kind="switch"]:focus {border-color:@accent;}
    QScrollBar:vertical {background:transparent;width:7px;margin:6px 0;}
    QScrollBar::handle:vertical {background:@border;border-radius:3px;min-height:22px;}
    QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {height:0;}
    QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {background:transparent;}
  )")
                             .arg(background.name(QColor::HexArgb)));
}

Settings::Settings(Overlay &session, QWidget *desktopOwner, QWidget *dashboard)
    : QWidget(desktopOwner ? desktopOwner : session.panelSurface.get()),
      app(session), desktop(desktopOwner != nullptr), home(dashboard) {
  const bool launcher = app.cli.isSet("updates");
  if (desktop)
    page = HomePage;
  else if (launcher)
    page = UpdatesPage;
  else if (app.live && app.profile.api.player.isEmpty())
    page = PlayerPage;
  setWindowTitle(launcher ? "RLOverlay Updates" : "RLOverlay Settings");
  auto *outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  surface = new QFrame;
  surface->setObjectName(desktop ? "desktopSurface" : "settings");
  outer->addWidget(surface);
  applyStyle();
  auto *box = new QVBoxLayout(surface);
  box->setContentsMargins(24, 16, 24, 16);
  box->setSpacing(0);
  auto *head = row(box);
  if (desktop) {
    auto *logo = label({});
    logo->setPixmap(windowIcon().pixmap({34, 34}, devicePixelRatioF()));
    head->addWidget(logo);
    head->addWidget(label("RLOverlay", "brand"));
    head->addWidget(label("v" + qApp->applicationVersion(), "versionTag"),
                    0, Qt::AlignVCenter);
    const auto dir = QCoreApplication::applicationDirPath();
    if (QFileInfo::exists(dir + "/CMakeCache.txt") ||
        QFileInfo::exists(dir + "/../CMakeCache.txt"))
      head->addWidget(label("Local build", "hint"));
    head->addStretch();
  } else {
    head->addWidget(label("❯❯", "mark"));
    head->addWidget(label("RLOverlay", "brand"));
    head->addWidget(
        label(launcher ? "  /  Updates" : "  /  Settings", "subtitle"));
    head->addStretch();
    if (!app.live)
      head->addWidget(label("TEST MODE", "section"));
    auto *closeButton = button("×", "closeSettings", [this] { done->click(); });
    closeButton->setAccessibleName("Close settings");
    closeButton->setStyleSheet("font-size:22px;padding:3px 9px;");
    head->addWidget(closeButton);
  }
  tabs = new QWidget;
  auto *nav = new QHBoxLayout(tabs);
  nav->setContentsMargins(0, 4, 0, 0);
  nav->setSpacing(4);
  auto *group = new QButtonGroup(tabs);
  QStringList names{"Plugins",    "HUD layout", "Shortcuts", "Player",
                    "Saved data", "Appearance", "Updates"};
  if (app.live)
    names[PlayerPage] = "Player setup";
  auto addTab = [&](const QString &name, Page i) {
    auto *tab = button(
        name, "page-" + QString::number(i),
        [this, i, group] {
          if (!commitChat()) {
            group->button(page)->setChecked(true);
            return;
          }
          allAccounts = false;
          page = i;
          if (desktop)
            group->button(i)->setFocus(Qt::MouseFocusReason);
          refresh();
          if (desktop && page == UpdatesPage && !app.updates.busy())
            app.updates.check();
        },
        "nav");
    tab->setCheckable(true);
    group->addButton(tab, i);
    tab->setChecked(i == page);
    nav->addWidget(tab);
  };
  if (desktop)
    addTab("Home", HomePage);
  for (int i = 0; i < names.size(); ++i)
    addTab(names[i], Page(i));
  if (launcher)
    tabs->hide();
  auto cycle = [group, launcher](int step) {
    if (launcher)
      return;
    const auto buttons = group->buttons();
    const int count = buttons.size();
    const int index = buttons.indexOf(group->checkedButton());
    auto *next = buttons[(index + step + count) % count];
    next->setFocus();
    next->click();
  };
  new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Tab), tabs,
                [cycle] { cycle(1); });
  new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab), tabs,
                [cycle] { cycle(-1); });
  nav->addStretch();
  box->addWidget(tabs);
  updatesChanged();
  if (launcher)
    box->addSpacing(12);
  separator(box);
  if (launcher)
    box->addSpacing(launcherInset);
  if (desktop)
    box->addWidget(home, 1);
  scroll = new QScrollArea;
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setWidgetResizable(true);
  connect(scroll->verticalScrollBar(), &QScrollBar::rangeChanged, this,
          [this](int, int maximum) {
            if (page != UpdatesPage || !scroll->widget())
              return;
            auto *body = scroll->widget()->layout();
            auto margins = body->contentsMargins();
            margins.setRight(maximum > 0 ? 16 : 0);
            body->setContentsMargins(margins);
          });
  box->addWidget(scroll, 1);
  if (launcher)
    box->addSpacing(launcherInset);
  auto *footer = new QWidget;
  footer->setObjectName("pageFooter");
  auto *bottom = new QVBoxLayout(footer);
  bottom->setContentsMargins(0, 0, 0, 0);
  bottom->setSpacing(0);
  separator(bottom);
  auto *foot = row(bottom);
  box->addWidget(footer);
  foot->setContentsMargins(0, 14, 0, 0);
  autoCheck = automaticUpdatesButton();
  foot->addWidget(autoCheck);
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
      desktop ? "Home" : launcher ? "Close" : "Done", "done",
      [this] {
        if (desktop)
          return openHome();
        if (commitChat())
          hide();
      },
      launcher ? "" : "primary");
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

void Settings::openHome() {
  if (desktop && page != HomePage)
    tabs->findChild<QPushButton *>("page-" + QString::number(HomePage))->click();
}

void Settings::openPlugins() {
  tabs->findChild<QPushButton *>("page-" + QString::number(PluginsPage))->click();
}

void Settings::openLayout() {
  tabs->findChild<QPushButton *>("page-" + QString::number(LayoutPage))
      ->click();
}

void Settings::openShortcuts() {
  tabs->findChild<QPushButton *>("page-" + QString::number(KeysPage))->click();
}

void Settings::openUpdates() {
  tabs->findChild<QPushButton *>("page-" + QString::number(UpdatesPage))->click();
  if (!desktop && page == UpdatesPage && !app.updates.busy())
    app.updates.check();
}

void Settings::openPlayerSetup() {
  if (auto *tab =
          tabs->findChild<QPushButton *>("page-" + QString::number(PlayerPage)))
    tab->click();
}

void Settings::open() {
  // The desktop launcher and in-game panel share appearance settings.
  if (app.launcher)
    applyStyle();
  allAccounts = false;
  editingVisibility = false;
  waitingForPlayer = false;
  playerNotice.reset();
  fit();
  refresh();
  if (desktop)
    return;
  panelInput.open(
      app.cli.isSet("updates")
          ? done
          : tabs->findChild<QPushButton *>("page-" + QString::number(page)));
}

void Settings::fit() {
  if (desktop)
    return;
  auto size = app.hudSize();
  setFixedSize(preferredSize.boundedTo(size));
  tabs->setStyleSheet(width() < 900
                          ? "QPushButton[kind=nav] {padding:12px 5px;}"
                          : "QPushButton[kind=nav] {padding:12px 10px;}");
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

void Settings::resizeEvent(QResizeEvent *) {
  if (page == LayoutPage && scroll->widget()) {
    if (auto *map = scroll->widget()->findChild<QWidget *>("presetMap"))
      map->setFixedHeight(presetMapHeight());
  }
  if (desktop)
    tabs->setStyleSheet(width() < 900
                            ? "QPushButton[kind=nav] {padding:12px 4px;}"
                            : "QPushButton[kind=nav] {padding:12px 10px;}");
}

void Settings::showEvent(QShowEvent *) {
  if (desktop && page != HomePage && !scroll->widget())
    refresh();
}

void Settings::hideEvent(QHideEvent *) {
  if (app.cli.isSet("updates"))
    QCoreApplication::quit();
  pending = {};
  clearPage();
}

void Settings::clearPage() {
  if (bingoUpdate && desktop)
    done->setStyleSheet({});
  bingoUpdate = {};
  refreshPlayer = {};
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
  if (page == HomePage)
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
  const bool showChecks = page == UpdatesPage && !asking && question.isEmpty();
  autoCheck->setVisible(showChecks);
  const auto hint = showChecks ? ""
                    : shared   ? "Changes here also apply during live play."
                    : desktop  ? "Ctrl+Tab   Switch page       Esc   Home"
                               : "Ctrl+Tab   Switch page       Esc   Close";
  message->setText(question.isEmpty() ? hint : question);
  if (asking)
    cancel->setFocus();
}

void Settings::refresh(const QString &notice) {
  ask(notice, {});
  backToGame->hide();
  QString focusName;
  if (focusWidget() && scroll->isAncestorOf(focusWidget()))
    focusName = focusWidget()->objectName();
  clearPage();
  if (desktop) {
    const bool atHome = page == HomePage;
    home->setVisible(atHome);
    scroll->setVisible(!atHome);
    done->parentWidget()->setVisible(!atHome);
    if (atHome)
      return;
  }
  // Keep the preview width stable as plugin options change the scroll range.
  scroll->setVerticalScrollBarPolicy(
      page == PluginsPage ? Qt::ScrollBarAlwaysOn : Qt::ScrollBarAsNeeded);
  auto *content = new QWidget;
  auto *body = new QVBoxLayout(content);
  const int inset = height() < 630 ? 12 : 20;
  const bool launcher = app.cli.isSet("updates");
  if (page == UpdatesPage) {
    // The launcher keeps half the gap outside the scrolling content.
    const int gap = launcher ? launcherInset : 20;
    body->setContentsMargins(0, gap, 0, gap);
  } else
    body->setContentsMargins(2, inset, 20, inset);
  body->setSpacing(12);
  switch (page) {
  case HomePage:
    return;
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
  case UpdatesPage:
    updatesPage(body);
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
    ask("Restore the default theme and all opacity settings?", [this] {
      app.console.setAppearance({});
      applyStyle();
      for (auto &plugin : app.manager.active)
        plugin->setHudOpacity(app.console.appearance().widgetOpacity);
      refresh();
    });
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

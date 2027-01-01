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
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QSlider>
#include <QVBoxLayout>
#include <algorithm>

#include "settingscontrols.h"

using namespace SettingsControls;

static constexpr int launcherInset = 10;

// The console and settings can share a full-screen window. Resize only the
// centered panel, moving each edge by the drag distance.
class Settings::ResizeGrip final : public QWidget {
  Settings &panel;
  QPoint origin;
  QSize initial;

public:
  explicit ResizeGrip(Settings &owner) : QWidget(owner.surface), panel(owner) {
    setObjectName("settingsGrip");
    setFixedSize(24, 24);
    setCursor(Qt::SizeFDiagCursor);
    setAccessibleName("Resize settings");
    setToolTip("Drag to resize. Double-click to restore the default size.");
  }

  QSettings preferences() const {
    return QSettings(panel.app.configDir + "/console.ini", QSettings::IniFormat);
  }

private:
  void paintEvent(QPaintEvent *) override {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(palette().windowText().color(), 2, Qt::SolidLine,
                        Qt::RoundCap));
    for (int i : {6, 11})
      painter.drawLine(i, 17, 17, i);
  }

  void mousePressEvent(QMouseEvent *event) override {
    if (event->button() == Qt::LeftButton) {
      origin = event->globalPosition().toPoint();
      initial = panel.size();
    }
  }

  void mouseMoveEvent(QMouseEvent *event) override {
    if (initial.isValid() && event->buttons().testFlag(Qt::LeftButton)) {
      const auto delta = event->globalPosition().toPoint() - origin;
      panel.fitPanel(initial + QSize(delta.x(), delta.y()) * 2);
    }
  }

  void mouseReleaseEvent(QMouseEvent *event) override {
    if (event->button() != Qt::LeftButton || !initial.isValid())
      return;
    if (initial != panel.size())
      preferences().setValue("settingsSize", panel.size());
    initial = {};
  }

  void mouseDoubleClickEvent(QMouseEvent *event) override {
    if (event->button() == Qt::LeftButton) {
      initial = {};
      preferences().remove("settingsSize");
      panel.fitPanel(preferredSize);
    }
  }

  void hideEvent(QHideEvent *) override { initial = {}; }
};

void Settings::applyStyle() {
  const auto &look = app.console.appearance();
  QColor background(look.theme->base);
  if (!desktop && !app.cli.isSet("updates"))
    background.setAlphaF(look.settingsOpacity / 100.);
  auto style = look.theme->panelStyle(R"(
    #settings {background:%1;border:1px solid @border;border-radius:15px;}
    #desktopSurface {background:@base;}
    #dashboard #section {color:@accent;}
    QWidget {background:transparent;color:@text;font-size:14px;}
    #settingsGrip {color:@muted;}
    #settingsGrip:hover {color:@accent;}
    QLabel {color:@muted;}
    #playerBadge {background:@hover;border-radius:10px;}
    #playerName {font-size:17px;font-weight:700;color:@text;}
    #brand, #title {font-size:21px;font-weight:700;color:@text;}
    #mark {color:@accent;font-size:21px;font-weight:800;}
    #section {font-weight:600;font-size:12px;letter-spacing:1px;color:@muted;}
    #rowTitle {font-weight:600;color:@text;}
    #preset, #activePreset {background:@surface;border:1px solid @border;border-radius:9px;}
    #activePreset {background:@selected;border-color:@accent;}
    QPushButton[kind="removePreset"] {background:transparent;border-color:transparent;color:@error;padding:8px 6px;}
    QPushButton[kind="removePreset"]:hover {background:@hover;color:@text;border-color:@error;}
    #overviewPanel, #bingoResult {background:@surface;border:1px solid @border;border-radius:12px;}
    #bingoGame {font-size:21px;font-weight:700;color:@text;}
    #bingoWins {font-size:18px;font-weight:700;color:@text;}
    #bingoLobby, #bingoInfo {background:@base;border:1px solid @border;border-radius:12px;}
    #bingoRoomName {font-size:23px;font-weight:700;color:@text;}
    #bingoSeat {background:@surface;border:1px solid @border;border-radius:9px;}
    #bingoSeat[seat="self"] {background:@selected;border-color:@accent;}
    #bingoSeat[seat="open"] {background:transparent;border:1px dashed @border;}
    #bingoSeat[seat="offline"] {border-color:@warning;}
    #bingoInitial {background:@hover;color:@text;font-size:17px;font-weight:700;border-radius:17px;}
    #bingoSeat[seat="self"] #bingoInitial {background:@accent;color:@base;}
    #bingoSeat[seat="open"] #rowTitle {color:@muted;}
    #bingoSeat[seat="offline"] #hint {color:@warning;}
    #bingoTotal, #bingoCount {font-size:20px;font-weight:700;color:@text;}
    #bingoTotal {color:@accent;}
    #overviewEyebrow {font-size:12px;font-weight:700;letter-spacing:1px;color:@accent;}
    #bingoCode {font-weight:700;letter-spacing:2px;}
    QPushButton[kind="overviewChoice"] {padding:8px 4px;}
    #overviewPanel QPushButton[kind="overviewChoice"]:!checked:!hover {background:@base;}
    QPushButton[kind="overviewChoice"]:checked {border-color:@accent;background:@selected;color:@accent;}
    QPushButton[kind="motionProfile"] {font-size:13px;padding:6px 1px;}
    QPushButton[kind="motionProfile"]:checked {border-color:@accent;}
    #updateSummary {font-size:22px;font-weight:700;color:@text;}
    #versionTag, #port {color:@text;background:@hover;border-radius:5px;padding:2px 7px;font-size:12px;font-weight:600;}
    #port {border:1px solid transparent;padding:4px 9px;}
    #port:hover, #port:focus {border-color:@accent;color:@accent;}
    #portEditor QLineEdit, #portEditor QPushButton {padding:4px 9px;font-size:13px;}
    #updateSuccess {color:@success;}
    #updateIssue {font-size:13px;color:@warning;}
    #availableReleases {background:@base;border:1px solid @border;border-radius:12px;}
    #releaseInspector {background:@surface;border:1px solid @border;border-radius:12px;}
    #releaseStatus {color:@muted;font-size:13px;}
    #releaseStatus[tone="connected"] {color:@accent;}
    #releaseStatus[tone="waiting"] {color:@warning;}
    #releaseHeading {color:@text;font-size:22px;font-weight:700;}
    #installedHeading {color:@text;font-size:17px;font-weight:600;}
    #updatesContent QPushButton[kind="releaseRow"] {background:transparent;border:0;border-bottom:1px solid @border;border-left:3px solid transparent;border-radius:0;padding:0;}
    #updatesContent QPushButton[kind="releaseRow"]:hover {background:@surface;}
    #updatesContent QPushButton[kind="releaseRow"]:checked {background:@selected;border-left-color:@accent;}
    #updatesContent QPushButton[kind="releaseRow"]:focus {border-bottom-color:@accent;}
    #releaseName {color:@text;font-size:18px;font-weight:700;}
    #updatesContent QPushButton[kind="quiet"] {padding:6px 8px;}
    #automaticUpdates {background:transparent;color:@muted;border:1px solid transparent;padding:5px 2px;}
    #automaticUpdates:hover {color:@text;}
    #automaticUpdates:focus {border-color:@accent;}
    #separator, #setupDivider {background:@border;}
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
    #pluginInspector {background:@surface;border:1px solid @border;border-radius:14px;}
    #pluginLibrary QPushButton[kind="item"] {border-radius:0;border-bottom:1px solid @border;padding:0;}
    #pluginLibrary QPushButton[kind="item"]:checked {background:@selected;border-left:3px solid @accent;}
    #pluginLibrary QPushButton[kind="item"]:focus {border-color:@accent;}
    #pluginName {font-size:22px;font-weight:700;color:@text;}
    #overviewHeading {font-size:19px;font-weight:700;color:@text;}
    #pluginAbout {font-size:14px;color:@muted;}
    #pluginDescription {color:@muted;font-size:13px;}
    #pluginSummary {background:@base;border:1px solid @border;border-radius:9px;}
    #pluginInspector QPushButton[kind="pluginTab"] {border-radius:0;padding:7px 5px;}
    #pluginInspector QPushButton[kind="pluginTab"]:checked {background:transparent;border-color:transparent;border-bottom:2px solid @accent;}
    #pluginInspector QPushButton[kind="pluginTab"]:focus {border-color:@accent;}
    QPushButton[kind="libraryAction"] {background:@surface;color:@text;padding:7px 10px;}
    #installPlugin {color:@accent;}
    QPushButton[kind="libraryAction"]:hover {background:@hover;}
    QPushButton[kind="switch"] {color:@muted;background:transparent;border-color:transparent;padding:6px 4px;}
    QPushButton[kind="switch"]:checked {color:@accent;background:transparent;border-color:transparent;}
    QPushButton[kind="switch"]:hover {background:@hover;}
    QPushButton[kind="libraryAction"]:focus, QPushButton[kind="switch"]:focus {border-color:@accent;}
    QScrollBar:vertical {background:transparent;width:7px;margin:6px 0;}
    QScrollBar::handle:vertical {background:@border;border-radius:3px;min-height:22px;}
    QScrollBar::handle:vertical:disabled {background:transparent;}
    QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {height:0;}
    QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {background:transparent;}
  )")
                   .arg(background.name(QColor::HexArgb));
  if (desktop && spacious)
    style += R"(
      #pluginLibrary #rowTitle, #updateGroup #rowTitle, #releaseInspector #hint, #shortcutSummary {font-size:16px;}
      #releaseHeading, #bingoRoomName {font-size:26px;}
      #bingoLobby #rowTitle {font-size:16px;}
      #bingoLobby #hint {font-size:14px;}
      #installedHeading {font-size:19px;}
      #waitingTitle {font-size:28px;}
      #waitingText {font-size:17px;}
      #formSplit QLabel, #formSplit QPushButton, #formSplit QLineEdit {font-size:16px;}
      #formSplit #stepTitle {font-size:19px;}
      #formSplit #hint {font-size:14px;}
      #formSplit QPushButton, #formSplit QLineEdit {padding:12px 14px;}
      #pluginDescription {font-size:14px;}
      #brand, #title, #updateSummary {font-size:26px;}
      #stepTitle {font-size:19px;}
      QPushButton[kind="nav"] {font-size:16px;}
    )";
  surface->setStyleSheet(style);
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
            if (page == PluginsPage || !scroll->widget())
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
  if (!desktop && !launcher)
    grip = new ResizeGrip(*this);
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
  if (keepBingoSetup())
    resizePluginPage(scroll->widget());
  else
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
  if (!grip)
    return fitPanel({1080, 760});
  const auto saved = grip->preferences().value("settingsSize").toSize();
  fitPanel(saved.isEmpty() ? preferredSize : saved);
}

void Settings::fitPanel(QSize requested) {
  const auto size = app.hudSize();
  const auto next = requested.expandedTo({960, 660}).boundedTo(size);
  if (tabs->styleSheet().isEmpty() || (width() < 900) != (next.width() < 900))
    tabs->setStyleSheet(next.width() < 900
                            ? "QPushButton[kind=nav] {padding:12px 5px;}"
                            : "QPushButton[kind=nav] {padding:12px 10px;}");
  setFixedSize(next);
  // Moving the panel to another output can temporarily unmap its window.
  QScopedValueRollback moving(suspending, true);
  panelInput.place(
      size, {(size.width() - width()) / 2, (size.height() - height()) / 2});
}

void Settings::suspend() {
  QScopedValueRollback temporary(suspending, true);
  hide();
}

void Settings::releaseInput() {
  panelInput.release();
  if (maskBingo)
    maskBingo();
  if (pending)
    cancel->click();
  if (auto *recorder = dynamic_cast<ShortcutRecorder *>(focusWidget());
      recorder && recorder->isChecked())
    recorder->finish();
}

void Settings::resizeEvent(QResizeEvent *) {
  if (grip)
    grip->move(width() - grip->width(), height() - grip->height());
  if (auto *content = scroll->widget()) {
    if (page == PluginsPage)
      resizePluginPage(content);
    if (page == PlayerPage)
      arrangeSetup(content);
  }
  if (desktop) {
    const bool large = width() >= 1440 && height() >= 900;
    if (spacious != large) {
      spacious = large;
      applyStyle();
    }
    const int x = qBound(24, width() / 36, 80);
    const int y = qBound(16, height() / 40, 40);
    surface->layout()->setContentsMargins(x, y, x, y);
    if (scroll->widget()) {
      auto *layout = scroll->widget()->layout();
      layout->setSpacing(spacious ? 20 : page == KeysPage ? 10 : 12);
      if (auto *pitch = scroll->widget()->findChild<QLabel *>("playerField")) {
        const int w = qMin(740, width() * 40 / 100);
        if (w != pitch->width()) {
          pitch->setFixedWidth(w);
          pitch->setPixmap(
              QIcon(":/assets/player-field.svg").pixmap(w, w * 230 / 360));
        }
      }
      if (auto *fields =
              scroll->widget()->findChild<QVBoxLayout *>("editorFields"))
        fields->setSpacing(spacious ? 20 : 12);
    }
  }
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
  // Keep the draft in its controls only until the user closes the panel.
  if (suspending && keepBingoSetup())
    return;
  clearPage();
}

bool Settings::keepBingoSetup() const {
  return !desktop && bingoUpdate && !app.bingo.active() &&
         app.manager.find(selected);
}

void Settings::clearPage() {
  if (bingoUpdate && desktop)
    done->setStyleSheet({});
  bingoUpdate = {};
  maskBingo = {};
  refreshPlayer = {};
  switchingAccount = false;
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
    body->setContentsMargins(0, inset, page == PluginsPage ? 10 : 0, inset);
  body->setSpacing(spacious ? 20 : 12);
  switch (page) {
  case HomePage:
    return;
  case PluginsPage:
    pluginPage(body);
    resizePluginPage(content);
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
  if (page != PlayerPage || app.profile.api.player.isEmpty())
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

namespace {
class AppearancePreview final : public QWidget {
  Appearance look;
  const QPixmap art{":/assets/night-match.png"};

public:
  explicit AppearancePreview(const Appearance &appearance) : look(appearance) {
    setObjectName("appearancePreview");
    setAccessibleName("Theme and opacity preview");
  }
  void setLook(const Appearance &next) {
    look = next;
    update();
  }
  void paintEvent(QPaintEvent *) override {
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    QPainterPath mask;
    mask.addRoundedRect(rect(), 14, 14);
    p.setClipPath(mask);
    auto crop = size().scaled(art.size(), Qt::KeepAspectRatio);
    p.drawPixmap(
        rect(), art,
        QRect(art.width() - crop.width(), 0, crop.width(), crop.height()));
    const auto &t = *look.theme;
    const int u = qBound(14, width() / 38, 26);
    auto text = [&](QRect box, const QString &value, QString color, int px,
                    int flags = Qt::AlignLeft) {
      auto f = font();
      f.setPixelSize(px);
      f.setWeight(QFont::DemiBold);
      p.setFont(f);
      p.setPen(QColor(color));
      p.drawText(box, flags | Qt::AlignVCenter, value);
    };
    auto card = [&](QRect box, QString color, double opacity) {
      QColor bg(color);
      bg.setAlphaF(opacity);
      p.setBrush(bg);
      p.setPen(QColor(t.border));
      p.drawRoundedRect(box, 8, 8);
    };
    const int x = u * 2;
    text({x, u, width(), u * 2}, "PREVIEW", "#ffffff", u - 2);
    QRect settings(x, 4 * u, width() * 53 / 100, 6 * u);
    card(settings, t.base, look.settingsOpacity / 100.);
    text(settings.adjusted(u, 0, 0, -3 * u), t.name, t.text, u + 3);
    text(settings.adjusted(u, 2 * u, 0, 0), "●   Settings background", t.accent,
         u);
    QRect console(x, height() - 6 * u, width() - 2 * x, 4 * u);
    card(console, t.base, look.consoleOpacity);
    text(console.adjusted(u, 0, 0, 0), "›   RLOverlay console", t.text, u);
    p.setOpacity(look.widgetOpacity / 100.);
    QRect score(width() - x - 10 * u, height() - 10 * u, 10 * u, 3 * u);
    card(score, "#081729", 1);
    text(score, "2     1:42     1", "#ffffff", u + 4, Qt::AlignCenter);
  }
};
} // namespace

void Settings::appearancePage(QVBoxLayout *body) {
  auto *preview = new AppearancePreview(app.console.appearance());
  body = editorWithPreview(body, preview);
  auto *heading = row(body);
  heading->addWidget(label("Color theme", "stepTitle"), 1);
  heading->addWidget(button("Restore defaults", "resetAppearance", [this] {
    ask("Restore the default theme and all opacity settings?", [this] {
      app.console.setAppearance({});
      applyStyle();
      for (auto &plugin : app.manager.active)
        plugin->setHudOpacity(app.console.appearance().widgetOpacity);
      refresh();
    });
  }));

  auto *choices = row(body);
  auto *group = new QButtonGroup(body);
  const auto &look = app.console.appearance();
  for (const auto &theme : themes) {
    auto *choice =
        button(theme.name, "theme-" + theme.id, [this, preview, &theme] {
          auto next = app.console.appearance();
          next.theme = &theme;
          preview->setLook(next);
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
  body->addWidget(label("Opacity", "stepTitle"));
  auto slider = [this, body, preview](QString title, QString id, int value,
                                      int minimum, auto apply) {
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
    auto show = [this, preview, id](int v) {
      auto next = app.console.appearance();
      if (id == "consoleOpacity")
        next.consoleOpacity = v / 100.;
      else if (id == "settingsOpacity")
        next.settingsOpacity = v;
      else
        next.widgetOpacity = v;
      preview->setLook(next);
    };
    connect(control, &QSlider::sliderMoved, preview, show);
    connect(control, &QSlider::valueChanged, preview, show);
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

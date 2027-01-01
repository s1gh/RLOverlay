#include "launcher.h"
#include "animationprofiles.h"
#include "overlay.h"
#include "settingscontrols.h"
#include <QApplication>
#include <QCloseEvent>
#include <QGridLayout>
#include <QLocalSocket>
#include <QPainter>
#include <QProcess>
#include <QRegularExpression>
#include <QScreen>
#include <QShortcut>
#include <QStandardPaths>
#include <QTimeLine>
#ifdef Q_OS_WIN
#include <windows.h>

#include <dwmapi.h>
#endif

using namespace SettingsControls;

Launcher::Launcher(Overlay &session) : app(session) {
  setWindowTitle("RLOverlay");
  setObjectName("launcher");
  setProperty("desktopWindow", true);
  setWindowFlags(Qt::Window | Qt::WindowMinMaxButtonsHint |
                 Qt::WindowCloseButtonHint);
  auto *box = new QVBoxLayout(this);
  box->setContentsMargins(0, 0, 0, 0);
  options = new Settings(session, this, dashboard());
  box->addWidget(options);
  const auto available = screen()->availableGeometry().size() - QSize(20, 50);
  const auto initialSize = QSize(1280, 800).boundedTo(available);
  setMinimumSize(initialSize);
  resize(initialSize);

  tray.setIcon(windowIcon());
  tray.setContextMenu(&menu);
  menu.addAction("Open RLOverlay", this, &Launcher::restore);
  menu.addAction("Plugins", this, [this] {
    restore();
    options->openPlugins();
  });
  menu.addAction("Updates", this, [this] {
    restore();
    options->openUpdates();
  });
  menu.addSeparator();
  menu.addAction("Exit RLOverlay", qApp, &QCoreApplication::quit);
  connect(&tray, &QSystemTrayIcon::activated, this,
          [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger ||
                reason == QSystemTrayIcon::DoubleClick)
              restore();
          });
  connect(&refresh, &QTimer::timeout, this, &Launcher::refreshStatus);
  connect(&instance, &QLocalServer::newConnection, this, [this] {
    while (auto *peer = instance.nextPendingConnection())
      peer->deleteLater();
    if (auto *dialog = qApp->activeModalWidget()) {
      dialog->raise();
      dialog->activateWindow();
    } else
      restore();
  });
  refresh.setInterval(1000);
  applyTheme();
}

namespace {
class NightMatch final : public QWidget {
  const QPixmap art{":/assets/night-match.png"};

  void paintEvent(QPaintEvent *) override {
    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.fillRect(rect(), QColor("#02132e"));
    if (art.isNull())
      return;

    // Keep the ball round and the grass on the bottom edge. At unusually
    // wide aspect ratios extend the night sky behind the status instead.
    const int w = qMin(width(), qRound(height() * 3.35));
    const int h = w * art.height() / art.width();
    const int x = width() - w;
    p.drawPixmap(QRect(x, height() - h, w, h), art);
    QLinearGradient shade(0, 0, width() * .68, 0);
    shade.setColorAt(0, QColor(2, 15, 37, 182));
    shade.setColorAt(.62, QColor(2, 15, 37, 102));
    shade.setColorAt(1, Qt::transparent);
    p.fillRect(rect(), shade);
    if (x > 0) {
      QLinearGradient fade(x, 0, x + w / 5, 0);
      fade.setColorAt(0, QColor("#02132e"));
      fade.setColorAt(1, Qt::transparent);
      p.fillRect(QRect(0, 0, x + w / 5, height()), fade);
    }
  }
};

class Dashboard final : public QWidget {
  void resizeEvent(QResizeEvent *) override {
    const int unit = qBound(14, qMin(width() / 86, height() / 42), 24);
    const int gutter = qMax(14, width() / 36);
    auto *banner = findChild<QWidget *>("connection");
    banner->layout()->setContentsMargins(gutter, unit, gutter, unit);
    auto *deck = findChild<QWidget *>("homeDeck");
    deck->layout()->setContentsMargins(gutter, unit, gutter, unit);
    deck->layout()->setSpacing(gutter);
    deck->findChild<QGridLayout *>("hudMetrics")
        ->setHorizontalSpacing(qMax(10, gutter / 2));
    const auto style = QString(R"(
      #dashboard QLabel, #dashboard QPushButton {font-size:%1px;}
      #dashboard #status {font-size:%2px;color:white;font-weight:700;}
      #dashboard #homeDetail {color:#d6e5fa;}
      #dashboard #stepTitle {font-size:%3px;}
      #dashboard #rowTitle, #dashboard #editLayout {font-size:%4px;font-weight:700;}
      #dashboard #editLayout {padding:0;text-align:left;}
      #dashboard #consoleKey {font-size:%1px;padding:3px 10px;}
      #dashboard #portEditor QPushButton, #dashboard #portEditor QLabel {font-size:13px;}
    )")
                           .arg(unit)
                           .arg(unit * 2 + 1)
                           .arg(qRound(unit * 1.42))
                           .arg(qRound(unit * 1.18));
    if (style != styleSheet())
      setStyleSheet(style);
  }
};

QWidget *divider() {
  auto *line = new QWidget;
  line->setObjectName("separator");
  line->setFixedWidth(1);
  return line;
}
} // namespace

class Launcher::ConnectionDot final : public QWidget {
  QTimeLine animation{2000, this};
  QColor color;
  bool pulsing = false;

  void sync() {
    if (!pulsing || !isVisible() || window()->isMinimized())
      animation.stop();
    else if (animation.state() != QTimeLine::Running)
      animation.start();
  }

  void showEvent(QShowEvent *) override { sync(); }
  void hideEvent(QHideEvent *) override { animation.stop(); }

  void paintEvent(QPaintEvent *) override {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    const auto phase = animation.currentValue();
    const auto radius = pulsing ? 5.5 + 2.5 * phase : 8.0;
    QColor halo = color;
    halo.setAlphaF(pulsing ? 0.08 + 0.20 * phase : 0.17);
    painter.setBrush(halo);
    painter.drawEllipse(QPointF(8, 8), radius, radius);
    painter.setBrush(color);
    painter.drawEllipse(QPointF(8, 8), 4.5, 4.5);
  }

public:
  ConnectionDot() {
    setObjectName("connectionDot");
    setFixedSize(16, 16);
    animation.setLoopCount(0);
    animation.setUpdateInterval(50);
    animation.setEasingCurve(QEasingCurve::SineCurve);
    connect(&animation, &QTimeLine::valueChanged, this, [this] { update(); });
  }

  void setState(const QColor &tint, bool active) {
    color = tint;
    pulsing = active;
    sync();
    update();
  }
};

void Launcher::addPortEditor(QHBoxLayout *line) {
  port = button({}, "port", {});
  port->setCheckable(true);
  port->setToolTip("Edit the Stats API WebPort");
  line->addWidget(port);
  auto *editor = new QWidget;
  editor->setObjectName("portEditor");
  auto *controls = new QHBoxLayout(editor);
  controls->setContentsMargins(0, 0, 0, 0);
  controls->setSpacing(6);
  auto *input = new QLineEdit;
  input->setObjectName("homePort");
  input->setAccessibleName("Stats API WebPort");
  input->setInputMethodHints(Qt::ImhDigitsOnly);
  input->setFixedWidth(86);
  controls->addWidget(label("Port", "hint"));
  controls->addWidget(input);
  auto *save = button("Save", "savePort", {}, "primary");
  controls->addWidget(save);
  auto cancel = [this] {
    port->setChecked(false);
    port->setFocus();
  };
  controls->addWidget(button("Cancel", "cancelPort", cancel, "quiet"));
  line->addWidget(editor);
  editor->hide();
  new QShortcut(QKeySequence(Qt::Key_Escape), editor, cancel);
  auto validate = [this, input, save] {
    static const QRegularExpression digits("^[0-9]{1,5}$");
    const int number = input->text().toInt();
    const bool valid = digits.match(input->text()).hasMatch() &&
                       number >= 1 && number <= 65535;
    save->setEnabled(valid);
    detail->setText(valid ? "Match WebPort in Rocket League. Only RLOverlay will change."
                          : "Enter a port from 1 to 65535.");
  };
  connect(input, &QLineEdit::textChanged, this, validate);
  connect(port, &QPushButton::toggled, this, [=, this](bool editing) {
    port->setVisible(!editing);
    editor->setVisible(editing);
    if (editing) {
      input->setText(QString::number(app.connection.port));
      validate();
      input->setFocus();
      input->selectAll();
    } else {
      refreshStatus();
    }
  });
  connect(input, &QLineEdit::returnPressed, save, &QPushButton::click);
  connect(save, &QPushButton::clicked, this, [this, input, cancel] {
    auto &connection = app.connection;
    if (!GameSetup::save(app.configDir + "/game.json", connection,
                         connection.path, input->text().toInt())) {
      detail->setText("Could not save the port. Check your settings folder.");
      return;
    }
    app.feed.setPort(connection.port);
    cancel();
  });
  card->installEventFilter(this);
}

bool Launcher::eventFilter(QObject *object, QEvent *event) {
  // A draft must not outlive the page and overwrite a change in Player setup.
  if (object == card && event->type() == QEvent::Hide)
    port->setChecked(false);
  return QWidget::eventFilter(object, event);
}

QWidget *Launcher::dashboard() {
  auto *home = new Dashboard;
  home->setObjectName("dashboard");
  auto *box = new QVBoxLayout(home);
  box->setContentsMargins(0, 0, 0, 0);
  box->setSpacing(0);

  card = new NightMatch;
  card->setObjectName("connection");
  auto *hero = new QHBoxLayout(card);
  auto *content = new QVBoxLayout;
  hero->addLayout(content, 2);
  hero->addStretch(1);
  content->setSpacing(6);
  auto *line = row(content);
  pulse = new ConnectionDot;
  line->addWidget(pulse);
  line->addWidget(label("Stats API", "section"));
  addPortEditor(line);
  line->addStretch();
  status = label({}, "status");
  content->addWidget(status);
  detail = label({}, "homeDetail");
  content->addWidget(detail);
  content->addStretch();
  box->addWidget(card, 2);

  auto *deck = new QWidget;
  deck->setObjectName("homeDeck");
  box->addWidget(deck, 1);
  auto *columns = new QHBoxLayout(deck);
  auto section = [columns](const QString &title, QPushButton *action) {
    auto *column = new QVBoxLayout;
    columns->addLayout(column, 1);
    column->setSpacing(6);
    auto *heading = row(column);
    heading->addWidget(label(title, "stepTitle"), 1);
    heading->addWidget(action);
    return column;
  };
  auto *overview =
      section("Active HUD", button(
                                "Manage plugins", "settingsButton",
                                [this] { options->openPlugins(); }, "quiet"));
  auto *metrics = new QGridLayout;
  overview->addLayout(metrics, 1);
  metrics->setObjectName("hudMetrics");
  metrics->setVerticalSpacing(6);
  metrics->setRowStretch(0, 1);
  metrics->setRowStretch(3, 1);
  auto metric = [metrics](int index, const QString &caption, QWidget *value) {
    if (index)
      metrics->addWidget(divider(), 1, index - 1, 2, 1);
    metrics->setColumnStretch(index, index == 4 ? 4 : 3);
    auto *heading = label(caption);
    heading->setAlignment(Qt::AlignBottom | Qt::AlignLeft);
    metrics->addWidget(heading, 1, index);
    metrics->addWidget(value, 2, index);
  };
  plugins = label({}, "rowTitle");
  plugins->setWordWrap(false);
  metric(0, "Widgets", plugins);
  preset = button({}, "editLayout", [this] { options->openLayout(); }, "quiet");
  preset->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  metric(2, "Layout", preset);
  profile = label({}, "rowTitle");
  profile->setWordWrap(false);
  metric(4, "Animation profile", profile);

  columns->addWidget(divider());
  auto *bindings = section("In-game shortcuts",
                           button(
                               "Edit shortcuts", "editShortcuts",
                               [this] { options->openShortcuts(); }, "quiet"));
  const QStringList names{"Console", "Toggle HUD", "Edit HUD"};
  for (int i = 0; i < 3; ++i) {
    if (i)
      separator(bindings);
    auto *binding = row(bindings);
    bindings->setStretch(bindings->count() - 1, 1);
    binding->addWidget(label(names[i]), 1);
    keys[i] = label({}, "consoleKey");
    keys[i]->setWordWrap(false);
    keys[i]->setAlignment(Qt::AlignCenter);
    keys[i]->setMinimumWidth(44);
    binding->addWidget(keys[i], 0, Qt::AlignVCenter);
  }

  separator(box);
  auto *foot = row(box);
  foot->setContentsMargins(0, 14, 0, 0);
  foot->addWidget(
      button("Exit RLOverlay", "exit", [] { qApp->quit(); }, "quiet"));
  foot->addStretch();
  updates = button("Check for updates", "updates",
                   [this] { options->openUpdates(); });
  foot->addWidget(updates);
  minimize = button("Minimize to tray", "minimize",
                    [this] { minimizeToTray(); }, "primary");
  foot->addWidget(minimize);
  return home;
}

bool Launcher::claim() {
  // Claim the desktop before first-run setup or opening the Stats API.
#ifdef Q_OS_WIN
  DWORD session = 0;
  ProcessIdToSessionId(GetCurrentProcessId(), &session);
  const auto name =
      QString("%1-desktop-%2").arg(qApp->applicationName()).arg(session);
  instance.setSocketOptions(QLocalServer::UserAccessOption);
#else
  const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
  if (runtime.isEmpty())
    return true;
  const auto display = qEnvironmentVariable("XDG_SESSION_ID",
      qEnvironmentVariable("WAYLAND_DISPLAY", qEnvironmentVariable("DISPLAY")));
  const auto name = runtime + "/" + qApp->applicationName() + "-" +
                    QString::number(qHash(display, 0), 16);
  if (instance.listen(name))
    return true;
#endif
  QLocalSocket existing;
  existing.connectToServer(name);
  if (existing.waitForConnected(500))
    return false;
#ifdef Q_OS_LINUX
  // A crash can leave a socket file in the private runtime directory.
  if (existing.error() == QLocalSocket::ConnectionRefusedError)
    QLocalServer::removeServer(name);
#endif
  if (!instance.listen(name)) {
    qWarning() << "Unable to register the desktop window"
               << instance.errorString();
  }
  return true;
}

void Launcher::start() {
#ifdef Q_OS_LINUX
  app.updates.launch = [this](QProcess &process) {
    // The replacement must be able to claim the socket before we exit.
    instance.close();
    if (process.startDetached())
      return true;
    claim();
    return false;
  };
#endif
  if (QSystemTrayIcon::isSystemTrayAvailable())
    tray.show();
  if (!tray.isVisible())
    minimize->setText("Minimize");
  connectionChanged();
  // The feed starts on the next event loop turn. Give automatic setup a
  // chance to open directly on the roster instead of flashing the offline
  // form and Free Play instructions first. Never wait for a slow server.
  if (app.profile.api.player.isEmpty() && !app.cli.isSet("setup")) {
    firstShow.setSingleShot(true);
    connect(&firstShow, &QTimer::timeout, this, &Launcher::showInitialPage);
    firstShow.start(200);
    return;
  }
  showInitialPage();
}

void Launcher::showInitialPage() {
  firstShow.stop();
  refreshStatus();
  options->open();
#ifdef Q_OS_WIN
  if (qApp->platformName() == "windows") {
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(reinterpret_cast<HWND>(winId()),
                          DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
  }
#endif
  show();
}

void Launcher::updatePlayers() {
  if (firstShow.isActive() && !app.profile.api.state.isEmpty())
    showInitialPage();
  else if (options->isVisible())
    options->updatePlayers();
}

void Launcher::applyTheme() {
  theme = app.console.appearance().theme;
  setStyleSheet(theme->panelStyle(R"(
    #launcher {background:@base;}
  )"));
}

void Launcher::refreshStatus() {
  if (theme != app.console.appearance().theme)
    applyTheme();
  const bool online = app.feed.connected();
  const auto progress = app.feed.progress();
  port->setText(QString("Port %1  ·  Edit").arg(app.connection.port));
  status->setText(online ? "Connected to Rocket League"
                         : "Connecting to the Stats API");
  if (!port->isChecked())
    detail->setText(online ? app.rate.description(app.metrics.elapsed())
                           : "Make sure the Stats API is enabled in Rocket League.");
  pulse->setState(QColor(online ? theme->success : theme->warning),
                  !online && !app.noMotion);
  const auto count = app.manager.active.size();
  plugins->setText(QString("%1 enabled").arg(count));
  const auto layout = app.store.name();
  const int available =
      preset->width() - preset->fontMetrics().horizontalAdvance("  ›") - 4;
  preset->setText(
      preset->fontMetrics().elidedText(layout == "default" ? "Default" : layout,
                                       Qt::ElideRight, qMax(24, available)) +
      "  ›");
  preset->setToolTip("Open HUD layout for " + layout);
  preset->setAccessibleName("Open HUD layout for " + layout);
  profile->setText(profileTitle(app.rendering));
  const auto seconds = QString::number(progress.elapsedMs / 1000., 'f', 1);
  auto stats = online ? QString("Connected in %1 s  ·  %2 attempt%3")
                            .arg(seconds)
                            .arg(progress.attempt)
                            .arg(progress.attempt == 1 ? "" : "s")
                      : QString("Attempt %1  ·  %2 s elapsed")
                            .arg(qMax(1, progress.attempt))
                            .arg(seconds);
  if (progress.earlyCloses)
    stats += QString("  ·  %1 early close%2")
                 .arg(progress.earlyCloses)
                 .arg(progress.earlyCloses == 1 ? "" : "s");
  pulse->setToolTip(online ? stats : progress.detail + "\n" + stats);
  for (int i = 0; i < 3; ++i) {
    const auto text = app.shortcuts.bindings()[i].text();
    keys[i]->setToolTip(text);
    keys[i]->setText(
        keys[i]->fontMetrics().elidedText(text, Qt::ElideRight, 150));
  }
}

void Launcher::updatesChanged() {
  const int n = app.updates.count();
  updates->setText(n ? QString("View updates (%1)").arg(n) : "Check for updates");
  if (options)
    options->updatesChanged();
}

void Launcher::connectionChanged() {
  tray.setToolTip(app.feed.connected()
                      ? "RLOverlay — Connected"
                      : "RLOverlay — Waiting for Rocket League");
  if (firstShow.isActive() && !app.feed.connected())
    showInitialPage();
  else if (isVisible())
    refreshStatus();
}

void Launcher::restore() {
  if (firstShow.isActive())
    showInitialPage();
  if (isMinimized())
    setWindowState(windowState() & ~Qt::WindowMinimized);
  show();
  if (!qApp->platformName().startsWith("wayland"))
    raise();
  activateWindow();
}

void Launcher::showEvent(QShowEvent *) {
  refreshStatus();
  refresh.start();
}

void Launcher::hideEvent(QHideEvent *) { refresh.stop(); }

void Launcher::minimizeToTray() {
  if (tray.isVisible() && QSystemTrayIcon::isSystemTrayAvailable()) {
    hide();
  } else if (!isMinimized())
    showMinimized();
}

void Launcher::changeEvent(QEvent *event) {
  QWidget::changeEvent(event);
  if (event->type() == QEvent::WindowStateChange && isMinimized())
    minimizeToTray();
}

void Launcher::closeEvent(QCloseEvent *event) {
  // Accept the close so an explicit application quit can complete as well.
  // The event loop stays alive when only the window is closed.
  event->accept();
  if (tray.isVisible() && QSystemTrayIcon::isSystemTrayAvailable()) {
    minimizeToTray();
  } else {
    QCoreApplication::exit();
  }
}

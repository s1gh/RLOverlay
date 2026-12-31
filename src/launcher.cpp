#include "launcher.h"
#include "overlay.h"
#include "settingscontrols.h"
#include <QApplication>
#include <QCloseEvent>
#include <QLocalSocket>
#include <QPainter>
#include <QProcess>
#include <QScreen>
#include <QStandardPaths>
#ifdef Q_OS_WIN
#include <windows.h>

#include <dwmapi.h>
#endif

using namespace SettingsControls;

Launcher::Launcher(Overlay &session) : app(session) {
  setWindowTitle("RLOverlay");
  setObjectName("launcher");
  setProperty("desktopWindow", true);
  setWindowFlags(Qt::Window | Qt::WindowMinimizeButtonHint |
                 Qt::WindowCloseButtonHint);
  auto *box = new QVBoxLayout(this);
  box->setContentsMargins(0, 0, 0, 0);
  options = new Settings(session, this, dashboard());
  box->addWidget(options);
  resize(QSize(972, 664).boundedTo(screen()->availableGeometry().size() -
                                  QSize(20, 50)));
  setMinimumSize(QSize(780, 520).boundedTo(size()));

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

QWidget *Launcher::dashboard() {
  auto *home = new QWidget;
  home->setObjectName("dashboard");
  auto *box = new QVBoxLayout(home);
  box->setContentsMargins(0, 22, 0, 22);
  box->setSpacing(18);
  auto *card = new QFrame;
  card->setObjectName("connection");
  auto *content = new QVBoxLayout(card);
  content->setContentsMargins(22, 18, 22, 18);
  content->setSpacing(8);
  auto *line = row(content);
  pulse = label({});
  pulse->setFixedSize(16, 16);
  line->addWidget(pulse);
  status = label({}, "status");
  line->addWidget(status, 1);
  port = label({}, "port");
  port->setWordWrap(false);
  line->addWidget(port);
  detail = label({});
  content->addWidget(detail);
  summary = label({}, "summary");
  content->addWidget(summary);
  box->addWidget(card);

  auto *cards = row(box);
  cards->setSpacing(16);
  auto section = [cards](const QString &title) {
    auto *frame = new QFrame;
    frame->setObjectName("updateGroup");
    cards->addWidget(frame, 1);
    auto *column = new QVBoxLayout(frame);
    column->setContentsMargins(22, 18, 22, 18);
    column->setSpacing(12);
    column->addWidget(label(title, "stepTitle"));
    return column;
  };
  auto *bindings = section("In-game shortcuts");
  const QStringList names{"Console", "Toggle HUD", "Edit HUD"};
  for (int i = 0; i < 3; ++i) {
    auto *binding = row(bindings);
    binding->addWidget(label(names[i]), 1);
    keys[i] = label({}, "consoleKey");
    keys[i]->setWordWrap(false);
    keys[i]->setAlignment(Qt::AlignCenter);
    keys[i]->setMinimumWidth(44);
    binding->addWidget(keys[i]);
  }
  auto *tools = section("Overlay");
  plugins = label({});
  tools->addWidget(plugins);
  tools->addWidget(button("Manage plugins", "settingsButton",
                          [this] { options->openPlugins(); }));
  updates = button("Check for updates", "updates",
                   [this] { options->openUpdates(); });
  tools->addWidget(updates);
  box->addStretch();
  separator(box);
  auto *foot = row(box);
  foot->addWidget(button("Exit RLOverlay", "exit", [] { qApp->quit(); }, "quiet"));
  foot->addStretch();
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
  refreshStatus();
  options->open();
  show();
#ifdef Q_OS_WIN
  if (qApp->platformName() == "windows") {
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(reinterpret_cast<HWND>(winId()),
                          DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
  }
#endif
}

void Launcher::applyTheme() {
  theme = app.console.appearance().theme;
  setStyleSheet(theme->panelStyle(R"(
    #launcher {background:@base;}
    #connection {background:qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 @surface,stop:1 @base);
                 border:1px solid @border;border-radius:13px;}
  )"));
}

void Launcher::refreshStatus() {
  if (theme != app.console.appearance().theme)
    applyTheme();
  const bool online = app.feed.connected();
  const auto progress = app.feed.progress();
  port->setText(QString("Port %1").arg(app.connection.port));
  status->setText(online ? "Connected to Rocket League"
                         : "Connecting to the Stats API");
  const auto message =
      online ? app.rate.description(app.metrics.elapsed()) : progress.detail;
  detail->setToolTip(message);
  detail->setText(message);
  const auto count = app.manager.active.size();
  plugins->setText(count == 1 ? "1 widget enabled"
                              : QString("%1 widgets enabled").arg(count));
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
  summary->setText(stats);
  for (int i = 0; i < 3; ++i) {
    const auto text = app.shortcuts.bindings()[i].text();
    keys[i]->setToolTip(text);
    keys[i]->setText(
        keys[i]->fontMetrics().elidedText(text, Qt::ElideRight, 65));
  }
  QPixmap dot(32, 32);
  dot.setDevicePixelRatio(2);
  dot.fill(Qt::transparent);
  QPainter painter(&dot);
  painter.setRenderHint(QPainter::Antialiasing);
  painter.setPen(Qt::NoPen);
  QColor color(online ? theme->accent : theme->warning);
  painter.setBrush(color);
  painter.drawEllipse(3, 3, 10, 10);
  color.setAlpha(45);
  painter.setBrush(color);
  painter.drawEllipse(0, 0, 16, 16);
  painter.end();
  pulse->setPixmap(dot);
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
  if (isVisible())
    refreshStatus();
}

void Launcher::restore() {
  if (isMinimized() || !isVisible())
    showNormal();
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

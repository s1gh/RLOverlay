#include "launcher.h"
#include "animationprofiles.h"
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
  setWindowFlags(Qt::Window | Qt::WindowMinMaxButtonsHint |
                 Qt::WindowCloseButtonHint);
  auto *box = new QVBoxLayout(this);
  box->setContentsMargins(0, 0, 0, 0);
  options = new Settings(session, this, dashboard());
  box->addWidget(options);
  const auto available = screen()->availableGeometry().size() - QSize(20, 50);
  resize(Settings::preferredSize.boundedTo(available));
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

namespace {
class Pitch final : public QWidget {
  const QIcon field{":/assets/player-field.svg"};

  void paintEvent(QPaintEvent *) override {
    QPainter painter(this);
    QRect bounds(QPoint(), QSize(360, 230).scaled(size(), Qt::KeepAspectRatio));
    bounds.moveCenter(rect().center());
    field.paint(&painter, bounds);
  }
};
} // namespace

QWidget *Launcher::dashboard() {
  auto *home = new QWidget;
  home->setObjectName("dashboard");
  auto *box = new QVBoxLayout(home);
  box->setContentsMargins(0, 20, 0, 0);
  box->setSpacing(18);

  auto *card = new QFrame;
  card->setObjectName("connection");
  auto *hero = new QHBoxLayout(card);
  hero->setContentsMargins(26, 10, 18, 10);
  auto *content = new QVBoxLayout;
  hero->addLayout(content, 2);
  content->setSpacing(9);
  content->addStretch();
  auto *line = row(content);
  pulse = label({});
  pulse->setFixedSize(16, 16);
  line->addWidget(pulse);
  line->addWidget(label("STATS API", "section"));
  port = label({}, "port");
  port->setWordWrap(false);
  line->addWidget(port);
  line->addStretch();
  status = label({}, "status");
  content->addWidget(status);
  detail = label({});
  content->addWidget(detail);
  summary = label({}, "summary");
  content->addWidget(summary);
  content->addStretch();
  hero->addWidget(new Pitch, 1);
  box->addWidget(card, 1);

  auto *cards = row(box);
  cards->setSpacing(18);
  box->setStretch(box->count() - 1, 1);
  auto section = [cards](const QString &title, QPushButton *action) {
    auto *frame = new QFrame;
    frame->setObjectName("updateGroup");
    cards->addWidget(frame, 1);
    auto *column = new QVBoxLayout(frame);
    column->setContentsMargins(22, 12, 22, 16);
    column->setSpacing(7);
    auto *heading = row(column);
    heading->addWidget(label(title, "stepTitle"), 1);
    heading->addWidget(action);
    separator(column);
    return column;
  };
  auto *overview = section(
      "Active HUD", button("Manage plugins", "settingsButton",
                           [this] { options->openPlugins(); }, "quiet"));
  auto value = [overview](const QString &name) {
    auto *line = row(overview);
    line->addWidget(label(name));
    auto *text = label({}, "rowTitle");
    text->setWordWrap(false);
    text->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    text->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    line->addWidget(text, 1);
    return text;
  };
  plugins = value("Widgets");
  preset = value("Layout");
  profile = value("Animation profile");

  auto *bindings = section(
      "In-game shortcuts", button("Edit shortcuts", "editShortcuts",
                                  [this] { options->openShortcuts(); }, "quiet"));
  const QStringList names{"Console", "Toggle HUD", "Edit HUD"};
  for (int i = 0; i < 3; ++i) {
    auto *binding = row(bindings);
    binding->addWidget(label(names[i]), 1);
    keys[i] = label({}, "consoleKey");
    keys[i]->setWordWrap(false);
    keys[i]->setAlignment(Qt::AlignCenter);
    keys[i]->setMinimumWidth(44);
    binding->addWidget(keys[i], 0, Qt::AlignVCenter);
  }

  separator(box);
  auto *foot = row(box);
  foot->addWidget(button("Exit RLOverlay", "exit", [] { qApp->quit(); }, "quiet"));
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
  plugins->setText(QString("%1 enabled").arg(count));
  const auto layout = app.store.name();
  preset->setText(preset->fontMetrics().elidedText(
      layout == "default" ? "Default" : layout, Qt::ElideRight, 190));
  preset->setToolTip(layout);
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
  summary->setText(stats);
  for (int i = 0; i < 3; ++i) {
    const auto text = app.shortcuts.bindings()[i].text();
    keys[i]->setToolTip(text);
    keys[i]->setText(
        keys[i]->fontMetrics().elidedText(text, Qt::ElideRight, 150));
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

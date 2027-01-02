#include "launcher.h"
#include "animationprofiles.h"
#include "overlay.h"
#include "settingscontrols.h"
#include <QApplication>
#include <QCloseEvent>
#include <QGridLayout>
#include <QLocalSocket>
#include <QPainter>
#include <QPainterPath>
#include <QSvgRenderer>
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
    const bool compact = width() < 920;
    deck->findChild<QLabel *>("shortcutHeading")->setText(
        compact ? "Shortcuts" : "In-game shortcuts");
    deck->findChild<QPushButton *>("editShortcuts")->setText(
        compact ? "Edit  ›" : "Edit shortcuts  ›");
    deck->findChild<QGridLayout *>("shortcutGrid")->setHorizontalSpacing(unit);
    deck->findChild<QVBoxLayout *>("hudInfo")->setSpacing(unit / 2);
    const auto style = QString(R"(
      #dashboard QLabel, #dashboard QPushButton {font-size:%1px;}
      #dashboard #status {font-size:%2px;color:white;font-weight:700;}
      #dashboard #homeDetail {color:#d6e5fa;}
      #dashboard #shortcutHeading {font-size:%3px;font-weight:600;}
      #dashboard #homePreset {font-size:%4px;font-weight:700;}
      #dashboard #editLayout, #dashboard #settingsButton {padding:9px 13px;}
      #dashboard #editShortcuts {padding:5px 0;}
      #dashboard #section {font-size:%5px;letter-spacing:1.3px;}
      #dashboard #consoleKey {font-size:%1px;padding:3px 10px;}
      #dashboard #portEditor QPushButton, #dashboard #portEditor QLabel {font-size:13px;}
    )")
                           .arg(unit)
                           .arg(unit * 2 + 1)
                           .arg(qRound(unit * 1.42))
                           .arg(unit * 2)
                           .arg(qRound(unit * .85));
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

// A diagram of the saved layout. No plugin scripts or live game data are
// needed to show the preset while Rocket League is closed.
class Launcher::HudPreview final : public QWidget {
  QSvgRenderer pitch{QStringLiteral(":/assets/hud-pitch.svg")};
  QSize area;
  QMap<QString, QRect> boxes;

  // Return unused column space to the layout when height limits the field.
  void fitWidth() {
    setMaximumWidth(
        area.isEmpty() || height() <= 2
            ? QWIDGETSIZE_MAX
            : qRound((height() - 2) * QSizeF(area).width() / area.height()) +
                  2);
  }

  void resizeEvent(QResizeEvent *) override {
    QTimer::singleShot(0, this, [this] { fitWidth(); });
  }

public:
  HudPreview() {
    setObjectName("hudPreview");
    setAccessibleName("Active HUD layout preview");
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
  }

  void sync(QSize size, const Plugins &manager) {
    QMap<QString, QRect> next;
    QStringList titles;
    for (const auto &plugin : manager.active) {
      if (plugin->hiddenByUser || !plugin->error.isEmpty())
        continue;
      next.insert(plugin->id, plugin->placed);
      titles << plugin->title;
    }
    if (area == size && next == boxes)
      return;
    area = size;
    if (isVisible())
      fitWidth();
    boxes = next;
    setAccessibleDescription(titles.isEmpty() ? "No visible widgets"
                                              : titles.join(", "));
    update();
  }

  void paintEvent(QPaintEvent *) override {
    if (area.isEmpty())
      return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QSizeF size(area);
    size.scale(width() - 2, height() - 2, Qt::KeepAspectRatio);
    QRectF field(QPointF(), size);
    field.moveTopLeft(QPointF(1, (height() - size.height()) / 2));
    QPainterPath frame;
    frame.addRoundedRect(field, 9, 9);
    p.setClipPath(frame);
    pitch.render(&p, field);
    const double scale = size.width() / area.width();
    for (auto [id, bounds] : boxes.asKeyValueRange()) {
      QRectF box(field.topLeft() + QPointF(bounds.topLeft()) * scale,
                 QSizeF(bounds.size()) * scale);
      p.setPen(QColor("#526e89"));
      p.setBrush(QColor("#0c192b"));
      p.drawRoundedRect(box, 3, 3);
      if (id == "scoreboard") {
        const auto side = box.width() * .26;
        p.fillRect(QRectF(box.left(), box.top(), side, box.height()),
                   QColor("#287cd9"));
        p.fillRect(QRectF(box.right() - side, box.top(), side, box.height()),
                   QColor("#db702f"));
        p.setPen(Qt::white);
        auto face = font();
        face.setPixelSize(
            qMax(1, qRound(qMin(box.height() * .67, box.width() * .13))));
        face.setBold(true);
        p.setFont(face);
        p.drawText(box, Qt::AlignCenter, "1:42");
        p.drawText(box.adjusted(0, 0, side - box.width(), 0), Qt::AlignCenter,
                   "2");
        p.drawText(box.adjusted(box.width() - side, 0, 0, 0), Qt::AlignCenter,
                   "1");
      } else {
        const auto bar = qMin(box.height() * .13, 3.);
        for (int i = 0; i < 2; ++i)
          p.fillRect(QRectF(box.left() + box.width() * .12,
                            box.top() + box.height() * (.26 + .36 * i),
                            box.width() * (i ? .72 : .46), bar),
                     QColor(i ? "#73decb" : "#9fbad5"));
      }
    }
    p.setClipping(false);
    p.setPen(QColor("#456183"));
    p.setBrush(Qt::NoBrush);
    p.drawPath(frame);
  }
};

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
  preview = new HudPreview;
  columns->addWidget(preview, 9);
  auto *info = new QVBoxLayout;
  info->setObjectName("hudInfo");
  columns->addLayout(info, 11);
  info->addStretch(1);
  info->addWidget(label("ACTIVE HUD", "section"));
  preset = elidedLabel({}, "homePreset");
  info->addWidget(preset);
  details = label({}, "homeDetails");
  info->addWidget(details);
  info->addSpacing(8);
  auto *actions = row(info);
  actions->addWidget(button("Edit layout", "editLayout",
                            [this] { options->openLayout(); }, "primary"));
  actions->addWidget(button("Manage plugins", "settingsButton",
                            [this] { options->openPlugins(); }));
  actions->addStretch();
  info->addStretch(1);

  columns->addWidget(divider());
  auto *bindings = new QVBoxLayout;
  columns->addLayout(bindings, 12);
  bindings->addStretch(1);
  auto *heading = row(bindings);
  auto *shortcutHeading = label("In-game shortcuts", "shortcutHeading");
  shortcutHeading->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
  heading->addWidget(shortcutHeading, 1);
  heading->addWidget(button("Edit shortcuts  ›", "editShortcuts",
                            [this] { options->openShortcuts(); }, "quiet"));
  bindings->setSpacing(12);
  auto *grid = new QGridLayout;
  grid->setObjectName("shortcutGrid");
  grid->setColumnStretch(1, 1);
  grid->setVerticalSpacing(10);
  bindings->addLayout(grid);
  const QStringList names{"Console", "Toggle HUD", "Edit HUD"};
  for (int i = 0; i < 3; ++i) {
    keys[i] = label({}, "consoleKey");
    keys[i]->setWordWrap(false);
    keys[i]->setAlignment(Qt::AlignCenter);
    keys[i]->setMinimumWidth(56);
    grid->addWidget(keys[i], i, 0);
    grid->addWidget(label(names[i], "rowTitle"), i, 1);
  }
  bindings->addStretch(1);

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
  preview->sync(app.hudSize(), app.manager);
  const auto layout = app.store.name();
  const auto title = layout == "default" ? QString("Default layout") : layout;
  preset->setAccessibleName(title);
  preset->setText(preset->fontMetrics().elidedText(title, Qt::ElideRight,
                                                  preset->width()));
  preset->setToolTip(preset->text() == title ? QString() : title);
  const auto widgets = count == 1 ? QString("1 widget enabled")
                                  : QString("%1 widgets enabled").arg(count);
  details->setText(widgets + "  ·  " + profileTitle(app.rendering) + " profile");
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
    const auto &binding = app.shortcuts.bindings()[i];
    const auto text = binding.key.isEmpty() ? QString("Disabled") : binding.display();
    keys[i]->setToolTip(binding.key.isEmpty() ? text : binding.text());
    keys[i]->setAccessibleName(keys[i]->toolTip());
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

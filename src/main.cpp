#include "animationprofiles.h"
#include "applog.h"
#include "overlay.h"
#include "package.h"
#include <QApplication>
#include <QIcon>
#include <QSocketNotifier>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryDir>
#ifdef Q_OS_WIN
#include <windows.h>

// A GUI executable has no console when launched by Explorer. Reuse the
// calling shell for CLI diagnostics without replacing redirected pipes.
static void attachTerminal() {
  if (!AttachConsole(ATTACH_PARENT_PROCESS))
    return;
  for (auto *stream : {stdout, stderr}) {
    if (_fileno(stream) < 0) {
      FILE *file = nullptr;
      freopen_s(&file, "CONOUT$", "w", stream);
    }
  }
}
#endif
#ifdef Q_OS_LINUX
#include <signal.h>
#include <sys/signalfd.h>
#include <unistd.h>
#endif

static void addOptions(QCommandLineParser &cli) {
  cli.addHelpOption();
  cli.addVersionOption();
  cli.addOption({"verbose", "Also print launcher diagnostics to the terminal"});
  cli.addOption({"updates", "Open the update launcher without Rocket League"});
  cli.addOption({"pack-plugin",
                 "Validate and pack a trusted plugin as a .rlplugin ZIP",
                 "directory"});
  cli.addOption({"output", "Output path for --pack-plugin", "file"});
  cli.addOption({"install-plugin",
                 "Install a trusted local .rlplugin package and exit", "file"});
  cli.addOption(
      {"plugin-store", "Override the user package directory", "path"});
  cli.addOption({"validate-plugin", "Check a trusted plugin offline and exit",
                 "directory"});
  cli.addOption({"mode", "live, listener (no HUD), static, demo, or dev",
                 "name", "live"});
  cli.addOption(
      {"plugins", "Directory of trusted local plugins", "path", "plugins"});
  cli.addOption({"port", "Local Stats API WebPort", "port", "49124"});
  cli.addOption({"duration", "Stop after N milliseconds (0 runs indefinitely)",
                 "ms", "0"});
  cli.addOption(
      {"replay", "Play one Stats API JSON envelope per line at 60 Hz", "file"});
  cli.addOption({"record-events",
                 "Record a private event timing trace to a new JSONL file",
                 "file"});
  cli.addOption({"preview", "Allow standalone UI without game focus"});
  cli.addOption({"setup", "Open Player setup in the launcher"});
  cli.addOption({"no-menu-click-through",
                 "Keep pointer capture outside panels in the "
                 "game menu on Windows and Wayland"});
  // Existing test launchers already request the new default.
  QCommandLineOption menuClickThrough("menu-click-through");
  menuClickThrough.setFlags(QCommandLineOption::HiddenFromHelp);
  cli.addOption(menuClickThrough);
  cli.addOption({"settings", "Open settings on launch"});
  cli.addOption({"console", "Show developer console on launch"});
  cli.addOption(
      {"no-motion", "Disable widget, console and launcher animations"});
  cli.addOption(
      {"snapshot", "Save a preview of visible widgets to PNG at exit", "path"});
  cli.addOption(
      {"allow-commands",
       "Allow the named trusted plugin to send Stats API commands (repeatable)",
       "plugin"});
  cli.addOption({"player-id", "Session-only account for demo or replay", "id"});
  cli.addOption({"diagnostics", "Write JSON metrics at shutdown", "file"});
  cli.addOption(
      {"simulate-hz",
       "Simulate Stats API traffic at 1-120 Hz in live/listener modes", "hz"});
  cli.addOption(
      {"simulate-motion", "Exercise widget effects during simulated matches"});
  cli.addOption(
      {"warmup", "Ignore first N milliseconds in diagnostics", "ms", "0"});
  cli.addOption({"monitor",
                 "Pin the overlay to an output (default follows the game)",
                 "name"});
  cli.addOption({"list-monitors",
                 "Print Qt display names, sizes, scales and refresh rates"});
  cli.addOption({"edit", "Start in customize mode"});
  cli.addOption({"layout", "Named widget layout", "name", "default"});
  cli.addOption({"layout-file", "Override layouts.json location", "file"});
  cli.addOption({"profile",
                 "Override rendering profile (competitive, balanced, quality)",
                 "profile"});
  cli.addOption(
      {"no-shortcuts", "Disable automatic global shortcut registration"});
}

int main(int argc, char **argv) {
#ifdef Q_OS_WIN
  attachTerminal();
#endif
#ifdef Q_OS_LINUX
  sigset_t signalsToHandle;
  sigemptyset(&signalsToHandle);
  sigaddset(&signalsToHandle, SIGUSR1);
  sigaddset(&signalsToHandle, SIGUSR2);
  sigaddset(&signalsToHandle, SIGRTMIN);
  sigaddset(&signalsToHandle, SIGTERM);
  sigaddset(&signalsToHandle, SIGINT);
  sigprocmask(SIG_BLOCK, &signalsToHandle, nullptr);
#endif
  qputenv("QT_FORCE_STDERR_LOGGING", "1");
  for (int i = 1; i < argc; ++i)
    if (QByteArrayView(argv[i]).startsWith("--pack-plugin") ||
        QByteArrayView(argv[i]).startsWith("--install-plugin") ||
        QByteArrayView(argv[i]) == "--validate-plugin" ||
        QByteArrayView(argv[i]).startsWith("--validate-plugin="))
      qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);
#ifdef Q_OS_WIN
  app.setWindowIcon(QIcon(":/packaging/rloverlay.ico"));
#else
  // Local builds and unintegrated archives have no desktop entry for the
  // host portal to look up. Only advertise an installed application ID.
  if (!QStandardPaths::locate(QStandardPaths::ApplicationsLocation,
                              "rloverlay.desktop")
           .isEmpty())
    app.setDesktopFileName("rloverlay");
  app.setWindowIcon(QIcon(":/packaging/rloverlay.svg"));
#endif
  QCoreApplication::setApplicationVersion(RLO_VERSION);
  // Wayland rejects Qt's parentless tooltip animation windows.
  if (app.platformName().startsWith("wayland")) {
    QApplication::setEffectEnabled(Qt::UI_FadeTooltip, false);
    QApplication::setEffectEnabled(Qt::UI_AnimateTooltip, false);
  }
  app.setQuitOnLastWindowClosed(false);
  QCommandLineParser cli;
  addOptions(cli);
  cli.process(app);
  const auto drainLog = qScopeGuard(AppLog::stop);
  // Commands and timed runs keep their stdout/stderr contract for scripts.
  if (cli.value("mode") == "live" && !cli.isSet("preview") &&
      !cli.isSet("duration") && !cli.isSet("diagnostics") &&
      !cli.isSet("record-events") && !cli.isSet("simulate-hz") &&
      !cli.isSet("replay") && !cli.isSet("list-monitors") &&
      !cli.isSet("validate-plugin") && !cli.isSet("pack-plugin") &&
      !cli.isSet("install-plugin") && !QStandardPaths::isTestModeEnabled()) {
    AppLog::start(AppLog::directory(), cli.isSet("verbose"));
    qInfo().noquote() << "RLOverlay" << RLO_VERSION << "started";
  }
  if (cli.isSet("profile") && !animationProfiles.contains(cli.value("profile")))
    cli.showHelp(2);

  if (cli.isSet("list-monitors")) {
    Overlay::listMonitors();
    return 0;
  }
  auto *target = Overlay::initialScreen(cli);
  if (!target) {
    qCritical() << "Unknown monitor. Use --list-monitors.";
    return 2;
  }
  if (int(cli.isSet("pack-plugin")) + int(cli.isSet("install-plugin")) +
              int(cli.isSet("validate-plugin")) >
          1 ||
      (cli.isSet("output") && !cli.isSet("pack-plugin")))
    return 2;
  const bool validating =
      cli.isSet("validate-plugin") || cli.isSet("pack-plugin");
  if (validating &&
      (cli.value(cli.isSet("pack-plugin") ? "pack-plugin" : "validate-plugin")
           .isEmpty() ||
       cli.isSet("mode")))
    cli.showHelp(2);
  auto mode = validating ? QString("dev") : cli.value("mode");
  if (cli.isSet("updates") && (mode != "live" || cli.isSet("install-plugin") ||
                               cli.isSet("replay") || cli.isSet("simulate-hz")))
    cli.showHelp(2);
  if (cli.isSet("record-events") &&
      (mode != "live" || cli.isSet("updates") || cli.isSet("install-plugin")))
    cli.showHelp(2);
  const bool listener = mode == "listener";
  const bool dev = mode == "dev";
  if (cli.isSet("settings") &&
      (dev || listener || cli.isSet("console") || cli.isSet("edit")))
    cli.showHelp(2);
  std::optional<QTemporaryDir> sandbox;
  if (dev) {
    if (cli.isSet("layout-file") || cli.isSet("replay") ||
        cli.isSet("simulate-hz") || cli.isSet("allow-commands"))
      cli.showHelp(2);
    sandbox.emplace();
    if (!sandbox->isValid()) {
      qCritical() << "Cannot create temporary developer settings";
      return 2;
    }
  }
  int port = cli.value("port").toInt();
  bool valid;
  int duration = cli.value("duration").toInt(&valid);
  if (!QStringList{"live", "listener", "static", "demo", "dev"}.contains(
          mode) ||
      !valid || duration < 0 || port < 1 || port > 65535)
    cli.showHelp(2);

  bool simulate = cli.isSet("simulate-hz");
  int hz = cli.value("simulate-hz").toInt();
  bool ok;
  int warmup = cli.value("warmup").toInt(&ok);
  if (!ok || warmup < 0 || (duration && warmup >= duration) ||
      (cli.isSet("simulate-motion") && (!simulate || hz < 10)) ||
      (simulate && (hz < 1 || hz > 120 || cli.isSet("replay") ||
                    (mode != "live" && !listener))))
    cli.showHelp(2);
  bool live = !cli.isSet("install-plugin") && mode == "live" &&
              !cli.isSet("replay") && !simulate;
  if (cli.isSet("setup") &&
      (!live || cli.isSet("updates") || cli.isSet("console") ||
       cli.isSet("settings") || cli.isSet("edit") || cli.isSet("preview") ||
       duration || cli.isSet("diagnostics")))
    cli.showHelp(2);
  QString path = ":memory:";
  if (live && !cli.isSet("updates") && !QStandardPaths::isTestModeEnabled()) {
    auto dir =
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (!QDir().mkpath(dir))
      return 2;
    path = dir + "/profile.sqlite";
  }
  Profile profile(path);
  if (cli.isSet("player-id")) {
    if (live || listener || !Profile::valid(cli.value("player-id")))
      cli.showHelp(2);
    profile.api.player = cli.value("player-id");
  }
  if (dev && profile.api.player.isEmpty())
    profile.api.player = "Steam|123|0";
  const auto file = dev ? sandbox->filePath("layouts.json")
                    : cli.isSet("layout-file")
                        ? cli.value("layout-file")
                        : QStandardPaths::writableLocation(
                              QStandardPaths::AppConfigLocation) +
                              "/layouts.json";

  Overlay overlay(cli, profile, target, file, live);
#ifdef Q_OS_LINUX
  int fd = signalfd(-1, &signalsToHandle, SFD_NONBLOCK | SFD_CLOEXEC);
  if (fd >= 0) {
    auto *watch = new QSocketNotifier(fd, QSocketNotifier::Read, &app);
    QObject::connect(watch, &QSocketNotifier::activated, [&] {
      signalfd_siginfo info;
      while (read(fd, &info, sizeof info) == sizeof info)
        if (info.ssi_signo == SIGINT || info.ssi_signo == SIGTERM) {
          QCoreApplication::exit(0);
          return;
        } else if (!listener)
          overlay.action(info.ssi_signo == SIGUSR1   ? 1
                         : info.ssi_signo == SIGUSR2 ? 2
                                                     : 3);
    });
  }
#endif
  return overlay.run();
}

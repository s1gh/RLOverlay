#include "overlay.h"
#include "package.h"
#include "settings.h"
#include "settingscontrols.h"
#include <QApplication>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFrame>
#include <QPainter>

using namespace SettingsControls;

void Settings::installPackage() {
  const auto path = QFileDialog::getOpenFileName(
      this, "Install a trusted plugin", {}, "RLOverlay plugins (*.rlplugin)");
  if (path.isEmpty())
    return;
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return refresh(file.errorString());
  const auto bytes = file.read(PluginPackage::maxSize + 1);
  PluginPackage package;
  if (auto e = package.read(bytes); !e.isEmpty())
    return refresh(e);
  // Confirm the exact bytes the user picked, even if the source is replaced.
  ask("Install " + package.id + " " + package.version +
          "? Only trust known Lua authors.",
      [this, bytes, id = package.id] {
        const auto error = app.manager.install(bytes);
        if (error.isEmpty()) {
          selected = id;
          editingVisibility = false;
        }
        refresh(error.isEmpty() ? "Installed " + id : error);
        updatesChanged();
      });
}

void Settings::updatesChanged() {
  const int n = app.updates.count();
  auto *button =
      tabs->findChild<QPushButton *>("page-" + QString::number(UpdatesPage));
  button->setText(n ? QString("Updates (%1)").arg(n) : "Updates");
  if (isVisible() && page == UpdatesPage && !pending)
    refresh();
}

namespace {
enum class Symbol { App, Plugins, Retry, Check, Download, Warning };

// Paint at double resolution so the same icons work across scale factors and
// themes.
QLabel *symbol(Symbol type, const Theme &theme, bool large = false) {
  const int size = large ? 48 : 36;
  QPixmap icon(2 * size, 2 * size);
  icon.setDevicePixelRatio(2);
  icon.fill(Qt::transparent);
  QPainter p(&icon);
  p.setRenderHint(QPainter::Antialiasing);
  const QColor ink(type == Symbol::Warning ? theme.warning : theme.accent);
  auto wash = ink;
  wash.setAlpha(28);
  p.setBrush(wash);
  p.setPen(Qt::NoPen);
  p.drawRoundedRect(QRectF(0, 0, size, size), large ? 24 : 9, large ? 24 : 9);
  p.translate(size / 2., size / 2.);
  if (large)
    p.scale(1.24, 1.24);
  p.setBrush(Qt::NoBrush);
  p.setPen(QPen(ink, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  switch (type) {
  case Symbol::App:
    p.drawRoundedRect(QRectF(-9, -7, 18, 12), 2, 2);
    p.drawLine(0, 5, 0, 8);
    p.drawLine(-4, 8, 4, 8);
    break;
  case Symbol::Plugins:
    for (int x : {-8, 2})
      for (int y : {-8, 2})
        p.drawRoundedRect(QRectF(x, y, 6, 6), 1.4, 1.4);
    break;
  case Symbol::Retry:
    p.drawArc(QRectF(-8, -8, 16, 16), 150 * 16, 300 * 16);
    p.drawPolyline(QPolygonF{{-8, -8}, {-8, -3}, {-3, -3}});
    break;
  case Symbol::Check:
    p.drawPolyline(QPolygonF{{-7, 0}, {-2, 5}, {7, -5}});
    break;
  case Symbol::Download:
    p.drawLine(0, -8, 0, 3);
    p.drawPolyline(QPolygonF{{-5, -2}, {0, 3}, {5, -2}});
    p.drawPolyline(QPolygonF{{-8, 4}, {-8, 8}, {8, 8}, {8, 4}});
    break;
  case Symbol::Warning:
    p.drawEllipse(QPointF(), 8.5, 8.5);
    p.drawLine(0, -4, 0, 1);
    p.drawPoint(0, 4);
    break;
  }
  p.end();
  auto *out = label({});
  out->setPixmap(icon);
  out->setFixedSize(size, size);
  return out;
}

QHBoxLayout *component(QVBoxLayout *box, QLabel *icon, const QString &name,
                       const QString &tag, const QString &detail, bool issue) {
  auto *line = row(box);
  line->setContentsMargins(16, 15, 14, 15);
  line->setSpacing(13);
  line->addWidget(icon);
  auto *copy = new QVBoxLayout;
  copy->setSpacing(4);
  auto *heading = row(copy);
  heading->setSpacing(8);
  heading->addWidget(label(name, "updateName"));
  auto *badge = label(tag, "versionTag");
  badge->setWordWrap(false);
  heading->addWidget(badge, 0, Qt::AlignVCenter);
  heading->addStretch();
  if (!detail.isEmpty())
    copy->addWidget(label(detail, issue ? "updateIssue" : "hint"));
  line->addLayout(copy, 1);
  return line;
}
QIcon switchIcon(const Theme &theme) {
  QIcon icon;
  for (bool on : {false, true}) {
    QPixmap pixmap(72, 40);
    pixmap.setDevicePixelRatio(2);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(on ? theme.accent : theme.border));
    painter.drawRoundedRect(QRectF(0, 0, 36, 20), 10, 10);
    painter.setBrush(QColor(on ? theme.base : theme.text));
    painter.drawEllipse(QRectF(on ? 19 : 3, 3, 14, 14));
    painter.end();
    icon.addPixmap(pixmap, QIcon::Normal, on ? QIcon::On : QIcon::Off);
  }
  return icon;
}
} // namespace

QPushButton *Settings::automaticUpdatesButton() {
  auto *toggle = button("  Check automatically", "automaticUpdates", {});
  toggle->setAccessibleName("Check for updates automatically");
  toggle->setToolTip("Check on startup and every 12 hours.");
  toggle->setCheckable(true);
  toggle->setChecked(app.updates.automatic());
  toggle->setIconSize({36, 20});
  connect(toggle, &QPushButton::toggled, this,
          [this](bool enabled) { app.updates.setAutomatic(enabled); });
  return toggle;
}

void Settings::updatesPage(QVBoxLayout *body) {
  const auto &theme = *app.console.appearance().theme;
  autoCheck->setIcon(switchIcon(theme));
  auto &updates = app.updates;
  const bool checked = updates.lastCheck.isValid();
  const bool failed =
      !updates.appIssue.isEmpty() || !updates.registryIssue.isEmpty();
  const bool commonIssue = failed && updates.appIssue == updates.registryIssue;
  const auto count = updates.count();
  const bool retry = failed && !updates.busy();
  const auto current = QCoreApplication::applicationVersion();
  const auto r = updates.app;
  const bool upgrade = !updates.checking && r.newerThan(current);
  body->setSpacing(18);
  auto *head = row(body);
  head->setSpacing(14);
  auto state = !updates.actionIssue.isEmpty() ? Symbol::Warning
               : updates.busy() || !checked   ? Symbol::Retry
               : count                        ? Symbol::Download
               : failed                       ? Symbol::Warning
                                              : Symbol::Check;
  head->addWidget(symbol(state, theme, true));
  auto *summary = new QVBoxLayout;
  summary->setSpacing(3);
  summary->addWidget(
      label(updates.status.isEmpty() ? "Check for updates" : updates.status,
            "updateSummary"));
  QString detail = "Check GitHub for app and plugin updates.";
  if (!updates.actionIssue.isEmpty())
    detail = updates.actionIssue;
  else if (updates.checking)
    detail = "Looking for app and plugin releases…";
  else if (checked) {
    const auto time = updates.lastCheck.toString(
        updates.lastCheck.date() == QDate::currentDate() ? "HH:mm"
                                                         : "d MMM, HH:mm");
    detail = (retry ? "Last attempt at " : "Last checked at ") + time;
    if (commonIssue) {
      auto issue = updates.appIssue;
      if (issue.endsWith('.'))
        issue.chop(1);
      detail = issue + "  ·  " + detail;
    }
  }
  summary->addWidget(label(detail, "hint"));
  head->addLayout(summary, 1);
  auto *check = button(
      updates.checking ? "Checking…"
      : retry          ? "Try again"
                       : "Check now",
      "checkUpdates", [this] { app.updates.check(); }, count ? "" : "primary");
  check->setMinimumWidth(110);
  check->setEnabled(!updates.busy());
  head->addWidget(check);

  auto *panel = new QFrame;
  panel->setObjectName("updateGroup");
  auto *list = new QVBoxLayout(panel);
  list->setContentsMargins(1, 1, 1, 1);
  list->setSpacing(0);
  body->addWidget(panel);
  const auto appDetail = commonIssue        ? ""
                         : updates.checking ? "Checking for a release…"
                         : !updates.appIssue.isEmpty() ? updates.appIssue
                         : upgrade ? "Version " + r.version + " is available."
                         : checked ? "You're running the latest version."
                                   : "Installed version";
  auto *host = component(list, symbol(Symbol::App, theme), "RLOverlay",
                         "v" + current, appDetail, !updates.appIssue.isEmpty());
  host->addWidget(button(
      "Release notes ↗", "appReleases",
      [] {
        QDesktopServices::openUrl(
            QUrl("https://github.com/s1gh/RLOverlay/releases/latest"));
      },
      "quiet"));
  if (upgrade) {
    if (!updates.ready.isEmpty()) {
      const auto path = updates.ready;
      host->addWidget(button(
          "Show file", "showUpdate",
          [path] {
            QDesktopServices::openUrl(
                QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
          },
          "quiet"));
    }
    const auto kind = Updates::platform();
    const auto action =
        kind == "arch" ? "Update via pacman"
        : kind == "windows" &&
                !QFileInfo::exists(QCoreApplication::applicationDirPath() +
                                   "/unins000.exe")
            ? "Update via setup"
            : "Update and restart";
    auto *apply = button(
        action, "applyUpdate",
        [this, r] {
          if (app.updates.ready.isEmpty())
            app.updates.download(r);
          else
            app.updates.installApp();
        },
        "primary");
    apply->setEnabled(!updates.busy());
    host->addWidget(apply);
  }
  auto *divider = new QFrame;
  divider->setObjectName("updateDivider");
  divider->setFixedHeight(1);
  list->addWidget(divider);
  const auto installed = app.manager.catalog();
  const bool canInstall = !app.manager.storePath().isEmpty();
  const auto n = count - int(r.newerThan(current));
  const QString pluginDetail =
      !canInstall        ? "Package installation is disabled for this session."
      : updates.checking ? "Checking the plugin registry…"
      : commonIssue      ? ""
      : !updates.registryIssue.isEmpty() ? updates.registryIssue
      : !checked                         ? "Check for reviewed releases."
      : n == 1                           ? "One plugin update available."
      : n ? QString("%1 plugin updates available.").arg(n)
          : "Installed plugins are up to date.";
  component(list, symbol(Symbol::Plugins, theme), "Plugins",
            QString("%1 installed").arg(installed.size()), pluginDetail,
            canInstall && !updates.registryIssue.isEmpty());
  if (!canInstall || updates.checking)
    return;
  for (bool existing : {true, false}) {
    bool first = true;
    for (const auto &release : updates.registry) {
      const auto id = release.id;
      const auto info = installed.value(id);
      if (installed.contains(id) != existing ||
          (existing && !release.newerThan(info.version)))
        continue;
      if (first) {
        body->addWidget(label(existing ? "PLUGIN UPDATES" : "AVAILABLE PLUGINS",
                              "section"));
        first = false;
      }
      auto *line = row(body);
      const auto name = info.title.isEmpty() ? id : info.title;
      line->addWidget(label(name + "   " +
                                (existing ? info.version + " → " : "") +
                                release.version,
                            "rowTitle"),
                      1);
      auto *source = button(
          release.repository, "source-" + id,
          [release] {
            QDesktopServices::openUrl(
                QUrl("https://github.com/" + release.repository));
          },
          "quiet");
      source->setText(source->fontMetrics().elidedText(
          release.repository, Qt::ElideMiddle, width() / 3));
      source->setToolTip(release.repository);
      line->addWidget(source);
      auto *take = button(
          existing ? "Update" : "Install", "update-" + id,
          [this, release, existing] {
            if (existing)
              return app.updates.download(release);
            ask("Install reviewed Lua plugin " + release.id + " " +
                    release.version + "?",
                [this, release] { app.updates.download(release); });
          },
          "primary");
      take->setEnabled(!updates.busy());
      line->addWidget(take);
    }
  }
}

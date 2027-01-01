#include "overlay.h"
#include "package.h"
#include "settings.h"
#include "settingscontrols.h"
#include <QApplication>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFrame>
#include <QPainter>
#include <QScrollBar>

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
  if (isVisible() && page == UpdatesPage && !pending) {
    auto *bar = scroll->verticalScrollBar();
    const int position = bar->value();
    auto *versions = scroll->findChild<QPushButton *>("showVersions");
    const bool expanded = versions && versions->isChecked();
    refresh();
    if (expanded) {
      if (auto *toggle = scroll->findChild<QPushButton *>("showVersions"))
        toggle->setChecked(true);
    }
    if (!app.updates.checking)
      bar->setValue(position);
  }
}

namespace {
enum class Symbol { App, Plugins, Retry, Check, Download, Warning, Package };

// Paint at double resolution so the same icons work across scale factors and
// themes.
QLabel *symbol(Symbol type, const Theme &theme, bool large = false) {
  const int size = large ? 48 : 28;
  QPixmap icon(2 * size, 2 * size);
  icon.setDevicePixelRatio(2);
  icon.fill(Qt::transparent);
  QPainter p(&icon);
  p.setRenderHint(QPainter::Antialiasing);
  const QColor ink(type == Symbol::Warning            ? theme.warning
                   : type == Symbol::Check            ? theme.success
                   : large || type == Symbol::Package ? theme.accent
                                                      : theme.muted);
  auto wash = ink;
  wash.setAlpha(28);
  p.setBrush(wash);
  p.setPen(Qt::NoPen);
  if (large)
    p.drawEllipse(QRectF(0, 0, size, size));
  p.translate(size / 2., size / 2.);
  if (large)
    p.scale(1.24, 1.24);
  p.setBrush(Qt::NoBrush);
  p.setPen(QPen(ink, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  switch (type) {
  case Symbol::Package:
    p.drawPolygon(
        QPolygonF{{0, -10}, {9, -5}, {9, 5}, {0, 10}, {-9, 5}, {-9, -5}});
    p.drawPolyline(QPolygonF{{-9, -5}, {0, 0}, {9, -5}});
    p.drawLine(0, 0, 0, 10);
    p.drawLine(QPointF(-4.5, -7.5), QPointF(4.5, -2.5));
    break;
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

QPushButton *notes(const Release &release, const QString &name) {
  auto *link = button(
      "Release notes ↗",
      release.id.isEmpty() ? "appReleases" : "source-" + release.id,
      [release] {
        QDesktopServices::openUrl(QUrl("https://github.com/" +
                                       release.repository + "/releases/tag/" +
                                       release.tag()));
      },
      "quiet");
  link->setAccessibleName("Release notes for " + name + " " + release.version);
  link->setToolTip(release.repository + " · " + release.tag());
  return link;
}

QString appAction() {
  const auto kind = Updates::platform();
  if (kind == "arch")
    return "Update via pacman";
  if (kind == "windows" &&
      !QFileInfo::exists(QCoreApplication::applicationDirPath() +
                         "/unins000.exe"))
    return "Update via setup";
  return "Update and restart";
}

QVBoxLayout *group(QVBoxLayout *parent, const QString &id) {
  auto *frame = new QFrame;
  frame->setObjectName(id);
  parent->addWidget(frame);
  auto *list = new QVBoxLayout(frame);
  list->setContentsMargins(16, 0, 16, 0);
  list->setSpacing(0);
  return list;
}

QHBoxLayout *entry(QVBoxLayout *list, QLabel *icon, int padding) {
  if (list->count())
    separator(list);
  auto *line = row(list);
  line->setContentsMargins(0, padding, 0, padding);
  line->setSpacing(12);
  line->addWidget(icon);
  return line;
}

} // namespace

QPushButton *Settings::automaticUpdatesButton() {
  auto *toggle = button("  Check automatically at startup and every 12 hours",
                        "automaticUpdates", {});
  toggle->setAccessibleName("Check for updates automatically");
  toggle->setAccessibleDescription(
      "At startup and every 12 hours. Updates are installed manually.");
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
  updateContent(body, app.updates, app.manager, theme, [this](Release release) {
    ask("Install reviewed Lua plugin " + release.id + " " + release.version +
            " from " + release.repository + "?",
        [this, release] { app.updates.download(release); });
  });
}

void SettingsControls::updateContent(QVBoxLayout *body, Updates &updates,
                                     const Plugins &plugins, const Theme &theme,
                                     std::function<void(Release)> install) {
  const auto installed = plugins.catalog();
  const auto current = QCoreApplication::applicationVersion();
  const auto appRelease = updates.app;
  const bool checked = updates.lastCheck.isValid();
  const bool canInstall = !plugins.storePath().isEmpty();
  const bool failed =
      !updates.appIssue.isEmpty() || !updates.registryIssue.isEmpty();
  const bool common = failed && updates.appIssue == updates.registryIssue;
  const bool upgrade = !updates.checking && appRelease.newerThan(current);
  QList<Release> pending, available;
  if (upgrade)
    pending << appRelease;
  if (canInstall && !updates.checking) {
    for (const auto &r : updates.registry) {
      if (!installed.contains(r.id))
        available << r;
      else if (r.newerThan(installed.value(r.id).version))
        pending << r;
    }
  }

  auto *wrapper = row(body);
  wrapper->setSpacing(0);
  auto *page = new QWidget;
  page->setObjectName("updatesContent");
  page->setMaximumWidth(980);
  wrapper->addStretch();
  wrapper->addWidget(page, 1);
  wrapper->addStretch();
  auto *content = new QVBoxLayout(page);
  content->setContentsMargins(0, 0, 0, 0);
  content->setSpacing(16);

  auto *head = row(content);
  head->setSpacing(14);
  const bool issue = failed || !updates.actionIssue.isEmpty();
  const auto state = updates.busy() || !checked ? Symbol::Retry
                     : issue                    ? Symbol::Warning
                     : !pending.isEmpty()       ? Symbol::Download
                                                : Symbol::Check;
  head->addWidget(symbol(state, theme, true));
  auto *summary = new QVBoxLayout;
  summary->setSpacing(4);
  const auto count = pending.size();
  const QString title = updates.checking ? "Checking for updates…"
                        : count == 1     ? "One update available"
                        : count    ? QString("%1 updates available").arg(count)
                        : !checked ? "Check for updates"
                        : common   ? "Couldn’t check for updates"
                        : failed   ? "Update check incomplete"
                        : appRelease.version.isEmpty() || !canInstall
                            ? "No updates available"
                            : "You're up to date";
  summary->addWidget(label(title, "updateSummary"));
  QString detail = "Check GitHub for RLOverlay and plugin releases.";
  if (updates.checking)
    detail = "Looking for app and plugin releases on GitHub.";
  else if (checked) {
    const auto time = updates.lastCheck.toString(
        updates.lastCheck.date() == QDate::currentDate() ? "HH:mm"
                                                         : "d MMM, HH:mm");
    detail = (failed ? "Last attempt at " : "Last checked at ") + time;
  }
  summary->addWidget(label(detail, "hint"));
  head->addLayout(summary, 1);
  auto *check = button(
      updates.checking ? "Checking…"
      : failed         ? "Retry check"
                       : "Check now",
      "checkUpdates", [&updates] { updates.check(); }, count ? "" : "primary");
  check->setEnabled(!updates.busy());
  check->setMinimumWidth(116);
  head->addWidget(check);

  const auto &action = updates.action;
  const bool installedPlugin =
      installed.contains(action.id) && !updates.busy() &&
      updates.actionIssue.isEmpty() &&
      !action.newerThan(installed.value(action.id).version);
  if (installedPlugin) {
    const auto name = installed.value(action.id).title;
    content->addWidget(label("✓  Installed " +
                                 (name.isEmpty() ? action.id : name) + " v" +
                                 action.version,
                             "updateSuccess"));
  }

  auto releaseRow = [&](QVBoxLayout *list, const Release &r, bool optional) {
    const bool host = r.id.isEmpty();
    const auto info = installed.value(r.id);
    const QString name = host                   ? "RLOverlay"
                         : info.title.isEmpty() ? r.id
                                                : info.title;
    const auto version = host ? current : info.version;
    const bool active = !action.version.isEmpty() && action.id == r.id;
    const bool working = active && updates.busy();
    const bool ready = host && !updates.ready.isEmpty();
    auto *line =
        entry(list, symbol(host ? Symbol::App : Symbol::Package, theme), 16);
    auto *copy = new QVBoxLayout;
    copy->setSpacing(5);
    auto *heading = row(copy);
    heading->setSpacing(8);
    auto *title = elidedLabel(name, "releaseName");
    title->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    heading->addWidget(title);
    if (!version.isEmpty())
      heading->addWidget(label("v" + version + "  →", "releaseFrom"));
    heading->addWidget(label("v" + r.version, "releaseTo"));
    heading->addStretch(1);
    copy->addWidget(elidedLabel((host ? "Application" : "Plugin") +
                                    QString("  ·  ") + r.repository,
                                "hint"));
    if (active && !updates.actionIssue.isEmpty())
      copy->addWidget(label(updates.actionIssue, "updateIssue"));
    if (ready && !working)
      copy->addWidget(button(
                          "Downloaded · Show file", "showUpdate",
                          [path = updates.ready] {
                            QDesktopServices::openUrl(QUrl::fromLocalFile(
                                QFileInfo(path).absolutePath()));
                          },
                          "quiet"),
                      0, Qt::AlignLeft);
    line->addLayout(copy, 1);
    line->addWidget(notes(r, name));
    const QString verb = working ? (ready ? "Installing…" : "Downloading…")
                         : host  ? appAction()
                         : active && !updates.actionIssue.isEmpty() ? "Retry"
                         : optional                                 ? "Install"
                                                                    : "Update";
    auto *take = button(
        verb, host ? "applyUpdate" : "update-" + r.id,
        [&updates, install, r, optional] {
          if (optional)
            install(r);
          else if (r.id.isEmpty() && !updates.ready.isEmpty())
            updates.installApp();
          else
            updates.download(r);
        },
        optional ? "" : "primary");
    take->setMinimumWidth(104);
    take->setAccessibleName(verb + " " + name + " to version " + r.version);
    take->setEnabled(!updates.busy());
    line->addWidget(take);
  };
  if (count) {
    auto *list = group(content, "pendingReleases");
    for (const auto &r : pending)
      releaseRow(list, r, false);
  }

  content->addSpacing(4);
  content->addWidget(label("INSTALLED", "section"));
  auto *list = group(content, "updateGroup");
  auto component = [&](Symbol icon, const QString &name, const QString &tag,
                       const QString &text, bool error) {
    auto *line = entry(list, symbol(icon, theme), 12);
    auto *title = label(name, "updateName");
    title->setMinimumWidth(90);
    line->addWidget(title);
    auto *badge = label(tag, "versionTag");
    badge->setWordWrap(false);
    auto *version = new QWidget;
    version->setMinimumWidth(100);
    auto *cell = new QHBoxLayout(version);
    cell->setContentsMargins(0, 0, 0, 0);
    cell->addWidget(badge, 0, Qt::AlignLeft);
    line->addWidget(version);
    version->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    line->addWidget(label(text, error ? "updateIssue" : "hint"), 1);
    return line;
  };
  if (common)
    summary->addWidget(label(updates.appIssue, "updateIssue"));
  const QString hostState = updates.checking              ? "Checking…"
                            : common                      ? ""
                            : !updates.appIssue.isEmpty() ? updates.appIssue
                            : !checked                    ? "Not checked yet"
                            : appRelease.version.isEmpty()
                                ? "No stable release published"
                            : upgrade ? "Update available"
                                      : "Up to date";
  auto *host = component(Symbol::App, "RLOverlay", "v" + current, hostState,
                         !updates.appIssue.isEmpty());
  if (!updates.checking && !upgrade && !appRelease.version.isEmpty())
    host->addWidget(notes(appRelease, "RLOverlay"));

  const QString pluginState =
      !canInstall        ? "Installation disabled for this session"
      : updates.checking ? "Checking…"
      : common           ? ""
      : !updates.registryIssue.isEmpty() ? updates.registryIssue
      : !checked                         ? "Not checked yet"
      : count > int(upgrade) ? QString("%1 up to date")
                                   .arg(installed.size() - count + int(upgrade))
                             : "Up to date";
  auto *pluginRow = component(
      Symbol::Plugins, "Plugins", QString("%1 installed").arg(installed.size()),
      pluginState, canInstall && !updates.registryIssue.isEmpty());
  if (!installed.isEmpty()) {
    auto *toggle = button("Show versions ▾", "showVersions", {}, "quiet");
    toggle->setCheckable(true);
    pluginRow->addWidget(toggle);
    auto *versions = new QWidget;
    versions->setObjectName("installedVersions");
    auto *rows = new QVBoxLayout(versions);
    rows->setContentsMargins(40, 0, 8, 16);
    rows->setSpacing(8);
    separator(rows);
    for (auto [id, info] : installed.asKeyValueRange()) {
      auto *line = row(rows);
      line->addWidget(
          elidedLabel(info.title.isEmpty() ? id : info.title, "rowTitle"), 1);
      line->addWidget(label(info.version.isEmpty() ? "Unknown version"
                                                   : "v" + info.version));
    }
    list->addWidget(versions);
    versions->hide();
    QObject::connect(
        toggle, &QPushButton::toggled, versions, [toggle, versions](bool open) {
          toggle->setText(open ? "Hide versions ▴" : "Show versions ▾");
          versions->setVisible(open);
        });
  }
  if (!available.isEmpty()) {
    content->addSpacing(4);
    content->addWidget(label("AVAILABLE PLUGINS", "section"));
    auto *catalog = group(content, "availableReleases");
    for (const auto &r : available)
      releaseRow(catalog, r, true);
  }
}

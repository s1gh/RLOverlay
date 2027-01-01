#include "overlay.h"
#include "package.h"
#include "settings.h"
#include "settingscontrols.h"
#include <QApplication>
#include <QButtonGroup>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFrame>
#include <QPainter>
#include <QPainterPath>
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
    refresh();
    if (!app.updates.checking)
      bar->setValue(position);
  }
}

namespace {
class ReleaseBanner final : public QWidget {
public:
  ReleaseBanner() {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setMinimumHeight(88);
  }
  QSize sizeHint() const override { return {0, 120}; }
  bool hasHeightForWidth() const override { return true; }
  int heightForWidth(int width) const override {
    return qBound(88, width * 26 / 100, 300);
  }
  void paintEvent(QPaintEvent *) override {
    static const QPixmap stadium(":/assets/night-match.png");
    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing |
                           QPainter::SmoothPixmapTransform);
    QPainterPath mask;
    mask.addRoundedRect(QRectF(0, 0, width(), height() + 12), 11, 11);
    painter.setClipPath(mask);
    auto crop = size().scaled(stadium.size(), Qt::KeepAspectRatio);
    painter.drawPixmap(rect(), stadium,
                       QRect(stadium.width() - crop.width(),
                             (stadium.height() - crop.height()) / 2,
                             crop.width(), crop.height()));
  }
};

class ReleaseTable final : public QWidget {
  void resizeEvent(QResizeEvent *) override {
    for (auto *pick : findChildren<QPushButton *>()) {
      pick->setFixedHeight(qBound(42, width() / 12, 74));
      auto *state = pick->findChild<QLabel *>("releaseStatus");
      state->setText(width() >= 400 ? "●  " + state->toolTip()
                                    : state->property("compact").toString());
      state->setMinimumWidth(width() >= 400 ? 108 : 0);
    }
  }
};

enum class Symbol { Retry, Check, Download, Warning, Package };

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
  updateContent(
      body, app.updates, app.manager, theme,
      [this](Release release) {
        ask("Install reviewed Lua plugin " + release.id + " " +
                release.version + " from " + release.repository + "?",
            [this, release] { app.updates.download(release); });
      },
      selectedRelease);
}

void SettingsControls::updateContent(QVBoxLayout *body, Updates &updates,
                                     const Plugins &plugins, const Theme &theme,
                                     std::function<void(Release)> install,
                                     QString &selection) {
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

  auto *page = new QWidget;
  page->setObjectName("updatesContent");
  body->addWidget(page);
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

  if (common)
    summary->addWidget(label(updates.appIssue, "updateIssue"));
  else {
    if (!updates.appIssue.isEmpty())
      summary->addWidget(
          label("RLOverlay — " + updates.appIssue, "updateIssue"));
    if (!updates.registryIssue.isEmpty())
      summary->addWidget(
          label("Plugins — " + updates.registryIssue, "updateIssue"));
  }

  auto *columns = row(content);
  columns->setSpacing(20);
  auto *table = new ReleaseTable;
  table->setObjectName("updateGroup");
  columns->addWidget(table, 53, Qt::AlignTop);
  auto *list = new QVBoxLayout(table);
  list->setContentsMargins(0, 0, 0, 0);
  list->setSpacing(0);
  auto *header = row(list);
  header->addWidget(label("Installed versions", "installedHeading"));
  header->addStretch();
  header->addWidget(label("Select to view details", "hint"));
  list->addSpacing(12);
  auto *choices = new QButtonGroup(page);
  auto *panels = new QVBoxLayout;
  panels->setSpacing(0);
  columns->addLayout(panels, 47);

  const QString appKey = "@app";
  const auto initial =
      selection.isEmpty() ||
              (!installed.contains(selection) && selection != appKey)
          ? (pending.isEmpty() || upgrade ? appKey : pending.first().id)
          : selection;
  auto component = [&](const QString &id) {
    const bool host = id.isEmpty();
    const auto key = host ? appKey : id;
    const auto info = installed.value(id);
    const QString name = host                   ? "RLOverlay"
                         : info.title.isEmpty() ? id
                                                : info.title;
    const auto version = host ? current : info.version;
    const auto latest = host ? appRelease : updates.registry.value(id);
    const bool newer =
        !updates.checking && (host || canInstall) && latest.newerThan(version);
    const bool error =
        !(host ? updates.appIssue : updates.registryIssue).isEmpty();
    const bool active = !action.version.isEmpty() && action.id == id;
    const bool retry = active && !updates.actionIssue.isEmpty();
    const QString status = updates.checking       ? "Checking…"
                           : retry                ? "Retry"
                           : newer                ? "Update ready"
                           : common               ? "Installed"
                           : error                ? "Check failed"
                           : !host && !canInstall ? "Install disabled"
                           : !checked             ? "Not checked"
                           : latest.version.isEmpty()
                               ? (host ? "No release" : "Installed")
                               : "Up to date";
    const QString tone = newer || (error && !common) || retry ? "waiting"
                         : checked && !updates.checking &&
                                 !latest.version.isEmpty() &&
                                 (host || canInstall)
                             ? "connected"
                             : "hint";
    auto *pick = button({}, "release-" + key, {}, "releaseRow");
    pick->setCheckable(true);
    choices->addButton(pick);
    pick->setAccessibleName(name + " " + version + ", " + status);
    pick->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto *cells = new QHBoxLayout(pick);
    cells->setContentsMargins(10, 4, 10, 4);
    cells->setSpacing(10);
    if (host) {
      auto *logo = label({});
      logo->setPixmap(qApp->windowIcon().pixmap(32, 32));
      logo->setFixedSize(32, 32);
      cells->addWidget(logo);
    } else
      cells->addWidget(pluginMark(plugins, id, theme, 32));
    cells->addWidget(elidedLabel(name, "rowTitle"), 1);
    auto *badge =
        label(version.isEmpty() ? "Unknown" : "v" + version, "versionTag");
    badge->setWordWrap(false);
    cells->addWidget(badge, 0, Qt::AlignVCenter);
    auto *stateLabel = label("●  " + status, tone);
    stateLabel->setObjectName("releaseStatus");
    stateLabel->setProperty("tone", tone);
    stateLabel->setProperty("compact", retry ? "!" : newer ? "↑" : "●");
    stateLabel->setToolTip(status);
    stateLabel->setWordWrap(false);
    stateLabel->setMinimumWidth(108);
    cells->addWidget(stateLabel);
    cells->addWidget(label("›", "connected"));
    for (auto *cell : pick->findChildren<QLabel *>())
      cell->setAttribute(Qt::WA_TransparentForMouseEvents);
    list->addWidget(pick);

    auto *frame = new QFrame;
    frame->setObjectName("releaseInspector");
    panels->addWidget(frame);
    auto *panel = new QVBoxLayout(frame);
    panel->setContentsMargins(0, 0, 0, 0);
    panel->setSpacing(0);
    panel->addWidget(new ReleaseBanner);
    auto *details = new QVBoxLayout;
    details->setContentsMargins(20, 16, 20, 14);
    details->setSpacing(12);
    panel->addLayout(details);
    details->addWidget(
        label(newer ? "●  UPDATE AVAILABLE" : "●  INSTALLED VERSION",
              "overviewEyebrow"));
    auto r = latest;
    if (!newer && (updates.checking || latest.version != version)) {
      r = {};
      r.id = id;
      r.version = version;
      if (host || plugins.isBundled(id))
        r.repository = "s1gh/RLOverlay";
    }
    const auto tag = r.version.isEmpty() ? QString() : "   v" + r.version;
    details->addWidget(label(name + tag, "releaseHeading"));
    if (newer)
      details->addWidget(
          label((version.isEmpty() ? QString()
                                   : "Installed v" + version + "   ·   ") +
                    r.repository,
                "hint"));
    QFile log(":/docs/changelog/" + r.tag() + ".md");
    const bool bundled =
        r.repository == "s1gh/RLOverlay" && log.open(QIODevice::ReadOnly);
    const auto copy = bundled ? QString::fromUtf8(log.readAll()) : r.notes;
    int lines = 0;
    for (auto item : copy.split('\n', Qt::SkipEmptyParts)) {
      item = item.trimmed();
      if (item.isEmpty() || item.startsWith('#'))
        continue;
      if (item.startsWith("- ") || item.startsWith("* "))
        item.remove(0, 2);
      auto *point = row(details);
      point->addWidget(label("•", "connected"), 0, Qt::AlignTop);
      point->addWidget(
          label(item.size() > 260 ? item.left(259) + "…" : item, "hint"), 1);
      if (++lines == 4)
        break;
    }
    if (!lines) {
      if (!info.description.isEmpty())
        details->addWidget(label(info.description, "hint"));
      details->addWidget(
          label("No release notes available for this version.", "hint"));
    }
    if (retry)
      details->addWidget(label(updates.actionIssue, "updateIssue"));
    const bool ready = host && !updates.ready.isEmpty();
    if (newer && ready && !updates.busy())
      details->addWidget(button(
                             "Downloaded · Show file", "showUpdate",
                             [path = updates.ready] {
                               QDesktopServices::openUrl(QUrl::fromLocalFile(
                                   QFileInfo(path).absolutePath()));
                             },
                             "quiet"),
                         0, Qt::AlignLeft);
    separator(details);
    auto *bottom = row(details);
    if (bundled || (!updates.checking && !latest.version.isEmpty() &&
                    latest.version == r.version))
      bottom->addWidget(notes(r, name));
    bottom->addStretch();
    if (newer) {
      const QString verb = active && updates.busy()
                               ? (ready ? "Installing…" : "Downloading…")
                           : host  ? appAction()
                           : retry ? "Retry"
                                   : "Update";
      auto *take = button(
          verb, host ? "applyUpdate" : "update-" + id,
          [&updates, r] {
            if (r.id.isEmpty() && !updates.ready.isEmpty())
              updates.installApp();
            else
              updates.download(r);
          },
          "primary");
      take->setAccessibleName(verb + " " + name + " to version " + r.version);
      take->setEnabled(!updates.busy());
      bottom->addWidget(take);
    } else
      bottom->addWidget(label("●  " + status, tone));

    pick->setChecked(key == initial);
    frame->setVisible(pick->isChecked());
    QObject::connect(pick, &QPushButton::toggled, frame,
                     [frame, key, &selection](bool on) {
                       if (on)
                         selection = key;
                       frame->setVisible(on);
                     });
  };
  component({});
  for (auto it = installed.begin(); it != installed.end(); ++it)
    component(it.key());
  panels->addStretch();
  if (!available.isEmpty()) {
    content->addSpacing(4);
    content->addWidget(label("AVAILABLE PLUGINS", "section"));
    auto *catalog = group(content, "availableReleases");
    for (const auto &r : available) {
      auto *line = entry(catalog, symbol(Symbol::Package, theme), 16);
      auto *copy = new QVBoxLayout;
      copy->addWidget(elidedLabel(r.id + "   v" + r.version, "releaseName"));
      copy->addWidget(elidedLabel(r.repository, "hint"));
      const bool active = action.id == r.id;
      if (active && !updates.actionIssue.isEmpty())
        copy->addWidget(label(updates.actionIssue, "updateIssue"));
      line->addLayout(copy, 1);
      line->addWidget(notes(r, r.id));
      const QString verb = !active          ? "Install"
                           : updates.busy() ? "Downloading…"
                                            : "Retry";
      auto *take = button(verb, "update-" + r.id, [install, r] { install(r); });
      take->setAccessibleName(verb + " " + r.id);
      take->setEnabled(!updates.busy());
      line->addWidget(take);
    }
  }
}

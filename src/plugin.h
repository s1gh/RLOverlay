#pragma once
#include "api.h"
#include "layout.h"
#include "motion.h"
#include "option.h"
#include "overview.h"
#include <QElapsedTimer>
#include <QLabel>
#include <QWidget>
#include <functional>
#include <optional>
enum class HudState;
struct lua_State;
class HudLabel;

struct WidgetVisibility {
  static const QStringList keys;
  std::optional<QJsonObject> defaults;
  QJsonObject overrides;
  bool defaultFor(const QString &key) const {
    return !defaults || defaults->value(key).toBool();
  }
  bool enabled(const QString &key) const {
    return overrides.value(key).toBool(defaultFor(key));
  }
  void set(const QString &key, bool value);
  bool allows(const QJsonObject &match) const;
};

struct PluginLog {
  std::function<void(QtMsgType, QString)> write;
  bool debug = false;
};

struct PluginMemory {
  QJsonObject session, match;
};

class Plugin final : public QWidget {
public:
  explicit Plugin(const QString &path, Api &game, bool allowCommands,
                  Motion &animator, const QJsonObject &config = {},
                  PluginMemory memory = {}, PluginLog log = {});
  ~Plugin() override;
  bool hasDesigns() const { return !designs.isEmpty(); }
  bool subscribed(const QString &name) const { return handlers.contains(name); }
  bool deliver(const QString &event, const QJsonObject &payload, bool animate);
  QString id, title, error, persistStorageWhen;
  bool enabled = true;
  QJsonObject defaults, settings, storage;
  PluginMemory memory;
  QMap<QString, PluginOption> options;
  PluginOverview overview;
  QMap<QString, QString> consoleCommands;
  QString commandName(const QString &name) const {
    return "plugin." + id + "." + name;
  }
  QString confirmation(const QString &name, const QString &args);
  QString resetButton(const QString &argument) const;
  std::function<void()> storageChanged;
  QMap<QString, QString> complete(const QString &name, const QString &args);
  QString runCommand(const QString &name, const QString &args);
  QRect original, placed;
  QRect defaultBounds(QSize monitor, QSize area) const {
    auto bounds = Placement::fitBase(original, monitor, area);
    if (centerX)
      bounds.moveLeft(qMax(0, (area.width() - bounds.width()) / 2));
    return bounds;
  }
  ResizeMode resizeMode = ResizeMode::Proportional;
  bool updateVisibility(const QJsonObject &match);
  const WidgetVisibility &visibilityOptions() const { return visibility; }
  bool hasVisibilityRule() const { return visibilityRule != 0; }
  bool applyVisibility(const QJsonObject &overrides);
  bool visibleInMatch() const { return contextVisible && ruleVisible; }
  bool hiddenByUser = false;
  void place(QRect r);
  QPixmap editorImage(QSize previewSize = {});
  QRect contentBounds() const { return panel->childrenRect(); }
  void setHudOpacity(int percent);
  void setHudState(HudState state, QWidget *openPanel = nullptr);
  qint64 updates = 0, paints = 0, callbacks = 0, animations = 0;

protected:
  void paintEvent(QPaintEvent *) override;

private:
  bool centerX = false;
  QMap<QString, QString> resetButtons;
  PluginLog logger;
  QElapsedTimer logWindow;
  int logCount = 0;
  void logMessage(lua_State *state, QtMsgType level);
  lua_State *vm = nullptr;
  QHash<QString, HudLabel *> labels;
  Motion &motion;
  QWidget *panel = nullptr;
  QString style;
  struct Artwork {
    QString file;
    QByteArray bytes;
  };
  QHash<QLabel *, Artwork> artwork;
  QList<QLabel *> editorPlaceholders;
  void resizeContent(QSize next, bool force = false);
  struct Design {
    QSize size;
    QHash<QString, QRect> boxes;
  };
  QMap<QString, Design> designs;
  QSize baseSize;
  ResizeMode baseMode = ResizeMode::Proportional;
  const Design *design = nullptr;
  bool selectDesign();
  void renderArt();
  void applyStyle();
  QRect labelBounds(QLabel *label) const;
  void placeLabel(HudLabel *label);
  QHash<QLabel *, QRect> bounds;
  struct Variant {
    QJsonObject layout;
    QSize size;
    double threshold = 0;
    QHash<QLabel *, QRect> boxes;
    QHash<QLabel *, Artwork> art;
  };
  QJsonObject layout;
  QHash<QString, QRect> layoutBoxes;
  QString readLayouts(const QJsonObject &spec, QJsonArray &fields);
  void reflow();
  double layoutScale() const;
  Variant compact, portrait, wide;
  const Variant *variant = nullptr;
  void selectLayout();
  QSize designSize() const { return variant ? variant->size : original.size(); }
  Api &api;
  bool commands;
  bool loading = true;
  WidgetVisibility visibility;
  bool contextVisible = true;
  int visibilityRule = 0;
  bool ruleVisible = true;
  QJsonObject lastMatch;
  QHash<QString, int> completions, confirmations;
  QHash<QString, QList<int>> handlers;
  void loadScript(const QByteArray &code);
  void bindApi();
  bool apply(bool animate);
  bool applyLabel(HudLabel *label, bool animate);
  bool invoke(int ref, const QString &handler, const QJsonValue &argument,
              bool animate, QString *reply = nullptr);
};

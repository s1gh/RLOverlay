#pragma once
#include "api.h"
#include "motion.h"
#include <QLabel>
#include <QWidget>
enum class HudState;
struct lua_State;
class HudLabel;
class Plugin final : public QWidget {
public:
  explicit Plugin(const QString &path, Api &api, bool commands, Motion &motion,
                  const QJsonObject &config = {});
  ~Plugin() override;
  bool subscribed(const QString &name) const { return handlers.contains(name); }
  bool deliver(const QString &event, const QJsonObject &data, bool animate);
  QString id, title, error;
  bool enabled = true;
  QJsonObject defaults, settings, storage;
  QMap<QString, QString> consoleCommands;
  std::function<void()> storageChanged;
  QMap<QString, QString> complete(const QString &name, const QString &args);
  QString runCommand(const QString &name, const QString &args);
  QRect original, placed;
  bool updateVisibility(const QJsonObject &match);
  bool visibleInMatch() const { return ruleVisible; }
  bool hiddenByUser = false;
  void place(QRect r);
  void setHudState(HudState state);
  qint64 updates = 0, paints = 0;

protected:
  void paintEvent(QPaintEvent *) override;

private:
  lua_State *vm = nullptr;
  QHash<QString, HudLabel *> labels;
  Motion &motion;
  QWidget *panel = nullptr;
  QString style;
  QHash<QLabel *, QByteArray> artwork;
  void renderArt();
  void placeLabel(QLabel *label);
  QHash<QLabel *, QRect> bounds;
  Api &api;
  bool commands;
  bool loading = true;
  int visibilityRule = 0;
  bool ruleVisible = true;
  QJsonObject lastMatch;
  QHash<QString, int> completions;
  QHash<QString, QList<int>> handlers;
  void bindApi();
  bool apply(bool animate);
  bool invoke(int ref, const QJsonValue &argument, bool animate,
              QString *reply = nullptr);
};

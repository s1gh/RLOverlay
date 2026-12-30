#include "plugin.h"
#include "events.h"
#include "platform.h"
#include <QDir>
#include <QEvent>
#include <QFontDatabase>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStyle>
#include <QSvgRenderer>
#include <cmath>
#include <lua.hpp>

// Keep the full value so resizing can reveal more of it.
class HudLabel final : public QLabel {
  bool elide;
  QString fullText;

  void refresh() {
    if (elide)
      setText(fontMetrics().elidedText(fullText, Qt::ElideRight,
                                       contentsRect().width()));
  }

public:
  HudLabel(QWidget *parent, bool shorten) : QLabel(parent), elide(shorten) {}

  bool setValue(QString value) {
    if (elide) {
      static const QRegularExpression breaks(R"([\r\n\t\x{2028}\x{2029}])");
      value.replace(breaks, " ");
    }
    if (value == fullText)
      return false;
    fullText = value;
    if (elide)
      refresh();
    else
      setText(value);
    return true;
  }

protected:
  void resizeEvent(QResizeEvent *event) override {
    QLabel::resizeEvent(event);
    refresh();
  }
  void changeEvent(QEvent *event) override {
    QLabel::changeEvent(event);
    if (event->type() == QEvent::FontChange)
      refresh();
  }
};

static void resetBudget(lua_State *vm) {
  lua_sethook(
      vm,
      [](lua_State *l, lua_Debug *) {
        luaL_error(l, "Instruction limit exceeded");
      },
      LUA_MASKCOUNT, 100000);
}

static void push(lua_State *vm, const QJsonValue &value, int depth = 0) {
  if (depth > 24) {
    lua_pushnil(vm);
    return;
  }
  if (value.isObject()) {
    lua_newtable(vm);
    const auto object = value.toObject();
    for (auto it = object.begin(); it != object.end(); ++it) {
      push(vm, it.value(), depth + 1);
      lua_setfield(vm, -2, it.key().toUtf8());
    }
  } else if (value.isArray()) {
    lua_newtable(vm);
    int index = 1;
    for (auto entry : value.toArray()) {
      push(vm, entry, depth + 1);
      lua_rawseti(vm, -2, index++);
    }
  } else if (value.isString())
    lua_pushstring(vm, value.toString().toUtf8());
  else if (value.isDouble())
    lua_pushnumber(vm, value.toDouble());
  else if (value.isBool())
    lua_pushboolean(vm, value.toBool());
  else
    lua_pushnil(vm);
}

Plugin::Plugin(const QString &path, Api &api, bool commands, Motion &motion,
               const QJsonObject &config)
    : motion(motion), api(api), commands(commands) {
  QDir dir(path);
  id = dir.dirName();
  auto read = [&](QString name) {
    QFile file(dir.filePath(name));
    if (!file.open(QIODevice::ReadOnly))
      error = file.errorString() + " " + name;
    return file.readAll();
  };
  QJsonParseError parse;
  auto manifest = QJsonDocument::fromJson(read("plugin.json"), &parse);
  if (!error.isEmpty())
    return;
  if (!manifest.isObject()) {
    error = "plugin.json: " + (parse.error == QJsonParseError::NoError
                                   ? QString("Expected an object")
                                   : parse.errorString());
    return;
  }
  auto spec = manifest.object();
  enabled = config["enabled"].toBool(spec.value("enabled").toBool(true));
  if (!enabled)
    return;
  if (spec.contains("settings") && !spec.value("settings").isObject()) {
    error = "Expected a settings object";
    return;
  }
  defaults = spec.value("settings").toObject();
  settings = defaults;
  const auto overrides = config["settings"].toObject();
  for (auto it = defaults.begin(); it != defaults.end(); ++it) {
    const auto value = it.value();
    if (it.key().isEmpty() || it.key().contains(' ') ||
        !(value.isDouble() || value.isString() || value.isBool())) {
      error = "Invalid setting: " + it.key();
      return;
    }
    if (overrides[it.key()].type() == value.type())
      settings[it.key()] = overrides[it.key()];
  }
  storage = config["storage"].toObject();
  style = QString::fromUtf8(read("style.qss"));
  auto code = read("main.lua");
  if (!error.isEmpty())
    return;
  title = spec["name"].toString(id);
  int width = spec["width"].toInt(), height = spec["height"].toInt();
  if (spec["api"].toInt() != 1 || width < 1 || height < 1 || width > 2048 ||
      height > 1024) {
    error = "Invalid manifest or API version";
    return;
  }
  setFixedSize(width, height);
  static const auto fonts = [] {
    QFontDatabase::addApplicationFont(
        ":/fonts/FiraSansCondensed-HeavyItalic.ttf");
    return QFontDatabase::addApplicationFont(":/fonts/FiraSans-SemiBold.ttf");
  }();
  Q_UNUSED(fonts)
  panel = new QWidget(this);
  panel->setObjectName("panel");
  panel->setGeometry(rect());
  if (spec.contains("background")) {
    auto *art = new QLabel(panel);
    art->setObjectName("art");
    artwork[art] = read(spec["background"].toString());
  }
  int duration = qBound(0, spec["fadeMs"].toInt(), 1000);
  for (auto item : spec["labels"].toArray()) {
    auto obj = item.toObject();
    auto key = obj["id"].toString();
    if (key.isEmpty() || labels.contains(key)) {
      error = "Invalid label id";
      return;
    }
    auto *label = new HudLabel(panel, obj["elide"].toBool());
    label->setObjectName(key);
    label->setProperty("fadeMs",
                       qBound(0, obj["fadeMs"].toInt(duration), 1000));
    label->setProperty("fill", 1.);
    label->setProperty("vertical", obj["vertical"].toBool());
    label->setTextFormat(Qt::PlainText);
    label->setGeometry(obj["x"].toInt(), obj["y"].toInt(), obj["w"].toInt(),
                       obj["h"].toInt());
    label->setAlignment(
        Qt::AlignVCenter |
        (obj["center"].toBool() ? Qt::AlignHCenter : Qt::AlignLeft));
    if (obj.contains("svg")) {
      artwork[label] = read(obj["svg"].toString());
      label->setVisible(obj["visible"].toBool(true));
    }
    label->setValue(obj["text"].toString());
    bounds[label] = label->geometry();
    labels.insert(key, label);
  }
  if (labels.isEmpty()) {
    error = "Missing labels";
    return;
  }
  renderArt();
  if (!error.isEmpty())
    return;
  panel->setStyleSheet(style);
  panel->ensurePolished();
  vm = luaL_newstate();
  if (!vm || !lua_checkstack(vm, 128)) {
    error = "Cannot allocate Lua stack";
    return;
  }
  luaL_requiref(vm, "_G", luaopen_base, 1);
  lua_pop(vm, 1);
  for (auto name : {"load", "loadfile", "dofile", "pcall", "xpcall",
                    "collectgarbage", "print", "warn"}) {
    lua_pushnil(vm);
    lua_setglobal(vm, name);
  }
  luaL_requiref(vm, "math", luaopen_math, 1);
  lua_pop(vm, 1);
  luaL_requiref(vm, "string", luaopen_string, 1);
  lua_pop(vm, 1);
  bindApi();
  resetBudget(vm);
  if (luaL_loadbufferx(vm, code.constData(), code.size(),
                       ("@" + id + "/main.lua").toUtf8(), "t") ||
      lua_pcall(vm, 0, 1, 0)) {
    error = QString::fromUtf8(lua_tostring(vm, -1));
    if (error.isEmpty())
      error = "Lua load error";
    return;
  }
  loading = false;
  lua_pop(vm, 1);
  if (!consoleCommands.isEmpty() &&
      (QStringList{"plugin", "player", "console", "overlay", "bind", "events",
                   "factory"}
           .contains(id) ||
       id.contains(' ') || id.contains('.'))) {
    error =
        "Choose a non-reserved plugin directory name without spaces or dots";
    return;
  }
  if (handlers.isEmpty() && !visibilityRule) {
    error = "Register an event or console command";
    return;
  }
  if (visibilityRule)
    updateVisibility(Events::match(api));
  original = QRect(spec["x"].toInt(), spec["y"].toInt(), width, height);
}
// Rasterize once per size, never on a match update.
void Plugin::renderArt() {
  for (auto it = artwork.cbegin(); it != artwork.cend(); ++it) {
    auto *art = it.key();
    if (!bounds.contains(art))
      art->setGeometry(rect());
    QSvgRenderer renderer(it.value());
    if (!renderer.isValid() || renderer.animated()) {
      error = "Expected a static SVG background";
      return;
    }
    QPixmap image(art->size() * devicePixelRatioF());
    image.setDevicePixelRatio(devicePixelRatioF());
    image.fill(Qt::transparent);
    QPainter painter(&image);
    renderer.render(&painter, QRectF(art->rect()));
    painter.end();
    art->setPixmap(image);
  }
}

void Plugin::placeLabel(QLabel *label) {
  double sx = double(width()) / original.width();
  double sy = double(height()) / original.height();
  auto b = bounds.value(label);
  QRect r(qRound(b.x() * sx), qRound(b.y() * sy), qRound(b.width() * sx),
          qRound(b.height() * sy));
  auto fill = label->property("fill").toDouble();
  if (label->property("vertical").toBool())
    r.setTop(r.bottom() + 1 - qRound(r.height() * fill));
  else
    r.setWidth(qRound(r.width() * fill));
  label->setGeometry(r);
}

void Plugin::place(QRect r) {
  placed = r;
  if (size() != r.size()) {
    setFixedSize(r.size());
    panel->setGeometry(rect());
    auto factor = std::min(double(r.width()) / original.width(),
                           double(r.height()) / original.height());
    for (auto *label : labels)
      placeLabel(label);
    renderArt();
    QString scaled = style;
    static const QRegularExpression px(R"((\d+(?:\.\d+)?)px\b)");
    auto matches = px.globalMatch(style);
    int offset = 0;
    while (matches.hasNext()) {
      auto m = matches.next();
      QString number =
          QString::number(qMax(1, qRound(m.captured(1).toDouble() * factor)));
      scaled.replace(m.capturedStart(1) + offset, m.capturedLength(1), number);
      offset += number.size() - m.capturedLength(1);
    }
    panel->setStyleSheet(scaled);
  }
  positionWindow(*this, r.topLeft(), false);
}
void Plugin::setHudState(HudState state) {
  // Some compositors animate every map/unmap. Once shown, leave the
  // click-through surface empty on these desktops while the game is away.
  if (state == HudState::Transparent && isVisible()) {
    panel->hide();
    repaint();
    return;
  }
  panel->show();
  setVisible(state == HudState::Visible);
}

Plugin::~Plugin() {
  if (vm)
    lua_close(vm);
}
void Plugin::paintEvent(QPaintEvent *event) {
  ++paints;
  QWidget::paintEvent(event);
}

bool Plugin::updateVisibility(const QJsonObject &match) {
  if (!visibilityRule || !error.isEmpty() || match == lastMatch)
    return false;
  lastMatch = match;
  return invoke(visibilityRule, match, false);
}

bool Plugin::deliver(const QString &event, const QJsonObject &data,
                     bool animate) {
  if (!error.isEmpty())
    return false;
  auto refs = handlers.constFind(event);
  if (refs == handlers.cend())
    return false;
  bool changed = false;
  for (int ref : refs.value()) {
    changed |= invoke(ref, data, animate);
    if (!error.isEmpty())
      break;
  }
  if (changed)
    ++updates;
  return changed;
}

QMap<QString, QString> Plugin::complete(const QString &name,
                                        const QString &args) {
  if (!error.isEmpty() || !completions.contains(name))
    return {};
  resetBudget(vm);
  lua_rawgeti(vm, LUA_REGISTRYINDEX, completions.value(name));
  push(vm, args);
  if (lua_pcall(vm, 1, 1, 0)) {
    qWarning() << id << name << "completion failed" << lua_tostring(vm, -1);
    lua_pop(vm, 1);
    return {};
  }
  QMap<QString, QString> result;
  if (lua_istable(vm, -1)) {
    lua_pushnil(vm);
    while (lua_next(vm, -2)) {
      if (lua_type(vm, -2) == LUA_TSTRING && lua_type(vm, -1) == LUA_TSTRING) {
        const auto key = QString::fromUtf8(lua_tostring(vm, -2));
        if (!key.contains(' ') && !key.contains('\n'))
          result[key] = QString::fromUtf8(lua_tostring(vm, -1));
      }
      lua_pop(vm, 1);
    }
  }
  lua_pop(vm, 1);
  return result;
}

QString Plugin::runCommand(const QString &name, const QString &args) {
  if (!error.isEmpty())
    return error;
  if (!consoleCommands.contains(name))
    return "Unknown plugin command";
  QString reply;
  if (invoke(handlers.value("cmd." + name).first(), args, true, &reply))
    ++updates;
  return error.isEmpty() ? reply : error;
}

bool Plugin::invoke(int ref, const QJsonValue &argument, bool animate,
                    QString *reply) {
  if (!lua_checkstack(vm, 128)) {
    error = "Cannot grow Lua stack";
  } else {
    resetBudget(vm);
    lua_rawgeti(vm, LUA_REGISTRYINDEX, ref);
    push(vm, argument);
    if (!lua_pcall(vm, 1, reply ? 2 : 1, 0)) {
      if (ref == visibilityRule) {
        if (!lua_isboolean(vm, -1)) {
          lua_pop(vm, 1);
          error = "rl.visibleWhen must return a boolean";
          hide();
          return false;
        }
        bool visible = lua_toboolean(vm, -1);
        lua_pop(vm, 1);
        bool changed = visible != ruleVisible;
        ruleVisible = visible;
        return changed;
      }
      // Commands may return a message plus a table of label updates.
      if (reply) {
        if (lua_isstring(vm, -2))
          *reply = QString::fromUtf8(lua_tostring(vm, -2));
        lua_remove(vm, lua_istable(vm, -2) ? -1 : -2);
      }
      return apply(animate);
    }
    error = QString::fromUtf8(lua_tostring(vm, -1));
    if (error.isEmpty())
      error = "Lua runtime error";
    lua_pop(vm, 1);
  }
  qWarning() << id << error;
  hide();
  return false;
}

bool Plugin::apply(bool animate) {
  bool changed = false;
  if (lua_istable(vm, -1)) {
    for (auto *label : labels) {
      lua_pushstring(vm, label->objectName().toUtf8());
      lua_rawget(vm, -2);
      int impact = 0;
      bool structured = lua_istable(vm, -1);
      if (structured) {
        auto field = [&](const char *key) {
          lua_pushstring(vm, key);
          lua_rawget(vm, -2);
        };
        field("visible");
        if (lua_isboolean(vm, -1) &&
            label->isHidden() == bool(lua_toboolean(vm, -1))) {
          label->setVisible(lua_toboolean(vm, -1));
          changed = true;
        }
        lua_pop(vm, 1);
        field("state");
        if (lua_isstring(vm, -1)) {
          auto state = QString::fromUtf8(lua_tostring(vm, -1));
          if (label->property("state").toString() != state) {
            label->setProperty("state", state);
            label->style()->unpolish(label);
            label->style()->polish(label);
            label->update();
            changed = true;
          }
        }
        lua_pop(vm, 1);
        field("fill");
        bool hasFill =
            lua_isnumber(vm, -1) && std::isfinite(lua_tonumber(vm, -1));
        double fill = hasFill ? qBound(0., lua_tonumber(vm, -1), 1.) : 0.;
        lua_pop(vm, 1);
        field("drainMs");
        if (hasFill || lua_isnumber(vm, -1)) {
          auto paint = [this, label](double value) {
            label->setProperty("fill", value);
            placeLabel(label);
          };
          double current = label->property("fill").toDouble();
          if (hasFill && fill != current) {
            paint(fill);
            changed = true;
          }
          int ms = std::clamp<lua_Integer>(lua_tointeger(vm, -1), 0, 3600000);
          motion.drain(label, hasFill ? fill : current, animate ? ms : 0,
                       paint);
        }
        lua_pop(vm, 1);
        field("impact");
        impact = std::clamp<lua_Integer>(0, lua_tointeger(vm, -1), 4);
        lua_pop(vm, 1);
        field("text");
      }
      if (lua_isstring(vm, -1)) {
        auto text = QString::fromUtf8(lua_tostring(vm, -1));
        if (label->setValue(text)) {
          changed = true;
          int duration = label->property("fadeMs").toInt();
          if (animate && panel->isVisible())
            motion.play(label,
                        impact == 4 ? 540
                        : impact    ? 240
                                    : duration,
                        impact);
        }
      }
      lua_pop(vm, structured ? 2 : 1);
    }
  }
  lua_pop(vm, 1);

  return changed;
}

static Plugin *pluginFor(lua_State *l) {
  return static_cast<Plugin *>(lua_touserdata(l, lua_upvalueindex(1)));
}

void Plugin::bindApi() {
  lua_newtable(vm);
  auto bind = [&](const char *name, lua_CFunction fn, bool raw = false) {
    lua_pushlightuserdata(vm, this);
    lua_pushboolean(vm, raw);
    lua_pushcclosure(vm, fn, 2);
    lua_setfield(vm, -2, name);
  };
  auto subscribe = [](lua_State *l) {
    auto *p = pluginFor(l);
    if (!p->loading)
      return luaL_error(l, "Register subscriptions at startup");
    const char *event = luaL_checkstring(l, 1);
    luaL_checktype(l, 2, LUA_TFUNCTION);
    bool raw = lua_toboolean(l, lua_upvalueindex(2));
    if ((raw || (QString::fromUtf8(event) != "SettingsChanged" &&
                 QString::fromUtf8(event) != "Preview")) &&
        !(raw ? Api::rawEvents : Events::names())
             .contains(QString::fromUtf8(event)))
      return luaL_error(l, "Unknown event %s", event);
    lua_pushvalue(l, 2);
    auto key = QString::fromUtf8(event);
    if (raw)
      key.prepend("raw.");
    p->handlers[key].append(luaL_ref(l, LUA_REGISTRYINDEX));
    return 0;
  };
  bind("visibleWhen", [](lua_State *l) {
    auto *p = pluginFor(l);
    if (!p->loading || p->visibilityRule)
      return luaL_error(l, "Register one visibility rule at startup");
    luaL_checktype(l, 1, LUA_TFUNCTION);
    lua_pushvalue(l, 1);
    p->visibilityRule = luaL_ref(l, LUA_REGISTRYINDEX);
    return 0;
  });
  bind("setting", [](lua_State *l) {
    auto *p = pluginFor(l);
    const char *key = luaL_checkstring(l, 1);
    if (!p->settings.contains(key))
      return luaL_error(l, "Unknown setting %s", key);
    push(l, p->settings.value(key));
    return 1;
  });
  bind("registerCommand", [](lua_State *l) {
    auto *p = pluginFor(l);
    if (!p->loading)
      return luaL_error(l, "Register commands at startup");
    const char *name = luaL_checkstring(l, 1);
    const char *help = luaL_checkstring(l, 2);
    luaL_checktype(l, 3, LUA_TFUNCTION);
    static const QRegularExpression valid("^[a-z][a-z0-9_]*$");
    if (!valid.match(name).hasMatch() || p->consoleCommands.contains(name))
      return luaL_error(l, "Invalid or duplicate command %s", name);
    if (!lua_isnoneornil(l, 4)) {
      luaL_checktype(l, 4, LUA_TFUNCTION);
      lua_pushvalue(l, 4);
      p->completions.insert(name, luaL_ref(l, LUA_REGISTRYINDEX));
    }
    p->consoleCommands.insert(name, help);
    lua_pushvalue(l, 3);
    p->handlers["cmd." + QString::fromUtf8(name)].append(
        luaL_ref(l, LUA_REGISTRYINDEX));
    return 0;
  });
  lua_newtable(vm);
  bind("get", [](lua_State *l) {
    push(l, pluginFor(l)->storage.value(luaL_checkstring(l, 1)));
    return 1;
  });
  bind("set", [](lua_State *l) {
    auto *p = pluginFor(l);
    const char *key = luaL_checkstring(l, 1);
    if (!*key)
      return luaL_error(l, "Storage keys cannot be empty");
    int type = lua_type(l, 2);
    if (type != LUA_TNIL && type != LUA_TSTRING && type != LUA_TBOOLEAN &&
        !(type == LUA_TNUMBER && std::isfinite(lua_tonumber(l, 2))))
      return luaL_error(l, "Store a string, boolean, finite number or nil");
    QJsonValue value(QJsonValue::Undefined);
    if (type == LUA_TSTRING)
      value = QString::fromUtf8(lua_tostring(l, 2));
    if (type == LUA_TBOOLEAN)
      value = bool(lua_toboolean(l, 2));
    if (type == LUA_TNUMBER)
      value = lua_tonumber(l, 2);
    if (p->storage.value(key) != value) {
      p->storage.insert(key, value);
      if (p->storageChanged)
        p->storageChanged();
    }
    return 0;
  });
  bind("clearPrefix", [](lua_State *l) {
    auto *p = pluginFor(l);
    const auto prefix = QString::fromUtf8(luaL_checkstring(l, 1));
    if (prefix.isEmpty())
      return luaL_error(l, "Expected a nonempty storage prefix");
    int removed = 0;
    for (const auto &key : p->storage.keys()) {
      if (key.startsWith(prefix)) {
        p->storage.remove(key);
        ++removed;
      }
    }
    if (removed && p->storageChanged)
      p->storageChanged();
    lua_pushinteger(l, removed);
    return 1;
  });
  lua_setfield(vm, -2, "store");
  bind("on", subscribe);
  lua_newtable(vm);
  bind("on", subscribe, true);
  bind("state", [](lua_State *l) {
    auto &state = pluginFor(l)->api.state;
    if (state.isEmpty())
      return 0;
    push(l, state);
    return 1;
  });
  lua_setfield(vm, -2, "raw");
  bind("display", [](lua_State *l) {
    push(l, pluginFor(l)->api.display);
    return 1;
  });
  bind("player_id", [](lua_State *l) {
    const auto &id = pluginFor(l)->api.player;
    if (id.isEmpty())
      lua_pushnil(l);
    else
      lua_pushstring(l, id.toUtf8());
    return 1;
  });
  bind("me", [](lua_State *l) {
    auto &api = pluginFor(l)->api;
    if (api.me.isEmpty())
      return 0;
    push(l, Events::player(api, api.me));
    return 1;
  });
  bind("players", [](lua_State *l) {
    auto &api = pluginFor(l)->api;
    push(l, Events::players(api));
    return 1;
  });
  bind("match", [](lua_State *l) {
    auto &api = pluginFor(l)->api;
    push(l, Events::match(api));
    return 1;
  });
  bind("command", [](lua_State *l) {
    auto *p = pluginFor(l);
    const char *name = luaL_checkstring(l, 1);
    luaL_checktype(l, 2, LUA_TTABLE);
    QJsonObject args;
    lua_pushnil(l);
    while (lua_next(l, 2)) {
      if (lua_type(l, -2) != LUA_TSTRING) {
        lua_pushboolean(l, 0);
        lua_pushliteral(l, "Expected named fields");
        return 2;
      }
      auto key = QString::fromUtf8(lua_tostring(l, -2));
      switch (lua_type(l, -1)) {
      case LUA_TSTRING:
        args[key] = QString::fromUtf8(lua_tostring(l, -1));
        break;
      case LUA_TNUMBER:
        args[key] = lua_tonumber(l, -1);
        break;
      case LUA_TBOOLEAN:
        args[key] = bool(lua_toboolean(l, -1));
        break;
      default:
        lua_pushboolean(l, 0);
        lua_pushliteral(l, "Expected scalar fields");
        return 2;
      }
      lua_pop(l, 1);
    }
    auto error = p->commands && !p->loading
                     ? p->api.command(QString::fromUtf8(name), args)
                     : QString("Commands disabled");
    lua_pushboolean(l, error.isEmpty());
    lua_pushstring(l, error.toUtf8());
    return 2;
  });
  lua_setglobal(vm, "rl");
  static constexpr char helpers[] = R"lua(
    local function filter(role)
      local list = {}
      for _, p in ipairs(rl.players()) do
        if p[role] then list[#list+1] = p end
      end
      return list
    end
    function rl.opponents() return filter("isOpponent") end
    function rl.teammates() return filter("isTeammate") end
  )lua";
  if (luaL_dostring(vm, helpers))
    error = QString::fromUtf8(lua_tostring(vm, -1));
}

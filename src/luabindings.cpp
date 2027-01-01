#include "events.h"
#include "hudlabel.h"
#include "plugin.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QSet>
#include <QStyle>
#include <algorithm>
#include <cmath>
#include <lua.hpp>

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

Plugin::~Plugin() {
  if (vm)
    lua_close(vm);
}

void Plugin::loadScript(const QByteArray &code) {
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
                   "factory", "game", "data"}
           .contains(id) ||
       id.contains(' ') || id.contains('.'))) {
    error =
        "Choose a non-reserved plugin directory name without spaces or dots";
    return;
  }
  if (handlers.isEmpty() && !visibilityRule && !visibility.defaults) {
    error = "main.lua: Register an event, visibility rule or console command";
    return;
  }
  updateVisibility(Events::match(api));
}

// Reset button labels use the same argument keys as console completions.
static QMap<QString, QString> argumentMap(lua_State *vm) {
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
  return result;
}

QString Plugin::resetButton(const QString &argument) const {
  const auto text = resetButtons.value(argument).trimmed();
  return text.isEmpty() ? "Reset" : text;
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
  const auto result = argumentMap(vm);
  lua_pop(vm, 1);
  return result;
}

QString Plugin::confirmation(const QString &name, const QString &args) {
  if (!confirmations.contains(name) || !error.isEmpty())
    return {};
  resetBudget(vm);
  lua_rawgeti(vm, LUA_REGISTRYINDEX, confirmations.value(name));
  push(vm, args);
  const bool ok = !lua_pcall(vm, 1, 1, 0);
  // Failing to describe a destructive action must never bypass the prompt.
  QString prompt = "Run " + commandName(name) + "?";
  if (ok && lua_isnil(vm, -1))
    prompt.clear();
  else if (ok && lua_type(vm, -1) == LUA_TSTRING && lua_rawlen(vm, -1))
    prompt = QString::fromUtf8(lua_tostring(vm, -1));
  lua_pop(vm, 1);
  return prompt;
}

QString Plugin::runCommand(const QString &name, const QString &args) {
  if (!error.isEmpty())
    return error;
  if (!consoleCommands.contains(name))
    return "Unknown plugin command";
  QString reply;
  if (invoke(handlers.value("cmd." + name).first(), commandName(name), args,
             true, &reply))
    ++updates;
  return error.isEmpty() ? reply : error;
}

bool Plugin::invoke(int ref, const QString &handler, const QJsonValue &argument,
                    bool animate, QString *reply) {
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
          // The rule returned normally, so Lua has no error location to report.
          lua_Debug info{};
          lua_rawgeti(vm, LUA_REGISTRYINDEX, ref);
          lua_getinfo(vm, ">S", &info);
          error =
              QString("%1/main.lua:%2: rl.visibleWhen must return a boolean")
                  .arg(id)
                  .arg(info.linedefined);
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
      const bool changed = apply(animate);
      if (error.isEmpty())
        return changed;
    } else {
      error = QString::fromUtf8(lua_tostring(vm, -1));
      if (error.isEmpty())
        error = "Lua runtime error";
      lua_pop(vm, 1);
    }
  }
  error = handler + " — " + error;
  qWarning().noquote() << id << error;
  hide();
  return false;
}

bool Plugin::apply(bool animate) {
  bool changed = false;
  bool resize = false;
  if (lua_istable(vm, -1)) {
    // Visit only the returned updates. A typo should identify the callback
    // and the missing label instead of silently leaving stale text on screen.
    lua_pushnil(vm);
    while (lua_next(vm, -2)) {
      const auto key = lua_type(vm, -2) == LUA_TSTRING
                           ? QString::fromUtf8(lua_tostring(vm, -2))
                           : QString{};
      auto *label = labels.value(key);
      if (!label || !(lua_isstring(vm, -1) || lua_istable(vm, -1))) {
        error = !label ? "Unknown label '" + key + "'"
                       : "Expected text, a number or a table for label '" +
                             key + "'";
        lua_pop(vm, 2); // value and key
        break;
      }
      const bool wasCollapsed = label->collapsed();
      changed |= applyLabel(label, animate);
      resize |= wasCollapsed != label->collapsed();
      lua_pop(vm, 1);
    }
  }
  lua_pop(vm, 1);
  if (resize) {
    reflow();
    bool resizedArt = false;
    for (auto *label : labels) {
      const auto before = label->size();
      placeLabel(label);
      resizedArt |= before != label->size() && artwork.contains(label);
    }
    if (resizedArt)
      renderArt();
  }
  return changed;
}

// JSON counters arrive as Lua floats. Keep explicit strings (e.g. "01") intact.
static QString labelText(lua_State *vm) {
  if (lua_type(vm, -1) == LUA_TNUMBER) {
    int whole;
    const auto value = lua_tointegerx(vm, -1, &whole);
    if (whole)
      return QString::number(value);
  }
  return QString::fromUtf8(lua_tostring(vm, -1));
}

// A label accepts plain text or a table of fields. Leave its value on the
// stack so the caller can pop it the same way in both cases.
bool Plugin::applyLabel(HudLabel *label, bool animate) {
  bool changed = false;
  Preset preset = Preset::None;
  int durationMs = 0, delayMs = 0;
  bool hasValue = false;
  const bool structured = lua_istable(vm, -1);
  if (structured) {
    static const QSet<QString> fields{"text",      "state",      "visible",
                                      "fill",      "smoothMs",   "drainMs",
                                      "animation", "durationMs", "delayMs"};
    lua_pushnil(vm);
    while (lua_next(vm, -2)) {
      const auto key = lua_type(vm, -2) == LUA_TSTRING
                           ? QString::fromUtf8(lua_tostring(vm, -2))
                           : QString();
      lua_pop(vm, 1);
      if (!fields.contains(key)) {
        error = "Unknown property '" + key + "' on label '" +
                label->objectName() + "'";
        lua_pop(vm, 1);
        return false;
      }
    }
    auto field = [&](const char *key) {
      lua_pushstring(vm, key);
      lua_rawget(vm, -2);
    };
    auto milliseconds = [&](const char *key, int limit) {
      field(key);
      int value = std::clamp<lua_Integer>(lua_tointeger(vm, -1), 0, limit);
      lua_pop(vm, 1);
      return value;
    };
    field("visible");
    hasValue = lua_isboolean(vm, -1);
    if (lua_isboolean(vm, -1) &&
        label->isHidden() == bool(lua_toboolean(vm, -1))) {
      label->setVisible(lua_toboolean(vm, -1));
      changed = true;
    }
    lua_pop(vm, 1);
    field("state");
    if (lua_isstring(vm, -1)) {
      hasValue = true;
      auto state = QString::fromUtf8(lua_tostring(vm, -1));
      if (label->property("state").toString() != state) {
        label->setProperty("state", state);
        label->style()->unpolish(label);
        label->style()->polish(label);
        // Refresh the label's content rect when a state changes QSS padding.
        QEvent styleChange(QEvent::StyleChange);
        QCoreApplication::sendEvent(label, &styleChange);
        label->update();
        changed = true;
      }
    }
    lua_pop(vm, 1);
    field("fill");
    bool hasFill = lua_isnumber(vm, -1) && std::isfinite(lua_tonumber(vm, -1));
    double fill = hasFill ? qBound(0., lua_tonumber(vm, -1), 1.) : 0.;
    lua_pop(vm, 1);
    field("drainMs");
    if (hasFill || lua_isnumber(vm, -1)) {
      auto paint = [this, label](double value) {
        label->setProperty("fill", value);
        placeLabel(label);
      };
      const double current = label->property("fill").toDouble();
      const int drainMs =
          std::clamp<lua_Integer>(lua_tointeger(vm, -1), 0, 3600000);
      lua_pop(vm, 1);
      const int smoothMs = hasFill ? milliseconds("smoothMs", 1000) : 0;
      motion.meter(label, hasFill ? fill : current, animate ? drainMs : 0,
                   animate ? smoothMs : 0, paint);
      changed |= hasFill && fill != current;
      hasValue = true;
    } else
      lua_pop(vm, 1);
    field("animation");
    if (!lua_isnil(vm, -1) && !lua_isboolean(vm, -1)) {
      const auto name = lua_isstring(vm, -1) ? labelText(vm) : QString{};
      preset = animationPreset(name);
      if (preset == Preset::None)
        error = "Unknown animation '" + name + "' on label '" +
                label->objectName() + "'";
    }
    lua_pop(vm, 1);
    if (preset != Preset::None) {
      durationMs = milliseconds("durationMs", 2000);
      delayMs = milliseconds("delayMs", 1000);
    }
    field("text");
  }
  if (lua_isstring(vm, -1)) {
    hasValue = true;
    if (label->setValue(labelText(vm))) {
      changed = true;
      if (preset == Preset::None && label->property("fadeMs").toInt()) {
        preset = Preset::Fade;
        durationMs = label->property("fadeMs").toInt();
      }
    }
  }
  if (structured)
    lua_pop(vm, 1);
  // A standalone animation is an explicit trigger, including on static SVGs.
  // Repeated snapshots with unchanged values must not restart effects.
  if (animate && preset != Preset::None && (changed || !hasValue) &&
      label->isVisible()) {
    motion.play(label, preset, durationMs, delayMs);
    ++animations;
    changed = true;
  } else if (changed && label->graphicsEffect()) {
    motion.stop(label);
  }
  return changed;
}

static Plugin *pluginFor(lua_State *l) {
  return static_cast<Plugin *>(lua_touserdata(l, lua_upvalueindex(1)));
}

static QJsonObject &storeFor(lua_State *l) {
  return *static_cast<QJsonObject *>(lua_touserdata(l, lua_upvalueindex(2)));
}

// Inspect raw values only. Never invoke __pairs or __tostring from a log call.
namespace {
struct LogValues {
  QSet<const void *> parents;
  int remaining = 32;

  QString value(lua_State *l, int index, int depth = 0) {
    index = lua_absindex(l, index);
    switch (lua_type(l, index)) {
    case LUA_TBOOLEAN:
      return lua_toboolean(l, index) ? "true" : "false";
    case LUA_TNUMBER:
      if (lua_isinteger(l, index))
        return QString::number(lua_tointeger(l, index));
      return QString::number(lua_tonumber(l, index), 'g', 14);
    case LUA_TSTRING: {
      size_t size;
      const auto *bytes = lua_tolstring(l, index, &size);
      auto text = QString::fromUtf8(bytes, std::min<size_t>(size, 1024));
      if (size > 1024)
        text += "…";
      if (depth)
        return "\"" + text.replace("\\", "\\\\").replace("\"", "\\\"") + "\"";
      return text;
    }
    case LUA_TTABLE: {
      const auto *key = lua_topointer(l, index);
      if (parents.contains(key))
        return "<cycle>";
      if (depth >= 4 || remaining <= 0)
        return "{…}";
      parents.insert(key);
      QStringList fields;
      lua_pushnil(l);
      while (lua_next(l, index)) {
        if (remaining <= 0) {
          fields << "…";
          lua_pop(l, 2);
          break;
        }
        --remaining;
        auto name = value(l, -2, depth + 1);
        fields << name + ": " + value(l, -1, depth + 1);
        lua_pop(l, 1);
      }
      parents.remove(key);
      return "{" + fields.join(", ") + "}";
    }
    default:
      return QString::fromLatin1(luaL_typename(l, index));
    }
  }
};
} // namespace

void Plugin::logMessage(lua_State *l, QtMsgType level) {
  if (!logger.write || (level == QtDebugMsg && !logger.debug))
    return;
  if (!logWindow.isValid() || logWindow.hasExpired(999)) {
    logWindow.start();
    logCount = 0;
  }
  if (logCount > 10)
    return;
  QString line = "[" + id + "] ";
  if (++logCount > 10) {
    level = QtWarningMsg;
    line += "Log limit reached. Further messages suppressed for this second.";
  } else {
    LogValues values;
    for (int i = 1; i <= lua_gettop(l); ++i) {
      if (i > 1)
        line += ' ';
      if (i > 32 || line.size() >= 1024) {
        line += "…";
        break;
      }
      line += values.value(l, i);
    }
  }
  if (line.size() > 1024)
    line = line.left(1023) + "…";
  // Preserve a single console row and prevent terminal escape sequences.
  for (auto &ch : line)
    if (ch.category() == QChar::Other_Control || ch == QChar::LineSeparator ||
        ch == QChar::ParagraphSeparator || ch.category() == QChar::Other_Format)
      ch = ' ';
  logger.write(level, line);
}

void Plugin::bindApi() {
  lua_newtable(vm);
  auto bind = [&](const char *name, lua_CFunction fn, bool raw = false) {
    lua_pushlightuserdata(vm, this);
    lua_pushboolean(vm, raw);
    lua_pushcclosure(vm, fn, 2);
    lua_setfield(vm, -2, name);
  };
  auto bindLog = [&](const char *name, QtMsgType level) {
    lua_pushlightuserdata(vm, this);
    lua_pushinteger(vm, level);
    lua_pushcclosure(
        vm,
        [](lua_State *l) {
          const auto severity =
              static_cast<QtMsgType>(lua_tointeger(l, lua_upvalueindex(2)));
          pluginFor(l)->logMessage(l, severity);
          return 0;
        },
        2);
    lua_setfield(vm, -2, name);
  };
  bindLog("log", QtInfoMsg);
  bindLog("debug", QtDebugMsg);
  bindLog("warn", QtWarningMsg);
  bindLog("error", QtCriticalMsg);
  auto subscribe = [](lua_State *l) {
    auto *p = pluginFor(l);
    if (!p->loading)
      return luaL_error(l, "Register subscriptions at startup");
    const char *event = luaL_checkstring(l, 1);
    luaL_checktype(l, 2, LUA_TFUNCTION);
    bool raw = lua_toboolean(l, lua_upvalueindex(2));
    if (raw ? !Api::rawEvents.contains(event)
            : !Events::localEvents.contains(event) &&
                  !Events::names().contains(event))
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
  bind("confirmCommand", [](lua_State *l) {
    auto *p = pluginFor(l);
    const char *name = luaL_checkstring(l, 1);
    luaL_checktype(l, 2, LUA_TFUNCTION);
    if (!p->loading || !p->consoleCommands.contains(name) ||
        p->confirmations.contains(name))
      return luaL_error(
          l, "Register one confirmation after declaring command %s", name);
    lua_pushvalue(l, 2);
    p->confirmations.insert(name, luaL_ref(l, LUA_REGISTRYINDEX));
    return 0;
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
    if (!lua_isnoneornil(l, 5)) {
      if (QString::fromUtf8(name) != "reset")
        return luaL_error(l, "Button labels are only for reset commands");
      if (lua_type(l, 5) == LUA_TSTRING) {
        p->resetButtons[QString()] = QString::fromUtf8(lua_tostring(l, 5));
      } else {
        luaL_checktype(l, 5, LUA_TTABLE);
        lua_pushvalue(l, 5);
        p->resetButtons = argumentMap(l);
        lua_pop(l, 1);
      }
    }
    p->consoleCommands.insert(name, help);
    lua_pushvalue(l, 3);
    p->handlers["cmd." + QString::fromUtf8(name)].append(
        luaL_ref(l, LUA_REGISTRYINDEX));
    return 0;
  });
  lua_newtable(vm);
  auto bindStore = [&](QJsonObject &values) {
    auto bindValue = [&](const char *name, lua_CFunction fn) {
      lua_pushlightuserdata(vm, this);
      lua_pushlightuserdata(vm, &values);
      lua_pushcclosure(vm, fn, 2);
      lua_setfield(vm, -2, name);
    };
    bindValue("get", [](lua_State *l) {
      push(l, storeFor(l).value(luaL_checkstring(l, 1)));
      return 1;
    });
    bindValue("set", [](lua_State *l) {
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
      if (storeFor(l).value(key) != value) {
        storeFor(l).insert(key, value);
        if (&storeFor(l) == &p->storage && p->storageChanged)
          p->storageChanged();
      }
      return 0;
    });
    bindValue("clearPrefix", [](lua_State *l) {
      auto *p = pluginFor(l);
      const char *keyPrefix = luaL_checkstring(l, 1);
      if (!*keyPrefix)
        return luaL_error(l, "Expected a nonempty storage prefix");
      const auto prefix = QString::fromUtf8(keyPrefix);
      int removed = 0;
      for (const auto &key : storeFor(l).keys()) {
        if (key.startsWith(prefix)) {
          storeFor(l).remove(key);
          ++removed;
        }
      }
      if (removed && &storeFor(l) == &p->storage && p->storageChanged)
        p->storageChanged();
      lua_pushinteger(l, removed);
      return 1;
    });
  };
  bindStore(storage);
  lua_newtable(vm);
  bindStore(memory.session);
  lua_setfield(vm, -2, "session");
  lua_newtable(vm);
  bindStore(memory.match);
  lua_setfield(vm, -2, "match");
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
    const auto &playerId = pluginFor(l)->api.player;
    if (playerId.isEmpty())
      lua_pushnil(l);
    else
      lua_pushstring(l, playerId.toUtf8());
    return 1;
  });
  bind("me", [](lua_State *l) {
    const auto &game = pluginFor(l)->api;
    if (game.me.isEmpty())
      return 0;
    push(l, Events::player(game, game.me));
    return 1;
  });
  bind("players", [](lua_State *l) {
    const auto &game = pluginFor(l)->api;
    push(l, Events::players(game));
    return 1;
  });
  bind("recent_goals", [](lua_State *l) {
    push(l, pluginFor(l)->api.recentGoals);
    return 1;
  });
  bind("match", [](lua_State *l) {
    const auto &game = pluginFor(l)->api;
    push(l, Events::match(game));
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
    const auto reason = p->commands && !p->loading
                            ? p->api.command(QString::fromUtf8(name), args)
                            : QString("Commands disabled");
    lua_pushboolean(l, reason.isEmpty());
    lua_pushstring(l, reason.toUtf8());
    return 2;
  });
  lua_setglobal(vm, "rl");
  static constexpr char helpers[] = R"lua(
    local function playerKey(key)
      assert(type(key) == "string" and key ~= "", "Expected a nonempty player storage key")
      return assert(rl.player_id(), "Select an account first") .. "/" .. key
    end
    rl.store.player = {}
    function rl.store.player.get(key)
      if rl.player_id() then return rl.store.get(playerKey(key)) end
      return nil
    end
    function rl.store.player.set(key, value) rl.store.set(playerKey(key), value) end
    function rl.store.player.clearPrefix(prefix) return rl.store.clearPrefix(playerKey(prefix)) end
    function rl.store.player.clear()
      return rl.store.clearPrefix(assert(rl.player_id(), "Select an account first") .. "/")
    end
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

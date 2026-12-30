#pragma once
#include "focus.h"
#include <QJsonArray>
#include <QJsonObject>

namespace Focus {
inline bool gameWindow(const QJsonObject &window) {
  return window["mapped"].toBool(true) && !window["hidden"].toBool() &&
         (gameClass(window["class"].toString()) ||
          gameClass(window["initialClass"].toString()));
}

inline QString outputName(const QJsonArray &monitors, int id) {
  if (id < 0)
    return {};
  for (auto entry : monitors) {
    auto output = entry.toObject();
    if (output["id"].toInt(-1) == id && !output["disabled"].toBool())
      return output["name"].toString();
  }
  return {};
}

struct Workspace {
  QString name;
  bool focused = false;
};

// Workspace names work on both numbered and named Hyprland workspaces.
inline Workspace visibleWorkspace(const QJsonArray &monitors,
                                  const QString &target) {
  for (auto entry : monitors) {
    auto monitor = entry.toObject();
    if (monitor["name"].toString() != target)
      continue;
    if (!monitor["focused"].isBool() || monitor["disabled"].toBool() ||
        !monitor["specialWorkspace"].toObject()["name"].toString().isEmpty())
      return {};
    return {monitor["activeWorkspace"].toObject()["name"].toString(),
            monitor["focused"].toBool()};
  }
  return {};
}

inline bool gameOnWorkspace(const QJsonArray &clients,
                            const QString &workspace) {
  if (workspace.isEmpty())
    return false;
  int mostRecent = INT_MAX;
  bool game = false;
  for (auto entry : clients) {
    auto client = entry.toObject();
    if (client["workspace"].toObject()["name"].toString() != workspace ||
        !client["mapped"].toBool() || client["hidden"].toBool())
      continue;
    int rank = client["focusHistoryID"].toInt(-1);
    if (rank >= 0 && rank < mostRecent) {
      mostRecent = rank;
      game = gameWindow(client);
    }
  }
  return game;
}

// A returning pointer can land on Settings before Qt receives keyboard focus.
// Keep the panel mapped while the game is still frontmost underneath it.
inline Window workspaceFocus(const Workspace &workspace,
                             const QJsonArray &clients, bool panelVisible,
                             bool panelFocused) {
  if (!gameOnWorkspace(clients, workspace.name))
    return Window::Other;
  if (!workspace.focused)
    return Window::Passive;
  if (!panelVisible)
    return Window::Other;
  return panelFocused ? Window::Game : Window::Passive;
}
} // namespace Focus

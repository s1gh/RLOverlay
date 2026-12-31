#pragma once
#include <QColor>
#include <QString>

struct Theme {
  QString id, name;
  QString base, surface, hover, border, text, muted, accent, selected, warning,
      error;

  QString style(QString sheet) const {
    return sheet.replace("@base", base)
        .replace("@surface", surface)
        .replace("@hover", hover)
        .replace("@border", border)
        .replace("@text", text)
        .replace("@muted", muted)
        .replace("@accent", accent)
        .replace("@selected", selected)
        .replace("@warning", warning)
        .replace("@error", error);
  }
};

inline const Theme themes[] = {
    {"default", "RLOverlay", "#101a2a", "#1b293f", "#293e56", "#405674",
     "#eaf1fc", "#adc0d9", "#7ceacf", "#193a40", "#ffcc81", "#ffa9ad"},
    {"rose-pine", "Rosé Pine", "#191724", "#26233a", "#403d52", "#6e6a86",
     "#e0def4", "#b6b1cf", "#ebbcba", "#403449", "#f6c177", "#eb6f92"},
    {"mocha", "Catppuccin Mocha", "#1e1e2e", "#313244", "#45475a", "#6c7086",
     "#cdd6f4", "#bac2de", "#cba6f7", "#443959", "#f9e2af", "#f38ba8"},
};

struct Appearance {
  const Theme *theme = &themes[0];
  double consoleOpacity = .95;
  int settingsOpacity = 100;
  int widgetOpacity = 100;
};

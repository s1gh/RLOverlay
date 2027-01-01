#pragma once
#include <QColor>
#include <QString>

struct Theme {
  QString id, name;
  QString base, surface, hover, border, text, muted, accent, selected, warning,
      error, success;

  QString panelStyle(QString sheet) const {
#ifdef Q_OS_WIN
    // Keep keyboard focus visible without the native dotted focus rectangle.
    sheet += R"(
      QAbstractButton, QAbstractSlider, QAbstractScrollArea, QLineEdit {outline:none;}
      QPushButton[kind="nav"]:focus {background:rgba(128,128,128,32);}
      #surface QPushButton:focus, #surface #profile:focus {background:@hover;color:@text;}
      #closeSettings:focus {border-color:@accent;}
    )";
#endif
    return style(sheet);
  }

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
        .replace("@success", success)
        .replace("@error", error);
  }
};

inline const Theme themes[] = {
    {"default", "RLOverlay", "#101a2a", "#1b293f", "#293e56", "#405674",
     "#eaf1fc", "#adc0d9", "#7ceacf", "#193a40", "#ffcc81", "#ffa9ad",
     "#69e6ac"},
    {"rose-pine", "Rosé Pine", "#191724", "#26233a", "#403d52", "#6e6a86",
     "#e0def4", "#b6b1cf", "#ebbcba", "#403449", "#f6c177", "#eb6f92",
     "#9ed6b4"},
    {"mocha", "Catppuccin Mocha", "#1e1e2e", "#313244", "#45475a", "#6c7086",
     "#cdd6f4", "#bac2de", "#cba6f7", "#443959", "#f9e2af", "#f38ba8",
     "#a6e3a1"},
};

struct Appearance {
  const Theme *theme = &themes[0];
  double consoleOpacity = .90;
  int settingsOpacity = 95;
  int widgetOpacity = 95;
};

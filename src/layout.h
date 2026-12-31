#pragma once
#include "appearance.h"
#include <QIcon>
#include <QJsonObject>
#include <QMap>
#include <QRect>
#include <QSet>
#include <QWidget>
#include <functional>

class QLabel;
class QPushButton;

enum class ResizeMode { Proportional, Responsive, Stretch };

struct Placement {
  double x = 0, y = 0, scale = 1, scaleY = 1;
  bool hidden = false;
  bool operator==(const Placement &) const = default;
  static Placement fromRect(QRect rect, QSize screen, QSize base,
                            bool hidden = false);
  static QRect fitBase(QRect original, QSize monitor, QSize area);
  void multiplyScale(double factor);
  QRect rect(QSize screen, QSize base) const;
};

struct Item {
  QString id;
  QRect original;
  Placement place;
  QPixmap image;
  QString title;
  std::function<QPixmap(QRect)> render;
  ResizeMode resizeMode = ResizeMode::Proportional;
};

class LayoutStore {
  QString path, monitor, preset;
  QString key() const { return monitor + "/" + preset; }
  bool write(const QJsonObject &next);
  QJsonObject data;
  bool valid = true;

public:
  LayoutStore(QString path, QString monitor, QString name);
  Placement get(QString id, QRect original, QSize screen,
                ResizeMode mode = ResizeMode::Proportional) const;
  QString profile() const;
  bool saveProfile(const QString &name);
  QString name() const { return preset; }
  QMap<QString, QStringList> presets() const;
  LayoutStore forPreset(const QString &name) const;
  bool copyFrom(const QString &sourceMonitor);
  bool removePreset();
  bool resetAll();
  bool save(const QList<Item> &items, QString profile);
};

class Editor : public QWidget {
public:
  Editor(QSize screen, QList<Item> items, QString profile,
         const Theme &theme = themes[0]);
  void setTheme(const Theme &theme);
  std::function<bool(const QList<Item> &, QString)> save;
  std::function<void()> firstFrame;
  std::function<void()> done;
  void setProfile(QString name);
  void suspend();
  void finish(bool commit);
  void waitForHud(const QList<QWidget *> &widgets);
  void dismiss();
  void refreshSizes();
  void refit(QSize area);
  void refreshWidget(const QString &id, const QPixmap &image, QRect base = {});

protected:
  bool eventFilter(QObject *, QEvent *) override;
  void paintEvent(QPaintEvent *) override;
  void mousePressEvent(QMouseEvent *) override;
  void mouseMoveEvent(QMouseEvent *) override;
  void mouseReleaseEvent(QMouseEvent *) override;
  void keyPressEvent(QKeyEvent *) override;
  void closeEvent(QCloseEvent *) override;

private:
  Theme theme;
  QIcon eye, hidden;
  QSet<QObject *> pendingPaints;
  QList<Item> items;
  int selected = 0;
  Qt::Edges edges;
  QPoint origin;
  QRect start;
  bool dragging = false;
  int guideX = -1, guideY = -1;
  QString profile, warning;
  QWidget *bar, *controls;
  QLabel *title, *dimensions;
  QPushButton *visibility;
  void endDrag();
  void positionControls();
  void resetSelected(bool position);
  void toggleVisibility();
  QList<QList<Placement>> undo;
  QRect box(int i) const;
  void remember();
  void revert();
  void reset();
  void moveBar();
  void adjust(QRect rect, bool snap);
  Qt::Edges handle(QPoint p) const;
};

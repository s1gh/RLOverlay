#pragma once
#include <QJsonObject>
#include <QRect>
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
  QString path, group;
  QJsonObject data;
  bool valid = true;

public:
  LayoutStore(QString path, QString monitor, QString name);
  Placement get(QString id, QRect original, QSize screen,
                ResizeMode mode = ResizeMode::Proportional) const;
  QString profile() const;
  QStringList names(const QString &monitor) const;
  bool resetAll();
  bool save(const QList<Item> &items, QString profile);
};

class Editor : public QWidget {
public:
  Editor(QSize screen, QList<Item> items, QString profile);
  std::function<bool(const QList<Item> &, QString)> save;
  std::function<void()> firstFrame;
  std::function<void()> done;
  void setProfile(QString name);
  void suspend();
  void finish(bool commit);
  void refreshSizes();
  void refreshWidget(const QString &id, const QPixmap &image);

protected:
  void paintEvent(QPaintEvent *) override;
  void mousePressEvent(QMouseEvent *) override;
  void mouseMoveEvent(QMouseEvent *) override;
  void mouseReleaseEvent(QMouseEvent *) override;
  void keyPressEvent(QKeyEvent *) override;
  void closeEvent(QCloseEvent *) override;

private:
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

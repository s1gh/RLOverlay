#include "layout.h"
#include "check.h"
#include "motion.h"
#include <QApplication>
#include <QPaintEvent>
#include <QPushButton>
#include <QTemporaryDir>
#include <QtTest/QTest>

struct TrackedEditor : Editor {
  using Editor::Editor;
  QRegion painted;
  void paintEvent(QPaintEvent *event) override {
    painted += event->region();
    Editor::paintEvent(event);
  }
};

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QTemporaryDir tmp;
  auto path = tmp.filePath("layouts.json");
  LayoutStore store(path, "DP-2", "game");
  QSize canvas(1000, 700);
  QRect rect(100, 200, 200, 100);
  Item item{"test", rect, store.get("test", rect, canvas), QPixmap(rect.size()),
            {},     {}};
  item.image.fill(Qt::blue);
  // Moving must erase the previous frame and both ends of a changed guide
  // without invalidating unrelated areas of the desktop.
  {
    TrackedEditor view(canvas, {item}, "balanced");
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    QTest::mousePress(&view, Qt::LeftButton, {}, {130, 220});
    QCoreApplication::processEvents();
    auto moveTo = [&](QPoint to) {
      view.painted = {};
      QMouseEvent move(QEvent::MouseMove, to, view.mapToGlobal(to),
                       Qt::NoButton, Qt::LeftButton, {});
      QApplication::sendEvent(&view, &move);
      CHECK(QTest::qWaitFor([&] { return !view.painted.isEmpty(); }));
      CHECK(!view.painted.contains(QPoint(900, 600)));
    };
    moveTo({430, 220}); // Snap the center to x=499.
    CHECK(view.painted.contains(QPoint(96, 196)));
    CHECK(view.painted.contains(QPoint(603, 303)));
    CHECK(view.painted.contains(QPoint(499, 600)));
    moveTo({460, 220});
    CHECK(view.painted.contains(QPoint(499, 600)));
    moveTo({490, 220});
    CHECK(!view.painted.contains(QPoint(499, 600)));
    QTest::mouseRelease(&view, Qt::LeftButton, {}, {490, 220});
  }
  // Simulate a compositor reusing the previous translucent frame. Resetting
  // must erase the old widget, selection handles and attached controls.
  {
    Item moved = item;
    const QRect old(560, 380, 200, 100);
    moved.place = Placement::fromRect(old, canvas, rect.size());
    Editor view(canvas, {moved}, "balanced");
    view.show();
    CHECK(QTest::qWaitForWindowExposed(&view));
    auto *strip = view.findChild<QWidget *>("widgetTools");
    const auto previous = old.united(strip->geometry()).adjusted(-5, -5, 5, 5);
    QImage frame(canvas, QImage::Format_ARGB32_Premultiplied);
    frame.fill(Qt::transparent);
    view.render(&frame, {}, {}, QWidget::DrawChildren);
    CHECK(frame.pixelColor(old.center()) == QColor(Qt::blue));
    view.findChild<QPushButton *>("resetPosition")->click();
    view.render(&frame, {}, {}, QWidget::DrawChildren);
    CHECK(frame.pixelColor(rect.center()) == QColor(Qt::blue));
    QImage clean(canvas, frame.format());
    clean.fill(Qt::transparent);
    view.render(&clean, {}, {}, QWidget::DrawChildren);
    CHECK(frame.copy(previous) == clean.copy(previous));
  }
  CHECK(item.place.rect(canvas, rect.size()) == rect);
  CHECK(Placement::fitBase(rect, canvas, canvas) == rect);
  CHECK(Placement::fitBase(rect, canvas, {500, 350}) == QRect(50, 100, 100, 50));
  // A wider client still scales both axes equally and keeps edge anchors.
  CHECK(Placement::fitBase({800, 600, 200, 100}, canvas, {800, 350}) ==
        QRect(700, 300, 100, 50));
  auto edge = Placement::fromRect({800, 600, 200, 100}, canvas, rect.size());
  CHECK(edge.rect({3840, 2160}, rect.size()).bottomRight() ==
        QPoint(3839, 2159));
  CHECK(edge.rect({128, 72}, rect.size()).bottomRight() == QPoint(127, 71));
  Editor edit(canvas, {item}, "balanced");
  int saved = 0;
  edit.save = [&](auto draft, QString profile) {
    ++saved;
    return store.save(draft, profile);
  };
  edit.show();
  QTest::qWait(20);
  auto *toolbar = edit.findChild<QWidget *>("tools");
  CHECK(toolbar && toolbar->styleSheet().contains(themes[0].accent));
  edit.setTheme(themes[1]);
  CHECK(toolbar->styleSheet().contains(themes[1].accent));
  CHECK(edit.grab().toImage().pixelColor(rect.topLeft()) ==
        QColor(themes[1].accent));
  edit.setTheme(themes[0]);
  auto drag = [&](QPoint from, QPoint to) {
    QTest::mousePress(&edit, Qt::LeftButton, {}, from);
    QTest::mouseMove(&edit, to);
    QTest::mouseRelease(&edit, Qt::LeftButton, {}, to);
  };
  drag({130, 220}, {330, 320});
  edit.suspend();
  CHECK(saved == 0 && !edit.isVisible());
  edit.show();
  drag({499, 399}, {599, 449});
  QTest::keyClick(&edit, Qt::Key_Right);
  QTest::keyClick(&edit, Qt::Key_Z, Qt::ControlModifier);
  QTest::keyClick(&edit, Qt::Key_H);
  for (auto *b : edit.findChildren<QPushButton *>())
    if (b->text() == "Quality")
      b->click();
  QTest::keyClick(&edit, Qt::Key_Escape);
  CHECK(saved == 1 && !edit.isVisible());
  LayoutStore restored(path, "DP-2", "game");
  auto place = restored.get("test", rect, canvas);
  CHECK(place.hidden && restored.profile() == "quality");
  CHECK(restored.saveProfile("competitive"));
  LayoutStore changed(path, "DP-2", "game");
  CHECK(changed.profile() == "competitive" &&
        changed.get("test", rect, canvas) == place);
  CHECK(place.rect(canvas, rect.size()) == QRect(300, 300, 300, 150));
  CHECK(LayoutStore(path, "DP-3", "game").get("test", rect, canvas) ==
        item.place);
  CHECK(LayoutStore(path, "DP-2", "other").get("test", rect, canvas) ==
        item.place);
  // Copying adapts the relative position and keeps sizes, visibility and
  // animation preferences. Deletion only affects the destination monitor.
  LayoutStore other(path, "DP-3", "game");
  CHECK(other.saveProfile("balanced"));
  CHECK(!LayoutStore(path, "DP-3", "game").presets().contains("DP-3"));
  CHECK(other.copyFrom("DP-2"));
  CHECK(other.get("test", rect, canvas) == place);
  CHECK(other.profile() == "balanced");
  CHECK(other.get("test", rect, canvas).rect({1700, 1250}, rect.size()) ==
        QRect(600, 600, 300, 150));
  CHECK(!other.copyFrom("missing"));
  CHECK(other.removePreset());
  CHECK(!other.removePreset());
  CHECK(!LayoutStore(path, "DP-3", "game").presets().contains("DP-3"));
  CHECK(LayoutStore(path, "DP-2", "game").get("test", rect, canvas) == place);
  auto fallback = other.forPreset("default");
  CHECK(fallback.save({}, "competitive"));
  CHECK(!fallback.removePreset());
  edit.show();
  edit.finish(false);
  CHECK(saved == 1);
  // Shift changes only the dragged axis. A normal drag keeps the new ratio.
  QSize previewSize;
  item.render = [&](QRect bounds) {
    previewSize = bounds.size();
    return QPixmap(previewSize);
  };
  auto resize = [&](Editor &freeEdit, QPoint from, QPoint to,
                    Qt::KeyboardModifiers mods) {
    QTest::mousePress(&freeEdit, Qt::LeftButton, mods, from);
    QMouseEvent move(QEvent::MouseMove, to, freeEdit.mapToGlobal(to),
                     Qt::NoButton, Qt::LeftButton, mods);
    QApplication::sendEvent(&freeEdit, &move);
    QTest::mouseRelease(&freeEdit, Qt::LeftButton, mods, to);
  };
  Editor locked(canvas, {item}, "balanced");
  locked.show();
  // If focus changes swallow a release, hovering must not resize the widget.
  auto *lockedTools = locked.findChild<QWidget *>("widgetTools");
  QTest::mousePress(&locked, Qt::LeftButton, {}, {299, 299});
  CHECK(!lockedTools->isVisible());
  QPoint hoverAt(399, 299);
  QMouseEvent hover(QEvent::MouseMove, hoverAt, locked.mapToGlobal(hoverAt),
                    Qt::NoButton, Qt::NoButton, {});
  QApplication::sendEvent(&locked, &hover);
  CHECK(lockedTools->isVisible() && lockedTools->width() == 200);
  QTest::mouseRelease(&locked, Qt::LeftButton, {}, hoverAt);
  resize(locked, {299, 299}, {399, 299}, Qt::ShiftModifier);
  CHECK(previewSize == QSize(280, 140));
  locked.finish(false);
  item.resizeMode = ResizeMode::Stretch;
  Editor freeEdit(canvas, {item}, "balanced");
  freeEdit.save = [&](auto draft, QString profile) {
    return store.save(draft, profile);
  };
  freeEdit.show();
  QTest::qWait(20);
  resize(freeEdit, {299, 299}, {399, 299}, Qt::ShiftModifier);
  CHECK(previewSize == QSize(300, 100));
  resize(freeEdit, {399, 299}, {549, 349}, {});
  CHECK(previewSize == QSize(450, 150));
  QTest::keyClick(&freeEdit, Qt::Key_Right);
  freeEdit.finish(true);
  LayoutStore resized(path, "DP-2", "game");
  auto custom = resized.get("test", rect, canvas, ResizeMode::Stretch);
  CHECK(resized.get("test", rect, canvas, ResizeMode::Responsive) == custom);
  auto repaired = resized.get("test", rect, canvas);
  CHECK(repaired.scale == custom.scale && repaired.scaleY == repaired.scale);
  CHECK(repaired.x == custom.x && repaired.y == custom.y);
  CHECK(custom.rect(canvas, rect.size()) == QRect(101, 200, 450, 150));
  // Velocity at minimum width and maximum height must still be resizable.
  Item velocity = item;
  velocity.resizeMode = ResizeMode::Responsive;
  velocity.original = {100, 200, 324, 96};
  velocity.place = Placement::fromRect({100, 200, 162, 288}, canvas,
                                       velocity.original.size());
  Editor tall(canvas, {velocity}, "balanced");
  tall.show();
  resize(tall, {261, 487}, {321, 447}, {});
  CHECK(previewSize == QSize(222, 248));
  QTest::keyClick(&tall, Qt::Key_Z, Qt::ControlModifier);
  CHECK(previewSize == QSize(162, 288));
  resize(tall, {261, 340}, {341, 390}, {});
  CHECK(previewSize == QSize(242, 288));
  resize(tall, {200, 200}, {220, 260}, {});
  CHECK(previewSize == QSize(242, 228));
  tall.save = [&](const auto &draft, QString) {
    CHECK(draft[0].place.rect(canvas, velocity.original.size()) ==
          QRect(100, 260, 242, 228));
    return true;
  };
  tall.finish(true);

  // Both resets affect just the selected widget and preserve its visibility.
  Item second{"other", rect, edge, item.image, {}, {}};
  item.place = custom;
  item.place.hidden = true;
  Editor tools(canvas, {item, second}, "balanced");
  auto *panel = tools.findChild<QWidget *>("widgetTools");
  auto *size = tools.findChild<QPushButton *>("resetSize");
  auto *home = tools.findChild<QPushButton *>("resetPosition");
  auto *eye = tools.findChild<QPushButton *>("visibility");
  CHECK(panel && size && home && eye && !panel->isVisible());
  tools.show();
  QTest::qWait(10);
  CHECK(panel->isVisible() &&
        !panel->geometry().intersects(custom.rect(canvas, rect.size())));
  CHECK(panel->width() == 450 && panel->pos() == QPoint(101, 350));
  QTest::mousePress(&tools, Qt::LeftButton, {}, {200, 240});
  CHECK(!panel->isVisible());
  QTest::mouseRelease(&tools, Qt::LeftButton, {}, {200, 240});
  CHECK(panel->isVisible());
  auto checkDraft = [&](QRect expected, bool hidden) {
    bool checked = false;
    tools.save = [&](const auto &draft, QString) {
      CHECK(draft[0].place.rect(canvas, rect.size()) == expected);
      CHECK(draft[0].place.hidden == hidden && draft[1].place == edge);
      checked = true;
      return true;
    };
    tools.finish(true);
    CHECK(checked && !panel->isVisible());
    tools.show();
  };
  QTest::mouseClick(size, Qt::LeftButton);
  checkDraft({101, 200, 200, 100}, true);
  QTest::keyClick(&tools, Qt::Key_Z, Qt::ControlModifier);
  checkDraft({101, 200, 450, 150}, true);
  QTest::keyClick(&tools, Qt::Key_R);
  QTest::mouseClick(eye, Qt::LeftButton);
  checkDraft({101, 200, 200, 100}, false);
  QTest::mouseClick(home, Qt::LeftButton);
  checkDraft(rect, false);
  QTest::keyClick(&tools, Qt::Key_Z, Qt::ControlModifier);
  checkDraft({101, 200, 200, 100}, false);
  QTest::keyClick(&tools, Qt::Key_R, Qt::ShiftModifier);
  checkDraft(rect, false);
  QTest::keyClick(&tools, Qt::Key_Tab);
  CHECK(tools.rect().contains(panel->geometry()));
  CHECK(!panel->geometry().intersects(edge.rect(canvas, rect.size())));
  CHECK(panel->geometry().bottom() == 599);
  tools.suspend();
  CHECK(!panel->isVisible());
  Item above = item, below = item;
  above.place = Placement::fromRect({100, 100, 200, 100}, canvas, rect.size());
  below.place = Placement::fromRect({100, 300, 200, 100}, canvas, rect.size());
  item.place = Placement::fromRect(rect, canvas, rect.size());
  Editor stack(canvas, {item, above, below}, "balanced");
  stack.show();
  auto *tab = stack.findChild<QWidget *>("widgetTools");
  CHECK(tab->geometry().left() == rect.right() + 1);
  CHECK(tab->findChild<QPushButton *>("resetSize")->isVisible());
  Motion m;
  QLabel label;
  label.show();
  m.setProfile("competitive");
  m.play(&label, Preset::Fade, 50);
  CHECK(!label.graphicsEffect());
  m.setProfile("balanced");
  m.play(&label, Preset::Fade, 50);
  auto *effect = dynamic_cast<LabelEffect *>(label.graphicsEffect());
  CHECK(effect && effect->remaining > 0);
  m.play(&label, Preset::Pop, 60);
  CHECK(label.graphicsEffect() == effect);
  QTest::qWait(115);
  CHECK(effect->remaining == 0);

  // A new hit replaces a delayed effect. Hiding cancels it before the next
  // frame.
  m.play(&label, Preset::Burst, 400, 200);
  CHECK(!effect->isEnabled());
  m.play(&label, Preset::Shake, 400);
  CHECK(effect->preset == Preset::Shake && effect->isEnabled());
  label.hide();
  CHECK(QTest::qWaitFor([&] { return !effect->isEnabled(); }, 500));
  label.show();
  m.play(&label, Preset::SlideIn, 200, 100);
  CHECK(effect->remaining == 1.);
  CHECK(QTest::qWaitFor([&] { return effect->remaining < 1.; }, 500));
  m.setProfile("competitive");
  CHECK(!effect->isEnabled());
  m.setProfile("quality");
  label.setProperty("fill", 0.);
  auto paint = [&](double fill) { label.setProperty("fill", fill); };
  auto fill = [&] { return label.property("fill").toDouble(); };
  m.meter(&label, 1, 0, 500, paint);
  CHECK(QTest::qWaitFor([&] { return fill() > 0 && fill() < 1; }, 400));
  const double current = fill();
  m.meter(&label, 0, 0, 60, paint);
  CHECK(fill() == current);
  CHECK(QTest::qWaitFor([&] { return fill() == 0; }, 500));
}

#include "layout.h"
#include "motion.h"
#include <QApplication>
#include <QPushButton>
#include <QTemporaryDir>
#include <QtTest/QTest>

#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      qFatal("line %d %s", __LINE__, #x);                                      \
  } while (false)
int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QTemporaryDir tmp;
  auto path = tmp.filePath("layouts.json");
  LayoutStore store(path, "DP-2", "game");
  QSize canvas(1000, 700);
  QRect rect(100, 200, 200, 100);
  Item item{"test", rect, store.get("test", rect, canvas),
            QPixmap(rect.size())};
  item.image.fill(Qt::blue);
  CHECK(item.place.rect(canvas, rect.size()) == rect);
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
  CHECK(restored.save({}, "competitive"));
  LayoutStore changed(path, "DP-2", "game");
  CHECK(changed.profile() == "competitive" &&
        changed.get("test", rect, canvas) == place);
  CHECK(place.rect(canvas, rect.size()) == QRect(300, 300, 300, 150));
  CHECK(LayoutStore(path, "DP-3", "game").get("test", rect, canvas) ==
        item.place);
  CHECK(LayoutStore(path, "DP-2", "other").get("test", rect, canvas) ==
        item.place);
  edit.show();
  edit.finish(false);
  CHECK(saved == 1);
  // Shift changes only the dragged axis. A normal drag keeps the new ratio.
  QSize previewSize;
  item.render = [&](QRect bounds) {
    previewSize = bounds.size();
    return QPixmap(previewSize);
  };
  Editor freeEdit(canvas, {item}, "balanced");
  freeEdit.save = [&](auto draft, QString profile) {
    return store.save(draft, profile);
  };
  freeEdit.show();
  QTest::qWait(20);
  auto resize = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods) {
    QTest::mousePress(&freeEdit, Qt::LeftButton, mods, from);
    QMouseEvent move(QEvent::MouseMove, to, freeEdit.mapToGlobal(to),
                     Qt::NoButton, Qt::LeftButton, mods);
    QApplication::sendEvent(&freeEdit, &move);
    QTest::mouseRelease(&freeEdit, Qt::LeftButton, mods, to);
  };
  resize({299, 299}, {399, 299}, Qt::ShiftModifier);
  CHECK(previewSize == QSize(300, 100));
  resize({399, 299}, {549, 349}, {});
  CHECK(previewSize == QSize(450, 150));
  QTest::keyClick(&freeEdit, Qt::Key_Right);
  freeEdit.finish(true);
  auto custom = LayoutStore(path, "DP-2", "game").get("test", rect, canvas);
  CHECK(custom.rect(canvas, rect.size()) == QRect(101, 200, 450, 150));
  // Both resets affect just the selected widget and preserve its visibility.
  Item second{"other", rect, edge, item.image};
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
  tools.suspend();
  CHECK(!panel->isVisible());
  Motion m;
  QLabel label;
  m.setProfile("competitive");
  m.play(&label, 50, 0);
  CHECK(!label.graphicsEffect());
  m.setProfile("balanced");
  m.play(&label, 50, 0);
  auto *effect = dynamic_cast<LabelEffect *>(label.graphicsEffect());
  CHECK(effect && effect->remaining > 0);
  m.play(&label, 60, 0);
  CHECK(label.graphicsEffect() == effect);
  QTest::qWait(115);
  CHECK(effect->remaining == 0);
}

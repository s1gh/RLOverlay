#include "bindings.h"
#include <QFile>
#include <QTemporaryDir>

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition))                                                          \
      qFatal("Line %d: %s", __LINE__, #condition);                             \
  } while (false)

int main() {
  QTemporaryDir tmp;
  CHECK(tmp.isValid());
  const auto path = tmp.filePath("settings/shortcuts.json");
  ShortcutSettings settings(path);
  auto initial = settings.list();
  CHECK(settings.bindings()[0].trigger() == "CTRL+SHIFT+k");
  CHECK(!QFile::exists(path));
  CHECK(settings.change("console F2").isEmpty());
  CHECK(settings.change("overlay shift+ctrl+k").isEmpty());
  CHECK(settings.bindings()[1].text() == "Ctrl+Shift+K");
  CHECK(settings.change("edit super + alt + 1").isEmpty());
  CHECK(settings.bindings()[2].trigger() == "ALT+LOGO+1");
  CHECK(ShortcutSettings(path).list() == settings.list());
  auto before = settings.list();
  for (auto invalid :
       {"console Ctrl+Shift+K", "overlay F2", "edit", "missing F4", "edit F25",
        "edit Ctrl+Ctrl+E", "edit Shift+W", "console W", "edit Ctrl++",
        "console F1');os.exit()--", "edit Ctrl+X+F2"}) {
    CHECK(!settings.change(invalid).isEmpty());
    CHECK(settings.list() == before);
    CHECK(ShortcutSettings(path).list() == before);
  }
  CHECK(settings.change("edit off").isEmpty());
  CHECK(settings.change("overlay off").isEmpty());
  CHECK(ShortcutSettings(path).bindings()[1].key.isEmpty());
  CHECK(settings.change("console `").isEmpty());
  CHECK(settings.bindings()[0].trigger() == "grave");
  CHECK(settings.change("console |").isEmpty());
  CHECK(settings.bindings()[0].trigger() == "bar");
  CHECK(ShortcutSettings(path).bindings()[0].text() == "Bar");
  CHECK(!settings.change("edit Pipe").isEmpty());
  CHECK(settings.change("console Ctrl+|").isEmpty());
  CHECK(settings.bindings()[0].trigger() == "CTRL+bar");
  CHECK(settings.change("console pipe").isEmpty());
  CHECK(settings.bindings()[0].text() == "Bar");
  CHECK(settings.change("reset").isEmpty());
  CHECK(ShortcutSettings(path).list() == initial);
  QFile corrupt(path);
  CHECK(corrupt.open(QIODevice::WriteOnly));
  corrupt.write(R"({"console":"Ctrl+Shift+E"})");
  corrupt.close();
  CHECK(ShortcutSettings(path).list() == initial);
  ShortcutSettings blocked(path + "/cannot-write");
  CHECK(!blocked.change("edit F2").isEmpty());
  CHECK(blocked.list() == initial);
}

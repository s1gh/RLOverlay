#include "bindings.h"
#include "check.h"
#include <QFile>
#include <QTemporaryDir>

int main() {
  QTemporaryDir tmp;
  CHECK(tmp.isValid());
  const auto path = tmp.filePath("settings/shortcuts.json");
  ShortcutSettings settings(path);
  auto initial = settings.list();
  CHECK(settings.bindings()[0].trigger() == "F2");
  CHECK(settings.bindings()[1].trigger() == "F3");
  CHECK(settings.bindings()[2].trigger() == "F4");
  CHECK(!QFile::exists(path));
  for (const auto &binding : defaultBindings()) {
    const auto command = binding.name + " Ctrl+X";
    if (binding.name.startsWith("chat")) {
      CHECK(!settings.change(command).isEmpty());
      CHECK(ShortcutSettings(path).list() == initial);
    } else {
      CHECK(settings.change(command).isEmpty());
      CHECK(ShortcutSettings(path).list().contains(binding.name + "\tCtrl+X"));
      CHECK(settings.change("reset").isEmpty());
    }
  }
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
  CHECK(settings.bindings()[0].display() == "`");
  CHECK(settings.change("console |").isEmpty());
  CHECK(settings.bindings()[0].trigger() == "bar");
  CHECK(settings.arguments({"bind", "console"})["|"] == "Current shortcut");
  CHECK(settings.arguments({"bind", "unknown"}).isEmpty());
  CHECK(ShortcutSettings(path).bindings()[0].text() == "Pipe");
  CHECK(!settings.change("edit Pipe").isEmpty());
  CHECK(settings.change("console Ctrl+|").isEmpty());
  CHECK(settings.bindings()[0].text() == "Ctrl+Pipe");
  CHECK(settings.bindings()[0].display() == "Ctrl+|");
  CHECK(settings.list().contains("console\tCtrl+|"));
  CHECK(settings.bindings()[0].trigger() == "CTRL+bar");
  CHECK(settings.change("console pipe").isEmpty());
  CHECK(settings.bindings()[0].text() == "Pipe");
  CHECK(settings.change("console Bar").isEmpty());
  CHECK(settings.bindings()[0].key == "Bar");
  CHECK(settings.bindings()[0].text() == "Pipe");
  CHECK(settings.change("reset").isEmpty());
  CHECK(ShortcutSettings(path).list() == initial);
  CHECK(settings.bindings()[3].key.isEmpty());
  CHECK(settings.change("chat1 F8").isEmpty());
  CHECK(ShortcutSettings(path).bindings()[3].key == "F8");
  CHECK(!settings.change("chat2 F8").isEmpty());
  CHECK(!settings.change("chat2 Ctrl+F7").isEmpty());
  CHECK(!settings.change("chat3 Bar").isEmpty());
  CHECK(!settings.change("console F8").isEmpty());
  CHECK(settings.change("chat1 off").isEmpty());
  QFile corrupt(path);
  CHECK(corrupt.open(QIODevice::WriteOnly));
  corrupt.write(R"({"console":"F4"})");
  corrupt.close();
  CHECK(ShortcutSettings(path).list() == initial);
  ShortcutSettings blocked(path + "/cannot-write");
  CHECK(!blocked.change("edit F2").isEmpty());
  CHECK(blocked.list() == initial);
}

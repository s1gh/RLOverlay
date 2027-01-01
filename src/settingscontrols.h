#pragma once
#include "appearance.h"
#include "option.h"
#include <QBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <functional>
#include <memory>

class Updates;
class Plugins;
struct Release;

namespace SettingsControls {
void updateContent(QVBoxLayout *body, Updates &updates, const Plugins &plugins,
                   const Theme &theme, std::function<void(Release)> install);
QIcon switchIcon(const Theme &theme);
QPushButton *enableSwitch(const Theme &theme, const QString &id,
                          const QString &name, bool enabled,
                          std::function<void()> change);
QLabel *elidedLabel(const QString &text, const QString &style);
QLabel *label(const QString &text, const QString &style = {});
QPushButton *button(const QString &text, const QString &id,
                    std::function<void()> action, const QString &style = {});
QHBoxLayout *row(QBoxLayout *parent, const QString &title = {});
void separator(QBoxLayout *box);
QVBoxLayout *playerIntro(QVBoxLayout *body, int width);
QLineEdit *field(QHBoxLayout *line, const QString &value, const QString &id,
                 const QString &action, std::function<void(QString)> apply);
void optionRow(QVBoxLayout *box, QScrollArea *scroll, const QString &key,
               const PluginOption &option, const QJsonValue &value,
               std::function<void(QString)> change);
std::unique_ptr<QWidget> makePlayerNotice(const QString &shortcut,
                                          const Theme &theme);
} // namespace SettingsControls

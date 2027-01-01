#pragma once
#include "appearance.h"
#include "platform.h"
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QSettings>
#include <QTime>
#include <functional>

class Console final : public QWidget {
public:
  enum Level { Info, Warning, Error, Event, Command, Guide };
  explicit Console(const QString &file, QWidget *surface = nullptr);
  std::function<void(QString)> execute;
  std::function<QString(const QString &)> confirmation;
  bool resetPreferences();
  const Appearance &appearance() const { return look; }
  void setAppearance(const Appearance &next);
  // Complete the next token after these words. An empty key is a usage hint.
  std::function<QMap<QString, QString>(const QStringList &)> arguments;
  void fit(QSize screen);
  void toggle(bool motion);
  void resume();
  void releaseInput();
  void dismiss();
  bool isOpen() const { return isVisible() && !closing; }
  void write(QString message, Level level = Info);
  void showEvents(const QString &filter);
  void setConnection(QString text, bool warning = false);
  void setProfile(QString name, bool locked = false);
  void setPlugins(int count);
  void setPluginCommands(const QMap<QString, QString> &entries,
                         bool dev = false);

protected:
  bool eventFilter(QObject *, QEvent *) override;

private:
  struct CommandSpec {
    QString name, args, description;
    bool fromPlugin = false;
  };
  static const QList<CommandSpec> builtins;
  QList<CommandSpec> commands = builtins;
  QWidget *panel, *grip;
  QLineEdit *input, *search;
  QPlainTextEdit *log;
  QLabel *state, *plugins, *match;
  QPushButton *expand, *profileButton;
  QListWidget *profileMenu, *suggestions;
  int profileRow = 0;
  QPropertyAnimation slide;
  PanelInput panelInput{*this};
  QSettings prefs;
  QSize output;
  int widthPct, heightPct, pixels;
  Appearance look;
  bool connectionWarning = false;
  bool full, slideEnabled, motionAllowed = true, closing = false,
                           resizing = false;
  int dragY = 0, dragHeight = 0;
  QStringList history, options;
  int historyPos = 0, option = -1;
  QString draft, pendingCommand;
  QElapsedTimer requested;
  struct Entry {
    QTime time;
    QString text;
    Level level;
  };
  QList<Entry> pending;
  void flushLog();
  void append(QTextCursor &cursor, const Entry &entry);
  void submit();
  QString lastMessage;
  Level lastLevel = Info;
  int repeats = 0;
  QString argumentPrefix;
  QMap<QString, QString> argumentChoices;
  const QMap<QString, QString> &choices(const QString &prefix);
  QMap<QString, QString> loadChoices(const QStringList &words) const;
  void suggest();
  void unknownCommand(const QString &name);
  void showHelp(const QString &name);
  void find(bool backwards = false, bool restart = false);
  void configure(QString key, QString arg);
  void save();
  void style();
  void slideTo(bool open);
};

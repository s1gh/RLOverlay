#include "console.h"
#include "animationprofiles.h"
#include "platform.h"
#include <QBoxLayout>
#include <QFontDatabase>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTextBlock>
#include <algorithm>
#include <cmath>

const QList<Console::CommandSpec> Console::builtins = {
    {"help", "[command]", "Show commands or details for one command"},
    {"status", "", "Show connection, shortcuts and widget diagnostics"},
    {"game.info", "", "Inspect the latest game snapshot and start events"},
    {"settings", "", "Open overlay settings"},
    {"profile", "[competitive|balanced|quality]",
     "Show or change widget animations"},
    {"console.motion", "true|false",
     "Animate the console independently of widgets"},
    {"clear", "", "Clear the console log"},
    {"bind", "[action key | reset]",
     "List or change shortcuts. Try bind console F2 or "
     "bind edit off."},
    {"overlay.edit", "", "Move and resize widgets"},
    {"overlay.toggle", "", "Show or hide the HUD"},
    {"events.watch", "Name", "Inspect one event while the console is open"},
    {"events.stop", "", "Stop inspecting event data"},
    {"events.list", "", "List available Lua events"},
    {"plugin.list", "", "List installed plugins and their status"},
    {"plugin.reload", "[id]", "Reload one or all enabled plugins"},
    {"plugin.enable", "id", "Enable a plugin"},
    {"plugin.disable", "id", "Disable a plugin"},
    {"plugin.settings", "id", "List a plugin's current settings"},
    {"plugin.set", "id key value", "Change a plugin setting"},
    {"plugin.data", "id", "Show saved key count, size and storage file"},
    {"plugin.data.reset", "id", "Clear one plugin's data for all accounts"},
    {"plugin.reset", "id", "Restore default settings for one plugin"},
    {"player.list", "", "List detected player accounts"},
    {"player.select", "N", "Select a row from player.list"},
    {"player.status", "", "Show the selected player"},
    {"player.opponents", "", "Show previous meetings with opponents"},
    {"player.history.reset", "",
     "Clear the selected player's encounter history"},
    {"factory.reset", "",
     "Reset RLOverlay and exit. Test modes reset test data only"},
    {"player.clear", "", "Clear the selected player"},
    {"console.width", "30–100", "Set centered width in percent"},
    {"console.height", "20–95", "Set height in percent"},
    {"console.opacity", "0.4–1", "Set background opacity"},
    {"console.font_size", "11–28", "Set text size in pixels"},
    {"console.fullwidth", "true|false", "Toggle edge-to-edge width"},
    {"quit", "", "Exit RLOverlay"}};
namespace {
QFont uiFont() { return QFontDatabase::systemFont(QFontDatabase::GeneralFont); }

class MenuRows final : public QStyledItemDelegate {
public:
  using QStyledItemDelegate::QStyledItemDelegate;
  const Theme *theme = &themes[0];
  bool profiles = false;
  int column = 0;
  QFont detailFont;

  void paint(QPainter *p, const QStyleOptionViewItem &opt,
             const QModelIndex &index) const override {
    p->save();
    const bool selected = opt.state & QStyle::State_Selected;
    const bool hovered = profiles && (opt.state & QStyle::State_MouseOver);
    if (selected || hovered) {
      p->setPen(Qt::NoPen);
      p->setBrush(QColor(selected ? theme->selected : theme->hover));
      p->drawRoundedRect(opt.rect, 4, 4);
    }
    auto area = opt.rect.adjusted(10, 0, -10, 0);
    const auto key = index.data(Qt::UserRole).toString();
    const auto value = profiles ? profileTitle(key) : key.section(' ', -1);
    if (!value.isEmpty()) {
      p->setFont(opt.font);
      p->setPen(QColor(selected ? theme->accent : theme->text));
      p->drawText(
          area, Qt::AlignVCenter | Qt::AlignLeft,
          opt.fontMetrics.elidedText(value, Qt::ElideRight, area.width()));
      if (!profiles)
        area.setLeft(area.left() + column + 20);
    }
    if (area.width() > 0) {
      p->setFont(profiles ? opt.font : detailFont);
      p->setPen(QColor(selected ? theme->text : theme->muted));
      p->drawText(
          area, Qt::AlignVCenter | (profiles ? Qt::AlignRight : Qt::AlignLeft),
          p->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight,
                                      area.width()));
    }
    p->restore();
  }
};

class Prompt final : public QLineEdit {
public:
  QColor hint;
  QString suffix;
  QRect suffixRect() const {
    return {cursorRect().center().x() + 1, 0,
            fontMetrics().horizontalAdvance(suffix) + 2, height()};
  }
  void mousePressEvent(QMouseEvent *event) override {
    if (event->button() == Qt::LeftButton && !suffix.isEmpty() &&
        cursorPosition() == text().size() && !hasSelectedText() &&
        suffixRect().contains(event->position().toPoint())) {
      const auto completion = suffix;
      insert(completion);
      return;
    }
    QLineEdit::mousePressEvent(event);
  }
  void paintEvent(QPaintEvent *event) override {
    QLineEdit::paintEvent(event);
    if (suffix.isEmpty() || hasSelectedText() ||
        cursorPosition() != text().size())
      return;
    QPainter p(this);
    p.setPen(hint);
    p.drawText(suffixRect(), Qt::AlignVCenter | Qt::AlignLeft, suffix);
  }
};
} // namespace

Console::Console(const QString &file, QWidget *surface)
    : QWidget(surface), prefs(file, QSettings::IniFormat) {
  // Opening Settings first must not show the console with its parent.
  hide();
  widthPct = qBound(30, prefs.value("width", 65).toInt(), 100);
  heightPct = qBound(20, prefs.value("height", 45).toInt(), 95);
  pixels = qBound(11, prefs.value("font_size", 16).toInt(), 28);
  for (const auto &theme : themes)
    if (theme.id == prefs.value("theme").toString())
      look.theme = &theme;
  look.consoleOpacity =
      qBound(.4, prefs.value("opacity", look.consoleOpacity).toDouble(), 1.);
  look.settingsOpacity = qBound(
      40, prefs.value("settingsOpacity", look.settingsOpacity).toInt(), 100);
  look.widgetOpacity =
      qBound(10, prefs.value("widgetOpacity", look.widgetOpacity).toInt(), 100);
  slideEnabled = prefs.value("motion", true).toBool();
  full = prefs.value("fullwidth", false).toBool();
  panel = new QWidget(this);
  panel->setObjectName("surface");
  panel->setAttribute(Qt::WA_StyledBackground);
  auto *stack = new QVBoxLayout(panel);
  stack->setContentsMargins(0, 0, 0, 0);
  stack->setSpacing(0);
  auto *head = new QHBoxLayout;
  head->setContentsMargins(20, 10, 14, 10);
  head->setSpacing(12);
  auto label = [](QString text, QString name) {
    auto *out = new QLabel(text);
    out->setObjectName(name);
    out->setTextFormat(Qt::PlainText);
    return out;
  };
  head->addWidget(label(">_", "mark"));
  head->addWidget(label("RLOverlay", "brand"));
  head->addWidget(label("Console", "subtitle"));
  head->addStretch();
  state = label("", "state");
  plugins = label("", "plugins");
  head->addWidget(state);
  head->addWidget(plugins);
  auto button = [&](QString text, QString tip, auto fn) {
    auto *b = new QPushButton(text);
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    b->setFocusPolicy(Qt::NoFocus);
    b->setCursor(Qt::PointingHandCursor);
    connect(b, &QPushButton::clicked, this, fn);
    head->addWidget(b);
    return b;
  };
  auto openSearch = [this] {
    search->parentWidget()->show();
    search->setFocus();
    search->selectAll();
  };
  // Keep the dropdown on the console surface. A native popup grabs the
  // pointer, so another click on the opener may never reach the button.
  profileButton = button("", "Widget animation profile", [this] {
    if (profileMenu->isVisible()) {
      profileMenu->hide();
      input->setFocus();
      return;
    }
    profileMenu->move(profileButton->x(),
                      profileButton->geometry().bottom() + 5);
    profileMenu->setCurrentRow(profileRow);
    profileMenu->raise();
    profileMenu->show();
    profileMenu->setFocus();
  });
  profileButton->setObjectName("profile");
  profileMenu = new QListWidget(panel);
  profileMenu->setObjectName("profiles");
  profileMenu->hide();
  profileMenu->setFixedSize(208, 112);
  auto *profileRows = new MenuRows(profileMenu);
  profileRows->profiles = true;
  profileMenu->setItemDelegate(profileRows);
  profileMenu->setMouseTracking(true);
  profileMenu->setCursor(Qt::PointingHandCursor);
  profileMenu->installEventFilter(this);
  for (const auto &name : animationProfiles) {
    const int fps = profileFps(name);
    const auto detail = fps ? QString::number(fps) + " FPS" : QString("Off");
    auto *item = new QListWidgetItem(detail, profileMenu);
    item->setData(Qt::AccessibleTextRole, profileTitle(name) + " " + detail);
    item->setSizeHint({198, 34});
    item->setData(Qt::UserRole, name);
  }
  auto choose = [this](QListWidgetItem *item) {
    if (!profileMenu->isVisible())
      return;
    profileMenu->hide();
    if (execute)
      execute("profile " + item->data(Qt::UserRole).toString());
    input->setFocus();
  };
  connect(profileMenu, &QListWidget::itemClicked, this, choose);
  connect(profileMenu, &QListWidget::itemActivated, this, choose);
  setProfile("balanced");
  button("Settings", "Open overlay settings", [this] {
    if (execute)
      execute("settings");
  })->setObjectName("openSettings");
  button("Find", "Search log (Ctrl+F)", openSearch);
  expand = button("", "Toggle full width (F11)", [this] {
    configure("console.fullwidth", full ? "false" : "true");
  });
  button("×", "Close console (Esc)", [this] {
    slideTo(false);
  })->setObjectName("close");
  stack->addLayout(head);
  auto *findBar = new QWidget;
  auto *findRow = new QHBoxLayout(findBar);
  findRow->setContentsMargins(20, 2, 20, 8);
  search = new QLineEdit;
  search->setObjectName("search");
  search->setPlaceholderText("Search the log");
  search->setToolTip(
      "Enter finds the next match. Shift+Enter finds the previous one.");
  search->setClearButtonEnabled(true);
  match = label("", "match");
  findRow->addWidget(search);
  findRow->addWidget(match);
  stack->addWidget(findBar);
  findBar->hide();
  log = new QPlainTextEdit;
  log->setReadOnly(true);
  log->setMaximumBlockCount(100);
  log->setUndoRedoEnabled(false);
  log->setObjectName("log");
  log->setFocusPolicy(Qt::ClickFocus);
  stack->addWidget(log, 1);
  // Float over the log so typing never resizes or scrolls the output.
  suggestions = new QListWidget(log);
  suggestions->setObjectName("suggestions");
  suggestions->setItemDelegate(new MenuRows(suggestions));
  suggestions->setFocusPolicy(Qt::NoFocus);
  suggestions->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  suggestions->setCursor(Qt::PointingHandCursor);
  suggestions->hide();
  connect(suggestions, &QListWidget::itemClicked, this,
          [this](QListWidgetItem *item) {
            const auto command = item->data(Qt::UserRole).toString();
            if (command.isEmpty())
              return;
            input->setText(command);
            input->setFocus();
            suggestions->hide();
          });
  log->installEventFilter(this);
  auto *line = new QHBoxLayout;
  line->setContentsMargins(20, 8, 20, 4);
  line->setSpacing(10);
  line->addWidget(label("❯", "mark"));
  input = new Prompt;
  input->setObjectName("command");
  input->setPlaceholderText("Enter a command or type help");
  input->setMaxLength(1024);
  line->addWidget(input, 1);
  auto *run = new QPushButton("↵  Run");
  run->setFocusPolicy(Qt::NoFocus);
  run->setCursor(Qt::PointingHandCursor);
  connect(run, &QPushButton::clicked, this, &Console::submit);
  line->addWidget(run);
  stack->addLayout(line);
  auto *hint = label("Tab  Complete     ↑ ↓  History     Ctrl+F  Find     F11  "
                     "Width     Esc  Close",
                     "hint");
  hint->setMinimumWidth(0);
  hint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  stack->addWidget(hint);
  grip = new QWidget;
  grip->setObjectName("grip");
  grip->setFixedHeight(14);
  grip->setCursor(Qt::SizeVerCursor);
  grip->setToolTip("Drag to resize");
  auto *handle = new QHBoxLayout(grip);
  handle->setContentsMargins(0, 3, 0, 6);
  auto *stripe = label("", "stripe");
  stripe->setFixedSize(58, 4);
  stripe->setAttribute(Qt::WA_TransparentForMouseEvents);
  handle->addWidget(stripe);
  stack->addWidget(grip);
  for (QObject *control : QList<QObject *>{input, search, grip})
    control->installEventFilter(this);
  connect(input, &QLineEdit::returnPressed, this, &Console::submit);
  connect(input, &QLineEdit::textChanged, this, &Console::suggest);
  connect(input, &QLineEdit::textEdited, this,
          [this] { historyPos = history.size(); });
  connect(search, &QLineEdit::textChanged, this, [this] { find(false, true); });
  new QShortcut(QKeySequence::Find, this, openSearch);
  new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_L), this, [this] {
    log->clear();
    match->clear();
  });
  new QShortcut(QKeySequence(Qt::Key_F11), this, [this] { expand->click(); });
  new QShortcut(QKeySequence(Qt::Key_Escape), this, [this, findBar] {
    if (profileMenu->isVisible()) {
      profileMenu->hide();
      input->setFocus();
    } else if (findBar->isVisible()) {
      search->clear();
      findBar->hide();
      input->setFocus();
    } else
      slideTo(false);
  });
  slide.setTargetObject(panel);
  slide.setPropertyName("pos");
  connect(&slide, &QPropertyAnimation::finished, this, [this] {
    if (closing)
      dismiss();
  });
  style();
  suggest();
}

void Console::setAppearance(const Appearance &next) {
  if (look.theme != next.theme) {
    // Log fragments keep explicit colors. Recolor the bounded history once
    // when changing theme, without rebuilding it or losing the selection.
    const auto &old = *look.theme;
    const auto &now = *next.theme;
    const QMap<QString, QString> colors{{old.muted, now.muted},
                                        {old.text, now.text},
                                        {old.accent, now.accent},
                                        {old.warning, now.warning},
                                        {old.error, now.error}};
    QTextCursor cursor(log->document());
    cursor.beginEditBlock();
    for (auto block = log->document()->begin(); block.isValid();
         block = block.next()) {
      for (auto it = block.begin(); !it.atEnd(); ++it) {
        const auto fragment = it.fragment();
        auto color =
            colors.value(fragment.charFormat().foreground().color().name());
        if (color.isEmpty())
          continue;
        QTextCharFormat format;
        format.setForeground(QColor(color));
        cursor.setPosition(fragment.position());
        cursor.setPosition(fragment.position() + fragment.length(),
                           QTextCursor::KeepAnchor);
        cursor.mergeCharFormat(format);
      }
    }
    cursor.endEditBlock();
  }
  const bool restyle =
      look.theme != next.theme || look.consoleOpacity != next.consoleOpacity;
  look = next;
  if (restyle)
    style();
  save();
}

void Console::style() {
  const auto &theme = *look.theme;
  QColor background(look.theme == &themes[0] ? QString("#0c1320") : theme.base);
  background.setAlphaF(look.consoleOpacity);
  panel->setStyleSheet(theme
                           .panelStyle(R"(
    #surface { background:%1;border:1px solid @border;border-top:none;border-bottom-left-radius:14px;border-bottom-right-radius:14px; }
    QLabel,QPushButton {font-size:14px;font-weight:600;color:@muted;background:transparent;}
    #brand {font-size:16px;color:@text;}
    #mark {color:@accent;font-size:20px;}
    #state {color:@accent;}
    #plugins {padding-right:10px;}
    QPushButton {padding:6px 9px;border-radius:5px;}
    QPushButton:hover {background:@hover;color:@text;}
    #profile {background:@selected;color:@accent;border:1px solid @border;padding:5px 10px;}
    #profile:hover {background:@hover;}
    #profile:disabled {background:@surface;color:@muted;border-color:@border;}
    #profiles {background:@surface;color:@text;border:1px solid @border;padding:4px;font-size:14px;font-weight:600;outline:none;}
    #close {font-size:19px;padding:2px 7px;}
    QPlainTextEdit,QLineEdit {background:transparent;color:@text;border:none;selection-background-color:@hover;selection-color:@text;}
    #log {border-top:1px solid @border;border-bottom:1px solid @border;padding:10px 16px;}
    #suggestions {background:@surface;color:@muted;border:1px solid @border;border-radius:7px;outline:none;padding:4px;}
    #search {background:@surface;border-radius:5px;padding:5px 9px;}
    #command {padding:5px 0;}
    #hint {font-size:13px;font-weight:400;color:@muted;padding:0 20px 0 46px;}
    #stripe {background:@muted;border-radius:2px;}
    QScrollBar:vertical {background:transparent;width:7px;}
    QScrollBar::handle:vertical {background:@border;min-height:25px;border-radius:4px;}
    QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical {height:0;}
  )")
                           .arg(background.name(QColor::HexArgb)));
  state->setStyleSheet("color:" +
                       (connectionWarning ? theme.warning : theme.accent));
  static_cast<Prompt *>(input)->hint = QColor(theme.muted);
  QFont font;
  font.setFamilies({"JetBrains Mono", "Cascadia Mono", "Consolas",
                    "DejaVu Sans Mono", "monospace"});
  font.setStyleHint(QFont::Monospace);
  font.setPixelSize(pixels);
  log->setFont(font);
  input->setFont(font);
  auto body = uiFont();
  body.setPixelSize(pixels);
  search->setFont(body);
  log->setTabStopDistance(QFontMetricsF(font).horizontalAdvance('M') * 31);
  font.setPixelSize(qBound(12, pixels - 2, 20));
  suggestions->setFont(font);
  static_cast<MenuRows *>(profileMenu->itemDelegate())->theme = look.theme;
  auto *rows = static_cast<MenuRows *>(suggestions->itemDelegate());
  rows->theme = look.theme;
  rows->detailFont = uiFont();
  rows->detailFont.setPixelSize(font.pixelSize());
}

void Console::fit(QSize screen) {
  profileMenu->hide();
  output = screen;
  int w = full ? screen.width()
               : qBound(qMin(620, screen.width()),
                        qRound(screen.width() * widthPct / 100.),
                        qMin(1800, screen.width()));
  int h = qBound(qMin(215 + pixels * 2, screen.height()),
                 qRound(screen.height() * heightPct / 100.), screen.height());
  bool shown = isVisible();
  slide.stop();
  closing = false;
  setFixedSize(w, h);
  panel->setGeometry(rect());
  expand->setText(full ? "Center" : "Full width");
  panel->findChild<QLabel *>("subtitle")->setVisible(w >= 945);
  plugins->setVisible(w >= 855);
  state->setVisible(w >= 755);
  // Resolve font metrics and child sizes before the first shortcut press.
  panel->layout()->activate();
  panelInput.place(screen, {(screen.width() - w) / 2, 0});
  if (shown && !isVisible())
    panelInput.open(input);
}
void Console::setConnection(QString text, bool warning) {
  state->setText("●  " + text);
  connectionWarning = warning;
  state->setStyleSheet("color:" +
                       (warning ? look.theme->warning : look.theme->accent));
}
void Console::setPluginCommands(const QMap<QString, QString> &entries,
                                bool dev) {
  argumentPrefix.clear();
  findChild<QPushButton *>("openSettings")->setVisible(!dev);
  commands = builtins;
  if (dev) {
    commands.removeIf([](const CommandSpec &c) {
      return c.name == "settings" || c.name == "plugin.enable" ||
             c.name == "plugin.disable" || c.name == "plugin.reload" ||
             c.name == "plugin.data.reset" || c.name == "factory.reset";
    });
    commands.append(
        {"plugin.preview", "id|stop", "Preview one widget and reload on save"});
    commands.append({"events.emit", "Name [JSON]",
                     "Simulate a Stats API packet in the preview"});
  }
  for (auto it = entries.cbegin(); it != entries.cend(); ++it)
    commands.append({it.key(), "[args]", it.value(), true});
  suggest();
}
void Console::setProfile(QString name, bool locked) {
  for (int row = 0; row < profileMenu->count(); ++row)
    if (profileMenu->item(row)->data(Qt::UserRole) == name)
      profileRow = row;
  profileButton->setText(profileTitle(name) + (locked ? "" : "  ▾"));
  profileButton->setEnabled(!locked);
  profileButton->setToolTip(locked ? "Widget animations disabled at launch"
                                   : "Widget animation profile");
}
void Console::setPlugins(int count) {
  plugins->setText(QString::number(count) +
                   (count == 1 ? " plugin" : " plugins"));
}
void Console::toggle(bool motion) {
  motionAllowed = motion;
  slideTo(!isVisible() || closing);
}
void Console::resume() {
  // Place the panel before mapping it so even the first frame is stationary.
  panel->move(0, 0);
  panelInput.open(input);
  flushLog();
}
void Console::releaseInput() {
  panelInput.release();
  pendingCommand.clear();
  resizing = false;
}
void Console::dismiss() {
  pendingCommand.clear();
  profileMenu->hide();
  resizing = false;
  slide.stop();
  closing = false;
  hide();
  search->clear();
  search->parentWidget()->hide();
}
void Console::slideTo(bool open) {
  if (!open)
    pendingCommand.clear();
  slide.stop();
  closing = !open;
  if (open) {
    if (!isVisible())
      panel->move(0, -height());
    panelInput.open(input);
    flushLog();
  }
  auto end = QPoint(0, open ? 0 : -height());
  if (!motionAllowed || !slideEnabled) {
    panel->move(end);
    if (!open)
      dismiss();
    return;
  }
  slide.setDuration(open ? 180 : 130);
  slide.setEasingCurve(open ? QEasingCurve::OutCubic : QEasingCurve::InCubic);
  slide.setStartValue(panel->pos());
  slide.setEndValue(end);
  slide.start();
}
void Console::write(QString message, Level level) {
  if (pending.size() >= 20)
    pending.removeFirst();
  pending.append(Entry{QTime::currentTime(), std::move(message), level});
  if (isVisible())
    flushLog();
}

void Console::flushLog() {
  if (pending.isEmpty())
    return;
  auto *scroll = log->verticalScrollBar();
  bool follow =
      scroll->value() >= scroll->maximum() - 1 && !search->isVisible();
  QTextCursor cursor(log->document());
  cursor.movePosition(QTextCursor::End);
  // Lay out and scroll the hidden backlog once when the console opens.
  cursor.beginEditBlock();
  for (const auto &entry : std::as_const(pending))
    append(cursor, entry);
  cursor.endEditBlock();
  pending.clear();
  if (follow)
    scroll->setValue(scroll->maximum());
}

void Console::append(QTextCursor &cursor, const Entry &entry) {
  // Keep commands and inspected JSON distinct, even when identical.
  const bool fold = entry.level != Command && entry.level != Event &&
                    !entry.text.isEmpty() && !entry.text.contains('\n');
  if (fold && lastLevel == entry.level && lastMessage == entry.text &&
      !log->document()->isEmpty() && !search->isVisible()) {
    cursor.movePosition(QTextCursor::StartOfBlock, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    ++repeats;
  } else {
    if (!log->document()->isEmpty())
      cursor.insertBlock();
    repeats = 1;
  }
  lastLevel = entry.level;
  lastMessage = fold ? entry.text : QString();
  QTextCharFormat time, body, code;
  time.setForeground(QColor(look.theme->muted));
  time.setProperty(QTextFormat::FontPixelSize, qMax(11, pixels - 3));
  body.setFontFamilies(uiFont().families());
  body.setForeground(QColor(look.theme->text));
  code.setForeground(QColor(look.theme->accent));
  cursor.insertText(entry.time.toString("HH:mm:ss") + "   ", time);
  if (entry.level == Command)
    cursor.insertText("❯ " + entry.text, code);
  else if (entry.level == Event) {
    code.setForeground(QColor(look.theme->muted));
    cursor.insertText(entry.text, code);
  } else if (entry.level == Guide) {
    // Only app-authored instructions mark inline commands with backticks.
    bool literal = false;
    for (const auto &part : entry.text.split('`')) {
      cursor.insertText(part, literal ? code : body);
      literal = !literal;
    }
  } else {
    if (entry.level == Warning || entry.level == Error) {
      auto label = body;
      label.setFontWeight(QFont::DemiBold);
      label.setForeground(QColor(entry.level == Error ? look.theme->error
                                                      : look.theme->warning));
      cursor.insertText(entry.level == Error ? "Error  " : "Warning  ", label);
    }
    bool first = true;
    for (const auto &line : entry.text.split('\n')) {
      if (!first)
        cursor.insertText("\n           ", time);
      const auto tab = line.indexOf('\t');
      if (tab > 0) {
        cursor.insertText(line.left(tab), code);
        cursor.insertText(
            (log->viewport()->width() < log->tabStopDistance() * 1.5 ? "  "
                                                                     : "\t") +
                line.mid(tab + 1),
            body);
      } else
        cursor.insertText(line, body);
      first = false;
    }
  }
  if (repeats > 1)
    cursor.insertText(QString("  ×%1").arg(repeats), time);
}

// One missing, extra, replaced or transposed character.
static bool singleTypo(QStringView a, QStringView b) {
  if (qAbs(a.size() - b.size()) > 1)
    return false;
  while (!a.isEmpty() && !b.isEmpty() && a.front() == b.front()) {
    a = a.sliced(1);
    b = b.sliced(1);
  }
  if (a.size() > b.size())
    return a.sliced(1) == b;
  if (b.size() > a.size())
    return b.sliced(1) == a;
  return !a.isEmpty() && (a.sliced(1) == b.sliced(1) ||
                          (a.size() >= 2 && a[0] == b[1] && a[1] == b[0] &&
                           a.sliced(2) == b.sliced(2)));
}

void Console::unknownCommand(const QString &name) {
  const auto typed = name.toCaseFolded();
  QStringList prefixes, corrections;
  for (const auto &cmd : commands) {
    const auto candidate = cmd.name.toCaseFolded();
    if (candidate.startsWith(typed))
      prefixes.append(cmd.name);
    else if (singleTypo(typed, candidate))
      corrections.append(cmd.name);
  }
  const auto &matches = prefixes.isEmpty() ? corrections : prefixes;
  if (matches.size() == 1)
    write("Unknown command. Did you mean “" + matches.first() + "”?", Error);
  else if (prefixes.size() > 1)
    write("Unknown command. Several commands start this way. Type more of the "
          "name.",
          Error);
  else
    write("Unknown command. Type “help” to see available commands.", Error);
}

void Console::showHelp(const QString &name) {
  QMap<QString, QList<CommandSpec>> groups;
  const QFontMetricsF code(log->font());
  const auto space = code.horizontalAdvance(' ');
  auto body = uiFont();
  body.setPixelSize(pixels);
  const QFontMetricsF prose(body);
  auto usageWidth = [&](const CommandSpec &cmd) {
    return code.horizontalAdvance(
        cmd.args.isEmpty() ? cmd.name : cmd.name + " " + cmd.args);
  };
  qreal column = 0, detail = 0;
  for (const auto &cmd : commands) {
    if (!name.isEmpty() && cmd.name != name)
      continue;
    auto group =
        cmd.name.contains('.') ? cmd.name.section('.', 0, 0) : "general";
    if (cmd.fromPlugin)
      group = cmd.name.section('.', 1, 1);
    auto &row = groups[group].emplaceBack(cmd);
    if (name.isEmpty() && cmd.name == "bind")
      row.description = "List, change or reset keyboard shortcuts";
    column = qMax(column, usageWidth(cmd));
    detail = qMax(detail, prose.horizontalAdvance(row.description));
  }
  if (groups.isEmpty()) {
    unknownCommand(name);
    return;
  }
  QTextCursor cursor(log->document());
  cursor.movePosition(QTextCursor::End);
  auto insert = [&](const QString &text, const QString &color,
                    bool prose = false) {
    QTextCharFormat fmt;
    if (prose)
      fmt.setFontFamilies(uiFont().families());
    fmt.setForeground(QColor(color));
    cursor.insertText(text, fmt);
  };
  // Pick one layout for the entire listing. Keep a wrapped description
  // in the same log block as its command so history evicts them together.
  const auto available =
      log->viewport()->width() - 2 * log->document()->documentMargin();
  const bool stacked = column + 6 * space + detail > available;
  cursor.beginEditBlock();
  for (auto it = groups.cbegin(); it != groups.cend(); ++it) {
    if (name.isEmpty())
      insert("\n\n" + it.key().toUpper(), look.theme->muted);
    for (const auto &cmd : it.value()) {
      insert("\n  " + cmd.name, look.theme->accent);
      if (!cmd.args.isEmpty())
        insert(" " + cmd.args, look.theme->muted);
      if (stacked) {
        insert("\u2028    ", look.theme->muted);
      } else {
        const int padding = 3 + qRound((column - usageWidth(cmd)) / space);
        insert(QString(padding, ' '), look.theme->muted);
      }
      insert(cmd.description, look.theme->text, true);
    }
  }
  cursor.endEditBlock();
  log->verticalScrollBar()->setValue(log->verticalScrollBar()->maximum());
}

// Filter locally while typing a token. Fetch plugin data only at word
// boundaries.
const QMap<QString, QString> &Console::choices(const QString &prefix) {
  if (argumentPrefix != prefix) {
    argumentPrefix = prefix;
    argumentChoices = loadChoices(prefix.split(' '));
  }
  return argumentChoices;
}

QMap<QString, QString> Console::loadChoices(const QStringList &words) const {
  QMap<QString, QString> result;
  const auto &key = words.first();
  const auto spec =
      std::find_if(commands.cbegin(), commands.cend(),
                   [&](const auto &cmd) { return cmd.name == key; });
  if (spec == commands.cend() || spec->args.isEmpty())
    return {};
  if (words.size() == 1 && key == "help") {
    for (const auto &cmd : commands)
      result[cmd.name] = cmd.description;
  } else if (words.size() == 1 && key.startsWith("console.")) {
    if (spec->args == "true|false")
      return {{"true", "On"}, {"false", "Off"}};
    result[""] = spec->description + "   " + spec->args;
  } else if (arguments) {
    result = arguments(words);
  }
  return result;
}

void Console::suggest() {
  const QString text = input->text();
  const int start = text.lastIndexOf(' ') + 1;
  const QString prefix = text.left(start), partial = text.mid(start);
  options.clear();
  option = -1;
  suggestions->clear();
  auto *delegate = static_cast<MenuRows *>(suggestions->itemDelegate());
  delegate->column = 0;
  const auto metrics = suggestions->fontMetrics();
  const QFontMetrics detailMetrics(delegate->detailFont);
  int detailWidth = 0;
  auto add = [&](const QString &value, const QString &description) {
    if (!value.startsWith(partial,
                          start ? Qt::CaseInsensitive : Qt::CaseSensitive))
      return;
    const QString candidate = prefix + value;
    options.append(candidate);
    if (text.isEmpty())
      return;
    delegate->column = qMax(delegate->column, metrics.horizontalAdvance(value));
    detailWidth =
        qMax(detailWidth, detailMetrics.horizontalAdvance(description));
    auto *item = new QListWidgetItem(description, suggestions);
    item->setData(Qt::AccessibleTextRole, value + "  " + description);
    item->setData(Qt::UserRole, candidate);
    item->setToolTip(candidate + "\n" + description);
  };
  if (!start) {
    argumentPrefix.clear();
    for (const auto &cmd : commands)
      add(cmd.name, cmd.description);
  } else if (!prefix.simplified().isEmpty()) {
    auto values = choices(prefix.simplified());
    const auto hint = values.take("");
    for (auto it = values.cbegin(); it != values.cend(); ++it)
      add(it.key(), it.value());
    if (!hint.isEmpty() && partial.isEmpty()) {
      auto *row = new QListWidgetItem(hint, suggestions);
      row->setFlags(Qt::NoItemFlags);
      detailWidth = qMax(detailWidth, detailMetrics.horizontalAdvance(hint));
    }
  }
  auto *prompt = static_cast<Prompt *>(input);
  const bool inlineOnly = suggestions->count() == 1 && options.size() == 1 &&
                          options.first().startsWith(text);
  prompt->suffix = inlineOnly ? options.first().mid(text.size()) : QString();
  input->update();
  if (inlineOnly || !suggestions->count() || !input->hasFocus() ||
      options.contains(text)) {
    suggestions->hide();
    return;
  }
  const int rowHeight = metrics.height() + 12;
  for (int i = 0; i < suggestions->count(); ++i)
    suggestions->item(i)->setSizeHint({1, rowHeight});
  const int rows = qMin(4, suggestions->count());
  const int h = qMin(log->height() - 12, rows * rowHeight + 10);
  const int w = delegate->column + detailWidth + (delegate->column ? 20 : 0) +
                (rows < suggestions->count() ? 42 : 32);
  suggestions->setGeometry(36, log->height() - h - 6,
                           std::min({w, log->width() - 56, 720}), h);
  suggestions->setCurrentRow(-1);
  suggestions->scrollToTop();
  suggestions->raise();
  suggestions->show();
}
void Console::find(bool backwards, bool restart) {
  if (search->text().isEmpty()) {
    auto cursor = log->textCursor();
    cursor.clearSelection();
    log->setTextCursor(cursor);
    match->clear();
    return;
  }
  auto flags =
      backwards ? QTextDocument::FindBackward : QTextDocument::FindFlags();
  auto rewind = [&] {
    log->moveCursor(backwards ? QTextCursor::End : QTextCursor::Start);
  };
  if (restart)
    rewind();
  bool found = log->find(search->text(), flags);
  if (!found) {
    rewind();
    found = log->find(search->text(), flags);
  }
  match->setText(found ? "Match" : "No matches");
}
bool Console::eventFilter(QObject *obj, QEvent *event) {
  if ((obj == log && event->type() == QEvent::Resize) ||
      (obj == input && event->type() == QEvent::FocusOut))
    suggestions->hide();
  if (obj == profileMenu && event->type() == QEvent::FocusOut)
    profileMenu->hide();
  if (obj == grip) {
    if (event->type() == QEvent::MouseButtonPress) {
      auto *mouse = static_cast<QMouseEvent *>(event);
      if (mouse->button() != Qt::LeftButton)
        return false;
      dragY = qRound(mouse->globalPosition().y());
      dragHeight = height();
      resizing = true;
      return true;
    }
    if (resizing && event->type() == QEvent::MouseMove) {
      int h = dragHeight +
              qRound(static_cast<QMouseEvent *>(event)->globalPosition().y()) -
              dragY;
      heightPct = qBound(20, qRound(h * 100. / output.height()), 95);
      fit(output);
      return true;
    }
    if (resizing && event->type() == QEvent::MouseButtonRelease) {
      resizing = false;
      save();
      return true;
    }
  }
  if (event->type() != QEvent::KeyPress)
    return false;
  auto *key = static_cast<QKeyEvent *>(event);
  if (obj == search &&
      (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)) {
    find(key->modifiers().testFlag(Qt::ShiftModifier));
    return true;
  }
  if (obj != input)
    return false;
  if (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab) {
    const bool reverse = key->key() == Qt::Key_Backtab ||
                         key->modifiers().testFlag(Qt::ShiftModifier);
    const auto text = input->text();
    // Typed exact matches advance to the next argument. While cycling a
    // visible list, Space accepts the highlighted choice and moves on.
    if (!reverse && !suggestions->isVisible() && options.contains(text) &&
        !choices(text.simplified()).isEmpty()) {
      input->setText(text + " ");
      return true;
    }
    if (!options.isEmpty()) {
      const int n = options.size();
      option = reverse ? (option < 0 ? n - 1 : (option + n - 1) % n)
                       : (option + 1) % n;
      // Completing a command must not filter away the other prefix matches.
      const QSignalBlocker blocker(input);
      static_cast<Prompt *>(input)->suffix.clear();
      input->setText(options[option]);
      if (suggestions->isVisible() && n > 1) {
        suggestions->setCurrentRow(option);
        suggestions->scrollToItem(suggestions->currentItem());
      } else {
        suggestions->hide();
      }
    }
    return true;
  }
  if (key->key() == Qt::Key_Up || key->key() == Qt::Key_Down) {
    if (historyPos == history.size())
      draft = input->text();
    historyPos = qBound(0, historyPos + (key->key() == Qt::Key_Up ? -1 : 1),
                        int(history.size()));
    input->setText(history.value(historyPos, draft));
    return true;
  }
  return false;
}

bool Console::resetPreferences() {
  prefs.clear();
  prefs.sync();
  return prefs.status() == QSettings::NoError;
}

void Console::save() {
  prefs.setValue("width", widthPct);
  prefs.setValue("height", heightPct);
  prefs.setValue("font_size", pixels);
  prefs.setValue("opacity", look.consoleOpacity);
  prefs.setValue("theme", look.theme->id);
  prefs.setValue("settingsOpacity", look.settingsOpacity);
  prefs.setValue("widgetOpacity", look.widgetOpacity);
  prefs.setValue("fullwidth", full);
  prefs.setValue("motion", slideEnabled);
  prefs.sync();
  if (prefs.status() != QSettings::NoError)
    write("Could not save console preferences", Error);
}
void Console::configure(QString key, QString arg) {
  auto name = key.mid(8);
  bool ok = false;
  int number = arg.toInt(&ok);
  if (name == "opacity") {
    auto value = arg.toDouble(&ok);
    if (ok && std::isfinite(value) && value >= .4 && value <= 1)
      look.consoleOpacity = value;
    else
      ok = false;
  } else if (name == "motion") {
    if (arg == "true" || arg == "false") {
      slideEnabled = arg == "true";
      save();
      write(slideEnabled ? "Console motion is on" : "Console motion is off");
      return;
    }
    ok = false;
  } else if (name == "fullwidth") {
    ok = arg == "true" || arg == "false";
    if (ok)
      full = arg == "true";
  } else if (name == "width" && ok && number >= 30 && number <= 100) {
    widthPct = number;
    full = false;
  } else if (name == "height" && ok && number >= 20 && number <= 95)
    heightPct = number;
  else if (name == "font_size" && ok && number >= 11 && number <= 28)
    pixels = number;
  else
    ok = false;
  if (!ok) {
    for (const auto &cmd : commands)
      if (cmd.name == key) {
        write("Usage: " + key + " " + cmd.args, Warning);
        return;
      }
    unknownCommand(key);
    return;
  }
  style();
  fit(output);
  save();
  write(QString("Console size %1 × %2, text %3 px, opacity %4%")
            .arg(width())
            .arg(height())
            .arg(pixels)
            .arg(qRound(look.consoleOpacity * 100)));
}

void Console::submit() {
  auto cmd = input->text().trimmed();
  if (!cmd.startsWith("events.emit "))
    cmd = cmd.simplified();
  input->clear();
  if (cmd.isEmpty())
    return;
  const auto prior = pendingCommand;
  pendingCommand.clear();
  if (cmd == "confirm" || cmd == "cancel") {
    historyPos = history.size();
    draft.clear();
    if (prior.isEmpty() || requested.hasExpired(30000))
      write("No pending confirmation", Warning);
    else if (cmd == "cancel")
      write("Cancelled " + prior);
    else if (execute)
      execute(prior);
    return;
  }
  if (history.isEmpty() || history.last() != cmd)
    history.append(cmd);
  if (history.size() > 100)
    history.removeFirst();
  historyPos = history.size();
  draft.clear();
  write(cmd, Command);
  QString key = cmd.section(' ', 0, 0), arg = cmd.section(' ', 1);
  if (key == "help") {
    showHelp(arg);
    return;
  }
  if (key.startsWith("console.")) {
    configure(key, arg);
    return;
  }
  if (cmd == "clear") {
    log->clear();
    match->clear();
    return;
  }
  for (const auto &c : commands)
    if (key == c.name) {
      if ((c.args.isEmpty() && !arg.isEmpty()) ||
          (key == "player.select" && arg.toInt() <= 0)) {
        write("Usage: " + key + " " + c.args, Warning);
        return;
      }
      if (confirmation) {
        const auto prompt = confirmation(cmd);
        if (!prompt.isEmpty()) {
          pendingCommand = cmd;
          requested.start();
          write(prompt + "\nType confirm within 30 seconds to proceed. Any "
                         "other command cancels.",
                Warning);
          return;
        }
      }
      if (execute)
        execute(cmd);
      return;
    }
  unknownCommand(key);
}

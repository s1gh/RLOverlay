#pragma once
#include <QEvent>
#include <QLabel>
#include <QRegularExpression>

// Keep the full value so resizing can reveal more of it.
class HudLabel final : public QLabel {
  bool elide;
  QString fullText;

  void refresh() {
    if (elide)
      setText(fontMetrics().elidedText(fullText, Qt::ElideRight,
                                       contentsRect().width()));
  }

public:
  int markerWidth = 0;
  bool baseOnly = false;
  bool collapseWhenEmpty = false;
  bool collapsed() const { return collapseWhenEmpty && fullText.isEmpty(); }

  HudLabel(QWidget *parent, bool shorten) : QLabel(parent), elide(shorten) {}

  bool setValue(QString value) {
    if (elide) {
      static const QRegularExpression breaks(R"([\r\n\t\x{2028}\x{2029}])");
      value.replace(breaks, " ");
    }
    if (value == fullText)
      return false;
    fullText = value;
    if (elide)
      refresh();
    else
      setText(value);
    return true;
  }

protected:
  void resizeEvent(QResizeEvent *event) override {
    QLabel::resizeEvent(event);
    refresh();
  }
  void changeEvent(QEvent *event) override {
    QLabel::changeEvent(event);
    if (event->type() == QEvent::FontChange)
      refresh();
  }
};

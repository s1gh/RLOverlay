#pragma once
#include "hudlabel.h"

// Preserve QLabel text, accessibility, tooltips and hit testing at every HUD
// scale.
class BingoTile final : public HudLabel {
public:
  using HudLabel::HudLabel;

private:
  void paintEvent(QPaintEvent *event) override;
};

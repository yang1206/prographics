#include "prographics/charts/chart_theme.h"

namespace ProGraphics {

ChartTheme ChartTheme::dark() { return {}; }

ChartTheme ChartTheme::light() {
    ChartTheme theme;
    theme.background      = QColor(0xffffff);
    theme.axis            = QColor(0x74869a);
    theme.majorGrid       = QColor(0xc5d2df);
    theme.minorGrid       = QColor(0xe2eaf1);
    theme.sineWave        = QColor(0x778ca1);
    theme.tickText        = QColor(0x455970);
    theme.titleText       = QColor(0x20354b);
    theme.panelBackground = QColor(0xf0f5fa);
    theme.panelText       = QColor(0x213b52);
    theme.panelBorder     = QColor(0xa6b9cb);
    theme.cursorA         = QColor(0x985000);
    theme.cursorB         = QColor(0xa22a79);
    theme.timeCursor      = QColor(0x435c76);
    theme.selectionStroke = QColor(0x006db5);
    theme.selectionFill   = QColor(0, 109, 181, 38);
    return theme;
}

bool ChartTheme::isValid() const {
    return background.isValid() && axis.isValid() && majorGrid.isValid() && minorGrid.isValid() && sineWave.isValid() &&
           tickText.isValid() && titleText.isValid() && panelBackground.isValid() && panelText.isValid() &&
           panelBorder.isValid() && cursorA.isValid() && cursorB.isValid() && timeCursor.isValid() &&
           selectionStroke.isValid() && selectionFill.isValid() && tickFontSize >= 0 && tickFontSize <= 256 &&
           titleFontSize >= 0 && titleFontSize <= 256;
}

} // namespace ProGraphics

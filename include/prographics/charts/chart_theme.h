#pragma once

#include <QColor>
#include <QString>
#include "prographics/prographics_export.h"

namespace ProGraphics {

/// 单个图表的外观。通道、告警参考线和计数色表由数据提供方指定，主题不修改它们。
struct PROGRAPHICS_EXPORT ChartTheme {
    QColor background{0x101923};
    QColor axis{0x889eb5};
    QColor majorGrid{0x35485c};
    QColor minorGrid{0x243445};
    QColor sineWave{0x8097ae};
    QColor tickText{0xc0cedd};
    QColor titleText{0xeff5fb};

    QColor panelBackground{0x1e3043};
    QColor panelText{0xeaf2fb};
    QColor panelBorder{0x506981};
    QColor cursorA{0xffd264};
    QColor cursorB{0xf595d3};
    QColor timeCursor{0xb1c9df};
    QColor selectionStroke{0x60beff};
    QColor selectionFill{96, 190, 255, 46};

    /// 空字体族和字号 0 保留已有的坐标文字设置。正字号单位为 pt。
    QString fontFamily;
    int     tickFontSize  = 0;
    int     titleFontSize = 0;

    static ChartTheme dark();
    static ChartTheme light();
    bool              isValid() const;
    bool              operator==(const ChartTheme&) const = default;
};

} // namespace ProGraphics

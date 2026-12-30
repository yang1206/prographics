#pragma once
#include "prographics/charts/chart_theme.h"
#include "prographics/charts/offline_data.h"
#include "prographics/charts/coordinate/axis_ticks.h"
#include "prographics/charts/coordinate/axis_name.h"
#include <QLabel>

namespace ProGraphics::OfflineView {
inline QLabel* createStatusLabel(QWidget* parent, const QString& text) {
    auto* label = new QLabel(text, parent);
    label->setAttribute(Qt::WA_TransparentForMouseEvents);
    label->setStyleSheet(QStringLiteral("QLabel { color: white; background: #263448; padding: 8px; }"));
    label->hide();
    return label;
}

inline void styleStatusLabel(QLabel* label, const ChartTheme& theme) {
    label->setStyleSheet(QStringLiteral("QLabel { color: %1; background: %2; padding: 8px; }")
                             .arg(theme.panelText.name(QColor::HexArgb), theme.panelBackground.name(QColor::HexArgb)));
}

inline void centerStatusLabel(QLabel* label, const QSize& size) {
    label->adjustSize();
    label->move((size.width() - label->width()) / 2, (size.height() - label->height()) / 2);
}


// 刻度几何统一用 [0,1]，格式化时还原 double 真坐标，序列轴不受 float 绝对精度限制。
struct AxisFormatter {
    StaticAxis axis;
    QString operator()(float t) const {
        return QString::number(axis.minimum + static_cast<double>(t) * (axis.maximum - axis.minimum), 'g', 17);
    }
};

inline void configureAxis(AxisTicks::TickConfig& ticks, AxisName::NameConfig& name, const StaticAxis& axis) {
    ticks.visible = true;
    ticks.range = AxisTicks::TickConfig::Range(0.0f, 1.0f, 0.25f);
    ticks.formatter = AxisFormatter{axis};
    name.visible = true;
    name.text = axis.name;
    name.unit = axis.unit;
}
} // namespace ProGraphics::OfflineView

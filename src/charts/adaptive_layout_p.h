#pragma once
#include "offline_view_p.h"
#include "prographics/utils/linear_scale.h"
#include <QLocale>
#include <algorithm>
#include <cmath>

namespace ProGraphics::detail {
// 2:1 以内用足宽度，此后逐渐减小相位轴的增量，到 3:1 时平滑停在 2.5:1。
inline double boundedPlotAspect(double available) {
    const double ratio = std::clamp(available, 1.0, 3.0);
    const double extra = std::max(0.0, ratio - 2.0);
    return ratio - 0.5 * extra * extra;
}

// 实时坐标按配置值生成。静态快照保留原始 double 量程，只将最终位置归一化。
inline QVector<AxisTicks::Tick> adaptiveTicks(const AxisTicks::TickConfig& ticks, char axis,
                                             bool degrees, bool withText, double lo, double hi, double step,
                                             bool halfPhaseSteps = false) {
    if (ticks.customTicks) {
        auto result = *ticks.customTicks;
        if (axis == 'z') {
            for (auto& tick : result) tick.position = 1.f - tick.position;
        }
        return result;
    }
    const auto* physical = ticks.formatter.target<OfflineView::AxisFormatter>();
    const bool fromSnapshot = physical && lo == 0 && hi == 1 && step == 0.25;
    if (fromSnapshot) {
        lo = physical->axis.minimum;
        hi = physical->axis.maximum;
        step = axis == 'x' ? (hi - lo) / 4 : LinearScale::tickStep(hi - lo, axis == 'y' ? 8 : 6);
    }
    if (halfPhaseSteps && degrees && (!ticks.formatter || fromSnapshot) && lo == 0 && hi == 360 && step == 90)
        step = 45;
    if (!std::isfinite(lo) || !std::isfinite(hi) || !std::isfinite(step) || step <= 0 || hi <= lo) return {};

    QVector<AxisTicks::Tick> result;
    const auto append = [&](double value) {
        const float t = float((value - lo) / (hi - lo));
        QString text;
        if (withText) {
            if (ticks.formatter && !fromSnapshot) text = ticks.formatter(float(value));
            else {
                text = QString::number(value, 'g', fromSnapshot ? QLocale::FloatingPointShortest : 7);
                if (degrees) text += QChar(0x00b0);
            }
        }
        result.push_back({axis == 'z' ? 1.f - t : t, text});
    };
    const int count = int(std::min(10000.0, std::floor((hi - lo) / step + 1e-6)));
    for (int i = 0; i <= count; ++i) append(std::min(hi, lo + i * step));
    if (hi - (lo + count * step) > step * 1e-6) append(hi);
    return result;
}

inline QVector<float> gridPositions(const QVector<AxisTicks::Tick>& ticks, float size) {
    QVector<float> result;
    result.reserve(ticks.size());
    for (const auto& tick : ticks) result.append(tick.position * size);
    return result;
}
}

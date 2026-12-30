#pragma once
#include "prographics/charts/coordinate/axis_ticks.h"

namespace ProGraphics {
// 比较布局调整后的实际配置。格式化函数可能依赖外部状态，显式刻度仍走原更新路径。
inline bool canReuseGeneratedTicks(const AxisTicks::Config& a, const AxisTicks::Config& b) {
  const auto sameAxis = [](const AxisTicks::TickConfig& x, const AxisTicks::TickConfig& y) {
    return !x.formatter && !y.formatter && !x.customTicks && !y.customTicks &&
           x.range.min == y.range.min && x.range.max == y.range.max && x.range.step == y.range.step &&
           x.visible == y.visible && x.offset == y.offset && x.margin == y.margin && x.alignment == y.alignment &&
           x.style.fontFamily == y.style.fontFamily && x.style.fontSize == y.style.fontSize &&
           x.style.color == y.style.color && x.style.bold == y.style.bold && x.style.italic == y.style.italic;
  };
  return a.size == b.size && a.majorSpacing == b.majorSpacing && a.minorSpacing == b.minorSpacing &&
         a.showMinorTicks == b.showMinorTicks && sameAxis(a.x, b.x) && sameAxis(a.y, b.y) && sameAxis(a.z, b.z);
}
} // namespace ProGraphics

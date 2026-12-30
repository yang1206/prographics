#pragma once
#include "linear_ticks_p.h"
#include "prographics/charts/line/line_chart.h"

namespace ProGraphics::detail {
using Axis      = LineChart::AxisOptions;
using Scale     = LineChart::AxisScale;
using Format    = LineChart::AxisFormat;
using AxisRange = LineChart::Range;
inline bool   logarithmic(const Axis& axis) { return axis.scale == Scale::Log10; }
inline double project(double value, const Axis& axis) {
    return logarithmic(axis) ? (value > 0 ? std::log10(value) : std::numeric_limits<double>::quiet_NaN()) : value;
}
inline double    inverse(double value, const Axis& axis) { return logarithmic(axis) ? std::pow(10., value) : value; }
inline AxisRange projected(AxisRange r, const Axis& axis) { return {project(r.min, axis), project(r.max, axis)}; }
inline bool      acceptsRange(AxisRange r, const Axis& axis) {
    return !logarithmic(axis) || (r.min > 0 && std::log10(r.max) > std::log10(r.min));
}
inline AxisRange shifted(AxisRange r, const Axis& axis, double from, double to) {
    const auto   span  = projected(r, axis);
    const double delta = project(to, axis) - project(from, axis);
    return {inverse(span.min + delta, axis), inverse(span.max + delta, axis)};
}
inline AxisRange scaled(AxisRange r, const Axis& axis, double anchor, double factor) {
    const auto   span = projected(r, axis);
    const double a    = project(anchor, axis);
    return {inverse(a + (span.min - a) * factor, axis), inverse(a + (span.max - a) * factor, axis)};
}
bool        validAxis(const Axis& axis);
double      secondsPerUnit(LineChart::TimeUnit unit);
QString     formatValue(const Axis& axis, double value, double interval = 0);
LinearTicks axisTicks(const Axis&                                  axis,
                      AxisRange                                    range,
                      double                                       pixels,
                      bool                                         vertical,
                      const std::function<double(const QString&)>& measure);
} // namespace ProGraphics::detail

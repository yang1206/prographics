#pragma once

#include <QVector4D>
#include "prographics/charts/chart_theme.h"

namespace ProGraphics::detail {

// 只更新外观字段。实时配置和快照配置的范围、单位、格式化器与显隐状态分别保留。
template <class Config>
bool applyCoordinateTheme(Config& config, const ChartTheme& theme) {
    bool       changed = false;
    const auto assign  = [&](auto& field, const auto& value) {
        if (field == value)
            return;
        field   = value;
        changed = true;
    };
    const auto rgba = [](const QColor& color) {
        return QVector4D(color.redF(), color.greenF(), color.blueF(), color.alphaF());
    };
    const auto styleAxis = [&](auto& axis, auto& ticks, auto& name) {
        assign(axis.color, rgba(theme.axis));
        assign(ticks.style.color, theme.tickText);
        assign(name.style.color, theme.titleText);
        if (!theme.fontFamily.isEmpty()) {
            assign(ticks.style.fontFamily, theme.fontFamily);
            assign(name.style.fontFamily, theme.fontFamily);
        }
        if (theme.tickFontSize)
            assign(ticks.style.fontSize, theme.tickFontSize);
        if (theme.titleFontSize)
            assign(name.style.fontSize, theme.titleFontSize);
    };
    const auto stylePlane = [&](auto& plane) {
        assign(plane.majorColor, rgba(theme.majorGrid));
        assign(plane.minorColor, rgba(theme.minorGrid));
        assign(plane.sineWave.color, rgba(theme.sineWave));
    };

    styleAxis(config.axis.x, config.ticks.x, config.names.x);
    styleAxis(config.axis.y, config.ticks.y, config.names.y);
    stylePlane(config.grid.xy);
    if constexpr (requires { config.axis.z; }) {
        styleAxis(config.axis.z, config.ticks.z, config.names.z);
        stylePlane(config.grid.xz);
        stylePlane(config.grid.yz);
    }
    return changed;
}

} // namespace ProGraphics::detail

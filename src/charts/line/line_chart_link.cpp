#include "prographics/charts/line/line_chart_link.h"
#include <QScopedValueRollback>
#include <algorithm>
#include <cmath>
#include <utility>

namespace ProGraphics {
namespace {
using Mapping = LineChartLink::Mapping;
using Range   = LineChart::Range;
bool accepts(const LineChart* chart, const Mapping& m) {
    return chart && (chart->panelCount() ? m.panel >= 0 && m.panel < chart->panelCount() : m.panel == -1);
}
double convert(double value, double fromScale, double fromOffset, double toScale, double toOffset) {
    if (fromScale == toScale && fromOffset == toOffset)
        return value;
    return (std::fma(value, fromScale, fromOffset) - toOffset) / toScale;
}
QPointF convert(QPointF point, const Mapping& from, const Mapping& to) {
    return {convert(point.x(), from.xScale, from.xOffset, to.xScale, to.xOffset),
            convert(point.y(), from.yScale, from.yOffset, to.yScale, to.yOffset)};
}
} // namespace

LineChartLink::LineChartLink(QObject* parent) : QObject(parent) {}
LineChartLink::~LineChartLink() {
    for (const auto& member : std::as_const(m_members)) {
        disconnect(member.view);
        disconnect(member.cursor);
        disconnect(member.destroyed);
    }
    clearCursor();
}

bool LineChartLink::addChart(LineChart* chart) { return addChart(chart, {}); }
bool LineChartLink::addChart(LineChart* chart, Mapping m) {
    if (!accepts(chart, m) || chart->thread() != thread() || !(m.xScale > 0 && m.yScale > 0) ||
        !std::isfinite(m.xScale) || !std::isfinite(m.yScale) || !std::isfinite(m.xOffset) || !std::isfinite(m.yOffset))
        return false;
    for (const auto& member : std::as_const(m_members))
        if (member.chart == chart)
            return false;
    Member entry;
    entry.chart     = chart;
    entry.identity  = chart;
    entry.mapping   = m;
    entry.view      = connect(chart, &LineChart::viewRangeChanged, this, [this, chart] { syncView(chart); });
    entry.cursor    = connect(chart, &LineChart::crosshairChanged, this, [this, chart] { syncCursor(chart); });
    entry.destroyed = connect(chart, &QObject::destroyed, this, [this, chart](QObject* object) {
        m_members.erase(std::remove_if(m_members.begin(),
                                       m_members.end(),
                                       [object](const Member& member) { return member.identity == object; }),
                        m_members.end());
        if (m_cursorSource == chart)
            clearCursor();
    });
    m_members.append(entry);
    if (m_members.size() > 1)
        syncView(nullptr);
    if (m_cursorSource)
        syncCursor(m_cursorSource);
    else if (entry.chart && entry.chart->crosshair())
        syncCursor(entry.chart);
    return true;
}

bool LineChartLink::removeChart(LineChart* chart) {
    if (!chart)
        return false;
    for (qsizetype i = 0; i < m_members.size(); ++i) {
        if (m_members.at(i).chart != chart)
            continue;
        const auto entry = m_members.takeAt(i);
        disconnect(entry.view);
        disconnect(entry.cursor);
        disconnect(entry.destroyed);
        if (m_cursorSource == chart)
            clearCursor();
        else if (m_cursorSource)
            chart->setCrosshair({});
        return true;
    }
    return false;
}

void LineChartLink::setViewAxes(Qt::Orientations axes) {
    m_viewAxes = axes & (Qt::Horizontal | Qt::Vertical);
    syncView(nullptr);
}
void LineChartLink::setCrosshairAxes(Qt::Orientations axes) {
    m_cursorAxes = axes & (Qt::Horizontal | Qt::Vertical);
    if (!m_cursorAxes)
        clearCursor();
    else if (m_cursorSource)
        syncCursor(m_cursorSource);
}

void LineChartLink::syncView(LineChart* source) {
    if (!m_viewAxes || m_updatingView)
        return;
    QScopedValueRollback guard(m_updatingView, true);
    // 槽函数可能移除成员或销毁窗口。保留成员快照并在每次写入前核对弱引用。
    const auto members = m_members;
    // 建组时以第一个已有量程的成员为准，避免空图的默认 0..1 覆盖有效量程。
    const auto it = std::find_if(members.cbegin(), members.cend(), [&](const Member& m) {
        return (!source || m.chart == source) && m.view && accepts(m.chart, m.mapping) &&
               (m.chart->initializedAxes(m.mapping.panel) & m_viewAxes);
    });
    if (it == members.cend())
        return;
    source           = it->chart;
    const auto from  = it->mapping;
    const auto axes  = m_viewAxes & source->initializedAxes(from.panel);
    const auto range = [&](LineChart* chart, int panel) {
        if (panel < 0)
            return std::pair{chart->xRange(), chart->yRange()};
        const auto rect = chart->panelRange(panel);
        return std::pair{Range{rect.left(), rect.right()}, Range{rect.top(), rect.bottom()}};
    };
    const auto [sx, sy] = range(source, from.panel);
    for (const auto& m : members) {
        auto* chart = m.chart.data();
        if (!m.view || chart == source || !accepts(chart, m.mapping))
            continue;
        const auto [x, y] = range(chart, m.mapping.panel);
        const auto  lo    = convert({sx.min, sy.min}, from, m.mapping);
        const auto  hi    = convert({sx.max, sy.max}, from, m.mapping);
        const Range nextX = axes.testFlag(Qt::Horizontal) ? Range{lo.x(), hi.x()} : x;
        const Range nextY = axes.testFlag(Qt::Vertical) ? Range{lo.y(), hi.y()} : y;
        if (x == nextX && y == nextY && !(axes & ~chart->initializedAxes(m.mapping.panel)))
            continue;
        if (m.mapping.panel < 0)
            chart->setViewRangeAt(nextX, nextY, {}, {}, {}, axes);
        else
            chart->changePanel(m.mapping.panel, nextX, nextY, axes);
    }
}

void LineChartLink::clearCursor() {
    if (!m_cursorSource)
        return;
    QScopedValueRollback guard(m_updatingCursor, true);
    const auto           source = m_cursorSource;
    m_cursorSource              = nullptr;
    const auto members          = m_members;
    for (const auto& m : members)
        if (m.chart && m.chart != source)
            m.chart->setCrosshair({});
}

void LineChartLink::syncCursor(LineChart* source) {
    if (!source || !m_cursorAxes || m_updatingCursor)
        return;
    const auto members = m_members;
    const auto it = std::find_if(members.cbegin(), members.cend(), [&](const Member& m) { return m.chart == source; });
    if (it == members.cend())
        return;
    const auto cursor = it->chart->crosshair();
    if (!cursor || cursor->panel != it->mapping.panel || !(cursor->axes & m_cursorAxes)) {
        if (source == m_cursorSource)
            clearCursor();
        return;
    }
    QScopedValueRollback guard(m_updatingCursor, true);
    m_cursorSource  = source;
    const auto axes = cursor->axes & m_cursorAxes;
    for (const auto& m : members) {
        auto* chart = m.chart.data();
        if (!m.cursor || chart == source || !accepts(chart, m.mapping) || !chart->isCrosshairEnabled())
            continue;
        auto pos = convert(cursor->position, it->mapping, m.mapping);
        if (!axes.testFlag(Qt::Horizontal))
            pos.setX(0);
        if (!axes.testFlag(Qt::Vertical))
            pos.setY(0);
        if (!chart->setCrosshair(LineChart::Crosshair{pos, m.mapping.panel, axes}))
            chart->setCrosshair({});
    }
}
} // namespace ProGraphics

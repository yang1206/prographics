#include <QMouseEvent>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <utility>
#include "line_interaction_p.h"
#include "line_axis_p.h"

namespace ProGraphics {
namespace {
constexpr auto both = Qt::Horizontal | Qt::Vertical;
} // namespace

std::optional<LineChart::CursorMeasurement> LineChart::cursorMeasurement() const {
    const auto a = cursor(0), b = cursor(1);
    if (!a || !b)
        return {};
    CursorMeasurement result{b->x - a->x, b->y - a->y, {}};
    const auto        unit = findSeries(a->seriesId)->xTimeUnit;
    if (unit == findSeries(b->seriesId)->xTimeUnit) {
        const double period = std::abs(result.deltaX) * detail::secondsPerUnit(unit);
        if (period > 0 && std::isfinite(period) && std::isfinite(1. / period))
            result.frequencyHz = 1. / period;
    }
    return result;
}

bool LineChart::canUndoView() const { return m_interaction->index > 0; }
bool LineChart::canRedoView() const { return m_interaction->index < m_interaction->steps.size(); }
int  LineChart::viewHistoryLimit() const { return m_interaction->limit; }
void LineChart::clearViewHistory() {
    auto& h = *m_interaction;
    h.before.clear();
    if (h.steps.isEmpty())
        return;
    h.steps.clear();
    h.index = 0;
    emit viewHistoryChanged();
}
void LineChart::setViewHistoryLimit(int limit) {
    auto& h = *m_interaction;
    h.limit = std::max(0, limit);
    if (!h.limit) {
        clearViewHistory();
        return;
    }
    if (h.steps.size() <= h.limit)
        return;
    const int discard = std::max(0, h.index - h.limit);
    h.steps           = h.steps.mid(discard, h.limit);
    h.index -= discard;
    emit viewHistoryChanged();
}
void LineChart::beginViewGesture() {
    if (m_interaction->limit)
        m_interaction->before = captureView();
}
void LineChart::finishViewGesture() {
    auto& h = *m_interaction;
    if (h.before.isEmpty())
        return;
    auto before = std::exchange(h.before, {});
    auto after  = captureView();
    if (before.size() != after.size() || before == after)
        return;
    h.steps.resize(h.index);
    if (h.index == h.limit)
        h.steps.removeFirst();
    h.steps.append({std::move(before), std::move(after)});
    h.index = int(h.steps.size());
    emit viewHistoryChanged();
}
bool LineChart::undoView() {
    if (!canUndoView() || !m_interaction->before.isEmpty())
        return false;
    cancelBoxZoom();
    auto&      h    = *m_interaction;
    const auto step = h.steps.at(--h.index);
    restoreView(step.before, step.after);
    emit viewHistoryChanged();
    return true;
}
bool LineChart::redoView() {
    if (!canRedoView() || !m_interaction->before.isEmpty())
        return false;
    cancelBoxZoom();
    auto&      h    = *m_interaction;
    const auto step = h.steps.at(h.index++);
    restoreView(step.after, step.before);
    emit viewHistoryChanged();
    return true;
}
void LineChart::resetView() {
    cancelBoxZoom();
    beginViewGesture();
    fitToData();
    finishViewGesture();
}
bool LineChart::zoomToRect(QRectF bounds, Qt::Orientations axes, int panel) {
    if (!axes || (axes & ~both) || (panelCount() ? panel < 0 || panel >= panelCount() : panel != -1))
        return false;
    bounds          = bounds.normalized();
    const auto  old = panel < 0 ? chartDataRect() : panelRange(panel);
    const Range x =
        axes.testFlag(Qt::Horizontal) ? Range{bounds.left(), bounds.right()} : Range{old.left(), old.right()};
    const Range y = axes.testFlag(Qt::Vertical) ? Range{bounds.top(), bounds.bottom()} : Range{old.top(), old.bottom()};
    if (!valid(x) || !valid(y))
        return false;
    beginViewGesture();
    const bool ok = panel < 0 ? setViewRange(x, y) : changePanel(panel, x, y, axes);
    finishViewGesture();
    return ok;
}

bool LineChart::isBoxZoomEnabled() const { return m_interaction->boxEnabled; }
void LineChart::setBoxZoomEnabled(bool enabled) {
    m_interaction->boxEnabled = enabled;
    if (!enabled)
        cancelBoxZoom();
}
bool LineChart::beginBoxZoom(QMouseEvent* e) {
    if (!isBoxZoomEnabled() || e->button() != Qt::LeftButton || e->modifiers().testFlag(Qt::AltModifier))
        return false;
    const auto pos   = e->position();
    const int  panel = panelAt(pos);
    const auto plot  = panelCount() ? panelPlotRect(panel) : plotRect();
    const auto axes  = axesFor(e->modifiers());
    if (!axes || !plot.contains(pos))
        return false;
    setFocus(Qt::MouseFocusReason);
    m_hover.reset();
    m_hoverPosition.reset();
    setCrosshair({});
    if (panel >= 0)
        setTimeCursor({});
    m_interaction->box = Interaction::Box{pos, pos, panel, axes};
    QWidget::setCursor(Qt::CrossCursor);
    updateOverlay();
    return true;
}
QRectF LineChart::zoomBox() const {
    if (!m_interaction->box)
        return {};
    const auto& box    = *m_interaction->box;
    const auto  plot   = box.panel < 0 ? plotRect() : panelPlotRect(box.panel);
    auto        bounds = QRectF(box.start, box.end).normalized();
    if (!box.axes.testFlag(Qt::Horizontal)) {
        bounds.setLeft(plot.left());
        bounds.setRight(plot.right());
    }
    if (!box.axes.testFlag(Qt::Vertical)) {
        bounds.setTop(plot.top());
        bounds.setBottom(plot.bottom());
    }
    return bounds.intersected(plot);
}
void LineChart::cancelBoxZoom() {
    if (!m_interaction->box)
        return;
    m_interaction->box.reset();
    unsetCursor();
    updateInteractionOverlay();
}
void LineChart::finishBoxZoom(QPointF pos) {
    auto& box        = *m_interaction->box;
    box.end          = pos;
    const auto rect  = zoomBox();
    const int  panel = box.panel;
    const auto axes  = box.axes;
    cancelBoxZoom();
    if (!rect.isValid() || (axes.testFlag(Qt::Horizontal) && rect.width() < 4) ||
        (axes.testFlag(Qt::Vertical) && rect.height() < 4))
        return;
    const auto map = [&](QPointF pixel) { return panel < 0 ? mapToChart(pixel) : mapToPanel(panel, pixel); };
    const auto a = map(rect.bottomLeft()), b = map(rect.topRight());
    if (a && b)
        zoomToRect(QRectF(*a, *b), axes, panel);
}

bool LineChart::isCrosshairEnabled() const { return m_interaction->crosshairEnabled; }
void LineChart::setCrosshairEnabled(bool enabled) {
    if (m_interaction->crosshairEnabled == enabled)
        return;
    m_interaction->crosshairEnabled = enabled;
    if (enabled && panelCount())
        setTimeCursor({});
    if (!enabled)
        setCrosshair({});
}
std::optional<LineChart::Crosshair> LineChart::crosshair() const { return m_interaction->crosshair; }
bool                                LineChart::setCrosshair(std::optional<Crosshair> value) {
    const auto& old = m_interaction->crosshair;
    if (value) {
        const auto p = value->position;
        if (!isCrosshairEnabled() || !std::isfinite(p.x()) || !std::isfinite(p.y()) || !value->axes ||
            (value->axes & ~both) ||
            (panelCount() ? value->panel < 0 || value->panel >= panelCount() : value->panel != -1))
            return false;
        if (old && old->panel == value->panel && old->axes == value->axes && old->position.x() == p.x() &&
            old->position.y() == p.y())
            return true;
    } else if (!old)
        return true;
    m_interaction->crosshair = value;
    updateInteractionOverlay();
    emit crosshairChanged();
    return true;
}
void LineChart::updateCrosshair(QPointF pos) {
    if (!isCrosshairEnabled())
        return;
    const int panel = panelAt(pos);
    if (!(panelCount() ? panelPlotRect(panel) : plotRect()).contains(pos)) {
        setCrosshair({});
        return;
    }
    const auto value = panel < 0 ? mapToChart(pos) : mapToPanel(panel, pos);
    if (value)
        setCrosshair(Crosshair{*value, panel});
}

// 使用覆盖层，重绘只涉及旧线和新线覆盖的条带。移动十字光标不更新波形缓冲。
QRegion LineChart::interactionRegion(QPainter* painter) const {
    QRegion     dirty;
    const auto& current = theme();
    if (const auto cursor = crosshair()) {
        for (int i = panelCount() ? 0 : -1; i < panelCount(); ++i) {
            const auto axes = i == cursor->panel ? cursor->axes : cursor->axes & linkedAxes();
            if (!axes)
                continue;
            const auto plot = (i < 0 ? plotRect() : panelPlotRect(i)).intersected(QRectF(rect()));
            if (!plot.isValid())
                continue;
            const auto range = i < 0 ? chartDataRect() : panelRange(i);
            const auto pos   = cursor->position;
            const bool x     = axes.testFlag(Qt::Horizontal) && pos.x() >= range.left() && pos.x() <= range.right();
            const bool y     = axes.testFlag(Qt::Vertical) && pos.y() >= range.top() && pos.y() <= range.bottom();
            if (!x && !y)
                continue;
            const QPointF value{x ? pos.x() : range.left(), y ? pos.y() : range.top()};
            const auto    p = i < 0 ? mapFromChart(value) : mapFromPanel(i, value);
            if (!p)
                continue;
            const auto line = [&](QPointF a, QPointF b) {
                if (painter) {
                    painter->save();
                    painter->setClipRect(plot);
                    painter->setPen(QPen(current ? current->timeCursor : QColor(170, 200, 225), 1, Qt::DashLine));
                    painter->drawLine(a, b);
                    painter->restore();
                }
                dirty += QRectF(a, b).normalized().adjusted(-2, -2, 2, 2).toAlignedRect();
            };
            if (x)
                line({p->x(), plot.top()}, {p->x(), plot.bottom()});
            if (y)
                line({plot.left(), p->y()}, {plot.right(), p->y()});
        }
    }
    if (const auto box = zoomBox(); box.isValid()) {
        dirty += box.adjusted(-2, -2, 2, 2).toAlignedRect();
        if (painter) {
            painter->save();
            painter->setPen(QPen(current ? current->selectionStroke : QColor(96, 190, 255), 1));
            painter->setBrush(current ? current->selectionFill : QColor(96, 190, 255, 46));
            painter->drawRect(box);
            painter->restore();
        }
    }
    return dirty;
}
} // namespace ProGraphics

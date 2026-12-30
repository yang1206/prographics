#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QSet>
#include "line_axis_p.h"
#include "line_interaction_p.h"

namespace ProGraphics {
namespace {
using Marker = LineChart::Annotation;
QRectF plotFor(const LineChart& chart, int panel) { return panel < 0 ? chart.plotRect() : chart.panelPlotRect(panel); }
std::optional<QPointF> anchor(const LineChart& chart, const Marker& a, double value) {
    const bool x  = a.axis == Qt::Horizontal;
    const auto lo = a.panel < 0 ? QPointF(chart.xRange().min, chart.yRange().min) : chart.panelRange(a.panel).topLeft();
    const QPointF point = x ? QPointF(value, lo.y()) : QPointF(lo.x(), value);
    return a.panel < 0 ? chart.mapFromChart(point) : chart.mapFromPanel(a.panel, point);
}
std::optional<double> atPixel(const LineChart& chart, const Marker& a, QPointF pos) {
    const auto plot = plotFor(chart, a.panel);
    if (!plot.isValid())
        return {};
    pos.setX(std::clamp(pos.x(), plot.left(), plot.right()));
    pos.setY(std::clamp(pos.y(), plot.top(), plot.bottom()));
    const auto p = a.panel < 0 ? chart.mapToChart(pos) : chart.mapToPanel(a.panel, pos);
    if (!p)
        return {};
    return a.axis == Qt::Horizontal ? p->x() : p->y();
}
} // namespace

bool LineChart::validAnnotations(const QVector<Annotation>& items, const AxisOptions& x, const AxisOptions& y) const {
    QSet<QString> ids;
    for (const auto& item : items) {
        if (item.id.isEmpty() || ids.contains(item.id) || !item.color.isValid() || !std::isfinite(item.value) ||
            (item.axis != Qt::Horizontal && item.axis != Qt::Vertical) ||
            (panelCount() ? item.panel < 0 || item.panel >= panelCount() : item.panel != -1) ||
            (detail::logarithmic(item.axis == Qt::Horizontal ? x : y) && item.value <= 0))
            return false;
        ids.insert(item.id);
    }
    return true;
}
const QVector<LineChart::Annotation>& LineChart::annotations() const { return m_interaction->annotations; }
bool                                  LineChart::setAnnotations(QVector<Annotation> items) {
    if (!validAnnotations(items, m_xAxis, m_yAxis))
        return false;
    endAnnotation(false);
    if (items == annotations())
        return true;
    m_interaction->activeAnnotation = -1;
    m_interaction->annotations      = std::move(items);
    updateOverlay();
    emit annotationsChanged();
    return true;
}
void LineChart::paintAnnotations(QPainter& p) const {
    if (annotations().isEmpty())
        return;
    const auto  fm    = p.fontMetrics();
    const auto& state = *m_interaction;
    for (int i = 0; i < annotations().size(); ++i) {
        const auto& a    = annotations().at(i);
        const auto  plot = plotFor(*this, a.panel);
        if (!plot.isValid())
            continue;
        const bool   active = state.activeAnnotation == i && hasFocus();
        const double value  = active ? state.dragValue.value_or(a.value) : a.value;
        const auto   pos    = anchor(*this, a, value);
        if (!pos || !plot.contains(*pos))
            continue;
        p.save();
        p.setClipRect(plot);
        p.setPen(QPen(a.color, active ? 2. : 1.25, Qt::DashLine));
        const bool x = a.axis == Qt::Horizontal;
        if (x)
            p.drawLine(QPointF(pos->x(), plot.top()), *pos);
        else
            p.drawLine(*pos, QPointF(plot.right(), pos->y()));
        const auto   label = fm.elidedText((a.text.isEmpty() ? a.id : a.text) + "  " + formatAxisValue(a.axis, value),
                                         Qt::ElideRight,
                                         std::max(0, int(plot.width()) - 20));
        const double w = fm.horizontalAdvance(label) + 14, h = fm.height() + 6;
        if (!label.isEmpty() && w <= plot.width() && h <= plot.height()) {
            const double left = x ? pos->x() + 5 : plot.right() - w - 4;
            const double top  = x ? plot.top() + 4 : pos->y() - h - 4;
            QRectF       box(
                std::clamp(left, plot.left(), plot.right() - w), std::clamp(top, plot.top(), plot.bottom() - h), w, h);
            p.setPen(QPen(a.color, 1));
            p.setBrush(theme() ? theme()->panelBackground : QColor(16, 26, 42));
            p.drawRoundedRect(box, 3, 3);
            p.setPen(theme() ? theme()->panelText : QColor(Qt::white));
            p.drawText(box, Qt::AlignCenter, label);
        }
        p.restore();
    }
}
int LineChart::annotationAt(QPointF pos) const {
    for (int i = int(annotations().size()) - 1; i >= 0; --i) {
        const auto& a = annotations().at(i);
        if (!a.editable)
            continue;
        const auto plot = plotFor(*this, a.panel);
        if (!plot.contains(pos))
            continue;
        const auto p = anchor(*this, a, a.value);
        if (p && plot.contains(*p) && std::abs(a.axis == Qt::Horizontal ? p->x() - pos.x() : p->y() - pos.y()) <= 5)
            return i;
    }
    return -1;
}
bool LineChart::beginAnnotation(QMouseEvent* e) {
    if (annotations().isEmpty() || e->button() != Qt::LeftButton || e->modifiers() != Qt::NoModifier)
        return false;
    auto&     state = *m_interaction;
    const int index = annotationAt(e->position());
    if (state.activeAnnotation != index)
        updateOverlay();
    state.activeAnnotation = index;
    if (index < 0)
        return false;
    setFocus(Qt::MouseFocusReason);
    const auto& item = annotations().at(index);
    state.dragValue  = item.value;
    QWidget::setCursor(item.axis == Qt::Horizontal ? Qt::SizeHorCursor : Qt::SizeVerCursor);
    m_hover.reset();
    m_hoverPosition.reset();
    updateOverlay();
    return true;
}
void LineChart::dragAnnotation(QPointF pos) {
    auto& state = *m_interaction;
    if (!state.dragValue)
        return;
    if (auto value = atPixel(*this, annotations().at(state.activeAnnotation), pos)) {
        state.dragValue = value;
        updateOverlay();
    }
}
void LineChart::endAnnotation(bool commit) {
    auto& state = *m_interaction;
    if (!state.dragValue)
        return;
    unsetCursor();
    const double next = *state.dragValue;
    state.dragValue.reset();
    updateOverlay();
    if (!commit || annotations().at(state.activeAnnotation).value == next)
        return;
    state.annotations[state.activeAnnotation].value = next;
    emit annotationsChanged();
}
bool LineChart::annotationKey(QKeyEvent* e) {
    auto& state = *m_interaction;
    if (e->key() == Qt::Key_F6 && !state.dragValue && !state.box &&
        (e->modifiers() == Qt::NoModifier || e->modifiers() == Qt::ShiftModifier)) {
        const int  count   = int(annotations().size());
        const bool reverse = e->modifiers() == Qt::ShiftModifier;
        int        index   = state.activeAnnotation < 0 && reverse ? 0 : state.activeAnnotation;
        for (int step = 0; step < count; ++step) {
            index            = (index + count + (reverse ? -1 : 1)) % count;
            const auto& item = annotations().at(index);
            if (!item.editable)
                continue;
            const auto p = anchor(*this, item, item.value);
            if (!p || !plotFor(*this, item.panel).contains(*p))
                continue;
            state.activeAnnotation = index;
            updateOverlay();
            return true;
        }
        return false;
    }
    if (state.activeAnnotation < 0)
        return false;
    if (e->key() == Qt::Key_Escape) {
        endAnnotation(false);
        state.activeAnnotation = -1;
        updateOverlay();
        return true;
    }
    if (state.dragValue)
        return true;
    if (e->modifiers() != Qt::NoModifier)
        return false;
    const auto& item = annotations().at(state.activeAnnotation);
    const bool  x    = item.axis == Qt::Horizontal;
    const auto  p    = anchor(*this, item, item.value);
    if (!p || !plotFor(*this, item.panel).contains(*p))
        return false;
    if (e->key() == Qt::Key_Delete) {
        state.annotations.removeAt(state.activeAnnotation);
        state.activeAnnotation = -1;
        updateOverlay();
        emit annotationsChanged();
        return true;
    }
    QPointF delta;
    if (x && (e->key() == Qt::Key_Left || e->key() == Qt::Key_Right))
        delta.setX(e->key() == Qt::Key_Left ? -1 : 1);
    else if (!x && (e->key() == Qt::Key_Up || e->key() == Qt::Key_Down))
        delta.setY(e->key() == Qt::Key_Up ? -1 : 1);
    else
        return false;
    if (const auto next = atPixel(*this, item, *p + delta); next && *next != item.value) {
        state.annotations[state.activeAnnotation].value = *next;
        updateOverlay();
        emit annotationsChanged();
    }
    return true;
}
} // namespace ProGraphics

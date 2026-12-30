#include "prographics/charts/prpd/prpd.h"
#include "charts/adaptive_layout_p.h"
#include <QEvent>
#include <QFontMetrics>
#include <utility>

namespace ProGraphics {

void PRPDChart::setAdaptiveLayoutEnabled(bool enabled) {
    if (m_adaptiveLayout == enabled) return;
    m_adaptiveLayout = enabled;
    m_layoutLabels.clear();
    invalidateCoordinateText();
    // 不改写调用方的边距、刻度和显示模式。关闭时也重建在自适应期间修改过的轴配置。
    setConfig(config());
    layoutStaticOverlays();
}

bool PRPDChart::event(QEvent* event) {
    switch (event->type()) {
    case QEvent::FontChange:
    case QEvent::ApplicationFontChange:
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    case QEvent::DevicePixelRatioChange:
#endif
        if (!m_adaptiveLayout) break;
        refreshPlotLayout();
        layoutStaticOverlays();
        break;
    default:
        break;
    }
    return Coordinate2D::event(event);
}

QVector<AxisTicks::Tick> PRPDChart::layoutTicks(char axis, bool withText) const {
    const auto& ticks = axis == 'x' ? config().ticks.x : config().ticks.y;
    const auto& range = ticks.range;
    const bool degrees = axis == 'x' && config().names.x.unit == QStringLiteral("°");
    const double step = axis == 'y' && !ticks.formatter
        ? m_range.layoutStep(range.min, range.max, range.step) : range.step;
    return detail::adaptiveTicks(ticks, axis, degrees, withText, range.min, range.max, step, true);
}

void PRPDChart::layoutGrid(Grid::Config& grid) const {
    if (!m_adaptiveLayout) return;
    grid.xy.positions1 = detail::gridPositions(layoutTicks('x', false), grid.size);
    grid.xy.positions2 = detail::gridPositions(layoutTicks('y', false), grid.size);
}

QRectF PRPDChart::layoutPlotRect() {
    if (!m_adaptiveLayout) return {};
    m_layoutLabels.clear();
    const auto& cfg = config();
    if (size().isEmpty() || !(cfg.size > 0) || !std::isfinite(cfg.size)) return {};

    const auto font = [](const TextRenderer::TextStyle& style) {
        QFont result(style.fontFamily, style.fontSize);
        result.setBold(style.bold);
        result.setItalic(style.italic);
        return result;
    };
    const auto title = [&](const AxisName::NameConfig& name) {
        if (!cfg.names.enabled || !name.visible) return QString();
        if (name.text.isEmpty()) return name.unit;
        if (name.unit.isEmpty() || name.unit == QStringLiteral("°")) return name.text;
        return name.text + " (" + name.unit + ')';
    };
    const auto xFont = font(cfg.ticks.x.style), yFont = font(cfg.ticks.y.style);
    const auto xTitleFont = font(cfg.names.x.style), yTitleFont = font(cfg.names.y.style);
    const QFontMetrics xm(xFont, this), ym(yFont, this);
    const QFontMetrics xtm(xTitleFont, this), ytm(yTitleFont, this);
    const auto xs = layoutTicks('x', cfg.ticks.enabled && cfg.ticks.x.visible);
    const auto ys = layoutTicks('y', cfg.ticks.enabled && cfg.ticks.y.visible);
    const auto widest = [](const auto& ticks, const QFontMetrics& metrics) {
        int width = 0;
        for (const auto& tick : ticks) width = std::max(width, metrics.boundingRect(tick.text).width());
        return double(width);
    };
    const double legend = m_staticColorLegendEnabled && m_staticHistogram && !m_staticHistogram->empty()
        ? std::min(width() / 3, m_staticLegend->sizeHint().width()) + 12 : 0;
    const double w = std::max(1., width() - legend), h = height();
    const double pad = std::min({8., w / 8, h / 30}), gap = 6;
    const double xWidth = cfg.ticks.enabled && cfg.ticks.x.visible ? widest(xs, xm) : 0;
    const double yWidth = cfg.ticks.enabled && cfg.ticks.y.visible ? widest(ys, ym) : 0;
    const bool showX = xWidth > 0 && xWidth < w / 2 && h > 2 * xm.height() + 2 * pad;
    const bool showY = yWidth > 0 && yWidth + gap < w / 2 && h > ym.height() + 2 * pad;
    const auto xName = title(cfg.names.x), yName = title(cfg.names.y);
    const bool showXName = !xName.isEmpty() && h >= 13 * xtm.height() && xtm.horizontalAdvance(xName) <= w - 2 * pad;
    const bool showYName = !yName.isEmpty() && h >= 7 * ytm.height() && ytm.horizontalAdvance(yName) <= w - 2 * pad;
    const double xEdge = showX ? xWidth / 2 : 0;
    const double yEdge = showY ? ym.height() / 2. : 0;
    const double xGap = std::max(gap, yEdge + 4);
    const double xRow = showX ? xGap + xm.height() : 0;
    const double left = pad + std::max(xEdge, showY ? yWidth + gap : 0.);
    const double right = pad + xEdge;
    const double top = pad + (showYName ? ytm.height() + gap : yEdge);
    const double bottom = pad + std::max(yEdge, xRow + (showXName ? xtm.height() + gap : 0.));
    const double aw = std::max(1., w - left - right), ah = std::max(1., h - top - bottom);
    const double aspect = detail::boundedPlotAspect(aw / ah);
    const double pw = std::min(aw, ah * aspect), ph = pw / aspect;
    const QRectF plot(left + (aw - pw) / 2, top + (ah - ph) / 2, pw, ph);
    // 图越小，点径越小。GL_POINTS 以设备像素为单位，半径不随轴向拉伸。
    const double diameter = std::clamp(std::sqrt(pw * ph) / 128., 1.6, 3.3);
    m_layoutPointSize = float(std::round(diameter * devicePixelRatioF()));

    // 优先保留端点；只抽稀文字，不修改网格、分箱或真实量程。
    const QRectF area(0, 0, w, h);
    const auto add = [&](const QString& text, const QFont& f, QColor color, QPointF at, Qt::Alignment alignment) {
        if (text.isEmpty()) return;
        const auto label = TextRenderer::alignedScreenLabel(text, f, color, at, alignment, this);
        const auto ink = label.inkBounds();
        if (!area.contains(ink) || plot.intersects(ink)) return;
        for (const auto& prior : std::as_const(m_layoutLabels))
            if (prior.inkBounds().adjusted(-2, -2, 2, 2).intersects(ink)) return;
        m_layoutLabels.append(label);
    };
    const auto placeTicks = [&](const auto& ticks, bool horizontal, double spacing) {
        if (ticks.isEmpty()) return;
        const auto place = [&](const AxisTicks::Tick& tick) {
            if (!(tick.position >= 0 && tick.position <= 1)) return;
            if (horizontal) {
                add(tick.text, xFont, cfg.ticks.x.style.color,
                    {plot.left() + tick.position * pw, plot.bottom() + xGap},
                    Qt::AlignHCenter | Qt::AlignTop);
            } else {
                add(tick.text, yFont, cfg.ticks.y.style.color,
                    {plot.left() - gap, plot.bottom() - tick.position * ph}, Qt::AlignRight | Qt::AlignVCenter);
            }
        };
        place(ticks.first());
        if (ticks.size() > 1) place(ticks.last());
        int step = std::max(1, int(std::ceil((ticks.size() - 1) * spacing / (horizontal ? pw : ph))));
        // 标准相位轴依次保留 45°、90°、180° 倍数的刻度。
        if (horizontal && ticks.size() == 9 && !cfg.ticks.x.customTicks &&
            (!cfg.ticks.x.formatter || cfg.ticks.x.formatter.target<OfflineView::AxisFormatter>())) {
            if (step == 3) step = 4;
            else if (step > 4) step = 8;
        }
        for (qsizetype i = step; i + 1 < ticks.size(); i += step) place(ticks[i]);
    };
    if (showX) placeTicks(xs, true, xWidth + 16);
    if (showY) placeTicks(ys, false, ym.height() + 4);
    if (showXName) add(xName, xTitleFont, cfg.names.x.style.color,
        {plot.center().x(), plot.bottom() + xRow + gap}, Qt::AlignHCenter | Qt::AlignTop);
    if (showYName) add(yName, yTitleFont, cfg.names.y.style.color,
        {std::min(plot.left(), w - pad - ytm.horizontalAdvance(yName)), plot.top() - gap}, Qt::AlignLeft | Qt::AlignBottom);
    return plot;
}

void PRPDChart::collectCoordinateText(QPainter& painter, QVector<TextRenderer::ScreenLabel>& labels) {
    if (m_adaptiveLayout) labels += m_layoutLabels;
    else Coordinate2D::collectCoordinateText(painter, labels);
}

} // namespace ProGraphics

#include "prographics/charts/prps/prps.h"
#include "charts/adaptive_layout_p.h"
#include <QFontMetricsF>
#include <QLineF>
#include <algorithm>
#include <cmath>

namespace ProGraphics {

// 在配置变化时生成。刻度、网格共用同一套归一化位置，定时滚动不重排文字。
QVector<AxisTicks::Tick> PRPSChart::layoutTicks(char axis, bool withText) const {
    const auto& cfg = config().ticks;
    const auto& ticks = axis == 'x' ? cfg.x : axis == 'y' ? cfg.y : cfg.z;
    double lo = ticks.range.min, hi = ticks.range.max, step = ticks.range.step;
    const AxisTicks::TickConfig::Range defaults;
    if (axis == 'z' && m_dataMode == ChartDataMode::Realtime &&
        lo == defaults.min && hi == defaults.max && step == defaults.step) {
        // 默认 50 Hz，前沿为当前周期。可用 setTicksRange('z', ...) 按实际工频标定。
        hi = PRPSConstants::MAX_Z_POSITION * 50.0 / m_prpsScrollSpeed;
        step = LinearScale::tickStep(hi, 7);
    } else if (axis == 'y' && !ticks.formatter) {
        step = m_range.layoutStep(lo, hi, step);
    }
    const bool degrees = axis == 'x' && config().names.x.unit == QStringLiteral("°");
    return detail::adaptiveTicks(ticks, axis, degrees, withText, lo, hi, step);
}

void PRPSChart::layoutGrid(Grid::Config& grid) const {
    if (!m_adaptiveLayout || !config().grid.enabled) return;
    grid.xy.positions1 = grid.xz.positions1 = detail::gridPositions(layoutTicks('x', false), grid.size);
    grid.xy.positions2 = grid.yz.positions1 = detail::gridPositions(layoutTicks('y', false), grid.size);
    grid.yz.positions2 = grid.xz.positions2 = detail::gridPositions(layoutTicks('z', false), grid.size);
    const auto shade = [](Grid::PlaneConfig& plane, float opacity) {
        plane.fillColor = plane.majorColor;
        plane.fillColor.setW(opacity * plane.majorColor.w());
    };
    shade(grid.xy, 0.17f);
    shade(grid.xz, 0.07f);
}

void PRPSChart::collectCoordinateLabels(QPainter& painter, const ChartMatrices& matrices,
                                         QVector<TextRenderer::ScreenLabel>& labels) const {
    if (!m_adaptiveLayout) {
        Coordinate3D::collectCoordinateLabels(painter, matrices, labels);
        return;
    }
    const auto& cfg = config();
    const float s = cfg.size;
    const auto mvp = matrices.projection * matrices.view;
    const auto project = [&](const QVector3D& p) {
        const auto ndc = mvp.map(p);
        return QPointF((ndc.x() + 1.0) * width() / 2, (1.0 - ndc.y()) * height() / 2);
    };
    const auto fontFor = [](const TextRenderer::TextStyle& style) {
        QFont font(style.fontFamily, style.fontSize);
        font.setBold(style.bold);
        font.setItalic(style.italic);
        return font;
    };
    const QVector3D left(0, 0, s), right(s, 0, s);
    const auto addAxis = [&](char axis, QVector3D start, QVector3D end, const AxisTicks::TickConfig& ticks,
                             const AxisName::NameConfig& name) {
        const QLineF edge(project(start), project(end));
        if (edge.length() < 2) return;
        QPointF normal(-edge.dy(), edge.dx());
        normal /= edge.length();
        if (QPointF::dotProduct(normal, edge.center() - project({s / 2, s / 2, s / 2})) < 0)
            normal = -normal;
        const qreal padding = cfg.axis.enabled ? 7.0 : 6.0;
        qreal gap = padding;
        if (cfg.ticks.enabled && ticks.visible) {
            const QFont font = fontFor(ticks.style);
            const QFontMetrics metrics(font, painter.device());
            const auto values = layoutTicks(axis, true);
            const auto addTick = [&](const AxisTicks::Tick& tick) {
                if (!(tick.position >= 0 && tick.position <= 1) || tick.text.isEmpty()) return;
                const auto anchor = project(start + (end - start) * tick.position);
                if (!QRectF(rect()).contains(anchor)) return;
                const QRect ink = metrics.tightBoundingRect(tick.text);
                const qreal extent = std::abs(normal.x()) * ink.width() + std::abs(normal.y()) * ink.height();
                gap = std::max(gap, padding + extent);
                // 相位末端与周期原点共用一个角，分别放在该角的下方和右方。
                QPointF offset = normal * (padding + extent / 2);
                if (axis == 'x' && tick.position == 0) offset.rx() += 4;
                if (axis == 'x' && tick.position == 1) offset.rx() -= 5;
                if (axis == 'z' && tick.position == 1) offset = {17.0 + ink.width() / 2.0, 10};
                const auto baseline = anchor + offset - QRectF(ink).center();
                labels.append({tick.text, font, ticks.style.color, baseline, ink});
                if (axis == 'y') labels.back().halo = backgroundColor();
                // 刻度短线与文字共用图集。旋转与缩放后，仍从轴上对应的数据位置向外延伸。
                if (cfg.axis.enabled) labels.back().tick = {anchor, anchor + normal * 3.5};
            };
            // 小图优先保留两个端点，随后均匀抽取中间的数字。网格和原始数据不抽稀。
            if (!values.empty()) addTick(values.front());
            if (values.size() > 1) addTick(values.back());
            const qreal across = std::abs(edge.dx()) / (metrics.horizontalAdvance(axis == 'x' ? "360°" : "00") + 4);
            const qreal along = std::abs(edge.dy()) / (metrics.capHeight() + 4);
            const int step = std::max(1, int(std::ceil((values.size() - 1) / std::max({1.0, across, along}))));
            for (qsizetype i = step; i + 1 < values.size(); i += step) addTick(values[i]);
        }
        if (!cfg.names.enabled || !name.visible) return;
        QString title = name.text, unit = name.unit;
        if (axis == 'z' && m_dataMode == ChartDataMode::Realtime && title == QStringLiteral("Z") && unit.isEmpty()) {
            title = QStringLiteral("周期");
            unit = QStringLiteral("Cycle");
        }
        QString text = title;
        if (!unit.isEmpty()) text += QStringLiteral(" (") + unit + ')';
        text = text.trimmed();
        if (text.isEmpty()) return;
        const QFont font = fontFor(name.style);
        const QFontMetricsF metrics(font, painter.device());
        if (metrics.horizontalAdvance(text) > edge.length() + 12) {
            if (title.isEmpty() || metrics.horizontalAdvance(title) > edge.length() + 12) return;
            text = title;
        }
        // 标题沿投影后的边线排版。旋转相机时保持文字正向，所有间距均为逻辑像素。
        qreal angle = -edge.angle();
        if (angle < -270) angle += 360;
        else if (angle < -90) angle += 180;
        if (std::abs(angle) > 85) angle = -90;
        const auto makeTitle = [&](const QString& value) {
            auto label = TextRenderer::alignedScreenLabel(value, font, name.style.color, {}, Qt::AlignCenter, painter.device());
            label.rotation = angle;
            if (axis == 'y') label.halo = backgroundColor();
            label.baseline = edge.center() + normal * (gap + 6 + metrics.height() / 2)
                           + QTransform().rotate(angle).map(label.baseline);
            return label;
        };
        auto label = makeTitle(text);
        if (axis == 'z') {
            // 窄窗右侧只放轴名，让文字沿周期轴移动，不将其挤回刻度所在的区域。
            if (label.inkBounds().right() > width() - 3 && !title.isEmpty()) {
                label = makeTitle(title);
                const qreal shift = std::max(0.0, label.inkBounds().right() - (width() - 3));
                if (std::abs(edge.dx()) > 1)
                    label.baseline -= (edge.p2() - edge.p1()) * std::clamp(shift / edge.dx(), -0.4, 0.4);
            }
            // 矮窗口沿周期轴向上移动标题，避免贴边后压到中间刻度。
            const qreal overflow = label.inkBounds().bottom() - (height() - 3);
            if (overflow > 0 && std::abs(edge.dy()) > 1) {
                if (overflow > 0.25 * std::abs(edge.dy()) && !title.isEmpty()) label = makeTitle(title);
                const qreal shift = std::max(0.0, label.inkBounds().bottom() - (height() - 3));
                label.baseline -= (edge.p2() - edge.p1()) * std::clamp(shift / edge.dy(), -0.5, 0.5);
            }
        }
        labels.append(label);
    };
    if (cfg.axis.x.visible) addAxis('x', left, right, cfg.ticks.x, cfg.names.x);
    if (cfg.axis.y.visible) addAxis('y', {0, 0, 0}, {0, s, 0}, cfg.ticks.y, cfg.names.y);
    if (cfg.axis.z.visible) addAxis('z', {s, 0, 0}, right, cfg.ticks.z, cfg.names.z);
}
} // namespace ProGraphics

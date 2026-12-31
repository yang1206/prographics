#include <algorithm>
#include <cmath>
#include <QSet>
#include "charts/report_renderer_p.h"
#include "line_axis_p.h"
#include "line_visible_p.h"
#include "pixel_extrema_p.h"

namespace ProGraphics::detail {
namespace {
QColor color(QVector4D c) { return QColor::fromRgbF(c.x(), c.y(), c.z(), c.w()); }
using Range = LineChart::Range;
using Mode  = ChartExportOptions::LineMode;
struct Span {
    const LineChart::Series* series;
    int                      first, count;
};
struct Projection {
    QRectF  plot;
    Range   x, y;
    bool    logX, logY;
    QPointF point(double a, double b) const {
        if (logX)
            a = std::log10(a);
        if (logY)
            b = std::log10(b);
        return {plot.left() + (a - x.min) / (x.max - x.min) * plot.width(),
                plot.bottom() - (b - y.min) / (y.max - y.min) * plot.height()};
    }
};

// SVG 的绘制引擎不能依赖设备剪裁。按线段裁剪，保留端点均在视口外的穿越线。
bool clip(QPointF& a, QPointF& b, QRectF plot) {
    if (plot.contains(a) && plot.contains(b))
        return true;
    double     lo = 0, hi = 1;
    const auto delta    = b - a;
    const auto restrict = [&](double v, double d, double min, double max) {
        if (!std::isfinite(v) || !std::isfinite(d))
            return false;
        if (!d)
            return v >= min && v <= max;
        double u = (min - v) / d, w = (max - v) / d;
        if (u > w)
            std::swap(u, w);
        lo = std::max(lo, u);
        hi = std::min(hi, w);
        return lo <= hi;
    };
    if (!restrict(a.x(), delta.x(), plot.left(), plot.right()) ||
        !restrict(a.y(), delta.y(), plot.top(), plot.bottom()))
        return false;
    b = a + hi * delta;
    a += lo * delta;
    return true;
}
void drawSeries(QPainter& painter, const Projection& map, const Span& span, int pixels, int threshold) {
    const auto&      s = *span.series;
    const LineStream stream;
    const auto       point = [&](int i) { return map.point(stream.xAt(s, i), s.y.at(i)); };
    if (s.y.size() == 1) {
        if (!map.plot.contains(point(0)))
            return;
        painter.setPen(Qt::NoPen);
        painter.setBrush(s.color);
        painter.drawRect(QRectF(point(0) - QPointF(1.5, 1.5), QSizeF(3, 3)));
        return;
    }
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(s.color, 1., Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
    PixelExtrema reduced;
    if (threshold > 0 && span.count > qint64(pixels) * threshold)
        reduced.update(s, stream, {map.x.min, map.x.max, 0., double(pixels), span.first, span.count, map.logX});
    const auto& ids   = reduced.elements();
    const int   count = ids.isEmpty() ? span.count : int(ids.size());
    QPolygonF   path;
    path.reserve(std::min(4096, count));
    const auto flush = [&] {
        if (path.size() > 1)
            painter.drawPolyline(path);
        path.clear();
    };
    QPointF prev = point(span.first);
    for (int i = 1; i < count; ++i) {
        const auto next = point(ids.isEmpty() ? i + span.first : int(ids.at(i)));
        auto       a = prev, b = next;
        prev = next;
        if (!clip(a, b, map.plot)) {
            flush();
            continue;
        }
        if (!path.isEmpty() && path.last() != a)
            flush();
        if (path.isEmpty())
            path.append(a);
        path.append(b);
        if (path.size() >= 4096)
            flush();
    }
    flush();
}
void frame(QPainter&                       p,
           const Coordinate2D::Config&     cfg,
           QRectF                          plot,
           const QVector<AxisTicks::Tick>& xs,
           const QVector<AxisTicks::Tick>& ys) {
    const auto& g = cfg.grid.xy;
    if (cfg.grid.enabled && g.visible) {
        p.setPen(QPen(color(g.majorColor), g.thickness));
        for (const auto& tick : xs) {
            const auto x = plot.left() + plot.width() * tick.position;
            p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        }
        for (const auto& tick : ys) {
            const auto y = plot.bottom() - plot.height() * tick.position;
            p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        }
    }
    if (cfg.axis.enabled && cfg.axis.x.visible) {
        p.setPen(QPen(color(cfg.axis.x.color), cfg.axis.x.thickness));
        p.drawLine(plot.bottomLeft(), plot.bottomRight());
    }
    if (cfg.axis.enabled && cfg.axis.y.visible) {
        p.setPen(QPen(color(cfg.axis.y.color), cfg.axis.y.thickness));
        p.drawLine(plot.bottomLeft(), plot.topLeft());
    }
}
} // namespace

void ReportRenderer::line(const LineChart& source) {
    const auto& series = source.series();
    const auto  cfg    = source.config();
    // 图例按输出宽度重新换行，过滤图例和手工隐藏序列使用与屏幕相同的 ID 规则。
    if (options.includeLegend && source.m_legend && !source.panelCount()) {
        const auto ids = source.visibleLegendIds();
        const QSet<QString> selected(ids.cbegin(), ids.cend());
        const auto fm   = painter.fontMetrics();
        const int  step = fm.height() + 8;
        int        left = 10, top = 4;
        for (const auto& s : series) {
            if (!s.visible || !selected.contains(s.id))
                continue;
            const auto text  = fm.elidedText(s.name.isEmpty() ? s.id : s.name, Qt::ElideRight, size.width() - 62);
            const int  width = fm.horizontalAdvance(text) + 42;
            if (left + width > size.width() && left > 10) {
                left = 10;
                top += step;
            }
            if (size.height() - top - step < 80) {
                result.error = QStringLiteral("图例过多，请增大导出尺寸或关闭图例");
                return;
            }
            painter.setPen(QPen(s.color, 2.5));
            painter.drawLine(left, top + step / 2, left + 17, top + step / 2);
            painter.setPen(cfg.ticks.x.style.color);
            painter.drawText(QRect(left + 23, top, width - 23, step), Qt::AlignLeft | Qt::AlignVCenter, text);
            left += width;
        }
        const int height = top + (left > 10 ? step : 0);
        painter.translate(0, height);
        size.rheight() -= height;
    }
    // 读数在图外单独排版，以免遮挡测量点和波形。沿用交互层的单位和时间换算。
    if (options.includeCursors && source.areCursorsEnabled() && !source.panelCount()) {
        const auto                      theme = source.theme().value_or(ChartTheme::dark());
        QVector<QPair<QString, QColor>> readings;
        for (int i = 0; i < 2; ++i) {
            if (auto sample = source.cursor(i))
                readings.append({source.cursorRow(i, *sample), i ? theme.cursorB : theme.cursorA});
        }
        const auto differences = source.measurementRows();
        for (const auto& row : differences)
            readings.append({row, cfg.ticks.x.style.color});
        const auto fm   = painter.fontMetrics();
        const int  step = fm.height() + 6;
        int        left = 10, top = 0;
        for (const auto& [row, ink] : std::as_const(readings)) {
            const int width = fm.horizontalAdvance(row);
            if (left + width > size.width() - 10 && left > 10) {
                left = 10;
                top += step;
            }
            if (width > size.width() - 20 || size.height() - top - step < 80) {
                result.error = QStringLiteral("游标读数放不下，请增大导出尺寸或关闭游标");
                return;
            }
            painter.setPen(ink);
            painter.drawText(QRect(left, top, width + 2, step), Qt::AlignLeft | Qt::AlignVCenter, row);
            left += width + 24;
        }
        if (!readings.isEmpty()) {
            painter.translate(0, top + step);
            size.rheight() -= top + step;
        }
    }
    // 仅为排版构建同结构的视图，原控件不改变尺寸或历史。采样数组由 Qt 共享。
    LineChart layout;
    layout.resize(size);
    layout.setFont(source.font());
    if (source.theme())
        layout.setTheme(*source.theme());
    layout.setConfig(cfg);
    const auto grid = source.gridState();
    if (source.panelCount())
        layout.setPanelGrid(int(grid.rows.size()), int(grid.columns.size()));
    layout.applyAxes(source.m_xAxis, source.m_yAxis);
    if (source.panelCount()) {
        QVector<LineChart::Series> names;
        for (const auto& s : series) {
            LineChart::Series entry;
            entry.id    = s.id;
            entry.name  = s.name;
            entry.color = s.color;
            names.append(entry);
        }
        layout.setSeries(std::move(names));
    }
    layout.applyViewState(grid, source.captureView());
    layout.updateAxesLayout();
    const auto& flags = source.renderOptions();
    const int   n     = source.panelCount();
    for (int panel = n ? 0 : -1; panel < n; ++panel) {
        if (grid.maximized >= 0 && grid.maximized != panel)
            continue;
        const auto plot = n ? layout.panelPlotRect(panel) : layout.plotRect();
        if (!plot.isValid()) {
            result.error = QStringLiteral("绘图区过小，请增大导出尺寸");
            return;
        }
        const auto       bounds = n ? layout.panelRange(panel) : layout.chartDataRect();
        const auto       x      = projected({bounds.left(), bounds.right()}, source.m_xAxis);
        const auto       y      = projected({bounds.top(), bounds.bottom()}, source.m_yAxis);
        const Projection map{plot, x, y, logarithmic(source.m_xAxis), logarithmic(source.m_yAxis)};
        if (flags.geometry)
            frame(
                painter, cfg, plot, layout.reportTicks(panel, Qt::Horizontal), layout.reportTicks(panel, Qt::Vertical));
        QVector<Span> spans;
        qint64        points = 0;
        if (flags.data)
            for (int i = n ? panel : 0; i < (n ? std::min(panel + 1, int(series.size())) : int(series.size())); ++i) {
                const auto& s = series.at(i);
                if (!source.isDrawable(s) || !s.color.alpha())
                    continue;
                const auto range = visibleSpan(
                    s.y.size(), bounds.left(), bounds.right(), [&](qsizetype j) { return LineChart::xAt(s, j); });
                if (!range.second)
                    continue;
                spans.append({&s, range.first, range.second});
                points += range.second;
            }
        const QSize pixels = (plot.size() * scale).toSize().expandedTo({1, 1});
        const bool  raster = options.lineMode == Mode::Raster ||
                            (options.lineMode == Mode::Automatic && points > options.vectorPointLimit);
        if (raster && points) {
            QImage layer(pixels, QImage::Format_ARGB32_Premultiplied);
            if (layer.isNull()) {
                result.error = QStringLiteral("无法分配波形图层");
                return;
            }
            layer.fill(Qt::transparent);
            QPainter data(&layer);
            data.setRenderHint(QPainter::Antialiasing);
            data.scale(pixels.width() / plot.width(), pixels.height() / plot.height());
            data.translate(-plot.topLeft());
            const int threshold =
                source.samplingMode() == LineChart::SamplingMode::PixelExtrema ? source.samplingThreshold() : 0;
            for (const auto& span : std::as_const(spans))
                drawSeries(data, map, span, pixels.width(), threshold);
            data.end();
            painter.drawImage(plot, layer);
            recordRaster(pixels);
        } else {
            for (const auto& span : std::as_const(spans))
                drawSeries(painter, map, span, pixels.width(), 0);
        }
        if (!options.includeCursors)
            continue;
        const auto theme = source.theme().value_or(ChartTheme::dark());
        if (n) {
            if (const auto time = source.reportTimeCursor();
                time && *time >= bounds.left() && *time <= bounds.right()) {
                const auto pos = map.point(*time, bounds.top());
                painter.setPen(QPen(theme.timeCursor, 1, Qt::DashLine));
                painter.drawLine(pos, QPointF(pos.x(), plot.top()));
            }
        } else if (source.areCursorsEnabled()) {
            for (int i = 0; i < 2; ++i)
                if (auto s = source.cursor(i)) {
                    auto pos = map.point(s->x, s->y);
                    if (!plot.contains(pos))
                        continue;
                    const auto ink = i ? theme.cursorB : theme.cursorA;
                    painter.setPen(QPen(ink, 1, Qt::DashLine));
                    painter.drawLine(QPointF(pos.x(), plot.top()), QPointF(pos.x(), plot.bottom()));
                    painter.drawLine(QPointF(plot.left(), pos.y()), QPointF(plot.right(), pos.y()));
                    painter.setBrush(ink);
                    painter.drawEllipse(pos, 3, 3);
                }
        }
    }
    if (options.includeAnnotations) {
        layout.setAnnotations(source.annotations());
        layout.paintAnnotations(painter);
    }
    if (flags.text) {
        QVector<TextRenderer::ScreenLabel> items;
        layout.collectCoordinateText(painter, items);
        labels(items, layout);
    }
}
} // namespace ProGraphics::detail

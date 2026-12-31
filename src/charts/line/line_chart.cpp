#include "prographics/charts/line/line_chart.h"
#include "line_axis_p.h"
#include "line_visible_p.h"
#include "line_stream_p.h"
#include "line_interaction_p.h"
#include "pixel_extrema_p.h"
#include "charts/series_legend_p.h"
#include "core/renderer/line_width_p.h"
#include <QKeyEvent>
#include <QGuiApplication>
#include <QHash>
#include <QLocale>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLFunctions_4_1_Core>
#include <QPainter>
#include <QRegion>
#include <QResizeEvent>
#include <QScopedValueRollback>
#include <QThread>
#include <QVector2D>
#include <QWheelEvent>
#include <algorithm>
#include <array>
#include <span>
#include <cmath>
#include <cstring>
#include <limits>

namespace ProGraphics {
namespace {
LineChart::Range expanded(double lo, double hi, bool padding, const detail::Axis& axis) {
    if (detail::logarithmic(axis)) {
        const double a = std::log10(lo), b = std::log10(hi);
        const double pad  = b > a ? (padding ? (b - a) * .05 : 0.) : .5;
        const double left = std::pow(10., a - pad), right = std::pow(10., b + pad);
        return {pad > 0 && left > 0 ? std::min(lo, left) : lo,
                pad > 0 && std::isfinite(right) ? std::max(hi, right) : hi};
    }
    const double pad = hi > lo ? (padding ? (hi - lo) * 0.05 : 0) : std::max(1.0, std::abs(lo) * 0.05);
    const double min = std::isfinite(lo - pad) ? lo - pad : lo;
    const double max = std::isfinite(hi + pad) ? hi + pad : hi;
    if (!std::isfinite(max - min))
        return {lo, hi};
    return {min, max};
}
QString deltaText(detail::Axis axis, double value) {
    axis.scale = LineChart::AxisScale::Linear;
    if (axis.format == LineChart::AxisFormat::DateTimeUtc)
        axis.format = LineChart::AxisFormat::ElapsedTime;
    return detail::formatValue(axis, value);
}
QString reading(const LineChart& chart, const LineChart::Sample& s) {
    return QStringLiteral("%1  [%2]  X %3   Y %4")
        .arg(s.seriesId)
        .arg(s.index)
        .arg(chart.formatAxisValue(Qt::Horizontal, s.x), chart.formatAxisValue(Qt::Vertical, s.y));
}

}

// Qt 合成的普通覆盖层：鼠标移动和游标读数不需要重传或读回 GL 数据。
class LineChartOverlay final : public QWidget {
  public:
    explicit LineChartOverlay(LineChart& chart) : QWidget(&chart), m_chart(chart) {
        connect(&chart, &BaseGLWidget::themeChanged, this, [this] { update(); });
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFocusPolicy(Qt::NoFocus);
    }

    void updateInteraction() {
        const auto dirty = m_paintedInteraction.united(m_chart.interactionRegion(nullptr));
        if (!dirty.isEmpty())
            update(dirty);
    }

    void updateHover() {
        // 连续移动可能合并为一次绘制，旧区域始终取最后实际绘制的位置。
        const auto plot  = m_chart.plotRect().intersected(QRectF(rect()));
        const auto dirty = QRegion(m_paintedHover).united(hover(plot, nullptr));
        if (!dirty.isEmpty())
            update(dirty);
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        m_chart.paintAnnotations(p);
        m_paintedInteraction = m_chart.interactionRegion(&p);
        if (m_chart.m_panels) {
            m_chart.paintTimeCursor(p);
            return;
        }
        const QRectF plot = m_chart.plotRect().intersected(QRectF(rect()));
        if (!plot.isValid())
            return;
        p.setClipRect(plot);
        QStringList            rows;
        std::array<QPointF, 2> markers;
        size_t                 markerCount = 0;
        if (m_chart.m_cursorsEnabled) {
            for (int i = 0; i < 2; ++i)
                if (auto s = m_chart.cursor(i)) {
                    auto pos = m_chart.mapFromChart({s->x, s->y});
                    if (!pos)
                        continue;
                    const auto&  theme = m_chart.theme();
                    const QColor color = i == 0 ? (theme ? theme->cursorA : QColor(255, 214, 92))
                                                : (theme ? theme->cursorB : QColor(245, 139, 206));
                    p.setPen(QPen(color, 1, Qt::DashLine));
                    p.drawLine(QPointF(pos->x(), plot.top()), QPointF(pos->x(), plot.bottom()));
                    p.drawLine(QPointF(plot.left(), pos->y()), QPointF(plot.right(), pos->y()));
                    p.setBrush(color);
                    p.drawEllipse(*pos, 4, 4);
                    if (plot.contains(*pos))
                        markers[markerCount++] = *pos;
                    rows << m_chart.cursorRow(i, *s);
                }
            rows << m_chart.measurementRows();
        }
        if (!rows.isEmpty())
            card(plot, rows.join('\n'), plot.topLeft() + QPointF(10, 10), &p, {markers.data(), markerCount});
        m_paintedHover = hover(plot, &p);
    }

  private:
    QRectF
    card(QRectF plot, const QString& text, QPointF at, QPainter* p, std::span<const QPointF> markers = {}) const {
        const auto metrics = p ? p->fontMetrics() : fontMetrics();
        QRectF     box     = metrics.boundingRect(QRect(0, 0, 10000, 1000), Qt::TextExpandTabs, text);
        box.adjust(-7, -4, 7, 4);
        box.moveTopLeft(at);
        box.moveLeft(std::clamp(box.left(), plot.left(), std::max(plot.left(), plot.right() - box.width())));
        box.moveTop(std::clamp(box.top(), plot.top(), std::max(plot.top(), plot.bottom() - box.height())));
        // 默认左上角。仅在读数框遮挡测量点时尝试其余三个角。
        if (!markers.empty()) {
            const double right  = std::max(plot.left(), plot.right() - box.width() - 10);
            const double bottom = std::max(plot.top(), plot.bottom() - box.height() - 10);
            for (QPointF origin :
                 {box.topLeft(), QPointF(right, box.top()), QPointF(box.left(), bottom), QPointF(right, bottom)}) {
                const auto bounds = QRectF(origin, box.size()).adjusted(-6, -6, 6, 6);
                if (std::none_of(markers.begin(), markers.end(), [&](QPointF pos) { return bounds.contains(pos); })) {
                    box.moveTopLeft(origin);
                    break;
                }
            }
        }
        if (p) {
            const auto& theme = m_chart.theme();
            p->setPen(theme ? theme->panelBorder : QColor(180, 200, 220));
            p->setBrush(theme ? theme->panelBackground : QColor(16, 26, 42, 235));
            p->drawRoundedRect(box, 3, 3);
            p->setPen(theme ? theme->panelText : QColor(Qt::white));
            p->drawText(box.adjusted(7, 4, -7, -4), Qt::AlignLeft | Qt::AlignVCenter, text);
        }
        return box;
    }
    QRect hover(QRectF plot, QPainter* p) const {
        if (!m_chart.m_hoverEnabled || !m_chart.m_hover || !plot.isValid())
            return {};
        const auto& s   = *m_chart.m_hover;
        const auto  pos = m_chart.mapFromChart({s.x, s.y});
        if (!pos || !plot.contains(*pos))
            return {};
        if (p) {
            const auto& theme = m_chart.theme();
            p->setPen(QPen(theme ? theme->titleText : QColor(Qt::white), 1.5));
            p->setBrush(Qt::NoBrush);
            p->drawEllipse(*pos, 5, 5);
        }
        const auto   box = card(plot, reading(m_chart,s), *pos + QPointF(14, 18), p);
        const QRectF marker(*pos - QPointF(5, 5), QSizeF(10, 10));
        const double pad = 1 + 1 / devicePixelRatioF();
        return box.united(marker).adjusted(-pad, -pad, pad, pad).intersected(QRectF(rect())).toAlignedRect();
    }
    QRegion    m_paintedInteraction;
    QRect      m_paintedHover;
    LineChart& m_chart;
};

struct LineChart::Gpu {
    QOpenGLFunctions_4_1_Core gl;
    QOpenGLShaderProgram program;
    QOpenGLBuffer buffer{QOpenGLBuffer::VertexBuffer};
    QOpenGLVertexArrayObject vao;
    struct Region {
        int offset = 0;
        int stride = 0;
    };
    QVector<Region> regions;
    struct Sampling {
        detail::PixelExtrema extrema;
        QOpenGLBuffer elements{QOpenGLBuffer::IndexBuffer};
    };
    std::vector<std::unique_ptr<Sampling>> sampling;
    bool drawSampled(int i,const Series& s,const detail::LineStream& stream,detail::PixelExtrema::View view,DrawStats& stats);
    GLint origin = -1, span = -1, uniformX = -1, indexOffset = -1;
    int capacity = 0;
    std::vector<std::unique_ptr<Grid>> grids;
    std::array<GLfloat,2> lineWidthRange{1,1};
};

struct LineChart::Data {
    QHash<QString, qsizetype>   seriesIndex;
    QVector<Range>              yBounds;
    QVector<detail::LineStream> streams;
    QVector<Series>             ordered;
    quint64                     uploadedBytes = 0;
    bool                        repack        = true;
    bool                        appended      = false;
    SamplingMode samplingMode = SamplingMode::FullResolution;
    int threshold = 64;
    DrawStats drawStats;
    LegendStyle legendStyle = LegendStyle::Classic;
    QString legendTitle;
    bool legendCountVisible = false;
};

struct LineChart::Layout {
    Coordinate2D::Config config;
    QSize widgetSize;
    int legendHeight=0;
    Range x,y;
    qreal dpr=0;
    int dpiX=0,dpiY=0;
    QFont appFont;
    QVector<TextRenderer::ScreenLabel> labels;
    qsizetype yTitleIndex=-1;
    QRect cell;
    QRectF plot;
    QVector<AxisTicks::Tick> xs,ys;
    Range fitX,fitY,viewX,viewY;
    QMatrix4x4 projection;
    Qt::Orientations initialized;
    bool hasData=false, gridDirty=true;
    bool valid=false,updating=false;
};

namespace {
// 同一轮布局的各子图共用绘制设备和刻度字体。横纵轴独立，允许仅联动一轴。
struct TickMeasurements {
    using Key=QPair<QPair<double,double>,double>; // 量程和轴长（逻辑像素）
    QHash<Key,QVector<AxisTicks::Tick>> ticks;
    QHash<QString,QRect> bounds;

    QRect measure(const QFontMetrics& font,const QString& text) {
        auto it=bounds.constFind(text);
        if (it!=bounds.cend()) return it.value();
        return bounds.insert(text,font.boundingRect(text)).value();
    }
};
struct PlotMeasurements { TickMeasurements x,y; };
}

struct LineChart::Panels {
    PlotMeasurements measurements;
    QVector<double> rows,columns;
    QVector<Layout> items;
    QSize layoutSize;
    Qt::Orientations linked=Qt::Horizontal;
    int maximized=-1, drag=-1;
    // 正数为列边界，负数为行边界。
    int divider=0;
    int dividerAt(QPointF pos) const {
        if (maximized>=0) return 0;
        for (int i=1;i<columns.size();++i)
            if (std::abs(items.at(i).cell.left()-pos.x())<=4) return i;
        for (int i=1;i<rows.size();++i)
            if (std::abs(items.at(i*columns.size()).cell.top()-pos.y())<=4) return -i;
        return 0;
    }
    void moveDivider(QPointF pos) {
        const bool column=divider>0;
        auto& weights=column?columns:rows;
        const int i=std::abs(divider);
        const int stride=column?1:int(columns.size());
        const auto span=items.at((i-1)*stride).cell.united(items.at(i*stride).cell);
        const double length=column?span.width():span.height();
        const double offset=column?pos.x()-span.left():pos.y()-span.top();
        if (length<=0) return;
        const double minimum=std::min(0.5,(column?100:80)/length);
        const double sum=weights[i-1]+weights[i];
        weights[i-1]=sum*std::clamp(offset/length,minimum,1-minimum);
        weights[i]=sum-weights[i-1];
    }
    std::optional<double> time;
    QRegion paintedTime;
    QRegion timeLines(const LineChart& chart, QPainter* painter=nullptr) const {
        if (!time) return {};
        QRegion area;
        const double pad=1+1/chart.devicePixelRatioF();
        for (int i=0;i<items.size();++i) {
            const auto plot=chart.panelPlotRect(i);
            const auto p=chart.mapFromPanel(i,{*time,chart.panelRange(i).top()});
            if (p && p->x()>=plot.left() && p->x()<=plot.right()) {
                const QPointF top(p->x(),plot.top()),bottom(p->x(),plot.bottom());
                if (painter) painter->drawLine(top,bottom);
                area+=QRectF(top,bottom).adjusted(-pad,-pad,pad,pad).toAlignedRect();
            }
        }
        return area;
    }

    bool contains(int i) const { return i>=0 && i<items.size(); }
};

bool LineChart::valid(Range r) {
    return std::isfinite(r.min) && std::isfinite(r.max) && r.max>r.min && std::isfinite(r.max-r.min);
}
double LineChart::xAt(const Series& s, qsizetype i) {
    return s.x.isEmpty() ? std::fma(double(i),s.xStep,s.xStart) : s.x[i];
}
const LineChart::Series* LineChart::findSeries(const QString& id) const {
    const auto index=m_data->seriesIndex.value(id,-1);
    return index<0 ? nullptr : &m_series.at(index);
}

LineChart::LineChart(QWidget* parent) : Coordinate2D(parent), m_interaction(std::make_unique<Interaction>()) {
    m_data=std::make_unique<Data>();
    m_layout=std::make_unique<Layout>();
    setFormat(chartSurfaceFormat());
    setMouseTracking(true); setFocusPolicy(Qt::StrongFocus);
    auto cfg=config();
    cfg.displayMode=DisplayMode::Stretch;
    cfg.grid.xy.sineWave.visible=false;
    cfg.grid.xy.spacing=1.25f;
    cfg.grid.xy.majorColor=QVector4D(0.45f,0.55f,0.68f,0.4f);
    cfg.grid.xy.minorColor=QVector4D(0.35f,0.43f,0.55f,0.2f);
    cfg.axis.x.color=cfg.axis.y.color=QVector4D(0.75f,0.8f,0.88f,1);
    cfg.ticks.x.range={0,1,0.25f}; cfg.ticks.y.range={0,1,0.25f};
    cfg.names.x.text="X"; cfg.names.y.text="Y";
    setConfig(cfg); updateTicks();
    m_overlay=new LineChartOverlay(*this); m_overlay->setGeometry(rect());
}
LineChart::~LineChart() { cleanupGL(); }
void LineChart::cleanupGL() {
    QObject::disconnect(m_contextConnection);
    if (m_gpu) { makeCurrent(); m_gpu.reset(); doneCurrent(); }
    m_data->repack=true;
}

bool LineChart::acceptsScales(const AxisOptions& x, const AxisOptions& y) const {
    if (!detail::validAxis(x) || !detail::validAxis(y))
        return false;
    if (!detail::logarithmic(x) && !detail::logarithmic(y))
        return true;
    for (qsizetype i = 0; i < m_series.size(); ++i) {
        const auto& s = m_series.at(i);
        if (s.y.isEmpty())
            continue;
        if ((detail::logarithmic(x) && m_data->streams.at(i).xAt(s, 0) <= 0) ||
            (detail::logarithmic(y) && m_data->yBounds.at(i).min <= 0))
            return false;
    }
    return true;
}

void LineChart::applyAxes(const AxisOptions& x, const AxisOptions& y) {
    const bool rescale = x.scale != m_xAxis.scale || y.scale != m_yAxis.scale;
    m_xAxis            = x;
    m_yAxis            = y;
    m_layout->valid    = false;
    if (rescale)
        m_data->repack = true;
    // 线性轴的旧留白可能越过零。切换时只替换不再有效的量程，空轴保留首帧适配。
    const Range fallback{1, 10};
    Range       allX{}, allY{};
    bool        first = true;
    for (qsizetype i = 0; i < m_series.size(); ++i) {
        const auto& s = m_series.at(i);
        if (s.y.isEmpty())
            continue;
        const auto& stream = m_data->streams.at(i);
        const auto  bounds = m_data->yBounds.at(i);
        const auto  fx     = expanded(stream.xAt(s, 0), stream.xAt(s, s.y.size() - 1), false, x);
        const auto  fy     = expanded(bounds.min, bounds.max, true, y);
        if (m_panels) {
            m_panels->items[i].fitX = fx;
            m_panels->items[i].fitY = fy;
        } else if (!isDrawable(s))
            continue;
        allX  = first ? fx : Range{std::min(allX.min, fx.min), std::max(allX.max, fx.max)};
        allY  = first ? fy : Range{std::min(allY.min, fy.min), std::max(allY.max, fy.max)};
        first = false;
    }
    if (first)
        allX = allY = fallback;
    if (!detail::acceptsRange(m_x, x))
        m_x = allX;
    if (!detail::acceptsRange(m_y, y))
        m_y = allY;
    if (m_panels)
        for (auto& item : m_panels->items) {
            item.valid = false;
            if (!detail::acceptsRange(item.viewX, x))
                item.viewX = m_panels->linked.testFlag(Qt::Horizontal) ? allX : item.hasData ? item.fitX : fallback;
            if (!detail::acceptsRange(item.viewY, y))
                item.viewY = m_panels->linked.testFlag(Qt::Vertical) ? allY : item.hasData ? item.fitY : fallback;
        }
}
void LineChart::updateAxesLayout() {
    m_hover.reset();
    updateTicks();
    invalidateCoordinateText();
    refreshSelectionProjection(true);
    update();
    updateOverlay();
}
bool LineChart::setAxisOptions(Qt::Orientation axis, const AxisOptions& options) {
    if (axis != Qt::Horizontal && axis != Qt::Vertical)
        return false;
    if (axisOptions(axis) == options)
        return true;
    const auto x = axis == Qt::Horizontal ? options : m_xAxis;
    const auto y = axis == Qt::Vertical ? options : m_yAxis;
    if (!acceptsScales(x, y) || !validAnnotations(annotations(), x, y))
        return false;
    const bool rescale = x.scale != m_xAxis.scale || y.scale != m_yAxis.scale;
    const auto before  = captureView();
    endAnnotation(false);
    cancelBoxZoom();
    cancelSelection();
    applyAxes(x, y);
    if (rescale)
        clearViewHistory();
    updateAxesLayout();
    emit axisOptionsChanged();
    if (before != captureView())
        emit viewRangeChanged();
    return true;
}

bool LineChart::setSeries(QVector<Series> series) {
    if (m_panels && series.size()>m_panels->items.size()) return false;
    QVector<Range> yBounds;
    yBounds.reserve(series.size());
    QHash<QString,qsizetype> ids;
    ids.reserve(series.size());
    double xmin=std::numeric_limits<double>::infinity(), xmax=-xmin, ymin=xmin, ymax=-xmin;
    qsizetype count=0;
    // 与调用方的外层容器分离，避免提交前持有的可写引用在之后改变序列 ID。
    for (const auto& s:series) {
        if (s.id.isEmpty() || ids.contains(s.id) || !s.color.isValid()) return false;
        ids.insert(s.id,ids.size());
        if ((!s.x.isEmpty() && s.x.size()!=s.y.size()) ||
            (s.x.isEmpty() && (!std::isfinite(s.xStart) || !std::isfinite(s.xStep) || s.xStep<=0))) return false;
        if (s.y.size()>(std::numeric_limits<int>::max()/int(sizeof(QVector4D)))-count) return false;
        count+=s.y.size();
        if (s.y.isEmpty()) {
            yBounds.append(Range{});
            continue;
        }
        // 等间隔 X 已验证正步长，末点有限即可保证中间点有限且非递减。
        const double first = xAt(s, 0), last = xAt(s, s.y.size() - 1);
        if (!std::isfinite(first) || !std::isfinite(last)) return false;
        for (qsizetype i = 1; i < s.x.size(); ++i)
            if (!(s.x[i] >= s.x[i - 1])) return false;
        double low, high;
        if (!detail::seriesBounds(s.y, low, high)) return false;
        if ((detail::logarithmic(m_xAxis) && first<=0) || (detail::logarithmic(m_yAxis) && low<=0)) return false;
        yBounds.append({low, high});
        xmin=std::min(xmin,first); xmax=std::max(xmax,last);
        ymin=std::min(ymin,low); ymax=std::max(ymax,high);
    }
    if (count && (!std::isfinite(xmax-xmin) || !std::isfinite(ymax-ymin))) return false;
    m_series=std::move(series);
    m_data->seriesIndex=std::move(ids);
    m_data->streams.fill({}, m_series.size());
    m_data->ordered.clear();
    m_data->appended=false;
    bool addedSelection = false;
    if (m_legend) {
        for (const auto& s : std::as_const(m_series))
            addedSelection |= m_legend->observe(s.id, s.name, s.color, s.visible);
    }
    m_data->yBounds=std::move(yBounds);
    m_data->repack=true;
    refreshData(count!=0,true);
    if (addedSelection) emit legendVisibilityChanged(visibleLegendIds());
    return true;
}

const QVector<LineChart::Series>& LineChart::series() const {
    if (!m_data->ordered.isEmpty())
        return m_data->ordered;
    const auto& streams = std::as_const(m_data->streams);
    if (std::none_of(streams.begin(), streams.end(), [](const auto& stream) { return stream.head != 0; }))
        return m_series;
    m_data->ordered = m_series;
    for (qsizetype i = 0; i < m_series.size(); ++i)
        streams.at(i).order(m_data->ordered[i]);
    return m_data->ordered;
}

qsizetype LineChart::sampleCount(const QString& id) const {
    const auto* s = findSeries(id);
    return s ? s->y.size() : 0;
}

quint64 LineChart::dataUploadBytes() const { return m_data->uploadedBytes; }

bool LineChart::setSamplingMode(SamplingMode mode, int threshold) {
    if (threshold < 4 || (mode != SamplingMode::FullResolution && mode != SamplingMode::PixelExtrema))
        return false;
    if (m_data->samplingMode == mode && m_data->threshold == threshold)
        return true;
    m_data->samplingMode = mode;
    m_data->threshold    = threshold;
    update();
    return true;
}

int LineChart::samplingThreshold() const { return m_data->threshold; }

LineChart::SamplingMode LineChart::samplingMode() const { return m_data->samplingMode; }

LineChart::DrawStats LineChart::lastDrawStats() const { return m_data->drawStats; }

bool LineChart::appendSamples(const QVector<SampleBatch>& batches, qsizetype maxSamples) {
    if (QThread::currentThread() != thread() || maxSamples < 0 || batches.size() > m_series.size())
        return false;
    if (batches.isEmpty())
        return true;
    QVector<detail::LineStream::Change> changes(m_series.size());
    bool                                any = false;
    for (const auto& batch : batches) {
        const auto i = m_data->seriesIndex.value(batch.id, -1);
        if (i < 0 || changes.at(i).batch)
            return false;
        auto& change = changes[i];
        change.batch = &batch;
        if (batch.y.isEmpty()) {
            if (!batch.x.isEmpty())
                return false;
            continue;
        }
        if ((detail::logarithmic(m_xAxis) && (batch.x.isEmpty()?m_series.at(i).xStart:batch.x.first())<=0) ||
            (detail::logarithmic(m_yAxis) && std::any_of(batch.y.cbegin(),batch.y.cend(),[](double y){return y<=0;})))
            return false;
        if (!m_data->streams[i].plan(m_series.at(i), m_data->yBounds.at(i), batch, maxSamples, change) ||
            (detail::logarithmic(m_xAxis) && change.x.min<=0))
            return false;
        any = true;
    }
    if (!any)
        return true;

    // 先检查整张图的跨度和 GL 缓冲上限，保证多通道要么全部前进，要么全部保留。
    double    xmin = std::numeric_limits<double>::infinity(), xmax = -xmin, ymin = xmin, ymax = -xmin;
    qsizetype count        = 0;
    qint64    totalScalars = 0;
    for (qsizetype i = 0; i < m_series.size(); ++i) {
        const auto& s      = m_series.at(i);
        const auto& stream = m_data->streams.at(i);
        const auto& change = changes.at(i);
        const auto  size   = change.size ? change.size : s.y.size();
        if (!size)
            continue;
        if (size > std::numeric_limits<int>::max() / int(sizeof(QVector4D)) - count)
            return false;
        count += size;
        const bool uniform = change.size ? change.batch->x.isEmpty() : s.x.isEmpty();
        totalScalars += (size + 1) * (uniform && !detail::logarithmic(m_xAxis) ? 1 : 2);
        const Range x = change.size ? change.x : Range{stream.xAt(s, 0), stream.xAt(s, size - 1)};
        const Range y = change.size ? change.y : m_data->yBounds.at(i);
        xmin          = std::min(xmin, x.min);
        xmax          = std::max(xmax, x.max);
        ymin          = std::min(ymin, y.min);
        ymax          = std::max(ymax, y.max);
    }
    if (totalScalars > INT_MAX / qint64(sizeof(double)) || !std::isfinite(xmax - xmin) || !std::isfinite(ymax - ymin))
        return false;

    m_data->ordered.clear();
    for (qsizetype i = 0; i < m_series.size(); ++i) {
        const auto& change = changes.at(i);
        if (!change.size)
            continue;
        auto& stream = m_data->streams[i];
        auto& s      = m_series[i];
        for (auto& cursor : m_cursors) {
            if (cursor.id != s.id)
                continue;
            if (cursor.index < change.drop || cursor.index >= s.y.size())
                cursor = {};
            else
                cursor.index -= change.drop;
        }
        if (change.size < s.y.size() || (stream.head && change.size != s.y.size()))
            m_data->repack = true;
        stream.apply(s, change, maxSamples);
        m_data->yBounds[i] = change.y;
    }
    m_data->appended = true;
    refreshData(true, false);
    return true;
}

void LineChart::refreshData(bool hasData, bool replacement) {
    if (m_panels) {
        bool relayout = replacement;
        for (int i = 0; i < m_panels->items.size(); ++i) {
            auto& item   = m_panels->items[i];
            item.hasData = i < m_series.size() && !m_series.at(i).y.isEmpty();
            if (!item.hasData)
                continue;
            const auto& s      = m_series.at(i);
            const auto& stream = m_data->streams.at(i);
            const auto  y      = m_data->yBounds.at(i);
            item.fitX          = expanded(stream.xAt(s, 0), stream.xAt(s, s.y.size() - 1), false,m_xAxis);
            item.fitY          = expanded(y.min, y.max, true,m_yAxis);
            if (!item.initialized.testFlag(Qt::Horizontal)) {
                item.viewX = item.fitX;
                relayout   = true;
            }
            if (!item.initialized.testFlag(Qt::Vertical)) {
                item.viewY = item.fitY;
                relayout   = true;
            }
            item.initialized = Qt::Horizontal | Qt::Vertical;
        }
        if (m_initialFitAxes && hasData)
            fitToData();
        else if (relayout)
            layoutPanels();
        update();
        updateOverlay();
        return;
    }
    if (m_initialFitAxes && hasData)
        fitToData(m_initialFitAxes);
    m_hover =
        m_hoverEnabled && m_hoverPosition && !m_panning && m_dragCursor < 0 ? sampleAt(*m_hoverPosition) : std::nullopt;
    update();
    updateOverlay();
    emit cursorsChanged();
}
void LineChart::clear() {
    cancelBoxZoom();
    clearViewHistory();
    setCrosshair({});
    const bool hadSelection = m_legend && !visibleLegendIds().isEmpty();
    if (m_legend) m_legend->resetEntries();
    setSeries({}); clearCursors();
    if (hadSelection) emit legendVisibilityChanged({});
}
void LineChart::applyTheme(const ChartTheme& theme) {
    if (m_legend) m_legend->setColors(theme.panelText, theme.panelBackground, theme.panelBorder);
    Coordinate2D::applyTheme(theme);
}

void LineChart::setLegendEnabled(bool enabled) { configureLegend(enabled,std::nullopt); }
void LineChart::setLegendEnabled(bool enabled,const QStringList& ids) { configureLegend(enabled,ids); }
void LineChart::setLegendStyle(LegendStyle style) {
    if (m_data->legendStyle == style) return;
    m_data->legendStyle = style;
    if (!m_legend) return;
    m_legend->setPresentation(style == LegendStyle::Lightweight, m_data->legendTitle, m_data->legendCountVisible);
    m_layout->valid = false;
    updateCoordinateLayout();
    update();
}

void LineChart::setLegendTitle(const QString& title) {
    if (m_data->legendTitle == title) return;
    m_data->legendTitle = title;
    if (m_legend && m_data->legendStyle == LegendStyle::Lightweight)
        m_legend->setPresentation(true, title, m_data->legendCountVisible);
}

void LineChart::setLegendCountVisible(bool visible) {
    if (m_data->legendCountVisible == visible) return;
    m_data->legendCountVisible = visible;
    if (m_legend && m_data->legendStyle == LegendStyle::Lightweight)
        m_legend->setPresentation(true, m_data->legendTitle, visible);
}

QStringList LineChart::visibleLegendIds() const {
    return m_legend ? m_legend->selectedIds() : QStringList{};
}

void LineChart::setVisibleLegendIds(const QStringList& ids) {
    if (m_legend) m_legend->setSelectedIds(ids);
}

void LineChart::configureLegend(bool enabled,std::optional<QStringList> ids) {
    if (m_panels && enabled) return;
    if (!enabled && !m_legend) return;
    const auto previous = visibleLegendIds();
    if (enabled) {
        if (!m_legend) {
            m_legend = new detail::SeriesLegend(this, [this] {
                visibilityChanged();
                emit legendVisibilityChanged(visibleLegendIds());
            });
            m_legend->setPresentation(m_data->legendStyle == LegendStyle::Lightweight,
                                      m_data->legendTitle, m_data->legendCountVisible);
            if (theme()) m_legend->setColors(theme()->panelText, theme()->panelBackground, theme()->panelBorder);
        }
        m_legend->restrictTo(std::move(ids));
        for (const auto& s : std::as_const(m_series)) m_legend->observe(s.id, s.name, s.color, s.visible);
        m_legend->show();
    } else {
        delete m_legend;
        m_legend = nullptr;
    }
    m_layout->valid = false;
    updateCoordinateLayout();
    visibilityChanged();
    const auto current = visibleLegendIds();
    // 单独调整展示顺序不会改变用户选择。
    if (!std::is_permutation(previous.cbegin(), previous.cend(), current.cbegin(), current.cend()))
        emit legendVisibilityChanged(current);
}
bool LineChart::isDrawable(const Series& s) const {
    return s.visible && (!m_legend || m_legend->allows(s.id));
}
void LineChart::visibilityChanged() {
    m_hover.reset(); update(); updateOverlay(); emit cursorsChanged();
}
bool LineChart::setSeriesVisible(const QString& id,bool visible) {
    const auto index=m_data->seriesIndex.value(id,-1);
    if (index<0) return false;
    m_data->ordered.clear();
    auto& s=m_series[index];
    s.visible=visible;
    if (m_legend) m_legend->observe(s.id, s.name, s.color, s.visible);
    visibilityChanged(); return true;
}
bool LineChart::setSeriesColor(const QString& id,const QColor& color) {
    if (!color.isValid()) return false;
    const auto index=m_data->seriesIndex.value(id,-1);
    if (index<0) return false;
    m_data->ordered.clear();
    auto& s=m_series[index];
    s.color = color;
    if (m_legend) m_legend->observe(s.id, s.name, s.color, s.visible);
    update();
    return true;
}
QRectF LineChart::chartDataRect() const { return QRectF(QPointF(m_x.min,m_y.min),QPointF(m_x.max,m_y.max)); }
bool LineChart::setViewRange(Range x,Range y) {
    if (m_panels) return false;
    return setViewRangeAt(x,y,{},{},{});
}
Qt::Orientations LineChart::initializedAxes(int panel) const {
    if (m_panels)
        return m_panels->items.at(panel).initialized;
    return (Qt::Horizontal | Qt::Vertical) & ~m_initialFitAxes;
}
bool LineChart::setViewRangeAt(Range            x,
                               Range            y,
                               QPointF          pixel,
                               QPointF          value,
                               Qt::Orientations anchoredAxes,
                               Qt::Orientations assignedAxes) {
    if (!validView(x,y))
        return false;
    // 联动可能早于首批数据。仅固定收到的轴，其他轴仍需在首帧按本图数据取量程。
    m_initialFitAxes &= ~assignedAxes;
    if (!anchoredAxes && x.min == m_x.min && x.max == m_x.max && y.min == m_y.min && y.max == m_y.max)
        return true;
    const auto previousX = m_x, previousY = m_y;
    m_x = x;
    m_y = y;
    correctAnchor(-1, m_x, m_y, pixel, value, anchoredAxes);
    if (m_x.min == previousX.min && m_x.max == previousX.max && m_y.min == previousY.min && m_y.max == previousY.max)
        return true;
    refreshSelectionProjection();
    m_hover.reset();
    update();
    updateOverlay();
    emit viewRangeChanged();
    return true;
}
// 刻度字宽变化后以最终绘图区校正滚轮和拖动锚点。
void LineChart::correctAnchor(int panel, Range& x, Range& y, QPointF pixel, QPointF value, Qt::Orientations axes) {
    for (int pass = 0;; ++pass) {
        updateTicks();
        if (!axes || pass == 8)
            return;
        const auto mapped    = panel < 0 ? mapToChart(pixel) : mapToPanel(panel, pixel);
        const auto projected = panel < 0 ? mapFromChart(value) : mapFromPanel(panel, value);
        if (!mapped || !projected)
            return;
        const bool horizontal = axes.testFlag(Qt::Horizontal), vertical = axes.testFlag(Qt::Vertical);
        if ((!horizontal || std::abs(projected->x() - pixel.x()) < 0.00001) &&
            (!vertical || std::abs(projected->y() - pixel.y()) < 0.00001))
            return;
        const Range nextX = horizontal ? detail::shifted(x, m_xAxis, mapped->x(), value.x()) : x;
        const Range nextY = vertical ? detail::shifted(y, m_yAxis, mapped->y(), value.y()) : y;
        if (!validView(nextX, nextY))
            return;
        if (nextX.min == x.min && nextX.max == x.max && nextY.min == y.min && nextY.max == y.max)
            return;
        x = nextX;
        y = nextY;
    }
}

void LineChart::fitToData(Qt::Orientations axes) {
    if (m_panels) { fitPanels(-1,axes); return; }
    double xmin=std::numeric_limits<double>::infinity(),xmax=-xmin,ymin=xmin,ymax=-xmin;
    for (qsizetype i = 0; i < m_series.size(); ++i) {
        const auto& s = m_series.at(i);
        if (!isDrawable(s) || s.y.isEmpty()) continue;
        const auto& stream=m_data->streams.at(i);
        xmin=std::min(xmin,stream.xAt(s,0)); xmax=std::max(xmax,stream.xAt(s,s.y.size()-1));
        ymin=std::min(ymin,m_data->yBounds.at(i).min); ymax=std::max(ymax,m_data->yBounds.at(i).max);
    }
    if (!std::isfinite(xmin)) return;
    setViewRange(axes.testFlag(Qt::Horizontal)?expanded(xmin,xmax,false,m_xAxis):m_x,
                 axes.testFlag(Qt::Vertical)?expanded(ymin,ymax,true,m_yAxis):m_y);
}
void LineChart::updateTicks() {
    updateCoordinateLayout();
}

void LineChart::updateCoordinateLayout() {
    if (!m_layout || m_layout->updating) return;
    if (m_panels) { layoutPanels(); return; }
    layoutPlot(*m_layout,size(),config(),m_x,m_y);
}

void LineChart::layoutPlot(Layout& layout,QSize extent,Config current,Range xRange,Range yRange) {
    auto* legend=m_panels ? nullptr : m_legend;
    // 工具栏样式和按钮的实际尺寸会随宿主及 DPI 变化，不能只按字体估算高度。
    if (legend && !theme()) legend->setColors(current.ticks.x.style.color);
    const int legendHeight=legend ? legend->sizeHint().height() : 0;
    const auto sameStyle=[](const TextRenderer::TextStyle& a,const TextRenderer::TextStyle& b,bool ignoreColor=false) {
        return a.fontFamily==b.fontFamily && a.fontSize==b.fontSize && a.bold==b.bold && a.italic==b.italic && (ignoreColor || a.color==b.color);
    };
    const auto sameName=[&](const AxisName::NameConfig& a,const AxisName::NameConfig& b,bool ignoreColor=false) {
        return a.visible==b.visible && a.text==b.text && a.unit==b.unit && sameStyle(a.style,b.style,ignoreColor);
    };
    const auto& old=layout.config;
    const double w=extent.width(),h=extent.height(),pad=std::min(8.0,std::min(w,h)/4);
    const auto title=[](const AxisName::NameConfig& name) { return name.text+(name.unit.isEmpty()?QString():" ("+name.unit+")"); };
    const int titleWidth=std::max(0,int(w-2*pad)-(legend ? 48 : 0));
    // 网格显隐和颜色只影响几何绘制。线宽仍参与下方排版检查，给刻度留出间距。
    auto& grid=layout.config.grid.xy;
    const auto& next=current.grid.xy;
    if (grid.visible!=next.visible || grid.majorColor!=next.majorColor || grid.minorColor!=next.minorColor) {
        grid.visible=next.visible;
        grid.majorColor=next.majorColor;
        grid.minorColor=next.minorColor;
        layout.gridDirty=true;
    }
    const auto appFont=QGuiApplication::font();
    if(layout.valid && layout.legendHeight==legendHeight && layout.widgetSize==extent && layout.dpr==devicePixelRatioF() &&
       layout.dpiX==logicalDpiX() && layout.dpiY==logicalDpiY() && layout.appFont==appFont &&
       layout.x.min==xRange.min && layout.x.max==xRange.max && layout.y.min==yRange.min && layout.y.max==yRange.max &&
       old.size==current.size && old.displayMode==current.displayMode &&
       old.margin.left==current.margin.left && old.margin.right==current.margin.right &&
       old.margin.top==current.margin.top && old.margin.bottom==current.margin.bottom &&
       old.axis.x.thickness==current.axis.x.thickness && old.axis.y.thickness==current.axis.y.thickness &&
       old.grid.xy.thickness==current.grid.xy.thickness && old.ticks.enabled==current.ticks.enabled &&
       old.ticks.x.visible==current.ticks.x.visible && old.ticks.y.visible==current.ticks.y.visible &&
       sameStyle(old.ticks.x.style,current.ticks.x.style) && sameStyle(old.ticks.y.style,current.ticks.y.style) &&
       old.names.enabled==current.names.enabled && sameName(old.names.x,current.names.x)) {
        const auto& name=current.names.y;
        if (sameName(old.names.y,name,bool(m_panels))) {
            // 通道颜色随数据帧变化时，标题位置和刻度不变。被裁掉的标题没有对应标签。
            if (old.names.y.style.color!=name.style.color) {
                layout.config.names.y.style.color=name.style.color;
                if (layout.yTitleIndex>=0) {
                    layout.labels[layout.yTitleIndex].color=name.style.color;
                    invalidateCoordinateText();
                }
            }
            return;
        }
        // 实时读数只改标题内容时，外框完全相同才可沿用原有间距和避让结果。
        if (m_panels && layout.yTitleIndex>=0 && old.names.y.visible==name.visible &&
            old.names.y.text.size()==name.text.size() && old.names.y.unit==name.unit &&
            sameStyle(old.names.y.style,name.style)) {
            auto& label=layout.labels[layout.yTitleIndex];
            const QFontMetrics metrics(label.font,this);
            const auto text=metrics.elidedText(title(name),Qt::ElideRight,titleWidth);
            if (!text.isEmpty() && metrics.boundingRect(text)==label.bounds) {
                layout.config.names.y=name;
                label.text=text;
                invalidateCoordinateText();
                return;
            }
        }
    }
    QScopedValueRollback<bool> guard(layout.updating,true);
    const auto cfg=current;
    if(extent.isEmpty() || !std::isfinite(cfg.size) || cfg.size<=0) { layout.labels.clear(); layout.valid=false; return; }
    const auto fontOf=[](const TextRenderer::TextStyle& style) {
        QFont font(style.fontFamily,style.fontSize); font.setBold(style.bold); font.setItalic(style.italic);
        return font;
    };
    const auto xFont=fontOf(cfg.ticks.x.style),yFont=fontOf(cfg.ticks.y.style);
    const auto xNameFont=fontOf(cfg.names.x.style),yNameFont=fontOf(cfg.names.y.style);
    const QFontMetrics xMetrics(xFont,this),yMetrics(yFont,this),xNameMetrics(xNameFont,this),yNameMetrics(yNameFont,this);
    const double stroke=std::max({cfg.axis.x.thickness,cfg.axis.y.thickness,cfg.grid.xy.thickness});
    const double gap=6+stroke/2,nameGap=6;
    const QString xName=xNameMetrics.elidedText(title(cfg.names.x),Qt::ElideRight,int(w-2*pad));
    layout.legendHeight=legendHeight;
    const QString yName=yNameMetrics.elidedText(title(cfg.names.y),Qt::ElideRight,titleWidth);
    bool showX=cfg.ticks.enabled && cfg.ticks.x.visible,showY=cfg.ticks.enabled && cfg.ticks.y.visible;
    bool showXName=cfg.names.enabled && cfg.names.x.visible && !xName.isEmpty();
    bool showYName=cfg.names.enabled && cfg.names.y.visible && !yName.isEmpty();
    const double xNameWidth=xNameMetrics.boundingRect(xName).width(),xNameHeight=xNameMetrics.boundingRect(xName).height();
    const double yNameHeight=yNameMetrics.boundingRect(yName).height();
    showXName=showXName && xNameWidth<=w-2*pad;
    showYName=showYName && yNameMetrics.boundingRect(yName).width()<=w-2*pad;
    const auto convert=[](const detail::LinearTicks& ticks,Range range) {
        QVector<AxisTicks::Tick> result; result.reserve(ticks.values.size());
        for(const auto& tick:ticks.values) result.append({float((tick.value-range.min)/(range.max-range.min)),tick.text});
        return result;
    };
    PlotMeasurements local;
    auto& measurements=m_panels?m_panels->measurements:local;
    const auto locateAxis=[&](TickMeasurements& cache,Range range,double pixels,const QFontMetrics& metrics,bool vertical) {
        const TickMeasurements::Key key{{range.min,range.max},pixels};
        const auto found=cache.ticks.constFind(key);
        if (found!=cache.ticks.cend()) return found.value();
        const auto& options=vertical?m_yAxis:m_xAxis;
        auto ticks=convert(detail::axisTicks(options,range,pixels,vertical,[&](const QString& text) {
            return (vertical?metrics.height():cache.measure(metrics,text).width())+4.0;
        }),detail::projected(range,options));
        while(ticks.size()>1) {
            double end=-std::numeric_limits<double>::infinity(); bool overlap=false;
            for(const auto& tick:ticks) {
                const auto bounds=cache.measure(metrics,tick.text);
                const double extent=vertical?bounds.height():bounds.width(),center=tick.position*pixels;
                if(center-extent/2<end+4) { overlap=true; break; }
                end=center+extent/2;
            }
            if(!overlap) break;
            QVector<AxisTicks::Tick> fewer; for(qsizetype i=0;i<ticks.size();i+=2) fewer.append(ticks[i]);
            ticks=std::move(fewer);
        }
        cache.ticks.insert(key,ticks);
        return ticks;
    };
    QVector<AxisTicks::Tick> xs,ys;
    const auto locate=[&](QRectF plot) {
        xs=showX?locateAxis(measurements.x,xRange,plot.width(),xMetrics,false):QVector<AxisTicks::Tick>{};
        ys=showY?locateAxis(measurements.y,yRange,plot.height(),yMetrics,true):QVector<AxisTicks::Tick>{};
    };
    const auto applyMargins=[&](QMarginsF margins) {
        if (m_panels) return QRectF(QPointF(),extent).marginsRemoved(margins);
        const double px=std::max(1.0,w-margins.left()-margins.right()),py=std::max(1.0,h-margins.top()-margins.bottom());
        // 只在本组件内把逻辑像素换成现有相机的边距约定，保持其它图谱的相机行为。
        const float left=float(cfg.size*margins.right()/px),right=float(cfg.size*margins.left()/px);
        const float top=float(cfg.size*margins.bottom()/py),bottom=float(cfg.size*margins.top()/py);
        const auto& m=config().margin;
        if(m.left!=left || m.right!=right || m.top!=top || m.bottom!=bottom) Coordinate2D::setMargin(left,right,top,bottom);
        return plotRect();
    };
    QMarginsF margins(pad,pad,pad,pad);
    double xWidth=0,xHeight=0,yWidth=0,yHeight=0,xRow=gap,xTitleRow=gap;
    for(int pass=0;pass<8;++pass) {
        const auto plot=applyMargins(margins); locate(plot);
        for(const auto& tick:std::as_const(xs)) { const auto box=measurements.x.measure(xMetrics,tick.text); xWidth=std::max(xWidth,double(box.width())); xHeight=std::max(xHeight,double(box.height())); }
        for(const auto& tick:std::as_const(ys)) { const auto box=measurements.y.measure(yMetrics,tick.text); yWidth=std::max(yWidth,double(box.width())); yHeight=std::max(yHeight,double(box.height())); }
        xRow=gap;
        if(showY) for(const auto& tick:std::as_const(xs))
            if(tick.position*plot.width()-measurements.x.measure(xMetrics,tick.text).width()/2.0 < -gap)
                xRow=std::max(xRow,yHeight/2+4); // 两轴在左下角相遇时，也给文字外框留出间距。
        xTitleRow=showX?xRow+xHeight+nameGap:gap;
        if(showY && plot.width()<xNameWidth+2*gap) xTitleRow=std::max(xTitleRow,yHeight/2+4);
        const double yTitleGap=showY?std::max(gap,yHeight/2+nameGap):gap;
        QMarginsF needed(pad+std::max(showY?yWidth+gap:0.0,showX?xWidth/2:0.0),
            pad+std::max({showY?yHeight/2:0.0,showYName?yTitleGap+yNameHeight:0.0,
                          legend?legendHeight+yTitleGap:0.0}),
            pad+(showX?xWidth/2:0.0),
            pad+std::max({showY?yHeight/2:0.0,showX?xRow+xHeight:0.0,showXName?xTitleRow+xNameHeight:0.0}));
        if(h<=needed.top()+needed.bottom()+1) {
            if(showXName || showYName) { showXName=false; showYName=false; }
            else if(showX) showX=false;
            else showY=false;
            margins={pad,pad,pad,pad}; continue;
        }
        if(w<=needed.left()+needed.right()+1) {
            if(showY) showY=false; else showX=false;
            margins={pad,pad,pad,pad}; continue;
        }
        if(margins==needed) break;
        margins=needed;
    }
    const auto plot=applyMargins(margins); locate(plot);
    if (legend) {
        const int left=qCeil(pad+(showYName ? yNameMetrics.boundingRect(yName).width()+nameGap : 0));
        legend->place({left,qCeil(pad),std::max(0,int(w-pad)-left),
                       std::clamp(qFloor(plot.top())-qCeil(pad),0,legendHeight)});
    }
    layout.labels.clear(); QVector<QRectF> occupied;
    const auto add=[&](const QString& text,const QFont& font,const QColor& color,QPointF anchor,Qt::Alignment alignment) {
        if(text.isEmpty()) return false;
        const auto label=TextRenderer::alignedScreenLabel(text,font,color,anchor,alignment,this);
        const auto ink=QRectF(label.bounds).translated(label.baseline);
        if(ink.isEmpty() || !QRectF(QPointF(),extent).contains(ink) || ink.intersects(plot.adjusted(-stroke/2,-stroke/2,stroke/2,stroke/2))) return false;
        for(const auto& previous:occupied) if(previous.adjusted(-2,-2,2,2).intersects(ink)) return false;
        occupied.append(ink); layout.labels.append(label); return true;
    };
    layout.yTitleIndex=-1;
    const bool alignLegend = legend && m_data->legendStyle == LegendStyle::Lightweight && yNameHeight <= legendHeight;
    const double titleY = alignLegend ? pad + legendHeight / 2.0
                                     : plot.top() - (showY ? std::max(gap, yHeight / 2 + nameGap) : gap);
    if (showYName && add(yName, yNameFont, cfg.names.y.style.color, {pad, titleY},
                         Qt::AlignLeft | (alignLegend ? Qt::AlignVCenter : Qt::AlignBottom)))
        layout.yTitleIndex=layout.labels.size()-1;
    if(showXName) {
        const double center=std::clamp(plot.center().x(),pad+xNameWidth/2,w-pad-xNameWidth/2);
        add(xName,xNameFont,cfg.names.x.style.color,{center,plot.bottom()+xTitleRow},Qt::AlignHCenter|Qt::AlignTop);
    }
    QVector<AxisTicks::Tick> visibleX,visibleY;
    for(const auto& tick:std::as_const(xs)) if(add(tick.text,xFont,cfg.ticks.x.style.color,{plot.left()+tick.position*plot.width(),plot.bottom()+xRow},Qt::AlignHCenter|Qt::AlignTop)) visibleX.append(tick);
    for(const auto& tick:std::as_const(ys)) if(add(tick.text,yFont,cfg.ticks.y.style.color,{plot.left()-gap,plot.bottom()-tick.position*plot.height()},Qt::AlignRight|Qt::AlignVCenter)) visibleY.append(tick);
    if (m_panels) {
        layout.plot=plot;
        layout.xs=std::move(visibleX); layout.ys=std::move(visibleY);
        layout.gridDirty=true;
        invalidateCoordinateText();
    } else setCustomTicks(visibleX,visibleY);
    layout.config=m_panels?current:config(); layout.widgetSize=extent; layout.dpr=devicePixelRatioF();
    layout.dpiX=logicalDpiX(); layout.dpiY=logicalDpiY(); layout.appFont=appFont; layout.x=xRange; layout.y=yRange; layout.valid=true;
}

void LineChart::collectCoordinateText(QPainter&,QVector<TextRenderer::ScreenLabel>& labels) {
    updateCoordinateLayout();
    if (m_panels) {
        for (const auto& item:std::as_const(m_panels->items)) if (!item.cell.isEmpty())
            for (auto label:item.labels) {
                label.baseline+=item.cell.topLeft();
                labels.append(label);
            }
    } else if(m_layout) labels+=m_layout->labels;
}
void LineChart::updateInteractionOverlay() { if (m_overlay) m_overlay->updateInteraction(); }
void LineChart::updateOverlay() { if (m_overlay) m_overlay->update(); }
void LineChart::setHoverEnabled(bool enabled) {
    m_hoverEnabled=enabled;
    if (!enabled && m_panels) m_panels->time.reset();
    m_hover.reset(); updateOverlay();
}
void LineChart::setCursorsEnabled(bool enabled) {
    const bool changed=m_cursorsEnabled!=enabled;
    m_cursorsEnabled=enabled;
    m_dragCursor=-1;
    if (changed && !m_panels) updateOverlay();
    emit cursorsChanged();
}
bool LineChart::setCursor(int which,const QString& id,qsizetype index) {
    const auto* s=findSeries(id);
    if (which<0 || which>1 || !s || index<0 || index>=s->y.size()) return false;
    // A/B 游标吸附实际采样点。拖动未换点时保留通知，避免重复合成覆盖层。
    auto& current=m_cursors[which];
    if (current.index!=index || current.id!=id) {
        current={id,index};
        if (m_cursorsEnabled && !m_panels) updateOverlay();
    }
    emit cursorsChanged();
    return true;
}
std::optional<LineChart::Sample> LineChart::cursor(int which) const {
    if (which<0 || which>1) return {};
    const auto& c=m_cursors[which]; const auto* s=findSeries(c.id);
    if (!s || !isDrawable(*s) || c.index<0 || c.index>=s->y.size()) return {};
    const auto& stream=m_data->streams.at(m_data->seriesIndex.value(c.id));
    return Sample{s->id,c.index,stream.xAt(*s,c.index),stream.yAt(*s,c.index)};
}
void LineChart::clearCursors() {
    const bool changed=m_cursors[0].index>=0 || m_cursors[1].index>=0;
    m_cursors[0]={}; m_cursors[1]={};
    if (changed && m_cursorsEnabled && !m_panels) updateOverlay();
    emit cursorsChanged();
}

std::optional<LineChart::Sample> LineChart::nearestSample(QPointF pos, double radius) const {
    const int  panel = panelAt(pos);
    const auto plot  = m_panels ? panelPlotRect(panel) : plotRect();
    if (!plot.contains(pos) || !std::isfinite(radius) || radius < 0)
        return {};
    const auto   range = m_panels ? panelRange(panel) : chartDataRect();
    const auto   value = plotToDataPoint(pos, plot, range);
    const double dx    = range.width() * radius / plot.width();
    const bool   logX  = detail::logarithmic(m_xAxis);
    const double low =
        logX ? plotToDataPoint({std::max(plot.left(), pos.x() - radius), pos.y()}, plot, range).x() : value.x() - dx;
    const double high =
        logX ? plotToDataPoint({std::min(plot.right(), pos.x() + radius), pos.y()}, plot, range).x() : value.x() + dx;
    double                distance = radius * radius;
    std::optional<Sample> result;
    for (int j = 0; j < m_series.size(); ++j) {
        if (m_panels && panel != j)
            continue;
        const auto& s = m_series.at(j);
        if (!isDrawable(s) || s.y.isEmpty())
            continue;
        // Y 投影单调递减。沿用逐点投影和平方距离，保留边界及后序列等距优先规则。
        const auto&  stream = m_data->streams.at(j);
        const auto   y      = m_data->yBounds.at(j);
        const double top    = dataToPlotPoint({range.left(), y.max}, plot, range).y() - pos.y();
        if (top > 0 && top * top > distance)
            continue;
        const double bottom = dataToPlotPoint({range.left(), y.min}, plot, range).y() - pos.y();
        if (bottom < 0 && bottom * bottom > distance)
            continue;
        // 整条序列落在同一条竖线上时，水平距离无法进一步缩小搜索范围。
        const double firstX = stream.xAt(s, 0);
        if (firstX == stream.xAt(s, s.y.size() - 1)) {
            if (firstX < low || firstX > high)
                continue;
            const double pixelX = dataToPlotPoint({firstX, range.top()}, plot, range).x();
            const double deltaX = pixelX - pos.x();
            if (pixelX < plot.left() || pixelX > plot.right() || deltaX * deltaX > distance)
                continue;
            qsizetype best = -1;
            for (qsizetype i = 0; i < s.y.size(); ++i) {
                const double pixelY =
                    detail::logarithmic(m_yAxis)
                        ? dataToPlotPoint({firstX, stream.yAt(s, i)}, plot, range).y()
                        : std::lerp(plot.bottom(), plot.top(), (stream.yAt(s, i) - range.top()) / range.height());
                if (pixelY < plot.top() || pixelY > plot.bottom())
                    continue;
                const QPointF delta{deltaX, pixelY - pos.y()};
                const double  d = QPointF::dotProduct(delta, delta);
                if (d <= distance) {
                    distance = d;
                    best     = i;
                }
            }
            if (best >= 0)
                result = Sample{s.id, best, firstX, stream.yAt(s, best)};
            continue;
        }
        // 按实际 X 二分，等间隔数据也可能因舍入出现重复坐标。
        qsizetype right = 0, end = s.y.size();
        while (right < end) {
            const auto mid = right + (end - right) / 2;
            if (stream.xAt(s, mid) < value.x())
                right = mid + 1;
            else
                end = mid;
        }
        qsizetype  left = right - 1, best = -1;
        const auto visit = [&](qsizetype i, int direction) {
            const double x = stream.xAt(s, i);
            if (x < low || x > high)
                return false;
            const QPointF pixel = dataToPlotPoint({x, stream.yAt(s, i)}, plot, range);
            const auto    delta = pixel - pos;
            // 仅当投影已越过鼠标且水平距离严格超出当前半径时，才可停止这一侧。
            if (direction * delta.x() > 0 && delta.x() * delta.x() > distance)
                return false;
            if (plot.contains(pixel)) {
                const double d = QPointF::dotProduct(delta, delta);
                // 保持原顺序扫描的平局规则：后序列、较大索引优先。
                if (d < distance || (d == distance && i > best)) {
                    distance = d;
                    best     = i;
                }
            }
            return true;
        };
        while (left >= 0 || right < s.y.size()) {
            if (left >= 0 && !visit(left--, -1))
                left = -1;
            if (right < s.y.size() && !visit(right++, 1))
                right = s.y.size();
        }
        if (best >= 0)
            result = Sample{s.id, best, stream.xAt(s, best), stream.yAt(s, best)};
    }
    return result;
}
std::optional<LineChart::Sample> LineChart::sampleAt(QPointF position,double radius) const {
    return nearestSample(position,radius);
}
void LineChart::moveCursor(int which,QPointF position) {
    // 放置游标允许在绘图区内选最近的实际点；悬浮读数仍严格限制命中半径。
    if (auto sample=nearestSample(position,std::hypot(width(),height())))
        setCursor(which,sample->seriesId,sample->index);
}
Qt::Orientations LineChart::axesFor(Qt::KeyboardModifiers mods) const {
    if (mods.testFlag(Qt::ShiftModifier)) return Qt::Horizontal;
    if (mods.testFlag(Qt::ControlModifier)) return Qt::Vertical;
    return m_axes;
}
QString LineChart::cursorRow(int index, const Sample& sample) const {
    return QString(index == 0 ? "A  " : "B  ") + reading(*this, sample);
}

QStringList LineChart::measurementRows() const {
    QStringList rows;
    if (const auto value = cursorMeasurement()) {
        rows << QStringLiteral("ΔX %1   ΔY %2").arg(deltaText(m_xAxis, value->deltaX), deltaText(m_yAxis, value->deltaY));
        if (value->frequencyHz)
            rows << QStringLiteral("1/|ΔX|  %1 Hz").arg(QString::number(*value->frequencyHz, 'g', 8));
    }
    return rows;
}

std::optional<double> LineChart::reportTimeCursor() const { return m_panels ? m_panels->time : std::nullopt; }

QVector<AxisTicks::Tick> LineChart::reportTicks(int panel, Qt::Orientation axis) const {
    if (panel < 0) {
        const auto& ticks = axis == Qt::Horizontal ? config().ticks.x : config().ticks.y;
        return ticks.customTicks.value_or(QVector<AxisTicks::Tick>{});
    }
    const auto& item = m_panels->items.at(panel);
    return axis == Qt::Horizontal ? item.xs : item.ys;
}

int LineChart::panelCount() const { return m_panels ? int(m_panels->items.size()) : 0; }

LineChart::GridState LineChart::gridState() const {
    if (!m_panels)
        return {};
    return {m_panels->rows, m_panels->columns, m_panels->linked, m_panels->maximized};
}
void LineChart::applyViewState(GridState grid, const QVector<View>& views) {
    m_initialFitAxes = {};
    m_panning        = false;
    m_dragCursor     = -1;
    unsetCursor();
    if (!m_panels) {
        m_x = views.first().x;
        m_y = views.first().y;
        return;
    }
    m_panels->rows      = std::move(grid.rows);
    m_panels->columns   = std::move(grid.columns);
    m_panels->linked    = grid.linked;
    m_panels->maximized = grid.maximized;
    m_panels->drag      = -1;
    m_panels->divider   = 0;
    for (int i = 0; i < views.size(); ++i) {
        auto& item       = m_panels->items[i];
        item.viewX       = views.at(i).x;
        item.viewY       = views.at(i).y;
        item.initialized = Qt::Horizontal | Qt::Vertical;
    }
}
QVector<LineChart::View> LineChart::captureView() const {
    if (!m_panels)
        return {{m_x, m_y, {}}};
    QVector<View> result;
    result.reserve(m_panels->items.size());
    for (const auto& item : std::as_const(m_panels->items))
        result.append({item.viewX, item.viewY, item.initialized});
    return result;
}

void LineChart::restoreView(const QVector<View>& snapshot, const QVector<View>& other) {
    // 只恢复这一步改变过的轴，保留后续实时跟随或外部联动更新的其余范围。
    if (!m_panels) {
        const auto& view = snapshot.first();
        setViewRange(view.x == other.first().x ? m_x : view.x, view.y == other.first().y ? m_y : view.y);
        return;
    }
    if (snapshot.size() != m_panels->items.size())
        return;
    for (int i = 0; i < snapshot.size(); ++i) {
        const auto& view  = snapshot.at(i);
        auto&       panel = m_panels->items[i];
        if (view.x != other.at(i).x)
            panel.viewX = view.x;
        if (view.y != other.at(i).y)
            panel.viewY = view.y;
        const auto changed = view.initialized ^ other.at(i).initialized;
        panel.initialized  = (panel.initialized & ~changed) | (view.initialized & changed);
    }
    m_initialFitAxes = {};
    layoutPanels();
    update();
    updateOverlay();
    emit viewRangeChanged();
}

bool LineChart::setPanelGrid(int rows, int columns) {
    if (rows < 0 || columns < 0 || (!rows) != (!columns) || qint64(rows) * columns > INT_MAX)
        return false;
    if (m_legend)
        setLegendEnabled(false);
    setAnnotations({});
    m_panels.reset();
    if (rows) {
        m_panels = std::make_unique<Panels>();
        m_panels->rows.fill(1, rows);
        m_panels->columns.fill(1, columns);
        m_panels->items.resize(rows * columns);
        // 新网格可能比旧序列少。空图先使用合法的默认量程，不读取尚未清空的旧序列。
        for (auto& item : m_panels->items) {
            if (detail::logarithmic(m_xAxis))
                item.viewX = {1, 10};
            if (detail::logarithmic(m_yAxis))
                item.viewY = {1, 10};
        }
    }
    m_panning    = false;
    m_dragCursor = -1;
    unsetCursor();
    m_layout->valid  = false;
    m_initialFitAxes = Qt::Horizontal | Qt::Vertical;
    invalidateCoordinateText();
    clear();
    updateTicks();
    return true;
}

bool LineChart::setPanelWeights(QVector<double> rows,QVector<double> columns) {
    const auto normalize=[](QVector<double>& weights) {
        double total=0;
        for (double value:std::as_const(weights)) {
            if (!(value>0)) return false;
            total+=value;
        }
        if (!std::isfinite(total)) return false;
        for (double& value:weights) value/=total;
        return true;
    };
    if (!m_panels || rows.size()!=m_panels->rows.size() || columns.size()!=m_panels->columns.size()
        || !normalize(rows) || !normalize(columns)) return false;
    m_panels->rows=std::move(rows);
    m_panels->columns=std::move(columns);
    layoutPanels();
    update(); updateOverlay();
    return true;
}

bool LineChart::maximizePanel(int index) {
    if (!m_panels || (index!=-1 && !m_panels->contains(index))) return false;
    m_panels->maximized=index;
    m_panels->divider=0;
    m_panels->drag=-1;
    unsetCursor();
    layoutPanels();
    update(); updateOverlay();
    return true;
}

void LineChart::layoutPanels() {
    auto& panels=*m_panels;
    QScopedValueRollback<PlotMeasurements> scope(panels.measurements,{});
    const auto edges=[](const QVector<double>& weights,int length) {
        QVector<int> result{0};
        double sum=0;
        for (double value:weights) sum+=value;
        double pos=0;
        for (double value:weights) result.append(qRound(length*(pos+=value)/sum));
        return result;
    };
    const auto xs=edges(panels.columns,width()),ys=edges(panels.rows,height());
    panels.layoutSize=size();
    for (int i=0;i<panels.items.size();++i) {
        auto& item=panels.items[i];
        const int row=i/panels.columns.size(),col=i%panels.columns.size();
        QRect cell(xs[col],ys[row],xs[col+1]-xs[col],ys[row+1]-ys[row]);
        if (panels.maximized>=0) cell=panels.maximized==i ? rect() : QRect();
        if (cell!=item.cell) invalidateCoordinateText();
        item.cell=cell;
        if (cell.isEmpty()) continue;
        auto cfg=config();
        cfg.names.y.text=QStringLiteral("CH%1").arg(i+1);
        if (i<m_series.size()) {
            const auto& s=m_series.at(i);
            cfg.names.y.text=s.name.isEmpty()?s.id:s.name;
            cfg.names.y.style.color=s.color;
        }
        layoutPlot(item,cell.size(),cfg,item.viewX,item.viewY);
        const auto plot=panelPlotRect(i);
        item.projection.setToIdentity();
        item.projection.ortho(0,float(width()),float(height()),0,-1,1);
        item.projection.translate(float(plot.left()),float(plot.bottom()));
        item.projection.scale(float(plot.width()/cfg.size),float(-plot.height()/cfg.size),1);
    }
}

void LineChart::paintCoordinateGeometry() {
    if (!m_panels) { Coordinate2D::paintCoordinateGeometry(); return; }
    if (!m_gpu) return;
    auto& grids=m_gpu->grids;
    grids.resize(m_panels->items.size());
    for (int i=0;i<m_panels->items.size();++i) {
        auto& item=m_panels->items[i];
        if (!panelPlotRect(i).isValid()) continue;
        auto& grid=grids[i];
        if (!grid) {
            grid=std::make_unique<Grid>();
            item.gridDirty=true;
        }
        if (item.gridDirty) {
            const auto& style=config().grid.xy;
            Grid::Config cfg(config().size);
            cfg.xz.visible=cfg.yz.visible=false;
            cfg.xy={style.visible,style.thickness,style.spacing,style.majorColor,style.minorColor};
            cfg.xy.sineWave.visible=false;
            const auto positions=[&](const QVector<AxisTicks::Tick>& ticks) {
                QVector<float> result;
                for (const auto& tick:ticks) result.append(tick.position*cfg.size);
                return result;
            };
            cfg.xy.positions1=positions(item.xs);
            cfg.xy.positions2=positions(item.ys);
            grid->setConfig(cfg);
            // 首次上传前先应用面板刻度，避免为每个子图分配默认三面网格和正弦线。
            grid->initialize();
            item.gridDirty=false;
        }
        // 轴和网格批次自行绑定并释放着色器，后续子图不能再向外层程序写入矩阵。
        drawAxisAndGrid(item.projection,QMatrix4x4(),*grid);
    }
}

QRectF LineChart::panelPlotRect(int i) const {
    if (!m_panels || !m_panels->contains(i)) return {};
    const auto& item=m_panels->items.at(i);
    if (item.cell.isEmpty() || !item.valid) return {};
    return item.plot.translated(item.cell.topLeft()).intersected(item.cell);
}

QRectF LineChart::panelRange(int i) const {
    if (!m_panels || !m_panels->contains(i)) return {};
    const auto& item=m_panels->items.at(i);
    return {QPointF(item.viewX.min,item.viewY.min),QPointF(item.viewX.max,item.viewY.max)};
}

int LineChart::panelAt(QPointF pos) const {
    if (m_panels) for (int i=0;i<m_panels->items.size();++i)
        if (panelPlotRect(i).contains(pos)) return i;
    return -1;
}

std::optional<QPointF> LineChart::mapToPanel(int i, QPointF pos) const {
    const auto plot = panelPlotRect(i);
    if (!plot.isValid())
        return {};
    const auto result = plotToDataPoint(pos, plot, panelRange(i));
    if (!std::isfinite(result.x()) || !std::isfinite(result.y()))
        return {};
    return result;
}

std::optional<QPointF> LineChart::mapFromPanel(int i, QPointF value) const {
    const auto plot = panelPlotRect(i);
    if (!plot.isValid())
        return {};
    const auto result = dataToPlotPoint(value, plot, panelRange(i));
    if (!std::isfinite(result.x()) || !std::isfinite(result.y()))
        return {};
    return result;
}

void LineChart::setTimeCursor(std::optional<double> x) {
    if (!m_panels || m_panels->time==x) return;
    m_panels->time=x;
    // 旧位置取上次绘制的区域，避免量程变化后用新映射重算旧虚线。
    const auto dirty=m_panels->paintedTime.united(m_panels->timeLines(*this));
    if (!dirty.isEmpty()) m_overlay->update(dirty);
}

void LineChart::paintTimeCursor(QPainter& painter) {
    painter.setPen(QPen(theme() ? theme()->timeCursor : QColor(Qt::lightGray), 1, Qt::DashLine));
    m_panels->paintedTime=m_panels->timeLines(*this,&painter);
}

Qt::Orientations LineChart::linkedAxes() const { return m_panels ? m_panels->linked : Qt::Orientations{}; }

void LineChart::setLinkedAxes(Qt::Orientations axes) {
    if (!m_panels)
        return;
    axes &= Qt::Horizontal | Qt::Vertical;
    if (m_panels->linked != axes)
        clearViewHistory();
    m_panels->linked = axes;
    if (crosshair())
        updateInteractionOverlay();
    if (!m_initialFitAxes && axes) {
        const auto& first = m_panels->items.first();
        changePanel(0, first.viewX, first.viewY, axes);
    }
}

void LineChart::fitPanels(int index,Qt::Orientations axes) {
    auto& panels=*m_panels;
    Range x{},y{};
    bool first=true;
    for (const auto& item:std::as_const(panels.items)) if (item.hasData) {
        x=first?item.fitX:Range{std::min(x.min,item.fitX.min),std::max(x.max,item.fitX.max)};
        y=first?item.fitY:Range{std::min(y.min,item.fitY.min),std::max(y.max,item.fitY.max)};
        first=false;
    }
    if (first) return;
    for (int i=0;i<panels.items.size();++i) {
        auto& item=panels.items[i];
        item.initialized|=axes&panels.linked;
        if (axes.testFlag(Qt::Horizontal)) {
            if (panels.linked.testFlag(Qt::Horizontal)) item.viewX=x;
            else if ((index<0 || index==i) && item.hasData) item.viewX=item.fitX;
        }
        if (axes.testFlag(Qt::Vertical)) {
            if (panels.linked.testFlag(Qt::Vertical)) item.viewY=y;
            else if ((index<0 || index==i) && item.hasData) item.viewY=item.fitY;
        }
    }
    m_initialFitAxes = {};
    layoutPanels();
    update(); updateOverlay(); emit viewRangeChanged();
}

bool LineChart::setPanelRange(int i,Range x,Range y) {
    return changePanel(i,x,y,Qt::Horizontal|Qt::Vertical);
}

bool LineChart::changePanel(int i,Range x,Range y,Qt::Orientations axes,
                            std::optional<QPointF> pixel,QPointF value) {
    if (!m_panels || !m_panels->contains(i) || !validView(x,y)) return false;
    m_initialFitAxes = {};
    auto& item=m_panels->items[i];
    // 固定量程可逐通道重复设置。仍初始化并同步联动轴，只省去未变化的布局和重绘。
    bool changed=pixel.has_value() || m_panels->layoutSize!=size();
    const auto assign=[&](Range& target,Range requested) {
        if (target.min!=requested.min || target.max!=requested.max) changed=true;
        target=requested;
    };
    if (axes.testFlag(Qt::Horizontal)) assign(item.viewX,x);
    if (axes.testFlag(Qt::Vertical)) assign(item.viewY,y);
    item.initialized|=axes;
    if (pixel) correctAnchor(i,item.viewX,item.viewY,*pixel,value,axes);
    const auto linked=axes&m_panels->linked;
    if (linked) for (auto& other:m_panels->items) {
        other.initialized|=linked;
        if (linked.testFlag(Qt::Horizontal)) assign(other.viewX,item.viewX);
        if (linked.testFlag(Qt::Vertical)) assign(other.viewY,item.viewY);
    }
    // 字体、DPI 和线宽可能在下一次 paint 前改变所有子图的刻度间距。
    if (!changed) {
        const auto& visible=m_panels->items.at(std::max(0,m_panels->maximized));
        const auto& old=visible.config;
        const auto& cfg=config();
        changed=!visible.valid || visible.dpr!=devicePixelRatioF() ||
            visible.dpiX!=logicalDpiX() || visible.dpiY!=logicalDpiY() || visible.appFont!=QGuiApplication::font() ||
            old.axis.x.thickness!=cfg.axis.x.thickness || old.axis.y.thickness!=cfg.axis.y.thickness ||
            old.grid.xy.thickness!=cfg.grid.xy.thickness;
    }
    if (changed) {
        layoutPanels();
        update(); updateOverlay();
    }
    emit viewRangeChanged();
    return true;
}

Qt::Orientations LineChart::panelAxes(QPointF pos,Qt::KeyboardModifiers mods,int& index) const {
    for (int i=0;i<m_panels->items.size();++i) {
        if (!m_panels->items.at(i).cell.contains(pos.toPoint())) continue;
        const auto plot=panelPlotRect(i);
        if (!plot.isValid()) break;
        index=i;
        if (pos.y()>plot.bottom() && pos.x()>=plot.left() && pos.x()<=plot.right()) return Qt::Horizontal;
        if (pos.x()<plot.left() && pos.y()>=plot.top() && pos.y()<=plot.bottom()) return Qt::Vertical;
        if (plot.contains(pos)) return axesFor(mods);
        break;
    }
    index=-1;
    return {};
}

bool LineChart::event(QEvent* e) {
    if (m_interaction) {
        switch (e->type()) {
            case QEvent::Hide:
            case QEvent::WindowDeactivate:
            case QEvent::FocusOut:
            case QEvent::UngrabMouse:
                endAnnotation(false);
                if (m_interaction->activeAnnotation >= 0) {
                    m_interaction->activeAnnotation = -1;
                    updateOverlay();
                }
                cancelBoxZoom();
                if (m_panning || m_dragCursor >= 0 || (m_panels && (m_panels->drag >= 0 || m_panels->divider)))
                    unsetCursor();
                if (m_panning || (m_panels && m_panels->drag >= 0))
                    finishViewGesture();
                m_panning    = false;
                m_dragCursor = -1;
                if (m_panels) {
                    m_panels->drag    = -1;
                    m_panels->divider = 0;
                }
                setCrosshair({});
                break;
            case QEvent::ShortcutOverride:
                if ((m_interaction->box || m_interaction->dragValue) &&
                    static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape) {
                    e->accept();
                    return true;
                }
                break;
            default:
                break;
        }
    }
    return Coordinate2D::event(e);
}

void LineChart::mousePressEvent(QMouseEvent* e) {
    if (m_interaction->box || m_interaction->dragValue) {
        e->accept();
        return;
    }
    if (isCrosshairEnabled())
        setCrosshair({});
    if (beginAnnotation(e)) {
        e->accept();
        return;
    }
    if (m_panels) {
        int i;
        if (e->button() == Qt::LeftButton) {
            m_panels->divider = m_panels->dividerAt(e->position());
            if (m_panels->divider) {
                e->accept();
                return;
            }
        }
        const auto axes = panelAxes(e->position(), e->modifiers(), i);
        if (!axes)
            return;
        setFocus(Qt::MouseFocusReason);
        if (e->button() == Qt::RightButton) {
            beginViewGesture();
            fitPanels(i, axes);
            finishViewGesture();
        } else if (e->button() == Qt::LeftButton) {
            if (beginBoxZoom(e)) {
                e->accept();
                return;
            }
            beginViewGesture();
            m_panels->drag = i;
            m_pressData    = *mapToPanel(i, e->position());
            m_dragAxes     = axes;
            QWidget::setCursor(Qt::ClosedHandCursor);
        }
        e->accept();
        return;
    }
    if (!plotRect().contains(e->position())) {
        Coordinate2D::mousePressEvent(e);
        return;
    }
    setFocus(Qt::MouseFocusReason);
    m_hoverPosition = e->position();
    m_hover.reset();
    updateOverlay();
    if (m_cursorsEnabled && e->modifiers().testFlag(Qt::AltModifier) &&
        (e->button() == Qt::LeftButton || e->button() == Qt::RightButton)) {
        m_dragCursor = e->button() == Qt::LeftButton ? 0 : 1;
        moveCursor(m_dragCursor, e->position());
        e->accept();
        return;
    }
    if (beginBoxZoom(e)) {
        e->accept();
        return;
    }
    if (e->button() == Qt::LeftButton) {
        beginViewGesture();
        m_panning   = true;
        m_pressData = mapToChart(e->position()).value();
        m_dragAxes  = axesFor(e->modifiers());
        QWidget::setCursor(Qt::ClosedHandCursor);
        e->accept();
        return;
    }
    Coordinate2D::mousePressEvent(e);
}
void LineChart::mouseMoveEvent(QMouseEvent* e) {
    if (m_interaction->dragValue) {
        if (e->buttons().testFlag(Qt::LeftButton))
            dragAnnotation(e->position());
        else
            endAnnotation(false);
        e->accept();
        return;
    }
    if (m_interaction->box) {
        if (!e->buttons().testFlag(Qt::LeftButton))
            cancelBoxZoom();
        else {
            m_interaction->box->end = e->position();
            updateInteractionOverlay();
        }
        e->accept();
        return;
    }
    if (!m_panning && m_dragCursor < 0 && (!m_panels || (m_panels->drag < 0 && !m_panels->divider)))
        updateCrosshair(e->position());
    if (m_panels) {
        if (m_panels->divider) {
            m_panels->moveDivider(e->position());
            layoutPanels();
            update();
            updateOverlay();
            return;
        }
        const int i = m_panels->drag;
        if (i >= 0) {
            const auto& item = m_panels->items.at(i);
            changePanel(i, item.viewX, item.viewY, m_dragAxes, e->position(), m_pressData);
        } else {
            const int divider = m_panels->dividerAt(e->position());
            if (divider)
                QWidget::setCursor(divider > 0 ? Qt::SplitHCursor : Qt::SplitVCursor);
            else
                unsetCursor();
            if (!m_hoverEnabled || isCrosshairEnabled())
                return;
            const auto value = mapToPanel(panelAt(e->position()), e->position());
            setTimeCursor(value ? std::optional<double>(value->x()) : std::nullopt);
        }
        return;
    }
    m_hoverPosition = e->position();
    if (m_dragCursor >= 0) {
        moveCursor(m_dragCursor, e->position());
        e->accept();
        return;
    }
    if (m_panning) {
        setViewRangeAt(m_x, m_y, e->position(), m_pressData, m_dragAxes);
        e->accept();
        return;
    }
    // 读数框锚定采样点。保留最新鼠标位置供换帧重新命中，读数变化时才重绘。
    const auto hit = m_hoverEnabled ? sampleAt(*m_hoverPosition) : std::nullopt;
    if (hit.has_value() != m_hover.has_value() ||
        (hit && (hit->seriesId != m_hover->seriesId || hit->index != m_hover->index || hit->x != m_hover->x ||
                 hit->y != m_hover->y))) {
        m_hover = hit;
        m_overlay->updateHover();
    }
    Coordinate2D::mouseMoveEvent(e);
}
void LineChart::mouseReleaseEvent(QMouseEvent* e) {
    if (m_interaction->dragValue) {
        if (e->button() == Qt::LeftButton)
            endAnnotation(true);
        e->accept();
        return;
    }
    if (m_interaction->box) {
        if (e->button() == Qt::LeftButton)
            finishBoxZoom(e->position());
        e->accept();
        return;
    }
    if (m_panning || (m_panels && m_panels->drag >= 0))
        finishViewGesture();
    if (m_panels) {
        m_panels->drag    = -1;
        m_panels->divider = 0;
        unsetCursor();
        e->accept();
        return;
    }
    if (m_panning || m_dragCursor >= 0) {
        m_panning    = false;
        m_dragCursor = -1;
        unsetCursor();
        e->accept();
        return;
    }
    Coordinate2D::mouseReleaseEvent(e);
}
void LineChart::mouseDoubleClickEvent(QMouseEvent* e) {
    if (annotationAt(e->position()) >= 0) {
        e->accept();
        return;
    }
    if (m_panels) {
        int i = panelAt(e->position());
        if (i >= 0 && e->button() == Qt::LeftButton)
            maximizePanel(m_panels->maximized < 0 ? i : -1);
        return;
    }
    if (e->button() == Qt::LeftButton && plotRect().contains(e->position())) {
        m_panning = false;
        resetView();
        e->accept();
        return;
    }
    Coordinate2D::mouseDoubleClickEvent(e);
}
void LineChart::wheelEvent(QWheelEvent* e) {
    if (m_interaction->box || m_interaction->dragValue || m_panning || (m_panels && m_panels->drag >= 0)) {
        e->accept();
        return;
    }
    int        i    = -1;
    const auto axes = m_panels ? panelAxes(e->position(), e->modifiers(), i) : axesFor(e->modifiers());
    if (m_panels ? i < 0 : !plotRect().contains(e->position())) {
        e->ignore();
        return;
    }
    const auto anchor = m_panels ? mapToPanel(i, e->position()) : mapToChart(e->position());
    if (!anchor)
        return;
    const double steps = e->angleDelta().y() != 0 ? e->angleDelta().y() / 120.0 : e->pixelDelta().y() / 40.0;
    if (!steps || !axes) {
        e->ignore();
        return;
    }
    beginViewGesture();
    const double factor = std::pow(1.2, -std::clamp(steps, -20.0, 20.0));
    const auto   scaleX = [&](Range r) {
        return axes.testFlag(Qt::Horizontal) ? detail::scaled(r, m_xAxis, anchor->x(), factor) : r;
    };
    const auto scaleY = [&](Range r) {
        return axes.testFlag(Qt::Vertical) ? detail::scaled(r, m_yAxis, anchor->y(), factor) : r;
    };
    if (m_panels) {
        const auto& item = m_panels->items.at(i);
        changePanel(i, scaleX(item.viewX), scaleY(item.viewY), axes, e->position(), *anchor);
        finishViewGesture();
        e->accept();
        return;
    }
    setViewRangeAt(scaleX(m_x), scaleY(m_y), e->position(), *anchor, axes);
    finishViewGesture();
    e->accept();
}
void LineChart::leaveEvent(QEvent* e) {
    setCrosshair({});
    if (m_panels && m_hoverEnabled)
        setTimeCursor({});
    m_hoverPosition.reset();
    m_hover.reset();
    updateOverlay();
    Coordinate2D::leaveEvent(e);
}
void LineChart::keyPressEvent(QKeyEvent* e) {
    if (annotationKey(e)) {
        e->accept();
        return;
    }
    if (e->matches(QKeySequence::Undo) && undoView()) {
        e->accept();
        return;
    }
    if ((e->matches(QKeySequence::Redo) || e->keyCombination() == (Qt::CTRL | Qt::SHIFT | Qt::Key_Z)) && redoView()) {
        e->accept();
        return;
    }
    if (e->key() == Qt::Key_Home) {
        resetView();
        e->accept();
        return;
    }
    if (e->key() == Qt::Key_Escape) {
        if (m_interaction->box)
            cancelBoxZoom();
        else {
            if (m_panning || (m_panels && m_panels->drag >= 0))
                finishViewGesture();
            m_panning = false;
            if (m_panels) {
                m_panels->drag    = -1;
                m_panels->divider = 0;
            }
            m_dragCursor = -1;
            unsetCursor();
            clearCursors();
        }
        e->accept();
        return;
    }
    Coordinate2D::keyPressEvent(e);
}
void LineChart::resizeEvent(QResizeEvent* e) {
    endAnnotation(false);
    cancelBoxZoom();
    Coordinate2D::resizeEvent(e);
    updateTicks();
    if (m_overlay)
        m_overlay->setGeometry(rect());
}

void LineChart::initializeGLObjects() {
    Coordinate2D::initializeGLObjects();
    m_gpu=std::make_unique<Gpu>();
    auto& g=*m_gpu;
    g.lineWidthRange=currentLineWidthRange();
    if (!g.gl.initializeOpenGLFunctions()) {
        qWarning() << "LineChart requires OpenGL 4.1";
        m_gpu.reset();
        return;
    }
    const char* vertex=R"(#version 410 core
        layout(location=0) in double yValue;
        layout(location=1) in double xValue;
        uniform mat4 viewProjection;
        uniform dvec2 origin, uniformX;
        uniform dvec4 span;
        uniform ivec2 indexOffset;
        uniform float axisLength, pointSize;
        void main() {
            // 保留原始 double 数据，在减去可视范围起点之后才转成 float。
            int index = gl_VertexID + indexOffset.x;
            if (index < 0) index += indexOffset.y;
            precise double x = uniformX.y > 0.0 ? fma(double(index), uniformX.y, uniformX.x) : xValue;
            dvec2 diff = dvec2(x, yValue) - origin;
            dvec2 relative = span.z > 0.0 ? diff * span.zw : diff / span.xy;
            gl_Position = viewProjection * vec4(vec2(relative) * axisLength, 0, 1);
            gl_PointSize = pointSize;
        }
    )";
    const char* fragment=R"(#version 410 core
        uniform vec4 color; out vec4 fragColor;
        void main() { fragColor=color; }
    )";
    if (!g.program.addShaderFromSourceCode(QOpenGLShader::Vertex,vertex) ||
        !g.program.addShaderFromSourceCode(QOpenGLShader::Fragment,fragment) || !g.program.link()) {
        qWarning() << "LineChart shader:" << g.program.log(); m_gpu.reset(); return;
    }
    g.vao.create(); g.vao.bind(); g.buffer.create(); g.buffer.bind();
    g.buffer.setUsagePattern(QOpenGLBuffer::StreamDraw);
    g.program.enableAttributeArray(0);
    g.program.enableAttributeArray(1);
    g.origin = g.program.uniformLocation("origin");
    g.span = g.program.uniformLocation("span");
    g.uniformX = g.program.uniformLocation("uniformX");
    g.indexOffset = g.program.uniformLocation("indexOffset");
    g.buffer.release(); g.vao.release(); m_data->repack=true;
    m_contextConnection=connect(context(),&QOpenGLContext::aboutToBeDestroyed,this,&LineChart::cleanupGL,Qt::DirectConnection);
}
// 原始双精度数据仍在同一个顶点缓冲中，只替换参与绘制的物理下标。
// 元素缓冲不可用时保留原逐点绘制路径。
bool LineChart::Gpu::drawSampled(int                        i,
                                 const Series&              s,
                                 const detail::LineStream&  stream,
                                 detail::PixelExtrema::View view,
                                 DrawStats&                 stats) {
    auto& slot = sampling[size_t(i)];
    if (!slot)
        slot = std::make_unique<Sampling>();
    auto& indexBuffer = slot->elements;
    if (!indexBuffer.isCreated()) {
        if (!indexBuffer.create())
            return false;
        indexBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    }
    if (!indexBuffer.bind())
        return false;
    const bool  changed  = slot->extrema.update(s, stream, view);
    const auto& elements = slot->extrema.elements();
    if (changed) {
        const int bytes = int(elements.size() * sizeof(quint32));
        indexBuffer.allocate(elements.constData(), bytes);
        if (indexBuffer.size() != bytes) {
            indexBuffer.release();
            slot.reset();
            return false;
        }
        stats.indexUploadBytes += bytes;
    }
    if (s.x.isEmpty())
        gl.glUniform2i(indexOffset, -int(stream.head), int(s.y.size()));
    gl.glDrawElements(GL_LINE_STRIP, int(elements.size()), GL_UNSIGNED_INT, nullptr);
    stats.drawnSamples += elements.size();
    indexBuffer.release();
    return true;
}

bool LineChart::uploadSeries() {
    if (!m_data->repack && !m_data->appended)
        return true;
    auto&         g      = *m_gpu;
    constexpr int scalar = int(sizeof(double));
    const bool    logX = detail::logarithmic(m_xAxis), logY = detail::logarithmic(m_yAxis);
    if (!m_data->repack) {
        for (qsizetype i = 0; i < m_series.size(); ++i) {
            if (m_data->streams.at(i).pending && m_series.at(i).y.size() >= g.regions.at(i).stride) {
                m_data->repack = true;
                break;
            }
        }
    }
    char* mapped = nullptr;
    if (m_data->repack) {
        // 每条序列的 Y 和可选 X 分开存放。为回绕时的连接线预留一个首点副本。
        g.regions.resize(m_series.size());
        const auto pack = [&](bool grow, bool seam) {
            qint64 bytes = 0;
            for (qsizetype i = 0; i < m_series.size(); ++i) {
                const auto& s        = m_series.at(i);
                const auto& stream   = m_data->streams.at(i);
                auto        capacity = s.y.size();
                if (grow)
                    capacity = std::max(capacity, stream.reserve);
                const int stride = int(capacity) + (seam && capacity > 0 ? 1 : 0);
                g.regions[i]     = {int(bytes), stride};
                bytes += qint64(stride) * scalar * (s.x.isEmpty() && !logX ? 1 : 2);
                if (bytes > INT_MAX)
                    return qint64(-1);
            }
            return bytes;
        };
        auto bytes = pack(m_data->appended, true);
        if (bytes < 0)
            bytes = pack(false, true);
        // 旧整帧接口仍允许接近 GL int 上限、没有多余空间的快照。
        if (bytes < 0 && !m_data->appended)
            bytes = pack(false, false);
        if (bytes < 0)
            return false;
        if (bytes > g.capacity) {
            g.buffer.allocate(int(bytes));
            if (g.buffer.size() != bytes)
                return false;
            g.capacity = int(bytes);
        }
        if (bytes)
            mapped = static_cast<char*>(
                g.buffer.mapRange(0, int(bytes), QOpenGLBuffer::RangeWrite | QOpenGLBuffer::RangeInvalidateBuffer));
    }
    quint64         uploaded = 0;
    QVector<double> transformed;
    for (qsizetype i = 0; i < m_series.size(); ++i) {
        const auto& s      = m_series.at(i);
        const auto& stream = m_data->streams.at(i);
        const auto  region = g.regions.at(i);
        const auto  n      = s.y.size();
        const auto  length = m_data->repack ? n : stream.pending;
        if (!length)
            continue;
        // 合并绘制前的多次追加。最终留下的数据最多只跨越一次物理边界。
        const auto start = length == n ? 0 : stream.physical(n - length, n);
        const auto first = std::min(length, n - start);
        const auto write = [&](const QVector<double>& values, int base, bool logarithmic) {
            const auto copy = [&](qsizetype offset, qsizetype from, qsizetype count) {
                if (!count)
                    return;
                const int bytes       = int(count) * scalar;
                const int destination = base + int(offset) * scalar;
                // GL 4.1 的对数内建函数不支持 double。只在上传新数据时变换，保留 CPU 原始值。
                const double* source = values.isEmpty() ? nullptr : values.constData() + from;
                if (logarithmic) {
                    if (!mapped)
                        transformed.resize(count);
                    auto* target = mapped ? reinterpret_cast<double*>(mapped + destination) : transformed.data();
                    for (qsizetype j = 0; j < count; ++j) {
                        const auto physical = from + j;
                        const auto logical =
                            physical >= stream.head ? physical - stream.head : physical + n - stream.head;
                        target[j] = std::log10(source ? source[j] : stream.xAt(s, logical));
                    }
                    if (!mapped)
                        g.buffer.write(destination, target, bytes);
                } else if (mapped)
                    std::memcpy(mapped + destination, source, bytes);
                else
                    g.buffer.write(destination, source, bytes);
                uploaded += bytes;
            };
            copy(start, start, first);
            copy(0, 0, length - first);
            if (stream.head && (!start || length > first))
                copy(n, 0, 1);
        };
        write(s.y, region.offset, logY);
        if (!s.x.isEmpty() || logX)
            write(s.x, region.offset + region.stride * scalar, logX);
    }
    if (mapped && !g.buffer.unmap())
        return false;
    if (m_data->repack)
        g.sampling.clear();
    for (size_t i = 0; i < g.sampling.size(); ++i) {
        const auto count = m_data->streams.at(qsizetype(i)).pending;
        if (count && g.sampling[i])
            g.sampling[i]->extrema.appended(int(count));
    }
    for (auto& stream : m_data->streams)
        stream.pending = 0;
    m_data->repack   = false;
    m_data->appended = false;
    m_data->uploadedBytes += uploaded;
    ++m_uploads;
    return true;
}

void LineChart::paintGLObjects() {
    m_data->drawStats = {};
    Coordinate2D::paintGLObjects();
    if (!m_gpu || !renderOptions().data) return;
    auto timing=measureRenderStage(RenderStage::Data);
    auto& g=*m_gpu;
    g.vao.bind(); g.buffer.bind();
    const bool reduce = samplingMode() == SamplingMode::PixelExtrema;
    if (!reduce && !g.sampling.empty()) g.sampling.clear();
    if (!uploadSeries()) {
        g.buffer.release();
        g.vao.release();
        return;
    }
    glDisable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    g.program.bind();
    const double dpr=devicePixelRatioF();
    const auto draw=[&](QRectF plot,const QMatrix4x4& projection,Range x,Range y,int first,int end) {
        if (!plot.isValid()) return;
        // Scissor uses physical pixels; mapping and Qt overlays use logical pixels.
        const int left=int(std::ceil(plot.left()*dpr)), right=int(std::floor(plot.right()*dpr));
        const int bottom=int(std::ceil((height()-plot.bottom())*dpr)), top=int(std::floor((height()-plot.top())*dpr));
        glEnable(GL_SCISSOR_TEST); glScissor(left,bottom,std::max(0,right-left),std::max(0,top-bottom));
        g.program.setUniformValue("viewProjection",projection);
        const auto sx=detail::projected(x,m_xAxis),sy=detail::projected(y,m_yAxis);
        const bool logX=detail::logarithmic(m_xAxis);
        g.gl.glUniform2d(g.origin, sx.min, sy.min);
        const double dx = sx.max - sx.min, dy = sy.max - sy.min;
        // 常规范围只在 CPU 求一次倒数。极窄的范围保留逐点除法，避免倒数溢出。
        const bool regular = std::min(dx, dy) >= std::numeric_limits<double>::min();
        g.gl.glUniform4d(g.span, dx, dy, regular ? 1.0 / dx : 0.0, regular ? 1.0 / dy : 0.0);
        g.program.setUniformValue("axisLength", float(config().size));
        g.program.setUniformValue("pointSize",float(3*dpr));
        const float lineWidth=std::clamp(float(dpr),g.lineWidthRange[0],g.lineWidthRange[1]);
        glLineWidth(lineWidth);
        // 把线宽、单点大小与像素取整纳入边缘余量，保留中心在范围外但仍覆盖绘图区的笔画。
        const double padding=plot.width()>0 ? dx/plot.width()*
            (std::max(3*dpr,double(lineWidth))*0.5+1)/dpr : 0;
        for (int i = first; i < end; ++i) {
            const auto& s = m_series.at(i);
            if (!isDrawable(s) || s.y.isEmpty()) continue;
            const auto& stream=m_data->streams.at(i);
            const auto visible = detail::visibleSpan(s.y.size(), detail::inverse(sx.min-padding,m_xAxis),detail::inverse(sx.max+padding,m_xAxis),
                                             [&](qsizetype index) { return stream.xAt(s, index); });
            if (!visible.second) continue;
            const auto region=g.regions.at(i);
            const size_t yOffset = region.offset;
            g.gl.glVertexAttribLPointer(0, 1, GL_DOUBLE, sizeof(double), reinterpret_cast<void*>(yOffset));
            if (s.x.isEmpty() && !logX) {
                glDisableVertexAttribArray(1);
                g.gl.glUniform2d(g.uniformX, s.xStart, s.xStep);
            } else {
                glEnableVertexAttribArray(1);
                const size_t xOffset = yOffset + region.stride * sizeof(double);
                g.gl.glVertexAttribLPointer(1, 1, GL_DOUBLE, sizeof(double), reinterpret_cast<void*>(xOffset));
                g.gl.glUniform2d(g.uniformX, 0, 0);
            }
            const auto& c = s.color;
            if (c.alphaF()==0.0f) continue;
            g.program.setUniformValue("color", QVector4D(c.redF(), c.greenF(), c.blueF(), c.alphaF()));
            auto& stats = m_data->drawStats;
            stats.visibleSamples += visible.second;
            const double pixels = plot.width() * dpr;
            if (reduce && pixels > 0 && visible.second > 4 && visible.second > m_data->threshold * pixels) {
                if (g.sampling.empty())
                    g.sampling.resize(size_t(m_series.size()));
                const detail::PixelExtrema::View key{
                    sx.min, sx.max, plot.left() * dpr, pixels, visible.first, visible.second,logX};
                if (g.drawSampled(i, s, stream, key, stats))
                    continue;
            }
            stats.drawnSamples += visible.second;
            // 第一段跨到首点副本，第二段从物理 0 继续，避免断线或把最新点连回最早点。
            const int head = int(stream.head), tail = int(s.y.size()) - head;
            const int stop = visible.first + visible.second;
            if (visible.first < tail) {
                if (s.x.isEmpty())
                    g.gl.glUniform2i(g.indexOffset, -head, 0);
                glDrawArrays(s.y.size() == 1 ? GL_POINTS : GL_LINE_STRIP,
                             visible.first + head,
                             std::min(stop, tail + 1) - visible.first);
            }
            if (stop > tail) {
                const int begin = std::max(visible.first, tail);
                if (s.x.isEmpty())
                    g.gl.glUniform2i(g.indexOffset, tail, 0);
                glDrawArrays(GL_LINE_STRIP, begin - tail, stop - begin);
            }
        }
    };
    if (m_panels) {
        for (int i=0;i<m_series.size();++i) {
            const auto& item=m_panels->items.at(i);
            if (item.hasData) draw(panelPlotRect(i),item.projection,item.viewX,item.viewY,i,i+1);
        }
    } else {
        draw(plotRect().intersected(QRectF(rect())),camera().getProjectionMatrix()*camera().getViewMatrix(),
             m_x,m_y,0,int(m_series.size()));
    }
    g.program.release();
    g.buffer.release();
    g.vao.release();
    glLineWidth(1); glDisable(GL_SCISSOR_TEST); glDepthMask(GL_TRUE);
}
} // namespace ProGraphics

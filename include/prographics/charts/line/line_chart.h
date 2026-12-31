#pragma once
#include "prographics/charts/coordinate/coordinate2d.h"
#include <QColor>
#include <QJsonObject>
#include <QStringList>
#include <QVector>
#include <memory>

namespace ProGraphics {
class LineChartOverlay;
namespace detail { class SeriesLegend; }

/// 通用多序列折线图。数据和交互接口均在控件所属线程调用。
class PROGRAPHICS_EXPORT LineChart : public Coordinate2D {
    Q_OBJECT
public:
    struct Range {
        double min = 0, max = 1;
        bool operator==(const Range&) const = default;
    };
    enum class TimeUnit { Unspecified, Seconds, Milliseconds, Microseconds, Nanoseconds };
    enum class AxisScale { Linear, Log10 };
    enum class AxisFormat { Automatic, Fixed, Scientific, Engineering, ElapsedTime, DateTimeUtc };
    struct AxisOptions {
        AxisScale scale = AxisScale::Linear;
        AxisFormat format = AxisFormat::Automatic;
        int precision = -1; ///< 自动或 0 到 12 位小数，时间最多 9 位。
        double multiplier = 1; ///< 仅用于数字显示，原始数据和联动范围不变。
        QString suffix;
        TimeUnit timeUnit = TimeUnit::Unspecified;
        bool operator==(const AxisOptions&) const = default;
    };
    /// axis 为定位轴。Horizontal 对应 X 值的竖线，Vertical 对应 Y 值的横线。
    struct Annotation {
        QString id;
        Qt::Orientation axis = Qt::Vertical;
        double value = 0;
        QString text;
        QColor color{255, 177, 64};
        int panel = -1;
        bool editable = true;
        bool operator==(const Annotation&) const = default;
    };
    struct Series {
        QString id;                         ///< 非空且在批次内唯一；用于颜色、可见性和游标。
        QString name;
        QColor color{80, 200, 255};
        bool visible = true;
        double xStart = 0, xStep = 1;        ///< x 为空时使用等间隔 X，步长必须为正。
        QVector<double> x;                  ///< 非空时必须与 y 等长、按 X 非递减排序。
        QVector<double> y;                  ///< 所有 X/Y 必须有限；空序列合法。
        TimeUnit xTimeUnit = TimeUnit::Unspecified; ///< 仅用于游标频率换算，不推断轴标题。
    };
    /// 按 id 追加原始采样。等间隔序列只提供 y，显式 X 序列同时提供 x。
    struct SampleBatch {
        QString id;
        QVector<double> y;
        QVector<double> x;
    };
    struct Sample {
        QString seriesId;
        qsizetype index = 0;
        double x = 0, y = 0;
    };
    struct CursorMeasurement {
        double deltaX = 0, deltaY = 0;
        std::optional<double> frequencyHz;
    };
    struct Crosshair {
        QPointF position; // 数据坐标
        int panel = -1;
        Qt::Orientations axes = Qt::Horizontal | Qt::Vertical;
    };
    explicit LineChart(QWidget* parent = nullptr);
    ~LineChart() override;

    /// 原子替换整个多序列快照；无效批次返回 false 并保留原数据。
    /// 首次非空数据自动适配；后续换帧保留可视范围。Qt 容器按需共享。
    bool setSeries(QVector<Series> series);
    /// 原子追加已注册的序列。maxSamples 限制本批各非空通道保留的最新点数，0 表示不限长。
    /// 默认保留当前视图。滚动时游标跟随原采样，采样过期后清除。
    bool appendSamples(const QVector<SampleBatch>& batches, qsizetype maxSamples = 0);
    /// 按时间顺序读取快照。回绕后首次读取需要整理数据，返回的引用仅有效到下一次修改。
    const QVector<Series>& series() const;
    qsizetype sampleCount(const QString& id) const;
    void clear();
    bool setSeriesVisible(const QString& id, bool visible);
    bool setSeriesColor(const QString& id, const QColor& color);
    /// 默认关闭。单参数版本列出所有已见序列；双参数版本仅列出指定 ID。
    /// 轻量图例按显式列表中 ID 首次出现的顺序排列，经典图例保留原有添加顺序。
    void setLegendEnabled(bool enabled);
    void setLegendEnabled(bool enabled, const QStringList& ids);
    /// 经典图例保持原有按钮和即时单击。轻量图例支持双击独显及恢复。
    enum class LegendStyle { Classic, Lightweight };
    void setLegendStyle(LegendStyle style);
    /// 仅轻量图例显示标题和选中数，默认均不显示。
    void setLegendTitle(const QString& title);
    void setLegendCountVisible(bool visible);
    /// 按图例顺序读取交互选择，独立于 Series::visible。未启用时返回空列表。
    QStringList visibleLegendIds() const;
    /// 替换当前图例选择，忽略未知及重复 ID。空列表隐藏所有参与图例的序列。
    void setVisibleLegendIds(const QStringList& ids);

    /// 单图和子图共用轴策略。对数轴只接受正值，配置和数据校验失败时保留原状态。
    bool setAxisOptions(Qt::Orientation axis, const AxisOptions& options);
    AxisOptions axisOptions(Qt::Orientation axis) const;
    QString formatAxisValue(Qt::Orientation axis, double value) const;
    bool setAnnotations(QVector<Annotation> annotations);
    const QVector<Annotation>& annotations() const;
    /// 保存轴配置、范围、子图布局和标注。恢复时要求网格结构相同，不替换波形。
    QJsonObject saveViewState() const;
    bool restoreViewState(const QJsonObject& state);

    Range xRange() const { return m_x; }
    Range yRange() const { return m_y; }
    bool setViewRange(Range x, Range y);
    bool setXRange(Range range) { return setViewRange(range, m_y); }
    bool setYRange(Range range) { return setViewRange(m_x, range); }
    void fitToData(Qt::Orientations axes = Qt::Horizontal | Qt::Vertical);
    /// 滚轮和拖动的默认作用轴；Shift 临时限定 X，Ctrl 临时限定 Y。
    void setInteractionAxes(Qt::Orientations axes) { m_axes = axes; }
    Qt::Orientations interactionAxes() const { return m_axes; }

    /// 框选使用左键，默认关闭。已有的普通选区和 Alt 双游标优先。
    void setBoxZoomEnabled(bool enabled);
    bool isBoxZoomEnabled() const;
    bool zoomToRect(QRectF bounds, Qt::Orientations axes = Qt::Horizontal | Qt::Vertical, int panel = -1);
    /// 记录手势、zoomToRect 和 resetView。直接设置范围、fitToData 和外部联动不入栈。
    void resetView();
    bool undoView();
    bool redoView();
    bool canUndoView() const;
    bool canRedoView() const;
    void clearViewHistory();
    void setViewHistoryLimit(int limit);
    int viewHistoryLimit() const;

    /// 十字光标使用连续数据坐标，与吸附采样点的 A/B 游标独立。
    void setCrosshairEnabled(bool enabled);
    bool isCrosshairEnabled() const;
    bool setCrosshair(std::optional<Crosshair> value);
    std::optional<Crosshair> crosshair() const;

    void setHoverEnabled(bool enabled);
    bool isHoverEnabled() const { return m_hoverEnabled; }
    /// 仅命中 radius 逻辑像素内的真实采样点；不对折线插值。
    std::optional<Sample> sampleAt(QPointF widgetPosition, double radius = 8) const;
    void setCursorsEnabled(bool enabled);
    bool areCursorsEnabled() const { return m_cursorsEnabled; }
    bool setCursor(int cursor, const QString& seriesId, qsizetype sampleIndex);
    std::optional<Sample> cursor(int cursor) const;
    void clearCursors();
    std::optional<CursorMeasurement> cursorMeasurement() const;
    /// 用于诊断数据上传与视图交互；上下文重建也计为一次上传。
    quint64 dataUploadCount() const { return m_uploads; }
    /// 累计写入波形顶点缓冲的字节数，包括环形接缝和上下文重建。
    quint64 dataUploadBytes() const;

    /// 默认逐点绘制。PixelExtrema 只简化高密度下的绘制，拾取和游标始终使用原始点。
    enum class SamplingMode { FullResolution, PixelExtrema };
    /// threshold 是每个物理像素列的平均点数门槛，必须至少为 4。超过门槛才启用简化。
    bool setSamplingMode(SamplingMode mode, int threshold = 64);
    SamplingMode samplingMode() const;
    int samplingThreshold() const;
    struct DrawStats {
        quint64 visibleSamples = 0;  ///< 裁剪后候选点数，含边缘邻点。
        quint64 drawnSamples = 0;    ///< 实际绘制的采样点数，不重复计算环形接缝。
        quint64 indexUploadBytes = 0; ///< 本帧额外写入的绘制索引字节数。
    };
    DrawStats lastDrawStats() const;

    /// 开启行优先子图模式。每个位置对应 setSeries 的一条序列，空 y 清空该区。
    /// 空布局恢复普通模式。切换布局清空数据。
    bool setPanelGrid(int rows, int columns);
    int panelCount() const;
    bool setPanelWeights(QVector<double> rows, QVector<double> columns);
    void setLinkedAxes(Qt::Orientations axes);
    Qt::Orientations linkedAxes() const;
    bool setPanelRange(int index, Range x, Range y);
    QRectF panelRange(int index) const;
    QRectF panelPlotRect(int index) const;
    int panelAt(QPointF position) const;
    std::optional<QPointF> mapToPanel(int index, QPointF position) const;
    std::optional<QPointF> mapFromPanel(int index, QPointF data) const;
    bool maximizePanel(int index); // -1 还原
    void setTimeCursor(std::optional<double> x);

signals:
    void viewRangeChanged();
    void cursorsChanged();
    void viewHistoryChanged();
    void crosshairChanged();
    void axisOptionsChanged();
    void annotationsChanged();
    void legendVisibilityChanged(const QStringList& ids);

protected:
    bool event(QEvent* event) override;
    void applyTheme(const ChartTheme& theme) override;
    void updateCoordinateLayout() override;
    void collectCoordinateText(QPainter& painter,QVector<TextRenderer::ScreenLabel>& labels) override;
    QRectF chartDataRect() const override;
    QPointF dataToPlotPoint(const QPointF&, const QRectF&, const QRectF&) const override;
    QPointF plotToDataPoint(const QPointF&, const QRectF&, const QRectF&) const override;
    void initializeGLObjects() override;
    void paintGLObjects() override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    friend struct detail::ReportRenderer;
    QString cursorRow(int index, const Sample& sample) const;
    QStringList measurementRows() const;
    std::optional<double> reportTimeCursor() const;
    QVector<AxisTicks::Tick> reportTicks(int panel, Qt::Orientation axis) const;
    friend class LineChartOverlay;
    friend class LineChartLink;
    struct Interaction;
    std::unique_ptr<Interaction> m_interaction;
    struct View {
        Range x, y;
        Qt::Orientations initialized;
        bool operator==(const View&) const = default;
    };
    struct GridState {
        QVector<double> rows, columns;
        Qt::Orientations linked;
        int maximized = -1;
    };
    GridState gridState() const;
    void applyViewState(GridState grid, const QVector<View>& views);
    AxisOptions m_xAxis, m_yAxis;
    bool acceptsScales(const AxisOptions& x, const AxisOptions& y) const;
    void applyAxes(const AxisOptions& x, const AxisOptions& y);
    void updateAxesLayout();
    bool validView(Range x, Range y) const;
    bool validAnnotations(const QVector<Annotation>& items, const AxisOptions& x, const AxisOptions& y) const;
    void paintAnnotations(QPainter& painter) const;
    int annotationAt(QPointF pos) const;
    bool beginAnnotation(QMouseEvent* event);
    void dragAnnotation(QPointF pos);
    void endAnnotation(bool commit);
    bool annotationKey(QKeyEvent* event);
    QVector<View> captureView() const;
    void restoreView(const QVector<View>& snapshot,const QVector<View>& other);
    void beginViewGesture();
    void finishViewGesture();
    void cancelBoxZoom();
    bool beginBoxZoom(QMouseEvent* event);
    void finishBoxZoom(QPointF pos);
    void updateCrosshair(QPointF pos);
    QRectF zoomBox() const;
    QRegion interactionRegion(QPainter* painter) const;
    void updateInteractionOverlay();
    struct Panels;
    std::unique_ptr<Panels> m_panels;
    void layoutPanels();
    void correctAnchor(int panel, Range& x, Range& y, QPointF pixel, QPointF value, Qt::Orientations axes);
    void paintCoordinateGeometry() override;
    void fitPanels(int index, Qt::Orientations axes);
    bool changePanel(int index, Range x, Range y, Qt::Orientations axes,
                     std::optional<QPointF> pixel = {}, QPointF data = {});
    Qt::Orientations panelAxes(QPointF pos, Qt::KeyboardModifiers mods, int& index) const;
    struct Gpu;
    struct Layout;
    void layoutPlot(Layout& layout, QSize extent, Config cfg, Range x, Range y);
    void paintTimeCursor(QPainter& painter);
    struct Cursor { QString id; qsizetype index = -1; };
    static bool valid(Range range);
    static double xAt(const Series& series, qsizetype index);
    void refreshData(bool hasData, bool replacement);
    bool uploadSeries();
    const Series* findSeries(const QString& id) const;
    std::optional<Sample> nearestSample(QPointF position, double radius) const;
    Qt::Orientations axesFor(Qt::KeyboardModifiers modifiers) const;
    Qt::Orientations initializedAxes(int panel) const;
    bool setViewRangeAt(Range x, Range y, QPointF pixel, QPointF value, Qt::Orientations anchoredAxes,
                        Qt::Orientations assignedAxes = Qt::Horizontal | Qt::Vertical);
    void updateTicks();
    void updateOverlay();
    void cleanupGL();
    void moveCursor(int cursor, QPointF position);
    void configureLegend(bool enabled, std::optional<QStringList> ids);
    bool isDrawable(const Series& series) const;
    void visibilityChanged();

    QVector<Series> m_series;
    Range m_x, m_y;
    struct Data;
    std::unique_ptr<Data> m_data;
    Qt::Orientations m_initialFitAxes = Qt::Horizontal | Qt::Vertical;
    bool m_hoverEnabled = true, m_cursorsEnabled = false;
    bool m_panning = false;
    int m_dragCursor = -1;
    QPointF m_pressData;
    Qt::Orientations m_dragAxes, m_axes = Qt::Horizontal | Qt::Vertical;
    Cursor m_cursors[2];
    std::optional<Sample> m_hover;
    std::optional<QPointF> m_hoverPosition;
    LineChartOverlay* m_overlay = nullptr;
    detail::SeriesLegend* m_legend = nullptr;
    std::unique_ptr<Gpu> m_gpu;
    std::unique_ptr<Layout> m_layout;
    QMetaObject::Connection m_contextConnection;
    quint64 m_uploads = 0;
};
} // namespace ProGraphics

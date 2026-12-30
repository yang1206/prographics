#pragma once
#include "prographics/charts/coordinate/coordinate2d.h"
#include <QColor>
#include <QVector>
#include <memory>

namespace ProGraphics {
class LineChartOverlay;
namespace detail { class SeriesLegend; }

/// 通用多序列折线图。数据和交互接口均在控件所属线程调用。
class PROGRAPHICS_EXPORT LineChart : public Coordinate2D {
    Q_OBJECT
public:
    struct Range { double min = 0, max = 1; };
    struct Series {
        QString id;                         ///< 非空且在批次内唯一；用于颜色、可见性和游标。
        QString name;
        QColor color{80, 200, 255};
        bool visible = true;
        double xStart = 0, xStep = 1;        ///< x 为空时使用等间隔 X，步长必须为正。
        QVector<double> x;                  ///< 非空时必须与 y 等长、按 X 非递减排序。
        QVector<double> y;                  ///< 所有 X/Y 必须有限；空序列合法。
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
    void setLegendEnabled(bool enabled);
    void setLegendEnabled(bool enabled, const QStringList& ids);

    Range xRange() const { return m_x; }
    Range yRange() const { return m_y; }
    bool setViewRange(Range x, Range y);
    bool setXRange(Range range) { return setViewRange(range, m_y); }
    bool setYRange(Range range) { return setViewRange(m_x, range); }
    void fitToData(Qt::Orientations axes = Qt::Horizontal | Qt::Vertical);
    /// 滚轮和拖动的默认作用轴；Shift 临时限定 X，Ctrl 临时限定 Y。
    void setInteractionAxes(Qt::Orientations axes) { m_axes = axes; }
    Qt::Orientations interactionAxes() const { return m_axes; }

    void setHoverEnabled(bool enabled);
    bool isHoverEnabled() const { return m_hoverEnabled; }
    /// 仅命中 radius 逻辑像素内的真实采样点；不对折线插值。
    std::optional<Sample> sampleAt(QPointF widgetPosition, double radius = 8) const;
    void setCursorsEnabled(bool enabled);
    bool areCursorsEnabled() const { return m_cursorsEnabled; }
    bool setCursor(int cursor, const QString& seriesId, qsizetype sampleIndex);
    std::optional<Sample> cursor(int cursor) const;
    void clearCursors();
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
    bool setPanelWeights(QVector<double> rows, QVector<double> columns);
    void setLinkedAxes(Qt::Orientations axes);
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

protected:
    void applyTheme(const ChartTheme& theme) override;
    void updateCoordinateLayout() override;
    void collectCoordinateText(QPainter& painter,QVector<TextRenderer::ScreenLabel>& labels) override;
    QRectF chartDataRect() const override;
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
    friend class LineChartOverlay;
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
    bool setViewRangeAt(Range x,Range y,QPointF pixel,QPointF data,Qt::Orientations anchoredAxes);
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
    bool m_initialFit = true;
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

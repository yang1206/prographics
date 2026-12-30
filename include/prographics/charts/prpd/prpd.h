#pragma once

#include "prographics/charts/coordinate/coordinate2d.h"
#include "prographics/charts/detail/amplitude_range.h"
#include "prographics/charts/offline_data.h"
#include "prographics/charts/count_color_legend.h"
#include "prographics/prographics_export.h"
#include "prographics/utils/utils.h"
#include <array>
#include <memory>
#include <vector>

class QMouseEvent;
class QEvent;
class QLabel;
class QResizeEvent;

namespace ProGraphics {

    class Line2D;
    class Point2D;
    class PRPDRenderer;

    /**
     * @brief PRPD 幅值轴方向的水平参考线（纯几何：给定幅值处的横线，与业务语义无关）。
     *
     * 相位横跨当前相位范围；量程变化时幅值位置按当前映射更新。
     */
    struct PROGRAPHICS_EXPORT AmplitudeLine {
        float     amplitudeDbm = 0.0f; ///< 幅值（与纵轴物理单位一致，如 dBm）
        QVector4D color{1.0f, 0.0f, 0.0f, 1.0f}; ///< RGBA
        float     lineWidth = 2.0f; ///< 线宽（像素）
        bool      visible   = true; ///< 为 false 时不绘制
    };

    /**
     * @brief PRPD (Phase Resolved Partial Discharge) 局部放电相位分布图
     *
     * 用于显示局部放电信号的相位-幅值-频次三维分布关系。
     * 支持三种量程模式：固定、自动、自适应。
     */
    class PROGRAPHICS_EXPORT PRPDChart : public Coordinate2D {
        Q_OBJECT

    public:
        /**
         * @brief 量程模式
         */
        enum class RangeMode {
            Fixed, ///< 固定模式 - 范围不随数据变化
            Auto, ///< 自动模式 - 完全根据数据动态调整
            Adaptive ///< 自适应模式 - 在初始范围基础上智能调整
        };

        explicit PRPDChart(QWidget *parent = nullptr);

        ~PRPDChart() override;

        /// 默认关闭。按逻辑像素为轴标、图例留白，将绘图区宽高比限制在 1 到 2.5。
        /// 仅影响布局，实时和静态模式共用。关闭后按当前 DisplayMode 和边距显示。
        void setAdaptiveLayoutEnabled(bool enabled);
        bool isAdaptiveLayoutEnabled() const { return m_adaptiveLayout; }

        // 快照在后台 prepare；以下提交和查询均在图表所属线程调用。
        bool setStaticHistogram(PRPDHistogramSnapshot::Ptr snapshot);
        void clearStaticHistogram(); ///< 清空静态数据并保留静态模式、坐标及实时缓存
        void useRealtimeData(); ///< 显式退出静态模式，恢复进入前的实时缓存和坐标配置
        ChartDataMode dataMode() const { return m_dataMode; }
        PRPDHistogramSnapshot::Ptr staticHistogram() const { return m_staticHistogram; }
        std::optional<HistogramCell> histogramCellAt(const QPointF& widgetPosition) const;
        void setStaticPointSize(float pixels); ///< 默认与实时 PRPD 相同，按 OpenGL 绘制像素设置
        float staticPointSize() const { return m_staticPointSize.value_or(defaultPointSize()); }
        void setStaticTooltipEnabled(bool enabled); ///< 默认开启；关闭时立即收起悬浮提示
        bool isStaticTooltipEnabled() const { return m_staticTooltipEnabled; }
        void setStaticColorLegendEnabled(bool enabled); ///< 默认开启；替换、清空及切换模式保留设置
        bool isStaticColorLegendEnabled() const { return m_staticColorLegendEnabled; }
        CountColorLegend* staticColorLegend() const { return m_staticLegend; }

        // ==================== 量程设置 API ====================

        /**
         * @brief 设置固定量程
         * @param min 最小值
         * @param max 最大值
         */
        void setFixedRange(float min, float max);

        /**
         * @brief 设置自动量程
         * @param config 动态量程配置参数
         */
        void setAutoRange(const DynamicRange::DynamicRangeConfig &config = DynamicRange::DynamicRangeConfig{});

        /**
         * @brief 设置自适应量程
         * @param initialMin 初始最小值
         * @param initialMax 初始最大值
         * @param config 动态量程配置参数
         */
        void setAdaptiveRange(float initialMin,
                              float initialMax,
                              const DynamicRange::DynamicRangeConfig &config = DynamicRange::DynamicRangeConfig{});

        // ==================== 量程查询 API ====================

        /**
         * @brief 获取当前量程模式
         */
        RangeMode getRangeMode() const { return m_dataMode == ChartDataMode::StaticSnapshot ? RangeMode::Fixed : m_range.mode(); }

        /**
         * @brief 获取当前显示范围
         * @return {最小值, 最大值}
         */
        std::pair<float, float> getCurrentRange() const;

        /**
         * @brief 获取配置的范围（用于 UI 显示）
         * @return {配置最小值, 配置最大值}
         */
        std::pair<float, float> getConfiguredRange() const;

        // ==================== 运行时调整 API ====================

        /**
         * @brief 更新自动量程配置（仅在 Auto/Adaptive 模式下有效）
         * @param config 新的配置参数
         */
        void updateAutoRangeConfig(const DynamicRange::DynamicRangeConfig &config);

        /**
         * @brief 切换到固定量程
         */
        void switchToFixedRange(float min, float max);

        /**
         * @brief 切换到自动量程
         */
        void switchToAutoRange();

        // ==================== 硬限制 API ====================

        /**
         * @brief 设置硬限制范围（防止异常数据导致量程过大）
         * @param min 硬限制最小值
         * @param max 硬限制最大值
         * @param enabled 是否启用
         */
        void setHardLimits(float min, float max, bool enabled = true);

        /**
         * @brief 获取硬限制范围
         */
        std::pair<float, float> getHardLimits() const;

        /**
         * @brief 启用/禁用硬限制
         */
        void enableHardLimits(bool enabled);

        /**
         * @brief 检查硬限制是否启用
         */
        bool isHardLimitsEnabled() const;

        // ==================== 数据接口 ====================

        /**
         * @brief 添加一个周期的放电数据
         * @param cycleData 幅值数组，长度必须等于当前配置的相位采样点数
         * 第 i 点相位为 min + i * (max - min) / N，周期范围左闭右开。
         */
        void addCycleData(const std::vector<float> &cycleData);

        /**
         * @brief 设置周期相位范围 [min, max)，默认 [0, 360)
         * @param min 有限下限，必须小于 max；无效范围被拒绝
         * @param max 有限上限；同时更新保留周期的相位映射及刻度，不清空数据
         */
        void setPhaseRange(float min, float max);

        /**
         * @brief 设置相位采样点数
         * @param phasePoint 正整数；点数改变时清空旧周期数据，保持量程及暂停配置
         */
        void setPhasePoint(int phasePoint);

        /**
         * @brief 设置幅值方向水平参考线（替换整条列表）。
         *
         * 与散点数据无关：列表非空、内部 drawers 已同步且存在 visible==true 的条目即绘制；
         * 幅值位置随当前量程映射更新。
         */
        void setAmplitudeLines(const std::vector<AmplitudeLine> &lines);

        /**
         * @brief 移除所有幅值水平参考线。
         */
        void clearAmplitudeLines();

        /**
         * @brief 当前水平参考线配置（只读）。
         */
        const std::vector<AmplitudeLine> &amplitudeLines() const { return m_amplitudeLineSpecs; }

        /**
         * @brief 是否允许拖动参考线以修改幅值（左键）。默认关闭以免干扰现有手势。
         */
        void setAmplitudeReferenceLinesDraggable(bool enabled);

        /**
         * @brief @see setAmplitudeReferenceLinesDraggable
         */
        bool amplitudeReferenceLinesDraggable() const { return m_amplitudeRefDragEnabled; }

        /**
         * @brief 拖动时幅值量化步长（例如 1 表示按整数步长对齐）。
         */
        void setAmplitudeReferenceLineDragSnapStep(float step);

        float amplitudeReferenceLineDragSnapStep() const { return m_dragSnapStep; }

        /**
         * @brief 竖直方向命中参考线的像素容差。
         */
        void setAmplitudeReferenceLinePickTolerancePx(float pixels);

        float amplitudeReferenceLinePickTolerancePx() const { return m_dragPickTolerancePx; }

        /**
         * @brief 重置所有数据
         */
        void resetData() {
            if (m_dataMode == ChartDataMode::StaticSnapshot) { clearStaticHistogram(); return; }
            m_cycleBuffer.data.clear();
            m_cycleBuffer.binIndices.clear();
            m_cycleBuffer.currentIndex = 0;
            m_cycleBuffer.isFull = false;
            clearFrequencyTable();

            m_rangeWindow.clear();
            m_range.reset();
            applyCurrentRange(true);
        }

        /**
         * @brief 暂停数据更新
         * 
         * 暂停后：
         * - 不再接受新数据
         * - 当前统计分布完全冻结不变
         * - 不会覆盖老数据，保持所有当前统计信息
         * 
         * @param blockNewData 是否禁止添加新数据
         */
        void pause(bool blockNewData = true);

        /**
         * @brief 恢复数据更新
         * 
         * 恢复后：
         * - 继续接受新数据
         * - 继续累积统计和覆盖老数据
         */
        void resume();

        /**
         * @brief 检查当前是否已暂停
         * @return true 如果已暂停
         */
        bool isPaused() const { return m_paused; }

        /**
         * @brief 切换暂停/恢复状态
         */
        void togglePause();

        /**
         * @brief 设置是否接受新数据
         * 
         * 即使暂停，也可以控制是否接受新数据
         * @param enabled true 接受新数据，false 不接受
         */
        void setAcceptData(bool enabled) { m_acceptData = enabled; }

        /**
         * @brief 检查是否正在接受新数据
         * @return true 如果接受新数据
         */
        bool isAcceptingData() const { return m_dataMode == ChartDataMode::Realtime && m_acceptData; }

    signals:
        // 仅在实际显示端点改变后发出，单位与幅值数据一致。
        void rangeChanged(float min, float max);

        void amplitudeReferenceLineDragStarted(int index, float amplitudeDbm);
        void amplitudeReferenceLineDragged(int index, float amplitudeDbm);
        void amplitudeReferenceLineDragEnded(int index, float amplitudeDbm);

    protected:
        QRectF layoutPlotRect() override;
        void layoutGrid(Grid::Config& grid) const override;
        void collectCoordinateText(QPainter& painter, QVector<TextRenderer::ScreenLabel>& labels) override;
        bool event(QEvent* event) override;
        QRectF chartDataRect() const override;
        bool canStartSelectionAt(const QPointF& widgetPosition) const override;

        void applyTheme(const ChartTheme& theme) override;
        void initializeGLObjects() override;

        void paintGLObjects() override;

        void mousePressEvent(QMouseEvent *event) override;

        void mouseMoveEvent(QMouseEvent *event) override;

        void mouseReleaseEvent(QMouseEvent *event) override;

        void leaveEvent(QEvent* event) override;

        void resizeEvent(QResizeEvent* event) override;

    private:
        // ==================== 内部数据结构 ====================

        using BinIndex = uint16_t;
        friend class PRPDRenderer;
        friend struct detail::ReportRenderer;
        struct Cell {
            uint32_t phase;
            BinIndex bin;
            uint16_t count;
        };
        static_assert(PRPDConstants::MAX_CYCLES <= UINT16_MAX && sizeof(Cell) == 8);

        struct CycleBuffer {
            std::vector<std::vector<float> > data;
            std::vector<std::vector<BinIndex> > binIndices;
            int currentIndex = 0;
            bool isFull = false;
        };

        // ==================== 成员变量 ====================

        bool m_adaptiveLayout = false;
        QVector<TextRenderer::ScreenLabel> m_layoutLabels;
        QVector<AxisTicks::Tick> layoutTicks(char axis, bool withText) const;

        CycleBuffer m_cycleBuffer;
        ChartDataMode m_dataMode = ChartDataMode::Realtime;
        PRPDHistogramSnapshot::Ptr m_staticHistogram;
        std::optional<Coordinate2D::Config> m_realtimeCoordinateConfig;
        StaticAxis m_staticPhaseAxis, m_staticAmplitudeAxis;
        std::vector<std::unique_ptr<Primitive2D>> m_staticRenderers;
        bool m_staticUploadDirty = true;
        bool m_staticUploadFailed = false;
        bool m_realtimeMouseTracking = false;
        bool m_staticTooltipEnabled = true;
        bool m_staticColorLegendEnabled = true;
        std::optional<float> m_staticPointSize;
        float m_layoutPointSize = PRPDConstants::POINT_SIZE;
        float defaultPointSize() const { return m_adaptiveLayout ? m_layoutPointSize : PRPDConstants::POINT_SIZE; }
        QVector2D m_staticPointSizeRange{1.0f, 1.0f};
        CountColorLegend* m_staticLegend = nullptr;
        QLabel* m_staticEmptyLabel = nullptr;
        RangeWindow m_rangeWindow{PRPDConstants::MAX_CYCLES};
        std::vector<uint16_t> m_frequencyTable;
        std::vector<Cell> m_activeCells;
        std::vector<uint32_t> m_activeCellPositions;
        std::vector<uint32_t> m_dirtyCells;
        bool m_refreshAllCounts = true;
        std::array<int, PRPDConstants::MAX_CYCLES + 1> m_frequencyCounts{};
        int m_maxFrequency = 0;
        bool m_frequencyTableDirty = false;

        std::array<float, PRPDConstants::AMPLITUDE_BINS> m_binPositions{};
        bool m_pointCoordinatesDirty = true;
        bool m_pointDataDirty = true;

        std::unique_ptr<PRPDRenderer> m_pointRenderer;

        std::vector<AmplitudeLine>              m_amplitudeLineSpecs;
        std::vector<std::unique_ptr<Line2D>> m_amplitudeLineDrawers;

        float m_phaseMin = PRPDConstants::PHASE_MIN;
        float m_phaseMax = PRPDConstants::PHASE_MAX;
        int m_phasePoints = PRPDConstants::PHASE_POINTS;

        detail::AmplitudeRange<RangeMode> m_range;

        bool m_paused = false;      ///< 是否暂停数据更新
        bool m_acceptData = true;  ///< 是否接受新数据

        bool m_amplitudeRefDragEnabled = false;
        bool m_draggingAmplitudeRef    = false;
        int  m_draggingAmplitudeRefIndex = -1;
        float m_dragSnapStep           = 1.0f;
        float m_dragPickTolerancePx    = 10.0f;

        // ==================== 私有方法 ====================

        void paintStaticHistogram();
        float staticPointSizeInDevicePixels() const;
        std::optional<HistogramCell> pickStaticHistogram(const QPointF& widgetPosition) const;
        void layoutStaticOverlays();
        bool rejectStaticConfiguration(const char* method) const;

        QVector3D unprojectWidgetToChartPlane(const QPoint &widgetPos) const;

        QPointF projectChartToWidget(const QVector3D &chartPos) const;

        int pickAmplitudeLineAt(const QPoint &widgetPos) const;

        float snapDragAmplitude(float amplitudeDbm) const;

        float amplitudeFromWidgetPos(const QPoint &pos) const;

        void rebuildFrequencyTable();

        void clearFrequencyTable();

        void changeFrequency(int phaseIdx, BinIndex binIdx, int delta);
        void syncPointCounts();

        float mapPhaseToGL(double phase) const;

        float mapAmplitudeToGL(float amplitude) const;

        static BinIndex getAmplitudeBinIndex(float amplitude, float displayMin, float displayMax);

        float getBinCenterAmplitude(BinIndex binIndex) const;

        void restoreRangeWindow();

        void applyCurrentRange(bool forceTicks = false);

        void syncAmplitudeLineDrawers();

        void paintAmplitudeLines();

        bool hasVisibleAmplitudeLines() const;
    };
} // namespace ProGraphics

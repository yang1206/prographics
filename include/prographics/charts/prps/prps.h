#pragma once

#include <QElapsedTimer>
#include <QMutex>
#include <QThread>
#include <QTimer>
#include <QWaitCondition>
#include "prographics/prographics_export.h"
#include "prographics/charts/coordinate/coordinate3d.h"
#include "prographics/charts/detail/amplitude_range.h"
#include "prographics/charts/offline_data.h"
#include "prographics/core/graphics/primitive2d.h"
#include "prographics/utils/utils.h"
#include <memory>
#include <deque>
#include <optional>
#include <vector>

class QLabel;
class QResizeEvent;

namespace ProGraphics {
  class PRPSRenderer;
  /**
   * @brief PRPS 图表相关常量
   */
  struct PRPSConstants {
    static constexpr int PHASE_POINTS = 200; ///< 相位采样点数
    static constexpr int CYCLES_PER_FRAME = 50; ///< 每帧周期数
    static constexpr float GL_AXIS_LENGTH = 6.0f; ///< OpenGL 坐标轴长度
    static constexpr float MAX_Z_POSITION = 6.0f; ///< 最大 Z 轴位置
    static constexpr float MIN_Z_POSITION = 0.0f; ///< 最小 Z 轴位置
    static constexpr float PHASE_MAX = 360.0f;
    static constexpr float PHASE_MIN = 0.0f;
    static constexpr size_t MAX_LINE_GROUPS = 80; ///< 最大线组数量
    /** 默认渲染竖线数（小于每周期采样点数时在相位方向分桶并取桶内峰值） */
    static constexpr int DISPLAY_LINE_COUNT_DEFAULT = 50;
  };

  /**
   * @brief PRPS 相位–幅值平面（XY）上的水平参考线。
   *
   * 与 Coordinate3D 中 Axis / XY 网格一致：局部顶点 z=0，不传额外的 translate-Z；
   * 与沿 Z 轴滚动的脉冲竖线切片区分开。
   */
  struct PhaseAmplitudePlaneLine {
    float amplitudeDbm = 0.0f;
    QVector4D color{1.0f, 0.0f, 0.0f, 1.0f};
    float lineWidth = 2.0f;
    bool visible = true;
  };

  /**
   * @brief 动画更新线程（保留兼容；图表内部改用 GUI 线程定时器）
   */
  class UpdateThread : public QThread {
    Q_OBJECT

  public:
    explicit UpdateThread(QObject *parent = nullptr);

    ~UpdateThread() override;

    void stop();

    void setPaused(bool paused);

    void setUpdateInterval(int intervalMs);

  signals:
    void updateAnimation();

  protected:
    void run() override;

  private:
    QMutex m_mutex;
    QWaitCondition m_condition;
    bool m_abort{false};
    bool m_paused{false};
    int m_updateInterval{20};
  };

  /**
   * @brief PRPS (Phase Resolved Pulse Sequence) 局部放电脉冲序列图
   *
   * 用于显示局部放电信号的三维时序演变。
   * 支持三种量程模式：固定、自动、自适应。
   */
  class PROGRAPHICS_EXPORT PRPSChart : public Coordinate3D {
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

    enum class PulseColorMode : unsigned char {
      Classic, ///< 按峰值着色，整根脉冲同色，低幅值半透明（默认）
      Gradient ///< 从基线到峰值按高度渐变
    };

    explicit PRPSChart(QWidget *parent = nullptr);

    ~PRPSChart() override;

    /**
     * @brief 启用按视口宽高比取景的 PRPS 布局，默认关闭。
     *
     * 相位轴随窗口适度延长，超宽时两侧留白。幅值刻度贴合后墙左边，周期刻度沿右侧底边排列。
     * 保留手动旋转与缩放，关闭后恢复原相机和标签配置。实时与静态模式共用此设置。
     */
    void setAdaptiveLayoutEnabled(bool enabled);
    bool isAdaptiveLayoutEnabled() const { return m_adaptiveLayout != nullptr; }

    /// 脉冲样式独立于布局和主题，实时周期、静态快照及导出共用。
    void setPulseColorMode(PulseColorMode mode);
    PulseColorMode pulseColorMode() const { return m_pulseColorMode; }

    /// 单位为物理像素。0 恢复原生线宽（实时最多 2，静态 1），忽略负值和非有限值。
    void setPulseLineWidth(float pixels);
    float pulseLineWidth() const { return m_pulseLineWidth; }

    // 快照可在工作线程 prepare；提交及图表查询在所属 GUI 线程调用。
    bool setStaticEvents(PRPSEventSnapshot::Ptr snapshot);
    void clearStaticEvents(); ///< 留在静态模式，保留坐标、暂停配置及倍率
    void useRealtimeData(); ///< 恢复进入静态模式前的实时周期及坐标，从当前位置重新计时
    ChartDataMode dataMode() const { return m_dataMode; }
    PRPSEventSnapshot::Ptr staticEvents() const { return m_staticEvents; }
    std::optional<StaticEventHit> pickStaticEvent(const QPointF& widgetPosition, double tolerancePixels = 6.0) const;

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
     * @brief 设置阈值
     */
    void setThreshold(float threshold) { m_threshold = threshold; }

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
     * @brief 设置每周期绘制的竖线数量（分桶峰值降采样）
     *
     * 当 count 大于等于每周期采样点数，或 count &lt;= 0 时，恢复为每个采样点一根线（与原先一致）。
     * 分桶后保留峰值原采样点的相位；同幅值取桶内最早有效点。
     */
    void setDisplayLineCount(int count);

    /**
     * @brief 当前每周期绘制的竖线数量（用于分桶峰值时的桶数目标）
     */
    int displayLineCount() const { return m_displayLineCount; }

    /**
     * @brief 设置相位–幅值平面（XY）上的水平参考线（替换整条列表）。
     *
     */
    void setPhaseAmplitudePlaneLines(const std::vector<PhaseAmplitudePlaneLine> &lines);

    /**
     * @brief 移除上述参考线。
     */
    void clearPhaseAmplitudePlaneLines();

    /**
     * @brief 当前参考线配置（只读）。
     */
    const std::vector<PhaseAmplitudePlaneLine> &phaseAmplitudePlaneLines() const {
      return m_phaseAmplitudePlaneSpecs;
    }

    /**
     * @brief 设置动画更新间隔
     * @param intervalMs 正整数，单位毫秒；只影响刷新频率，不改变滚动速度
     */
    void setUpdateInterval(int intervalMs);

    /**
     * @brief 设置滚动动画的时间倍率，默认 1.0，仅作用于当前图表
     * @param rate 正有限数，例如 0.1、0.2、0.5、1.0；非法值被拒绝并保留原倍率
     * 切换时按旧倍率结算已运行的时间，不重置已有周期；0 不表示暂停，请使用 pause()/resume()。
     * 暂停或隐藏时只保存倍率，恢复后生效；不改变刷新间隔或输入周期的含义。
     */
    void setPlaybackRate(double rate);

    /**
     * @brief 获取当前滚动动画的时间倍率
     */
    double playbackRate() const { return m_playbackRate; }

    /**
     * @brief 重置所有数据，保留阈值、显示、滚动倍率及暂停配置
     */
    void resetData();

    /**
     * @brief 暂停动画更新
     *
     * 暂停后：
     * - 停止滚动动画，现有数据不会被移出
     * - 如果不禁止添加新数据，新数据仍会添加到末尾
     * - 图表保持当前显示内容不变
     *
     * @param blockNewData 是否禁止添加新数据
     */
    void pause(bool blockNewData = true);

    /**
     * @brief 恢复动画更新
     *
     * 恢复后：
     * - 继续滚动动画，旧数据会逐步移出
     * - 恢复接受新数据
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
     * 即使动画暂停，也可以控制是否接受新数据
     * @param enabled true 接受新数据，false 不接受
     */
    void setAcceptData(bool enabled) { m_acceptData = enabled; }

    /**
     * @brief 检查是否正在接受新数据
     * @return true 如果接受新数据
     */
    bool isAcceptingData() const { return m_dataMode == ChartDataMode::Realtime && m_acceptData; }

  signals:
    // 左键单击竖线，返回原始源 ID 和快照中的稳定索引；拖动旋转不触发。
    void staticEventSelected(quint64 sourceEventId, quint64 eventIndex);
    // 仅在实际显示端点改变后发出，单位与幅值数据一致。
    void rangeChanged(float min, float max);

  protected:
    void applyTheme(const ChartTheme& theme) override;
    void initializeGLObjects() override;

    void paintGLObjects() override;

    ChartMatrices chartMatrices() const;
    void adjustCameraForDisplayMode(int w, int h, bool reset) override;
    bool usesFrontAxes() const override { return isAdaptiveLayoutEnabled(); }
    void layoutGrid(Grid::Config &grid) const override;
    void collectCoordinateLabels(QPainter& painter, const ChartMatrices& matrices,
                                 QVector<TextRenderer::ScreenLabel>& labels) const override;

    void showEvent(QShowEvent *event) override;

    void hideEvent(QHideEvent *event) override;

    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

  private slots:
    void updatePRPSAnimation();

  private:
    // ==================== 内部数据结构 ====================

    struct LineGroup {
      float zPosition = PRPSConstants::MAX_Z_POSITION;
      bool isActive = true;
      bool instanceBufferDirty = true;
      int renderSlot = 0;
      std::vector<float> amplitudes;
    };

    friend struct detail::ReportRenderer;
    void copyReportView(const PRPSChart& source);
    ChartMatrices coordinateMatrices(const ChartMatrices& matrices) const;
    struct AdaptiveLayout;
    ChartMatrices eventMatrices(ChartMatrices matrices) const;
    QVector<AxisTicks::Tick> layoutTicks(char axis, bool withText) const;

    // ==================== 成员变量 ====================

    std::unique_ptr<AdaptiveLayout> m_adaptiveLayout;
    float m_threshold = 0.1f;
    ChartDataMode m_dataMode = ChartDataMode::Realtime;
    PRPSEventSnapshot::Ptr m_staticEvents;
    std::optional<Coordinate3D::Config> m_realtimeCoordinateConfig;
    StaticAxis m_staticPhaseAxis, m_staticAmplitudeAxis;
    bool m_staticEventsDirty = true;
    bool m_staticEventsFailed = false;
    QLabel* m_staticEmptyLabel = nullptr;
    QPointF m_staticPressPosition;
    bool m_staticPickCandidate = false;
    std::deque<std::unique_ptr<LineGroup>> m_lineGroups;
    RangeWindow m_rangeWindow{PRPSConstants::MAX_LINE_GROUPS};
    std::vector<std::unique_ptr<LineGroup>> m_recycledGroups;
    std::unique_ptr<PRPSRenderer> m_pulseRenderer;
    int m_nextRenderSlot = 0;
    std::vector<PhaseAmplitudePlaneLine> m_phaseAmplitudePlaneSpecs;
    std::vector<std::unique_ptr<Line2D> > m_phaseAmplitudePlaneDrawers;
    QTimer m_animationTimer;
    QElapsedTimer m_animationClock;
    float m_prpsScrollSpeed = 5.0f; ///< 每秒移动距离，等同于原来每 20ms 移动 0.1
    double m_playbackRate = 1.0; ///< 当前实例的滚动动画时间倍率

    detail::AmplitudeRange<RangeMode> m_range;

    float m_phaseMin = PRPSConstants::PHASE_MIN;
    float m_phaseMax = PRPSConstants::PHASE_MAX;
    int m_phasePoints = PRPSConstants::PHASE_POINTS;
    /** 每周期绘制的竖线数；默认分桶峰值，&lt;=0 或 &gt;=m_phasePoints 时逐点绘制 */
    int m_displayLineCount = PRPSConstants::DISPLAY_LINE_COUNT_DEFAULT;

    bool m_paused = false; ///< 是否暂停动画
    bool m_acceptData = true; ///< 是否接受新数据
    bool m_animationVisible = false; ///< 由显示事件维护，也覆盖最小化时的自发隐藏
    PulseColorMode m_pulseColorMode = PulseColorMode::Classic;
    float m_pulseLineWidth = 0.0f;

    // ==================== 私有方法 ====================

    void processCycle(const std::vector<float> &cycleData);

    void paintChartData(const ChartMatrices &matrices);
    void paintStaticEvents(const ChartMatrices &matrices);
    void layoutStaticOverlay();
    bool rejectStaticConfiguration(const char* method) const;

    void cleanupInactiveGroups();

    void updateAnimationState();

    float mapPhaseToGL(double phase) const;

    float mapAmplitudeToGL(float amplitude) const;

    float mapGLToPhase(float glX) const;

    float mapGLToAmplitude(float glY) const;

    void restoreRangeWindow();

    void applyCurrentRange(bool forceTicks = false);

    void syncPhaseAmplitudePlaneDrawers();

    void paintPhaseAmplitudePlaneLines(const ChartMatrices &matrices);

    bool hasVisiblePhaseAmplitudePlaneLines() const;
  };
} // namespace ProGraphics

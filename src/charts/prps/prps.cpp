#include "prographics/charts/prps/prps.h"
#include "core/renderer/prps_renderer_p.h"
#include "charts/adaptive_layout_p.h"
#include "charts/coordinate/coordinate_theme_p.h"
#include "charts/cycle_phase_p.h"
#include "charts/offline_view_p.h"
#include <QApplication>
#include <QLabel>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QHideEvent>
#include <QShowEvent>
#include <algorithm>
#include <cmath>
#include <limits>

namespace ProGraphics {
static_assert(PRPSConstants::MAX_LINE_GROUPS == PRPSRenderer::SlotCount);

// ==================== UpdateThread 实现 ====================

UpdateThread::UpdateThread(QObject* parent) : QThread(parent) {}

UpdateThread::~UpdateThread() {
    stop();
}

void UpdateThread::stop() {
    QMutexLocker locker(&m_mutex);
    m_abort = true;
    m_condition.wakeAll();
    locker.unlock();
    wait();
}

void UpdateThread::setPaused(bool paused) {
    QMutexLocker locker(&m_mutex);
    m_paused = paused;
    if (!paused) {
        m_condition.wakeAll();
    }
}

void UpdateThread::setUpdateInterval(int intervalMs) {
    if (intervalMs <= 0) {
        qWarning() << "动画更新间隔必须大于 0:" << intervalMs;
        return;
    }
    QMutexLocker locker(&m_mutex);
    m_updateInterval = intervalMs;
}

void UpdateThread::run() {
    while (true) {
        int intervalMs;
        {
            QMutexLocker locker(&m_mutex);
            if (m_abort) {
                return;
            }
            if (m_paused) {
                m_condition.wait(&m_mutex);
                continue;
            }
            intervalMs = m_updateInterval;
        }
        emit updateAnimation();
        msleep(static_cast<unsigned long>(intervalMs));
    }
}

// ==================== PRPSChart 实现 ====================

struct PRPSChart::AdaptiveLayout {
    explicit AdaptiveLayout(const Camera& previous) : previousCamera(previous) {}

    Camera previousCamera;
    QPointF previousPanOffset;
    bool previousViewNeedsUpdate = false;
    bool previousAxisEnabled = false;
    bool previousSequenceAxis = false;
    float yaw = 0, pitch = 0, depth = 1;
    float verticalShift = 0;
    QMatrix4x4 initialView;
    QMatrix4x4 model;
};

PRPSChart::PRPSChart(QWidget* parent) : Coordinate3D(parent) {
    setSize(PRPSConstants::GL_AXIS_LENGTH);

    setAxisName('x', "相位", "°");
    setAxisName('y', "幅值", "dBm");
    setAxisEnabled(false);

    setTicksRange('x', PRPSConstants::PHASE_MIN, PRPSConstants::PHASE_MAX, 90);
    applyCurrentRange(true);
    setAxisVisible('z', false);

    m_animationTimer.setInterval(20);
    m_animationTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_animationTimer, &QTimer::timeout, this, &PRPSChart::updatePRPSAnimation);
    m_recycledGroups.reserve(PRPSConstants::MAX_LINE_GROUPS);
    m_staticEmptyLabel = OfflineView::createStatusLabel(this, QStringLiteral("暂无事件数据"));
}

void PRPSChart::applyTheme(const ChartTheme& theme) {
    if (m_realtimeCoordinateConfig) detail::applyCoordinateTheme(*m_realtimeCoordinateConfig, theme);
    Coordinate3D::applyTheme(theme);
    OfflineView::styleStatusLabel(m_staticEmptyLabel, theme);
    layoutStaticOverlay();
}

PRPSChart::~PRPSChart() {
    m_animationTimer.stop();
    makeCurrent();
    m_pulseRenderer.reset();
    m_phaseAmplitudePlaneDrawers.clear();
    m_lineGroups.clear();
    m_recycledGroups.clear();
    doneCurrent();
}

void PRPSChart::setPulseColorMode(PulseColorMode mode) {
    if (mode == m_pulseColorMode || (mode != PulseColorMode::Classic && mode != PulseColorMode::Gradient)) return;
    m_pulseColorMode = mode;
    update();
}

void PRPSChart::setPulseLineWidth(float pixels) {
    if (!std::isfinite(pixels) || pixels < 0.0f || pixels == m_pulseLineWidth) return;
    m_pulseLineWidth = pixels;
    update();
}

void PRPSChart::setAdaptiveLayoutEnabled(bool enabled) {
    if (enabled == isAdaptiveLayoutEnabled()) return;

    auto axes = config();
    auto& realtime = m_realtimeCoordinateConfig ? *m_realtimeCoordinateConfig : axes;
    if (enabled) {
        m_adaptiveLayout = std::make_unique<AdaptiveLayout>(viewCamera());
        m_adaptiveLayout->previousPanOffset = viewControls().panOffset();
        m_adaptiveLayout->previousAxisEnabled = realtime.axis.enabled;
        m_adaptiveLayout->previousSequenceAxis = realtime.axis.z.visible;
        // 幅值轴贴合后墙，侧面沿用调用方配置，默认保持敞开。
        realtime.axis.enabled = true;
        realtime.axis.z.visible = true;
        setConfig(axes);
        resetCameraToOptimalView();
    } else {
        const bool refreshView = m_adaptiveLayout->previousViewNeedsUpdate;
        realtime.axis.enabled = m_adaptiveLayout->previousAxisEnabled;
        realtime.axis.z.visible = m_adaptiveLayout->previousSequenceAxis;
        viewCamera() = m_adaptiveLayout->previousCamera;
        viewControls().cancelMotion();
        viewControls().setPanOffset(m_adaptiveLayout->previousPanOffset);
        m_adaptiveLayout.reset();
        // 仅在视口或显示设置有变化时重新取景，避免 BestFit 覆盖原来的手动缩放。
        if (refreshView) Coordinate3D::adjustCameraForDisplayMode(width(), height(), false);
        setConfig(axes);
    }
}

void PRPSChart::adjustCameraForDisplayMode(int w, int h, bool reset) {
    if (!m_adaptiveLayout) {
        Coordinate3D::adjustCameraForDisplayMode(w, h, reset);
        return;
    }

    auto& layout = *m_adaptiveLayout;
    auto& camera = viewCamera();
    constexpr float half = PRPSConstants::GL_AXIS_LENGTH / 2.0f;
    const QVector3D center(half, half, half);
    if (!reset) layout.previousViewNeedsUpdate = true;
    if (reset) {
        camera.setPivotPoint(center);
        camera.setOrbitRadius(30.0f);
    }
    const float aspect = w > 0 && h > 0 ? static_cast<float>(w) / h : 1.0f;
    // 按实际视口投影，仅限制取景用的包围盒比例。矮窗将更多留白留给底边刻度。
    const float extraX = std::clamp((1.5f - aspect) * 36.f, 0.f, 23.f);
    const float extraY = std::clamp((310.f - h) * .13f, 0.f, 16.f);
    const float xLimit = std::clamp(1.f - (82.f - extraX) / std::max(w, 1), .54f, .96f);
    const float yLimit = std::clamp(1.f - (56.f - extraY) / std::max(h, 1), .56f, .94f);
    const float ratio = std::max(1.02f, float(detail::boundedPlotAspect(aspect * xLimit / yLimit)));
    layout.verticalShift = std::min(.18f, .86f * extraY / std::max(h, 1));
    if (reset || (camera.getOrbitYaw() == layout.yaw && camera.getOrbitPitch() == layout.pitch)) {
        // 增大俯角以露出底面；窄窗仍保留足够的侧向投影，避免周期轴竖直。
        const float wide = std::sqrt(std::max(1.0f, ratio / 1.8f));
        const float angle = std::max(10.f, 9.f + 7.f * (ratio - 1.3f));
        layout.yaw = 90.0f - angle / wide;
        layout.pitch = 20.0f / wide;
        layout.depth = 1.9f * wide;
        camera.setOrbitYaw(layout.yaw);
        camera.setOrbitPitch(layout.pitch);
        camera.setFov(2.5f / (wide * wide));
        auto reference = camera;
        reference.setPivotPoint(center);
        reference.setOrbitRadius(30.0f);
        layout.initialView = reference.getViewMatrix();
    }
    if (w <= 0 || h <= 0) return;
    camera.setAspectRatio(aspect);
    const auto projection = camera.getProjectionMatrix();
    // 用初始相机的投影基向量解出目标比例对应的相位轴长度。
    constexpr float amplitudeStretch = 1.20f;
    const float depth = layout.depth;
    const auto xAxis = layout.initialView.mapVector({1, 0, 0});
    const auto yAxis = layout.initialView.mapVector({0, amplitudeStretch, 0});
    const auto zAxis = layout.initialView.mapVector({0, 0, depth});
    const float phaseWidth = ratio * (std::abs(yAxis.y()) + std::abs(zAxis.y())) - std::abs(zAxis.x());
    const float projected = std::abs(xAxis.x()) - ratio * std::abs(xAxis.y());
    // 限制初始视角下两条底边的投影长度比，为透视下略长的前沿留出余量。
    const float maxPhase = 5.25f * zAxis.toVector2D().length() / xAxis.toVector2D().length();
    const float phaseStretch = std::clamp(phaseWidth / std::max(0.1f, projected),
                                          1.0f, std::max(1.0f, maxPhase));

    // 以初始视角取景，避免 resize 抵消用户对当前相机的旋转、平移和缩放。
    // 透视除法的分母是 distance - scale * v.z()，八个角都要满足 X/Y 可见范围。
    const float distance = -layout.initialView.map(center).z();
    float required = 0.0f;
    for (float x : {-half, half}) {
        for (float y : {-half, half}) {
            for (float z : {-half, half}) {
                const auto v = layout.initialView.mapVector({x * phaseStretch, y * amplitudeStretch, z * depth});
                const float dx = std::abs(v.x()) * projection(0, 0) / xLimit;
                const float dy = std::abs(v.y()) * projection(1, 1) / yLimit;
                required = std::max(required, v.z() + std::max(dx, dy));
            }
        }
    }
    const float scale = distance / required;
    layout.model.setToIdentity();
    layout.model.translate(center);
    layout.model.scale(phaseStretch * scale, amplitudeStretch * scale, depth * scale);
    layout.model.translate(-center);
}

Coordinate3D::ChartMatrices PRPSChart::chartMatrices() const {
    const auto& current = viewCamera();
    ChartMatrices matrices{viewControls().projectionMatrix(), current.getViewMatrix()};
    if (m_adaptiveLayout) {
        matrices.view *= m_adaptiveLayout->model;
        // 透视投影 w = -z。文字、辅助线、数据和拾取共用同一个偏移。
        matrices.projection(1, 2) -= m_adaptiveLayout->verticalShift;
    }
    return matrices;
}

Coordinate3D::ChartMatrices PRPSChart::eventMatrices(ChartMatrices matrices) const {
    // 实时周期从前沿向后移动，静态序列也从前沿开始。快照顺序及源 ID 不变。
    if (m_adaptiveLayout) {
        matrices.view.translate(0, 0, PRPSConstants::GL_AXIS_LENGTH);
        matrices.view.scale(1, 1, -1);
    }
    return matrices;
}

void PRPSChart::resetData() {
    if (m_dataMode == ChartDataMode::StaticSnapshot) { clearStaticEvents(); return; }
    m_animationTimer.stop();
    m_animationClock.invalidate();
    makeCurrent();
    m_pulseRenderer.reset();
    m_lineGroups.clear();
    m_recycledGroups.clear();
    doneCurrent();
    m_nextRenderSlot = 0;
    m_rangeWindow.clear();
    m_range.reset();
    applyCurrentRange(true);
}

void PRPSChart::setUpdateInterval(int intervalMs) {
    if (intervalMs <= 0) {
        qWarning() << "PRPS 动画更新间隔必须大于 0:" << intervalMs;
        return;
    }
    m_animationTimer.setInterval(intervalMs);
}

void PRPSChart::setPlaybackRate(double rate) {
    if (!std::isfinite(rate) || rate <= 0.0) {
        qWarning() << "PRPS 滚动动画倍率必须为正有限数:" << rate;
        return;
    }
    if (rate == m_playbackRate) return;

    // 先按旧倍率推进到切换时刻；暂停或隐藏时不推进，也不启动动画。
    if (m_animationTimer.isActive()) {
        updatePRPSAnimation();
    }
    m_playbackRate = rate;
}

void PRPSChart::showEvent(QShowEvent* event) {
    Coordinate3D::showEvent(event);
    m_animationVisible = true;
    updateAnimationState();
}

void PRPSChart::hideEvent(QHideEvent* event) {
    m_animationVisible = false;
    m_animationTimer.stop();
    m_animationClock.invalidate();
    Coordinate3D::hideEvent(event);
}

void PRPSChart::updateAnimationState() {
    const bool shouldRun = m_dataMode == ChartDataMode::Realtime && m_animationVisible && isVisible() && !m_paused && !m_lineGroups.empty();
    if (shouldRun && !m_animationTimer.isActive()) {
        // 暂停或隐藏期间不累计动画时间，恢复时从当前画面继续。
        m_animationClock.start();
        m_animationTimer.start();
    } else if (!shouldRun) {
        m_animationTimer.stop();
        m_animationClock.invalidate();
    }
}

void PRPSChart::initializeGLObjects() {
    Coordinate3D::initializeGLObjects();
    m_pulseRenderer.reset();
    m_staticEventsDirty = true;
    m_staticEventsFailed = false;
    for (auto& group : m_lineGroups) group->instanceBufferDirty = true;
    // VAO 依赖创建时的上下文，重新初始化时不能沿用原绘制器。
    m_phaseAmplitudePlaneDrawers.clear();
    syncPhaseAmplitudePlaneDrawers();
}

void PRPSChart::copyReportView(const PRPSChart& source) {
    viewCamera() = source.viewCamera();
    viewControls().setPanOffset(source.viewControls().panOffset());
    if (source.m_adaptiveLayout)
        m_adaptiveLayout = std::make_unique<AdaptiveLayout>(*source.m_adaptiveLayout);
    adjustCameraForDisplayMode(width(), height(), false);
}

Coordinate3D::ChartMatrices PRPSChart::coordinateMatrices(const ChartMatrices& matrices) const {
    auto axes = matrices;
    if (m_adaptiveLayout && config().size > 0.0f && config().size != PRPSConstants::GL_AXIS_LENGTH)
        axes.view.scale(PRPSConstants::GL_AXIS_LENGTH / config().size);
    return axes;
}

void PRPSChart::paintGLObjects() {
    const auto matrices = chartMatrices();
    if (!m_adaptiveLayout) {
        paintCoordinates(matrices);
        paintChartData(matrices);
        return;
    }

    // 后墙左边的幅值刻度可能与前排脉冲重叠，文字最后合成，网格仍留在数据后面。
    const auto axes = coordinateMatrices(matrices);
    paintCoordinateGeometry(axes);
    glDisable(GL_DEPTH_TEST);
    paintChartData(matrices);
    paintCoordinateText(axes, true);
}

void PRPSChart::paintChartData(const ChartMatrices& matrices) {
    const bool drawPlaneLines = renderOptions().referenceLines && hasVisiblePhaseAmplitudePlaneLines();
    if (m_dataMode == ChartDataMode::StaticSnapshot) {
        paintStaticEvents(eventMatrices(matrices));
        if (drawPlaneLines) paintPhaseAmplitudePlaneLines(matrices);
        return;
    }
    if (m_staticEventsDirty) {
        if (m_pulseRenderer) m_pulseRenderer->clearEvents();
        m_staticEventsDirty = false;
    }

    const bool drawPulses = renderOptions().data && !m_lineGroups.empty();
    if (!drawPulses && !drawPlaneLines) {
        return;
    }

    glEnable(GL_BLEND);
    if (m_adaptiveLayout) glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    else glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    if (drawPulses) {
        auto timing = measureRenderStage(RenderStage::Data);
        const int capacity = (m_displayLineCount > 0 && m_displayLineCount < m_phasePoints)
            ? m_displayLineCount : m_phasePoints;
        if (!m_pulseRenderer) m_pulseRenderer = std::make_unique<PRPSRenderer>();
        const bool capacityChanged = capacity != m_pulseRenderer->rowCapacity();
        if (m_pulseRenderer->setRowCapacity(capacity, m_phasePoints)) {
            std::array<float, PRPSRenderer::SlotCount> zPositions{};
            for (auto& group : m_lineGroups) {
                zPositions[group->renderSlot] = group->zPosition;
                if (capacityChanged || group->instanceBufferDirty) {
                    group->instanceBufferDirty = !m_pulseRenderer->uploadRow(group->renderSlot, group->amplitudes);
                }
            }
            const auto range = m_range.display();
            m_pulseRenderer->draw(matrices.projection, matrices.view, zPositions,
                                  m_lineGroups.front()->renderSlot, static_cast<int>(m_lineGroups.size()),
                                  PRPSConstants::GL_AXIS_LENGTH, range.first, range.second,
                                  {m_pulseColorMode == PulseColorMode::Gradient, pulseLineWidth(),
                                   backgroundColor(), QSizeF(size()) * renderPixelRatio()});
        }
    }

    if (drawPlaneLines) {
        auto timing = measureRenderStage(RenderStage::ReferenceLines);
        paintPhaseAmplitudePlaneLines(matrices);
    }

    glLineWidth(1.0f);
    glDisable(GL_BLEND);
}

bool PRPSChart::hasVisiblePhaseAmplitudePlaneLines() const {
    if (m_phaseAmplitudePlaneSpecs.size() != m_phaseAmplitudePlaneDrawers.size()) {
        return false;
    }
    for (const auto& spec : m_phaseAmplitudePlaneSpecs) {
        if (spec.visible) {
            return true;
        }
    }
    return false;
}

void PRPSChart::setPhaseAmplitudePlaneLines(const std::vector<PhaseAmplitudePlaneLine>& lines) {
    m_phaseAmplitudePlaneSpecs = lines;
    // 绘制时按下标更新端点、颜色和线宽。新上下文仍由 initializeGLObjects 全量重建。
    if (m_phaseAmplitudePlaneDrawers.size() != lines.size() && isValid()) {
        makeCurrent();
        syncPhaseAmplitudePlaneDrawers();
        doneCurrent();
    }
    update();
}

void PRPSChart::clearPhaseAmplitudePlaneLines() {
    m_phaseAmplitudePlaneSpecs.clear();
    if (isValid()) {
        makeCurrent();
        syncPhaseAmplitudePlaneDrawers();
        doneCurrent();
    }
    update();
}

void PRPSChart::syncPhaseAmplitudePlaneDrawers() {
    // 端点、颜色和线宽在每次绘制前按当前规格设置，只需增减末尾的绘制器。
    const auto count = m_phaseAmplitudePlaneSpecs.size();
    if (m_phaseAmplitudePlaneDrawers.size() > count) m_phaseAmplitudePlaneDrawers.resize(count);
    for (auto i = m_phaseAmplitudePlaneDrawers.size(); i < count; ++i) {
        const auto& spec = m_phaseAmplitudePlaneSpecs[i];
        auto ln = std::make_unique<Line2D>(
            QVector3D(0.0f, 0.0f, 0.0f),
            QVector3D(PRPSConstants::GL_AXIS_LENGTH, 0.0f, 0.0f),
            spec.color);

        Primitive2DStyle style;
        style.lineWidth = spec.lineWidth;
        ln->setStyle(style);
        ln->initialize();
        m_phaseAmplitudePlaneDrawers.push_back(std::move(ln));
    }
}

void PRPSChart::paintPhaseAmplitudePlaneLines(const ChartMatrices& matrices) {
    if (m_phaseAmplitudePlaneSpecs.size() != m_phaseAmplitudePlaneDrawers.size()) {
        return;
    }

    const float x0 = m_dataMode == ChartDataMode::StaticSnapshot ? 0.0f : mapPhaseToGL(m_phaseMin);
    const float x1 = m_dataMode == ChartDataMode::StaticSnapshot ? PRPSConstants::GL_AXIS_LENGTH : mapPhaseToGL(m_phaseMax);
    const auto [displayMin, displayMax] = getCurrentRange();

    for (size_t i = 0; i < m_phaseAmplitudePlaneSpecs.size(); ++i) {
        const PhaseAmplitudePlaneLine& spec = m_phaseAmplitudePlaneSpecs[i];
        if (!spec.visible || !std::isfinite(spec.amplitudeDbm) ||
            spec.amplitudeDbm < displayMin || spec.amplitudeDbm > displayMax) {
            continue;
        }

        const float y = mapAmplitudeToGL(spec.amplitudeDbm);

        Line2D* ln = m_phaseAmplitudePlaneDrawers[i].get();
        ln->setPoints(QVector3D(x0, y, 0.0f), QVector3D(x1, y, 0.0f));
        ln->setColor(spec.color);
        Primitive2DStyle style;
        style.lineWidth = spec.lineWidth;
        ln->setStyle(style);
        ln->draw(matrices.projection, matrices.view);
    }
}

void PRPSChart::addCycleData(const std::vector<float>& cycleData) {
    if (m_dataMode == ChartDataMode::StaticSnapshot) return;
    if (!m_acceptData) {
        return;
    }
    
    if (cycleData.size() != m_phasePoints) {
        qWarning() << "Invalid cycle data size:" << cycleData.size() << "expected:" << m_phasePoints;
        return;
    }

    if (!m_range.fixed()) {
        m_rangeWindow.append(cycleData);
        applyCurrentRange();
    }
    processCycle(cycleData);
    updateAnimationState();
    if (m_paused) {
        // 允许暂停时接收数据的情况下，也需要显示新增周期。
        update();
    }
}

void PRPSChart::setDisplayLineCount(int count) {
    if (rejectStaticConfiguration("setDisplayLineCount")) return;
    if (m_displayLineCount == count) return;
    m_displayLineCount = count;
    update();
}

void PRPSChart::processCycle(const std::vector<float>& cycleData) {
    std::unique_ptr<LineGroup> newGroup;
    if (m_lineGroups.size() >= PRPSConstants::MAX_LINE_GROUPS) {
        newGroup = std::move(m_lineGroups.front());
        m_lineGroups.pop_front();
    } else if (!m_recycledGroups.empty()) {
        newGroup = std::move(m_recycledGroups.back());
        m_recycledGroups.pop_back();
    } else {
        newGroup = std::make_unique<LineGroup>();
    }

    newGroup->zPosition = PRPSConstants::MAX_Z_POSITION;
    newGroup->isActive = true;
    newGroup->instanceBufferDirty = true;
    newGroup->renderSlot = m_nextRenderSlot;
    m_nextRenderSlot = (m_nextRenderSlot + 1) % PRPSRenderer::SlotCount;
    newGroup->amplitudes = cycleData;
    m_lineGroups.push_back(std::move(newGroup));
}

void PRPSChart::updatePRPSAnimation() {
    recordDiagnosticEvent(DiagnosticEvent::AnimationUpdate);
    if (m_dataMode == ChartDataMode::StaticSnapshot) { updateAnimationState(); return; }
    if (m_paused || !m_animationVisible || !isVisible() || m_lineGroups.empty()) {
        updateAnimationState();
        return;
    }

    const double elapsedSeconds = static_cast<double>(m_animationClock.nsecsElapsed()) / 1000000000.0;
    // 达到整个滚动跨度的位移已足以让所有周期退出，限制转换范围以兼容极大的有限倍率。
    const float displacement = static_cast<float>(std::min(
        static_cast<double>(PRPSConstants::MAX_Z_POSITION - PRPSConstants::MIN_Z_POSITION),
        m_prpsScrollSpeed * elapsedSeconds * m_playbackRate));
    m_animationClock.start();
    bool needCleanup = false;

    for (auto& group : m_lineGroups) {
        group->zPosition -= displacement;

        if (group->zPosition <= PRPSConstants::MIN_Z_POSITION) {
            group->isActive = false;
            needCleanup     = true;
        }
    }

    if (needCleanup) {
        cleanupInactiveGroups();
    }
    // 即使停止送入，历史周期退出后也按同一时间滞回规则更新量程。
    if (!m_range.fixed()) applyCurrentRange();

    updateAnimationState();
    update();
}

void PRPSChart::cleanupInactiveGroups() {
    for (auto it = m_lineGroups.begin(); it != m_lineGroups.end();) {
        if (!(*it)->isActive) {
            m_rangeWindow.removeOldest();
            // 保留 CPU 数据容量供下一个周期复用，GPU 槽由环形批量渲染器管理。
            m_recycledGroups.push_back(std::move(*it));
            it = m_lineGroups.erase(it);
        } else {
            ++it;
        }
    }
}

// ==================== 量程设置 API 实现 ====================

void PRPSChart::setFixedRange(float min, float max) {
    if (rejectStaticConfiguration("setFixedRange")) return;
    if (!m_range.setFixed(min, max)) {
        qWarning() << "PRPS 量程端点必须为有限数值";
        return;
    }
    applyCurrentRange(true);
}

void PRPSChart::setAutoRange(const DynamicRange::DynamicRangeConfig& config) {
    if (rejectStaticConfiguration("setAutoRange")) return;
    if (m_range.fixed()) restoreRangeWindow();
    m_range.setAuto(config);
    applyCurrentRange(true);
}

void PRPSChart::setAdaptiveRange(float initialMin, float initialMax, const DynamicRange::DynamicRangeConfig& config) {
    if (rejectStaticConfiguration("setAdaptiveRange")) return;
    const bool restore = m_range.fixed();
    if (!m_range.setAdaptive(initialMin, initialMax, config)) {
        qWarning() << "PRPS 初始量程端点必须为有限数值";
        return;
    }
    if (restore) restoreRangeWindow();
    applyCurrentRange(true);
}

// ==================== 量程查询 API 实现 ====================

std::pair<float, float> PRPSChart::getCurrentRange() const {
    if (m_dataMode == ChartDataMode::StaticSnapshot) return {static_cast<float>(m_staticAmplitudeAxis.minimum), static_cast<float>(m_staticAmplitudeAxis.maximum)};
    return m_range.display();
}

std::pair<float, float> PRPSChart::getConfiguredRange() const {
    if (m_dataMode == ChartDataMode::StaticSnapshot) return getCurrentRange();
    return m_range.configured();
}

// ==================== 运行时调整 API 实现 ====================

void PRPSChart::updateAutoRangeConfig(const DynamicRange::DynamicRangeConfig& config) {
    if (rejectStaticConfiguration("updateAutoRangeConfig")) return;
    if (m_range.updateConfig(config)) applyCurrentRange(true);
}

void PRPSChart::switchToFixedRange(float min, float max) {
    setFixedRange(min, max);
}

void PRPSChart::switchToAutoRange() {
    setAutoRange(m_range.config());
}

// ==================== 硬限制 API 实现 ====================

void PRPSChart::setHardLimits(float min, float max, bool enabled) {
    if (rejectStaticConfiguration("setHardLimits")) return;
    m_range.setHardLimits(min, max, enabled);
    if (!m_range.fixed()) applyCurrentRange(true);
}

std::pair<float, float> PRPSChart::getHardLimits() const {
    return m_range.hardLimits();
}

void PRPSChart::enableHardLimits(bool enabled) {
    if (rejectStaticConfiguration("enableHardLimits")) return;
    m_range.enableHardLimits(enabled);
    if (!m_range.fixed()) applyCurrentRange(true);
}

bool PRPSChart::isHardLimitsEnabled() const {
    return m_range.hardLimitsEnabled();
}

// ==================== 私有方法实现 ====================

void PRPSChart::applyCurrentRange(bool forceTicks) {
    const bool changed = m_range.refresh(m_rangeWindow);
    if (!changed && !forceTicks) return;
    const auto range = m_range.display();
    setTicksRange('y', range.first, range.second, m_range.tickStep());
    if (changed) emit rangeChanged(range.first, range.second);
}

void PRPSChart::setPhaseRange(float min, float max) {
    if (rejectStaticConfiguration("setPhaseRange")) return;
    if (!CyclePhase::validRange(min, max)) {
        qWarning() << "PRPS 相位范围必须为有限数值且下限小于上限";
        return;
    }
    if (min == m_phaseMin && max == m_phaseMax) return;
    m_phaseMin = min;
    m_phaseMax = max;
    setTicksRange('x', min, max, CyclePhase::tickStep(min, max));
}

void PRPSChart::setPhasePoint(int phasePoint) {
    if (rejectStaticConfiguration("setPhasePoint")) return;
    if (phasePoint <= 0) {
        qWarning() << "PRPS 相位采样点数必须大于 0:" << phasePoint;
        return;
    }
    if (phasePoint == m_phasePoints) {
        return;
    }
    m_phasePoints = phasePoint;
    resetData();
}

float PRPSChart::mapPhaseToGL(double phase) const {
    if (m_dataMode == ChartDataMode::StaticSnapshot) return static_cast<float>((phase - m_staticPhaseAxis.minimum) /
        (m_staticPhaseAxis.maximum - m_staticPhaseAxis.minimum) * PRPSConstants::GL_AXIS_LENGTH);
    return CyclePhase::toPosition(phase, m_phaseMin, m_phaseMax, PRPSConstants::GL_AXIS_LENGTH);
}

float PRPSChart::mapAmplitudeToGL(float amplitude) const {
    if (m_dataMode == ChartDataMode::StaticSnapshot) return static_cast<float>(std::clamp(
        (amplitude - m_staticAmplitudeAxis.minimum) / (m_staticAmplitudeAxis.maximum - m_staticAmplitudeAxis.minimum), 0.0, 1.0) * PRPSConstants::GL_AXIS_LENGTH);
    const auto [displayMin, displayMax] = getCurrentRange();

    if (amplitude < displayMin) {
        return 0.0f;
    }
    if (amplitude > displayMax) {
        return PRPSConstants::GL_AXIS_LENGTH;
    }

    return static_cast<float>((static_cast<double>(amplitude) - displayMin) /
        (static_cast<double>(displayMax) - displayMin) * PRPSConstants::GL_AXIS_LENGTH);
}

float PRPSChart::mapGLToPhase(float glX) const {
    return CyclePhase::fromPosition(glX, m_phaseMin, m_phaseMax, PRPSConstants::GL_AXIS_LENGTH);
}

float PRPSChart::mapGLToAmplitude(float glY) const {
    const auto [displayMin, displayMax] = getCurrentRange();
    return static_cast<float>(glY / PRPSConstants::GL_AXIS_LENGTH *
        (static_cast<double>(displayMax) - displayMin) + displayMin);
}

void PRPSChart::restoreRangeWindow() {
    // 固定量程不扫描每个周期。切回动态量程时仅重建仍在滚动窗口内的极值。
    m_rangeWindow.clear();
    for (const auto& group : m_lineGroups) m_rangeWindow.append(group->amplitudes);
}

void PRPSChart::pause(bool blockNewData) {
    m_paused = true;
    m_acceptData = !blockNewData;
    updateAnimationState();
}

void PRPSChart::resume() {
    m_paused = false;
    m_acceptData = true;
    updateAnimationState();
}

void PRPSChart::togglePause() {
    if (m_paused) {
        resume();
    } else {
        pause();
    }
}

bool PRPSChart::rejectStaticConfiguration(const char* method) const {
    if (m_dataMode != ChartDataMode::StaticSnapshot) return false;
    qWarning() << method << "静态坐标由快照定义，请准备并提交新快照或先切回实时模式";
    return true;
}

bool PRPSChart::setStaticEvents(PRPSEventSnapshot::Ptr snapshot) {
    if (QThread::currentThread() != thread() || !snapshot) {
        qWarning() << "静态 PRPS 需在所属线程提交有效快照";
        return false;
    }
    recordDiagnosticEvent(DiagnosticEvent::StaticSubmission);
    if (m_dataMode == ChartDataMode::Realtime) {
        if (m_animationTimer.isActive()) updatePRPSAnimation();
        m_realtimeCoordinateConfig = config();
    }
    const auto previousRange = getCurrentRange();
    const bool sourceChanged = snapshot != m_staticEvents;
    m_staticEvents = std::move(snapshot);
    m_staticPickCandidate = false;
    m_dataMode = ChartDataMode::StaticSnapshot;
    updateAnimationState();
    const auto& d = m_staticEvents->data();
    m_staticPhaseAxis = d.phase;
    m_staticAmplitudeAxis = d.amplitude;
    auto axes = config();
    axes.size = PRPSConstants::GL_AXIS_LENGTH;
    axes.names.enabled = axes.ticks.enabled = true;
    axes.axis.enabled = axes.axis.z.visible = true;
    OfflineView::configureAxis(axes.ticks.x, axes.names.x, d.phase);
    OfflineView::configureAxis(axes.ticks.y, axes.names.y, d.amplitude);
    OfflineView::configureAxis(axes.ticks.z, axes.names.z, d.sequence);
    setConfig(axes);
    // 同一不可变快照可复用已上传的实例。保留待上传状态，上传或绘制失败后允许重试。
    m_staticEventsDirty = m_staticEventsDirty || sourceChanged || m_staticEventsFailed;
    m_staticEventsFailed = false;
    m_staticEmptyLabel->setText(QStringLiteral("暂无事件数据"));
    m_staticEmptyLabel->setVisible(m_staticEvents->empty());
    layoutStaticOverlay();
    update();
    const auto range = getCurrentRange();
    if (previousRange != range) emit rangeChanged(range.first, range.second);
    return true;
}

void PRPSChart::clearStaticEvents() {
    if (QThread::currentThread() != thread() || m_dataMode != ChartDataMode::StaticSnapshot) return;
    m_staticPickCandidate = false;
    m_staticEvents.reset();
    m_staticEventsDirty = true;
    m_staticEventsFailed = false;
    m_staticEmptyLabel->setText(QStringLiteral("暂无事件数据"));
    m_staticEmptyLabel->show();
    layoutStaticOverlay();
    update();
}

void PRPSChart::useRealtimeData() {
    if (QThread::currentThread() != thread() || m_dataMode == ChartDataMode::Realtime) return;
    m_staticPickCandidate = false;
    const auto previousRange = getCurrentRange();
    m_dataMode = ChartDataMode::Realtime;
    m_staticEvents.reset();
    m_staticEventsDirty = true;
    m_staticEmptyLabel->hide();
    if (m_realtimeCoordinateConfig) setConfig(*m_realtimeCoordinateConfig);
    m_realtimeCoordinateConfig.reset();
    updateAnimationState();
    update();
    const auto range = getCurrentRange();
    if (previousRange != range) emit rangeChanged(range.first, range.second);
}

void PRPSChart::paintStaticEvents(const ChartMatrices& matrices) {
    if (!m_staticEvents || m_staticEvents->empty()) {
        if (m_pulseRenderer) m_pulseRenderer->clearEvents();
        return;
    }
    if (!renderOptions().data || m_staticEventsFailed) return;
    auto timing = measureRenderStage(RenderStage::Data);
    if (!m_pulseRenderer) m_pulseRenderer = std::make_unique<PRPSRenderer>();
    if (m_staticEventsDirty) {
        m_staticEventsDirty = false;
        recordDiagnosticEvent(DiagnosticEvent::StaticUpload);
        if (!m_pulseRenderer->uploadEvents(*m_staticEvents)) {
            m_staticEventsFailed = true;
            qWarning() << "静态 PRPS 缓冲上传失败，CPU 快照仍完整保留";
            m_staticEmptyLabel->setText(QStringLiteral("事件绘制失败，完整数据仍已保留"));
            m_staticEmptyLabel->show();
            layoutStaticOverlay();
            return;
        }
    }
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    if (m_adaptiveLayout) glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    else glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (!m_pulseRenderer->drawEvents(matrices.projection, matrices.view, PRPSConstants::GL_AXIS_LENGTH,
                                     {m_pulseColorMode == PulseColorMode::Gradient, pulseLineWidth(),
                                      backgroundColor(), QSizeF(size()) * renderPixelRatio()})) {
        m_staticEventsFailed = true;
        qWarning() << "静态 PRPS 绘制失败，CPU 快照仍完整保留";
        m_staticEmptyLabel->setText(QStringLiteral("事件绘制失败，完整数据仍已保留"));
        m_staticEmptyLabel->show();
        layoutStaticOverlay();
    }
    glLineWidth(1.0f);
}

// 所有静态线段都在 [0,size]³ 内。仅当八个角点严格位于同一个容差平面外侧时排除。
static bool outsideEventCube(const QMatrix4x4& matrix, const QPointF& pos, double tolerance,
                             int width, int height) {
    if (width <= 0 || height <= 0 || tolerance >= std::min(width, height) ||
        !std::isfinite(pos.x()) || !std::isfinite(pos.y())) return false;
    constexpr float size = PRPSConstants::GL_AXIS_LENGTH;
    double scale = 1.0;
    for (int i = 0; i < 16; ++i) {
        const double v = matrix.constData()[i];
        if (!std::isfinite(v)) return false;
        scale += std::abs(v) * size;
    }
    if (scale > std::numeric_limits<float>::max() / 16) return false;
    // 使用原矩阵绝对值之和估算变换、线段裁剪和透视除法的舍入裕量，避免消去误差。
    const double guard = 64 * std::numeric_limits<float>::epsilon() * scale;
    const double left = 2 * (pos.x() - tolerance) / width - 1;
    const double right = 2 * (pos.x() + tolerance) / width - 1;
    const double bottom = 1 - 2 * (pos.y() + tolerance) / height;
    const double top = 1 - 2 * (pos.y() - tolerance) / height;
    bool before = true, after = true, below = true, above = true;
    for (float x : {0.f, size}) for (float y : {0.f, size}) for (float z : {0.f, size}) {
        const auto clip = matrix * QVector4D(x, y, z, 1.f);
        const double w = clip.w();
        if (w <= guard || w + clip.z() <= guard) return false;
        before &= clip.x() < left * w - guard;
        after  &= clip.x() > right * w + guard;
        below  &= clip.y() < bottom * w - guard;
        above  &= clip.y() > top * w + guard;
        if (!before && !after && !below && !above) return false;
    }
    return true;
}

std::optional<StaticEventHit> PRPSChart::pickStaticEvent(const QPointF& pos, double tolerance) const {
    if (m_dataMode != ChartDataMode::StaticSnapshot || !m_staticEvents || m_staticEventsFailed ||
        !renderOptions().data || !std::isfinite(tolerance) || tolerance < 0.0 || !rect().contains(pos.toPoint())) return {};
    const auto matrices = eventMatrices(chartMatrices());
    const QMatrix4x4 matrix = matrices.projection * matrices.view;
    const auto& offsets = m_staticEvents->m_cellOffsets;
    const auto rowX = matrix.row(0), rowY = matrix.row(1), rowW = matrix.row(3);
    const float cx = float(2 * pos.x() / width() - 1), cy = float(1 - 2 * pos.y() / height());
    constexpr float size = PRPSConstants::GL_AXIS_LENGTH;
    // 齐次像素平面上，任一脉冲从底到顶的方向都平行于 (u.y, v.y)。
    // 对法线做一次点积即可得到距离下界，无须对每条远处脉冲做裁剪与透视除法。
    const auto u = (rowX - cx * rowW) * (width() * 0.5f);
    const auto v = (rowY - cy * rowW) * (height() * 0.5f);
    const auto normal = QVector2D(v.y(), -u.y()).normalized();
    const auto line = normal.x() * u + normal.y() * v;
    const float maxW = rowW.w() + size * (std::max(0.0f, rowW.x()) +
                       std::max(0.0f, rowW.y()) + std::max(0.0f, rowW.z()));
    const float margin = 32 * std::numeric_limits<float>::epsilon() * (1 + size * (u.length() + v.length()));
    double limit = maxW * tolerance + margin;
    double bestDistance = tolerance * tolerance;
    double bestDepth = std::numeric_limits<double>::infinity();
    std::optional<StaticEventHit> result;
    if (m_staticEvents->m_instances.size() >= 256 &&
        outsideEventCube(matrix, pos, tolerance, width(), height())) return {};
    const auto& instances = m_staticEvents->m_instances;
    const auto test = [&](std::size_t i) {
        const auto& instance = instances[i];
        const float x = instance.phaseHeight[0] * PRPSConstants::GL_AXIS_LENGTH;
        const float y = instance.phaseHeight[1] * PRPSConstants::GL_AXIS_LENGTH;
        const float z = instance.sequence * PRPSConstants::GL_AXIS_LENGTH;
        if (!offsets.empty() && std::abs(line.x() * x + line.z() * z + line.w()) > limit) return;
        QVector4D a = matrix * QVector4D(x, 0.0f, z, 1.0f);
        QVector4D b = matrix * QVector4D(x, y, z, 1.0f);
        // 与 GPU 一样先裁剪线段，避免相机背后或近裁面之外的事件误命中。
        double low = 0.0, high = 1.0;
        for (int axis = 0; axis < 3 && low <= high; ++axis) {
            for (int sign : {-1, 1}) {
                const double start = a.w() + sign * a[axis];
                const double end = b.w() + sign * b[axis];
                if (start < 0.0 && end < 0.0) { low = 1.0; high = 0.0; break; }
                if (start < 0.0) low = std::max(low, start / (start - end));
                else if (end < 0.0) high = std::min(high, start / (start - end));
            }
        }
        if (low > high) return;
        const auto delta = b - a;
        b = a + delta * static_cast<float>(high);
        a += delta * static_cast<float>(low);
        if (a.w() <= 1e-8f || b.w() <= 1e-8f) return;
        a /= a.w(); b /= b.w();
        const QPointF start((a.x() + 1.0) * width() / 2.0, (1.0 - a.y()) * height() / 2.0);
        const QPointF end((b.x() + 1.0) * width() / 2.0, (1.0 - b.y()) * height() / 2.0);
        const auto segment = end - start;
        const double length = QPointF::dotProduct(segment, segment);
        const double t = length > 0.0 ? std::clamp(QPointF::dotProduct(pos - start, segment) / length, 0.0, 1.0) : 0.0;
        const auto difference = pos - (start + segment * t);
        const double distance = QPointF::dotProduct(difference, difference);
        const double depth = a.z() + t * (b.z() - a.z());
        if (distance < bestDistance || (distance == bestDistance &&
            (depth < bestDepth || (depth == bestDepth && result && i < result->index)))) {
            bestDistance = distance;
            bestDepth = depth;
            limit = maxW * std::sqrt(bestDistance) + margin;
            result = m_staticEvents->event(i);
        }
    };
    if (offsets.empty() || tolerance >= std::max(width(), height())) {
        for (std::size_t i = 0; i < instances.size(); ++i) test(i);
        return result;
    }

    // 在齐次裁剪空间将鼠标容差矩形变成四个半空间。只有整个柱体在某个平面
    // 外侧时才排除这一格，因此跨近裁面、旋转和透视缩放仍走上面的精确线段测试。
    constexpr auto side = PRPSEventSnapshot::PickGrid;
    const float dx = float(2 * tolerance / width()), dy = float(2 * tolerance / height());
    const auto support = [=](QVector4D plane) {
        const float u = plane.x() * size / side, v = plane.z() * size / side;
        const float bias = plane.w() + std::max(0.0f, plane.y() * size) + std::max(0.0f, u) + std::max(0.0f, v);
        const float guard = 32 * std::numeric_limits<float>::epsilon() * (1 + plane.length() * size);
        return QVector3D(u, v, bias + guard);
    };
    const QVector3D planes[] = {support(rowX - rowW * (cx - dx)), support(rowW * (cx + dx) - rowX),
                                support(rowY - rowW * (cy - dy)), support(rowW * (cy + dy) - rowY)};
    for (unsigned cell = 0; cell < side * side; ++cell) {
        if (offsets[cell] == offsets[cell + 1]) continue;
        const QVector3D origin(cell % side, cell / side, 1);
        if (std::any_of(std::begin(planes), std::end(planes), [&](const QVector3D& plane) {
                return QVector3D::dotProduct(plane, origin) < 0;
            })) continue;
        for (auto j = offsets[cell]; j < offsets[cell + 1]; ++j) test(m_staticEvents->m_eventIndices[j]);
    }
    return result;
}

void PRPSChart::mousePressEvent(QMouseEvent* event) {
    m_staticPressPosition = event->pos();
    m_staticPickCandidate = m_dataMode == ChartDataMode::StaticSnapshot && event->button() == Qt::LeftButton;
    Coordinate3D::mousePressEvent(event);
}

void PRPSChart::mouseMoveEvent(QMouseEvent* event) {
    if ((QPointF(event->pos()) - m_staticPressPosition).manhattanLength() >= QApplication::startDragDistance())
        m_staticPickCandidate = false;
    Coordinate3D::mouseMoveEvent(event);
}

void PRPSChart::mouseReleaseEvent(QMouseEvent* event) {
    Coordinate3D::mouseReleaseEvent(event);
    const bool canPick = m_staticPickCandidate;
    m_staticPickCandidate = false;
    if (canPick && m_dataMode == ChartDataMode::StaticSnapshot && event->button() == Qt::LeftButton &&
        (QPointF(event->pos()) - m_staticPressPosition).manhattanLength() < QApplication::startDragDistance()) {
        // 线宽按物理像素设置，鼠标坐标和拾取半径使用逻辑像素。
        const auto hit = pickStaticEvent(event->pos(), std::max(6.0, pulseLineWidth() * 0.5 / devicePixelRatioF()));
        if (hit) emit staticEventSelected(static_cast<quint64>(hit->event.sourceEventId), static_cast<quint64>(hit->index));
    }
}

void PRPSChart::layoutStaticOverlay() {
    OfflineView::centerStatusLabel(m_staticEmptyLabel, size());
}

void PRPSChart::resizeEvent(QResizeEvent* event) {
    Coordinate3D::resizeEvent(event);
    layoutStaticOverlay();
}
} // namespace ProGraphics

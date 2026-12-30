#pragma once

#include "prographics/utils/dynamic_range.h"

namespace ProGraphics::detail {

// 两种图表保留各自公开的 RangeMode 类型和周期存储，复用同一套实时量程规则。
template<class Mode>
class AmplitudeRange {
public:
    using Range = LinearScale::Range;
    using Config = DynamicRange::DynamicRangeConfig;

    Mode mode() const { return m_mode; }
    bool fixed() const { return m_mode == Mode::Fixed; }
    Range display() const { return m_display; }
    Range configured() const { return m_configured; }
    Config config() const { return m_dynamic.getConfig(); }

    bool setFixed(float min, float max) {
        Range range;
        if (!LinearScale::normalize(min, max, range, 0.0)) return false;
        m_mode = Mode::Fixed;
        m_configured = range;
        return true;
    }

    void setAuto(const Config& config) {
        setDynamic(Mode::Auto, m_display, config);
    }

    bool setAdaptive(float min, float max, const Config& config) {
        Range range;
        if (!LinearScale::normalize(min, max, range, 0.0)) return false;
        setDynamic(Mode::Adaptive, range, config);
        return true;
    }

    void reset() { m_dynamic.reset(); }

    bool updateConfig(const Config& config) {
        if (fixed()) return false;
        m_dynamic.setConfig(config);
        return true;
    }

    void setHardLimits(float min, float max, bool enabled) { m_dynamic.setHardLimits(min, max, enabled); }
    Range hardLimits() const { return m_dynamic.getHardLimits(); }
    void enableHardLimits(bool enabled) { m_dynamic.enableHardLimits(enabled); }
    bool hardLimitsEnabled() const { return m_dynamic.isHardLimitsEnabled(); }

    // 先拟合保留窗口，再一次性提交显示范围。窗口为空时仍要应用新配置或重置值。
    bool refresh(const RangeWindow& window) {
        Range bounds;
        if (!fixed() && window.bounds(bounds))
            m_dynamic.updateBounds(bounds.first, bounds.second);
        const Range next = fixed() ? m_configured : m_dynamic.getDisplayRange();
        if (next == m_display) return false;
        m_display = next;
        return true;
    }

    float tickStep() const {
        const int count = config().targetTickCount;
        const double span = LinearScale::span(m_display);
        const double step = fixed() ? LinearScale::ceilingTickStep(span, count)
                                    : LinearScale::tickStep(span, count);
        return static_cast<float>(std::clamp(step,
            static_cast<double>(std::numeric_limits<float>::denorm_min()),
            static_cast<double>(std::numeric_limits<float>::max())));
    }

    // 只调整由固定量程生成的默认刻度，保留调用方指定的范围和步长。
    double layoutStep(double lo, double hi, double step) const {
        if (fixed() && lo == m_display.first && hi == m_display.second && step == tickStep())
            return LinearScale::tickStep(hi - lo, 8);
        return step;
    }

private:
    void setDynamic(Mode mode, Range initial, const Config& config) {
        m_mode = mode;
        m_configured = initial;
        m_dynamic.setConfig(config);
        m_dynamic.setInitialRange(initial.first, initial.second);
        m_dynamic.setUseInitialRange(mode == Mode::Adaptive);
    }

    Mode m_mode = Mode::Fixed;
    Range m_configured{-75.f, -30.f};
    Range m_display = m_configured;
    DynamicRange m_dynamic{m_configured.first, m_configured.second};
};

} // namespace ProGraphics::detail

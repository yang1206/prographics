#pragma once

#include "prographics/charts/offline_data.h"
#include <algorithm>
#include <cmath>
#include <random>

namespace ProGraphics::Demo {
// 确定性合成信号。刻度、相位分布和源 ID 在调整视口或切换布局时均不变化。
inline PRPSEventSequenceData cycleExample() {
    constexpr unsigned cycles = 50, samples = 720;
    PRPSEventSequenceData result;
    result.sequence = {0, cycles, QStringLiteral("周期"), QStringLiteral("Cycle")};
    result.events.reserve(cycles * samples);
    std::mt19937 engine(7325);
    auto unit = [&] { return (engine() >> 8) / 16777216.0; };
    for (unsigned cycle = 0; cycle < cycles; ++cycle) {
        for (unsigned i = 0; i < samples; ++i) {
            const double phase = i * 360.0 / samples;
            const double distance = std::min(std::abs(phase - 78), std::abs(phase - 249));
            const double envelope = std::exp(-distance * distance / 420.0);
            const double noise = 0.18 + 0.24 * unit() + 3.0 * std::pow(unit(), 95);
            const double peak = envelope * (1.0 + 64.0 * std::pow(unit(), 12));
            result.events.push_back({phase, -70.0 + noise + peak, double(cycle), 10000 + cycle * samples + i});
        }
    }
    return result;
}
} // namespace ProGraphics::Demo

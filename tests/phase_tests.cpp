#include "charts/cycle_phase_p.h"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <utility>

namespace Phase = ProGraphics::CyclePhase;

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "line " << __LINE__ << ": " << #expression << '\n'; std::exit(1); \
} } while (false)

static bool near(double a, double b, double tolerance = 1e-6) {
    return std::abs(a - b) < tolerance;
}

using Peak = std::pair<std::size_t, float>;

static std::vector<Peak> peaks(const std::vector<float>& data, int count) {
    std::vector<Peak> result;
    Phase::forEachPeak(data, count, [&](std::size_t index, float amplitude) {
        result.emplace_back(index, amplitude);
    });
    return result;
}

static void cycleEndpoints() {
    // 四个采样点不同时包含 0 和 360；非零起点、负起点使用同一规则。
    for (const float min : {0.0f, 90.0f, -180.0f}) {
        const float max = min + 360.0f;
        for (std::size_t i = 0; i < 4; ++i) {
            const double phase = Phase::samplePhase(i, 4, min, max);
            CHECK(near(phase, min + i * 90.0));
            CHECK(near(Phase::toPosition(phase, min, max, 5), i * 1.25));
            CHECK(near(Phase::toPosition(phase, min, max, 6), i * 1.5));
        }
        CHECK(Phase::samplePhase(0, 1, min, max) == min);
        CHECK(near(Phase::samplePhase(199, 200, min, max), min + 358.2));
        CHECK(Phase::samplePhase(199, 200, min, max) < max);
        CHECK(Phase::toPosition(min, min, max, 6) == 0);
        CHECK(Phase::toPosition(max, min, max, 6) == 6);
        CHECK(Phase::fromPosition(0, min, max, 6) == min);
        CHECK(Phase::fromPosition(6, min, max, 6) == max);
        CHECK(Phase::tickStep(min, max) == 90);
    }
    CHECK(near(Phase::samplePhase(3, 4, 20, 100), 80));
    CHECK(Phase::tickStep(20, 100) == 20);

    const float limit = std::numeric_limits<float>::max();
    CHECK(near(Phase::samplePhase(1, 2, -limit, limit), 0));
    CHECK(Phase::toPosition(0, -limit, limit, 6) == 3);
    CHECK(Phase::fromPosition(3, -limit, limit, 6) == 0);
    CHECK(std::isfinite(Phase::tickStep(-limit, limit)));
    const float tiny = std::numeric_limits<float>::denorm_min();
    CHECK(Phase::tickStep(0, tiny) > 0);

    CHECK(Phase::validRange(-180, 180));
    CHECK(!Phase::validRange(90, 90));
    CHECK(!Phase::validRange(360, 0));
    CHECK(!Phase::validRange(0, std::numeric_limits<float>::infinity()));
    CHECK(!Phase::validRange(std::numeric_limits<float>::quiet_NaN(), 360));
}

static void exactPhasePositions() {
    constexpr float limit = 1048576.0f;
    CHECK(!Phase::exactSampleFractions(0, 0, 360));
    CHECK(!Phase::exactSampleFractions(1000, 0, 360));
    CHECK(!Phase::exactSampleFractions(1024, .5f, 360));
    CHECK(!Phase::exactSampleFractions(1024, 0, limit + 1));
    CHECK(!Phase::exactSampleFractions(1024, -limit - 1, 0));
    CHECK(!Phase::exactSampleFractions(1024, 1, 1));
    for (const auto [low, high] : std::vector<std::pair<float, float>>{
             {0, 360}, {-180, 180}, {10, 370}, {-0.f, 1}, {-1, -0.f},
             {-limit, limit}, {limit - 1, limit}, {-limit, -limit + 1}}) {
        for (int n : {1, 2, 4096, 524288, 1 << 30}) {
            CHECK(Phase::exactSampleFractions(n, low, high));
            const auto check = [&](int i) {
                const double phase = Phase::samplePhase(i, n, low, high);
                const float x = Phase::toPosition(phase, low, high, 6);
                CHECK(x == static_cast<float>(6.0 * i / n));
                CHECK(!std::signbit(x));
            };
            for (int i = 0; i < n; i += (n > 524288 ? 65536 : 1)) check(i);
            check(n - 1);
        }
    }
}

static void peakLocations() {
    // 不能整除的 7 个点分为 3 桶：[0,2)、[2,4)、[4,7)。
    const std::vector<float> data{-70, -40, -30, -60, -75, -65, -20};
    const std::vector<Peak> expected{{1, -40}, {2, -30}, {6, -20}};
    CHECK(peaks(data, 3) == expected);
    for (const auto& [index, amplitude] : expected) {
        CHECK(amplitude == data[index]);
        const double phase = Phase::samplePhase(index, data.size(), 90, 450);
        CHECK(near(phase, 90.0 + index * 360.0 / 7));
    }

    // 首尾峰值保留其真实采样位置；相等峰值采用最早有效点。
    CHECK((peaks({10, 0, 0, 20}, 2) == std::vector<Peak>{{0, 10}, {3, 20}}));
    CHECK((peaks({5, 5, 9, 9}, 2) == std::vector<Peak>{{0, 5}, {2, 9}}));
    CHECK((peaks({-30}, 50) == std::vector<Peak>{{0, -30}}));
    CHECK(peaks({}, 50).empty());

    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    CHECK((peaks({nan, -40, inf, -20}, 2) == std::vector<Peak>{{1, -40}, {3, -20}}));
    CHECK((peaks({nan, inf, -20, -30}, 2) == std::vector<Peak>{{2, -20}}));
    CHECK(peaks({nan, inf, -inf}, 1).empty());
    CHECK((peaks({nan, -40, inf, -20}, 0) == std::vector<Peak>{{1, -40}, {3, -20}}));
}

static void bucketPeaksMatchScalarScan() {
    const auto inf = std::numeric_limits<float>::infinity();
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    const auto tiny = std::numeric_limits<float>::denorm_min();
    const auto limit = std::numeric_limits<float>::max();
    const float values[] = {nan, inf, -inf, -limit, -tiny, -0.0f, 0.0f, tiny, limit, limit, -20, -20};
    for (const int n : {15, 16, 17, 18, 19, 31, 32, 33, 257, 4099}) {
        std::vector<float> data(n, nan);
        CHECK(peaks(data, 1).empty());
        for (int i = 0; i < n; ++i) data[i] = values[(i * 7 + i / 13) % 12];
        for (const int count : {1, 2, 3, 7, 13, 15}) {
            std::vector<Peak> expected;
            for (int b = 0; b < count; ++b) {
                const int end = (b + 1) * n / count;
                int peak = end;
                for (int i = b * n / count; i < end; ++i)
                    if (std::isfinite(data[i]) && (peak == end || data[i] > data[peak])) peak = i;
                if (peak != end) expected.emplace_back(peak, data[peak]);
            }
            CHECK(peaks(data, count) == expected);
        }
    }
    std::vector<float> zeros(35, -1);
    zeros[3] = -0.0f;
    zeros[4] = zeros[34] = 0.0f;
    const auto selected = peaks(zeros, 1);
    CHECK(selected.size() == 1 && selected[0].first == 3 && std::signbit(selected[0].second));
    if (std::numeric_limits<float>::has_signaling_NaN) {
        std::vector<float> mixed(32, std::numeric_limits<float>::signaling_NaN());
        mixed[15] = mixed[16] = -2.0f;
        CHECK((peaks(mixed, 1) == std::vector<Peak>{{15, -2.0f}}));
    }
}

static void resolutionDoesNotShiftPeaks() {
    // 改变降采样数量后，任意位置的孤立峰仍保持原下标，不能移动到桶中心。
    for (const int count : {1, 2, 7, 200, 257}) {
        std::vector<float> data(static_cast<std::size_t>(count), -70.0f);
        for (int i = 0; i < count; ++i) {
            data[i] = -20;
            for (const int lines : {-1, 0, 1, 3, 50, count, count + 1}) {
                const auto selected = peaks(data, lines);
                bool found = false;
                for (const auto& [index, amplitude] : selected) {
                    if (amplitude == -20) {
                        CHECK(index == static_cast<std::size_t>(i));
                        found = true;
                    }
                }
                CHECK(found);
            }
            data[i] = -70;
        }
    }
}

int main() {
    cycleEndpoints();
    exactPhasePositions();
    peakLocations();
    bucketPeaksMatchScalarScan();
    resolutionDoesNotShiftPeaks();
    std::cout << "Phase regression checks passed\n";
}

#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>
#if (defined(_M_X64) && !defined(_M_ARM64EC)) || (defined(__x86_64__) && defined(__SSE2__))
#include <emmintrin.h>
#endif

namespace ProGraphics::CyclePhase {

inline bool validRange(float min, float max) {
    return std::isfinite(min) && std::isfinite(max) && min < max;
}

// N 为 2 的幂，整数端点绝对值不超过 2^20 时，samplePhase 及减去下界的
// 中间结果均为分母 N、分子绝对值不超过 2^51 的二进制分数，double 可精确表示。
// 因此 toPosition 除以跨度后总是同一 i/N，首点也总是 +0。
inline bool exactSampleFractions(int count, float min, float max) {
    constexpr float limit = 1048576.0f;
    return count > 0 && count <= (1 << 30) && (count & (count - 1)) == 0 &&
           min < max && min >= -limit && max <= limit &&
           std::trunc(min) == min && std::trunc(max) == max;
}

// 周期采样采用 [min, max)，末点不重复下一周期的起点。调用方保证 count > 0。
inline double samplePhase(std::size_t index, std::size_t count, float min, float max) {
    return static_cast<double>(min) +
        (static_cast<double>(max) - min) * (static_cast<double>(index) / count);
}

inline float toPosition(double phase, float min, float max, float axisLength) {
    return static_cast<float>((phase - min) / (static_cast<double>(max) - min) * axisLength);
}

inline float fromPosition(float position, float min, float max, float axisLength) {
    return static_cast<float>(static_cast<double>(min) +
        static_cast<double>(position) / axisLength * (static_cast<double>(max) - min));
}

// 相位刻度均分四段；极小区间的步长不得向下溢出为零。
inline float tickStep(float min, float max) {
    const float step = static_cast<float>((static_cast<double>(max) - min) / 4.0);
    return step > 0.0f ? step : max - min;
}

inline std::size_t peakInBucket(const float* samples, std::size_t begin, std::size_t end) {
    std::size_t peak = end;
    std::size_t i = begin;
#if (defined(_M_X64) && !defined(_M_ARM64EC)) || (defined(__x86_64__) && defined(__SSE2__))
    if (end - begin >= 16) {
        const auto negative = _mm_set1_ps(-std::numeric_limits<float>::infinity());
        const auto exponent = _mm_set1_epi32(0x7f800000);
        // 两遍都先按位排除 NaN 和无穷，避免直接比较信号 NaN。
        const auto load = [&](std::size_t index) {
            const auto values = _mm_loadu_ps(samples + index);
            const auto bits = _mm_and_si128(_mm_castps_si128(values), exponent);
            const auto invalid = _mm_castsi128_ps(_mm_cmpeq_epi32(bits, exponent));
            return _mm_or_ps(_mm_andnot_ps(invalid, values), _mm_and_ps(invalid, negative));
        };
        auto high = negative;
        for (; i + 4 <= end; i += 4) high = _mm_max_ps(high, load(i));
        high = _mm_max_ps(high, _mm_movehl_ps(high, high));
        high = _mm_max_ss(high, _mm_shuffle_ps(high, high, _MM_SHUFFLE(1, 1, 1, 1)));
        // 按原顺序定位首个峰值，等值时保留下标和原始零的符号。
        if (std::isfinite(_mm_cvtss_f32(high))) {
            const auto target = _mm_shuffle_ps(high, high, 0);
            for (auto j = begin; j < i; j += 4) {
                const int mask = _mm_movemask_ps(_mm_cmpeq_ps(load(j), target));
                if (mask) {
                    peak = j + ((mask & 1) ? 0 : (mask & 2) ? 1 : (mask & 4) ? 2 : 3);
                    break;
                }
            }
        }
    }
#endif
    for (; i < end; ++i) {
        if (std::isfinite(samples[i]) && (peak == end || samples[i] > samples[peak])) peak = i;
    }
    return peak;
}

// 分桶只选择峰值，不改变峰值采样点的相位；同幅值时保留最早的有效点。
// visitor 接收原始采样下标及幅值，无效值不输出。
template<class Emit>
void forEachPeak(const std::vector<float>& samples, int requestedCount, Emit&& visitor) {
    const std::size_t count = samples.size();
    if (count == 0) return;
    if (requestedCount <= 0 || static_cast<std::size_t>(requestedCount) >= count) {
        for (std::size_t i = 0; i < count; ++i) {
            if (std::isfinite(samples[i])) visitor(i, samples[i]);
        }
        return;
    }

    const auto buckets = static_cast<std::size_t>(requestedCount);
    for (std::size_t b = 0; b < buckets; ++b) {
        // 每周期点数由图表的 int 配置给定，64 位乘法避免分桶边界计算溢出。
        const std::size_t begin = static_cast<std::uint64_t>(b) * count / buckets;
        const std::size_t end = static_cast<std::uint64_t>(b + 1) * count / buckets;
        const auto peakIndex = peakInBucket(samples.data(), begin, end);
        if (peakIndex != end) visitor(peakIndex, samples[peakIndex]);
    }
}

} // namespace ProGraphics::CyclePhase

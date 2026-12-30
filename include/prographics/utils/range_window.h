#pragma once

#include "linear_scale.h"
#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>
#if (defined(_M_X64) && !defined(_M_ARM64EC)) || (defined(__x86_64__) && defined(__SSE2__))
#include <emmintrin.h>
#endif

namespace ProGraphics {

// 只保存周期极值。单调队列支持摊销 O(1) 更新，容量与图表保留周期严格一致。
class RangeWindow {
public:
    explicit RangeWindow(std::size_t capacity) : m_capacity(std::max<std::size_t>(1, capacity)) {}

    static bool finiteBounds(const std::vector<float>& data, LinearScale::Range& out) {
        float min = std::numeric_limits<float>::infinity();
        float max = -std::numeric_limits<float>::infinity();
        std::size_t i = 0;
#if (defined(_M_X64) && !defined(_M_ARM64EC)) || (defined(__x86_64__) && defined(__SSE2__))
        if (data.size() >= 8) {
            const __m128 positive = _mm_set1_ps(min), negative = _mm_set1_ps(max);
            const __m128i exponent = _mm_castps_si128(positive);
            __m128 low = positive, high = negative;
            for (; i + 4 <= data.size(); i += 4) {
                const __m128 values = _mm_loadu_ps(data.data() + i);
                // 指数全为 1 的通道用归约的单位元替换，NaN 和无穷都不参与比较。
                const auto bits = _mm_and_si128(_mm_castps_si128(values), exponent);
                const auto invalid = _mm_castsi128_ps(_mm_cmpeq_epi32(bits, exponent));
                const auto finite = _mm_andnot_ps(invalid, values);
                low = _mm_min_ps(_mm_or_ps(finite, _mm_and_ps(invalid, positive)), low);
                high = _mm_max_ps(_mm_or_ps(finite, _mm_and_ps(invalid, negative)), high);
            }
            float lows[4], highs[4];
            _mm_storeu_ps(lows, low);
            _mm_storeu_ps(highs, high);
            for (int lane = 0; lane < 4; ++lane) {
                min = std::min(min, lows[lane]);
                max = std::max(max, highs[lane]);
            }
            // 每个通道相等时保留旧值；仅不同通道出现异号零时需找首个零。
            if (min == 0 || max == 0) {
                const auto lanes = min == 0 ? low : high;
                const int zeros = _mm_movemask_ps(_mm_cmpeq_ps(lanes, _mm_setzero_ps()));
                const int negatives = zeros & _mm_movemask_ps(lanes);
                if (negatives && negatives != zeros) {
                    const auto end = data.begin() + i;
                    const auto zero = std::find(data.begin(), end, 0.0f);
                    if (zero != end) {
                        if (min == 0) min = *zero;
                        if (max == 0) max = *zero;
                    }
                }
            }
        }
#endif
        for (; i < data.size(); ++i) {
            const float value = data[i];
            if (!std::isfinite(value)) continue;
            min = std::min(min, value);
            max = std::max(max, value);
        }
        out = {min, max};
        return min <= max;
    }

    void append(const std::vector<float>& data) {
        if (m_next - m_first == m_capacity) removeOldest();
        LinearScale::Range range;
        const auto id = m_next++;
        if (!finiteBounds(data, range)) return;
        while (!m_min.empty() && m_min.back().value >= range.first) m_min.pop_back();
        while (!m_max.empty() && m_max.back().value <= range.second) m_max.pop_back();
        m_min.push_back({id, range.first});
        m_max.push_back({id, range.second});
    }

    void removeOldest() {
        if (m_first == m_next) return;
        ++m_first;
        if (!m_min.empty() && m_min.front().id < m_first) m_min.pop_front();
        if (!m_max.empty() && m_max.front().id < m_first) m_max.pop_front();
    }

    bool bounds(LinearScale::Range& out) const {
        if (m_min.empty() || m_max.empty()) return false;
        out = {m_min.front().value, m_max.front().value};
        return true;
    }

    void clear() { m_min.clear(); m_max.clear(); m_first = m_next = 0; }

private:
    struct Entry { uint64_t id; float value; };
    std::size_t m_capacity;
    uint64_t m_first = 0;
    uint64_t m_next = 0;
    std::deque<Entry> m_min;
    std::deque<Entry> m_max;
};

} // namespace ProGraphics

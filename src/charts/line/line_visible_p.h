#pragma once
#include <QPair>

namespace ProGraphics::detail {
template <class XAt>
QPair<int, int> visibleSpan(qsizetype count, double min, double max, XAt xAt) {
    if (!count || xAt(0) > max || xAt(count - 1) < min)
        return {};
    if (xAt(0) >= min && xAt(count - 1) <= max)
        return {0, int(count)};
    const auto bound = [&](double value, bool upper) {
        qsizetype first = 0, last = count;
        while (first < last) {
            const qsizetype middle = first + (last - first) / 2;
            const double    x      = xAt(middle);
            if (x < value || (upper && x == value))
                first = middle + 1;
            else
                last = middle;
        }
        return first;
    };
    qsizetype first = bound(min, false), last = bound(max, true);
    // 保留两侧相邻点，让端点均在范围外的穿越线段也能由 GPU 正确裁剪。
    if (first > 0)
        --first;
    if (last < count)
        ++last;
    return {int(first), int(last - first)};
}
} // namespace ProGraphics::detail

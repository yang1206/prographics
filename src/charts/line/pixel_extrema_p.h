#pragma once
#include <algorithm>
#include <climits>
#include <cmath>
#include <optional>
#include "line_stream_p.h"

namespace ProGraphics::detail {

// 每个有数据的物理像素列按采样顺序保留首、末和两个极值点。
// 索引直接引用 GL 中的原始双精度采样，不复制或量化坐标。
class PixelExtrema {
  public:
    struct View {
        double xmin, xmax, left, width;
        int    first, count;
        bool logX = false;
        bool   operator==(const View&) const = default;
    };

    void appended(int count) { pending = std::min(INT_MAX / 2, pending + count); }

    // 在 x 视图和数据均未变化时保留上次的元素缓冲。
    bool update(const LineChart::Series& s, const LineStream& stream, View view) {
        if (!pending && cached && *cached == view)
            return false;
        const int   n = int(s.y.size()), head = int(stream.head);
        const auto* y       = s.y.constData();
        const int   changed = cached ? std::min(n, pending) : n;
        if (changed) {
            const int start = changed == n ? 0 : int(stream.physical(n - changed, n));
            const int first = std::min(changed, n - start);
            rebuild(y, n, start, first);
            if (changed > first)
                rebuild(y, n, 0, changed - first);
        }
        pending = 0;
        cached  = view;
        indices.clear();
        indices.reserve(int(std::min(double(view.count), 4 * std::ceil(view.width) + 32)));
        const int    stop     = view.first + view.count;
        const double span     = view.xmax - view.xmin;
        const auto   physical = [=](int i) { return i + head < n ? i + head : i + head - n; };
        const auto   screen   = [&](int i) {
            const double x = stream.xAt(s, i);
            return view.left + (((view.logX ? std::log10(x) : x) - view.xmin) / span) * view.width;
        };
        // 用上一列的长度预测下一列的边界。只有投影验证通过才采用预测值，
        // 不等距、重复时间戳或大时间戳舍入时仍按实际屏幕位置二分。
        int        stride     = int(view.count / std::max(1., view.width));
        const auto nextColumn = [&](int first) {
            const double edge = std::floor(screen(first)) + 1;
            int          low = first + 1, high = stop;
            const auto   guess = std::clamp(first + stride, low, high);
            if (guess == stop || screen(guess) >= edge) {
                if (guess == low || screen(guess - 1) < edge)
                    return guess;
                if (guess - 1 == low || screen(guess - 2) < edge)
                    return guess - 1;
                high = guess - 2;
            } else {
                if (guess + 1 == stop || screen(guess + 1) >= edge)
                    return guess + 1;
                low = guess + 2;
            }
            while (low < high) {
                const int mid = low + (high - low) / 2;
                if (screen(mid) < edge)
                    low = mid + 1;
                else
                    high = mid;
            }
            return low;
        };
        for (int first = view.first; first < stop;) {
            const int end  = nextColumn(first);
            stride         = end - first;
            const int from = physical(first);
            indices.append(quint32(from));
            if (end - first > 2) {
                const auto cut = std::min(n, from + end - first);
                Peaks      peaks{y[from], y[from], from, from};
                include(y, peaks, from, cut);
                if (cut - from < end - first)
                    include(y, peaks, 0, end - first - (cut - from));
                const auto logical = [=](int i) { return i < head ? i + n - head : i - head; };
                int        a = logical(peaks.low), b = logical(peaks.high);
                if (a > b)
                    std::swap(a, b);
                if (first < a && a < end - 1)
                    indices.append(quint32(physical(a)));
                if (a != b && first < b && b < end - 1)
                    indices.append(quint32(physical(b)));
            }
            if (end - first > 1)
                indices.append(quint32(physical(end - 1)));
            first = end;
        }
        return true;
    }

    const QVector<quint32>& elements() const { return indices; }

  private:
    struct Pair {
        int low, high;
    };
    struct Peaks {
        double min, max;
        int    low, high;
        void   add(double a, double b, int i, int j) {
            low  = a < min ? i : low;
            high = b > max ? j : high;
            min  = std::min(min, a);
            max  = std::max(max, b);
        }
    };
    static constexpr int Block = 16, Group = Block * Block;
    QVector<Pair>        blocks;
    QVector<Peaks>       groups;
    QVector<quint32>     indices;
    std::optional<View>  cached;
    int                  pending = 0;

    static void merge(const double* y, Pair& p, Pair q) {
        if (y[q.low] < y[p.low])
            p.low = q.low;
        if (y[q.high] > y[p.high])
            p.high = q.high;
    }
    void rebuild(const double* y, int n, int start, int count) {
        // 只缓存完整块，尾端不足一块时在查询中直接读取。
        blocks.resize(n / Block);
        groups.resize(n / Group);
        const int end = start + count;
        for (int i = start / Block; i < std::min(n / Block, (end + Block - 1) / Block); ++i) {
            Pair p{i * Block, i * Block};
            for (int j = i * Block + 1; j < (i + 1) * Block; ++j)
                merge(y, p, {j, j});
            blocks[i] = p;
        }
        for (int i = start / Group; i < std::min(n / Group, (end + Group - 1) / Group); ++i) {
            const int from = i * Group;
            Peaks     p{y[from], y[from], from, from};
            for (int j = i * Block; j < (i + 1) * Block; ++j) {
                const auto pair = blocks.at(j);
                p.add(y[pair.low], y[pair.high], pair.low, pair.high);
            }
            groups[i] = p;
        }
    }
    void include(const double* y, Peaks& p, int begin, int end) const {
        const auto addBlock = [&](Pair b) { p.add(y[b.low], y[b.high], b.low, b.high); };
        const int  prefix   = std::min(end, (begin + Block - 1) / Block * Block);
        for (; begin < prefix; ++begin)
            p.add(y[begin], y[begin], begin, begin);
        if (end - begin >= Group) {
            while (begin % Group) {
                addBlock(blocks.at(begin / Block));
                begin += Block;
            }
            for (; end - begin >= Group; begin += Group) {
                const auto& b = groups.at(begin / Group);
                p.add(b.min, b.max, b.low, b.high);
            }
        }
        for (; end - begin >= Block; begin += Block)
            addBlock(blocks.at(begin / Block));
        for (; begin < end; ++begin)
            p.add(y[begin], y[begin], begin, begin);
    }
};
} // namespace ProGraphics::detail

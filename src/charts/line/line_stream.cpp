#include <algorithm>
#include <limits>
#include "line_stream_p.h"
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif

namespace ProGraphics::detail {
// 同一次顺序读取完成有限性检查与 Y 范围统计，不能让 min/max 掩盖中间的 NaN。
bool seriesBounds(std::span<const double> samples, double& low, double& high) {
    const auto* values = samples.data();
    const auto  count  = qsizetype(samples.size());
    qsizetype   i      = 0;
    low                = std::numeric_limits<double>::infinity();
    high               = -low;
#if defined(__SSE2__) || defined(_M_X64)
    __m128d lo = _mm_set1_pd(low), hi = _mm_set1_pd(high), invalid = _mm_setzero_pd();
    __m128d lo2 = lo, hi2 = hi, invalid2 = invalid;
    for (; i + 7 < count; i += 8) {
        const auto a = _mm_loadu_pd(values + i), b = _mm_loadu_pd(values + i + 2);
        const auto c = _mm_loadu_pd(values + i + 4), d = _mm_loadu_pd(values + i + 6);
        invalid  = _mm_or_pd(invalid, _mm_cmpunord_pd(a, b));
        invalid2 = _mm_or_pd(invalid2, _mm_cmpunord_pd(c, d));
        lo       = _mm_min_pd(lo, _mm_min_pd(a, b));
        hi       = _mm_max_pd(hi, _mm_max_pd(a, b));
        lo2      = _mm_min_pd(lo2, _mm_min_pd(c, d));
        hi2      = _mm_max_pd(hi2, _mm_max_pd(c, d));
    }
    if (_mm_movemask_pd(_mm_or_pd(invalid, invalid2)))
        return false;
    lo   = _mm_min_pd(lo, lo2);
    hi   = _mm_max_pd(hi, hi2);
    low  = _mm_cvtsd_f64(_mm_min_sd(lo, _mm_unpackhi_pd(lo, lo)));
    high = _mm_cvtsd_f64(_mm_max_sd(hi, _mm_unpackhi_pd(hi, hi)));
#endif
    for (; i < count; ++i) {
        if (!std::isfinite(values[i]))
            return false;
        low  = std::min(low, values[i]);
        high = std::max(high, values[i]);
    }
    return std::isfinite(low) && std::isfinite(high);
}

namespace {
using Range = LineChart::Range;
void include(Range& range, Range other) {
    range.min = std::min(range.min, other.min);
    range.max = std::max(range.max, other.max);
}
Range bounds(const QVector<double>& values, qsizetype start, qsizetype length) {
    Range result;
    seriesBounds({values.constData() + start, size_t(length)}, result.min, result.max);
    return result;
}
} // namespace

void LineStream::order(Series& s) const {
    if (!head)
        return;
    const auto rotate = [&](QVector<double>& v) {
        if (!v.isEmpty()) {
            auto* data = v.data();
            std::rotate(data, data + head, data + v.size());
        }
    };
    rotate(s.y);
    rotate(s.x);
}

void LineStream::refreshBlocks(const QVector<double>& values, qsizetype start, qsizetype length) {
    if (!length)
        return;
    for (qsizetype i = start / Block; i < (start + length + Block - 1) / Block; ++i)
        blocks[i] = bounds(values, i * Block, std::min(Block, values.size() - i * Block));
}

void LineStream::includeRetained(const QVector<double>& values, qsizetype drop, Range& y) {
    const auto n = values.size();
    if (blocks.isEmpty()) {
        blocks.resize((n + Block - 1) / Block);
        refreshBlocks(values, 0, n);
    }
    const auto scan = [&](qsizetype begin, qsizetype end) {
        while (begin < end) {
            const auto length = std::min(Block - begin % Block, end - begin);
            include(y, length == Block ? blocks.at(begin / Block) : bounds(values, begin, length));
            begin += length;
        }
    };
    const auto first = physical(drop, n);
    const auto stop  = first + n - drop;
    scan(first, std::min(stop, n));
    if (stop > n)
        scan(0, stop - n);
}

bool LineStream::plan(const Series& s, Range oldY, const Batch& batch, qsizetype maxSamples, Change& change) {
    const auto old = s.y.size(), added = batch.y.size();
    if ((!batch.x.isEmpty() && added != batch.x.size()) || (old && s.x.isEmpty() != batch.x.isEmpty()))
        return false;
    if (added > std::numeric_limits<qsizetype>::max() - old)
        return false;
    change.batch       = &batch;
    change.size        = maxSamples ? std::min(maxSamples, old + added) : old + added;
    change.drop        = old + added - change.size;
    const auto discard = std::max(qsizetype(0), change.drop - old);
    // 即使突发输入超过窗口，也要校验被截掉的部分。
    if (!seriesBounds(batch.y, change.y.min, change.y.max))
        return false;
    if (discard)
        change.y = bounds(batch.y, discard, change.size);
    if (batch.x.isEmpty()) {
        // 始终相对同一原点计算，避免反复 xStart += step 的累计误差。
        if (quint64(change.drop) > (quint64(1) << 53) - skipped)
            return false;
        const double first = std::fma(double(skipped + change.drop), s.xStep, skipped ? origin : s.xStart);
        change.x           = {first, std::fma(double(change.size - 1), s.xStep, first)};
        if (!std::isfinite(first) || !std::isfinite(change.x.max))
            return false;
    } else {
        double prev = old ? xAt(s, old - 1) : batch.x.first();
        for (double x : batch.x) {
            if (!std::isfinite(x) || x < prev)
                return false;
            prev = x;
        }
        change.x = {change.drop < old ? xAt(s, change.drop) : batch.x.at(discard), prev};
    }
    if (change.drop < old) {
        if (change.drop)
            includeRetained(s.y, change.drop, change.y);
        else
            include(change.y, oldY);
    }
    return true;
}

void LineStream::apply(Series& s, const Change& change, qsizetype maxSamples) {
    const auto& batch = *change.batch;
    const auto  old = s.y.size(), added = batch.y.size(), size = change.size;
    if (batch.x.isEmpty()) {
        if (!skipped)
            origin = s.xStart;
        skipped += change.drop;
        s.xStart = change.x.min;
    }
    // 保留各通道独立的增长余量，避免交替追加时互相挤掉预留空间。
    if (size > reserve)
        reserve = std::max(qsizetype(64), size * 2);
    if (maxSamples)
        reserve = std::min(reserve, maxSamples);
    // 改变窗口容量时只整理一次。固定容量下按物理写入位置拆成至多两段。
    if (old != size) {
        if (change.drop < old)
            order(s);
        head = 0;
        blocks.clear();
    }
    const auto written = std::min(added, size);
    const auto start   = old > size ? size - written : (written == size ? 0 : (head + old) % size);
    const auto first   = std::min(size - start, written);
    const auto copy    = [&](QVector<double>& dst, const QVector<double>& src) {
        if (dst.size() > size)
            dst = QVector<double>(dst.cend() - (size - written), dst.cend());
        dst.resize(size);
        auto*       out = dst.data();
        const auto* in  = src.constData() + added - written;
        std::copy_n(in, first, out + start);
        std::copy_n(in + first, written - first, out);
    };
    copy(s.y, batch.y);
    if (!batch.x.isEmpty())
        copy(s.x, batch.x);
    head = old > size || written == size ? 0 : (head + change.drop) % size;
    if (!blocks.isEmpty()) {
        refreshBlocks(s.y, start, first);
        refreshBlocks(s.y, 0, written - first);
    }
    pending = std::min(size, pending + written);
}
} // namespace ProGraphics::detail

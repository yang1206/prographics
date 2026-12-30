#pragma once
#include <cmath>
#include <span>
#include "prographics/charts/line/line_chart.h"

namespace ProGraphics::detail {
bool seriesBounds(std::span<const double> samples, double& low, double& high);

// 单条序列的物理顺序只在这里和 GL 上传时可见。外部索引始终从最早的保留点开始。
struct LineStream {
    using Range  = LineChart::Range;
    using Series = LineChart::Series;
    using Batch  = LineChart::SampleBatch;
    struct Change {
        const Batch* batch = nullptr;
        qsizetype    drop  = 0;
        qsizetype    size  = 0;
        Range        x, y;
    };
    qsizetype head    = 0;
    qsizetype pending = 0;
    qsizetype reserve = 0;
    qsizetype physical(qsizetype logical, qsizetype size) const {
        const auto i = head + logical;
        return i < size ? i : i - size;
    }
    double xAt(const Series& s, qsizetype index) const {
        return s.x.isEmpty() ? std::fma(double(index), s.xStep, s.xStart) : s.x.at(physical(index, s.y.size()));
    }
    double yAt(const Series& s, qsizetype index) const { return s.y.at(physical(index, s.y.size())); }
    void   order(Series& s) const;
    bool   plan(const Series& s, Range oldY, const Batch& batch, qsizetype maxSamples, Change& change);
    void   apply(Series& s, const Change& change, qsizetype maxSamples);

  private:
    // 仅在滑动窗口首次淘汰旧点时建索引。每个整块保存一对极值，边界块直接读原样本。
    static constexpr qsizetype Block = 256;
    QVector<Range>             blocks;
    double                     origin  = 0;
    quint64                    skipped = 0;
    void                       refreshBlocks(const QVector<double>& values, qsizetype start, qsizetype length);
    void                       includeRetained(const QVector<double>& values, qsizetype drop, Range& y);
};
} // namespace ProGraphics::detail

#include <QApplication>
#include <QImage>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <array>
#include <cstdlib>
#include <iostream>
#include <random>
#include "charts/line/pixel_extrema_p.h"

#define CHECK(expr)                                                                                                    \
    do {                                                                                                               \
        if (!(expr)) {                                                                                                 \
            std::cerr << __LINE__ << ": " << #expr << "\n";                                                            \
            std::exit(EXIT_FAILURE);                                                                                   \
        }                                                                                                              \
    } while (false)

namespace {
using namespace ProGraphics;
using detail::LineStream;
using detail::PixelExtrema;
using Mode = LineChart::SamplingMode;

// 直接遍历每列的所有原始点，独立核对极值、采样顺序和跨环形边界的索引。
QVector<quint32> reference(const LineChart::Series& s, const LineStream& stream, PixelExtrema::View v) {
    const auto column = [&](int i) {
        return std::floor(v.left + ((stream.xAt(s, i) - v.xmin) / (v.xmax - v.xmin)) * v.width);
    };
    QVector<quint32> result;
    for (int i = v.first; i < v.first + v.count;) {
        int        j = i + 1, lo = i, hi = i;
        const auto key = column(i);
        for (; j < v.first + v.count && column(j) == key; ++j) {
            if (stream.yAt(s, j) < stream.yAt(s, lo))
                lo = j;
            if (stream.yAt(s, j) > stream.yAt(s, hi))
                hi = j;
        }
        std::array<int, 4> selected{i, lo, hi, j - 1};
        std::sort(selected.begin(), selected.end());
        const auto last = std::unique(selected.begin(), selected.end());
        for (auto it = selected.begin(); it != last; ++it)
            result.append(quint32((*it + stream.head) % s.y.size()));
        i = j;
    }
    return result;
}

void verifyColumns() {
    std::mt19937 random(2107);
    for (int kind = 0; kind < 4; ++kind) {
        constexpr int     n = 33011;
        LineChart::Series s;
        s.xStart = kind == 1 ? 1e16 : 1.5;
        s.xStep  = kind == 1 ? .125 : .2;
        for (int i = 0; i < n; ++i) {
            if (kind == 2)
                s.x.append(i / 7 + 300. * (i >= 12000));
            if (kind == 3)
                s.x.append(2.);
            s.y.append(int(random() % 17) - 8.);
        }
        LineStream   stream;
        PixelExtrema cache;
        for (int frame = 0; frame < 110; ++frame) {
            if (frame) {
                const int amount = frame % 13 == 0 ? 4097 : 1 + random() % 617;
                for (int j = 0; j < amount; ++j) {
                    s.y[stream.head] = int(random() % 71) - 35.;
                    if (kind == 2)
                        s.x[stream.head] = stream.xAt(s, n - 1) + double(random() % 3);
                    stream.head = (stream.head + 1) % n;
                }
                if (kind < 2)
                    s.xStart += amount * s.xStep;
                cache.appended(amount);
            }
            const int                begin = random() % 113;
            const double             left = stream.xAt(s, 0) - 4, right = stream.xAt(s, n - 1) + 8;
            const PixelExtrema::View v{left, right, 39.125, frame % 2 == 0 ? 10.75 : 1157.25, begin, n - begin - 13};
            CHECK(cache.update(s, stream, v));
            CHECK(cache.elements() == reference(s, stream, v));
            CHECK(!cache.update(s, stream, v));
            auto pan = v;
            pan.left += .375;
            CHECK(cache.update(s, stream, pan));
            CHECK(cache.elements() == reference(s, stream, pan));
        }
    }
}

bool hasStroke(const QImage& image, QPointF pixel) {
    const auto p = (pixel * image.devicePixelRatio()).toPoint();
    for (int x = -4; x <= 4; ++x)
        for (int y = -4; y <= 4; ++y) {
            const auto pos = p + QPoint(x, y);
            if (!image.rect().contains(pos))
                continue;
            const auto color = image.pixelColor(pos);
            if (color.red() > 190 && color.green() < 100 && color.blue() > 190)
                return true;
        }
    return false;
}

void verifyFrames(bool panels) {
    LineChart chart;
    CHECK(chart.samplingMode() == Mode::FullResolution && chart.samplingThreshold() == 64);
    CHECK(!chart.setSamplingMode(Mode::PixelExtrema, 3) && chart.samplingMode() == Mode::FullResolution);
    chart.setAttribute(Qt::WA_DontShowOnScreen);
    chart.resize(640, 400);
    auto options     = chart.renderOptions();
    options.geometry = options.text = options.referenceLines = false;
    chart.setRenderOptions(options);
    if (panels)
        CHECK(chart.setPanelGrid(2, 1));
    constexpr int     n = 131072;
    LineChart::Series s;
    s.id    = "A";
    s.color = Qt::magenta;
    s.y.fill(0., n);
    s.y[30301] = .9;
    s.y[30302] = -.85;
    s.y[30303] = .25;
    auto other = s;
    other.id   = "B";
    other.x.reserve(n);
    for (int i = 0; i < n; ++i)
        other.x.append((i / 2) * 2.);
    if (panels)
        CHECK(chart.setSeries({s, other}));
    else
        CHECK(chart.setSeries({s}));
    const auto view = [&](LineChart::Range x) {
        if (panels) {
            CHECK(chart.setPanelRange(0, x, {-1, 1}));
            CHECK(chart.setPanelRange(1, x, {-1, 1}));
        } else
            CHECK(chart.setViewRange(x, {-1, 1}));
    };
    view({0, n + 1000});
    chart.show();
    QApplication::processEvents();
    CHECK(chart.isValid());
    const auto raw     = chart.grabFramebuffer();
    const auto uploads = chart.dataUploadCount();
    CHECK(chart.setSamplingMode(Mode::PixelExtrema, 16));
    const auto image = chart.grabFramebuffer();
    auto       stats = chart.lastDrawStats();
    CHECK(!image.isNull() && stats.visibleSamples == quint64(n) * (panels ? 2 : 1));
    CHECK(stats.drawnSamples > 0 && stats.drawnSamples * 8 < stats.visibleSamples);
    CHECK(stats.indexUploadBytes == stats.drawnSamples * sizeof(quint32));
    const auto pos = [&](int i, QPointF value) {
        return (panels ? chart.mapFromPanel(i, value) : chart.mapFromChart(value)).value();
    };
    for (int i = 0; i < (panels ? 2 : 1); ++i) {
        CHECK(hasStroke(image, pos(i, {i ? 30300. : 30301., .9})));
        CHECK(hasStroke(image, pos(i, {30302., -.85})));
        const auto hit = chart.sampleAt(pos(i, {i ? 30302. : 30303., .25}), .25);
        CHECK(hit && hit->index == 30303 && hit->y == .25);
    }
    CHECK(chart.setCursor(0, "A", 30303) && chart.cursor(0)->y == .25);
    CHECK(chart.grabFramebuffer() == image && chart.lastDrawStats().indexUploadBytes == 0);
    CHECK(chart.setSamplingMode(Mode::FullResolution));
    CHECK(chart.grabFramebuffer() == raw && chart.dataUploadCount() == uploads);
    CHECK(chart.setSamplingMode(Mode::PixelExtrema, 16));
    view({30280, 30320});
    const auto zoom = chart.grabFramebuffer();
    stats           = chart.lastDrawStats();
    CHECK(stats.visibleSamples == stats.drawnSamples && stats.indexUploadBytes == 0);
    CHECK(chart.setSamplingMode(Mode::FullResolution) && chart.grabFramebuffer() == zoom);
    CHECK(chart.setSamplingMode(Mode::PixelExtrema, 16));
    view({0, n + 1000});
    chart.grabFramebuffer();
    CHECK(chart.dataUploadCount() == uploads);
    CHECK(chart.appendSamples({{"A", {.94, -.92}}}, n));
    const auto wrapped = chart.grabFramebuffer();
    CHECK(hasStroke(wrapped, pos(0, {n, .94})) && hasStroke(wrapped, pos(0, {n + 1, -.92})));
    CHECK(chart.cursor(0)->index == 30301);
    CHECK(chart.dataUploadCount() == uploads + 1);
    CHECK(chart.setSeries(chart.series()));
    CHECK(chart.grabFramebuffer() == wrapped);
    if (panels) {
        CHECK(chart.maximizePanel(1));
        chart.grabFramebuffer();
        CHECK(chart.lastDrawStats().visibleSamples == n);
    }
    chart.makeCurrent();
    CHECK(chart.context()->functions()->glGetError() == GL_NO_ERROR);
    chart.doneCurrent();
}

} // namespace
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    if (app.arguments().contains("--gl")) {
        verifyFrames(false);
        verifyFrames(true);
    } else
        verifyColumns();
}

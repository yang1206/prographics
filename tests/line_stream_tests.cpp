#include <QApplication>
#include <QImage>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <thread>
#include "prographics/charts/line/line_chart.h"
#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::cerr << __LINE__ << ": " << #condition << '\n';                                                       \
            std::exit(EXIT_FAILURE);                                                                                   \
        }                                                                                                              \
    } while (false)
namespace {
using ProGraphics::LineChart;
using Series = LineChart::Series;
using Batch  = LineChart::SampleBatch;

Series channel(QString id, QVector<double> y = {}, QVector<double> x = {}) {
    Series s;
    s.id = id;
    s.y  = std::move(y);
    s.x  = std::move(x);
    return s;
}

void checkAtomicity() {
    LineChart  chart;
    const auto a = channel("a", {1, 2, 3, 4}), b = channel("b", {5, 6, 7}, {0, 1, 1});
    CHECK(chart.setSeries({a, b}));
    CHECK(chart.setCursor(0, "a", 2));
    CHECK(chart.setCursor(1, "b", 0));
    CHECK(chart.appendSamples({{"a", {5}}, {"b", {8}, {1}}}, 4));
    auto previous = chart.series();
    int  changes  = 0;
    QObject::connect(&chart, &LineChart::cursorsChanged, [&] { ++changes; });
    const auto nan   = std::numeric_limits<double>::quiet_NaN();
    const auto inf   = std::numeric_limits<double>::infinity();
    const auto large = std::numeric_limits<double>::max();
    CHECK(chart.appendSamples({}));
    CHECK(chart.appendSamples({{"a", {}}}, 1));
    CHECK(!chart.appendSamples({{"a", {5}}}, -1));
    CHECK(!chart.appendSamples({{"unknown", {5}}}));
    CHECK(!chart.appendSamples({{"a", {5}}, {"a", {6}}}));
    CHECK(!chart.appendSamples({{"a", {5}, {9}}}));
    CHECK(!chart.appendSamples({{"b", {5}}}));
    CHECK(!chart.appendSamples({{"b", {5}, {1, 2}}}));
    CHECK(!chart.appendSamples({{"b", {}, {2}}}));
    CHECK(!chart.appendSamples({{"b", {1, 2}, {3, 2}}}));
    CHECK(!chart.appendSamples({{"b", {2}, {inf}}}));
    CHECK(!chart.appendSamples({{"a", {nan, 1, 2}}}, 2));
    CHECK(!chart.appendSamples({{"a", {3}}, {"b", {2}, {0}}}, 4));
    CHECK(!chart.appendSamples({{"a", {3}}, {"b", {inf}, {1}}}, 4));
    CHECK(!chart.appendSamples({{"a", {-large}}, {"b", {large}, {1}}}, 4));
    std::thread worker([&] { CHECK(!chart.appendSamples({{"a", {1}}})); });
    worker.join();
    CHECK(changes == 0 && chart.cursor(0)->index == 1 && chart.cursor(1)->index == 0);
    CHECK(chart.series()[0].y == previous[0].y && chart.series()[1].x == previous[1].x);
    CHECK(chart.appendSamples({{"b", {9}, {2}}, {"a", {6, 7}}}, 4));
    CHECK(changes == 1 && !chart.cursor(0) && !chart.cursor(1));
    CHECK(chart.series()[0].y == QVector<double>({4, 5, 6, 7}) && chart.series()[1].x == QVector<double>({1, 1, 1, 2}));
    CHECK(previous[0].y == QVector<double>({2, 3, 4, 5}) && a.y.first() == 1);
    CHECK(chart.setSeriesVisible("a", false) && !chart.series()[0].visible);
    CHECK(chart.setSeriesColor("a", Qt::red) && chart.series()[0].color == Qt::red);
    auto overflow   = channel("a", {1});
    overflow.xStart = overflow.xStep = large;
    CHECK(chart.setSeries({overflow}));
    CHECK(!chart.appendSamples({{"a", {2}}}, 1));
    CHECK(chart.sampleCount("a") == 1 && chart.sampleCount("b") == 0);
    chart.clear();
    CHECK(chart.series().isEmpty() && !chart.appendSamples({{"a", {2}}}));
}

void checkInteraction() {
    LineChart chart;
    chart.resize(800, 480);
    CHECK(chart.setSeries({channel("a"), channel("b")}));
    CHECK(chart.appendSamples({{"a", {7, -9, 2, 3}}, {"b", {1, 0}, {.5, 1.5}}}, 4));
    CHECK(chart.xRange().min == 0 && chart.xRange().max == 3);
    CHECK(chart.setViewRange({0, 12}, {-10, 10}));
    CHECK(chart.setCursor(0, "a", 2) && chart.setCursor(1, "a", 3));
    CHECK(chart.appendSamples({{"a", {4, 5}}}, 4));
    CHECK(chart.cursor(0)->index == 0 && chart.cursor(0)->x == 2 && chart.cursor(0)->y == 2);
    CHECK(chart.xRange().min == 0 && chart.xRange().max == 12);
    const auto hit = chart.sampleAt(*chart.mapFromChart({4, 4}), 1);
    CHECK(hit && hit->seriesId == "a" && hit->index == 2 && hit->x == 4 && hit->y == 4);
    CHECK(chart.appendSamples({{"a", {6}}}, 4));
    CHECK(!chart.cursor(0) && chart.cursor(1)->index == 0 && chart.cursor(1)->x == 3);
    chart.fitToData();
    CHECK(chart.yRange().min > -1 && chart.yRange().max < 7 && chart.xRange().max == 6);
    CHECK(chart.setPanelGrid(1, 2));
    CHECK(chart.setSeries({channel("a", {1, 2, 3}), channel("b", {1, 2, 3}, {10, 11, 12})}));
    const auto view = chart.panelRange(1);
    CHECK(chart.appendSamples({{"a", {4, 5}}, {"b", {4, 5}, {13, 14}}}, 3));
    CHECK(chart.panelRange(1) == view);
    chart.fitToData();
    CHECK(chart.panelRange(0).left() == 2 && chart.panelRange(1).right() == 14);
    const auto p = chart.mapFromPanel(1, {13, 4});
    CHECK(p);
    const auto panelHit = chart.sampleAt(*p, 2);
    CHECK(panelHit && panelHit->seriesId == "b" && panelHit->index == 1 && panelHit->x == 13);
    CHECK(chart.maximizePanel(0) && chart.appendSamples({{"b", {6}, {15}}}, 3) && chart.maximizePanel(-1));
    chart.fitToData();
    CHECK(chart.panelRange(1).right() == 15);
}

void checkWindow() {
    LineChart chart;
    auto      a = channel("a");
    a.xStart    = 1000000.125;
    a.xStep     = .001;
    CHECK(chart.setSeries({a, channel("b")}));
    QVector<double> xs, ys;
    int             absolute = 0;
    for (int pass = 0; pass < 12000; ++pass) {
        const int amount = (pass % 391 == 99) ? 1107 : (1 + pass % 29);
        const int limit  = pass < 6000 ? 1025 : (pass % 93 < 30 ? 777 : (pass % 93 < 59 ? 0 : 503));
        Batch     b{"b"};
        for (int i = 0; i < amount; ++i, ++absolute) {
            b.x.append(absolute / 2);
            b.y.append((absolute * 71) % 997 - 498.0);
        }
        xs += b.x;
        ys += b.y;
        if (limit && xs.size() > limit) {
            xs.remove(0, xs.size() - limit);
            ys.remove(0, ys.size() - limit);
        }
        CHECK(chart.appendSamples({{"a", b.y}, b}, limit));
        CHECK(chart.sampleCount("a") == ys.size() && chart.sampleCount("b") == xs.size());
        if (pass % 17 && pass < 6000)
            continue;
        const auto& snapshot = chart.series();
        CHECK(snapshot.at(0).y == ys && snapshot.at(1).x == xs && snapshot.at(1).y == ys);
        CHECK(snapshot.at(0).xStart == std::fma(double(absolute - xs.size()), a.xStep, a.xStart));
        chart.fitToData();
        const auto [lo, hi]  = std::minmax_element(ys.cbegin(), ys.cend());
        const double padding = *lo == *hi ? std::max(1., std::abs(*lo) * .05) : (*hi - *lo) * .05;
        CHECK(chart.yRange().min == *lo - padding && chart.yRange().max == *hi + padding);
    }
}

void show(LineChart& chart) {
    chart.setAttribute(Qt::WA_DontShowOnScreen);
    chart.resize(640, 360);
    chart.show();
    QApplication::processEvents();
    CHECK(chart.isValid());
}
void checkFrames(bool panels) {
    LineChart chart, reference;
    for (auto* c : {&chart, &reference}) {
        if (panels) {
            CHECK(c->setPanelGrid(1, 2));
            CHECK(c->setPanelRange(0, {0, 50}, {-4, 4}));
            CHECK(c->setPanelRange(1, {0, 50}, {-4, 4}));
        } else
            CHECK(c->setViewRange({0, 50}, {-4, 4}));
        show(*c);
    }
    auto a             = channel("a", {0, 1, -2, 3, -3, 1, 0});
    auto b             = channel("b", {2, 0, 3, -1, 0, 1, 2}, {0, .5, 1, 2, 3, 4, 5});
    b.color            = QColor(230, 40, 210, 180);
    const auto compare = [&] {
        CHECK(reference.setSeries(chart.series()));
        const auto actual = chart.grabFramebuffer(), expected = reference.grabFramebuffer();
        CHECK(!actual.isNull() && actual == expected);
    };
    CHECK(chart.setSeries({a, b}));
    compare();
    auto uploads = chart.dataUploadCount(), bytes = chart.dataUploadBytes();
    CHECK(bytes == 21 * sizeof(double));
    for (int i = 0; i < 31; ++i) {
        const auto y = double(i % 7 - 3);
        CHECK(chart.appendSamples({{"a", {y}}, {"b", {-y}, {6. + i}}}, 7));
        compare();
        CHECK(chart.dataUploadCount() == ++uploads);
        bytes += (i % 7 == 0 ? 6 : 3) * sizeof(double);
        CHECK(chart.dataUploadBytes() == bytes);
    }
    CHECK(chart.appendSamples({{"a", {1, 3}}}, 7));
    CHECK(chart.appendSamples({{"a", {0, -1}}}, 7));
    compare();
    CHECK(chart.dataUploadCount() == ++uploads && chart.dataUploadBytes() == bytes + 4 * sizeof(double));
    bytes = chart.dataUploadBytes();
    CHECK(chart.appendSamples({{"a", {3, 1, 3, 0, -1, 3, 1, 2, 3, 1}}}, 7));
    compare();
    CHECK(chart.dataUploadBytes() == bytes + 7 * sizeof(double));
    CHECK(chart.appendSamples({{"a", {1, 2, 3, 4, 3, 2}}}, 7));
    compare();
    bytes = chart.dataUploadBytes();
    if (!panels) {
        for (auto x : {LineChart::Range{51.1, 51.9}, LineChart::Range{49, 53}, LineChart::Range{54, 55}}) {
            CHECK(chart.setXRange(x) && reference.setXRange(x));
            compare();
        }
    }
    CHECK(chart.dataUploadBytes() == bytes);
    CHECK(chart.appendSamples({{"a", {.5, .25}}}, 3));
    compare();
    CHECK(chart.appendSamples({{"a", {1, 2, 3, 4}}}));
    compare();
    CHECK(chart.appendSamples({{"a", {1}}, {"b", {0}, {39}}}));
    compare();
    CHECK(chart.setSeries({channel("a"), channel("b")}));
    compare();
    CHECK(chart.appendSamples({{"a", {1, 2, 3}}, {"b", {0, 1}, {0, 1}}}, 64));
    compare();
    bytes = chart.dataUploadBytes();
    CHECK(chart.appendSamples({{"a", {2}}, {"b", {1}, {2}}}, 64));
    compare();
    CHECK(chart.dataUploadBytes() == bytes + 3 * sizeof(double));
    const auto paused = chart.grabFramebuffer();
    CHECK(chart.grabFramebuffer() == paused && chart.dataUploadBytes() == bytes + 3 * sizeof(double));
    // 暂停波形绘制期间继续采集。恢复时只提交一次仍在窗口内的点。
    auto options = chart.renderOptions();
    options.data = false;
    chart.setRenderOptions(options);
    uploads = chart.dataUploadCount();
    bytes   = chart.dataUploadBytes();
    for (int i = 0; i < 17; ++i) {
        CHECK(chart.appendSamples({{"a", {double(i % 3)}}, {"b", {double(i % 4)}, {3. + i}}}, 5));
        if (i % 5 == 0)
            CHECK(!chart.grabFramebuffer().isNull());
    }
    CHECK(chart.dataUploadCount() == uploads && chart.dataUploadBytes() == bytes);
    options.data = true;
    chart.setRenderOptions(options);
    if (!panels)
        CHECK(chart.setXRange({13, 22}) && reference.setXRange({13, 22}));
    compare();
    CHECK(chart.dataUploadCount() == uploads + 1 && chart.dataUploadBytes() == bytes + 16 * sizeof(double));
    chart.clear();
    CHECK(!chart.grabFramebuffer().isNull());
    CHECK(chart.setSeries({a, b}));
    compare();
}
} // namespace
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    if (app.arguments().contains("--gl")) {
        checkFrames(false);
        checkFrames(true);
    } else {
        checkAtomicity();
        checkInteraction();
        checkWindow();
    }
}

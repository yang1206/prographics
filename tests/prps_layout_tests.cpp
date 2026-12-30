#include "prographics/charts/prps/prps.h"
#include "prographics/charts/prpd/prpd.h"
#include <QApplication>
#include <QMouseEvent>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <utility>

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "line " << __LINE__ << ": " << #expression << '\n'; std::exit(EXIT_FAILURE); \
} } while (false)

namespace {
void checkDisplayLineCount(bool render) {
    ProGraphics::PRPSChart chart;
    chart.pause(false);
    chart.setPhasePoint(4);
    chart.setFixedRange(-75, -30);
    chart.setDisplayLineCount(0);
    chart.addCycleData({-61, -42, -52, -66});
    QImage full;
    if (render) {
        chart.setFormat(ProGraphics::chartSurfaceFormat());
        chart.setAttribute(Qt::WA_DontShowOnScreen);
        chart.resize(640, 480);
        chart.show();
        QApplication::processEvents();
        full = chart.grabFramebuffer();
        CHECK(!full.isNull());
    }
    for (int requested : {0, -1, 4, 5, 5}) {
        chart.setDisplayLineCount(requested);
        CHECK(chart.displayLineCount() == requested);
        if (render) CHECK(chart.grabFramebuffer() == full);
    }
    chart.setPhasePoint(10);
    CHECK(chart.displayLineCount() == 5);
    chart.addCycleData({-49, -41, -45, -49, -52, -39, -42, -51, -55, -40});
    if (render) {
        const auto reduced = chart.grabFramebuffer();
        chart.setDisplayLineCount(0);
        CHECK(chart.grabFramebuffer() != reduced);
        chart.setDisplayLineCount(5);
        chart.setDisplayLineCount(5);
        CHECK(chart.grabFramebuffer() == reduced);
    }
    CHECK(chart.setStaticEvents(ProGraphics::PRPSEventSnapshot::prepare({})));
    chart.setDisplayLineCount(8);
    CHECK(chart.displayLineCount() == 5);
}

class LayoutProbe : public ProGraphics::PRPSChart {
public:
    // Exercise the same viewport update as resizeGL without creating a GL context.
    void setViewport(int w, int h) {
        resize(w, h);
        adjustCameraForDisplayMode(w, h, false);
    }

    using PRPSChart::chartMatrices;

    QStringList texts() const {
        QImage target(size(), QImage::Format_ARGB32_Premultiplied);
        QPainter painter(&target);
        QVector<ProGraphics::TextRenderer::ScreenLabel> labels;
        collectCoordinateLabels(painter, chartMatrices(), labels);
        QStringList result;
        for (const auto& label : labels) result.append(label.text);
        return result;
    }

    void rotateAndZoom() {
        viewCamera().orbit(50.0f, -30.0f);
        viewCamera().zoom(2.0f);
    }

    void dragRight(QPoint delta) {
        const QPoint start = rect().center();
        const auto send = [&](QEvent::Type type, QPoint pos, Qt::MouseButton button, Qt::MouseButtons buttons) {
            QMouseEvent event(type, pos, mapToGlobal(pos), button, buttons, Qt::NoModifier);
            QApplication::sendEvent(this, &event);
        };
        send(QEvent::MouseButtonPress, start, Qt::RightButton, Qt::RightButton);
        send(QEvent::MouseMove, start + delta, Qt::NoButton, Qt::RightButton);
        send(QEvent::MouseButtonRelease, start + delta, Qt::RightButton, Qt::NoButton);
    }

    QPointF project(const QVector3D& point) const {
        const auto m = chartMatrices();
        const auto ndc = (m.projection * m.view).map(point);
        return {(1.0 + ndc.x()) * width() / 2, (1.0 - ndc.y()) * height() / 2};
    }

    void checkLabels() const {
        QImage target(size(), QImage::Format_ARGB32_Premultiplied);
        QPainter painter(&target);
        QVector<ProGraphics::TextRenderer::ScreenLabel> labels;
        collectCoordinateLabels(painter, chartMatrices(), labels);
        bool phase = false, amplitude = false, cycle = false;
        for (const auto& label : labels) {
            const auto bounds = label.inkBounds();
            if (label.text == QStringLiteral("180°")) {
                phase = true;
                CHECK(QLineF(label.tick.p1(), project({3, 0, 6})).length() < 0.01);
                CHECK(label.tick.dy() > 0);
                const double below = bounds.top() - project({3, 0, 6}).y();
                CHECK(below > 3 && below < 12);
            } else if (label.text == QStringLiteral("-70")) {
                amplitude = true;
                CHECK(QLineF(label.tick.p1(), project({0, 0, 0})).length() < 0.01);
                CHECK(label.tick.dx() < 0);
                const double left = project({0, 0, 0}).x() - bounds.right();
                CHECK(left > 4 && left < 12);
            } else if (label.text == QStringLiteral("60")) {
                cycle = true;
                CHECK(QLineF(label.tick.p1(), project({6, 0, 0})).length() < 0.01);
                CHECK(label.tick.dx() > 0);
                CHECK(bounds.center().x() > project({6, 0, 0}).x());
            }
        }
        CHECK(phase && amplitude && cycle);
    }
};

void checkRightDrag() {
    LayoutProbe chart;
    for (bool adaptive : {false, true}) {
        chart.setAdaptiveLayoutEnabled(adaptive);
        for (const auto size : {QSize(320, 640), QSize(762, 326), QSize(1250, 250)}) {
            chart.setViewport(size.width(), size.height());
            chart.resetCameraToOptimalView();
            const auto original = chart.chartMatrices().projection;
            for (const auto delta : {QPoint(1, 0), QPoint(-40, 23), QPoint(75, -30)}) {
                const QVector3D nearPoint{4, 1, 6}, farPoint{3, 4, 0};
                const auto front = chart.project(nearPoint), back = chart.project(farPoint);
                const auto view = chart.chartMatrices().view;
                chart.dragRight(delta);
                CHECK(chart.chartMatrices().view == view);
                CHECK(QLineF(chart.project(nearPoint), front + delta).length() < .01);
                CHECK(QLineF(chart.project(farPoint), back + delta).length() < .01);
                chart.rotateAndZoom();
            }
            chart.resetCameraToOptimalView();
            CHECK(chart.chartMatrices().projection == original);
        }
    }
}

void checkLargeEventPicking() {
    LayoutProbe chart;
    chart.setViewport(1280, 720);
    chart.setAdaptiveLayoutEnabled(true);
    ProGraphics::PRPSEventSequenceData data;
    data.events.assign(4096, {180.0, -35.0, 0.5, 123});
    CHECK(chart.setStaticEvents(ProGraphics::PRPSEventSnapshot::prepare(std::move(data))));
    for (int view = 0; view < 2; ++view) {
        const auto inside = chart.project({3, 1.5f, 3});
        const auto hit = chart.pickStaticEvent(inside, 0.5);
        CHECK(hit && hit->index == 0);
        const QPointF corner(1, 1);
        CHECK(!chart.pickStaticEvent(corner, 1));
        const auto distant = chart.pickStaticEvent(corner, 1e20);
        CHECK(distant && distant->index == 0);
        chart.dragRight({37, -15});
        CHECK(chart.pickStaticEvent(inside + QPointF(37, -15), .5));
        chart.rotateAndZoom();
    }
}

void checkFraming(LayoutProbe& chart) {
    const auto m = chart.chartMatrices();
    const float aspect = static_cast<float>(chart.width()) / chart.height();
    CHECK(std::abs(m.projection(1, 1) / m.projection(0, 0) - aspect) < 1e-5f);
    const float xScale = m.view.mapVector({1, 0, 0}).length();
    const float yScale = m.view.mapVector({0, 1, 0}).length();
    const float zScale = m.view.mapVector({0, 0, 1}).length();
    CHECK(zScale > yScale);
    CHECK(xScale >= yScale - 1e-5f);
    const auto front = chart.project({6, 0, 6});
    const auto back = chart.project({6, 0, 0});
    const double height = front.y() - chart.project({6, 6, 6}).y();
    CHECK(back.x() - front.x() > 0.25 * height);
    CHECK(front.y() - back.y() > 0.55 * height);
    const auto phase = QLineF(chart.project({0, 0, 6}), front).length();
    CHECK(phase < 5.5 * QLineF(front, back).length());
    for (float x : {0.0f, 6.0f}) {
        for (float y : {0.0f, 6.0f}) {
            for (float z : {0.0f, 6.0f}) {
                const auto clip = m.projection * m.view * QVector4D(x, y, z, 1.0f);
                CHECK(clip.w() > 0 && std::abs(clip.z()) < clip.w());
                CHECK(std::abs(clip.x()) < clip.w() && std::abs(clip.y()) < clip.w());
            }
        }
    }
}

void checkPulseStyle(bool render) {
    using Mode = ProGraphics::PRPSChart::PulseColorMode;
    LayoutProbe chart;
    CHECK(chart.pulseColorMode() == Mode::Classic && chart.pulseLineWidth() == 0.f);
    chart.setPulseColorMode(Mode::Gradient);
    chart.setPulseLineWidth(3.f);
    chart.setAdaptiveLayoutEnabled(true);
    chart.setPulseColorMode(static_cast<Mode>(99));
    for (float width : {-1.f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
        chart.setPulseLineWidth(width);
    CHECK(chart.pulseColorMode() == Mode::Gradient && chart.pulseLineWidth() == 3.f);
    CHECK(chart.setStaticEvents(ProGraphics::PRPSEventSnapshot::prepare({})));
    chart.setAdaptiveLayoutEnabled(false);
    CHECK(chart.pulseColorMode() == Mode::Gradient && chart.pulseLineWidth() == 3.f);
    chart.useRealtimeData();
    chart.setAdaptiveLayoutEnabled(true);
    CHECK(chart.pulseColorMode() == Mode::Gradient && chart.pulseLineWidth() == 3.f);
    if (!render) return;

    chart.pause(false);
    chart.setFixedRange(-80, 0);
    chart.setPhasePoint(8);
    chart.setDisplayLineCount(0);
    chart.setFormat(ProGraphics::chartSurfaceFormat());
    chart.setAttribute(Qt::WA_DontShowOnScreen);
    chart.resize(760, 420);
    chart.show();
    QApplication::processEvents();
    CHECK(chart.isValid());
    chart.addCycleData({-80, -50, -40, -30, -20, -10, 0, -80});
    const auto gradient = chart.grabFramebuffer();
    chart.setPulseColorMode(Mode::Classic);
    const auto classic = chart.grabFramebuffer();
    CHECK(!classic.isNull() && classic != gradient);
    chart.setPulseLineWidth(1.f);
    CHECK(chart.grabFramebuffer() != classic);
    chart.setPulseLineWidth(3.f);

    // 在每根竖线的上下两段读取实际像素，与原版 HSV 按峰值着色的结果比较。
    for (int i = 1; i <= 6; ++i) {
        const float height = (i + 2) / 8.f;
        const auto expected = ProGraphics::calculateColor(height);
        for (float part : {0.25f, 0.75f}) {
            const auto point = chart.project({6.f * i / 8, 6.f * height * part, 6.f}) * chart.devicePixelRatioF();
            bool match = false;
            for (int x = int(point.x()) - 2; x <= int(point.x()) + 2; ++x) {
                const auto actual = classic.pixelColor(x, int(point.y()));
                match |= std::abs(actual.redF() - expected.x()) < .005 &&
                         std::abs(actual.greenF() - expected.y()) < .005 &&
                         std::abs(actual.blueF() - expected.z()) < .005;
            }
            CHECK(match);
        }
    }
    chart.setPulseColorMode(Mode::Gradient);
    CHECK(chart.grabFramebuffer() == gradient);
}

// Run with --gl on a native platform with OpenGL 4.1. The normal CTest uses offscreen.
void checkStaticEventReuse() {
    LayoutProbe chart;
    chart.setFormat(ProGraphics::chartSurfaceFormat());
    chart.setAttribute(Qt::WA_DontShowOnScreen);
    chart.resize(640, 480);
    chart.setAdaptiveLayoutEnabled(true);
    chart.show();
    QApplication::processEvents();
    CHECK(chart.isValid());
    chart.setRenderProfilingEnabled(true);

    ProGraphics::PRPSEventSequenceData data;
    data.events.push_back({270.0, -17.5, 0.5, 123});
    const auto checkFirst = [&] {
        const auto hit = chart.pickStaticEvent(chart.project({4.5f, 2.25f, 3.0f}), 0.5);
        CHECK(hit && hit->index == 0 && hit->event.sourceEventId == 123);
    };
    const auto first = ProGraphics::PRPSEventSnapshot::prepare(data);
    CHECK(first && chart.setStaticEvents(first));
    CHECK(chart.setStaticEvents(first)); // First upload still pending.
    const auto image = chart.grabFramebuffer();
    CHECK(!image.isNull() && chart.renderDiagnostics().staticUploads == 1);
    chart.dragRight({36, -24});
    CHECK(chart.grabFramebuffer() != image);
    checkFirst();
    chart.dragRight({-36, 24});
    CHECK(chart.grabFramebuffer() == image);
    CHECK(chart.pulseLineWidth() == 0.f);
    chart.setPulseColorMode(ProGraphics::PRPSChart::PulseColorMode::Gradient);
    CHECK(chart.grabFramebuffer() != image);
    chart.setPulseColorMode(ProGraphics::PRPSChart::PulseColorMode::Classic);
    chart.setPulseLineWidth(4.f);
    CHECK(chart.grabFramebuffer() != image);
    chart.setPulseLineWidth(0.f);
    CHECK(chart.grabFramebuffer() == image && chart.renderDiagnostics().staticUploads == 1);
    checkFirst();
    CHECK(chart.setStaticEvents(first));
    CHECK(chart.grabFramebuffer() == image);
    CHECK(chart.renderDiagnostics().staticSubmissions == 3);
    CHECK(chart.renderDiagnostics().staticUploads == 1);
    checkFirst();

    data.events.front() = {90.0, -35.0, 0.5, 456};
    const auto second = ProGraphics::PRPSEventSnapshot::prepare(data);
    CHECK(second && chart.setStaticEvents(second));
    CHECK(chart.grabFramebuffer() != image && chart.renderDiagnostics().staticUploads == 2);
    const auto hit = chart.pickStaticEvent(chart.project({1.5f, 1.5f, 3.0f}), 0.5);
    CHECK(hit && hit->event.sourceEventId == 456);
    chart.clearStaticEvents();
    CHECK(chart.grabFramebuffer() != image && !chart.staticEvents());
    CHECK(chart.setStaticEvents(first));
    CHECK(chart.grabFramebuffer() == image && chart.renderDiagnostics().staticUploads == 3);
    chart.useRealtimeData();
    CHECK(chart.grabFramebuffer() != image && !chart.staticEvents());
    CHECK(chart.setStaticEvents(first));
    CHECK(chart.grabFramebuffer() == image && chart.renderDiagnostics().staticUploads == 4);
    checkFirst();
    chart.resize(736, 184);
    QApplication::processEvents();
    const auto shortFrame = chart.grabFramebuffer();
    CHECK(!shortFrame.isNull() && chart.grabFramebuffer() == shortFrame);
    CHECK(chart.renderDiagnostics().staticUploads == 4);
    checkFirst();
}

void checkPicking(const LayoutProbe& chart) {
    // The minimum sequence is at the front (z=6), so 25% is z=4.5.
    const auto hit = chart.pickStaticEvent(chart.project({4.5f, 2.25f, 4.5f}), 0.5);
    CHECK(hit && hit->index == 0 && hit->event.sourceEventId == 123);
}

template<class Chart>
void checkFixedWindow(int capacity) {
    Chart chart;
    chart.setPhasePoint(2);
    chart.setFixedRange(-70, 0);
    for (int i = 0; i < 11; ++i) chart.addCycleData({-500, 500});
    chart.addCycleData({-60, 18});
    for (int i = 1; i < capacity; ++i) chart.addCycleData({-41, -40});
    ProGraphics::DynamicRange::DynamicRangeConfig cfg;
    cfg.shrinkDelayMs = 0;
    cfg.bufferRatio = 0;
    chart.setAutoRange(cfg);
    auto range = chart.getCurrentRange();
    CHECK(range.first <= -60 && range.first > -500);
    CHECK(range.second >= 18 && range.second < 500);
    chart.addCycleData({-41, -40});
    range = chart.getCurrentRange();
    CHECK(range.first > -60 && range.second < -30);
    chart.setFixedRange(-55, -10);
    chart.addCycleData({-80, 20});
    chart.setAdaptiveRange(-50, -20, cfg);
    range = chart.getCurrentRange();
    CHECK(range.first <= -80 && range.second >= 20);
}

void loadSnapshot(ProGraphics::PRPDChart& chart) {
    ProGraphics::PRPDHistogramData data;
    data.phaseBins = data.amplitudeBins = 1;
    data.phaseEdges = {0, 360};
    data.amplitudeEdges = {-70, 0};
    data.counts = {1};
    CHECK(chart.setStaticHistogram(ProGraphics::PRPDHistogramSnapshot::prepare(std::move(data))));
}

void loadSnapshot(ProGraphics::PRPSChart& chart) {
    ProGraphics::PRPSEventSequenceData data;
    data.events.push_back({90, -40, 0.5, 1});
    CHECK(chart.setStaticEvents(ProGraphics::PRPSEventSnapshot::prepare(std::move(data))));
}

template<class Chart>
void checkRangeTransitions() {
    using Mode = typename Chart::RangeMode;
    Chart chart;
    chart.setPhasePoint(2);
    chart.setAdaptiveLayoutEnabled(true);
    int changes = 0;
    QObject::connect(&chart, &Chart::rangeChanged, [&](float lo, float hi) {
        ++changes;
        CHECK(chart.getCurrentRange() == std::make_pair(lo, hi));
        if (chart.dataMode() == ProGraphics::ChartDataMode::Realtime) {
            const auto& ticks = chart.config().ticks.y.range;
            CHECK(ticks.min == lo && ticks.max == hi && ticks.step > 0);
        }
    });
    chart.setFixedRange(-10, -60);
    chart.setFixedRange(-60, -10);
    chart.setAdaptiveRange(-50, std::numeric_limits<float>::infinity());
    CHECK(changes == 1 && chart.getRangeMode() == Mode::Fixed);
    CHECK(chart.getConfiguredRange() == std::make_pair(-60.f, -10.f));
    chart.addCycleData({-90, 20});
    chart.setHardLimits(-55, -15);
    CHECK(changes == 1 && chart.isHardLimitsEnabled());
    chart.switchToAutoRange();
    CHECK(changes == 2 && chart.getRangeMode() == Mode::Auto);
    CHECK(chart.getCurrentRange() == chart.getHardLimits());
    CHECK(chart.getConfiguredRange() == std::make_pair(-60.f, -10.f));
    chart.enableHardLimits(false);
    CHECK(changes == 3 && chart.getCurrentRange().first <= -90 && chart.getCurrentRange().second >= 20);

    chart.resetData();
    CHECK(chart.getCurrentRange() == chart.getConfiguredRange());
    chart.setAdaptiveRange(-50, -20);
    chart.addCycleData({-45, -25});
    const auto realtime = chart.getCurrentRange();
    CHECK(realtime == std::make_pair(-50.f, -20.f));
    const int before = changes;
    loadSnapshot(chart);
    CHECK(chart.getRangeMode() == Mode::Fixed);
    CHECK(chart.getConfiguredRange() == std::make_pair(-70.f, 0.f));
    chart.setFixedRange(-100, 100);
    CHECK(changes == before + 1);
    chart.useRealtimeData();
    CHECK(changes == before + 2 && chart.getRangeMode() == Mode::Adaptive);
    CHECK(chart.getCurrentRange() == realtime && chart.getConfiguredRange() == realtime);

    // 通知发出后不能再用默认步长覆盖调用方在槽中设定的刻度。
    chart.setFixedRange(-100, 100);
    const auto connection = QObject::connect(&chart, &Chart::rangeChanged, [&](float lo, float hi) {
        chart.setTicksRange('y', lo, hi, 3.f);
    });
    chart.setAutoRange();
    QObject::disconnect(connection);
    CHECK(chart.config().ticks.y.range.step == 3.f);
    ProGraphics::DynamicRange::DynamicRangeConfig config;
    config.targetTickCount = 10;
    chart.updateAutoRangeConfig(config);
    CHECK(chart.config().ticks.y.range.step != 3.f);
}

void checkCustomAxes() {
    LayoutProbe chart;
    chart.setViewport(1000, 550);
    chart.setAdaptiveLayoutEnabled(true);
    CHECK(chart.config().axis.enabled && !chart.config().grid.yz.visible);
    chart.setTicksRange('z', 0, 72, 12);
    chart.setTicksFormatter('z', [](float v) { return QString("t%1").arg(v); });
    CHECK(chart.texts().contains("t72"));
    chart.setAxisVisible('z', false);
    CHECK(!chart.texts().contains("t72"));
    chart.setAxisVisible('z', true);
    ProGraphics::PRPSEventSequenceData data;
    data.sequence = {1e12, 1e12 + 50, "N", ""};
    data.events.push_back({0, -52, 1e12 + 35, 5});
    CHECK(chart.setStaticEvents(ProGraphics::PRPSEventSnapshot::prepare(std::move(data))));
    CHECK(!chart.config().grid.yz.visible);
    const auto text = chart.texts();
    CHECK(text.contains("1000000000050") && text.contains("1000000000010"));
    CHECK(!text.contains("t72"));
    chart.setAdaptiveLayoutEnabled(false);
    CHECK(chart.config().axis.z.visible);
    chart.useRealtimeData();
    CHECK(!chart.config().axis.enabled);
    CHECK(!chart.config().axis.z.visible);
    CHECK(!chart.config().grid.yz.visible);
    chart.setAdaptiveLayoutEnabled(true);
    CHECK(chart.texts().contains("t72"));
    chart.setGridVisible("yz", true);
    chart.setAdaptiveLayoutEnabled(false);
    chart.setAdaptiveLayoutEnabled(true);
    CHECK(chart.config().grid.yz.visible);
}

// A large snapshot uses the spatial index. Duplicating the small exhaustive set must never
// change a pick, including equal-depth ties or points on an index cell boundary.
void checkIndexedPicking() {
    ProGraphics::PRPSEventSequenceData data;
    for (unsigned i = 0; i < 256; ++i) {
        data.events.push_back({360.0 * (i % 17) / 16, -70.0 + 70.0 * ((i * 19) % 32) / 31,
                               double((i * 23) % 33) / 32, i});
    }
    LayoutProbe small, large;
    CHECK(small.setStaticEvents(ProGraphics::PRPSEventSnapshot::prepare(data)));
    const auto block = data.events;
    for (int i = 0; i < 32; ++i) data.events.insert(data.events.end(), block.begin(), block.end());
    CHECK(large.setStaticEvents(ProGraphics::PRPSEventSnapshot::prepare(std::move(data))));
    int hits = 0;
    for (bool adaptive : {false, true}) {
        for (auto* chart : {&small, &large}) {
            chart->setAdaptiveLayoutEnabled(adaptive);
            chart->setViewport(760, 380);
        }
        for (int turn = 0; turn < 3; ++turn) {
            for (int i = 0; i < 140; ++i) {
                const QPointF p((31 * i) % 760, (89 * i) % 380);
                const double tolerance = i % 3 == 0 ? 0.5 : 6.0;
                const auto expected = small.pickStaticEvent(p, tolerance);
                const auto actual = large.pickStaticEvent(p, tolerance);
                CHECK(bool(expected) == bool(actual));
                if (expected) {
                    CHECK(expected->index == actual->index);
                    CHECK(expected->event.sourceEventId == actual->event.sourceEventId);
                    ++hits;
                }
            }
            small.rotateAndZoom();
            large.rotateAndZoom();
        }
    }
    CHECK(hits > 40);
}
} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    checkFixedWindow<ProGraphics::PRPDChart>(ProGraphics::PRPDConstants::MAX_CYCLES);
    checkFixedWindow<ProGraphics::PRPSChart>(ProGraphics::PRPSConstants::MAX_LINE_GROUPS);
    checkRangeTransitions<ProGraphics::PRPDChart>();
    checkRangeTransitions<ProGraphics::PRPSChart>();
    checkCustomAxes();
    checkRightDrag();
    checkIndexedPicking();
    LayoutProbe chart;
    chart.setFixedRange(-70, 0);
    chart.setViewport(320, 640);
    CHECK(!chart.isAdaptiveLayoutEnabled());
    const auto original = chart.camera();
    CHECK(chart.chartMatrices().view == original.getViewMatrix());
    chart.setTicksOffset('x', {0, 0, 0.75f});
    checkLargeEventPicking();
    chart.setAdaptiveLayoutEnabled(true);
    CHECK(chart.isAdaptiveLayoutEnabled());
    checkFraming(chart);
    chart.setViewport(762, 326);
    chart.checkLabels();
    const double wall = chart.project({0, 0, 0}).y() - chart.project({0, 6, 0}).y();
    CHECK(wall > 138 && wall < 145);
    double lastWidth = 0;
    for (int width : {300, 600, 760, 900}) {
        chart.setViewport(width, 300);
        checkFraming(chart);
        const double phaseWidth = chart.project({6, 0, 6}).x() - chart.project({0, 0, 6}).x();
        CHECK(phaseWidth > lastWidth);
        lastWidth = phaseWidth;
    }
    chart.setViewport(1500, 300);
    checkFraming(chart);
    const auto cappedWidth = chart.project({6, 0, 6}).x() - chart.project({0, 0, 6}).x();
    CHECK(std::abs(cappedWidth - lastWidth) < 0.01);
    chart.setViewport(736, 184);
    checkFraming(chart);

    ProGraphics::PRPSEventSequenceData data;
    data.events.push_back({270.0, -17.5, 0.25, 123});
    const auto snapshot = ProGraphics::PRPSEventSnapshot::prepare(std::move(data));
    CHECK(chart.setStaticEvents(snapshot));
    checkPicking(chart);
    chart.rotateAndZoom();
    const auto rotated = chart.camera();
    chart.setAdaptiveLayoutEnabled(true);
    chart.setViewport(800, 450);
    CHECK(chart.camera().getViewMatrix() == rotated.getViewMatrix());
    checkPicking(chart);
    chart.resetCameraToOptimalView();
    checkFraming(chart);
    checkPicking(chart);
    chart.setAdaptiveLayoutEnabled(false);
    CHECK(chart.staticEvents() == snapshot);
    chart.setAdaptiveLayoutEnabled(true);
    checkPicking(chart);
    chart.useRealtimeData();
    CHECK(chart.isAdaptiveLayoutEnabled());
    CHECK(chart.config().ticks.x.offset == QVector3D(0, 0, 0.75f));
    chart.setAdaptiveLayoutEnabled(false);
    CHECK(!chart.isAdaptiveLayoutEnabled());
    CHECK(chart.chartMatrices().view == original.getViewMatrix());
    CHECK(chart.camera().getFov() == original.getFov());
    CHECK(std::abs(chart.camera().getAspectRatio() - 800.0f / 450.0f) < 1e-5f);
    CHECK(chart.config().ticks.x.offset == QVector3D(0, 0, 0.75f));

    checkDisplayLineCount(app.arguments().contains("--gl"));
    checkPulseStyle(app.arguments().contains("--gl"));
    chart.setDisplayMode(ProGraphics::Coordinate3D::DisplayMode3D::BestFit);
    chart.rotateAndZoom();
    const auto manualView = chart.chartMatrices().view;
    chart.setAdaptiveLayoutEnabled(true);
    chart.setAdaptiveLayoutEnabled(false);
    CHECK(chart.chartMatrices().view == manualView);
    if (app.arguments().contains("--gl")) checkStaticEventReuse();
}

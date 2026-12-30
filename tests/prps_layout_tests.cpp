#include "prographics/charts/prps/prps.h"
#include <QApplication>
#include <cmath>
#include <cstdlib>
#include <iostream>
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

    void rotateAndZoom() {
        viewCamera().orbit(50.0f, -30.0f);
        viewCamera().zoom(2.0f);
    }

    QPointF project(const QVector3D& point) const {
        const auto m = chartMatrices();
        const auto ndc = m.projection * m.view * point;
        return {(1.0 + ndc.x()) * width() / 2, (1.0 - ndc.y()) * height() / 2};
    }

    void checkTickSpacing() const {
        ProGraphics::AxisTicks::Config ticks;
        ticks.size = config().size;
        layoutAxisTicks(ticks);
        const QVector3D phase(3, 0, 6), amplitude(0, 3, 0);
        const double below = project(phase + ticks.x.offset).y() - project(phase).y();
        const double left = project(amplitude).x() - project(amplitude + ticks.y.offset).x();
        CHECK(below > 10 && below < 20);
        CHECK(left > 4 && left < 12);
    }
};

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
    CHECK(std::abs(yScale - zScale) < 1e-5f);
    CHECK(aspect > 1.0f ? xScale > yScale : std::abs(xScale - yScale) < 1e-5f);
    chart.checkTickSpacing();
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
}

void checkPicking(const LayoutProbe& chart) {
    // Midpoint of the event at 75% phase, 75% height and 25% sequence.
    const auto hit = chart.pickStaticEvent(chart.project({4.5f, 2.25f, 1.5f}), 0.5);
    CHECK(hit && hit->index == 0 && hit->event.sourceEventId == 123);
}
} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    LayoutProbe chart;
    chart.setViewport(320, 640);
    CHECK(!chart.isAdaptiveLayoutEnabled());
    const auto original = chart.camera();
    CHECK(chart.chartMatrices().view == original.getViewMatrix());
    chart.setTicksOffset('x', {0, 0, 0.75f});
    checkLargeEventPicking();
    chart.setAdaptiveLayoutEnabled(true);
    CHECK(chart.isAdaptiveLayoutEnabled());
    checkFraming(chart);
    double lastWidth = 0;
    for (int width : {300, 600, 900, 1500}) {
        chart.setViewport(width, 300);
        checkFraming(chart);
        const double phaseWidth = chart.project({6, 0, 6}).x() - chart.project({0, 0, 6}).x();
        CHECK(phaseWidth > lastWidth);
        lastWidth = phaseWidth;
    }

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
    chart.setDisplayMode(ProGraphics::Coordinate3D::DisplayMode3D::BestFit);
    chart.rotateAndZoom();
    const auto manualView = chart.chartMatrices().view;
    chart.setAdaptiveLayoutEnabled(true);
    chart.setAdaptiveLayoutEnabled(false);
    CHECK(chart.chartMatrices().view == manualView);
    if (app.arguments().contains("--gl")) checkStaticEventReuse();
}

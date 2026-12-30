#include <QAction>
#include <QApplication>
#include <QOpenGLContext>
#include <QToolBar>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include "prographics/charts/line/line_chart.h"
#include "prographics/charts/prpd/prpd.h"
#include "prographics/charts/prps/prps.h"

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::cerr << __LINE__ << ": " << #condition << '\n';                                                       \
            std::exit(EXIT_FAILURE);                                                                                   \
        }                                                                                                              \
    } while (false)

namespace {
using namespace ProGraphics;

void checkLineTheme() {
    LineChart chart;
    LineChart other;
    CHECK(!chart.theme() && !other.theme());
    chart.setRenderProfilingEnabled(true);
    chart.resize(900, 480);
    LineChart::Series first;
    first.id    = "A";
    first.color = Qt::red;
    first.y     = {0, 1, 0};
    auto second = first;
    second.id   = "B";
    CHECK(chart.setSeries({first, second}));
    CHECK(chart.setViewRange({0, 2}, {-1, 2}));
    chart.setLegendEnabled(true);
    auto* legend = chart.findChild<QToolBar*>();
    CHECK(legend && legend->actions().size() == 2);
    auto* hidden = legend->actions().last();
    hidden->trigger();
    CHECK(!hidden->isChecked());
    chart.setCursorsEnabled(true);
    CHECK(chart.setCursor(0, "A", 1));
    int changes = 0;
    QObject::connect(&chart, &BaseGLWidget::themeChanged, [&] { ++changes; });
    auto theme            = ChartTheme::light();
    theme.tickFontSize    = 13;
    theme.titleFontSize   = 15;
    theme.fontFamily      = "Arial";
    theme.panelBackground = QColor(212, 232, 251);
    chart.resetRenderDiagnostics();
    CHECK(chart.setTheme(theme));
    CHECK(chart.config().ticks.x.style.color == theme.tickText);
    CHECK(chart.config().ticks.y.style.fontSize == 13 && chart.config().names.x.style.fontSize == 15);
    CHECK(legend->styleSheet().contains(theme.panelBackground.name(QColor::HexArgb)));
    CHECK(chart.renderDiagnostics().coordinateConfigs == 1);
    CHECK(chart.setTheme(theme) && changes == 1 && chart.renderDiagnostics().coordinateConfigs == 1);
    auto invalid = theme;
    invalid.axis = QColor();
    CHECK(!chart.setTheme(invalid));
    invalid              = theme;
    invalid.tickFontSize = -1;
    CHECK(!chart.setTheme(invalid) && chart.theme() == theme && changes == 1);
    theme.cursorA = Qt::green;
    CHECK(chart.setTheme(theme) && changes == 2 && chart.renderDiagnostics().coordinateConfigs == 1);
    CHECK(chart.setTheme(ChartTheme::dark()));
    CHECK(chart.config().ticks.y.style.fontSize == 13);
    CHECK(!other.theme() && chart.series().first().color == Qt::red);
    CHECK(!hidden->isChecked() && chart.cursor(0) && chart.cursor(0)->index == 1);
    CHECK(chart.xRange().min == 0 && chart.xRange().max == 2 && chart.yRange().min == -1);
}

void checkPanels() {
    LineChart chart;
    CHECK(chart.setPanelGrid(1, 2));
    chart.setLinkedAxes(Qt::Horizontal);
    CHECK(chart.setPanelRange(0, {0, 10}, {-3, 4}));
    const auto left = chart.panelRange(0), right = chart.panelRange(1);
    CHECK(chart.setTheme(ChartTheme::light()));
    CHECK(chart.panelRange(0) == left && chart.panelRange(1) == right);
}

void showForRendering(BaseGLWidget& chart) {
    chart.setFormat(chartSurfaceFormat());
    chart.setAttribute(Qt::WA_DontShowOnScreen);
    chart.resize(800, 460);
    chart.show();
    QApplication::processEvents();
    CHECK(chart.isValid());
    chart.setRenderProfilingEnabled(true);
}

// 真实 GL 上下文。先预热，再检查重复设置、往返换色和数据重传。
void checkFrames(BaseGLWidget& chart) {
    CHECK(chart.setTheme(ChartTheme::light()));
    const auto light = chart.grabFramebuffer();
    CHECK(!light.isNull() && light.pixelColor(0, 0).rgb() == ChartTheme::light().background.rgb());
    chart.resetRenderDiagnostics();
    for (int i = 0; i < 100; ++i)
        CHECK(chart.setTheme(ChartTheme::light()));
    CHECK(chart.grabFramebuffer() == light);
    CHECK(chart.renderDiagnostics().coordinateConfigs == 0);
    CHECK(chart.renderDiagnostics().textCacheRebuilds == 0);
    CHECK(chart.setTheme(ChartTheme::dark()));
    const auto dark = chart.grabFramebuffer();
    CHECK(!dark.isNull() && dark.pixelColor(0, 0).rgb() == ChartTheme::dark().background.rgb());
    CHECK(chart.setTheme(ChartTheme::light()));
    CHECK(chart.grabFramebuffer() == light);
    const auto& metrics = chart.renderDiagnostics();
    CHECK(metrics.staticUploads == 0 && metrics.coordinateConfigs == 2);
    std::cout << chart.metaObject()->className() << " 100 repeats + 2 changes: configs=" << metrics.coordinateConfigs
              << " staticUploads=" << metrics.staticUploads << '\n';
}

void checkSnapshots(bool render) {
    PRPDChart pd;
    PRPSChart ps;
    pd.setAdaptiveLayoutEnabled(true);
    ps.setAdaptiveLayoutEnabled(true);
    pd.setFixedRange(-85, -5);
    ps.setFixedRange(-85, -5);
    const auto original = pd.getCurrentRange();
    pd.setAmplitudeLines({AmplitudeLine{-42, {1, 0, 0, 1}}});
    PRPDHistogramData data;
    data.phaseBins = data.amplitudeBins = 1;
    data.phaseEdges                     = {0, 360};
    data.amplitudeEdges                 = {-70, 0};
    data.counts                         = {123};
    CHECK(pd.setStaticHistogram(PRPDHistogramSnapshot::prepare(std::move(data))));
    PRPSEventSequenceData events;
    events.events.push_back({90, -35, 0.5, 123});
    CHECK(ps.setStaticEvents(PRPSEventSnapshot::prepare(std::move(events))));
    if (render) {
        showForRendering(pd);
        showForRendering(ps);
        const bool shared = QOpenGLContext::areSharing(pd.context(), ps.context());
        if (QApplication::arguments().contains("--shared"))
            CHECK(shared);
        std::cout << "Windows share GL objects: " << shared << '\n';
    }
    const auto view       = ps.camera().getViewMatrix();
    const auto projection = ps.camera().getProjectionMatrix();
    const auto theme      = ChartTheme::light();
    CHECK(pd.setTheme(theme) && ps.setTheme(theme));
    CHECK(pd.getCurrentRange() == std::make_pair(-70.f, 0.f));
    CHECK(ps.config().ticks.z.style.color == theme.tickText);
    CHECK(pd.staticColorLegend()->colorScale().maximum() == 123);
    CHECK(pd.config().ticks.x.formatter && ps.config().ticks.z.formatter);
    if (render) {
        checkFrames(pd);
        checkFrames(ps);
        // 两个顶层窗口交替使用独立的着色器和参考线缓冲，即使 OpenGL 对象编号重合。
        const auto distribution = pd.grabFramebuffer();
        const auto sequence     = ps.grabFramebuffer();
        ps.setPhaseAmplitudePlaneLines({PhaseAmplitudePlaneLine{-20, {1, 0, 0, 1}}});
        CHECK(ps.grabFramebuffer() != sequence);
        CHECK(pd.grabFramebuffer() == distribution);
        ps.clearPhaseAmplitudePlaneLines();
        CHECK(ps.grabFramebuffer() == sequence);
        CHECK(pd.grabFramebuffer() == distribution);
        CHECK(pd.staticColorLegend()->grab().toImage().pixelColor(1, 1).rgb() == theme.panelBackground.rgb());
    }
    CHECK(ps.camera().getViewMatrix() == view && ps.camera().getProjectionMatrix() == projection);
    pd.useRealtimeData();
    ps.useRealtimeData();
    CHECK(pd.config().ticks.x.style.color == theme.tickText && ps.config().names.z.style.color == theme.titleText);
    CHECK(!pd.config().ticks.x.formatter && !ps.config().ticks.z.formatter);
    CHECK(pd.getCurrentRange() == original && ps.getCurrentRange() == original);
    CHECK(pd.amplitudeLines().front().color == QVector4D(1, 0, 0, 1));
    if (render) {
        Grid::SineWaveConfig wave(true, {1, 0, 0, 1});
        CHECK(wave.thickness == 2 && wave.amplitude == 1);
        for (const auto& plane : {"xz", "yz"}) {
            ps.setGridVisible(plane, true);
            const auto before = ps.grabFramebuffer();
            ps.setGridSineWaveConfig(plane, wave);
            CHECK(ps.grabFramebuffer() != before);
        }
    }
}

void checkLineFrames() {
    LineChart         chart;
    LineChart::Series line;
    line.id = "A";
    line.y  = {0, 1, 0};
    CHECK(chart.setSeries({line}));
    showForRendering(chart);
    const auto uploads = chart.dataUploadCount();
    CHECK(uploads > 0);
    checkFrames(chart);
    CHECK(chart.dataUploadCount() == uploads);
    std::cout << "LineChart extra series uploads: " << chart.dataUploadCount() - uploads << '\n';
}
} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--shared")
            QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    }
    QSurfaceFormat::setDefaultFormat(ProGraphics::chartSurfaceFormat());
    QApplication app(argc, argv);
    checkLineTheme();
    checkPanels();
    const bool render = app.arguments().contains("--gl");
    checkSnapshots(render);
    if (render)
        checkLineFrames();
}

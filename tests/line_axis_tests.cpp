#include <QApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include "prographics/charts/line/line_chart.h"

#define CHECK(v)                                                                                                       \
    do {                                                                                                               \
        if (!(v)) {                                                                                                    \
            std::cerr << __LINE__ << ": " << #v << "\n";                                                               \
            std::exit(1);                                                                                              \
        }                                                                                                              \
    } while (false)
namespace {
using Chart  = ProGraphics::LineChart;
using Axis   = Chart::AxisOptions;
using Format = Chart::AxisFormat;
using Unit   = Chart::TimeUnit;
const Axis logAxis{Chart::AxisScale::Log10};

void near(double v, double expected) {
    if (!(std::abs(v - expected) < 1e-7 * std::max(1., std::abs(expected)))) {
        std::cerr << v << " != " << expected << "\n";
        std::exit(1);
    }
}
Chart::Series positive() {
    Chart::Series s;
    s.id    = "A";
    s.color = QColor("#ff2a82");
    s.x     = {1, 10, 100, 1000};
    s.y     = {1, 100, 10, 1000};
    return s;
}
void prepare(Chart& c) {
    c.resize(970, 560);
    CHECK(c.setSeries({positive()}));
    CHECK(c.setAxisOptions(Qt::Horizontal, logAxis));
    CHECK(c.setAxisOptions(Qt::Vertical, logAxis));
    CHECK(c.yRange().min > 0 && c.yRange().max >= 1000);
    CHECK(c.setViewRange({1, 1000}, {1, 1000}));
}
void mouse(Chart& c, QEvent::Type type, QPointF pos) {
    const auto  button  = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
    const auto  buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent e(type, pos, c.mapToGlobal(pos), button, buttons, Qt::NoModifier);
    QApplication::sendEvent(&c, &e);
}
void key(Chart& c, Qt::Key k) {
    QKeyEvent e(QEvent::KeyPress, k, Qt::NoModifier);
    QApplication::sendEvent(&c, &e);
}
void coordinates() {
    Chart c;
    prepare(c);
    const auto p    = *c.mapFromChart({10, 100});
    const auto plot = c.plotRect();
    near(p.x(), plot.left() + plot.width() / 3);
    near(p.y(), plot.top() + plot.height() / 3);
    CHECK(!c.mapFromChart({0, 1}) && !c.mapFromChart({1, -1}));
    near(c.mapToChart(p)->x(), 10);
    near(c.mapToChart(p)->y(), 100);
    CHECK(c.sampleAt(p) && c.sampleAt(p)->index == 1);
    CHECK(!c.setYRange({0, 100}) && !c.setXRange({-1, 100}));
    CHECK(!c.appendSamples({{"A", {0}, {2000}}}));
    CHECK(!c.appendSamples({{"A", {-1}, {2000}}}));
    auto invalid = positive();
    invalid.x[0] = 0;
    CHECK(!c.setSeries({invalid}) && c.sampleCount("A") == 4);
    CHECK(!c.zoomToRect({-2, 0, 4, 1}) && !c.canUndoView());
    QWheelEvent wheel(p, c.mapToGlobal(p), {}, {0, 120}, {}, {}, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&c, &wheel);
    near(c.mapToChart(p)->x(), 10);
    near(c.mapToChart(p)->y(), 100);
    CHECK(c.undoView());
    const auto end = *c.mapFromChart({100, 10});
    mouse(c, QEvent::MouseButtonPress, p);
    mouse(c, QEvent::MouseMove, end);
    mouse(c, QEvent::MouseButtonRelease, end);
    near(c.mapToChart(end)->x(), 10);
    near(c.mapToChart(end)->y(), 100);
    CHECK(c.undoView());
    c.setSelectionMode(ProGraphics::Coordinate2D::SelectionMode::Rectangle);
    mouse(c, QEvent::MouseButtonPress, p);
    mouse(c, QEvent::MouseMove, end);
    mouse(c, QEvent::MouseButtonRelease, end);
    CHECK(c.selection());
    const auto selected = std::get<QRectF>(*c.selection());
    near(selected.left(), 10);
    near(selected.right(), 100);
    near(selected.top(), 10);
    near(selected.bottom(), 100);
    CHECK(c.setAxisOptions(Qt::Vertical, {}));
    invalid      = positive();
    invalid.y[1] = 0;
    CHECK(c.setSeries({invalid}));
    CHECK(!c.setAxisOptions(Qt::Vertical, logAxis) && c.axisOptions(Qt::Vertical) == Axis{});
    Chart empty;
    CHECK(empty.setAxisOptions(Qt::Horizontal, logAxis));
    CHECK(empty.setAxisOptions(Qt::Vertical, logAxis));
    auto equal = positive();
    equal.x.fill(4);
    equal.y.fill(2);
    CHECK(empty.setSeries({equal}));
    CHECK(empty.xRange().min > 0 && empty.xRange().min < 4 && empty.xRange().max > 4);
    CHECK(empty.sampleAt(*empty.mapFromChart({4, 2})));
    CHECK(empty.setViewRange({1e-240, 1e240}, {1e-180, 1e180}));
    const auto middle = empty.plotRect().center();
    near(empty.mapToChart(middle)->x(), 1);
    near(empty.mapToChart(middle)->y(), 1);
    Chart::Series blank;
    blank.id = "empty";
    CHECK(empty.setSeries({blank}) && !empty.appendSamples({{"empty", {1, 2, 3}}}, 2));
    CHECK(empty.sampleCount("empty") == 0);
}
void formats() {
    Chart c;
    c.resize(1130, 510);
    Axis x;
    x.format = Format::ElapsedTime;
    CHECK(!c.setAxisOptions(Qt::Horizontal, x));
    x.timeUnit  = Unit::Milliseconds;
    x.precision = 3;
    CHECK(c.setAxisOptions(Qt::Horizontal, x));
    CHECK(c.formatAxisValue(Qt::Horizontal, -90061002) == "-25:01:01.002");
    CHECK(c.formatAxisValue(Qt::Horizontal, 59999.9) == "00:01:00.000");
    x.format = Format::DateTimeUtc;
    CHECK(c.setAxisOptions(Qt::Horizontal, x));
    CHECK(c.formatAxisValue(Qt::Horizontal, -1) == "1969-12-31 23:59:59.999");
    x.precision = -1;
    CHECK(c.setAxisOptions(Qt::Horizontal, x));
    CHECK(c.formatAxisValue(Qt::Horizontal, 1704067200123.) == "2024-01-01 00:00:00.123");
    CHECK(c.setXRange({1704067200000., 1704067260000.}));
    const auto ticks = c.config().ticks.x.customTicks;
    CHECK(ticks && ticks->size() >= 2);
    CHECK(ticks->first().text.startsWith("2024-01-01"));
    x.scale = Chart::AxisScale::Log10;
    CHECK(!c.setAxisOptions(Qt::Horizontal, x));
    Axis y;
    y.format     = Format::Fixed;
    y.precision  = 2;
    y.multiplier = 1000;
    y.suffix     = " mV";
    CHECK(c.setAxisOptions(Qt::Vertical, y));
    CHECK(c.formatAxisValue(Qt::Vertical, .125) == "125.00 mV");
    y.format     = Format::Engineering;
    y.multiplier = 1;
    y.suffix.clear();
    CHECK(c.setAxisOptions(Qt::Vertical, y));
    CHECK(c.formatAxisValue(Qt::Vertical, .000123) == "123.00e-6");
    y.format = Format::Scientific;
    CHECK(c.setAxisOptions(Qt::Vertical, y));
    CHECK(c.formatAxisValue(Qt::Vertical, 1e6) == "1.00e+06");
    y.multiplier = 0;
    CHECK(!c.setAxisOptions(Qt::Vertical, y));
}
void markers() {
    Chart c;
    prepare(c);
    int changes = 0;
    QObject::connect(&c, &Chart::annotationsChanged, [&] { ++changes; });
    const Chart::Annotation limit{"L", Qt::Vertical, 100, "limit"};
    CHECK(c.setAnnotations({limit}));
    CHECK(!c.setAnnotations({limit, limit}));
    CHECK(!c.setAnnotations({{"X", Qt::Horizontal, 0}}));
    const auto p = *c.mapFromChart({10, 100}), q = *c.mapFromChart({10, 10});
    mouse(c, QEvent::MouseButtonPress, p);
    mouse(c, QEvent::MouseMove, q);
    key(c, Qt::Key_Escape);
    mouse(c, QEvent::MouseButtonRelease, q);
    CHECK(c.annotations().first() == limit && changes == 1);
    mouse(c, QEvent::MouseButtonPress, p);
    mouse(c, QEvent::MouseMove, q);
    mouse(c, QEvent::MouseButtonRelease, q);
    near(c.annotations().first().value, 10);
    CHECK(changes == 2 && !c.canUndoView());
    key(c, Qt::Key_Escape);
    key(c, Qt::Key_F6);
    key(c, Qt::Key_Up);
    CHECK(c.annotations().first().value > 10 && changes == 3);
    const auto saved = QJsonDocument::fromJson(QJsonDocument(c.saveViewState()).toJson()).object();
    key(c, Qt::Key_Delete);
    CHECK(c.annotations().isEmpty());
    CHECK(c.setAxisOptions(Qt::Horizontal, {}));
    CHECK(c.zoomToRect({2, 4, 5, 6}));
    CHECK(c.restoreViewState(saved) && c.saveViewState() == saved && !c.canUndoView());
    auto bad     = saved;
    bad["views"] = QJsonArray{QJsonArray{1, 2, 0, 1}};
    CHECK(!c.restoreViewState(bad) && c.saveViewState() == saved);
    bad            = saved;
    bad["version"] = 2;
    CHECK(!c.restoreViewState(bad) && c.saveViewState() == saved);
    bad                = saved;
    bad["annotations"] = QJsonArray{QJsonObject{}};
    CHECK(!c.restoreViewState(bad) && c.saveViewState() == saved);
    Chart other;
    auto  raw = positive();
    raw.y[2]  = -1;
    CHECK(other.setSeries({raw}));
    const auto before = other.saveViewState();
    CHECK(!other.restoreViewState(saved) && other.saveViewState() == before);
}
void panels() {
    Chart c;
    c.resize(900, 550);
    CHECK(c.setPanelGrid(2, 1));
    auto b = positive();
    b.id   = "B";
    CHECK(c.setSeries({positive(), b}));
    CHECK(c.setAxisOptions(Qt::Horizontal, logAxis) && c.setAxisOptions(Qt::Vertical, logAxis));
    CHECK(c.setPanelWeights({1, 2}, {1}));
    CHECK(c.setPanelRange(1, {1, 1000}, {1, 1000}));
    const auto p = *c.mapFromPanel(1, {10, 100});
    near(c.mapToPanel(1, p)->y(), 100);
    CHECK(c.sampleAt(p)->seriesId == "B");
    CHECK(c.setAnnotations({{"X", Qt::Horizontal, 10, "event", Qt::red, 1, false}}));
    CHECK(c.maximizePanel(1));
    const auto saved = c.saveViewState();
    CHECK(c.maximizePanel(-1));
    c.setLinkedAxes({});
    CHECK(c.setPanelRange(0, {2, 20}, {3, 30}));
    CHECK(c.restoreViewState(saved) && c.saveViewState() == saved);
    CHECK(c.panelPlotRect(0).isEmpty());
    CHECK(c.setPanelGrid(1, 2) && !c.restoreViewState(saved));
    CHECK(c.setSeries({positive(), b}) && c.setPanelGrid(1, 1));
    CHECK(c.series().isEmpty() && c.panelRange(0).left() > 0 && c.panelRange(0).top() > 0);
    CHECK(c.setSeries({positive()}) && c.panelRange(0).right() >= 1000);
    CHECK(c.setPanelGrid(0, 0) && c.setSeries({positive(), b}) && c.setPanelGrid(1, 1));
    CHECK(c.panelCount() == 1 && c.annotations().isEmpty());
}
bool hasLine(const QImage& frame, QPointF logical) {
    const auto center = (logical * frame.devicePixelRatio()).toPoint();
    for (int j = -3; j <= 3; ++j)
        for (int i = -3; i <= 3; ++i) {
            auto p = center + QPoint(i, j);
            if (!frame.rect().contains(p))
                continue;
            const auto c = frame.pixelColor(p);
            if (c.red() > 200 && c.green() < 100 && c.blue() > 75)
                return true;
        }
    return false;
}
void rendering() {
    Chart c;
    prepare(c);
    c.setAttribute(Qt::WA_DontShowOnScreen);
    c.show();
    QApplication::processEvents();
    CHECK(c.isValid());
    CHECK(hasLine(c.grabFramebuffer(), *c.mapFromChart({10, 100})));
    const auto uploads  = c.dataUploadCount();
    const auto original = c.grab().toImage();
    CHECK(c.setAnnotations({{"X", Qt::Horizontal, 100, "event"}}));
    CHECK(c.grab().toImage() != original);
    CHECK(c.setAnnotations({}) && c.grab().toImage() == original);
    CHECK(c.zoomToRect({2, 2, 200, 300}) && c.undoView());
    CHECK(c.grab().toImage() == original && c.dataUploadCount() == uploads);
    Chart::Series dense;
    dense.id     = "D";
    dense.color  = positive().color;
    dense.xStart = 1;
    dense.y.fill(1, 65536);
    dense.y[99] = 100;
    CHECK(c.setSeries({dense}) && c.setViewRange({1, 65536}, {.5, 200}));
    CHECK(c.setSamplingMode(Chart::SamplingMode::PixelExtrema, 4));
    CHECK(hasLine(c.grabFramebuffer(), *c.mapFromChart({100, 100})));
    CHECK(c.lastDrawStats().drawnSamples < dense.y.size());
    CHECK(c.appendSamples({{"D", {2, 4, 8}}}, 65536));
    CHECK(hasLine(c.grabFramebuffer(), *c.mapFromChart({100, 100})));
    CHECK(c.appendSamples({{"D", {120, 1, 1}}}, 65536));
    CHECK(c.setXRange({65534, 65544}));
    CHECK(hasLine(c.grabFramebuffer(), *c.mapFromChart({65540, 120})));
}
} // namespace
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    if (app.arguments().contains("--gl"))
        rendering();
    else {
        coordinates();
        formats();
        markers();
        panels();
    }
}

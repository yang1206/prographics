#include <QApplication>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include "prographics/charts/line/line_chart_link.h"

#define CHECK(v)                                                                                                       \
    do {                                                                                                               \
        if (!(v)) {                                                                                                    \
            std::cerr << __LINE__ << ": " << #v << "\n";                                                               \
            std::exit(1);                                                                                              \
        }                                                                                                              \
    } while (false)
namespace {
using namespace ProGraphics;
using Chart = LineChart;

void near(double x, double expected) { CHECK(std::abs(x - expected) < 1e-6); }
void mouse(Chart&                c,
           QEvent::Type          t,
           QPointF               pos,
           Qt::MouseButton       button,
           Qt::MouseButtons      held,
           Qt::KeyboardModifiers mods = {}) {
    QMouseEvent e(t, pos, c.mapToGlobal(pos), button, held, mods);
    QApplication::sendEvent(&c, &e);
}
void press(Chart& c, QPointF p, Qt::KeyboardModifiers mods = {}) {
    mouse(c, QEvent::MouseButtonPress, p, Qt::LeftButton, Qt::LeftButton, mods);
}
void drag(Chart& c, QPointF p) { mouse(c, QEvent::MouseMove, p, Qt::NoButton, Qt::LeftButton); }
void release(Chart& c, QPointF p) { mouse(c, QEvent::MouseButtonRelease, p, Qt::LeftButton, {}); }
void key(Chart& c, Qt::Key k, Qt::KeyboardModifiers mods = {}) {
    QKeyEvent e(QEvent::KeyPress, k, mods);
    QApplication::sendEvent(&c, &e);
}
void prepare(Chart& c) {
    c.resize(800, 450);
    Chart::Series s;
    s.id = "A";
    s.y  = {0, 1, 0, 2, 0};
    CHECK(c.setSeries({s}));
    CHECK(c.setViewRange({0, 10}, {-5, 5}));
}

void gestures() {
    Chart c;
    prepare(c);
    CHECK(!c.isCrosshairEnabled() && !c.isBoxZoomEnabled() && !c.canUndoView());
    CHECK(c.viewHistoryLimit() == 32);
    c.setBoxZoomEnabled(true);
    const auto a = *c.mapFromChart({8, 3}), b = *c.mapFromChart({2, -2});
    press(c, a);
    drag(c, b);
    release(c, b);
    near(c.xRange().min, 2);
    near(c.xRange().max, 8);
    near(c.yRange().min, -2);
    near(c.yRange().max, 3);
    key(c, Qt::Key_Z, Qt::ControlModifier);
    CHECK(c.canRedoView() && c.xRange().min == 0 && c.yRange().max == 5);
    key(c, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
    near(c.xRange().min, 2);
    CHECK(c.undoView());
    press(c, a, Qt::ShiftModifier);
    release(c, {b.x(), a.y()});
    near(c.xRange().min, 2);
    CHECK(c.yRange().min == -5 && !c.canRedoView());
    CHECK(c.setYRange({-20, 20}) && c.undoView());
    CHECK(c.xRange().min == 0 && c.yRange().min == -20);
    CHECK(c.setYRange({-5, 5}));
    CHECK(c.setCursor(0, "A", 1));
    press(c, a);
    drag(c, b);
    key(c, Qt::Key_Escape);
    release(c, b);
    CHECK(!c.canUndoView() && c.cursor(0));
    press(c, a);
    drag(c, b);
    QEvent deactivate(QEvent::WindowDeactivate);
    QApplication::sendEvent(&c, &deactivate);
    release(c, b);
    CHECK(!c.canUndoView() && c.xRange().min == 0);
    press(c, a);
    release(c, a + QPointF(1, 1));
    CHECK(!c.canUndoView());
    c.setSelectionMode(Coordinate2D::SelectionMode::Rectangle);
    press(c, a);
    drag(c, b);
    release(c, b);
    CHECK(c.selection() && !c.canUndoView());
    c.setSelectionMode(Coordinate2D::SelectionMode::Disabled);
    c.setCursorsEnabled(true);
    press(c, *c.mapFromChart({3, 2}), Qt::AltModifier);
    release(c, *c.mapFromChart({3, 2}));
    CHECK(c.cursor(0) && c.cursor(0)->index == 3 && !c.canUndoView());
    c.setBoxZoomEnabled(false);
    const auto center = c.plotRect().center();
    press(c, center);
    drag(c, center + QPointF(10, 7));
    drag(c, center + QPointF(20, 12));
    release(c, center + QPointF(20, 12));
    CHECK(c.canUndoView() && c.xRange().min != 0);
    CHECK(c.undoView() && !c.canUndoView());
    QWheelEvent wheel(center, c.mapToGlobal(center), {}, {0, 120}, {}, Qt::ShiftModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&c, &wheel);
    CHECK(c.xRange().min > 0 && c.yRange().min == -5);
    CHECK(c.undoView() && c.xRange().min == 0);
    key(c, Qt::Key_Home);
    CHECK(c.xRange().max == 4 && c.undoView() && c.xRange().max == 10);
    c.setViewHistoryLimit(2);
    for (int i = 1; i < 5; ++i)
        CHECK(c.zoomToRect({double(i), 0, 2, 2}));
    CHECK(c.undoView() && c.undoView() && !c.undoView() && c.xRange().min == 2);
    c.setViewHistoryLimit(0);
    CHECK(!c.canRedoView() && c.zoomToRect({1, 2, 3, 4}) && !c.canUndoView());
    CHECK(!c.zoomToRect({0, 0, 0, 0}) && !c.zoomToRect({0, 0, 1, 1}, Qt::Horizontal, 2));
}

void panels() {
    Chart c;
    c.resize(900, 540);
    CHECK(c.setPanelGrid(2, 1));
    CHECK(c.setPanelRange(0, {0, 10}, {-10, 10}));
    CHECK(c.setPanelRange(1, {0, 10}, {0, 100}));
    const auto oldA = c.panelRange(0), oldB = c.panelRange(1);
    c.setBoxZoomEnabled(true);
    const auto a = *c.mapFromPanel(1, {1, 20}), b = *c.mapFromPanel(1, {6, 80});
    press(c, a);
    drag(c, b);
    release(c, b);
    near(c.panelRange(0).left(), 1);
    near(c.panelRange(0).right(), 6);
    near(c.panelRange(0).top(), -10);
    near(c.panelRange(1).bottom(), 80);
    CHECK(c.undoView() && c.panelRange(0) == oldA && c.panelRange(1) == oldB);
    CHECK(c.redoView());
    c.setLinkedAxes({});
    CHECK(!c.canUndoView() && !c.canRedoView());
    const auto first = c.panelRange(0);
    CHECK(c.zoomToRect({2, 20, 2, 40}, Qt::Horizontal, 1) && c.panelRange(0) == first);
    CHECK(c.setPanelGrid(0, 0) && !c.canUndoView());
}

void measurements() {
    Chart         c;
    Chart::Series s;
    s.id    = "A";
    s.xStep = 2;
    s.y     = {0, 1, 4, 2};
    CHECK(c.setSeries({s}) && c.setCursor(0, "A", 2) && c.setCursor(1, "A", 1));
    c.setAxisName('x', "time", "ms");
    const auto plain = c.cursorMeasurement();
    CHECK(plain && plain->deltaX == -2 && plain->deltaY == -3 && !plain->frequencyHz);
    s.xTimeUnit = Chart::TimeUnit::Milliseconds;
    CHECK(c.setSeries({s}));
    near(*c.cursorMeasurement()->frequencyHz, 500);
    auto b      = s;
    b.id        = "B";
    b.xTimeUnit = Chart::TimeUnit::Microseconds;
    CHECK(c.setSeries({s, b}) && c.setCursor(0, "B", 2));
    CHECK(!c.cursorMeasurement()->frequencyHz);
    CHECK(c.setCursor(1, "B", 2) && !c.cursorMeasurement()->frequencyHz);
    CHECK(c.setCursor(1, "B", 1));
    near(*c.cursorMeasurement()->frequencyHz, 500000);
    CHECK(c.appendSamples({{"B", {3, 4}}}, 4) && !c.cursorMeasurement());
}

void links() {
    Chart a, b, p;
    prepare(a);
    prepare(b);
    p.resize(700, 330);
    CHECK(p.setPanelGrid(1, 2));
    CHECK(p.setPanelRange(0, {0, 10}, {-20, 20}));
    LineChartLink group;
    CHECK(!group.addChart(nullptr) && !group.addChart(&a, {-1, 0}) && !group.addChart(&p));
    CHECK(group.addChart(&a) && !group.addChart(&a));
    CHECK(group.addChart(&b, {-1, .001, 2, 1, 0}));
    CHECK(group.addChart(&p, {0}));
    near(b.xRange().min, -1000);
    near(b.xRange().max, 9000);
    int na = 0, nb = 0, np = 0;
    QObject::connect(&a, &Chart::viewRangeChanged, [&] { CHECK(++na < 20); });
    QObject::connect(&b, &Chart::viewRangeChanged, [&] { CHECK(++nb < 20); });
    QObject::connect(&p, &Chart::viewRangeChanged, [&] { CHECK(++np < 20); });
    CHECK(a.zoomToRect({2, 1, 4, 2}));
    CHECK(na == 1 && nb == 1 && np == 1 && !b.canUndoView() && !p.canUndoView());
    near(b.xRange().min, 1000);
    near(b.xRange().max, 5000);
    CHECK(b.yRange().min == -5 && p.panelRange(1).left() == 2);
    CHECK(a.undoView() && na == 2 && nb == 2 && np == 2);
    CHECK(b.setXRange({1000, 3000}) && a.xRange().min == 2);
    group.setViewAxes(Qt::Horizontal | Qt::Vertical);
    near(b.yRange().max, 2.5);
    group.setViewAxes({});
    CHECK(b.setXRange({0, 5000}) && a.xRange().min == 2);
    for (auto* c : {&a, &b, &p})
        c->setCrosshairEnabled(true);
    int events = 0;
    QObject::connect(&b, &Chart::crosshairChanged, [&] { CHECK(++events < 15); });
    const auto pos = *a.mapFromChart({3, 2});
    mouse(a, QEvent::MouseMove, pos, Qt::NoButton, {});
    CHECK(b.crosshair() && b.crosshair()->axes == Qt::Horizontal && p.crosshair()->panel == 0);
    near(b.crosshair()->position.x(), 2000);
    group.setCrosshairAxes(Qt::Horizontal | Qt::Vertical);
    near(b.crosshair()->position.y(), 1);
    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(&a, &leave);
    CHECK(!a.crosshair() && !b.crosshair() && !p.crosshair());
    CHECK(!a.setCrosshair(Chart::Crosshair{{std::numeric_limits<double>::infinity(), 0}}));
    CHECK(a.setCrosshair(Chart::Crosshair{{3, 2}}));
    CHECK(group.removeChart(&b) && !b.crosshair() && !group.removeChart(&b));
    CHECK(group.removeChart(&a) && !p.crosshair());
    {
        Chart temporary;
        prepare(temporary);
        temporary.setCrosshairEnabled(true);
        CHECK(group.addChart(&temporary));
        CHECK(temporary.setCrosshair(Chart::Crosshair{{1, 1}}) && p.crosshair());
    }
    CHECK(!p.crosshair());
}
void firstDataAfterLink() {
    Chart a, b, grid;
    CHECK(grid.setPanelGrid(1, 2));
    LineChartLink group;
    CHECK(group.addChart(&a) && group.addChart(&b, {-1, .001}) && group.addChart(&grid, {0}));
    Chart::Series s;
    s.id    = "A";
    s.y     = {-3, 3};
    s.xStep = 5;
    CHECK(a.setSeries({s}));
    near(b.xRange().max, 5000);
    s.y     = {100, 250};
    s.xStep = 1000;
    CHECK(b.setSeries({s}) && grid.setSeries({s}));
    CHECK(b.yRange().min < 100 && b.yRange().max > 250);
    CHECK(grid.panelRange(0).top() < 100 && grid.panelRange(0).bottom() > 250);
    near(a.xRange().max, 5);
    near(b.xRange().max, 5000);
    near(grid.panelRange(0).right(), 5);
    CHECK(!a.canUndoView() && !b.canUndoView() && !grid.canUndoView());
    Chart         late;
    LineChartLink second;
    CHECK(second.addChart(&late) && second.addChart(&b));
    near(b.xRange().max, 5000);
    near(late.xRange().max, 5000);
}
void overlay() {
    Chart c;
    prepare(c);
    c.setAttribute(Qt::WA_DontShowOnScreen);
    c.show();
    QApplication::processEvents();
    CHECK(c.isValid());
    const auto original = c.grab().toImage();
    const auto uploads  = c.dataUploadCount();
    c.setCrosshairEnabled(true);
    CHECK(c.setCrosshair(Chart::Crosshair{{4, 2}}));
    const auto marked = c.grab().toImage();
    CHECK(!marked.isNull() && marked != original);
    CHECK(c.setCrosshair({}) && c.grab().toImage() == original);
    c.setBoxZoomEnabled(true);
    const auto center = c.plotRect().center();
    press(c, center);
    drag(c, center + QPointF(100, 90));
    CHECK(c.grab().toImage() != original);
    release(c, center + QPointF(100, 90));
    CHECK(c.canUndoView() && c.undoView());
    CHECK(c.grab().toImage() == original && c.dataUploadCount() == uploads);
}
} // namespace
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    if (app.arguments().contains("--gl"))
        overlay();
    else {
        gestures();
        panels();
        measurements();
        links();
        firstDataAfterLink();
    }
}

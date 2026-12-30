#include "prographics/charts/prpd/prpd.h"

#include <QApplication>
#include <QFocusEvent>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include <QToolTip>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

using ProGraphics::Coordinate2D;
using ProGraphics::PRPDChart;
using Mode = Coordinate2D::SelectionMode;

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "line " << __LINE__ << ": " << #expression << '\n'; std::exit(EXIT_FAILURE); \
} } while (false)

namespace {
void near(double actual, double expected) {
    if (!std::isfinite(actual) || std::abs(actual - expected) > 0.0001) {
        std::cerr << "Expected " << expected << ", got " << actual << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void transparentHistogram() {
    using ProGraphics::PRPDHistogramSnapshot;
    ProGraphics::PRPDHistogramData data;
    data.phaseBins = data.amplitudeBins = 2;
    data.phaseEdges = {0, 180, 360};
    data.amplitudeEdges = {-70, -35, 0};
    data.counts = {0, 0, 0, 0};
    ProGraphics::CountColorOptions colors;
    colors.colorTable = {Qt::transparent};
    colors.maximum = 4;
    const auto empty = PRPDHistogramSnapshot::prepare(data, colors);
    CHECK(empty && empty->empty());
    data.counts = {1, 2, 1, 2};
    const auto hidden = PRPDHistogramSnapshot::prepare(data, colors);
    CHECK(hidden && !hidden->empty() && hidden->data().counts == data.counts);
    colors.colorTable = {Qt::transparent, Qt::transparent, Qt::red};
    const auto below = PRPDHistogramSnapshot::prepare(data, colors);
    CHECK(below && !below->empty() && below->cell(1, 1)->count == 2);
    if (!QApplication::arguments().contains("--gl")) return;
    PRPDChart chart;
    chart.setFormat(ProGraphics::chartSurfaceFormat());
    chart.setAttribute(Qt::WA_DontShowOnScreen);
    chart.resize(640, 480);
    chart.setStaticColorLegendEnabled(false);
    chart.show();
    QApplication::processEvents();
    CHECK(chart.isValid() && chart.setStaticHistogram(hidden));
    const auto blank = chart.grabFramebuffer();
    CHECK(!blank.isNull() && chart.histogramCellAt(chart.plotRect().center()));
    CHECK(chart.setStaticHistogram(below) && chart.grabFramebuffer() == blank);
    data.counts[0] = 3;
    CHECK(chart.setStaticHistogram(PRPDHistogramSnapshot::prepare(data, colors)));
    const auto partial = chart.grabFramebuffer();
    CHECK(partial != blank);
    data.counts = {3, 0, 0, 0};
    CHECK(chart.setStaticHistogram(PRPDHistogramSnapshot::prepare(data, colors)));
    CHECK(chart.grabFramebuffer() == partial);
    CHECK(chart.setStaticHistogram(hidden) && chart.grabFramebuffer() == blank);
}

class TrackingChart : public Coordinate2D {
public:
    int presses = 0, moves = 0, releases = 0, wheels = 0, returns = 0;

protected:
    void mousePressEvent(QMouseEvent*) override { ++presses; }
    void mouseMoveEvent(QMouseEvent*) override { ++moves; }
    void mouseReleaseEvent(QMouseEvent*) override { ++releases; }
    void wheelEvent(QWheelEvent*) override { ++wheels; }
    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Return) ++returns;
    }
};

void sparseRealtimeCycles() {
    PRPDChart chart;
    chart.setFormat(ProGraphics::chartSurfaceFormat());
    chart.setAttribute(Qt::WA_DontShowOnScreen);
    chart.resize(640, 480);
    chart.setPhasePoint(33);
    chart.setFixedRange(-70, 0);
    chart.show();
    QApplication::processEvents();
    const auto empty = chart.grabFramebuffer();
    CHECK(!empty.isNull());
    std::vector<float> missing(33, std::numeric_limits<float>::quiet_NaN());
    missing[7] = std::numeric_limits<float>::infinity();
    missing[16] = -missing[7];
    auto pulse = missing;
    pulse[15] = pulse[16] = pulse[32] = -40;
    chart.addCycleData(pulse);
    const auto visible = chart.grabFramebuffer();
    CHECK(visible != empty);
    for (int i = 1; i < ProGraphics::PRPDConstants::MAX_CYCLES; ++i) chart.addCycleData(missing);
    CHECK(chart.grabFramebuffer() == visible);
    chart.addCycleData(missing);
    CHECK(chart.grabFramebuffer() == empty);
    chart.addCycleData(pulse);
    chart.setFixedRange(-80, 0);
    chart.setFixedRange(-70, 0);
    CHECK(chart.grabFramebuffer() == visible);
    chart.setAdaptiveLayoutEnabled(true);
    const auto adaptive = chart.grabFramebuffer();
    CHECK(!adaptive.isNull() && adaptive != visible && chart.grabFramebuffer() == adaptive);
    chart.setAdaptiveLayoutEnabled(false);
    CHECK(chart.grabFramebuffer() == visible);
}

void configurePlot(Coordinate2D& chart) {
    chart.resize(700, 700);
    auto config = chart.config();
    config.displayMode = Coordinate2D::DisplayMode::Stretch;
    config.margin.left = config.margin.right = config.margin.top = config.margin.bottom = 1;
    chart.setConfig(config);
}

void mouse(Coordinate2D& chart, QEvent::Type type, const QPointF& position,
           Qt::MouseButton button, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    QMouseEvent event(type, position, chart.mapToGlobal(position), button, buttons, modifiers);
    QApplication::sendEvent(&chart, &event);
}

void checkReferenceLinePicking() {
    PRPDChart chart;
    chart.setFormat(ProGraphics::chartSurfaceFormat());
    chart.setAttribute(Qt::WA_DontShowOnScreen);
    configurePlot(chart);
    chart.setFixedRange(-70, 0);
    chart.setAmplitudeReferenceLinesDraggable(true);
    chart.setAmplitudeReferenceLinePickTolerancePx(4);
    chart.show();
    QApplication::processEvents();
    CHECK(chart.isValid());
    std::vector<ProGraphics::AmplitudeLine> lines(5);
    lines[0].visible = false;
    lines[1].amplitudeDbm = -100;
    lines[2].amplitudeDbm = -36;
    lines[0].amplitudeDbm = lines[3].amplitudeDbm = lines[4].amplitudeDbm = -35;
    chart.setAmplitudeLines(lines);
    int picked = -1;
    QObject::connect(&chart, &PRPDChart::amplitudeReferenceLineDragStarted,
                     [&](int index, float) { picked = index; });
    const auto click = [&](QPointF at) {
        picked = -1;
        mouse(chart, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
        mouse(chart, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
        return picked;
    };
    CHECK(click(chart.plotRect().center()) == 3);
    CHECK(click(chart.plotRect().center() - QPointF(0, 6)) == -1);
    chart.resize(900, 440);
    QApplication::processEvents();
    lines[3].visible = false;
    chart.setAmplitudeLines(lines);
    CHECK(click(chart.plotRect().center()) == 4);
    chart.setAdaptiveLayoutEnabled(true);
    chart.resize(960, 240);
    QApplication::processEvents();
    CHECK(click(chart.plotRect().center()) == 4);
    CHECK(click({10, chart.plotRect().center().y()}) == -1);
}

void press(Coordinate2D& chart, const QPointF& at, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    mouse(chart, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, modifiers);
}

void checkColorTableInterpolation() {
    ProGraphics::PRPDHistogramData data;
    data.phaseBins = data.amplitudeBins = 1;
    data.phaseEdges = {0, 360};
    data.amplitudeEdges = {-70, 0};
    data.counts = {1};
    ProGraphics::CountColorOptions colors;
    colors.colorTable = {QColor::fromHsvF(.6f, .7f, .45f, .3f), QColor::fromHslF(.2f, .8f, .3f, .85f),
        QColor::fromCmykF(.5f, .3f, .1f, .1f, .7f), QColor::fromRgbF(1.2f, -.1f, .25f, .4f),
        QColor(Qt::transparent)};
    const auto snapshot = ProGraphics::PRPDHistogramSnapshot::prepare(data, colors);
    CHECK(snapshot);
    for (int i = 0; i < 4; ++i) {
        const auto& a = colors.colorTable[i];
        const auto& b = colors.colorTable[i + 1];
        for (int j = 0; j <= 256; ++j) {
            const double f = j / 256.0;
            const auto expected = QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * f,
                a.greenF() + (b.greenF() - a.greenF()) * f,
                a.blueF() + (b.blueF() - a.blueF()) * f,
                a.alphaF() + (b.alphaF() - a.alphaF()) * f);
            CHECK(snapshot->colorScale().colorAt((i + f) / 4) == expected);
        }
    }
}

void move(Coordinate2D& chart, const QPointF& at) {
    mouse(chart, QEvent::MouseMove, at, Qt::NoButton, Qt::LeftButton);
}

void release(Coordinate2D& chart, const QPointF& at) {
    mouse(chart, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
}

// Adjacent double boundaries can project to the very same float point. Later visible
// bins win ties in draw order, even when the last bins are transparent or empty.
void checkHistogramPicking() {
    PRPDChart chart;
    chart.setFormat(ProGraphics::chartSurfaceFormat());
    chart.setAttribute(Qt::WA_DontShowOnScreen);
    chart.resize(640, 480);
    chart.setStaticTooltipEnabled(true);
    chart.show();
    QApplication::processEvents();
    CHECK(chart.isValid());
    ProGraphics::CountColorOptions colors;
    colors.maximum = 3;
    colors.colorTable = {Qt::blue, Qt::blue, Qt::red, Qt::transparent};
    for (int n : {5, 17}) {
        colors.label = QString("grid%1").arg(n);
        ProGraphics::PRPDHistogramData data;
        data.phaseBins = data.amplitudeBins = n;
        data.phaseEdges = {0.0};
        for (int i = 1; i < n; ++i) data.phaseEdges.push_back(0.5 + i * 1e-10);
        data.phaseEdges.push_back(1.0);
        data.amplitudeEdges = data.phaseEdges;
        data.counts.assign(n * n, 1);
        data.counts[(n - 2) * n + n - 2] = 3;
        data.counts[(n - 2) * n + n - 3] = 0;
        data.counts[(n - 2) * n + n - 4] = 2;
        CHECK(chart.setStaticHistogram(ProGraphics::PRPDHistogramSnapshot::prepare(data, colors)));
        for (bool adaptive : {false, true}) {
            chart.setAdaptiveLayoutEnabled(adaptive);
            CHECK(!chart.grabFramebuffer().isNull());
            mouse(chart, QEvent::MouseMove, chart.plotRect().center(), Qt::NoButton, Qt::NoButton);
            CHECK(QToolTip::text().endsWith(colors.label + " 2"));
        }
    }
    QToolTip::hideText();
}

void checkRectangle(const Coordinate2D& chart, double x1, double y1, double x2, double y2) {
    const auto region = chart.selection();
    CHECK(region && std::holds_alternative<QRectF>(*region));
    const auto& rectangle = std::get<QRectF>(*region);
    near(rectangle.left(), x1);
    near(rectangle.top(), y1);
    near(rectangle.right(), x2);
    near(rectangle.bottom(), y2);
}

class DistributionProbe : public PRPDChart {
public:
    QStringList checkedLabels() {
        QImage target(size(), QImage::Format_ARGB32_Premultiplied);
        QPainter painter(&target);
        QVector<ProGraphics::TextRenderer::ScreenLabel> labels;
        collectCoordinateText(painter, labels);
        QStringList texts;
        QVector<QRectF> occupied;
        for (const auto& label : labels) {
            const auto ink = label.inkBounds();
            CHECK(QRectF(rect()).contains(ink));
            CHECK(!ink.intersects(plotRect()));
            for (const auto& other : occupied) CHECK(!other.intersects(ink));
            occupied.append(ink);
            texts.append(label.text);
        }
        return texts;
    }
};

void adaptiveDistribution() {
    DistributionProbe chart;
    CHECK(!chart.isAdaptiveLayoutEnabled());
    chart.setFixedRange(-70, 0);
    chart.setDisplayMode(Coordinate2D::DisplayMode::Stretch);
    chart.setMargin(.6f, .4f, .3f, .2f);
    chart.resize(960, 240);
    chart.setConfig(chart.config());
    const auto legacy = chart.plotRect();
    chart.setAdaptiveLayoutEnabled(true);
    CHECK(chart.isAdaptiveLayoutEnabled());
    near(chart.plotRect().width() / chart.plotRect().height(), 2.5);
    chart.setSelectionMode(Mode::Rectangle);
    press(chart, {10, 120});
    release(chart, chart.plotRect().center());
    CHECK(!chart.selection());
    press(chart, *chart.mapFromChart({90, -60}));
    release(chart, *chart.mapFromChart({270, -10}));
    checkRectangle(chart, 90, -60, 270, -10);
    CHECK(chart.setTheme(ProGraphics::ChartTheme::light()));
    checkRectangle(chart, 90, -60, 270, -10);
    for (const QSize size : {QSize(320, 480), QSize(736, 414), QSize(320, 180), QSize(960, 240)}) {
        chart.resize(size);
        chart.setConfig(chart.config()); // Hidden widgets defer resize events.
        const auto plot = chart.plotRect();
        CHECK(QRectF(chart.rect()).contains(plot));
        const auto ratio = plot.width() / plot.height();
        CHECK(ratio >= .9999 && ratio <= 2.5001);
        if (size.height() > size.width()) near(ratio, 1);
        const auto labels = chart.checkedLabels();
        CHECK(labels.contains("0°") && labels.contains("360°"));
        CHECK(labels.contains("-70") && labels.contains("0"));
        if (size.width() == 736) CHECK(labels.contains("45°"));
        const auto point = chart.mapToChart(*chart.mapFromChart({141, -31}));
        CHECK(point);
        near(point->x(), 141);
        near(point->y(), -31);
        checkRectangle(chart, 90, -60, 270, -10);
    }
    chart.setAdaptiveLayoutEnabled(false);
    CHECK(chart.plotRect() == legacy);
    CHECK(!chart.config().ticks.x.customTicks && !chart.config().ticks.y.customTicks);
    chart.setAdaptiveLayoutEnabled(true);
    chart.setTicksFormatter('x', [](float v) { return QString("P%1").arg(v); });
    CHECK(chart.checkedLabels().contains("P180"));
    chart.resize(640, 440);
    ProGraphics::PRPDHistogramData data{2, 2, {0, 180, 360}, {-70, -35, 0}, {1, 2, 3, 4}};
    CHECK(chart.setStaticHistogram(ProGraphics::PRPDHistogramSnapshot::prepare(data)));
    const auto withLegend = chart.plotRect();
    CHECK(withLegend.right() < chart.staticColorLegend()->x());
    chart.setStaticColorLegendEnabled(false);
    CHECK(chart.plotRect().width() > withLegend.width());
    const auto cell = chart.histogramCellAt(*chart.mapFromChart({270, -15}));
    CHECK(cell && cell->count == 4);
    chart.setStaticPointSize(11);
    chart.useRealtimeData();
    CHECK(chart.isAdaptiveLayoutEnabled() && chart.checkedLabels().contains("P180"));
    CHECK(chart.staticPointSize() == 11);
    chart.setCustomTicks({{0, "A"}, {.5f, "B"}}, {{1, "C"}});
    CHECK(chart.checkedLabels().contains("B"));
    chart.setAdaptiveLayoutEnabled(false);
    CHECK(chart.config().ticks.x.customTicks->at(1).text == "B");
}

void checkGridUpdates() {
    Coordinate2D chart;
    chart.setFormat(ProGraphics::chartSurfaceFormat());
    chart.setAttribute(Qt::WA_DontShowOnScreen);
    chart.resize(640, 480);
    auto options = chart.renderOptions();
    options.text = false;
    chart.setRenderOptions(options);
    chart.show();
    QApplication::processEvents();
    CHECK(chart.isValid());
    const auto regular = chart.grabFramebuffer();
    CHECK(!regular.isNull());
    chart.setConfig(chart.config());
    CHECK(chart.grabFramebuffer() == regular);
    chart.setGridVisible(false);
    CHECK(chart.grabFramebuffer() != regular);
    chart.setGridVisible(true);
    CHECK(chart.grabFramebuffer() == regular);
    const auto initial = chart.config().grid.xy.sineWave;
    auto changed = initial;
    changed.color.setW(std::nextafter(initial.color.w(), 0.0f));
    CHECK(changed != initial);
    changed.visible = !initial.visible;
    chart.setGridSineWaveConfig(changed);
    CHECK(chart.grabFramebuffer() != regular);
    chart.setCustomTicks({{0.25f, "x"}}, {{0.4f, "y"}});
    const auto image = chart.grabFramebuffer();
    chart.setCustomTicks({{0.75f, "x"}}, {{0.4f, "y"}});
    CHECK(chart.grabFramebuffer() != image);
    chart.setCustomTicks({{0.25f, "x"}}, {{0.4f, "y"}});
    CHECK(chart.grabFramebuffer() == image);
    chart.setGridColors(Qt::red, Qt::cyan);
    CHECK(chart.grabFramebuffer() != image);
}

void rectangleSelectionAndEvents() {
    TrackingChart chart;
    configurePlot(chart);
    CHECK(chart.selectionMode() == Mode::Disabled);
    int finished = 0, canceled = 0, cleared = 0;
    QObject::connect(&chart, &Coordinate2D::selectionFinished, [&](const auto& result) {
        CHECK(chart.selection() == result);
        ++finished;
    });
    QObject::connect(&chart, &Coordinate2D::selectionCanceled, [&] { ++canceled; });
    QObject::connect(&chart, &Coordinate2D::selectionCleared, [&] { ++cleared; });

    press(chart, {475, 225});
    move(chart, {225, 475});
    release(chart, {225, 475});
    CHECK(chart.presses == 1 && chart.moves == 1 && chart.releases == 1 && finished == 0);
    CHECK(!chart.selection());

    chart.setSelectionMode(Mode::Rectangle);
    const auto plot = chart.plotRect();
    near(plot.left(), 100);
    near(plot.top(), 100);
    near(plot.width(), 500);
    near(plot.height(), 500);

    // Outside and modified gestures keep reaching the underlying chart.
    press(chart, {40, 45});
    move(chart, {52, 65});
    release(chart, {52, 65});
    press(chart, {475, 225}, Qt::ShiftModifier);
    release(chart, {225, 475});
    CHECK(chart.presses == 3 && chart.moves == 2 && chart.releases == 3);

    press(chart, {475, 225});
    move(chart, {225, 475});
    CHECK(!chart.selection() && finished == 0);
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(&chart, &enter);
    CHECK(chart.returns == 1 && finished == 0);
    QWheelEvent wheel({350, 350}, {350, 350}, {}, {0, 120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&chart, &wheel);
    CHECK(chart.wheels == 1);
    release(chart, {225, 475});
    CHECK(chart.presses == 3 && chart.moves == 2 && chart.releases == 3 && finished == 1);
    checkRectangle(chart, 90, -63.75, 270, -41.25);

    press(chart, {225, 475});
    move(chart, {450, 500});
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(&chart, &escape);
    release(chart, {450, 500});
    CHECK(escape.isAccepted() && canceled == 1 && finished == 1 && chart.releases == 3);
    checkRectangle(chart, 90, -63.75, 270, -41.25);

    // Programmatic finish uses the current draft. The following release is consumed once.
    press(chart, {350, 350});
    move(chart, {690, 30});
    CHECK(chart.finishSelection());
    release(chart, {690, 30});
    CHECK(finished == 2 && chart.releases == 3);
    checkRectangle(chart, 180, -52.5, 360, -30);

    // Geometry and ranges can change after a selection. The stored data stays fixed.
    auto config = chart.config();
    config.margin.left = config.margin.right = config.margin.top = config.margin.bottom = 0;
    chart.setConfig(config);
    chart.setTicksRange('y', -100, 0, 10);
    const auto projected = chart.mapFromChart({180, -52.5});
    CHECK(projected);
    near(projected->x(), 350);
    near(projected->y(), 367.5);
    checkRectangle(chart, 180, -52.5, 360, -30);

    press(chart, {340, 345});
    release(chart, {340, 345});
    CHECK(canceled == 2 && finished == 2);
    press(chart, {340, 345});
    chart.setSelectionMode(Mode::Disabled);
    release(chart, {340, 345});
    CHECK(canceled == 3 && chart.releases == 3);
    chart.clearSelection();
    chart.clearSelection();
    CHECK(cleared == 1 && !chart.selection());

    // Focus loss can route that button release elsewhere. A new modified
    // press must still reach the chart and own its full sequence.
    chart.setSelectionMode(Mode::Rectangle);
    press(chart, {340, 345});
    QFocusEvent lostFocus(QEvent::FocusOut);
    QApplication::sendEvent(&chart, &lostFocus);
    press(chart, {340, 345}, Qt::ShiftModifier);
    move(chart, {480, 455});
    release(chart, {480, 455});
    CHECK(canceled == 4 && chart.presses == 4 && chart.moves == 3 && chart.releases == 4);
}

void polygonDraftRendering() {
    TrackingChart chart;
    configurePlot(chart);
    chart.setSelectionMode(Mode::Polygon);
    auto* overlay = chart.findChild<QWidget*>(Qt::FindDirectChildrenOnly);
    CHECK(overlay && overlay->testAttribute(Qt::WA_TransparentForMouseEvents));
    const auto render = [&] {
        QImage image(chart.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        overlay->render(&image, {}, {}, QWidget::RenderFlags{});
        return image;
    };
    const auto empty = render();
    const QPolygonF points{{200, 500}, {500, 500}, {200, 200}, {500, 200}};
    press(chart, points.first());
    for (qsizetype i = 1; i < points.size(); ++i) {
        move(chart, points[i]);
        QPainterPath path;
        path.addPolygon(points.first(i + 1));
        if (i >= 2) path.closeSubpath();
        auto expected = empty;
        QPainter painter(&expected);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(235, 248, 255), 1.5, Qt::DashLine));
        painter.setBrush(QColor(104, 197, 255, 54));
        painter.drawPath(path);
        painter.end();
        CHECK(render() == expected);
    }
    CHECK(chart.cancelSelection());
    CHECK(render() == empty);
    release(chart, points.last());
    press(chart, points.first());
    for (int i = 0; i < 2048; ++i) move(chart, points[i % points.size()]);
    chart.clearSelection();
    CHECK(render() == empty);
}

void polygonSelectionAndDegeneracy() {
    polygonDraftRendering();
    TrackingChart chart;
    configurePlot(chart);
    chart.setSelectionMode(Mode::Polygon);
    const QPointF start(200, 500);
    press(chart, start);
    move(chart, {201, 501});
    move(chart, {500, 500});
    move(chart, {500, 200});
    release(chart, start);
    const auto result = chart.selection();
    CHECK(result && std::holds_alternative<QPolygonF>(*result));
    const auto& polygon = std::get<QPolygonF>(*result);
    CHECK(polygon.size() == 3);
    near(polygon.first().x(), 72);
    near(polygon.first().y(), -66);
    CHECK(polygon.containsPoint({240, -60}, Qt::OddEvenFill));
    CHECK(!polygon.containsPoint({72, -40}, Qt::OddEvenFill));

    auto* overlay = chart.findChild<QWidget*>(Qt::FindDirectChildrenOnly);
    CHECK(overlay);
    const auto image = [&] {
        QImage result(overlay->size(), QImage::Format_ARGB32_Premultiplied);
        result.fill(Qt::transparent);
        overlay->render(&result, {}, {}, QWidget::RenderFlags{});
        return result;
    };
    const auto initial = image();
    chart.setTicksRange('x', 0, 360, 15);
    CHECK(image() == initial);
    chart.setTicksRange('x', 0, 300, 15);
    CHECK(image() != initial);
    chart.setTicksRange('x', 0, 360, 30);
    CHECK(image() == initial);

    press(chart, start);
    move(chart, {300, 400});
    move(chart, {400, 300});
    release(chart, {500, 200});
    CHECK(chart.selection() == result);

    // A two-lobed path has nonzero odd-even area even when signed area cancels.
    press(chart, {200, 200});
    move(chart, {500, 500});
    move(chart, {500, 200});
    release(chart, {200, 500});
    CHECK(chart.selection() != result);
    CHECK(std::get<QPolygonF>(*chart.selection()).size() == 4);
    const auto replacement = image();
    CHECK(replacement != initial);
    chart.clearSelection();
    CHECK(image() != replacement);
    press(chart, start);
    move(chart, {500, 500});
    move(chart, {500, 200});
    release(chart, start);
    CHECK(image() == initial);
}

void checkHistogramPreparation(bool render) {
    using ProGraphics::PRPDHistogramSnapshot;
    ProGraphics::PRPDHistogramData data;
    data.phaseBins = 257;
    data.amplitudeBins = 256;
    for (std::size_t i = 0; i <= data.phaseBins; ++i) data.phaseEdges.push_back(double(i));
    for (std::size_t i = 0; i <= data.amplitudeBins; ++i) data.amplitudeEdges.push_back(double(i) - 256);
    data.counts.resize(data.phaseBins * data.amplitudeBins);
    auto snapshot = PRPDHistogramSnapshot::prepare(data);
    CHECK(snapshot && snapshot->empty() && snapshot->colorScale().maximum() == 0);
    data.counts.back() = UINT64_MAX;
    snapshot = PRPDHistogramSnapshot::prepare(data);
    CHECK(snapshot && !snapshot->empty() && snapshot->colorScale().maximum() == UINT64_MAX);

    // 65,537 nonzero bins cross a batch boundary, including one saturated outlier.
    for (std::size_t i = 0; i < 65536; ++i) data.counts[i] = i % 4 + 1;
    ProGraphics::CountColorOptions colors;
    colors.maximum = 4;
    colors.colorTable = {QColor(0, 0, 255, 30), QColor(250, 10, 10, 200), QColor(0, 255, 0)};
    snapshot = PRPDHistogramSnapshot::prepare(data, colors);
    CHECK(snapshot && snapshot->colorScale().maximum() == 4);
    CHECK(snapshot->cell(256, 255)->count == UINT64_MAX);
    if (!render) return;

    PRPDChart chart;
    chart.setFormat(ProGraphics::chartSurfaceFormat());
    chart.setAttribute(Qt::WA_DontShowOnScreen);
    chart.resize(800, 600);
    chart.show();
    QApplication::processEvents();
    CHECK(chart.isValid() && chart.setStaticHistogram(snapshot));
    const auto image = chart.grabFramebuffer();
    CHECK(!image.isNull());
    // Scaling both counts and the linear maximum preserves every color while bypassing the palette.
    for (std::size_t i = 0; i < 65536; ++i) data.counts[i] *= 2048;
    colors.maximum = 4 * 2048;
    CHECK(chart.setStaticHistogram(PRPDHistogramSnapshot::prepare(data, colors)));
    CHECK(chart.grabFramebuffer() == image);
    colors.normalization = ProGraphics::CountNormalization::Log1p;
    CHECK(chart.setStaticHistogram(PRPDHistogramSnapshot::prepare(data, colors)));
    CHECK(chart.grabFramebuffer() != image);
}

void staticPrpdLegendUpdates() {
    struct Legend : ProGraphics::CountColorLegend {
        int paints = 0;
        void paintEvent(QPaintEvent*) override { ++paints; }
    } legend;
    legend.setAttribute(Qt::WA_DontShowOnScreen);
    legend.show();
    QApplication::processEvents();
    ProGraphics::PRPDHistogramData data{1,1,{0,360},{-60,0},{10}};
    ProGraphics::CountColorOptions options;
    const auto apply = [&](bool repaint) {
        const auto snapshot = ProGraphics::PRPDHistogramSnapshot::prepare(data,options);
        CHECK(snapshot);
        legend.paints = 0;
        legend.setColorScale(snapshot->colorScale());
        QApplication::sendPostedEvents(&legend,QEvent::UpdateRequest);
        CHECK((legend.paints > 0) == repaint);
        CHECK(legend.colorScale().label().isNull() == options.label.isNull());
        CHECK(legend.colorScale().label() == options.label);
        CHECK(legend.colorScale().maximum() == options.maximum.value_or(data.counts[0]));
    };
    options.maximum = 100;
    apply(true);
    data.counts[0] = 100;
    apply(false);
    options.maximum.reset();
    apply(false);
    options.normalization = ProGraphics::CountNormalization::Log1p;
    apply(true);
    options.label = QString();
    apply(true);
    options.label = QStringLiteral("");
    apply(true);
    options.colorTable = {Qt::red,Qt::blue};
    apply(true);
    apply(true);
    options.colorTable.clear();
    apply(true);
}

void staticPrpdUsesSnapshotDataCoordinates() {
    if (QApplication::arguments().contains("--gl")) sparseRealtimeCycles();
    PRPDChart chart;
    configurePlot(chart);
    ProGraphics::PRPDHistogramData data;
    data.phaseBins = data.amplitudeBins = 2;
    data.phaseEdges = {11.250000123, 80.5, 352.75};
    data.amplitudeEdges = {-82.125, -62.5, -12.75};
    data.counts = {1, 2, 3, 4};
    const auto snapshot = ProGraphics::PRPDHistogramSnapshot::prepare(data);
    CHECK(snapshot && chart.setStaticHistogram(snapshot));

    const auto bottomLeft = chart.mapToChart({100, 600});
    const auto topRight = chart.mapToChart({600, 100});
    CHECK(bottomLeft && topRight);
    near(bottomLeft->x(), 11.25);
    near(bottomLeft->y(), -82.125);
    near(topRight->x(), 352.75);
    near(topRight->y(), -12.75);
    checkColorTableInterpolation();
    const auto exactEdge = chart.mapToChart(chart.plotRect().bottomLeft());
    CHECK(exactEdge && std::abs(exactEdge->x() - 11.250000123) < 1e-12);
    const auto cell = chart.histogramCellAt({350, 350});
    CHECK(cell && cell->phaseBin == 1 && cell->amplitudeBin == 1 && cell->count == 4);
    if (QApplication::arguments().contains("--gl")) checkReferenceLinePicking();

    chart.setSelectionMode(Mode::Rectangle);
    press(chart, {225, 475});
    release(chart, {475, 225});
    checkRectangle(chart, 96.625, -64.78125, 267.375, -30.09375);
    CHECK(chart.setStaticHistogram(snapshot) && chart.selection());

    const auto replacement = ProGraphics::PRPDHistogramSnapshot::prepare(data);
    CHECK(replacement && chart.setStaticHistogram(replacement) && !chart.selection());
    press(chart, {225, 475});
    release(chart, {475, 225});
    CHECK(chart.selection());
    chart.clearStaticHistogram();
    CHECK(!chart.selection());
    press(chart, {225, 475});
    release(chart, {475, 225});
    CHECK(!chart.selection());
    CHECK(chart.setStaticHistogram(snapshot));
    press(chart, {225, 475});
    release(chart, {475, 225});
    chart.useRealtimeData();
    CHECK(!chart.selection());
    const auto realtime = chart.mapToChart({350, 350});
    CHECK(realtime);
    near(realtime->x(), 180);
    near(realtime->y(), -52.5);
    transparentHistogram();
}
// Run with --gl on a native platform with OpenGL 4.1. The normal CTest uses offscreen.
void staticPrpdReusesUploadedInstances() {
    PRPDChart chart;
    chart.setAttribute(Qt::WA_DontShowOnScreen);
    chart.resize(640, 480);
    chart.show();
    QApplication::processEvents();
    CHECK(chart.isValid());
    chart.setRenderProfilingEnabled(true);

    ProGraphics::PRPDHistogramData data;
    data.phaseBins = data.amplitudeBins = 2;
    data.phaseEdges = {0, 180, 360};
    data.amplitudeEdges = {-70, -35, 0};
    data.counts = {0, 2, 3, 4};
    const auto first = ProGraphics::PRPDHistogramSnapshot::prepare(data);
    CHECK(first && chart.setStaticHistogram(first));
    CHECK(chart.setStaticHistogram(first)); // First upload still pending.
    const auto image = chart.grabFramebuffer();
    CHECK(!image.isNull() && chart.renderDiagnostics().staticUploads == 1);
    CHECK(chart.setStaticHistogram(first));
    CHECK(chart.grabFramebuffer() == image);
    CHECK(chart.renderDiagnostics().staticSubmissions == 3);
    CHECK(chart.renderDiagnostics().staticUploads == 1);
    chart.setAdaptiveLayoutEnabled(true);
    const auto adaptive = chart.grabFramebuffer();
    CHECK(!adaptive.isNull() && adaptive != image && chart.grabFramebuffer() == adaptive);
    chart.setAdaptiveLayoutEnabled(false);
    CHECK(chart.grabFramebuffer() == image && chart.renderDiagnostics().staticUploads == 1);

    data.counts = {1, 0, 0, 0};
    const auto second = ProGraphics::PRPDHistogramSnapshot::prepare(data);
    CHECK(second && chart.setStaticHistogram(second));
    CHECK(chart.grabFramebuffer() != image && chart.renderDiagnostics().staticUploads == 2);
    chart.clearStaticHistogram();
    CHECK(chart.grabFramebuffer() != image);
    CHECK(chart.setStaticHistogram(first));
    CHECK(chart.grabFramebuffer() == image && chart.renderDiagnostics().staticUploads == 3);
    chart.useRealtimeData();
    CHECK(chart.grabFramebuffer() != image);
    CHECK(chart.setStaticHistogram(first));
    CHECK(chart.grabFramebuffer() == image && chart.renderDiagnostics().staticUploads == 4);

    // 比较方点和圆点的外接矩形角，切换轮廓不重复上传原始实例。
    chart.setStaticColorLegendEnabled(false);
    chart.setStaticPointSize(24);
    auto options = chart.renderOptions();
    options.geometry = options.text = false;
    chart.setRenderOptions(options);
    for (bool adaptiveMode : {false, true}) {
        chart.setAdaptiveLayoutEnabled(adaptiveMode);
        const auto frame = chart.grabFramebuffer();
        const auto center = (*chart.mapFromChart({270, -17.5}) * chart.devicePixelRatioF()).toPoint();
        CHECK(frame.pixel(center) != frame.pixel(0, 0));
        CHECK((frame.pixel(center + QPoint(10, 10)) == frame.pixel(0, 0)) == adaptiveMode);
        CHECK(chart.renderDiagnostics().staticUploads == 4);
    }
}
} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QSurfaceFormat::setDefaultFormat(ProGraphics::chartSurfaceFormat());
    QApplication app(argc, argv);
    adaptiveDistribution();
    if (app.arguments().contains("--gl")) staticPrpdReusesUploadedInstances();
    rectangleSelectionAndEvents();
    if (app.arguments().contains("--gl")) checkHistogramPicking();
    polygonSelectionAndDegeneracy();
    checkHistogramPreparation(app.arguments().contains("--gl"));
    staticPrpdUsesSnapshotDataCoordinates();
    if (app.arguments().contains("--gl")) checkGridUpdates();
    staticPrpdLegendUpdates();
}

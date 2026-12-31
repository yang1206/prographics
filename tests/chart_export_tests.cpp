#include <QApplication>
#include <QFile>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QTemporaryDir>
#include "../examples/chart_print_page.h"
#include "../examples/prps_cycle_data.h"
#include "prographics/charts/chart_export.h"
#include "prographics/charts/line/line_chart.h"
#include "prographics/charts/prpd/prpd.h"
#include "prographics/charts/prps/prps.h"
#ifdef PROGRAPHICS_HAS_SVG
#include <QSvgRenderer>
#include <QXmlStreamReader>
#endif
#include <cmath>
#include <iostream>

namespace {
using namespace ProGraphics;
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::cerr << __LINE__ << ": " << #x << "\n";                                                               \
            return false;                                                                                              \
        }                                                                                                              \
    } while (false)
bool success(const ChartExportResult& r) {
    if (!r.ok())
        std::cerr << r.error.toStdString() << '\n';
    return r.ok();
}
QByteArray read(const QString& name) {
    QFile file(name);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}
bool lines(const QTemporaryDir& dir) {
    LineChart c;
    c.resize(345, 240);
    c.setTheme(ChartTheme::light());
    c.setLegendEnabled(true);
    c.setAxisName('x', QStringLiteral("采样时间"), "ms");
    c.setAxisName('y', QStringLiteral("电压"), "mV");
    QVector<LineChart::Series> batch;
    for (int i = 0; i < 8; ++i) {
        LineChart::Series s;
        s.id        = QString("CH%1").arg(i + 1);
        s.name      = QStringLiteral("通道 %1 · 电压").arg(i + 1);
        s.color     = QColor::fromHsv((i * 55 + 199) % 360, 195, 175);
        s.xStep     = .125;
        s.xTimeUnit = LineChart::TimeUnit::Milliseconds;
        for (int j = 0; j <= 512; ++j)
            s.y.append((i + 1) * std::sin(.05 * j + i * .1));
        batch.append(s);
    }
    CHECK(c.setSeries(batch));
    CHECK(c.setSeriesVisible("CH8", false));
    LineChart::AxisOptions amplitude;
    amplitude.format    = LineChart::AxisFormat::Fixed;
    amplitude.precision = 3;
    CHECK(c.setAxisOptions(Qt::Vertical, amplitude));
    c.setCursorsEnabled(true);
    CHECK(c.setCursor(0, "CH1", 401));
    CHECK(c.setCursor(1, "CH3", 241));
    CHECK(c.setAnnotations({{"limit", Qt::Vertical, 6.0, QStringLiteral("上限"), QColor("#b85d0f")}}));
    const auto view    = c.saveViewState();
    int        changed = 0;
    QObject::connect(&c, &LineChart::viewRangeChanged, [&] { ++changed; });
    ChartExportOptions o;
    o.title        = QStringLiteral("试验记录 · 八通道波形");
    o.pixelSize    = {1280, 720};
    o.dpi          = 144;
    const auto png = dir.filePath("line.png"), pdf = dir.filePath("line.pdf"), svg = dir.filePath("line.svg");
    CHECK(success(ChartExport::save(c, png, o)));
    const QImage image(png);
    CHECK(image.size() == o.pixelSize && std::abs(image.dotsPerMeterX() * .0254 - o.dpi) < .1);
    for (int x : {0, image.width() - 1})
        for (int y : {0, image.height() - 1})
            CHECK(image.pixelColor(x, y) == c.theme()->background);
    o.transparent = true;
    QImage transparent;
    CHECK(success(ChartExport::toImage(c, transparent, o)));
    CHECK(transparent.pixelColor(0, 0).alpha() == 0);
    int ink = 0;
    for (int y = 0; y < transparent.height(); ++y)
        for (int x = 0; x < transparent.width(); ++x)
            ink += qAlpha(transparent.pixel(x, y)) > 0;
    CHECK(ink > 5000 && ink < transparent.width() * transparent.height() / 2);
    o.transparent = false;
    auto r        = ChartExport::save(c, pdf, o);
    CHECK(success(r) && r.rasterPixels.isEmpty());
    const auto bytes = read(pdf);
    CHECK(bytes.startsWith("%PDF-") && bytes.contains("%%EOF"));
    const auto box =
        QRegularExpression(R"(/MediaBox\s*\[\s*0\s+0\s+([\d.]+)\s+([\d.]+))").match(QString::fromLatin1(bytes));
    CHECK(box.hasMatch() && std::abs(box.captured(1).toDouble() - 640) < 1 &&
          std::abs(box.captured(2).toDouble() - 360) < 1);
#ifdef PROGRAPHICS_HAS_SVG
    CHECK(ChartExport::supportsSvg());
    CHECK(success(ChartExport::save(c, svg, o)));
    const auto xml = read(svg);
    CHECK(xml.contains("<svg") && !xml.contains("<image"));
    // 字体回退会把同一读数中的希腊字母和数字拆成多个 text 节点。
    QXmlStreamReader parser(xml);
    QString          labels;
    while (!parser.atEnd()) {
        parser.readNext();
        if (parser.isStartElement() && parser.name() == QLatin1String("text"))
            labels += parser.readElementText();
    }
    CHECK(!parser.hasError());
    CHECK(labels.contains(QStringLiteral("通道 1")) && !labels.contains(QStringLiteral("通道 8")));
    CHECK(labels.contains(QStringLiteral("上限")));
    CHECK(labels.contains("50 Hz") && labels.contains(QStringLiteral("ΔY")));
    const auto selection = c.visibleLegendIds();
    c.setLegendStyle(LineChart::LegendStyle::Lightweight);
    c.setVisibleLegendIds({"CH1", "CH3", "CH8"});
    const auto filtered = dir.filePath("legend.svg");
    CHECK(success(ChartExport::save(c, filtered, o)));
    const auto legend = read(filtered);
    CHECK(legend.contains(QStringLiteral("通道 1").toUtf8()) && legend.contains(QStringLiteral("通道 3").toUtf8()));
    CHECK(!legend.contains(QStringLiteral("通道 2").toUtf8()) && !legend.contains(QStringLiteral("通道 8").toUtf8()));
    c.setVisibleLegendIds(selection);
    c.setLegendStyle(LineChart::LegendStyle::Classic);
    auto minimal          = o;
    minimal.includeLegend = minimal.includeAnnotations = minimal.includeCursors = false;
    const auto plain                                                            = dir.filePath("plain.svg");
    CHECK(success(ChartExport::save(c, plain, minimal)));
    const auto stripped = read(plain);
    CHECK(!stripped.contains("50 Hz") && !stripped.contains(QStringLiteral("上限").toUtf8()) &&
          !stripped.contains(QStringLiteral("通道 1").toUtf8()));
    minimal.lineMode = ChartExportOptions::LineMode::Raster;
    CHECK(success(ChartExport::save(c, plain, minimal)) && read(plain).contains("<image"));
    QSvgRenderer renderer(svg);
    CHECK(renderer.isValid() && renderer.viewBox().size() == o.pixelSize);
    QImage raster(o.pixelSize, QImage::Format_ARGB32_Premultiplied);
    raster.fill(Qt::transparent);
    QPainter rasterPainter(&raster);
    renderer.render(&rasterPainter);
    rasterPainter.end();
    CHECK(raster.save(dir.filePath("rendered.png")));
#else
    CHECK(!ChartExport::supportsSvg() && !ChartExport::save(c, svg, o).ok());
#endif
    QImage canvas(800, 600, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::red);
    QPainter p(&canvas);
    p.translate(10, 10);
    const auto transform = p.transform();
    CHECK(success(ChartExport::paint(c, p, {0, 0, 750, 550}, o)));
    CHECK(p.transform() == transform);
    p.end();
    CHECK(canvas.pixelColor(0, 0) == QColor(Qt::red));
    CHECK(canvas.pixelColor(13, 13) == QColor(Qt::red));
    CHECK(canvas.pixelColor(13, 90) == c.theme()->background);
    CHECK(c.saveViewState() == view && c.size() == QSize(345, 240) && changed == 0 && !c.isVisible() &&
          !c.dataUploadCount());
    Demo::ChartPrintPage snapshot;
    CHECK(success(snapshot.capture(c, o)));
    QImage paper(1050, 800, QImage::Format_ARGB32_Premultiplied);
    paper.setDotsPerMeterX(qRound(300 / .0254));
    paper.setDotsPerMeterY(paper.dotsPerMeterX());
    paper.fill(Qt::red);
    QPainter printer(&paper);
    snapshot.paint(printer, paper.size());
    printer.end();
    CHECK(paper.pixelColor(30, 70) == QColor(Qt::red) && paper.pixelColor(30, 120) == c.theme()->background);
    CHECK(paper.pixelColor(1020, 680) == c.theme()->background && paper.pixelColor(1020, 740) == QColor(Qt::red));
    const auto original = read(png);
    o.dpi               = 0;
    CHECK(!ChartExport::save(c, png, o).ok() && read(png) == original);
    CHECK(!ChartExport::toImage(c, transparent, o).ok() && transparent.size() == image.size());
    o.dpi = 144;
    CHECK(!ChartExport::save(c, dir.filePath("bad.jpg"), o).ok());
    auto small      = o;
    small.pixelSize = {240, 150};
    CHECK(!ChartExport::save(c, png, small).ok() && read(png) == original);
    CHECK(c.setPanelGrid(2, 1));
    LineChart::Series dense;
    dense.id     = "dense";
    dense.xStart = 1;
    dense.y.fill(1, 65536);
    dense.y[3048] = 100;
    auto second   = dense;
    second.id     = "B";
    second.color  = QColor("#f642a0");
    CHECK(c.setSeries({dense, second}) && c.appendSamples({{"dense", {1, 4, 1}}}, 65536));
    // 改写源数据后回放之前的快照，预览与输出应保持一致。
    auto replay = paper;
    replay.fill(Qt::red);
    QPainter again(&replay);
    snapshot.paint(again, replay.size());
    again.end();
    CHECK(paper == replay);
    {
        QPdfWriter print(dir.filePath("page.pdf"));
        print.setResolution(300);
        print.setPageSize(QPageSize(QPageSize::A4));
        print.setPageOrientation(QPageLayout::Landscape);
        QPainter out(&print);
        snapshot.paint(out, {double(print.width()), double(print.height())});
        CHECK(out.end());
    }
    CHECK(read(dir.filePath("page.pdf")).contains("%%EOF"));
    CHECK(c.setSamplingMode(LineChart::SamplingMode::PixelExtrema, 4));
    LineChart::AxisOptions log;
    log.scale = LineChart::AxisScale::Log10;
    CHECK(c.setAxisOptions(Qt::Horizontal, log));
    CHECK(c.setAxisOptions(Qt::Vertical, log));
    o.title = QStringLiteral("多通道 · 对数坐标");
    r       = ChartExport::save(c, dir.filePath("dense.pdf"), o);
    CHECK(success(r) && r.rasterPixels.width() > 1000 && r.rasterPixels.height() < 360);
    CHECK(success(ChartExport::save(c, dir.filePath("dense.png"), o)));
#ifdef PROGRAPHICS_HAS_SVG
    const auto hybrid = dir.filePath("dense.svg");
    CHECK(success(ChartExport::save(c, hybrid, o)));
    CHECK(read(hybrid).contains("<image") && read(hybrid).contains("<text"));
    o.lineMode = ChartExportOptions::LineMode::Vector;
    CHECK(success(ChartExport::save(c, plain, o)) && !read(plain).contains("<image"));
#endif
    return true;
}

bool phases(const QTemporaryDir& dir) {
    PRPDChart pd;
    PRPSChart ps;
    for (BaseGLWidget* c : {static_cast<BaseGLWidget*>(&pd), static_cast<BaseGLWidget*>(&ps)}) {
        c->setTheme(ChartTheme::light());
        c->resize(620, 350);
    }
    pd.setAdaptiveLayoutEnabled(true);
    ps.setAdaptiveLayoutEnabled(true);
    pd.setFixedRange(-70, 0);
    ps.setFixedRange(-70, 0);
    pd.addCycleData(std::vector<float>(PRPDConstants::PHASE_POINTS, -28.f));
    ps.addCycleData(std::vector<float>(PRPSConstants::PHASE_POINTS, -40.f));
    ChartExportOptions options;
    options.pixelSize = {1320, 720};
    options.dpi       = 144;
    QImage frame;
    for (BaseGLWidget* c : {static_cast<BaseGLWidget*>(&pd), static_cast<BaseGLWidget*>(&ps)}) {
        CHECK(success(ChartExport::toImage(*c, frame, options)));
        auto flags = c->renderOptions();
        flags.data = false;
        c->setRenderOptions(flags);
        QImage blank;
        CHECK(success(ChartExport::toImage(*c, blank, options)) && frame != blank);
        flags.data = true;
        c->setRenderOptions(flags);
    }
    PRPDHistogramData data;
    data.phaseBins     = 180;
    data.amplitudeBins = 70;
    for (int x = 0; x <= 180; ++x)
        data.phaseEdges.push_back(2 * x);
    for (int i = -70; i <= 0; ++i)
        data.amplitudeEdges.push_back(i);
    data.counts.resize(180 * 70);
    for (int x = 0; x < 180; ++x)
        for (int y = 0; y < 70; ++y) {
            const double dx = std::min(std::abs(x - 42), std::abs(x - 129)), dy = y - 30. - 12 * std::sin(x * .035);
            data.counts[x * 70 + y] = int(120 * std::exp(-dx * dx / 120. - dy * dy / 90.));
        }
    CHECK(pd.setStaticHistogram(PRPDHistogramSnapshot::prepare(data)));
    CHECK(ps.setStaticEvents(PRPSEventSnapshot::prepare(Demo::cycleExample())));
    QImage classic, gradient;
    CHECK(success(ChartExport::toImage(ps, classic, options)));
    ps.setPulseColorMode(PRPSChart::PulseColorMode::Gradient);
    CHECK(success(ChartExport::toImage(ps, gradient, options)) && gradient != classic);
    ps.setPulseColorMode(PRPSChart::PulseColorMode::Classic);
    ps.setPulseLineWidth(4.f);
    CHECK(success(ChartExport::toImage(ps, frame, options)) && frame != classic && frame != gradient);
    ps.setPulseLineWidth(0.f);
    CHECK(success(ChartExport::toImage(ps, frame, options)) && frame == classic);
    const auto drag = [&](QEvent::Type type, QPoint pos, Qt::MouseButton button, Qt::MouseButtons buttons) {
        QMouseEvent event(type, pos, ps.mapToGlobal(pos), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(&ps, &event);
    };
    drag(QEvent::MouseButtonPress, {200, 150}, Qt::RightButton, Qt::RightButton);
    drag(QEvent::MouseMove, {240, 170}, Qt::NoButton, Qt::RightButton);
    drag(QEvent::MouseButtonRelease, {240, 170}, Qt::RightButton, Qt::NoButton);
    CHECK(success(ChartExport::toImage(ps, frame, options)) && frame != classic);
    ps.resetCameraToOptimalView();
    CHECK(success(ChartExport::toImage(ps, frame, options)) && frame == classic);
    options.title = QStringLiteral("相位分布");
    // 已初始化的实时应用在调用后应保留原上下文，且不丢弃原来已上传的数据。
    pd.setAttribute(Qt::WA_DontShowOnScreen);
    pd.setFormat(chartSurfaceFormat());
    pd.show();
    CHECK(pd.isValid());
    pd.makeCurrent();
    CHECK(QOpenGLContext::currentContext() == pd.context());
    CHECK(success(ChartExport::save(pd, dir.filePath("prpd.png"), options)));
    CHECK(QOpenGLContext::currentContext() == pd.context());
    pd.doneCurrent();
    CHECK(success(ChartExport::save(pd, dir.filePath("prpd.pdf"), options)));
    pd.hide();
    options.title   = QStringLiteral("放电事件序列");
    const auto view = ps.camera().getViewMatrix();
    CHECK(success(ChartExport::save(ps, dir.filePath("prps.png"), options)));
    CHECK(ps.camera().getViewMatrix() == view && ps.size() == QSize(620, 350) && !ps.isVisible());
    options.transparent = true;
    CHECK(success(ChartExport::toImage(ps, frame, options)));
    CHECK(frame.pixelColor(0, 0).alpha() == 0 && frame.save(dir.filePath("alpha.png")));
    if (ChartExport::supportsSvg()) {
        const auto name = dir.filePath("prps.svg");
        auto       r    = ChartExport::save(ps, name, options);
        CHECK(success(r) && r.rasterPixels.width() == 1320 && read(name).contains("<image") &&
              read(name).contains("<text"));
    }
    return true;
}
} // namespace
int main(int argc, char** argv) {
    QApplication  app(argc, argv);
    const bool    preview = app.arguments().contains("--preview");
    QTemporaryDir dir(preview ? QStringLiteral("report-review-XXXXXX") : QString{});
    if (!dir.isValid())
        return 2;
    if (preview) {
        dir.setAutoRemove(false);
        std::cerr << dir.path().toStdString() << '\n';
    }
    if (app.arguments().contains("--gl"))
        return phases(dir) ? 0 : 1;
    return lines(dir) ? 0 : 1;
}

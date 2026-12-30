// Manual Release benchmark and framebuffer capture. Use the same compiler, driver, DPR and input for both builds.
#include "prographics/charts/line/line_chart.h"
#include "prographics/charts/prpd/prpd.h"
#include "prographics/charts/prps/prps.h"
#include "../examples/prps_cycle_data.h"
#include "../src/core/renderer/line_width_p.h"
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QImage>
#include <QOpenGLContext>
#include <QOpenGLDebugLogger>
#include <QThread>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <random>
#include <type_traits>

using namespace ProGraphics;

namespace {
void require(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "Failed: %s\n", what);
    std::exit(EXIT_FAILURE);
}

template<class Chart>
class Probe : public Chart {
public:
    ~Probe() override {
        if (logger.isLogging()) {
            this->makeCurrent();
            logger.stopLogging();
            this->doneCurrent();
        }
    }
    void open(int w = 960, int h = 480) {
        this->setAttribute(Qt::WA_DontShowOnScreen);
        this->resize(w, h);
        this->show();
        QApplication::processEvents();
        require(this->isValid(), "OpenGL context");
        this->makeCurrent();
        if (qEnvironmentVariableIsSet("PG_TRACE_GL") && logger.initialize()) {
            QObject::connect(&logger, &QOpenGLDebugLogger::messageLogged, [](const QOpenGLDebugMessage& message) {
                if (message.type() == QOpenGLDebugMessage::ErrorType) qWarning() << message.message();
            });
            logger.startLogging(QOpenGLDebugLogger::SynchronousLogging);
        }
        std::fprintf(stderr, "%s | %s | %dx%d @ %.2f\n", this->glGetString(GL_RENDERER),
                     this->glGetString(GL_VERSION), w, h, this->devicePixelRatioF());
    }
    void frame() { this->paintGL(); }
    void sync() {
        this->glFinish();
        if (auto code = this->glGetError(); code != GL_NO_ERROR) {
            std::fprintf(stderr, "GL error 0x%04x\n", code);
            require(false, "OpenGL error");
        }
    }
    void save(const QDir& dir, const QString& name) {
        require(image().save(dir.filePath(name + ".png")), "save framebuffer");
    }
    QImage image() {
        QApplication::processEvents();
        this->makeCurrent();
        auto image = this->grabFramebuffer();
        require(!image.isNull(), "framebuffer");
        sync();
        return image;
    }
private:
    QOpenGLDebugLogger logger;
};

// Median of independent batches. Include the GPU tail, exclude window composition and PNG encoding.
template<class Work, class Sync>
void batches(const char* name, int items, int n, Work work, Sync sync) {
    std::vector<double> timings;
    int index = 0;
    for (int batch = -2; batch < 9; ++batch) {
        sync();
        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < n; ++i) work(index++);
        sync();
        if (batch >= 0) timings.push_back(double(timer.nsecsElapsed()) / (1000.0 * n));
    }
    std::sort(timings.begin(), timings.end());
    std::printf("%s,%d,%d,%.4f,%.4f,%.4f\n", name, items, n, timings[4], timings.front(), timings.back());
    std::fflush(stdout);
}

template<class Chart, class Work>
void measure(Probe<Chart>& chart, const char* name, int items, int n, Work work) {
    chart.makeCurrent();
    batches(name, items, n, work, [&] { chart.sync(); });
}

std::vector<std::vector<float>> makeCycles(int count, bool peaks = false) {
    std::vector<std::vector<float>> bank(512, std::vector<float>(count));
    std::mt19937 rng(7325);
    auto unit = [&] { return float(rng() >> 8) / 16777216.0f; };
    for (auto& row : bank) {
        for (int i = 0; i < count; ++i) {
            const float phase = 360.0f * i / count;
            const float d = std::min(std::abs(phase - 78), std::abs(phase - 249));
            const float peak = std::exp(-d * d / 460.0f);
            row[i] = peaks ? -70.0f + unit() * 1.1f + peak * (7 + 60 * std::pow(unit(), 5.0f))
                           : -70.0f + 70 * unit();
        }
    }
    return bank;
}

PRPSEventSnapshot::Ptr events(int rows, int count, bool peaks = false) {
    const auto bank = makeCycles(count, peaks);
    PRPSEventSequenceData data;
    data.sequence = {0, double(rows), QStringLiteral("周期"), QStringLiteral("Cycle")};
    data.events.reserve(std::size_t(rows) * count);
    for (int z = 0; z < rows; ++z)
        for (int i = 0; i < count; ++i)
            data.events.push_back({360.0 * i / count, bank[z % bank.size()][i], double(z),
                                   std::uint64_t(z) * count + i});
    return PRPSEventSnapshot::prepare(std::move(data));
}

void light(PRPSChart& chart, bool sine) {
    chart.setBackgroundColor(sine ? QColor("#f7f9fb") : QColor(Qt::white));
    TextRenderer::TextStyle text;
    text.fontFamily = QApplication::font().family();
    text.color = QColor("#48596e");
    for (char axis : {'x', 'y', 'z'}) {
        chart.setAxisNameStyle(axis, text);
        chart.setTicksStyle(axis, text);
        chart.setAxisAndGridColor(axis, text.color, QColor("#bdcad8"), QColor("#dce4ec"));
    }
    Grid::SineWaveConfig wave;
    wave.visible = sine;
    wave.color = {0.28f, 0.35f, 0.43f, 1.0f};
    chart.setGridSineWaveConfig("xy", wave);
    chart.setAxisNameVisible('x', !sine);
    chart.setFixedRange(-70, 0);
    if (sine) chart.setAxisName('y', "", "dBm");
    chart.setAdaptiveLayoutEnabled(true);
}

void capture(const QDir& dir) {
    Probe<PRPSChart> chart;
    light(chart, true);
    chart.open(762, 326);
    chart.save(dir, "wide");
    chart.setDisplayLineCount(0);
    const auto bank = makeCycles(200, true);
    QElapsedTimer elapsed;
    elapsed.start();
    for (int i = 0; i < 60; ++i) {
        while (elapsed.elapsed() < i * 20) {
            QApplication::processEvents();
            QThread::msleep(1);
        }
        chart.addCycleData(bank[i]);
    }
    chart.pause(true);
    chart.save(dir, "live");
    chart.resize(420, 260);
    chart.save(dir, "small");
    chart.resize(960, 220);
    chart.save(dir, "strip");
    Probe<PRPSChart> snapshot;
    light(snapshot, false);
    require(snapshot.setStaticEvents(PRPSEventSnapshot::prepare(Demo::cycleExample())), "PRPS sequence");
    snapshot.open(747, 451);
    snapshot.save(dir, "sequence");
    snapshot.setPulseColorMode(PRPSChart::PulseColorMode::Gradient);
    snapshot.save(dir, "sequence-gradient");
    snapshot.setPulseColorMode(PRPSChart::PulseColorMode::Classic);
    snapshot.resize(1200, 640);
    snapshot.save(dir, "large");
    auto options = snapshot.renderOptions();
    options.cachedText = false;
    snapshot.setRenderOptions(options);
    snapshot.save(dir, "painter");
    Probe<PRPSChart> dark;
    dark.setAdaptiveLayoutEnabled(true);
    require(dark.setStaticEvents(snapshot.staticEvents()), "dark PRPS");
    dark.open(800, 480);
    dark.save(dir, "dark");
    Probe<PRPDChart> pd;
    pd.open();
    pd.setFixedRange(-70, 0);
    for (int i = 0; i < 100; ++i) pd.addCycleData(bank[i]);
    pd.save(dir, "prpd");
    pd.setPhasePoint(2048);
    const auto full = makeCycles(2048);
    for (const auto& cycle : full) pd.addCycleData(cycle);
    pd.save(dir, "prpd-dense");
    for (int i = 0; i < 4; ++i) pd.frame();
    pd.save(dir, "prpd-repeat");
    Probe<PRPSChart> dense;
    dense.setPhasePoint(2048);
    dense.setFixedRange(-70, 0);
    dense.setDisplayLineCount(0);
    dense.pause(false);
    dense.open();
    for (int i = 0; i < 101; ++i) dense.addCycleData(full[i]);
    dense.save(dir, "overlap");
    dense.setAdaptiveLayoutEnabled(true);
    dense.save(dir, "overlap-adaptive");
    dense.setPulseColorMode(PRPSChart::PulseColorMode::Gradient);
    dense.save(dir, "overlap-gradient");
    Probe<LineChart> line;
    LineChart::Series series;
    series.id = "sine";
    series.xStart = 1e12;
    series.xStep = 0.001;
    for (int i = 0; i < 4096; ++i) series.y.append(1e9 + 0.005 * std::sin(i * 0.007));
    require(line.setSeries({series}), "line");
    line.open();
    line.save(dir, "line");
}

// GPU checks are separate from the timed, full-layer benchmark. Compare actual pixels
// after a state change with those produced from a clean chart at the same settings.
void verify() {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    const std::vector<float> raw{-49, -20, -20, -42, nan, inf, -inf, nan, -90, -55, -69, -58, -1, 2, -30, -18};
    std::vector<float> peaks(raw.size(), nan);
    for (int i : {1, 9, 13}) peaks[i] = raw[i];
    Probe<PRPSChart> ps;
    ps.setPhasePoint(int(raw.size()));
    ps.setFixedRange(-70, 0);
    ps.setAdaptiveLayoutEnabled(true);
    ps.setDisplayLineCount(0);
    ps.pause(false);
    ps.open(640, 400);
    const auto empty = ps.image();
    ps.setGridVisible("yz", true);
    require(ps.image() != empty, "PRPS optional side grid");
    ps.setGridVisible("yz", false);
    require(ps.image() == empty, "PRPS open left side by default");
    ps.setAxisEnabled(false);
    require(ps.image() != empty, "PRPS hide front axes");
    ps.setAxisEnabled(true);
    require(ps.image() == empty, "PRPS restore front axes and ticks");
    ps.addCycleData(raw);
    const auto complete = ps.image();
    require(complete != empty, "PRPS data layer");
    ps.setDisplayLineCount(4);
    const auto reduced = ps.image();
    require(reduced != empty && reduced != complete, "PRPS peak buckets");
    ps.setDisplayLineCount(0);
    require(ps.image() == complete, "PRPS restore full samples");
    ps.resetData();
    ps.addCycleData(peaks);
    require(ps.image() == reduced, "PRPS peak position, NaN, infinity and ties");
    ps.setFixedRange(-50, 20);
    const auto changed = ps.image();
    ps.resetData();
    ps.addCycleData(peaks);
    require(ps.image() == changed && changed != reduced, "PRPS range re-projection");
    ps.setDisplayLineCount(4);
    ps.resetData();
    ps.addCycleData(std::vector<float>(raw.size(), nan));
    const auto noPeaks = ps.image();
    ps.setDisplayLineCount(0);
    require(ps.image() == noPeaks, "empty PRPS row");
    for (bool adaptive : {false, true}) {
        ps.setAdaptiveLayoutEnabled(adaptive);
        ps.resetData();
        ps.setFixedRange(-70, 0);
        std::vector<float> row(raw.size(), nan);
        row[9] = -14;
        ps.addCycleData(row);
        const auto one = ps.image();
        for (int i = 0; i < 103; ++i) ps.addCycleData(row);
        require(ps.image() == one, "PRPS opaque overlap across ring boundary");
        row[9] = inf;
        ps.addCycleData(row);
        require(ps.image() == one, "PRPS invalid sample cannot obscure a valid peak");
        ps.setRenderProfilingEnabled(true);
        require(ps.setStaticEvents(events(50, 100, true)), "PRPS static mode");
        const auto snapshot = ps.image();
        require(ps.image() == snapshot && snapshot != one, "PRPS stable snapshot");
        require(ps.renderDiagnostics().staticUploads == 1, "single static upload");
        ps.useRealtimeData();
        require(ps.image() == one, "PRPS retained history");
        ps.setRenderProfilingEnabled(false);
    }
    ps.setAdaptiveLayoutEnabled(false);
    ps.resetData();
    std::vector<float> low(raw.size(), -63);
    ps.addCycleData(low);
    const auto translucent = ps.image();
    ps.addCycleData(low);
    require(ps.image() != translucent, "PRPS overlapping translucent rows still blend");
    ps.setAdaptiveLayoutEnabled(true);
    const auto withoutRef = ps.image();
    ps.setPhaseAmplitudePlaneLines({{-40}});
    require(ps.image() != withoutRef, "adaptive PRPS reference line");
    ps.clearPhaseAmplitudePlaneLines();
    require(ps.image() == withoutRef, "PRPS reference line removal");

    Probe<PRPDChart> pd;
    pd.setPhasePoint(int(raw.size()));
    pd.setFixedRange(-70, 0);
    pd.open(640, 400);
    const auto background = pd.image();
    for (int i = 0; i < 71; ++i) pd.addCycleData(std::vector<float>(raw.size(), -37.0f));
    const auto fill = [&] {
        for (int i = 0; i < PRPDConstants::MAX_CYCLES; ++i)
            pd.addCycleData(i % 4 == 0 ? peaks : raw);
    };
    fill();
    const auto wrapped = pd.image();
    require(wrapped != background, "PRPD data layer");
    pd.resetData();
    fill();
    require(pd.image() == wrapped, "PRPD evictions, mixed invalid samples and stable counts");
    pd.setFixedRange(-50, 20);
    const auto remapped = pd.image();
    pd.resetData();
    fill();
    require(pd.image() == remapped && remapped != wrapped, "PRPD rebinning");

    // Spread points far enough apart that painting order cannot affect the comparison.
    auto history = makeCycles(int(raw.size()));
    for (auto& row : history) {
        for (auto& value : row) value = 10.0f * std::floor(value / 10.0f);
    }
    history[0][0] = -25;
    pd.setFixedRange(-70, 0);
    pd.resetData();
    for (int i = 0; i < PRPDConstants::MAX_CYCLES; ++i) pd.addCycleData(history[i]);
    pd.image();
    for (int i = PRPDConstants::MAX_CYCLES; i < int(history.size()); ++i) {
        pd.addCycleData(history[i]);
        if (i % 3 == 0) pd.image();
    }
    const auto incremental = pd.image();
    pd.resetData();
    for (size_t i = history.size() - PRPDConstants::MAX_CYCLES; i < history.size(); ++i) pd.addCycleData(history[i]);
    require(pd.image() == incremental, "PRPD incremental counts and slot replacement");
    pd.setPhasePoint(1024);
    const auto dense = makeCycles(1024);
    for (const auto& row : dense) pd.addCycleData(row);
    const auto points = pd.image();
    for (int i = 0; i < 5; ++i) require(pd.image() == points, "PRPD stable dense layer");
    pd.setAmplitudeLines({{-37}});
    require(pd.image() != points, "PRPD reference line over unchanged data");
    pd.clearAmplitudeLines();
    require(pd.image() == points, "PRPD reference line removal");
    pd.resize(550, 305);
    const auto resized = pd.image();
    for (int i = 0; i < 4; ++i) require(pd.image() == resized, "PRPD stable layer after resize");
    pd.addCycleData(dense[0]);
    const auto fresh = pd.image();
    require(fresh != resized, "PRPD invalidate for new data");
    for (int i = 0; i < 4; ++i) require(pd.image() == fresh, "PRPD stable layer after input");
    std::puts("Framebuffer checks passed.");
}

template<class Chart>
void cycleBench(int count, const char* receive, const char* draw, const char* stream) {
    Probe<Chart> chart;
    const auto bank = makeCycles(count);
    chart.setPhasePoint(count);
    chart.setFixedRange(-70, 0);
    if constexpr (std::is_same_v<Chart, PRPSChart>) {
        chart.setDisplayLineCount(0);
        chart.pause(false);
    }
    chart.open();
    chart.sync();
    auto feed = [&](int i) { chart.addCycleData(bank[i % bank.size()]); };
    for (int i = 0; i < 512; ++i) feed(i);
    chart.frame();
    measure(chart, receive, count, 1024, feed);
    measure(chart, draw, count, 40, [&](int) { chart.frame(); });
    measure(chart, stream, count, 40, [&](int i) { feed(i); chart.frame(); });
}

auto makeFrames(int count) {
    std::array<QVector<LineChart::Series>, 8> frames;
    for (int f = 0; f < 8; ++f) {
        for (int j = 0; j < 8; ++j) {
            LineChart::Series s;
            s.id = QString::number(j);
            s.y.reserve(count);
            for (int i = 0; i < count; ++i) s.y.push_back(j + 0.45 * std::sin(0.01 * i + f));
            frames[f].append(std::move(s));
        }
    }
    return frames;
}

void lineBench(int count) {
    const auto frames = makeFrames(count);
    Probe<LineChart> chart;
    chart.open();
    auto feed = [&](int i) { require(chart.setSeries(frames[i % 8]), "series"); };
    feed(0);
    chart.frame();
    measure(chart, "Line.setSeries", count * 8, 64, feed);
    measure(chart, "Line.stream", count * 8, 20, [&](int i) { feed(i); chart.frame(); });
}

// Time the three submissions together, including context switches and all three GPU tails.
// As in cycleBench, pause(false) keeps the depth deterministic while accepting new rows.
void combined(int phases, int samples, bool rolling = false, bool full = true) {
    const auto bank = makeCycles(phases);
    const auto frames = makeFrames(samples);
    Probe<PRPDChart> pd;
    Probe<PRPSChart> ps;
    Probe<LineChart> line;
    pd.setPhasePoint(phases);
    ps.setPhasePoint(phases);
    pd.setFixedRange(-70, 0);
    ps.setFixedRange(-70, 0);
    if (full) ps.setDisplayLineCount(0);
    if (!rolling) ps.pause(false);
    else ps.setAdaptiveLayoutEnabled(true);
    pd.open();
    ps.open();
    line.open();
    for (const auto& row : bank) {
        pd.addCycleData(row);
        if (!rolling) ps.addCycleData(row);
    }
    auto sync = [&] {
        pd.makeCurrent(); pd.sync();
        ps.makeCurrent(); ps.sync();
        line.makeCurrent(); line.sync();
    };
    auto submit = [&](int i) {
        const auto& row = bank[i % bank.size()];
        pd.addCycleData(row);
        ps.addCycleData(row);
        require(line.setSeries(frames[i % frames.size()]), "combined series");
        pd.makeCurrent(); pd.frame();
        ps.makeCurrent(); ps.frame();
        line.makeCurrent(); line.frame();
    };
    if (!rolling) {
        batches("ThreeCharts.stream", phases, 20, submit, sync);
        return;
    }

    // Use real elapsed time and the production animation slot. Manually drive one paint
    // per frame so posted QWidget updates do not cause a second paint in the event loop.
    std::array<double, 9> timings{}, submissions{};
    QElapsedTimer clock, timer;
    clock.start();
    qint64 deadline = 20000;
    qint64 firstStart = 0;
    constexpr int batch = 10;
    for (int i = -70; i < int(timings.size()) * batch; ++i) {
        const qint64 wait = deadline - clock.nsecsElapsed() / 1000;
        if (wait > 0) QThread::usleep(static_cast<unsigned long>(wait));
        const auto now = clock.nsecsElapsed() / 1000;
        if (i == 0) firstStart = now;
        deadline = std::max(deadline + 20000, now);
        timer.start();
        require(QMetaObject::invokeMethod(&ps, "updatePRPSAnimation", Qt::DirectConnection), "PRPS clock");
        submit(i + 70);
        if (i >= 0) submissions[i / batch] += timer.nsecsElapsed() / (1000.0 * batch);
        sync();
        if (i >= 0) timings[i / batch] += timer.nsecsElapsed() / (1000.0 * batch);
    }
    std::fprintf(stderr, "Rolling %d %s, %lld us for %d frames including pacing\n",
        phases, full ? "full" : "default", static_cast<long long>(clock.nsecsElapsed() / 1000 - firstStart),
        int(timings.size()) * batch);
    const auto print = [&](const char* name, auto values) {
        std::sort(values.begin(), values.end());
        std::printf("ThreeCharts.%s,%d,%d,%.4f,%.4f,%.4f\n", name,
            phases, batch, values[4], values.front(), values.back());
    };
    print(full ? "submitFull" : "submitDefault", submissions);
    print(full ? "rollingFull" : "rollingDefault", timings);
    ps.pause(true);
    measure(ps, full ? "PRPS.spreadFull" : "PRPS.spreadDefault", phases, 40, [&](int) { ps.frame(); });
}

void separatedRows() {
    Probe<PRPSChart> chart;
    require(chart.setStaticEvents(events(50, 720, true)), "separated cycles");
    chart.open();
    measure(chart, "PRPS.staticRedraw", 36000, 40, [&](int) { chart.frame(); });
    chart.setAdaptiveLayoutEnabled(true);
    measure(chart, "PRPS.adaptiveStaticRedraw", 36000, 40, [&](int) { chart.frame(); });
}

// 固定数据和滚动位置，让不同版本每帧处理相同数量的脉冲。
void pulseBench(PRPSChart::PulseColorMode mode, int width) {
    constexpr int phases = 2048;
    Probe<PRPSChart> chart;
    chart.setAdaptiveLayoutEnabled(true);
    chart.setPulseColorMode(mode);
    if (width > 0) chart.setPulseLineWidth(float(width));
    chart.setPhasePoint(phases);
    chart.setFixedRange(-70, 0);
    chart.setDisplayLineCount(0);
    chart.pause(false);
    chart.open(1280, 720);
    const auto range = currentLineWidthRange();
    std::fprintf(stderr, "GL line width %.1f to %.1f px\n", range[0], range[1]);
    for (bool peaks : {false, true}) {
        const auto bank = makeCycles(phases, peaks);
        chart.resetData();
        for (const auto& row : bank) chart.addCycleData(row);
        measure(chart, peaks ? "PRPS.peaks" : "PRPS.dense", phases, 20, [&](int i) {
            chart.addCycleData(bank[i % bank.size()]);
            chart.frame();
        });
    }
    for (bool peaks : {false, true}) {
        require(chart.setStaticEvents(events(80, phases, peaks)), "PRPS dense snapshot");
        measure(chart, peaks ? "PRPS.staticPeaks" : "PRPS.staticDense", 80 * phases, 10, [&](int) {
            chart.frame();
        });
    }
}

void picking() {
    Probe<PRPSChart> chart;
    require(chart.setStaticEvents(events(1024, 512)), "snapshot");
    chart.open();
    chart.frame();
    std::uint64_t sum = 0;
    measure(chart, "PRPS.pick", 524288, 12, [&](int i) {
        auto hit = chart.pickStaticEvent({200.0 + (i * 37) % 550, 110.0 + (i * 73) % 260});
        if (hit) sum += 1 + hit->event.sourceEventId;
    });
    std::fprintf(stderr, "pick checksum: %llu\n", static_cast<unsigned long long>(sum));
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    auto format = chartSurfaceFormat();
    if (qEnvironmentVariableIsSet("PG_TRACE_GL")) format.setOption(QSurfaceFormat::DebugContext);
    format.setSwapInterval(0);
    QSurfaceFormat::setDefaultFormat(format);
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    if (argc == 2 && QString::fromLocal8Bit(argv[1]) == "--verify") {
        verify();
        return 0;
    }
    if (argc >= 2 && QString::fromLocal8Bit(argv[1]) == "--prps") {
        const auto mode = argc > 2 ? QString::fromLocal8Bit(argv[2]) : QStringLiteral("classic");
        const int width = argc > 3 ? QString::fromLocal8Bit(argv[3]).toInt() : 0;
        require(argc <= 4 && (mode == "classic" || mode == "gradient") && (argc <= 3 || width > 0),
                "--prps [classic|gradient [pixels]]");
        std::puts("workload,items,batch,median_us,min_us,max_us");
        pulseBench(mode == "gradient" ? PRPSChart::PulseColorMode::Gradient : PRPSChart::PulseColorMode::Classic, width);
        return 0;
    }
    if (argc == 2 && QString::fromLocal8Bit(argv[1]) == "--rolling") {
        std::puts("workload,items,batch,median_us,min_us,max_us");
        combined(512, 2048, true);
        combined(2048, 65536, true);
        combined(2048, 65536, true, false);
        return 0;
    }
    if (argc == 2) {
        QDir dir(QString::fromLocal8Bit(argv[1]));
        require(dir.mkpath("."), "output folder");
        capture(dir);
        return 0;
    }
    std::puts("workload,items,batch,median_us,min_us,max_us");
    for (int n : {512, 2048}) {
        cycleBench<PRPDChart>(n, "PRPD.feed", "PRPD.redraw", "PRPD.stream");
        cycleBench<PRPSChart>(n, "PRPS.feed", "PRPS.redraw", "PRPS.stream");
    }
    for (int n : {2048, 65536}) lineBench(n);
    combined(512, 2048);
    combined(2048, 65536);
    separatedRows();
    picking();
}

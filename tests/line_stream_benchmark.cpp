// One process per mode. The default window uses a native GL context without desktop composition.
#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QScreen>
#include <QTimer>
#include <QWindow>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include "prographics/charts/line/line_chart.h"
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <psapi.h>
#endif
using ProGraphics::LineChart;
namespace {
void check(bool ok, const char* what) {
    if (!ok)
        qFatal("Stream benchmark: %s", what);
}
quint64 privateBytes() {
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX pm{};
    pm.cb = sizeof(pm);
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pm), sizeof(pm)))
        return pm.PrivateUsage;
#endif
    return 0;
}
struct Probe final : LineChart {
    quint64 paints = 0;
    void    paintGL() override {
        LineChart::paintGL();
        ++paints;
    }
    void renderSync() {
        paintGL();
        glFinish();
        check(glGetError() == GL_NO_ERROR, "GL error");
    }
    void describe() {
        std::printf("%s %dx%d DPR=%.2f\n",
                    reinterpret_cast<const char*>(glGetString(GL_RENDERER)),
                    width(),
                    height(),
                    devicePixelRatioF());
    }
};
struct Times {
    QVector<qint64> ns;
    void            print(const char* label) {
        std::sort(ns.begin(), ns.end());
        const auto us = [&](double quantile) { return ns.at(qsizetype(std::ceil(ns.size() * quantile)) - 1) * 1e-3; };
        std::printf("%s_us p50=%.3f p95=%.3f p99=%.3f\n", label, us(.5), us(.95), us(.99));
    }
};

// Repaint the same data, then pan/zoom, scroll a ring and link eight panels.
void densityScenes(Probe& chart, const QStringList& args) {
    const bool visible = args.contains("--visible");
    if (args.contains("--extrema"))
        chart.setSamplingMode(LineChart::SamplingMode::PixelExtrema);
    const bool    irregular = args.contains("--explicit");
    const bool    smooth    = args.contains("--smooth");
    const int     points    = args.contains("--huge") ? 1310720 : 131072;
    constexpr int warm = 12, frames = 100, channels = 8, step = 64;
    std::mt19937  random(174);
    const auto    signal = [&](int i, int j) {
        const double y = smooth ? std::sin(j * .0009 * (i + 1)) : 2. * random() / random.max() - 1.;
        return i * 2.5 + (j % 16381 == 0 ? 1.18 : j % 13297 == 0 ? -1.18 : y);
    };
    const auto                      time = [&](int j) { return j + (irregular ? .3 * std::sin(j * .013) : 0.); };
    QVector<LineChart::Series>      data;
    QVector<LineChart::SampleBatch> next;
    for (int i = 0; i < channels; ++i) {
        auto& s = data.emplaceBack();
        s.id    = QString::number(i);
        s.y.reserve(points);
        if (irregular)
            s.x.reserve(points);
        for (int j = 0; j < points; ++j) {
            s.y.append(signal(i, j));
            if (irregular)
                s.x.append(time(j));
        }
        next.append({s.id});
    }
    chart.setAttribute(Qt::WA_DontShowOnScreen, !visible);
    chart.resize(960, 480);
    chart.setHoverEnabled(false);
    check(chart.setViewRange({0, double(points - 1)}, {-1.25, 18.75}), "density view");
    chart.show();
    QApplication::processEvents();
    check(chart.isValid(), "native GL required");
    chart.makeCurrent();
    chart.describe();
    if (visible)
        chart.doneCurrent();
    QEventLoop loop;
    QTimer     timeout;
    timeout.setSingleShot(true);
    quint64 before = 0;
    QObject::connect(&timeout, &QTimer::timeout, &loop, [] { qFatal("No frame swap"); });
    QObject::connect(&chart, &QOpenGLWidget::frameSwapped, &loop, [&] {
        if (chart.paints > before)
            loop.quit();
    });
    const auto present = [&] {
        if (!visible)
            return chart.renderSync();
        before = chart.paints;
        timeout.start(5000);
        chart.update();
        loop.exec();
        timeout.stop();
    };
    QElapsedTimer timer;
    timer.start();
    check(chart.setSeries(std::move(data)), "initial data");
    present();
    std::printf("%s density %s %s %dx%d cold=%.3fms warm=%d frames=%d\n",
                visible ? "swap" : "glFinish",
                smooth ? "smooth" : "noise",
                irregular ? "xy" : "y",
                channels,
                points,
                timer.nsecsElapsed() / 1e6,
                warm,
                frames);
    std::printf(
        "mode=%s screen_hz=%.2f\n", args.contains("--extrema") ? "extrema" : "full", chart.screen()->refreshRate());
    const auto measure = [&](const char* scene, auto update) {
        Times         total;
        int           exposed = 0;
        QElapsedTimer elapsed;
        for (int frame = 0; frame < frames + warm; ++frame) {
            if (frame == warm)
                elapsed.start();
            timer.restart();
            update(frame);
            present();
            if (frame >= warm) {
                total.ns.append(timer.nsecsElapsed());
                if (visible && chart.windowHandle() && chart.windowHandle()->isExposed())
                    ++exposed;
            }
        }
        std::printf("elapsed_ms=%.3f exposed_frames=%d ", elapsed.nsecsElapsed() / 1e6, exposed);
        const auto stats = chart.lastDrawStats();
        std::printf("visible=%llu drawn=%llu index_bytes=%llu ",
                    stats.visibleSamples,
                    stats.drawnSamples,
                    stats.indexUploadBytes);
        total.print(scene);
        std::fflush(stdout);
    };
    measure("fixed", [](int) {});
    measure("pan", [&](int i) {
        const double left = points * .25 * i / (frames + warm);
        check(chart.setXRange({left, left + points * .75}), "pan");
    });
    measure("zoom", [&](int i) {
        const double half = points * (.25 + .21 * std::cos(i * .09));
        check(chart.setXRange({points * .5 - half, points * .5 + half}), "zoom");
    });
    measure("scroll", [&](int frame) {
        for (int i = 0; i < channels; ++i) {
            auto& b = next[i];
            b.y.clear();
            b.x.clear();
            for (int j = 0; j < step; ++j) {
                const int k = points + frame * step + j;
                b.y.append(signal(i, k));
                if (irregular)
                    b.x.append(time(k));
            }
        }
        const double left = (frame + 1) * step;
        check(chart.appendSamples(next, points) && chart.setXRange({left, left + points - 1}), "scroll");
    });
    auto snapshot = chart.series();
    check(chart.setPanelGrid(4, 2) && chart.setSeries(std::move(snapshot)), "panels");
    chart.setLinkedAxes(Qt::Horizontal);
    measure("panels", [&](int i) {
        const double left = points * .25 * i / (frames + warm) + (frames + warm) * step;
        check(chart.setPanelRange(0, {left, left + points * .75}, {-1.25, 1.25}), "linked pan");
    });
}
} // namespace
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    const auto   args    = app.arguments();
    const bool   visible = args.contains("--visible"), explicitX = args.contains("--explicit");
    const bool   incremental = args.contains("--append");
    const bool   scroll      = args.contains("--scroll");
    const bool   reuse       = args.contains("--reuse");
    check(!(reuse && incremental), "--reuse is for replacement only");
    const int     channels = args.contains("--large") ? 8 : 4;
    const int     count    = args.contains("--large") ? 131072 : 65536;
    constexpr int step = 64, warmup = 30, frames = 200;
    Probe         chart;
    if (args.contains("--density")) {
        densityScenes(chart, args);
        return 0;
    }
    chart.setAttribute(Qt::WA_DontShowOnScreen, !visible);
    chart.resize(960, 480);
    chart.setHoverEnabled(false);
    check(chart.setViewRange({0, count + double(step) * (warmup + frames)}, {-2, 2.0 * channels}), "view range");
    QVector<LineChart::Series>      data;
    QVector<LineChart::SampleBatch> incoming;
    for (int i = 0; i < channels; ++i) {
        LineChart::Series series;
        series.id = QString::number(i);
        for (int j = 0; j < count; ++j) {
            series.y.append(2 * i + std::sin(j * .0009 * (i + 1)));
            if (explicitX)
                series.x.append(double(j));
        }
        data.append(series);
        incoming.append({series.id});
    }
    check(chart.setSeries(data), "initial frame");
    QVector<LineChart::Series> previous;
    if (reuse) {
        previous = data;
        for (auto& s : previous) {
            s.y.detach();
            if (explicitX)
                s.x.detach();
        }
    }
    if (incremental)
        data.clear();
    chart.show();
    QApplication::processEvents();
    check(chart.isValid(), "native OpenGL 4.1 required");
    chart.makeCurrent();
    chart.describe();
    if (visible)
        chart.doneCurrent();
    else
        chart.renderSync();
    QEventLoop loop;
    QTimer     timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, [] { qFatal("No swap within 5s"); });
    auto last = chart.dataUploadCount();
    QObject::connect(&chart, &QOpenGLWidget::frameSwapped, &loop, [&] {
        if (chart.dataUploadCount() > last)
            loop.quit();
    });
    Times         prep, submit, view, draw, total;
    quint64       memoryStart = 0, memoryMax = 0, bytes = 0;
    QElapsedTimer duration;
    for (int frame = 0; frame < warmup + frames; ++frame) {
        for (int i = 0; i < channels; ++i) {
            auto& chunk = incoming[i];
            chunk.y.resize(step);
            if (explicitX)
                chunk.x.resize(step);
            for (int j = 0; j < step; ++j) {
                const int k = count + frame * step + j;
                chunk.y[j]  = 2 * i + std::sin(k * .0009 * (i + 1));
                if (explicitX)
                    chunk.x[j] = double(k);
            }
        }
        if (frame == warmup) {
            memoryStart = privateBytes();
            duration.start();
        }
        const auto previousBytes = chart.dataUploadBytes();
        last                     = chart.dataUploadCount();
        QElapsedTimer clock;
        clock.start();
        if (reuse) {
            data.swap(previous);
            for (int i = 0; i < channels; ++i) {
                auto&       s      = data[i];
                const auto& before = previous.at(i);
                const auto& chunk  = incoming.at(i);
                const auto  shift =
                    [&](QVector<double>& out, const QVector<double>& source, const QVector<double>& tail) {
                        auto* dst = out.data();
                        std::copy_n(source.constData() + step, count - step, dst);
                        std::copy_n(tail.constData(), step, dst + count - step);
                    };
                shift(s.y, before.y, chunk.y);
                if (explicitX)
                    shift(s.x, before.x, chunk.x);
                else
                    s.xStart = before.xStart + step;
            }
        } else if (!incremental) {
            for (int i = 0; i < channels; ++i) {
                auto&       s     = data[i];
                const auto& batch = incoming.at(i);
                s.y.remove(0, step);
                s.y.append(batch.y);
                if (explicitX) {
                    s.x.remove(0, step);
                    s.x.append(batch.x);
                } else
                    s.xStart += step;
            }
        }
        const auto ready = clock.nsecsElapsed();
        check(incremental ? chart.appendSamples(incoming, count) : chart.setSeries(data), "update");
        const auto submitted = clock.nsecsElapsed();
        if (scroll) {
            const double left = (frame + 1) * step;
            check(chart.setXRange({left, left + count - 1}), "follow range");
        }
        const auto positioned = clock.nsecsElapsed();
        if (visible) {
            timeout.start(5000);
            loop.exec();
            timeout.stop();
        } else
            chart.renderSync();
        const auto finished = clock.nsecsElapsed();
        check(chart.dataUploadCount() == last + 1, "expected a single upload");
        if (frame >= warmup) {
            prep.ns.append(ready);
            submit.ns.append(submitted - ready);
            view.ns.append(positioned - submitted);
            draw.ns.append(finished - positioned);
            total.ns.append(finished);
            memoryMax = std::max(memoryMax, privateBytes());
            bytes += chart.dataUploadBytes() - previousBytes;
        }
    }
    std::printf("%s %s %s %dx%d step=%d warmup=%d measured=%d elapsed_ms=%lld bytes_per_frame=%llu "
                "private_MiB(start/peak/end)=%.2f/%.2f/%.2f\n",
                visible ? "swap" : "glFinish",
                incremental ? "append"
                : reuse     ? "reuse"
                            : "replace",
                explicitX ? "xy" : "y",
                channels,
                count,
                step,
                warmup,
                frames,
                duration.elapsed(),
                bytes / frames,
                memoryStart / 1048576.,
                memoryMax / 1048576.,
                privateBytes() / 1048576.);
    prep.print("prepare");
    submit.print("submit");
    if (scroll)
        view.print("follow");
    draw.print("draw");
    total.print("total");
}

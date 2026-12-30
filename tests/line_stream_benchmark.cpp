// One process per mode. The default window uses a native GL context without desktop composition.
#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <cstdio>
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

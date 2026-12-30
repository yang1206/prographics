// Manual Release benchmark. Time synchronous Alt-drag handling, excluding repaint.
#include "prographics/charts/line/line_chart.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <random>

using ProGraphics::LineChart;

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    for (QString mode : {"noise", "sine", "duplicate", "gap"}) {
        LineChart chart;
        chart.resize(1280, 720);
        chart.setCursorsEnabled(true);
        constexpr int n = 131072;
        QVector<LineChart::Series> batch(8);
        std::mt19937 random(77);
        for (int k = 0; k < batch.size(); ++k) {
            auto& s = batch[k];
            s.id = QString::number(k);
            if (mode == "duplicate") s.x.fill(n / 2, n);
            s.y.resize(n);
            for (int i = 0; i < n; ++i) {
                if (mode == "gap") s.y[i] = 1;
                else if (mode == "sine") s.y[i] = std::sin(i * 0.001 + k);
                else s.y[i] = 2.0 * random() / random.max() - 1;
            }
        }
        if (!chart.setSeries(batch) || !chart.setViewRange({0, n - 1}, {-1.1, 1.1})) return 1;
        const auto center = chart.plotRect().center();
        auto send = [&](QEvent::Type type, QPointF pos, Qt::MouseButton button) {
            QMouseEvent event(type, pos, chart.mapToGlobal(pos), button, Qt::LeftButton, Qt::AltModifier);
            QApplication::sendEvent(&chart, &event);
        };
        send(QEvent::MouseButtonPress, center, Qt::LeftButton);
        std::array<double, 9> times{};
        unsigned long long checksum = 0;
        for (int b = -1; b < int(times.size()); ++b) {
            QElapsedTimer timer;
            timer.start();
            for (int i = 0; i < 8; ++i) {
                send(QEvent::MouseMove, center + QPointF((37*i+13*b)%350, (71*i+27*b)%200), Qt::NoButton);
                const auto hit = chart.cursor(0);
                if (!hit) return 2;
                checksum = checksum * 31 + hit->index + 1 + n * hit->seriesId.toInt();
            }
            if (b >= 0) times[b] = timer.nsecsElapsed() / 8000.0;
        }
        std::sort(times.begin(), times.end());
        std::printf("%s median_us=%.4f checksum=%llu\n", qPrintable(mode), times[4], checksum);
        chart.clear();
        if (chart.cursor(0) || chart.sampleAt(center)) return 3;
    }
}

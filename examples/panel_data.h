#pragma once
#include <array>
#include <cmath>
#include <prographics/charts/line/line_chart.h>

namespace ProGraphics::Demo {
using PanelFrames = std::array<QVector<LineChart::Series>, 2>;
inline PanelFrames panelFrames(LineChart& chart, int count, bool bench) {
    chart.setPanelGrid(4, 2);
    chart.setLinkedAxes(Qt::Horizontal);

    auto cfg         = chart.config();
    cfg.names.x.text = "Time";
    cfg.names.x.unit = "ms";
    cfg.names.y.unit = "mV";
    chart.setConfig(cfg);

    // 两帧交替，生成信号不计入提交耗时。第二帧 CH6 缺失。
    PanelFrames frames;
    for (int frame = 0; frame < 2; ++frame) {
        for (int i = 0; i < 8; ++i) {
            LineChart::Series s;
            s.id = s.name = QStringLiteral("CH%1").arg(i + 1);
            s.color       = QColor::fromHsv((180 + 43 * i) % 360, 150, 255);
            s.xStep       = 0.001;
            if (bench || !frame || i != 5) {
                s.y.resize(count);
                for (int j = 0; j < count; ++j)
                    s.y[j] = (i + 1) * std::sin((20 + i) * double(j) / count + frame);
                s.y[count / 2] = 2 * (i + 1);
            }
            frames[frame].append(std::move(s));
        }
    }
    return frames;
}
} // namespace ProGraphics::Demo

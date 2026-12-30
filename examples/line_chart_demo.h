#pragma once
#include <array>
#include "prographics/charts/line/line_chart.h"

// 示例侧测量，不进入库组件的热路径。
class DemoLineChart final : public ProGraphics::LineChart {
    Q_OBJECT
  public:
    using ProGraphics::LineChart::LineChart;

  signals:
    void paintMeasured(double milliseconds);

  protected:
    void paintGL() override {
        QElapsedTimer clock;
        clock.start();
        ProGraphics::LineChart::paintGL();
        emit paintMeasured(clock.nsecsElapsed() / 1e6);
    }
};
// 三个波形场景和八通道子图保持相同的通道颜色。
inline const std::array<QColor, 8>
    demoChannelColors{"#2675e8", "#e18221", "#179d70", "#cf5281", "#8852d4", "#d55040", "#099aad", "#6776d8"};
QVector<ProGraphics::LineChart::Series> makeLineSeriesLayout(bool irregular);
class DemoPage;
enum class LineScene { Basic, Stream, Dense };
DemoPage* createLineLinkDemo();
DemoPage* createLineAxisDemo();
DemoPage* createPanelDemo();
DemoPage* createLineChartDemo(LineScene scene, quint32 randomSeed);
struct LineDemoFeedStats {
    quint64 submitted = 0, displayed = 0, rejected = 0;
    bool    pending = false;
};
LineDemoFeedStats lineDemoFeedStats(QWidget* demo);

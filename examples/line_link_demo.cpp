#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <cmath>
#include <numbers>
#include "line_chart_demo.h"
#include "prographics/charts/line/line_chart_link.h"
#include "theme_selector.h"

namespace {
using Chart = ProGraphics::LineChart;

Chart* addWaveform(QVBoxLayout* layout, bool voltage) {
    auto* chart = new Chart;
    chart->setObjectName(voltage ? "voltageChart" : "currentChart");
    chart->setMinimumSize(300, 160);
    chart->setAxisName('x', QStringLiteral("时间"), voltage ? "ms" : "μs");
    chart->setAxisName('y', voltage ? QStringLiteral("电压") : QStringLiteral("电流"), voltage ? "V" : "mA");
    Chart::Series s;
    s.id        = voltage ? "CH1" : "CH2";
    s.color     = voltage ? QColor("#19b6d5") : QColor("#f29a44");
    s.xTimeUnit = voltage ? Chart::TimeUnit::Milliseconds : Chart::TimeUnit::Microseconds;
    s.xStep     = voltage ? .005 : 5.;
    for (int i = 0; i <= 1000; ++i) {
        const double phase = i * 2. * std::numbers::pi / 100.;
        s.y.append(voltage ? 3 * std::sin(phase) : 18 * std::sin(phase - .45) + 2 * std::sin(phase * 3));
    }
    chart->setSeries({s});
    chart->setTheme(ProGraphics::ChartTheme::dark());
    chart->setCrosshairEnabled(true);
    chart->setBoxZoomEnabled(true);
    chart->setCursorsEnabled(true);
    if (voltage) {
        chart->setCursor(0, s.id, 125);
        chart->setCursor(1, s.id, 225);
    }
    auto* bar = new QHBoxLayout;
    bar->addWidget(new QLabel(voltage ? QStringLiteral("CH1   电压 · 毫秒") : QStringLiteral("CH2   电流 · 微秒")));
    bar->addStretch();
    auto* undo = new QPushButton(QStringLiteral("撤销"));
    auto* redo = new QPushButton(QStringLiteral("重做"));
    auto* fit  = new QPushButton(QStringLiteral("全幅"));
    for (auto* button : {undo, redo, fit})
        bar->addWidget(button);
    const auto refresh = [=] {
        undo->setEnabled(chart->canUndoView());
        redo->setEnabled(chart->canRedoView());
    };
    refresh();
    QObject::connect(chart, &Chart::viewHistoryChanged, chart, refresh);
    QObject::connect(undo, &QPushButton::clicked, chart, &Chart::undoView);
    QObject::connect(redo, &QPushButton::clicked, chart, &Chart::redoView);
    QObject::connect(fit, &QPushButton::clicked, chart, &Chart::resetView);
    layout->addLayout(bar);
    layout->addWidget(chart, 1);
    return chart;
}
} // namespace

QWidget* createLineLinkDemo(QWidget* parent) {
    auto* window = new QWidget(parent, Qt::Window);
    window->setObjectName("lineLinkWindow");
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->setWindowTitle(QStringLiteral("ProGraphics · 双通道联动测量"));
    window->resize(1080, 780);
    auto* layout = new QVBoxLayout(window);
    auto* top    = new QHBoxLayout;
    layout->addLayout(top);
    auto* voltage = addWaveform(layout, true);
    auto* current = addWaveform(layout, false);
    auto* group   = new ProGraphics::LineChartLink(window);
    group->addChart(voltage);
    group->addChart(current, {-1, .001});
    auto* view  = new QCheckBox(QStringLiteral("联动时间轴"));
    auto* cross = new QCheckBox(QStringLiteral("十字光标"));
    auto* box   = new QCheckBox(QStringLiteral("框选放大"));
    for (auto* control : {view, cross, box}) {
        control->setChecked(true);
        top->addWidget(control);
    }
    top->addStretch();
    auto* theme = createThemeSelector(window, {voltage, current});
    theme->setCurrentIndex(1);
    top->addWidget(theme);
    QObject::connect(view, &QCheckBox::toggled, group, [group](bool on) {
        group->setViewAxes(on ? Qt::Orientations(Qt::Horizontal) : Qt::Orientations{});
    });
    for (auto* chart : {voltage, current}) {
        QObject::connect(box, &QCheckBox::toggled, chart, &Chart::setBoxZoomEnabled);
        QObject::connect(cross, &QCheckBox::toggled, chart, &Chart::setCrosshairEnabled);
    }
    auto* hint = new QLabel(QStringLiteral(
        "关闭框选后左键平移。Shift 限定 X 轴，Ctrl 限定 Y 轴。Alt + 左键或右键放置 A、B 游标。Home 恢复全幅。"));
    hint->setWordWrap(true);
    layout->addWidget(hint);
    return window;
}

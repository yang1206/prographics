#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <cmath>
#include <numbers>
#include "demo_page.h"
#include "line_chart_demo.h"
#include "prographics/charts/line/line_chart_link.h"

namespace {
using Chart = ProGraphics::LineChart;

Chart* addWaveform(DemoPage* page, bool voltage) {
    auto* layout = page->canvas;
    auto* chart  = new Chart;
    chart->setObjectName(voltage ? "voltageChart" : "currentChart");
    chart->setMinimumSize(270, 105);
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
    page->report(chart, voltage ? "导出电压" : "导出电流");
    layout->addLayout(bar);
    layout->addWidget(chart, 1);
    return chart;
}
} // namespace

DemoPage* createLineLinkDemo() {
    auto* window = new DemoPage;
    window->setObjectName("lineLinkWindow");
    auto* top     = window->tools;
    auto* voltage = addWaveform(window, true);
    auto* current = addWaveform(window, false);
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
    window->section("联动方式");
    auto* linkY = new QCheckBox("同时联动幅值轴");
    window->options->addWidget(linkY);
    auto* measure = new QCheckBox("双游标测量");
    measure->setChecked(true);
    window->options->addWidget(measure);
    auto* note = new QLabel("上图以毫秒显示，下图以微秒显示。默认仅同步时间，幅值独立缩放。");
    note->setWordWrap(true);
    window->options->addWidget(note);
    const auto updateLink = [=] {
        linkY->setEnabled(view->isChecked());
        group->setViewAxes(!view->isChecked()   ? Qt::Orientations{}
                           : linkY->isChecked() ? Qt::Horizontal | Qt::Vertical
                                                : Qt::Horizontal);
    };
    QObject::connect(view, &QCheckBox::toggled, group, updateLink);
    QObject::connect(linkY, &QCheckBox::toggled, group, updateLink);
    for (auto* chart : {voltage, current}) {
        QObject::connect(measure, &QCheckBox::toggled, chart, &Chart::setCursorsEnabled);
        QObject::connect(box, &QCheckBox::toggled, chart, &Chart::setBoxZoomEnabled);
        QObject::connect(cross, &QCheckBox::toggled, chart, &Chart::setCrosshairEnabled);
    }
    window->tip->setText(
        "左键框选，关闭框选后可平移。Shift 限定 X 轴，Ctrl 限定 Y 轴。Alt + 左 / 右键放置 A、B 游标。");
    return window;
}

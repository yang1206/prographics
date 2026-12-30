#include <QCheckBox>
#include <QComboBox>
#include "demo_page.h"
#include "line_chart_demo.h"
#include "panel_data.h"
DemoPage* createPanelDemo() {
    using namespace ProGraphics;
    auto* page  = new DemoPage;
    auto* chart = new LineChart;
    chart->setObjectName("panelChart");
    page->canvas->addWidget(chart, 1);
    page->report(chart);
    auto* link = new QCheckBox("联动时间轴");
    link->setChecked(true);
    auto* missing = new QCheckBox("模拟 CH6 缺测");
    auto* box     = new QCheckBox("框选放大");
    auto* fit     = new QPushButton("恢复全幅");
    page->tools->addWidget(link);
    page->tools->addWidget(missing);
    page->tools->addStretch();
    page->tools->addWidget(fit);
    page->section("显示与交互");
    page->options->addWidget(box);
    auto* samples = new QComboBox;
    samples->addItems({"4,096", "16,384", "131,072"});
    page->field("每通道点数", samples);
    auto       frames = std::make_shared<Demo::PanelFrames>();
    const auto load   = [=] {
        *frames = Demo::panelFrames(*chart, std::array{4096, 16384, 131072}[samples->currentIndex()], false);
        for (auto& frame : *frames)
            for (int channel = 0; channel < frame.size(); ++channel)
                frame[channel].color = demoChannelColors[channel];
        chart->setLinkedAxes(link->isChecked() ? Qt::Horizontal : Qt::Orientations{});
        chart->setSeries(frames->at(missing->isChecked() ? 1 : 0));
        chart->resetView();
    };
    QObject::connect(samples, &QComboBox::currentIndexChanged, chart, load);
    QObject::connect(missing, &QCheckBox::toggled, chart, [=](bool on) { chart->setSeries(frames->at(on ? 1 : 0)); });
    QObject::connect(link, &QCheckBox::toggled, chart, [chart](bool on) {
        chart->setLinkedAxes(on ? Qt::Horizontal : Qt::Orientations{});
    });
    QObject::connect(box, &QCheckBox::toggled, chart, &LineChart::setBoxZoomEnabled);
    QObject::connect(fit, &QPushButton::clicked, chart, &LineChart::resetView);
    page->tip->setText("双击子图放大或还原，拖动分隔线调整大小。关闭联动可单独缩放每个通道。");
    load();
    return page;
}

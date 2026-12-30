#include "offline_demo.h"
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QThread>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include "demo_page.h"
#include "prographics/charts/prpd/prpd.h"
#include "prographics/charts/prps/prps.h"
#include "prps_cycle_data.h"
#include "prps_style_controls.h"

using namespace ProGraphics;

DemoPage* createOfflineDemo() {
    auto* window     = new DemoPage;
    auto* layout     = window->canvas;
    auto* controls   = window->tools;
    auto* eventCount = new QSpinBox(window);
    eventCount->setRange(1, 1'000'000);
    eventCount->setValue(2514);
    eventCount->setSingleStep(1000);
    auto* regenerate = new QPushButton(QStringLiteral("生成数据"), window);
    auto* clear      = new QPushButton(QStringLiteral("清空快照"), window);
    auto* sample     = new QComboBox(window);
    sample->addItems({QStringLiteral("50 周期示例"), QStringLiteral("逐事件序列")});
    controls->addWidget(sample);
    auto* countLabel    = new QLabel(QStringLiteral("事件数量"), window);
    auto* eventSettings = new QHBoxLayout;
    eventSettings->addWidget(countLabel);
    eventSettings->addWidget(eventCount, 1);
    window->options->addLayout(eventSettings);
    controls->addWidget(regenerate);
    controls->addWidget(clear);
    window->section("显示选项");
    auto* charts = new QTabWidget(window);
    auto* prpd   = new PRPDChart(charts);
    auto* prps   = new PRPSChart(charts);
    prpd->setAdaptiveLayoutEnabled(true);
    auto* prpdLayoutCheck = new QCheckBox(QStringLiteral("PRPD 自适应布局"), window);
    prpdLayoutCheck->setChecked(prpd->isAdaptiveLayoutEnabled());
    window->options->addWidget(prpdLayoutCheck);
    QObject::connect(prpdLayoutCheck, &QCheckBox::toggled, prpd, &PRPDChart::setAdaptiveLayoutEnabled);
    prps->setAdaptiveLayoutEnabled(true);
    auto* adaptiveLayoutCheck = new QCheckBox(QStringLiteral("PRPS 自适应布局"), window);
    adaptiveLayoutCheck->setChecked(prps->isAdaptiveLayoutEnabled());
    adaptiveLayoutCheck->setToolTip(
        QStringLiteral("调整窗口或拖动旋转，观察相位、幅值和右侧序列轴。取消勾选可对比原布局。"));
    window->options->addWidget(adaptiveLayoutCheck);
    QObject::connect(adaptiveLayoutCheck, &QCheckBox::toggled, prps, &PRPSChart::setAdaptiveLayoutEnabled);
    auto* pulses = new Demo::PulseControls(prps);
    window->options->addWidget(pulses);
    auto* tooltipCheck = new QCheckBox(QStringLiteral("悬浮提示"), window);
    auto* legendCheck  = new QCheckBox(QStringLiteral("颜色分度条"), window);
    tooltipCheck->setChecked(prpd->isStaticTooltipEnabled());
    legendCheck->setChecked(prpd->isStaticColorLegendEnabled());
    window->options->addWidget(tooltipCheck);
    window->options->addWidget(legendCheck);
    auto* selectionControls = new QWidget(window);
    auto* selectionLayout   = new QVBoxLayout(selectionControls);
    selectionLayout->addWidget(new QLabel("选区工具"));
    selectionLayout->setContentsMargins(0, 0, 0, 0);
    auto* selectionMode = new QComboBox(selectionControls);
    selectionMode->addItem(QStringLiteral("普通交互"), static_cast<int>(Coordinate2D::SelectionMode::Disabled));
    selectionMode->addItem(QStringLiteral("矩形选区"), static_cast<int>(Coordinate2D::SelectionMode::Rectangle));
    selectionMode->addItem(QStringLiteral("多边形圈选"), static_cast<int>(Coordinate2D::SelectionMode::Polygon));
    selectionMode->setToolTip(QStringLiteral("在 PRPD 绘图区按住左键拖动，释放提交。Esc 取消。"));
    auto* cancelSelection = new QPushButton(QStringLiteral("取消绘制"), selectionControls);
    auto* clearSelection  = new QPushButton(QStringLiteral("清空选区"), selectionControls);
    selectionLayout->addWidget(selectionMode);
    selectionLayout->addWidget(cancelSelection);
    selectionLayout->addWidget(clearSelection);
    window->options->addWidget(selectionControls);
    controls->addStretch();
    QObject::connect(tooltipCheck, &QCheckBox::toggled, prpd, &PRPDChart::setStaticTooltipEnabled);
    QObject::connect(legendCheck, &QCheckBox::toggled, prpd, &PRPDChart::setStaticColorLegendEnabled);
    charts->addTab(prpd, QStringLiteral("PRPD 相幅分布"));
    charts->addTab(prps, QStringLiteral("PRPS 事件序列"));
    charts->setCurrentIndex(1);
    layout->addWidget(charts, 1);
    auto*      status            = window->tip;
    auto*      exportPd          = window->report(prpd);
    auto*      exportPs          = window->report(prps);
    const auto updateTabControls = [=](int tab) {
        exportPd->setVisible(tab == 0);
        exportPs->setVisible(tab == 1);
        prpdLayoutCheck->setVisible(tab == 0);
        adaptiveLayoutCheck->setVisible(tab == 1);
        pulses->setVisible(tab == 1);
        tooltipCheck->setVisible(tab == 0);
        legendCheck->setVisible(tab == 0);
        selectionControls->setVisible(tab == 0);
        if (tab == 0)
            window->setOptionsVisible(true);
    };
    updateTabControls(charts->currentIndex());
    QObject::connect(charts, &QTabWidget::currentChanged, window, updateTabControls);
    QObject::connect(selectionMode, &QComboBox::currentIndexChanged, prpd, [=](int) {
        prpd->setSelectionMode(static_cast<Coordinate2D::SelectionMode>(selectionMode->currentData().toInt()));
    });
    QObject::connect(cancelSelection, &QPushButton::clicked, prpd, &Coordinate2D::cancelSelection);
    QObject::connect(clearSelection, &QPushButton::clicked, prpd, &Coordinate2D::clearSelection);
    QObject::connect(prpd, &Coordinate2D::selectionFinished, window, [=](const Coordinate2D::SelectionRegion& region) {
        const auto* rectangle = std::get_if<QRectF>(&region);
        const auto  bounds    = rectangle ? *rectangle : std::get<QPolygonF>(region).boundingRect();
        const auto  kind      = rectangle ? QStringLiteral("矩形")
                                          : QStringLiteral("多边形（%1 个顶点）").arg(std::get<QPolygonF>(region).size());
        status->setText(QStringLiteral("%1选区 · 相位 %2–%3 ° · 幅值 %4–%5 dBm")
                            .arg(kind)
                            .arg(bounds.left(), 0, 'f', 2)
                            .arg(bounds.right(), 0, 'f', 2)
                            .arg(bounds.top(), 0, 'f', 2)
                            .arg(bounds.bottom(), 0, 'f', 2));
    });
    QObject::connect(prpd, &Coordinate2D::selectionCanceled, window, [=] {
        status->setText(prpd->selection() ? QStringLiteral("已取消本次绘制，保留上一选区")
                                          : QStringLiteral("已取消选区绘制"));
    });
    QObject::connect(
        prpd, &Coordinate2D::selectionCleared, window, [=] { status->setText(QStringLiteral("已清空选区")); });

    struct Result {
        PRPDHistogramSnapshot::Ptr histogram;
        PRPSEventSnapshot::Ptr     events;
        QString                    error;
    };
    // 不等待 worker；窗口关闭会自动断开 finished 的 GUI 接收者，worker 自行完成及释放。
    auto generation = std::make_shared<unsigned>(0);
    auto load       = [=] {
        const int  count  = eventCount->value();
        const bool cycles = sample->currentIndex() == 0;
        sample->setEnabled(false);
        if (!cycles)
            window->setOptionsVisible(true);
        countLabel->setVisible(!cycles);
        eventCount->setVisible(!cycles);
        const unsigned requested = ++*generation;
        regenerate->setEnabled(false);
        eventCount->setEnabled(false);
        status->setText(QStringLiteral("正在后台准备快照…"));
        auto  result = std::make_shared<Result>();
        auto* worker = QThread::create([result, count, cycles] {
            constexpr std::size_t phaseBins     = PRPDConstants::PHASE_POINTS;
            constexpr std::size_t amplitudeBins = PRPDConstants::AMPLITUDE_BINS;
            PRPDHistogramData     histogram;
            histogram.phaseBins     = phaseBins;
            histogram.amplitudeBins = amplitudeBins;
            for (std::size_t i = 0; i <= phaseBins; ++i)
                histogram.phaseEdges.push_back(360.0 * i / phaseBins);
            for (std::size_t i = 0; i <= amplitudeBins; ++i)
                histogram.amplitudeEdges.push_back(-70.0 + 70.0 * i / amplitudeBins);
            histogram.counts.resize(phaseBins * amplitudeBins);
            PRPSEventSequenceData sequence;
            if (cycles) {
                sequence = Demo::cycleExample();
            } else {
                sequence.sequence = {0.0, static_cast<double>(std::max(1, count - 1)), QStringLiteral("事件序号"), {}};
                sequence.events.reserve(static_cast<std::size_t>(count));
                for (std::uint64_t i = 0; i < static_cast<std::uint64_t>(count); ++i) {
                    const double phase     = static_cast<double>((i * 137) % 3600) / 10.0;
                    const double amplitude = -65.0 + static_cast<double>((i * 19) % 60);
                    sequence.events.push_back({phase, amplitude, static_cast<double>(i), 10000 + i});
                }
            }
            for (const auto& event : sequence.events) {
                // 两组示例的相位都能精确到 0.1°。先恢复整数，避免把 37.8° 等边界值分到前一格。
                const auto phaseTenths = static_cast<std::size_t>(std::lround(event.phase * 10));
                const auto p           = phaseTenths * phaseBins / 3600;
                const auto a           = static_cast<std::size_t>((event.amplitude + 70.0) / 70.0 * amplitudeBins);
                ++histogram.counts[p * amplitudeBins + a];
            }
            result->histogram = PRPDHistogramSnapshot::prepare(std::move(histogram), {}, &result->error);
            if (result->histogram)
                result->events = PRPSEventSnapshot::prepare(std::move(sequence), &result->error);
        });
        QObject::connect(
            worker,
            &QThread::finished,
            window,
            [=] {
                sample->setEnabled(true);
                regenerate->setEnabled(true);
                eventCount->setEnabled(true);
                if (requested != *generation)
                    return; // 后发请求或清空使旧结果失效
                if (!result->histogram || !result->events) {
                    status->setText(result->error);
                    return;
                }
                prpd->setStaticHistogram(result->histogram);
                prps->setStaticEvents(result->events);
                status->setText(QStringLiteral("PRPD 和 PRPS 共用 %1 条合成数据。单击 PRPS 竖线查看源 ID。")
                                    .arg(result->events->data().events.size()));
            },
            Qt::QueuedConnection);
        QObject::connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
    };
    QObject::connect(regenerate, &QPushButton::clicked, window, load);
    QObject::connect(sample, &QComboBox::currentIndexChanged, window, load);
    QObject::connect(clear, &QPushButton::clicked, window, [=] {
        ++*generation;
        prpd->clearStaticHistogram();
        prps->clearStaticEvents();
        status->setText(QStringLiteral("已清空快照"));
    });
    QObject::connect(prps, &PRPSChart::staticEventSelected, window, [=](quint64 id, quint64 index) {
        status->setText(QStringLiteral("源事件 ID %1 · 快照索引 %2").arg(id).arg(index));
    });
    load();
    return window;
}

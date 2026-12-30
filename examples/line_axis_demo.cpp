#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <cmath>
#include "line_chart_demo.h"
#include "theme_selector.h"
#include "chart_export_dialog.h"

QWidget* createLineAxisDemo(QWidget* parent) {
    using Chart  = ProGraphics::LineChart;
    auto* window = new QWidget(parent, Qt::Window);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->setObjectName("lineAxisWindow");
    window->setWindowTitle(QStringLiteral("ProGraphics · 坐标与标注"));
    window->resize(1050, 590);
    auto* layout = new QVBoxLayout(window);
    auto* top    = new QHBoxLayout;
    layout->addLayout(top);
    auto* chart = new Chart;
    chart->setMinimumSize(380, 220);
    chart->setObjectName("axisChart");
    chart->setAccessibleName(QStringLiteral("衰减信号与报警阈值"));
    chart->setAccessibleDescription(QStringLiteral("按 F6 选择可编辑标注，用方向键微调位置，按 Delete 删除。"));
    layout->addWidget(chart, 1);
    Chart::Series s;
    s.id        = "A";
    s.xTimeUnit = Chart::TimeUnit::Milliseconds;
    s.xStep     = 5;
    s.color     = QColor("#20b8d5");
    for (int i = 0; i <= 2400; ++i) {
        const double t = i * .005;
        s.y.append(.001 + 1.6 * std::exp(-.7 * t) * (1 + .15 * std::cos(t * 22)) +
                   .12 * std::exp(-std::pow((t - 7.) / .12, 2)));
    }
    chart->setSeries({s});
    chart->setAxisName('x', QStringLiteral("经过时间"));
    chart->setAxisName('y', QStringLiteral("包络电压"));
    Chart::AxisOptions x, y;
    x.format     = Chart::AxisFormat::ElapsedTime;
    x.timeUnit   = Chart::TimeUnit::Milliseconds;
    x.precision  = 2;
    y.scale      = Chart::AxisScale::Log10;
    y.multiplier = 1000;
    y.suffix     = " mV";
    chart->setAxisOptions(Qt::Horizontal, x);
    chart->setAxisOptions(Qt::Vertical, y);
    chart->setCursorsEnabled(true);
    chart->setCrosshairEnabled(true);
    const QVector<Chart::Annotation> markers{
        {"alarm", Qt::Vertical, .05, QStringLiteral("报警阈值"), QColor("#f6ad49")},
        {"event", Qt::Horizontal, 7000, QStringLiteral("瞬态"), QColor("#bc9aff")}};
    chart->setAnnotations(markers);
    auto* time  = new QCheckBox(QStringLiteral("时间轴"));
    auto* log   = new QCheckBox(QStringLiteral("对数幅值"));
    auto* milli = new QCheckBox(QStringLiteral("毫伏"));
    log->setObjectName("axisLog");
    for (auto* toggle : {time, log, milli}) {
        toggle->setChecked(true);
        top->addWidget(toggle);
    }
    top->addStretch();
    auto* save    = new QPushButton(QStringLiteral("保存视图"));
    auto* restore = new QPushButton(QStringLiteral("恢复视图"));
    auto* reset   = new QPushButton(QStringLiteral("重置标注"));
    save->setObjectName("saveView");
    restore->setObjectName("restoreView");
    for (auto* button : {save, restore, reset})
        top->addWidget(button);
    auto* selector = createThemeSelector(window, {chart});
    selector->setCurrentIndex(1);
    top->addWidget(selector);
    top->addWidget(chartExportButton(chart));
    auto* bottom = new QHBoxLayout;
    auto* title  = new QLineEdit(markers.first().text);
    title->setMaxLength(30);
    title->setMaximumWidth(135);
    title->setAccessibleName(QStringLiteral("阈值名称"));
    auto* label = new QLabel(QStringLiteral("阈值名称"));
    label->setBuddy(title);
    bottom->addWidget(label);
    bottom->addWidget(title);
    auto* tip = new QLabel(
        QStringLiteral("拖动标注线，F6 切换标注，方向键微调，Esc 取消，Delete 删除。保存的视图仅在本窗口有效。"));
    tip->setWordWrap(true);
    bottom->addWidget(tip, 1);
    layout->addLayout(bottom);
    QObject::connect(time, &QCheckBox::toggled, chart, [=](bool on) {
        Chart::AxisOptions ms;
        ms.suffix = " ms";
        chart->setAxisOptions(Qt::Horizontal, on ? x : ms);
    });
    QObject::connect(log, &QCheckBox::toggled, chart, [=](bool on) {
        auto axis  = chart->axisOptions(Qt::Vertical);
        axis.scale = on ? Chart::AxisScale::Log10 : Chart::AxisScale::Linear;
        chart->setAxisOptions(Qt::Vertical, axis);
        chart->fitToData(Qt::Vertical);
    });
    QObject::connect(milli, &QCheckBox::toggled, chart, [=](bool on) {
        auto axis       = chart->axisOptions(Qt::Vertical);
        axis.multiplier = on ? 1000 : 1;
        axis.suffix     = on ? " mV" : " V";
        chart->setAxisOptions(Qt::Vertical, axis);
    });
    QObject::connect(reset, &QPushButton::clicked, chart, [=] { chart->setAnnotations(markers); });
    QObject::connect(title, &QLineEdit::editingFinished, chart, [=] {
        auto list = chart->annotations();
        for (auto& a : list)
            if (a.id == "alarm")
                a.text = title->text();
        chart->setAnnotations(list);
    });
    QObject::connect(chart, &Chart::annotationsChanged, title, [=] {
        for (const auto& a : chart->annotations())
            if (a.id == "alarm") {
                title->setText(a.text);
                title->setEnabled(true);
                return;
            }
        title->setEnabled(false);
    });
    QObject::connect(
        save, &QPushButton::clicked, chart, [=] { window->setProperty("savedView", chart->saveViewState()); });
    QObject::connect(restore, &QPushButton::clicked, chart, [=] {
        if (!chart->restoreViewState(window->property("savedView").toJsonObject()))
            return;
        const QSignalBlocker blockTime(time), blockLog(log), blockUnit(milli);
        time->setChecked(chart->axisOptions(Qt::Horizontal).format == Chart::AxisFormat::ElapsedTime);
        log->setChecked(chart->axisOptions(Qt::Vertical).scale == Chart::AxisScale::Log10);
        milli->setChecked(chart->axisOptions(Qt::Vertical).multiplier == 1000);
    });
    save->click();
    return window;
}

#include "line_chart_demo.h"
#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QRandomGenerator>
#include <QResizeEvent>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include "demo_page.h"

QVector<ProGraphics::LineChart::Series> makeLineSeriesLayout(bool irregular) {
    QVector<ProGraphics::LineChart::Series> series;
    series.reserve(8);
    for (int c = 0; c < 8; ++c) {
        ProGraphics::LineChart::Series s;
        s.id        = QStringLiteral("CH%1").arg(c + 1);
        s.name      = s.id;
        s.color     = demoChannelColors[c];
        s.xStep     = 0.01;
        s.xTimeUnit = ProGraphics::LineChart::TimeUnit::Microseconds;
        s.y.resize(2048);
        if (irregular)
            s.x.resize(2048);
        series.append(std::move(s));
    }
    return series;
}

namespace {
QVector<ProGraphics::LineChart::Series> randomSeries(bool irregular, QRandomGenerator& generator) {
    auto  series = makeLineSeriesLayout(irregular);
    auto* random = &generator;
    for (qsizetype c = 0; c < series.size(); ++c) {
        auto&        s         = series[c];
        const double amplitude = 0.15 + 0.45 * random->generateDouble();
        const double offset    = c * 2.5 + (random->generateDouble() - 0.5) * 0.3;
        double       x         = 0;
        for (qsizetype i = 0; i < s.y.size(); ++i) {
            if (irregular) {
                if (i)
                    x += 0.005 + 0.01 * random->generateDouble();
                s.x[i] = x;
            }
            double y = offset + (random->generateDouble() * 2 - 1) * amplitude;
            if (random->bounded(180u) == 0)
                y += (random->bounded(2u) ? 1 : -1) * (0.8 + random->generateDouble());
            s.y[i] = y;
        }
    }
    return series;
}

// 窗口内保存原始样本，暂停供数时冻结采样时钟。跟随开关只移动 X 轴，保留缩放后的跨度。
class RollingFeed {
  public:
    bool reset(ProGraphics::LineChart& chart, int samples) {
        length    = samples;
        next      = length;
        auto data = makeLineSeriesLayout(false);
        for (int i = 0; i < data.size(); ++i) {
            auto& y = data[i].y;
            y.resize(length);
            for (int j = 0; j < length; ++j)
                y[j] = sample(i, j);
        }
        if (!chart.setSeries(std::move(data)))
            return false;
        chart.fitToData();
        return true;
    }

    bool append(ProGraphics::LineChart& chart, bool follow) {
        if (!chart.sampleCount("CH1"))
            return reset(chart, length);
        constexpr int                                step = 32;
        QVector<ProGraphics::LineChart::SampleBatch> batches;
        for (int c = 0; c < 8; ++c) {
            ProGraphics::LineChart::SampleBatch batch;
            batch.id = QStringLiteral("CH%1").arg(c + 1);
            batch.y.reserve(step);
            for (int i = 0; i < step; ++i) {
                batch.y.append(sample(c, next + i));
            }
            batches.append(std::move(batch));
        }
        if (!chart.appendSamples(batches, length))
            return false;
        next += step;
        if (follow) {
            const auto   x     = chart.xRange();
            const double right = (next - 1) * 0.01;
            chart.setXRange({right - (x.max - x.min), right});
        }
        return true;
    }

  private:
    double sample(int c, qint64 index) const {
        const double x      = index * .01;
        const auto   period = length > 2048 ? 16381 : 2048;
        if (index % period == 256 + c * 173)
            return c * 2.5 + 1.8;
        if (length > 2048 && index % period == 512 + c * 297)
            return c * 2.5 - 1.4;
        return c * 2.5 + .45 * std::sin(x * (2 + c * .13)) + .12 * std::cos(x * 13);
    }
    int    length = 2048;
    qint64 next   = 0;
};

// Submit once, then wait for a swap before generating the next batch.
// Qt frameSwapped supplies backpressure. The optional example-side rate cap does not replace pending frames.
class LineDemoFeed final : public QObject {
  public:
    LineDemoFeed(ProGraphics::LineChart* target, std::function<bool()> load, QObject* parent)
        : QObject(parent), chart(target), submit(std::move(load)) {
        setObjectName("lineFeed");
        next.setSingleShot(true);
        next.setTimerType(Qt::PreciseTimer);
        sourceClock.start();
        connect(&next, &QTimer::timeout, this, [this] {
            if (!active || stats.pending)
                return;
            beforeUpload     = chart->dataUploadCount();
            lastSubmissionNs = sourceClock.nsecsElapsed();
            if (submit()) {
                stats.pending = true;
                ++stats.submitted;
            } else {
                ++stats.rejected;
                active = false;
            }
        });
        connect(chart, &QOpenGLWidget::frameSwapped, this, [this] {
            if (stats.pending && chart->dataUploadCount() > beforeUpload) {
                stats.pending = false;
                ++stats.displayed;
            }
            schedule();
        });
    }
    void setRunning(bool on) {
        active = on;
        if (!on)
            next.stop();
        else
            schedule();
    }
    void setRateHz(int hz) {
        rateHz = std::clamp(hz, 0, 1000);
        next.stop();
        schedule();
    }
    LineDemoFeedStats stats;

  private:
    void schedule() {
        if (!active || stats.pending || next.isActive())
            return;
        qint64 remaining = 0;
        if (rateHz > 0 && lastSubmissionNs >= 0)
            remaining = std::max(qint64(0), 1000000000LL / rateHz - (sourceClock.nsecsElapsed() - lastSubmissionNs));
        next.start(int((remaining + 999999) / 1000000));
    }
    ProGraphics::LineChart* chart;
    std::function<bool()>   submit;
    QTimer                  next;
    QElapsedTimer           sourceClock;
    qint64                  lastSubmissionNs = -1;
    int                     rateHz           = 0;
    bool                    active           = false;
    quint64                 beforeUpload     = 0;
};
} // namespace
LineDemoFeedStats lineDemoFeedStats(QWidget* demo) {
    auto* feed = dynamic_cast<LineDemoFeed*>(demo->findChild<QObject*>("lineFeed"));
    return feed ? feed->stats : LineDemoFeedStats{};
}

namespace {
// 只统计实际 paintGL 调用。在没有新帧时停止刷新读数，不对 GPU 发同步读回。
class LineMetrics final : public QFrame {
  public:
    LineMetrics(DemoLineChart* chart, DemoPage* page) : QFrame(page) {
        setBackgroundRole(QPalette::AlternateBase);
        setAutoFillBackground(true);
        auto labelFont = font();
        labelFont.setPixelSize(12);
        auto numberFont = font();
        numberFont.setPixelSize(16);
        numberFont.setWeight(QFont::DemiBold);
        grid = new QGridLayout(this);
        grid->setContentsMargins(0, 9, 0, 9);
        grid->setSpacing(5);
        const QStringList names = {"可见点数", "绘制点数", "减少比例", "绘制 FPS", "CPU P95", "波形上传"};
        for (int i = 0; i < names.size(); ++i) {
            columns[i]   = new QWidget;
            auto* column = new QVBoxLayout(columns[i]);
            column->setContentsMargins(0, 0, 0, 0);
            column->setSpacing(2);
            auto* label = new QLabel(names[i]);
            label->setFont(labelFont);
            label->setAlignment(Qt::AlignCenter);
            values[i] = new QLabel("—");
            values[i]->setFont(numberFont);
            values[i]->setAlignment(Qt::AlignCenter);
            values[i]->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            column->addWidget(label);
            column->addWidget(values[i]);
            grid->addWidget(columns[i], 0, i);
        }
        setToolTip("统计最近一秒 paintGL 调用率和 CPU 绘制耗时，波形上传为该时段新增顶点字节，不含索引。");
        connect(page, &DemoPage::activeChanged, this, [this, chart](bool active) {
            if (!active) {
                refresh.stop();
                for (int i = 3; i < 6; ++i)
                    values[i]->setText("—");
            } else {
                lastBytes = chart->dataUploadBytes();
                times.clear();
                interval.start();
            }
        });
        connect(chart, &DemoLineChart::paintMeasured, this, [this](double ms) {
            if (!isVisible())
                return;
            times.append(ms);
            if (!refresh.isActive()) {
                if (!interval.isValid() || interval.elapsed() > 1100)
                    interval.restart();
                refresh.start(1000);
                QTimer::singleShot(0, this, [this] { updateCounts(); });
            }
        });
        target = chart;
        refresh.setSingleShot(true);
        connect(&refresh, &QTimer::timeout, this, [this] {
            updateCounts();
            const auto elapsed  = std::max<qint64>(1, interval.restart());
            const auto uploaded = target->dataUploadBytes();
            const auto bytes    = uploaded - lastBytes;
            lastBytes           = uploaded;
            const auto count    = times.size();
            if (count) {
                const auto pos = (count * 95 - 1) / 100;
                std::nth_element(times.begin(), times.begin() + pos, times.end());
                values[4]->setText(QString::number(times[pos], 'f', 2) + " ms");
            }
            values[3]->setText(QString::number(count * 1000. / elapsed, 'f', 1));
            values[5]->setText(QLocale().formattedDataSize(qint64(bytes), 1));
            times.clear();
            if (count)
                refresh.start(1000);
        });
    }

  protected:
    void resizeEvent(QResizeEvent* e) override {
        QFrame::resizeEvent(e);
        const int count = width() < 660 ? 3 : 6;
        if (count == columnCount)
            return;
        columnCount = count;
        for (auto* column : columns)
            grid->removeWidget(column);
        for (int i = 0; i < 6; ++i) {
            grid->addWidget(columns[i], i / count, i % count);
            grid->setColumnStretch(i, i < count ? 1 : 0);
        }
    }

  private:
    QGridLayout*            grid;
    int                     columnCount = 0;
    std::array<QWidget*, 6> columns{};
    void                    updateCounts() {
        const auto stats = target->lastDrawStats();
        values[0]->setText(QLocale(QLocale::English).toString(stats.visibleSamples));
        values[1]->setText(QLocale(QLocale::English).toString(stats.drawnSamples));
        values[2]->setText(
            stats.visibleSamples
                ? QString::number(100. * (1. - double(stats.drawnSamples) / stats.visibleSamples), 'f', 1) + "%"
                : QStringLiteral("—"));
    }
    DemoLineChart*         target;
    std::array<QLabel*, 6> values{};
    QTimer                 refresh;
    QElapsedTimer          interval;
    QVector<double>        times;
    quint64                lastBytes = 0;
};
} // namespace
DemoPage* createLineChartDemo(LineScene scene, quint32 randomSeed) {
    const bool stream = scene != LineScene::Basic, dense = scene == LineScene::Dense;
    auto*      page  = new DemoPage;
    auto*      chart = new DemoLineChart;
    chart->setObjectName("lineChart");
    chart->setAccessibleName("八路波形");
    chart->setMinimumSize(180, 100);
    chart->setAxisName('x', "时间", "μs");
    chart->setAxisName('y', "幅值", "a.u.");
    chart->setLegendEnabled(true);
    page->report(chart);
    auto* source = new QComboBox(page);
    source->setObjectName("lineSource");
    source->addItems({"等间隔 X", "非等间隔 X"});
    auto* follow = new QCheckBox("跟随最新数据", page);
    follow->setObjectName("lineFollow");
    follow->setChecked(true);
    auto* sampling = new QCheckBox("保留极值", page);
    sampling->setToolTip("按像素保留极值，缩放后自动恢复原始细节");
    sampling->setObjectName("lineSampling");
    sampling->setChecked(dense);
    auto* running = new QCheckBox("持续供数");
    running->setObjectName("lineRunning");
    auto* fit    = new QPushButton("恢复全幅");
    auto* reload = new QPushButton(stream ? "重新生成" : "换一组数据");
    auto* clear  = new QPushButton("清空");
    source->setVisible(!stream);
    follow->setVisible(stream);
    sampling->setVisible(dense);
    if (!stream)
        page->tools->addWidget(source);
    page->tools->addWidget(running);
    if (stream)
        page->tools->addWidget(follow);
    if (dense)
        page->tools->addWidget(sampling);
    page->tools->addStretch();
    page->tools->addWidget(fit);
    if (!stream)
        page->tools->addWidget(reload);
    page->canvas->addWidget(chart, 1);
    auto* metrics = new LineMetrics(chart, page);
    page->canvas->addWidget(metrics);
    page->section("数据与刷新");
    auto* rate = new QSpinBox;
    rate->setObjectName("lineRate");
    rate->setRange(0, 1000);
    rate->setSingleStep(5);
    rate->setSpecialValueText("不限速");
    rate->setSuffix(" 帧/秒");
    rate->setValue(stream ? 30 : 0);
    page->field("生成上限", rate);
    page->options->addWidget(new QLabel(dense ? "8 通道 × 131,072 点" : "8 通道 × 2,048 点"));
    auto* dataButtons = new QHBoxLayout;
    if (stream)
        dataButtons->addWidget(reload);
    dataButtons->addWidget(clear);
    page->options->addLayout(dataButtons);
    page->section("视图与测量");
    auto* axes = new QComboBox;
    axes->addItems({"双轴", "仅 X", "仅 Y"});
    page->field("缩放方向", axes);
    auto* presentation = new QComboBox;
    presentation->setObjectName("linePresentation");
    presentation->addItems({"普通布局", "宽且较矮", "大字号宽图"});
    page->field("布局预设", presentation);
    auto* hover = new QCheckBox("悬浮读数");
    hover->setChecked(true);
    auto* cursors = new QCheckBox("双游标");
    cursors->setObjectName("lineCursors");
    auto* legend = new QCheckBox("显示通道图例");
    legend->setChecked(true);
    auto* showStats = new QCheckBox("性能统计");
    showStats->setChecked(true);
    for (auto* option : {hover, cursors, legend, showStats})
        page->options->addWidget(option);
    using Chart = ProGraphics::LineChart;
    QObject::connect(legend, &QCheckBox::toggled, chart, [chart](bool on) { chart->setLegendEnabled(on); });
    QObject::connect(showStats, &QCheckBox::toggled, metrics, &QWidget::setVisible);
    QObject::connect(hover, &QCheckBox::toggled, chart, &Chart::setHoverEnabled);
    QObject::connect(cursors, &QCheckBox::toggled, chart, &Chart::setCursorsEnabled);
    QObject::connect(axes, &QComboBox::currentIndexChanged, chart, [chart](int i) {
        chart->setInteractionAxes(i == 1 ? Qt::Horizontal : i == 2 ? Qt::Vertical : Qt::Horizontal | Qt::Vertical);
    });
    QObject::connect(presentation, &QComboBox::currentIndexChanged, chart, [chart](int index) {
        for (char axis : {'x', 'y'}) {
            auto ticks     = axis == 'x' ? chart->config().ticks.x.style : chart->config().ticks.y.style;
            auto name      = axis == 'x' ? chart->config().names.x.style : chart->config().names.y.style;
            ticks.fontSize = name.fontSize = index == 2 ? 16 : 10;
            chart->setTicksStyle(axis, ticks);
            chart->setAxisNameStyle(axis, name);
        }
        chart->setMaximumHeight(index ? index == 2 ? 215 : 170 : QWIDGETSIZE_MAX);
    });
    auto       generator = std::make_shared<QRandomGenerator>(randomSeed);
    auto       rolling   = std::make_shared<RollingFeed>();
    const auto load      = [=] {
        if (stream)
            return rolling->reset(*chart, dense ? 131072 : 2048);
        return chart->setSeries(randomSeries(source->currentIndex() == 1, *generator));
    };
    auto* feed =
        new LineDemoFeed(chart, [=] { return stream ? rolling->append(*chart, follow->isChecked()) : load(); }, page);
    feed->setRateHz(rate->value());
    QObject::connect(rate, &QSpinBox::valueChanged, feed, [feed](int hz) { feed->setRateHz(hz); });
    QObject::connect(running, &QCheckBox::toggled, feed, [=](bool on) {
        source->setEnabled(!on);
        reload->setEnabled(!on);
        feed->setRunning(on && page->isDemoActive());
    });
    QObject::connect(
        page, &DemoPage::activeChanged, feed, [=](bool active) { feed->setRunning(active && running->isChecked()); });
    QObject::connect(fit, &QPushButton::clicked, chart, &Chart::resetView);
    QObject::connect(clear, &QPushButton::clicked, chart, [=] {
        running->setChecked(false);
        chart->clear();
    });
    QObject::connect(reload, &QPushButton::clicked, chart, load);
    const auto setSampling = [=] {
        chart->setSamplingMode(dense && sampling->isChecked() ? Chart::SamplingMode::PixelExtrema
                                                              : Chart::SamplingMode::FullResolution,
                               32);
    };
    QObject::connect(sampling, &QCheckBox::toggled, chart, setSampling);
    QObject::connect(source, &QComboBox::currentIndexChanged, chart, [=] {
        chart->clearViewHistory();
        load();
        chart->fitToData();
    });
    setSampling();
    load();
    page->tip->setText(
        dense ? "切换极值保留，对比绘制点数。滚轮放大局部后自动恢复逐点绘制。"
              : "滚轮缩放，左键平移，双击恢复全幅。点击图例隐藏通道，启用双游标后用 Alt + 左 / 右键放置 A、B。");
    if (scene == LineScene::Stream)
        running->setChecked(true);
    return page;
}

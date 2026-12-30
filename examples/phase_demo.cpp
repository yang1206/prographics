#include "phase_demo.h"
#include "prps_style_controls.h"
#include <QDialog>
#include <QGroupBox>
#include <QSignalBlocker>
#include <QSplitter>
#include <algorithm>
#include <cmath>
#include <random>

PhaseDemo::PhaseDemo() : m_batchRemaining(0) {
    setupUI();
    m_statusTimer = new QTimer(this);
    m_statusTimer->setInterval(500);
    connect(m_statusTimer, &QTimer::timeout, this, &PhaseDemo::updateStatus);
    m_batchTimer = new QTimer(this);
    m_batchTimer->setInterval(20);
    connect(m_batchTimer, &QTimer::timeout, this, [this] {
        onGenerateData();
        if (m_batchRemaining > 0 && --m_batchRemaining == 0)
            updateFeed();
    });
    connect(this, &DemoPage::activeChanged, this, [this](bool active) {
        if (active)
            m_statusTimer->start();
        else
            m_statusTimer->stop();
        updateFeed();
    });
    onResetAll();
    updateStatus();
    connect(continuous, &QCheckBox::toggled, this, &PhaseDemo::updateFeed);
}
void PhaseDemo::updateFeed() {
    const bool live = isDemoActive() && !paused;
    if (live && (continuous->isChecked() || m_batchRemaining))
        m_batchTimer->start();
    else
        m_batchTimer->stop();
    if (live) {
        m_prpsChart->resume();
        m_prpdChart->resume();
    } else {
        m_prpsChart->pause(true);
        m_prpdChart->pause(true);
    }
    m_generateButton->setEnabled(!paused && !m_batchRemaining);
}
void PhaseDemo::setupUI() {
    m_prpsChart = new ProGraphics::PRPSChart;
    m_prpdChart = new ProGraphics::PRPDChart;
    report(m_prpdChart, "导出 PRPD");
    report(m_prpsChart, "导出 PRPS");
    continuous = new QCheckBox("连续供数");
    continuous->setChecked(true);
    m_globalPauseButton = new QPushButton("暂停");
    m_generateButton    = new QPushButton("单帧");
    auto* clear         = new QPushButton("清空");
    auto* reset         = new QPushButton("重置参数");
    tools->addWidget(continuous);
    tools->addWidget(m_globalPauseButton);
    tools->addStretch();
    tools->addWidget(m_generateButton);
    tools->addWidget(clear);
    connect(m_generateButton, &QPushButton::clicked, this, &PhaseDemo::onGenerateData);
    connect(m_globalPauseButton, &QPushButton::clicked, this, &PhaseDemo::onGlobalPauseClicked);
    connect(reset, &QPushButton::clicked, this, &PhaseDemo::onResetAll);
    connect(clear, &QPushButton::clicked, this, [this] {
        continuous->setChecked(false);
        m_batchRemaining = 0;
        m_prpdChart->resetData();
        m_prpsChart->resetData();
        updateFeed();
    });
    auto* splitter = new QSplitter(Qt::Vertical);
    splitter->setChildrenCollapsible(false);
    splitter->addWidget(m_prpsChart);
    splitter->addWidget(m_prpdChart);
    splitter->setSizes({360, 300});
    canvas->addWidget(splitter, 1);
    tip->setText("上图 PRPS 可拖动旋转，下图 PRPD 可拖动参考线。拖动中间的分隔线调整比例。");
    section("图表布局");
    m_prpdAdaptiveLayoutCheck = new QCheckBox("PRPD 自适应布局");
    m_prpsAdaptiveLayoutCheck = new QCheckBox("PRPS 自适应布局");
    options->addWidget(m_prpsAdaptiveLayoutCheck);
    options->addWidget(m_prpdAdaptiveLayoutCheck);
    auto* pulses = new ProGraphics::Demo::PulseControls(m_prpsChart);
    options->addWidget(pulses);
    connect(reset, &QPushButton::clicked, pulses, &ProGraphics::Demo::PulseControls::reset);
    auto* info    = new QLabel;
    m_statusLabel = info;
    info->setWordWrap(true);
    options->addWidget(info);
    const auto number = [](double lo = -10000, double hi = 10000, double step = 1.) {
        auto* input = new QDoubleSpinBox;
        input->setRange(lo, hi);
        input->setSingleStep(step);
        input->setDecimals(step < .1 ? 2 : 1);
        return input;
    };
    section("数据生成");
    m_pattern = new QComboBox;
    m_pattern->addItems({"双峰脉冲", "正弦与噪声"});
    field("模拟信号", m_pattern);
    m_dataMinSpin = number();
    m_dataMaxSpin = number();
    field("下限 (dBm)", m_dataMinSpin);
    field("上限 (dBm)", m_dataMaxSpin);
    auto* batches = new QHBoxLayout;
    batches->setSpacing(5);
    for (int count : {10, 50, 100}) {
        auto* batch = new QPushButton(QString::number(count) + " 帧");
        batch->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        batch->setMinimumWidth(batch->fontMetrics().horizontalAdvance(batch->text()) + 18);
        batches->addWidget(batch, 1);
        connect(batch, &QPushButton::clicked, this, [=, this] { onGenerateBatch(count); });
    }
    options->addLayout(batches);
    section("共享参考线");
    m_refLinesEnabledCheck = new QCheckBox("显示参考线");
    options->addWidget(m_refLinesEnabledCheck);
    m_refLine1VisibleCheck = new QCheckBox("红线");
    m_refLine2VisibleCheck = new QCheckBox("橙线");
    m_refLine1AmpSpin      = number();
    m_refLine2AmpSpin      = number();
    m_refLine1WidthSpin    = number(.1, 20, .5);
    m_refLine2WidthSpin    = number(.1, 20, .5);
    auto* refs             = new QGridLayout;
    refs->setHorizontalSpacing(6);
    refs->setColumnStretch(1, 4);
    refs->setColumnStretch(2, 3);
    for (auto* spin : {m_refLine1AmpSpin, m_refLine2AmpSpin, m_refLine1WidthSpin, m_refLine2WidthSpin})
        spin->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    refs->addWidget(new QLabel("幅值 (dBm)"), 0, 1);
    refs->addWidget(new QLabel("线宽"), 0, 2);
    refs->addWidget(m_refLine1VisibleCheck, 1, 0);
    refs->addWidget(m_refLine1AmpSpin, 1, 1);
    refs->addWidget(m_refLine1WidthSpin, 1, 2);
    refs->addWidget(m_refLine2VisibleCheck, 2, 0);
    refs->addWidget(m_refLine2AmpSpin, 2, 1);
    refs->addWidget(m_refLine2WidthSpin, 2, 2);
    options->addLayout(refs);
    connect(m_refLinesEnabledCheck, &QCheckBox::toggled, this, [this](bool on) {
        for (auto* box : {m_refLine1VisibleCheck, m_refLine2VisibleCheck})
            box->setEnabled(on);
        for (auto* spin : {m_refLine1AmpSpin, m_refLine2AmpSpin, m_refLine1WidthSpin, m_refLine2WidthSpin})
            spin->setEnabled(on);
        syncSharedAmplitudeReferenceLines();
    });
    for (auto* box : {m_refLine1VisibleCheck, m_refLine2VisibleCheck})
        connect(box, &QCheckBox::toggled, this, &PhaseDemo::syncSharedAmplitudeReferenceLines);
    for (auto* spin : {m_refLine1AmpSpin, m_refLine2AmpSpin, m_refLine1WidthSpin, m_refLine2WidthSpin})
        connect(spin, &QDoubleSpinBox::valueChanged, this, &PhaseDemo::syncSharedAmplitudeReferenceLines);
    section("显示量程");
    m_rangeModeCombo = new QComboBox;
    m_rangeModeCombo->addItems({"固定", "自动", "自适应"});
    options->addWidget(m_rangeModeCombo);
    m_modeDescLabel = new QLabel;
    m_modeDescLabel->setWordWrap(true);
    options->addWidget(m_modeDescLabel);
    m_rangeMinSpin = number();
    m_rangeMaxSpin = number();
    field("下限 (dBm)", m_rangeMinSpin);
    field("上限 (dBm)", m_rangeMaxSpin);
    m_dynamicConfigWidget = new QWidget;
    auto* params          = new QGridLayout(m_dynamicConfigWidget);
    params->setContentsMargins(0, 0, 0, 0);
    m_bufferRatioSpin = number(0, 1, .05);
    m_shrinkDelaySpin = new QSpinBox;
    m_shrinkDelaySpin->setRange(0, 3600000);
    m_shrinkDelaySpin->setSingleStep(500);
    m_recoveryRatioSpin   = number(.1, 1, .1);
    m_enableRecoveryCheck = new QCheckBox("允许量程恢复");
    params->addWidget(new QLabel("缓冲比例"), 0, 0);
    params->addWidget(m_bufferRatioSpin, 0, 1);
    params->addWidget(new QLabel("收缩等待 (ms)"), 1, 0);
    params->addWidget(m_shrinkDelaySpin, 1, 1);
    params->addWidget(new QLabel("收缩跨度比例"), 2, 0);
    params->addWidget(m_recoveryRatioSpin, 2, 1);
    params->addWidget(m_enableRecoveryCheck, 3, 0, 1, 2);
    options->addWidget(m_dynamicConfigWidget);
    m_enableHardLimitsCheck = new QCheckBox("启用硬限制");
    m_hardLimitMinSpin      = number();
    m_hardLimitMaxSpin      = number();
    options->addWidget(m_enableHardLimitsCheck);
    field("最小值", m_hardLimitMinSpin);
    field("最大值", m_hardLimitMaxSpin);
    auto* apply = new QPushButton("应用量程");
    options->addWidget(apply);
    options->addWidget(reset);
    auto* test = new QPushButton("在对话框中测试 PRPD");
    options->addWidget(test);
    connect(test, &QPushButton::clicked, this, &PhaseDemo::onTestDialog);
    connect(apply, &QPushButton::clicked, this, &PhaseDemo::onApplyRange);
    connect(m_rangeModeCombo, &QComboBox::currentIndexChanged, this, &PhaseDemo::onRangeModeChanged);
    connect(
        m_prpdAdaptiveLayoutCheck, &QCheckBox::toggled, m_prpdChart, &ProGraphics::PRPDChart::setAdaptiveLayoutEnabled);
    connect(
        m_prpsAdaptiveLayoutCheck, &QCheckBox::toggled, m_prpsChart, &ProGraphics::PRPSChart::setAdaptiveLayoutEnabled);

    m_prpdChart->setAmplitudeReferenceLinesDraggable(true);
    const auto syncRefSpinsFromPrpdDrag = [this](int idx, float amp) {
        if (!m_refLinesEnabledCheck || !m_refLinesEnabledCheck->isChecked()) {
            return;
        }
        if (idx == 0 && m_refLine1VisibleCheck->isChecked()) {
            const QSignalBlocker b(m_refLine1AmpSpin);
            m_refLine1AmpSpin->setValue(static_cast<double>(amp));
        } else if (idx == 1 || (idx == 0 && m_refLine2VisibleCheck->isChecked())) {
            const QSignalBlocker b(m_refLine2AmpSpin);
            m_refLine2AmpSpin->setValue(static_cast<double>(amp));
        }
        syncSharedAmplitudeReferenceLines();
    };
    connect(m_prpdChart, &ProGraphics::PRPDChart::amplitudeReferenceLineDragged, this, syncRefSpinsFromPrpdDrag);
    connect(m_prpdChart, &ProGraphics::PRPDChart::amplitudeReferenceLineDragEnded, this, syncRefSpinsFromPrpdDrag);
}
void PhaseDemo::syncSharedAmplitudeReferenceLines() {
    if (!m_prpdChart || !m_prpsChart || !m_refLinesEnabledCheck) {
        return;
    }
    if (!m_refLinesEnabledCheck->isChecked()) {
        m_prpdChart->clearAmplitudeLines();
        m_prpsChart->clearPhaseAmplitudePlaneLines();
        return;
    }

    std::vector<ProGraphics::AmplitudeLine>           prpdLines;
    std::vector<ProGraphics::PhaseAmplitudePlaneLine> prpsLines;

    if (m_refLine1VisibleCheck->isChecked()) {
        ProGraphics::AmplitudeLine L{};
        L.amplitudeDbm = static_cast<float>(m_refLine1AmpSpin->value());
        L.color        = QVector4D(1.0f, 0.2f, 0.2f, 1.0f);
        L.lineWidth    = static_cast<float>(m_refLine1WidthSpin->value());
        L.visible      = true;
        prpdLines.push_back(L);
        prpsLines.push_back({L.amplitudeDbm, L.color, L.lineWidth, L.visible});
    }
    if (m_refLine2VisibleCheck->isChecked()) {
        ProGraphics::AmplitudeLine L{};
        L.amplitudeDbm = static_cast<float>(m_refLine2AmpSpin->value());
        L.color        = QVector4D(1.0f, 0.55f, 0.1f, 0.9f);
        L.lineWidth    = static_cast<float>(m_refLine2WidthSpin->value());
        L.visible      = true;
        prpdLines.push_back(L);
        prpsLines.push_back({L.amplitudeDbm, L.color, L.lineWidth, L.visible});
    }

    if (prpdLines.empty()) {
        m_prpdChart->clearAmplitudeLines();
        m_prpsChart->clearPhaseAmplitudePlaneLines();
    } else {
        m_prpdChart->setAmplitudeLines(prpdLines);
        m_prpsChart->setPhaseAmplitudePlaneLines(prpsLines);
    }
}

void PhaseDemo::onRangeModeChanged(int index) {
    updateUIForMode(index);
    onApplyRange();
}

void PhaseDemo::updateUIForMode(int modeIndex) {
    // 更新模式说明
    switch (modeIndex) {
        case 0: // Fixed
            m_modeDescLabel->setText("范围固定不变，不随数据调整");
            m_dynamicConfigWidget->setVisible(false);
            break;
        case 1: // Auto
            m_modeDescLabel->setText("拟合保留的数据，立即扩展、延迟收缩");
            m_dynamicConfigWidget->setVisible(true);
            break;
        case 2: // Adaptive
            m_modeDescLabel->setText("至少保留初始范围，越界扩展、稳定后恢复");
            m_dynamicConfigWidget->setVisible(true);
            break;
    }
}

void PhaseDemo::onApplyRange() {
    float min = m_rangeMinSpin->value();
    float max = m_rangeMaxSpin->value();

    ProGraphics::DynamicRange::DynamicRangeConfig config;
    config.bufferRatio         = m_bufferRatioSpin->value();
    config.shrinkDelayMs       = m_shrinkDelaySpin->value();
    config.recoveryRangeRatio  = m_recoveryRatioSpin->value();
    config.enableRangeRecovery = m_enableRecoveryCheck->isChecked();
    config.enableHardLimits    = m_enableHardLimitsCheck->isChecked();
    config.hardLimitMin        = m_hardLimitMinSpin->value();
    config.hardLimitMax        = m_hardLimitMaxSpin->value();

    switch (m_rangeModeCombo->currentIndex()) {
        case 0: // Fixed
            m_prpdChart->setFixedRange(min, max);
            m_prpsChart->setFixedRange(min, max);
            m_prpdChart->setHardLimits(config.hardLimitMin, config.hardLimitMax, config.enableHardLimits);
            m_prpsChart->setHardLimits(config.hardLimitMin, config.hardLimitMax, config.enableHardLimits);
            break;
        case 1: // Auto
            m_prpdChart->setAutoRange(config);
            m_prpsChart->setAutoRange(config);
            break;
        case 2: // Adaptive
            m_prpdChart->setAdaptiveRange(min, max, config);
            m_prpsChart->setAdaptiveRange(min, max, config);
            break;
    }
}

void PhaseDemo::onGenerateData() {
    std::vector<float> randomData = generateRandomData();
    m_prpdChart->addCycleData(randomData);
    m_prpsChart->addCycleData(randomData);
}

void PhaseDemo::onGenerateBatch(int count) {
    if (paused)
        onGlobalPauseClicked();
    continuous->setChecked(false);
    m_batchRemaining = count;
    updateFeed();
}
void PhaseDemo::onResetAll() {
    m_prpdAdaptiveLayoutCheck->setChecked(true);
    m_prpsAdaptiveLayoutCheck->setChecked(true);
    m_rangeModeCombo->setCurrentIndex(0);
    m_rangeMinSpin->setValue(-75);
    m_rangeMaxSpin->setValue(-30);

    m_bufferRatioSpin->setValue(0.3);
    m_shrinkDelaySpin->setValue(3000);
    m_recoveryRatioSpin->setValue(0.8);
    m_enableRecoveryCheck->setChecked(true);

    m_enableHardLimitsCheck->setChecked(false);
    m_hardLimitMinSpin->setValue(-200);
    m_hardLimitMaxSpin->setValue(100);

    m_pattern->setCurrentIndex(0);
    m_dataMinSpin->setValue(-74);
    m_dataMaxSpin->setValue(-31);

    m_refLinesEnabledCheck->setChecked(true);
    m_refLine1VisibleCheck->setChecked(true);
    m_refLine1AmpSpin->setValue(-35.0);
    m_refLine1WidthSpin->setValue(2.5);
    m_refLine2VisibleCheck->setChecked(true);
    m_refLine2AmpSpin->setValue(-50.0);
    m_refLine2WidthSpin->setValue(2.0);

    const bool refEn = m_refLinesEnabledCheck->isChecked();
    m_refLine1VisibleCheck->setEnabled(refEn);
    m_refLine1AmpSpin->setEnabled(refEn);
    m_refLine1WidthSpin->setEnabled(refEn);
    m_refLine2VisibleCheck->setEnabled(refEn);
    m_refLine2AmpSpin->setEnabled(refEn);
    m_refLine2WidthSpin->setEnabled(refEn);

    updateUIForMode(0);
    onApplyRange();
    syncSharedAmplitudeReferenceLines();
}

void PhaseDemo::updateStatus() {
    auto [currentMin, currentMax]       = m_prpdChart->getCurrentRange();
    auto [configuredMin, configuredMax] = m_prpdChart->getConfiguredRange();

    QString modeStr;
    switch (m_prpdChart->getRangeMode()) {
        case ProGraphics::PRPDChart::RangeMode::Fixed:
            modeStr = "固定";
            break;
        case ProGraphics::PRPDChart::RangeMode::Auto:
            modeStr = "自动";
            break;
        case ProGraphics::PRPDChart::RangeMode::Adaptive:
            modeStr = "自适应";
            break;
    }

    QString status;
    status += QString("模式: %1\n").arg(modeStr);
    status += QString("当前: [%1, %2]\n").arg(currentMin, 0, 'f', 1).arg(currentMax, 0, 'f', 1);

    if (m_prpdChart->getRangeMode() != ProGraphics::PRPDChart::RangeMode::Fixed) {
        status += QString("配置: [%1, %2]\n").arg(configuredMin, 0, 'f', 1).arg(configuredMax, 0, 'f', 1);
    }

    if (m_prpdChart->isHardLimitsEnabled()) {
        auto [hardMin, hardMax] = m_prpdChart->getHardLimits();
        status += QString("硬限制: [%1, %2]").arg(hardMin, 0, 'f', 1).arg(hardMax, 0, 'f', 1);
    }

    m_statusLabel->setText(status.trimmed());
}

std::vector<float> PhaseDemo::generateRandomData() {
    static std::random_device rd;
    static std::mt19937       gen(rd());

    float min = m_dataMinSpin->value();
    float max = m_dataMaxSpin->value();

    std::vector<float> randomData(200);
    if (min > max)
        std::swap(min, max);
    if (m_pattern->currentIndex() == 0) {
        // 合成两组相位集中的脉冲，PRPD 与 PRPS 共用同一周期。
        std::uniform_real_distribution<float> unit(0, 1);
        for (int i = 0; i < 200; ++i) {
            const float offset   = (i % 100 - 40) / 15.f;
            const float envelope = std::exp(-offset * offset);
            const float amplitude =
                unit(gen) < envelope * .44f ? (.2f + .8f * unit(gen)) * std::sqrt(envelope) : .035f * unit(gen);
            randomData[i] = min + (max - min) * amplitude;
        }
        return randomData;
    }
    std::uniform_real_distribution<float> dist(min, max);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);

    for (int i = 0; i < 200; ++i) {
        if (i < 160) {
            float phase     = i / 200.0f * 2.0f * 3.14159f;
            float baseValue = (min + max) / 2.0f + (max - min) / 4.0f * std::sin(phase * 3.0f);
            randomData[i]   = baseValue + noise(gen) * 0.5f;
        } else {
            randomData[i] = dist(gen);
        }
    }

    return randomData;
}

void PhaseDemo::onGlobalPauseClicked() {
    paused = !paused;
    m_globalPauseButton->setText(paused ? "继续" : "暂停");
    updateFeed();
}
void PhaseDemo::onTestDialog() {
    QDialog* dialog = new QDialog(this);
    dialog->setWindowTitle("QDialog 测试");
    dialog->resize(800, 600);

    QVBoxLayout* layout = new QVBoxLayout(dialog);

    ProGraphics::PRPDChart* prpdChart = new ProGraphics::PRPDChart(dialog);
    if (m_prpdChart->theme())
        prpdChart->setTheme(*m_prpdChart->theme());
    prpdChart->setFixedRange(-75, -30);

    std::vector<float> testData = generateRandomData();
    prpdChart->addCycleData(testData);

    layout->addWidget(prpdChart);

    QPushButton* closeBtn = new QPushButton("关闭");
    connect(closeBtn, &QPushButton::clicked, dialog, &QDialog::accept);
    layout->addWidget(closeBtn);

    dialog->exec();
    delete dialog;
}

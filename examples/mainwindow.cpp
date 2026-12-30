#include "mainwindow.h"
#include "theme_selector.h"
#include "chart_export_dialog.h"
#include "stress_test_dialog.h"
#include "offline_demo.h"
#include "line_chart_demo.h"
#include <QSplitter>
#include <QScrollArea>
#include <QFrame>
#include <QVector4D>
#include <QDialog>
#include <QSignalBlocker>
#include <QGroupBox>
#include <random>
#include <cmath>

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), m_batchRemaining(0) {
    setupUI();

    m_statusTimer = new QTimer(this);
    connect(m_statusTimer, &QTimer::timeout, this, &MainWindow::updateStatus);
    m_statusTimer->start(100);

    m_batchTimer = new QTimer(this);
    connect(m_batchTimer, &QTimer::timeout, this, [this]() {
        if (m_batchRemaining > 0) {
            onGenerateData();
            m_batchRemaining--;
            if (m_batchRemaining == 0) {
                m_batchTimer->stop();
                m_generateButton->setEnabled(true);
            }
        }
    });

    onResetAll();
}

void MainWindow::setupUI() {
    QWidget *central = new QWidget();
    setCentralWidget(central);

    QHBoxLayout *mainLayout = new QHBoxLayout(central);

    QScrollArea *scrollArea = new QScrollArea();
    scrollArea->setWidgetResizable(true);
    scrollArea->setMaximumWidth(320);

    QWidget *controlWidget = new QWidget();
    QVBoxLayout *controlLayout = new QVBoxLayout(controlWidget);
    controlLayout->setSpacing(8);

    auto* lineDemoBtn = new QPushButton(QStringLiteral("折线图示例"));
    controlLayout->addWidget(lineDemoBtn);
    connect(lineDemoBtn, &QPushButton::clicked, this, [this] {
        auto* dialog = new QDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        auto* demo = createLineChartDemo();
        dialog->setWindowTitle(demo->windowTitle()); dialog->resize(1200, 760);
        auto* layout = new QVBoxLayout(dialog); layout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(demo); dialog->show();
    });

    auto* offlineDemoBtn = new QPushButton(QStringLiteral("离线示例"));
    controlLayout->addWidget(offlineDemoBtn);
    connect(offlineDemoBtn, &QPushButton::clicked, this, [this] {
        auto* dialog = new QDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        auto* demo = createOfflineDemo();
        dialog->setWindowTitle(demo->windowTitle());
        dialog->resize(1280, 700);
        auto* layout = new QVBoxLayout(dialog);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(demo);
        dialog->show();
    });

    // ==================== 数据生成 ====================
    QGroupBox *dataGroup = new QGroupBox("数据生成");
    QGridLayout *dataLayout = new QGridLayout(dataGroup);

    dataLayout->addWidget(new QLabel("数据范围:"), 0, 0);
    QHBoxLayout *dataRangeLayout = new QHBoxLayout();
    dataRangeLayout->setSpacing(4);
    m_dataMinSpin = new QDoubleSpinBox();
    m_dataMinSpin->setRange(-10000, 10000);
    m_dataMinSpin->setValue(-60);
    dataRangeLayout->addWidget(m_dataMinSpin);
    dataRangeLayout->addWidget(new QLabel("~"));
    m_dataMaxSpin = new QDoubleSpinBox();
    m_dataMaxSpin->setRange(-10000, 10000);
    m_dataMaxSpin->setValue(-40);
    dataRangeLayout->addWidget(m_dataMaxSpin);
    dataLayout->addLayout(dataRangeLayout, 0, 1);

    m_generateButton = new QPushButton("1 帧");
    QPushButton *gen10Button = new QPushButton("10 帧");
    QPushButton *gen50Button = new QPushButton("50 帧");
    QPushButton *gen100Button = new QPushButton("100 帧");

    QHBoxLayout *genBtnLayout = new QHBoxLayout();
    genBtnLayout->setSpacing(4);
    genBtnLayout->addWidget(m_generateButton);
    genBtnLayout->addWidget(gen10Button);
    genBtnLayout->addWidget(gen50Button);
    genBtnLayout->addWidget(gen100Button);
    dataLayout->addLayout(genBtnLayout, 1, 0, 1, 2);

    connect(m_generateButton, &QPushButton::clicked, this, &MainWindow::onGenerateData);
    connect(gen10Button, &QPushButton::clicked, this, [this]() { onGenerateBatch(10); });
    connect(gen50Button, &QPushButton::clicked, this, [this]() { onGenerateBatch(50); });
    connect(gen100Button, &QPushButton::clicked, this, [this]() { onGenerateBatch(100); });

    // ==================== 全局暂停控制 ====================
    QGroupBox *pauseControlGroup = new QGroupBox("暂停控制");
    QVBoxLayout *pauseControlLayout = new QVBoxLayout(pauseControlGroup);

    m_globalPauseButton = new QPushButton("全部暂停");
    m_globalPauseStatusLabel = new QLabel();
    m_globalPauseStatusLabel->setWordWrap(true);
    m_globalPauseStatusLabel->setStyleSheet("QLabel { color: #666; font-size: 11px; }");
    m_globalPauseStatusLabel->setText("当前状态：运行中\nPRPS: 滚动更新\nPRPD: 统计累积\n新数据正常接收");

    pauseControlLayout->addWidget(m_globalPauseButton);
    pauseControlLayout->addWidget(m_globalPauseStatusLabel);

    connect(m_globalPauseButton, &QPushButton::clicked, this, &MainWindow::onGlobalPauseClicked);

    // ==================== 幅值参考线（PRPD + PRPS 共用）====================
    QGroupBox *refLinesGroup = new QGroupBox("幅值参考线（PRPD / PRPS）");
    QVBoxLayout *refLinesOuter = new QVBoxLayout(refLinesGroup);
    QLabel *refLinesHint = new QLabel(
        "同一套参数同时下发：PRPD 用 AmplitudeLine + setAmplitudeLines；\n"
        "PRPS 用 PhaseAmplitudePlaneLine + setPhaseAmplitudePlaneLines。\n"
        "两侧均与有无实时数据无关；PRPS 的画在坐标轴/XY 网格所在平面（局部 z=0）。");
    refLinesHint->setWordWrap(true);
    refLinesHint->setStyleSheet("QLabel { color: #666; font-size: 11px; }");
    refLinesOuter->addWidget(refLinesHint);

    m_refLinesEnabledCheck = new QCheckBox("启用");
    m_refLinesEnabledCheck->setChecked(true);
    refLinesOuter->addWidget(m_refLinesEnabledCheck);

    auto setupAmpSpin = [](QDoubleSpinBox *s, double lo, double hi, double step, int decimals) {
        s->setRange(lo, hi);
        s->setSingleStep(step);
        s->setDecimals(decimals);
    };

    QGridLayout *refGrid = new QGridLayout();
    refGrid->setHorizontalSpacing(6);
    refGrid->setVerticalSpacing(4);

    m_refLine1VisibleCheck = new QCheckBox("线1");
    m_refLine1VisibleCheck->setChecked(true);
    m_refLine1AmpSpin = new QDoubleSpinBox();
    setupAmpSpin(m_refLine1AmpSpin, -10000.0, 10000.0, 0.5, 2);
    m_refLine1AmpSpin->setValue(-35.0);
    m_refLine1WidthSpin = new QDoubleSpinBox();
    setupAmpSpin(m_refLine1WidthSpin, 0.5, 16.0, 0.5, 1);
    m_refLine1WidthSpin->setValue(2.5);
    refGrid->addWidget(m_refLine1VisibleCheck, 0, 0);
    refGrid->addWidget(new QLabel("幅值"), 0, 1);
    refGrid->addWidget(m_refLine1AmpSpin, 0, 2);
    refGrid->addWidget(new QLabel("线宽"), 0, 3);
    refGrid->addWidget(m_refLine1WidthSpin, 0, 4);

    m_refLine2VisibleCheck = new QCheckBox("线2");
    m_refLine2VisibleCheck->setChecked(true);
    m_refLine2AmpSpin = new QDoubleSpinBox();
    setupAmpSpin(m_refLine2AmpSpin, -10000.0, 10000.0, 0.5, 2);
    m_refLine2AmpSpin->setValue(-50.0);
    m_refLine2WidthSpin = new QDoubleSpinBox();
    setupAmpSpin(m_refLine2WidthSpin, 0.5, 16.0, 0.5, 1);
    m_refLine2WidthSpin->setValue(2.0);
    refGrid->addWidget(m_refLine2VisibleCheck, 1, 0);
    refGrid->addWidget(new QLabel("幅值"), 1, 1);
    refGrid->addWidget(m_refLine2AmpSpin, 1, 2);
    refGrid->addWidget(new QLabel("线宽"), 1, 3);
    refGrid->addWidget(m_refLine2WidthSpin, 1, 4);

    QLabel *colorHint =
            new QLabel("示例：线1 红 / 线2 橙（业务可自行配色）。");
    colorHint->setWordWrap(true);
    colorHint->setStyleSheet("QLabel { color: #666; font-size: 10px; }");
    refLinesOuter->addLayout(refGrid);
    refLinesOuter->addWidget(colorHint);

    auto bindRefLineInputs = [this] { syncSharedAmplitudeReferenceLines(); };
    connect(m_refLinesEnabledCheck, &QCheckBox::toggled, this, [this](bool on) {
        const bool en = on;
        m_refLine1VisibleCheck->setEnabled(en);
        m_refLine1AmpSpin->setEnabled(en);
        m_refLine1WidthSpin->setEnabled(en);
        m_refLine2VisibleCheck->setEnabled(en);
        m_refLine2AmpSpin->setEnabled(en);
        m_refLine2WidthSpin->setEnabled(en);
        syncSharedAmplitudeReferenceLines();
    });
    connect(m_refLine1VisibleCheck, &QCheckBox::toggled, this, bindRefLineInputs);
    connect(m_refLine2VisibleCheck, &QCheckBox::toggled, this, bindRefLineInputs);
    connect(m_refLine1AmpSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            bindRefLineInputs);
    connect(m_refLine1WidthSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            bindRefLineInputs);
    connect(m_refLine2AmpSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            bindRefLineInputs);
    connect(m_refLine2WidthSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            bindRefLineInputs);

    // ==================== 量程模式 ====================
    QGroupBox *modeGroup = new QGroupBox("量程模式");
    QVBoxLayout *modeLayout = new QVBoxLayout(modeGroup);

    m_rangeModeCombo = new QComboBox();
    m_rangeModeCombo->addItem("固定模式 (Fixed)");
    m_rangeModeCombo->addItem("自动模式 (Auto)");
    m_rangeModeCombo->addItem("自适应模式 (Adaptive)");
    modeLayout->addWidget(m_rangeModeCombo);

    m_modeDescLabel = new QLabel();
    m_modeDescLabel->setWordWrap(true);
    m_modeDescLabel->setStyleSheet("QLabel { color: #666; font-size: 11px; padding: 4px; }");
    modeLayout->addWidget(m_modeDescLabel);

    connect(m_rangeModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onRangeModeChanged);

    // ==================== 范围设置 ====================
    QGroupBox *rangeGroup = new QGroupBox("范围设置");
    QGridLayout *rangeLayout = new QGridLayout(rangeGroup);

    rangeLayout->addWidget(new QLabel("显示范围:"), 0, 0);
    QHBoxLayout *rangeInputLayout = new QHBoxLayout();
    rangeInputLayout->setSpacing(4);
    m_rangeMinSpin = new QDoubleSpinBox();
    m_rangeMinSpin->setRange(-10000, 10000);
    m_rangeMinSpin->setValue(-75);
    rangeInputLayout->addWidget(m_rangeMinSpin);
    rangeInputLayout->addWidget(new QLabel("~"));
    m_rangeMaxSpin = new QDoubleSpinBox();
    m_rangeMaxSpin->setRange(-10000, 10000);
    m_rangeMaxSpin->setValue(-30);
    rangeInputLayout->addWidget(m_rangeMaxSpin);
    rangeLayout->addLayout(rangeInputLayout, 0, 1);

    QPushButton *applyRangeBtn = new QPushButton("应用");
    rangeLayout->addWidget(applyRangeBtn, 1, 0, 1, 2);
    connect(applyRangeBtn, &QPushButton::clicked, this, &MainWindow::onApplyRange);

    // ==================== 动态量程配置 ====================
    m_dynamicConfigWidget = new QWidget();
    QVBoxLayout *dynamicLayout = new QVBoxLayout(m_dynamicConfigWidget);
    dynamicLayout->setContentsMargins(0, 0, 0, 0);

    QGroupBox *dynamicGroup = new QGroupBox("动态量程参数");
    QGridLayout *configLayout = new QGridLayout(dynamicGroup);

    configLayout->addWidget(new QLabel("缓冲比例:"), 0, 0);
    m_bufferRatioSpin = new QDoubleSpinBox();
    m_bufferRatioSpin->setRange(0.0, 1.0);
    m_bufferRatioSpin->setValue(0.3);
    m_bufferRatioSpin->setSingleStep(0.05);
    m_bufferRatioSpin->setDecimals(2);
    configLayout->addWidget(m_bufferRatioSpin, 0, 1);

    configLayout->addWidget(new QLabel("收缩等待:"), 1, 0);
    m_shrinkDelaySpin = new QSpinBox();
    m_shrinkDelaySpin->setRange(0, 3600000);
    m_shrinkDelaySpin->setValue(3000);
    m_shrinkDelaySpin->setSingleStep(500);
    m_shrinkDelaySpin->setSuffix(" ms");
    m_shrinkDelaySpin->setToolTip("历史高值退出保留窗口后，候选量程持续满足收缩条件的等待时间。");
    configLayout->addWidget(m_shrinkDelaySpin, 1, 1);

    configLayout->addWidget(new QLabel("收缩跨度比例:"), 2, 0);
    m_recoveryRatioSpin = new QDoubleSpinBox();
    m_recoveryRatioSpin->setRange(0.1, 1.0);
    m_recoveryRatioSpin->setValue(0.8);
    m_recoveryRatioSpin->setSingleStep(0.1);
    m_recoveryRatioSpin->setDecimals(1);
    m_recoveryRatioSpin->setToolTip("候选跨度不大于当前跨度乘以该比例时，开始收缩等待。");
    configLayout->addWidget(m_recoveryRatioSpin, 2, 1);

    m_enableRecoveryCheck = new QCheckBox("允许自动收缩");
    m_enableRecoveryCheck->setChecked(true);
    configLayout->addWidget(m_enableRecoveryCheck, 3, 0, 1, 2);

    dynamicLayout->addWidget(dynamicGroup);

    // ==================== 硬限制 ====================
    QGroupBox *hardLimitGroup = new QGroupBox("硬限制（防异常数据）");
    QGridLayout *hardLayout = new QGridLayout(hardLimitGroup);

    m_enableHardLimitsCheck = new QCheckBox("启用");
    hardLayout->addWidget(m_enableHardLimitsCheck, 0, 0);

    QHBoxLayout *hardRangeLayout = new QHBoxLayout();
    hardRangeLayout->setSpacing(4);
    m_hardLimitMinSpin = new QDoubleSpinBox();
    m_hardLimitMinSpin->setRange(-10000, 10000);
    m_hardLimitMinSpin->setValue(-200);
    m_hardLimitMinSpin->setEnabled(false);
    hardRangeLayout->addWidget(m_hardLimitMinSpin);
    hardRangeLayout->addWidget(new QLabel("~"));
    m_hardLimitMaxSpin = new QDoubleSpinBox();
    m_hardLimitMaxSpin->setRange(-10000, 10000);
    m_hardLimitMaxSpin->setValue(100);
    m_hardLimitMaxSpin->setEnabled(false);
    hardRangeLayout->addWidget(m_hardLimitMaxSpin);
    hardLayout->addLayout(hardRangeLayout, 0, 1);

    connect(m_enableHardLimitsCheck, &QCheckBox::toggled, this, [this](bool checked) {
        m_hardLimitMinSpin->setEnabled(checked);
        m_hardLimitMaxSpin->setEnabled(checked);
        m_prpdChart->setHardLimits(m_hardLimitMinSpin->value(), m_hardLimitMaxSpin->value(), checked);
        m_prpsChart->setHardLimits(m_hardLimitMinSpin->value(), m_hardLimitMaxSpin->value(), checked);
    });

    // ==================== 操作按钮 ====================
    QHBoxLayout *actionLayout = new QHBoxLayout();
    QPushButton *resetBtn = new QPushButton("重置");
    QPushButton *clearBtn = new QPushButton("清空数据");
    actionLayout->addWidget(resetBtn);
    actionLayout->addWidget(clearBtn);

    connect(resetBtn, &QPushButton::clicked, this, &MainWindow::onResetAll);
    connect(clearBtn, &QPushButton::clicked, this, [this]() {
        m_prpdChart->resetData();
        m_prpsChart->resetData();
    });

    // ==================== 测试按钮 ====================
    QGroupBox *testGroup = new QGroupBox("调试工具");
    QVBoxLayout *testLayout = new QVBoxLayout(testGroup);

    QPushButton *testDialogBtn = new QPushButton("测试 QDialog");
    testLayout->addWidget(testDialogBtn);

    connect(testDialogBtn, &QPushButton::clicked, this, &MainWindow::onTestDialog);
    auto* stressTestBtn = new QPushButton("性能压力测试");
    testLayout->addWidget(stressTestBtn);
    connect(stressTestBtn, &QPushButton::clicked, this, &MainWindow::onStressTest);

    // ==================== 状态显示 ====================
    QGroupBox *statusGroup = new QGroupBox("当前状态");
    QVBoxLayout *statusLayout = new QVBoxLayout(statusGroup);
    m_statusLabel = new QLabel();
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setStyleSheet("QLabel { font-family: monospace; font-size: 11px; }");
    statusLayout->addWidget(m_statusLabel);

    // 组装控制面板
    m_prpdAdaptiveLayoutCheck = new QCheckBox(QStringLiteral("PRPD 自适应布局"));
    m_prpdAdaptiveLayoutCheck->setToolTip(QStringLiteral("根据刻度和窗口大小调整绘图区，超宽时在两侧留白。"));
    controlLayout->addWidget(m_prpdAdaptiveLayoutCheck);
    m_prpsAdaptiveLayoutCheck = new QCheckBox(QStringLiteral("PRPS 自适应布局"));
    m_prpsAdaptiveLayoutCheck->setToolTip(QStringLiteral("调整窗口宽度或拖动图表之间的分隔条，观察相位轴的变化。取消勾选可对比原布局。"));
    controlLayout->addWidget(m_prpsAdaptiveLayoutCheck);
    controlLayout->addWidget(dataGroup);
    controlLayout->addWidget(pauseControlGroup);
    controlLayout->addWidget(refLinesGroup);
    controlLayout->addWidget(modeGroup);
    controlLayout->addWidget(rangeGroup);
    controlLayout->addWidget(m_dynamicConfigWidget);
    controlLayout->addWidget(hardLimitGroup);
    controlLayout->addLayout(actionLayout);
    controlLayout->addWidget(testGroup);
    controlLayout->addWidget(statusGroup);
    controlLayout->addStretch();

    scrollArea->setWidget(controlWidget);

    // 图表区域
    m_prpsChart = new ProGraphics::PRPSChart(central);
    m_prpdChart = new ProGraphics::PRPDChart(central);
    controlLayout->insertWidget(0, createThemeSelector(controlWidget, {m_prpdChart, m_prpsChart}));
    auto* exports = new QHBoxLayout;
    exports->addWidget(chartExportButton(m_prpdChart, QStringLiteral("导出 PRPD")));
    exports->addWidget(chartExportButton(m_prpsChart, QStringLiteral("导出 PRPS")));
    controlLayout->insertLayout(1, exports);
    connect(m_prpdAdaptiveLayoutCheck, &QCheckBox::toggled,
            m_prpdChart, &ProGraphics::PRPDChart::setAdaptiveLayoutEnabled);
    connect(m_prpsAdaptiveLayoutCheck, &QCheckBox::toggled,
            m_prpsChart, &ProGraphics::PRPSChart::setAdaptiveLayoutEnabled);

    m_prpdChart->setAmplitudeReferenceLinesDraggable(true);
    const auto syncRefSpinsFromPrpdDrag = [this](int idx, float amp) {
        if (!m_refLinesEnabledCheck || !m_refLinesEnabledCheck->isChecked()) {
            return;
        }
        if (idx == 0) {
            const QSignalBlocker b(m_refLine1AmpSpin);
            m_refLine1AmpSpin->setValue(static_cast<double>(amp));
        } else if (idx == 1) {
            const QSignalBlocker b(m_refLine2AmpSpin);
            m_refLine2AmpSpin->setValue(static_cast<double>(amp));
        }
        syncSharedAmplitudeReferenceLines();
    };
    connect(m_prpdChart, &ProGraphics::PRPDChart::amplitudeReferenceLineDragged, this,
            syncRefSpinsFromPrpdDrag);
    connect(m_prpdChart, &ProGraphics::PRPDChart::amplitudeReferenceLineDragEnded, this,
            syncRefSpinsFromPrpdDrag);

    QSplitter *chartSplitter = new QSplitter(Qt::Vertical);
    chartSplitter->addWidget(m_prpsChart);
    chartSplitter->addWidget(m_prpdChart);

    mainLayout->addWidget(scrollArea);
    mainLayout->addWidget(chartSplitter, 1);

    resize(1200, 800);

    syncSharedAmplitudeReferenceLines();
}

void MainWindow::syncSharedAmplitudeReferenceLines() {
    if (!m_prpdChart || !m_prpsChart || !m_refLinesEnabledCheck) {
        return;
    }
    if (!m_refLinesEnabledCheck->isChecked()) {
        m_prpdChart->clearAmplitudeLines();
        m_prpsChart->clearPhaseAmplitudePlaneLines();
        return;
    }

    std::vector<ProGraphics::AmplitudeLine> prpdLines;
    std::vector<ProGraphics::PhaseAmplitudePlaneLine> prpsLines;

    if (m_refLine1VisibleCheck->isChecked()) {
        ProGraphics::AmplitudeLine L{};
        L.amplitudeDbm = static_cast<float>(m_refLine1AmpSpin->value());
        L.color = QVector4D(1.0f, 0.2f, 0.2f, 1.0f);
        L.lineWidth = static_cast<float>(m_refLine1WidthSpin->value());
        L.visible = true;
        prpdLines.push_back(L);
        prpsLines.push_back({L.amplitudeDbm, L.color, L.lineWidth, L.visible});
    }
    if (m_refLine2VisibleCheck->isChecked()) {
        ProGraphics::AmplitudeLine L{};
        L.amplitudeDbm = static_cast<float>(m_refLine2AmpSpin->value());
        L.color = QVector4D(1.0f, 0.55f, 0.1f, 0.9f);
        L.lineWidth = static_cast<float>(m_refLine2WidthSpin->value());
        L.visible = true;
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

void MainWindow::onRangeModeChanged(int index) {
    updateUIForMode(index);
    onApplyRange();
}

void MainWindow::updateUIForMode(int modeIndex) {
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

void MainWindow::onApplyRange() {
    float min = m_rangeMinSpin->value();
    float max = m_rangeMaxSpin->value();

    ProGraphics::DynamicRange::DynamicRangeConfig config;
    config.bufferRatio = m_bufferRatioSpin->value();
    config.shrinkDelayMs = m_shrinkDelaySpin->value();
    config.recoveryRangeRatio = m_recoveryRatioSpin->value();
    config.enableRangeRecovery = m_enableRecoveryCheck->isChecked();
    config.enableHardLimits = m_enableHardLimitsCheck->isChecked();
    config.hardLimitMin = m_hardLimitMinSpin->value();
    config.hardLimitMax = m_hardLimitMaxSpin->value();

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

void MainWindow::onGenerateData() {
    std::vector<float> randomData = generateRandomData();
    m_prpdChart->addCycleData(randomData);
    m_prpsChart->addCycleData(randomData);
}

void MainWindow::onGenerateBatch(int count) {
    if (m_batchTimer->isActive()) {
        return;
    }
    m_batchRemaining = count;
    m_generateButton->setEnabled(false);
    m_batchTimer->start(20);
}

void MainWindow::onResetAll() {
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

    m_dataMinSpin->setValue(-60);
    m_dataMaxSpin->setValue(-40);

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

void MainWindow::updateStatus() {
    auto [currentMin, currentMax] = m_prpdChart->getCurrentRange();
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

    m_statusLabel->setText(status);
}

std::vector<float> MainWindow::generateRandomData() {
    static std::random_device rd;
    static std::mt19937 gen(rd());

    float min = m_dataMinSpin->value();
    float max = m_dataMaxSpin->value();

    std::vector<float> randomData(200);
    std::uniform_real_distribution<float> dist(min, max);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);

    for (int i = 0; i < 200; ++i) {
        if (i < 160) {
            float phase = i / 200.0f * 2.0f * 3.14159f;
            float baseValue = (min + max) / 2.0f + (max - min) / 4.0f * std::sin(phase * 3.0f);
            randomData[i] = baseValue + noise(gen) * 0.5f;
        } else {
            randomData[i] = dist(gen);
        }
    }

    return randomData;
}

void MainWindow::onGlobalPauseClicked() {
    // 两个图表同步状态，以 PRPS 的状态为准
    bool newPausedState = !m_prpsChart->isPaused();

    if (newPausedState) {
        // 暂停 - 默认禁止接收数据 (blockNewData = true)
        m_prpsChart->pause(true);
        m_prpdChart->pause(true);
        m_globalPauseButton->setText("全部继续");
        m_globalPauseStatusLabel->setText("当前状态：已暂停\nPRPS: 滚动停止\nPRPD: 统计冻结\n新数据被丢弃，画面完全保持不变");
    } else {
        // 恢复
        m_prpsChart->resume();
        m_prpdChart->resume();
        m_globalPauseButton->setText("全部暂停");
        m_globalPauseStatusLabel->setText("当前状态：运行中\nPRPS: 滚动更新\nPRPD: 统计累积\n新数据正常接收");
    }
}

void MainWindow::onTestDialog() {
    QDialog *dialog = new QDialog(this);
    dialog->setWindowTitle("QDialog 测试");
    dialog->resize(800, 600);

    QVBoxLayout *layout = new QVBoxLayout(dialog);

    ProGraphics::PRPDChart *prpdChart = new ProGraphics::PRPDChart(dialog);
    prpdChart->setFixedRange(-75, -30);

    std::vector<float> testData = generateRandomData();
    prpdChart->addCycleData(testData);

    layout->addWidget(prpdChart);

    QPushButton *closeBtn = new QPushButton("关闭");
    connect(closeBtn, &QPushButton::clicked, dialog, &QDialog::accept);
    layout->addWidget(closeBtn);

    dialog->exec();
    delete dialog;
}

void MainWindow::onStressTest() {
    // 暂停原示例的数据和动画，避免它们混入压测进程的资源占用。
    const bool statusActive = m_statusTimer->isActive();
    const bool batchActive = m_batchTimer->isActive();
    const bool prpdPaused = m_prpdChart->isPaused();
    const bool prpsPaused = m_prpsChart->isPaused();
    const bool prpdAccepts = m_prpdChart->isAcceptingData();
    const bool prpsAccepts = m_prpsChart->isAcceptingData();
    m_statusTimer->stop();
    m_batchTimer->stop();
    m_prpdChart->pause(true);
    m_prpsChart->pause(true);
    {
        StressTestDialog dialog(this);
        dialog.exec();
    }
    const auto restore = [](auto* chart, bool paused, bool accepts) {
        if (paused) chart->pause(!accepts);
        else {
            chart->resume();
            chart->setAcceptData(accepts);
        }
    };
    restore(m_prpdChart, prpdPaused, prpdAccepts);
    restore(m_prpsChart, prpsPaused, prpsAccepts);
    if (statusActive) m_statusTimer->start();
    if (batchActive) m_batchTimer->start();
}


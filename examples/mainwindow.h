#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QCheckBox>
#include <QSpinBox>
#include <QComboBox>
#include "prographics/charts/prpd/prpd.h"
#include "prographics/charts/prps/prps.h"

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

private slots:
    void onGenerateData();

    void onGenerateBatch(int count);

    void onRangeModeChanged(int index);

    void onApplyRange();

    void onResetAll();

    void updateStatus();

    void onTestDialog();

    void onStressTest();

private:
    void setupUI();

    void updateUIForMode(int modeIndex);

    void syncSharedAmplitudeReferenceLines();

    std::vector<float> generateRandomData();

    ProGraphics::PRPSChart *m_prpsChart;
    ProGraphics::PRPDChart *m_prpdChart;
    QCheckBox *m_prpdAdaptiveLayoutCheck;
    QCheckBox *m_prpsAdaptiveLayoutCheck;

    // 数据生成
    QDoubleSpinBox *m_dataMinSpin;
    QDoubleSpinBox *m_dataMaxSpin;
    QPushButton *m_generateButton;

    // 量程模式选择
    QComboBox *m_rangeModeCombo;
    QLabel *m_modeDescLabel;

    // 范围设置（所有模式共用）
    QDoubleSpinBox *m_rangeMinSpin;
    QDoubleSpinBox *m_rangeMaxSpin;

    // 动态量程配置（Auto/Adaptive 模式）
    QWidget *m_dynamicConfigWidget;
    QDoubleSpinBox *m_bufferRatioSpin;
    QSpinBox *m_shrinkDelaySpin;
    QDoubleSpinBox *m_recoveryRatioSpin;
    QCheckBox *m_enableRecoveryCheck;

    QCheckBox *m_refLinesEnabledCheck;
    QCheckBox *m_refLine1VisibleCheck;
    QDoubleSpinBox *m_refLine1AmpSpin;
    QDoubleSpinBox *m_refLine1WidthSpin;
    QCheckBox *m_refLine2VisibleCheck;
    QDoubleSpinBox *m_refLine2AmpSpin;
    QDoubleSpinBox *m_refLine2WidthSpin;

    // 硬限制
    QCheckBox *m_enableHardLimitsCheck;
    QDoubleSpinBox *m_hardLimitMinSpin;
    QDoubleSpinBox *m_hardLimitMaxSpin;

    // 状态显示
    QLabel *m_statusLabel;

    QTimer *m_statusTimer;
    QTimer *m_batchTimer;
    int m_batchRemaining;

    // 全局暂停控制
    QPushButton *m_globalPauseButton;
    QLabel *m_globalPauseStatusLabel;

private slots:
    void onGlobalPauseClicked();
};

#endif

#pragma once

#include <QDialog>
#include <memory>

class DemoPage;
DemoPage* createStressDemo();

class StressTestDialog final : public QDialog {
    Q_OBJECT
public:
    explicit StressTestDialog(QWidget* parent = nullptr);
    ~StressTestDialog() override;
    void reject() override;

    void startTest(int warmupSeconds, int durationSeconds, int presetIndex, bool adaptive);
    bool saveReport(const QString& path) const;

signals:
    void testFinished(bool completed);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

#pragma once

#include <QComboBox>
#include <QFormLayout>
#include <QSpinBox>
#include "prographics/charts/prps/prps.h"

namespace ProGraphics::Demo {
class PulseControls final : public QWidget {
  public:
    explicit PulseControls(PRPSChart* chart) {
        using Mode = PRPSChart::PulseColorMode;
        auto* form = new QFormLayout(this);
        form->setContentsMargins(0, 0, 0, 0);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        m_color->setObjectName("pulseColorMode");
        m_color->addItems({"经典峰值", "高度渐变"});
        m_color->setCurrentIndex(chart->pulseColorMode() == Mode::Classic ? 0 : 1);
        m_width->setObjectName("pulseLineWidth");
        m_width->setRange(0, 20);
        m_width->setSpecialValueText("原生");
        m_width->setSuffix(" px");
        m_width->setValue(qRound(chart->pulseLineWidth()));
        form->addRow("脉冲配色", m_color);
        form->addRow("脉冲线宽", m_width);
        connect(m_color, &QComboBox::currentIndexChanged, chart, [chart](int index) {
            chart->setPulseColorMode(index == 0 ? Mode::Classic : Mode::Gradient);
        });
        connect(m_width, &QSpinBox::valueChanged, chart, &PRPSChart::setPulseLineWidth);
    }

    void reset() {
        m_color->setCurrentIndex(0);
        m_width->setValue(0);
    }

  private:
    QComboBox* m_color = new QComboBox(this);
    QSpinBox*  m_width = new QSpinBox(this);
};
} // namespace ProGraphics::Demo

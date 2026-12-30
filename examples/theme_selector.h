#pragma once

#include <QComboBox>
#include <initializer_list>
#include "prographics/charts/base/gl_widget.h"

// 初次打开示例仍展示原配色，选定主题后才统一切换各图表。
inline QComboBox* createThemeSelector(QWidget* parent, std::initializer_list<ProGraphics::BaseGLWidget*> charts) {
    auto* selector = new QComboBox(parent);
    selector->setObjectName(QStringLiteral("chartTheme"));
    selector->setAccessibleName(QStringLiteral("图表主题"));
    selector->setPlaceholderText(QStringLiteral("图表主题"));
    selector->addItems({QStringLiteral("浅色主题"), QStringLiteral("深色主题")});
    selector->setCurrentIndex(-1);
    for (auto* chart : charts) {
        QObject::connect(selector, &QComboBox::currentIndexChanged, chart, [chart](int index) {
            if (index < 0)
                return;
            chart->setTheme(index == 0 ? ProGraphics::ChartTheme::light() : ProGraphics::ChartTheme::dark());
        });
    }
    return selector;
}

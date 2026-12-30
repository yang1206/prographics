#pragma once
#include <QString>
class QPushButton;
namespace ProGraphics {
class BaseGLWidget;
}
QPushButton* chartExportButton(ProGraphics::BaseGLWidget* chart, const QString& label = QStringLiteral("报告输出"));

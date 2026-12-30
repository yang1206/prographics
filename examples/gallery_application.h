#pragma once

#include <QApplication>
#include <QFont>
#include <QStyleFactory>
#include "prographics/charts/base/gl_widget.h"

namespace ProGraphics::Demo {
inline void prepareGraphics() {
    // Qt 要求在构造 QApplication 前设置共享上下文与默认格式。
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QSurfaceFormat::setDefaultFormat(chartSurfaceFormat());
}

inline void applyGalleryStyle(QApplication& app) {
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    QFont font = app.font();
#ifdef Q_OS_WIN
    font.setFamily(QStringLiteral("Microsoft YaHei UI"));
#endif
    font.setPixelSize(13);
    app.setFont(font);
}
} // namespace ProGraphics::Demo

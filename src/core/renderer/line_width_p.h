#pragma once

#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <array>

namespace ProGraphics {
// 前向兼容上下文移除了宽线，但部分驱动仍报告支持。创建绘制对象时只查一次。
inline std::array<GLfloat, 2> currentLineWidthRange() {
    std::array<GLfloat, 2> range{1, 1};
    const auto* context = QOpenGLContext::currentContext();
    if (!context) return range;
    auto* gl = context->functions();
    GLint flags = 0;
    gl->glGetIntegerv(GL_CONTEXT_FLAGS, &flags);
    if (!(flags & GL_CONTEXT_FLAG_FORWARD_COMPATIBLE_BIT))
        gl->glGetFloatv(GL_ALIASED_LINE_WIDTH_RANGE, range.data());
    return range;
}
} // namespace ProGraphics

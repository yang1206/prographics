#pragma once

#include "prographics/charts/prpd/prpd.h"
#include <QOpenGLExtraFunctions>
#include <QOpenGLFramebufferObject>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <cstring>
#include <limits>

namespace ProGraphics {

// 直接把非零格按原有覆盖顺序作为 GL_POINTS 提交。每格只有相位、幅值分箱和计数。
class PRPDRenderer final : protected QOpenGLExtraFunctions {
    using Cell = PRPDChart::Cell;
public:
    bool initialize() {
        initializeOpenGLFunctions();
        static_assert(PRPDConstants::AMPLITUDE_BINS == 100);
        const char* vertex = R"(
            #version 410 core
            layout(location=0) in uint phase;
            layout(location=1) in uvec2 binCount;
            uniform mat4 projection, view;
            uniform float bins[100];
            uniform int phaseCount;
            uniform float axisLength, pointSize, maxFrequency;
            out vec4 color;
            void main() {
                float x = float(double(phase) / double(phaseCount) * double(axisLength));
                gl_Position = projection * view * vec4(x, bins[binCount.x], 0.0, 1.0);
                gl_PointSize = pointSize;
                float intensity = float(binCount.y) / maxFrequency;
                float h = (240.0 - 240.0 * intensity) / 60.0;
                vec3 rgb = clamp(vec3(2.0 - h, 2.0 - abs(h - 2.0), h - 2.0), 0.0, 1.0);
                color = vec4(rgb * (0.8 + 0.2 * intensity), 0.6 + 0.4 * intensity);
            }
        )";
        const char* fragment = R"(
            #version 410 core
            in vec4 color;
            uniform bool roundPoints;
            out vec4 fragColor;
            void main() {
                if (roundPoints) {
                    vec2 r = gl_PointCoord - 0.5;
                    if (dot(r, r) > 0.25) discard;
                }
                fragColor = color;
            }
        )";
        if (!m_program.addShaderFromSourceCode(QOpenGLShader::Vertex, vertex) ||
            !m_program.addShaderFromSourceCode(QOpenGLShader::Fragment, fragment) ||
            !m_program.link() || !m_vao.create() || !m_vbo.create() || !m_program.bind()) {
            qWarning() << "PRPD 点渲染器初始化失败" << m_program.log();
            return false;
        }
        m_program.setUniformValue("axisLength", PRPDConstants::GL_AXIS_LENGTH);
        m_projection = m_program.uniformLocation("projection");
        m_view = m_program.uniformLocation("view");
        m_phaseCount = m_program.uniformLocation("phaseCount");
        m_bins = m_program.uniformLocation("bins[0]");
        m_maxFrequency = m_program.uniformLocation("maxFrequency");
        m_program.release();
        m_vbo.setUsagePattern(QOpenGLBuffer::StreamDraw);
        m_vao.bind();
        m_vbo.bind();
        glEnableVertexAttribArray(0);
        glVertexAttribIPointer(0, 1, GL_UNSIGNED_INT, sizeof(Cell), nullptr);
        glEnableVertexAttribArray(1);
        glVertexAttribIPointer(1, 2, GL_UNSIGNED_SHORT, sizeof(Cell), reinterpret_cast<void*>(offsetof(Cell, bin)));
        m_vbo.release();
        m_vao.release();
        return true;
    }

    bool draw(const QMatrix4x4& projection, const QMatrix4x4& view, const std::vector<Cell>& cells,
              int phaseCount, const std::array<float, PRPDConstants::AMPLITUDE_BINS>& bins,
              int maxFrequency, bool upload, bool coordinatesChanged, float pointSize, bool roundPoints) {
        if (upload && !uploadCells(cells, phaseCount)) return false;
        const bool styleChanged = pointSize != m_pointSize || roundPoints != m_roundPoints;
        const auto target = pointTarget(cells.size(), projection, view, upload || coordinatesChanged || styleChanged);
        if (target == Target::Replay) return replay();
        if (!m_program.bind()) { m_layer.reset(); return false; }
        if (styleChanged) {
            m_program.setUniformValue("pointSize", pointSize);
            m_program.setUniformValue("roundPoints", roundPoints);
            m_pointSize = pointSize;
            m_roundPoints = roundPoints;
        }
        GLint destination = 0;
        if (target == Target::Capture) {
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &destination);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_layer->handle());
            const GLfloat transparent[4]{};
            glClearBufferfv(GL_COLOR, 0, transparent);
        }
        if (coordinatesChanged) {
            m_program.setUniformValue(m_phaseCount, phaseCount);
            m_program.setUniformValueArray(m_bins, bins.data(), PRPDConstants::AMPLITUDE_BINS, 1);
        }
        m_program.setUniformValue(m_projection, projection);
        m_program.setUniformValue(m_view, view);
        m_program.setUniformValue(m_maxFrequency, float(maxFrequency));
        m_vao.bind();
        glEnable(GL_PROGRAM_POINT_SIZE);
        glDrawArrays(GL_POINTS, 0, static_cast<GLsizei>(cells.size()));
        glDisable(GL_PROGRAM_POINT_SIZE);
        m_vao.release();
        m_program.release();
        if (target == Target::Capture) {
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, destination);
            return replay();
        }
        return true;
    }

private:
    bool uploadCells(const std::vector<Cell>& cells, int phaseCount) {
        if (cells.size() > std::numeric_limits<int>::max() / sizeof(Cell)) return false;
        if (!m_vbo.bind()) return false;
        const int bytes = static_cast<int>(cells.size() * sizeof(Cell));
        if (bytes > m_capacity) {
            const auto limit = size_t(phaseCount) * PRPDConstants::AMPLITUDE_BINS * sizeof(Cell);
            const auto grown = std::min(limit, size_t(m_capacity) + m_capacity / 2);
            const int capacity = std::max(bytes, static_cast<int>(grown));
            m_vbo.allocate(capacity);
            if (m_vbo.size() != capacity) { m_vbo.release(); return false; }
            m_capacity = capacity;
        }
        auto* memory = m_vbo.mapRange(0, bytes,
            QOpenGLBuffer::RangeWrite | QOpenGLBuffer::RangeInvalidateBuffer);
        if (memory) {
            std::memcpy(memory, cells.data(), bytes);
            if (!m_vbo.unmap()) { m_vbo.release(); return false; }
        } else {
            m_vbo.write(0, cells.data(), bytes);
        }
        m_vbo.release();
        return true;
    }

    enum class Target { Direct, Capture, Replay };

    // 流式输入直接绘制。只缓存连续重绘且覆盖率高的点层，坐标、文字和参考线仍可独立变化。
    Target pointTarget(size_t count, const QMatrix4x4& projection, const QMatrix4x4& view, bool changed) {
        if (changed || count < 8192) {
            m_layer.reset();
            m_repeated = false;
            return Target::Direct;
        }
        if (!m_repeated || projection != m_cachedProjection || view != m_cachedView) {
            m_layer.reset();
            m_repeated = true;
            m_cachedProjection = projection;
            m_cachedView = view;
            return Target::Direct;
        }
        GLint viewport[4]{};
        glGetIntegerv(GL_VIEWPORT, viewport);
        const QSize size(viewport[2], viewport[3]);
        if (m_layer && m_layer->size() != size) m_layer.reset();
        if (size.isEmpty() || viewport[0] || viewport[1] || glIsEnabled(GL_FRAMEBUFFER_SRGB))
            return Target::Direct;
        if (m_layer) return Target::Replay;

        // 缓存占每像素四字节。稀疏图和多重采样直接画点。
        const double area = m_pointSize * m_pointSize;
        if (count * area <= 2.0 * size.width() * size.height()) return Target::Direct;
        GLint samples = 0;
        glGetIntegerv(GL_SAMPLES, &samples);
        if (samples > 0 || !initReplay()) return Target::Direct;
        GLint readFbo = 0, drawFbo = 0;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFbo);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFbo);
        auto layer = std::make_unique<QOpenGLFramebufferObject>(size,
            QOpenGLFramebufferObject::NoAttachment, GL_TEXTURE_2D, GL_RGBA8);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, readFbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, drawFbo);
        if (!layer->isValid()) return Target::Direct;
        m_layer = std::move(layer);
        return Target::Capture;
    }

    bool initReplay() {
        if (m_replay) return m_replay->isLinked();
        m_replay = std::make_unique<QOpenGLShaderProgram>();
        return m_replay->addShaderFromSourceCode(QOpenGLShader::Vertex, R"(
            #version 410 core
            void main() {
                vec2 p = vec2(gl_VertexID == 1 ? 3 : -1, gl_VertexID == 2 ? 3 : -1);
                gl_Position = vec4(p, 0, 1);
            }
        )") && m_replay->addShaderFromSourceCode(QOpenGLShader::Fragment, R"(
            #version 410 core
            uniform sampler2D points;
            out vec4 color;
            void main() {
                color = texelFetch(points, ivec2(gl_FragCoord.xy), 0);
                if (color.a == 0.0) discard;
            }
        )") && m_replay->link();
    }

    bool replay() {
        if (!m_replay->bind()) { m_layer.reset(); return false; }
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, m_layer->texture());
        m_vao.bind();
        glDrawArrays(GL_TRIANGLES, 0, 3);
        m_vao.release();
        glBindTexture(GL_TEXTURE_2D, 0);
        m_replay->release();
        return true;
    }

    bool m_repeated = false;
    bool m_roundPoints = false;
    float m_pointSize = 0;
    QMatrix4x4 m_cachedProjection, m_cachedView;
    std::unique_ptr<QOpenGLFramebufferObject> m_layer;
    std::unique_ptr<QOpenGLShaderProgram> m_replay;
    QOpenGLShaderProgram m_program;
    QOpenGLVertexArrayObject m_vao;
    QOpenGLBuffer m_vbo;
    int m_capacity = 0;
    int m_projection = -1, m_view = -1, m_phaseCount = -1, m_bins = -1, m_maxFrequency = -1;
};
} // namespace ProGraphics

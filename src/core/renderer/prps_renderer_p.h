#pragma once

#include "prographics/core/graphics/primitive2d.h"
#include "charts/cycle_phase_p.h"
#include "line_width_p.h"
#include "prographics/charts/offline_data.h"
#include <QDebug>
#include <QOpenGLTexture>
#include <QOpenGLFunctions_4_1_Core>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

namespace ProGraphics {

// 仅供 PRPS 使用：固定环形槽保存竖线实例，动画帧只更新各槽的 Z 位置。
class PRPSRenderer final : protected QOpenGLFunctions_4_1_Core {
public:
    static constexpr int SlotCount = 80;

    struct Style {
        bool gradient;
        float lineWidth;
        const QColor& background;
        QSizeF viewport;
    };

    int rowCapacity() const { return m_rowCapacity; }

    void clearEvents() { m_eventBatches.clear(); }

    bool uploadEvents(const PRPSEventSnapshot& snapshot) {
        if (!initialize()) return false;
        m_eventBatches.clear();
        constexpr size_t batchSize = 65536;
        const auto& instances = snapshot.m_instances;
        for (size_t first = 0; first < instances.size(); first += batchSize) {
            EventBatch batch;
            batch.count = static_cast<GLsizei>(std::min(batchSize, instances.size() - first));
            batch.buffer = std::make_unique<QOpenGLBuffer>();
            if (!batch.buffer->create() || !batch.buffer->bind()) { clearEvents(); return false; }
            const int bytes = static_cast<int>(batch.count * sizeof(PRPSEventSnapshot::Instance));
            batch.buffer->setUsagePattern(QOpenGLBuffer::StaticDraw);
            batch.buffer->allocate(instances.data() + first, bytes);
            const bool allocated = batch.buffer->size() == bytes;
            batch.buffer->release();
            if (!allocated) { clearEvents(); return false; }
            m_eventBatches.push_back(std::move(batch));
        }
        return true;
    }

    bool drawEvents(const QMatrix4x4& projection, const QMatrix4x4& view, float axisLength, const Style& style) {
        if (m_eventBatches.empty()) return true;
        if (!m_program.bind()) return false;
        setView(projection, view, axisLength, style, 1.0f);
        m_program.setUniformValue(m_phaseCountLocation, 0);
        m_eventVao.bind();
        for (const auto& batch : m_eventBatches) {
            if (!batch.buffer->bind()) {
                m_eventVao.release();
                m_program.release();
                return false;
            }
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(PRPSEventSnapshot::Instance), nullptr);
            drawPulses(batch.count);
            batch.buffer->release();
        }
        m_eventVao.release();
        m_program.release();
        return true;
    }

    // 全采样直接上传原始幅值；分桶时仅保存峰值和原始的相位下标。
    bool setRowCapacity(int capacity, int phaseCount) {
        if (capacity <= 0 || capacity > phaseCount || !initialize()) return false;
        if (capacity == m_rowCapacity && phaseCount == m_phaseCount) return true;
        const int stride = capacity == phaseCount ? sizeof(float) : sizeof(QVector2D);
        if (capacity > std::numeric_limits<int>::max() / (SlotCount * stride)) {
            qWarning() << "PRPS 实例缓冲区容量超出支持范围:" << capacity;
            return false;
        }
        if (!m_vbo.bind()) return false;
        const int bytes = capacity * SlotCount * stride;
        m_vbo.allocate(bytes);
        const bool allocated = m_vbo.size() == bytes;
        m_vbo.release();
        if (!allocated) return false;
        // 整行模式下可以直接读取相同相位的后续采样，无需复制 VBO 内容。
        m_canReadRows = false;
        if (capacity == phaseCount) {
            GLint limit = 0;
            glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &limit);
            if (capacity * SlotCount <= limit && (m_samples.isCreated() || m_samples.create())) {
                m_samples.bind(0);
                glTexBuffer(GL_TEXTURE_BUFFER, GL_R32F, m_vbo.bufferId());
                m_samples.release();
                m_canReadRows = true;
            }
        }
        m_rowCapacity = capacity;
        m_phaseCount = phaseCount;
        m_stride = stride;
        m_rowCounts.fill(0);
        return true;
    }

    bool uploadRow(int slot, const std::vector<float>& samples) {
        if (slot < 0 || slot >= SlotCount || samples.size() != static_cast<size_t>(m_phaseCount)) return false;
        const void* data = samples.data();
        int count = m_phaseCount;
        if (m_rowCapacity < m_phaseCount) {
            m_peaks.clear();
            m_peaks.reserve(m_rowCapacity);
            CyclePhase::forEachPeak(samples, m_rowCapacity, [&](size_t index, float value) {
                m_peaks.emplace_back(value, static_cast<float>(index));
            });
            count = static_cast<int>(m_peaks.size());
            data = m_peaks.data();
        }
        m_rowCounts[slot] = 0;
        if (!count) return true;
        if (!m_vbo.bind()) return false;
        m_vbo.write(slot * m_rowCapacity * m_stride, data, count * m_stride);
        m_vbo.release();
        m_rowCounts[slot] = count;
        return true;
    }

    void draw(const QMatrix4x4& projection, const QMatrix4x4& view,
              const std::array<float, SlotCount>& zPositions, int firstSlot, int slotCount,
              float axisLength, float minimum, float maximum, const Style& style) {
        if (slotCount <= 0 || slotCount > SlotCount || firstSlot < 0 || firstSlot >= SlotCount ||
            m_rowCapacity <= 0 || !m_program.bind()) return;
        setView(projection, view, axisLength, style, 2.0f);
        m_program.setUniformValue(m_phaseCountLocation, m_phaseCount);
        m_program.setUniformValue(m_rangeLocation, QVector2D(minimum, maximum));
        glUniform2d(m_scaleLocation, double(axisLength) / m_phaseCount, double(axisLength) / (double(maximum) - minimum));
        m_program.setUniformValue(m_capacityLocation, m_rowCapacity);
        m_program.setUniformValueArray(m_zLocation, zPositions.data(), SlotCount, 1);
        m_program.setUniformValueArray(m_countLocation, m_rowCounts.data(), SlotCount);
        std::array<GLint, SlotCount> newerRows{};
        bool checkOverlap = false;
        if (m_canReadRows) {
            // 两次动画之间收到的同相位周期可能重合。只向后查有限个槽，
            // 这样连续大量输入也不会使顶点处理变成二次复杂度。
            constexpr int maxLookAhead = 8;
            for (int i = slotCount - 2; i >= 0; --i) {
                const int row = (firstSlot + i) % SlotCount;
                const int next = (row + 1) % SlotCount;
                if (zPositions[row] >= 2 && zPositions[row] == zPositions[next] && m_rowCounts[next]) {
                    newerRows[row] = std::min(maxLookAhead, newerRows[next] + 1);
                    checkOverlap = true;
                }
            }
        }
        m_program.setUniformValueArray(m_newerLocation, newerRows.data(), SlotCount);

        m_vao.bind();
        if (!m_vbo.bind()) {
            m_vao.release();
            m_program.release();
            return;
        }
        if (checkOverlap) m_samples.bind(0);
        // 活动周期按时间占据连续环形槽，跨尾部时拆成两段。
        const int firstCount = std::min(slotCount, SlotCount - firstSlot);
        drawSegment(firstSlot, firstCount);
        if (firstCount < slotCount) drawSegment(0, slotCount - firstCount);
        if (checkOverlap) m_samples.release();
        m_vao.release();
        m_vbo.release();
        m_program.release();
    }

private:
    struct EventBatch {
        std::unique_ptr<QOpenGLBuffer> buffer;
        GLsizei count = 0;
    };
    void setView(const QMatrix4x4& projection, const QMatrix4x4& view, float axisLength, const Style& style,
                 float nativeWidth) {
        // 默认走原生线段。只有显式请求的宽度超出驱动能力时，才在屏幕空间展开为四边形。
        m_expandLines = style.lineWidth > m_widthRange[1] && !style.viewport.isEmpty();
        QVector2D halfWidthNdc;
        if (m_expandLines) {
            halfWidthNdc = QVector2D(float(style.lineWidth / style.viewport.width()),
                                     float(style.lineWidth / style.viewport.height()));
        } else {
            const float width = style.lineWidth > 0 ? style.lineWidth : nativeWidth;
            glLineWidth(std::clamp(width, m_widthRange[0], m_widthRange[1]));
        }
        m_program.setUniformValue(m_halfWidthLocation, halfWidthNdc);
        m_program.setUniformValue(m_projectionLocation, projection);
        m_program.setUniformValue(m_viewLocation, view);
        m_program.setUniformValue(m_axisLengthLocation, axisLength);
        m_program.setUniformValue(m_gradientLocation, style.gradient);
        if (style.gradient) {
            // 像素高度还需除以各脉冲的透视 w。接近俯视时不补偿。
            const float vertical = view(1, 1);
            const bool upright = vertical > .2f * std::abs(view(2, 1));
            const float pixels = upright ? projection(1, 1) * vertical * float(style.viewport.height()) * .5f : 0.f;
            m_program.setUniformValue(m_pixelScaleLocation, pixels);
            const auto blue = style.background.lightnessF() < 0.5f ? QVector3D(0.30f, 0.50f, 0.77f)
                                                                    : QVector3D(0.23f, 0.34f, 0.54f);
            m_program.setUniformValue(m_blueLocation, blue);
        }
    }

    bool initialize() {
        if (m_initialized) return true;
        if (m_failed) return false;
        if (!initializeOpenGLFunctions()) return false;
        m_widthRange = currentLineWidthRange();
        const char* vertexShader = R"(
            #version 410 core
            layout (location = 0) in vec3 sampleData;
            uniform int phaseCount; // zero for normalized static events
            uniform vec2 amplitudeRange;
            uniform dvec2 scale;
            uniform float axisLength;
            uniform mat4 projection;
            uniform mat4 view;
            uniform int rowCapacity;
            uniform int firstSlot;
            uniform int newerRows[80];
            uniform samplerBuffer samples;
            uniform int rowCounts[80];
            uniform float zPositions[80];
            uniform bool gradient;
            uniform vec2 halfWidthNdc;
            uniform float pixelScale;
            out vec4 vertexColor;
            out float level;

            void main() {
                float x, y, z, height;
                float base = 0.0;
                if (phaseCount == 0) {
                    x = sampleData.x * axisLength;
                    height = sampleData.y;
                    y = height * axisLength;
                    z = sampleData.z * axisLength;
                } else {
                    int slot = firstSlot + gl_InstanceID / rowCapacity;
                    int index = gl_InstanceID % rowCapacity;
                    float amplitude = sampleData.x;
                    z = zPositions[slot];
                    if (index >= rowCounts[slot] || z <= 0.0 || isnan(amplitude) || isinf(amplitude)
                        || amplitude <= amplitudeRange.x) {
                        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
                        return;
                    }
                    x = float(double(rowCapacity == phaseCount ? float(index) : sampleData.y) * scale.x);
                    // 只裁掉被后续同相位、同深度的不透明脉冲遮住的部分。
                    // 分桶、渐隐及未重合的周期仍从原点绘制。
                    if (newerRows[slot] > 0) {
                        float cover = amplitudeRange.x;
                        for (int i = 1; i <= newerRows[slot]; ++i) {
                            float next = texelFetch(samples, (slot + i) % 80 * rowCapacity + index).r;
                            if (next > cover && !isinf(next)) cover = next;
                        }
                        float coverY = float((double(cover) - amplitudeRange.x) * scale.y);
                        float baseW = -(view[0][2] * x + view[2][2] * z + view[3][2]);
                        bool opaque = gradient ? (pixelScale == 0.0 || coverY * pixelScale >= baseW)
                                               : coverY > 0.3 * axisLength;
                        if (opaque) {
                            if (cover >= min(amplitude, amplitudeRange.y)) {
                                gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
                                return;
                            }
                            base = coverY;
                        }
                    }
                    // Map in double precision before rounding to the same chart units as the axes.
                    y = min(axisLength, float((double(amplitude) - amplitudeRange.x) * scale.y));
                    height = y / axisLength;
                }
                bool top = (gl_VertexID & 1) != 0;
                level = top ? height : base / axisLength;
                gl_Position = projection * view * vec4(x, top ? y : base, z, 1.0);
                float t = 4.0 * height;
                vec3 rgb = clamp(vec3(t - 2.0, 2.0 - abs(t - 2.0), 2.0 - t), 0.0, 1.0);
                float alpha = gradient ? (phaseCount == 0 ? 0.90 : 1.0) : min(1.0, 0.3 + height * (0.7 / 0.3));
                if (phaseCount > 0 && z < 2.0) alpha = z / 2.0;
                // 亚像素竖线按覆盖率混合，避免密集的低幅值脉冲在矮窗口产生明暗条纹。
                if (gradient && base == 0.0 && y > 0.0 && pixelScale > 0.0) {
                    float baseW = gl_Position.w + (top ? y * view[1][2] : 0.0);
                    if (y * pixelScale < baseW) {
                        alpha *= y * pixelScale / baseW;
                        if (top)
                            gl_Position.y += (baseW / pixelScale - y) * projection[1][1] * view[1][1];
                    }
                }
                if (halfWidthNdc.x > 0.0) {
                    // 透视除法后幅值轴在像素空间的法向，两端等宽，保留原始深度。
                    vec4 axis = projection * view[1];
                    vec2 d = (axis.xy * gl_Position.w - gl_Position.xy * axis.w) / halfWidthNdc;
                    vec2 normal = vec2(-d.y, d.x) * inversesqrt(max(dot(d, d), 1e-20));
                    gl_Position.xy += (gl_VertexID < 2 ? -1.0 : 1.0) * normal * halfWidthNdc * gl_Position.w;
                }
                vertexColor = vec4(rgb, alpha);
            }
        )";
        const char* fragmentShader = R"(
            #version 410 core
            in vec4 vertexColor;
            in float level;
            uniform bool gradient;
            uniform vec3 blue;
            out vec4 FragColor;
            void main() {
                FragColor = vertexColor;
                if (gradient) {
                    vec3 aqua = vec3(0.13, 0.72, 0.77);
                    vec3 yellow = vec3(0.98, 0.80, 0.30);
                    vec3 red = vec3(0.82, 0.22, 0.14);
                    vec3 c = mix(blue, aqua, smoothstep(0.0, 0.46, level));
                    c = mix(c, yellow, smoothstep(0.38, 0.71, level));
                    FragColor.rgb = mix(c, red, smoothstep(0.68, 0.91, level));
                }
            }
        )";
        if (!m_program.addShaderFromSourceCode(QOpenGLShader::Vertex, vertexShader) ||
            !m_program.addShaderFromSourceCode(QOpenGLShader::Fragment, fragmentShader) ||
            !m_program.link() || !m_vao.create() || !m_vbo.create() || !m_eventVao.create()) {
            qWarning() << "PRPS 批量渲染器初始化失败:" << m_program.log();
            m_failed = true;
            return false;
        }

        m_projectionLocation = m_program.uniformLocation("projection");
        m_viewLocation = m_program.uniformLocation("view");
        m_capacityLocation = m_program.uniformLocation("rowCapacity");
        m_firstSlotLocation = m_program.uniformLocation("firstSlot");
        m_newerLocation = m_program.uniformLocation("newerRows[0]");
        m_zLocation = m_program.uniformLocation("zPositions[0]");
        m_countLocation = m_program.uniformLocation("rowCounts[0]");
        m_phaseCountLocation = m_program.uniformLocation("phaseCount");
        m_axisLengthLocation = m_program.uniformLocation("axisLength");
        m_rangeLocation = m_program.uniformLocation("amplitudeRange");
        m_scaleLocation = m_program.uniformLocation("scale");
        m_gradientLocation = m_program.uniformLocation("gradient");
        m_halfWidthLocation = m_program.uniformLocation("halfWidthNdc");
        m_pixelScaleLocation = m_program.uniformLocation("pixelScale");
        m_blueLocation = m_program.uniformLocation("blue");
        m_vbo.setUsagePattern(QOpenGLBuffer::DynamicDraw);
        for (auto* vao : {&m_vao, &m_eventVao}) {
            vao->bind();
            glEnableVertexAttribArray(0);
            glVertexAttribDivisor(0, 1);
            vao->release();
        }
        m_initialized = true;
        return true;
    }

    void drawSegment(int slot, int count) {
        const int capacity = count * m_rowCapacity;
        // 仅分桶后会产生填充；全采样路径仍由着色器按原始下标检查遮挡。
        if (m_rowCapacity < m_phaseCount && m_rowCapacity >= 4096) {
            int used = 0;
            for (int i = slot; i < slot + count; ++i) used += m_rowCounts[i];
            if (used <= capacity / 4) {
                for (int i = slot; i < slot + count; ++i) {
                    if (m_rowCounts[i]) drawInstances(i, m_rowCounts[i]);
                }
                return;
            }
        }
        drawInstances(slot, capacity);
    }

    void drawInstances(int slot, int instances) {
        const size_t offset = static_cast<size_t>(slot) * m_rowCapacity * m_stride;
        glVertexAttribPointer(0, m_rowCapacity == m_phaseCount ? 1 : 2, GL_FLOAT, GL_FALSE,
                              m_stride, reinterpret_cast<void*>(offset));
        m_program.setUniformValue(m_firstSlotLocation, slot);
        drawPulses(instances);
    }

    void drawPulses(int count) {
        if (m_expandLines) glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, count);
        else glDrawArraysInstanced(GL_LINES, 0, 2, count);
    }

    QOpenGLShaderProgram m_program;
    QOpenGLVertexArrayObject m_vao;
    QOpenGLBuffer m_vbo;
    QOpenGLTexture m_samples{QOpenGLTexture::TargetBuffer};
    bool m_canReadRows = false;
    std::array<GLfloat, 2> m_widthRange{1.0f, 1.0f};
    bool m_expandLines = false;
    QOpenGLVertexArrayObject m_eventVao;
    std::vector<EventBatch> m_eventBatches;
    std::vector<QVector2D> m_peaks;
    int m_phaseCount = 0;
    int m_stride = 0;
    std::array<GLint, SlotCount> m_rowCounts{};
    int m_rowCapacity = 0;
    int m_projectionLocation = -1;
    int m_viewLocation = -1;
    int m_capacityLocation = -1;
    int m_firstSlotLocation = -1;
    int m_newerLocation = -1;
    int m_zLocation = -1;
    int m_countLocation = -1;
    int m_phaseCountLocation = -1;
    int m_rangeLocation = -1;
    int m_scaleLocation = -1;
    int m_gradientLocation = -1;
    int m_halfWidthLocation = -1;
    int m_pixelScaleLocation = -1;
    int m_blueLocation = -1;
    int m_axisLengthLocation = -1;
    bool m_initialized = false;
    bool m_failed = false;
};

} // namespace ProGraphics

#include <QFontInfo>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QPointer>
#include <algorithm>
#include "prographics/charts/count_color_legend.h"
#include "prographics/charts/prpd/prpd.h"
#include "prographics/charts/prps/prps.h"
#include "report_renderer_p.h"

namespace ProGraphics::detail {
namespace {
struct RestoreContext {
    QPointer<QOpenGLContext> previous = QOpenGLContext::currentContext();
    QSurface*                surface  = previous ? previous->surface() : nullptr;
    ~RestoreContext() {
        if (previous && surface)
            previous->makeCurrent(surface);
    }
};

// OpenGL 各图层的混合因子不同，现有窗口的 alpha 通道并不等于覆盖率。
// 同一冻结场景分别在黑白底上合成，利用 RGB 的差值恢复预乘透明像素。
void recoverAlpha(QImage& dark, const QImage& light) {
    dark.reinterpretAsFormat(QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < dark.height(); ++y) {
        auto*       d = reinterpret_cast<QRgb*>(dark.scanLine(y));
        const auto* l = reinterpret_cast<const QRgb*>(light.constScanLine(y));
        for (int x = 0; x < dark.width(); ++x) {
            const int r = qRed(d[x]), g = qGreen(d[x]), b = qBlue(d[x]);
            const int diff = (qRed(l[x]) - r + qGreen(l[x]) - g + qBlue(l[x]) - b + 1) / 3;
            d[x]           = qRgba(r, g, b, std::clamp(255 - diff, std::max({r, g, b}), 255));
        }
    }
}

template <typename Chart>
void prepare(Chart& replica, const Chart& source, QSize size, const ChartExportOptions& options) {
    replica.setAttribute(Qt::WA_DontShowOnScreen);
    replica.setAttribute(Qt::WA_QuitOnClose, false);
    replica.setAttribute(Qt::WA_ShowWithoutActivating);
    replica.setFormat(chartSurfaceFormat());
    replica.resize(size);
    replica.setFont(source.font());
    if (source.theme())
        replica.setTheme(*source.theme());
    auto flags = source.renderOptions();
    flags.text = false;
    flags.referenceLines &= options.includeAnnotations;
    replica.setRenderOptions(flags);
}
} // namespace

bool ReportRenderer::renderGL(BaseGLWidget& replica) {
    replica.show();
    if (!replica.isValid() || !replica.m_program || !replica.m_program->isLinked()) {
        result.error = QStringLiteral("无法建立 OpenGL 4.1 报告绘制环境");
        return false;
    }
    replica.makeCurrent();
    auto* ctx = replica.context();
    if (!ctx || QOpenGLContext::currentContext() != ctx) {
        result.error = QStringLiteral("无法激活导出上下文");
        return false;
    }
    auto*       gl = ctx->functions();
    const QSize pixels(options.pixelSize.width(),
                       options.pixelSize.height() - (options.title.isEmpty() ? 0 : qRound(titleHeight * scale)));
    GLint       maxTexture = 0, maxRenderBuffer = 0;
    gl->glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexture);
    gl->glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &maxRenderBuffer);
    if (std::max(pixels.width(), pixels.height()) > std::min(maxTexture, maxRenderBuffer)) {
        result.error = QStringLiteral("导出尺寸超过当前显卡支持的缓冲区上限");
        return false;
    }
    QOpenGLFramebufferObjectFormat fmt;
    fmt.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
    fmt.setInternalTextureFormat(GL_RGB8);
    QOpenGLFramebufferObject fbo(pixels, fmt);
    const auto               draw = [&](QColor matte) -> QImage {
        if (!fbo.isValid() || !fbo.bind())
            return {};
        replica.m_reportMatte = matte;
        gl->glViewport(0, 0, pixels.width(), pixels.height());
        gl->glEnable(GL_DEPTH_TEST);
        gl->glDepthMask(GL_TRUE);
        gl->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        replica.paintGLObjects();
        if (gl->glGetError() != GL_NO_ERROR)
            return {};
        return fbo.toImage().convertToFormat(QImage::Format_RGB32);
    };
    QImage frame = draw(options.transparent ? QColor(Qt::black) : QColor());
    if (!frame.isNull() && options.transparent) {
        const auto light = draw(Qt::white);
        if (light.isNull())
            frame = {};
        else
            recoverAlpha(frame, light);
    }
    fbo.release();
    if (frame.isNull()) {
        result.error = QStringLiteral("图表离屏绘制失败，请检查显卡或减小导出尺寸");
        return false;
    }
    painter.drawImage(QRectF(QPointF(), size), frame);
    recordRaster(pixels);
    return true;
}

void ReportRenderer::prpd(const PRPDChart& source) {
    RestoreContext guard;
    PRPDChart      copy;
    copy.m_reportScale = scale;
    prepare(copy, source, size, options);
    copy.setBackgroundColor(source.m_backgroundcolor);
    copy.m_phaseMin                 = source.m_phaseMin;
    copy.m_phaseMax                 = source.m_phaseMax;
    copy.m_phasePoints              = source.m_phasePoints;
    copy.m_range                    = source.m_range;
    copy.m_dataMode                 = source.m_dataMode;
    copy.m_adaptiveLayout           = source.m_adaptiveLayout;
    copy.m_staticPhaseAxis          = source.m_staticPhaseAxis;
    copy.m_staticAmplitudeAxis      = source.m_staticAmplitudeAxis;
    copy.m_staticHistogram          = source.m_staticHistogram;
    copy.m_staticColorLegendEnabled = options.includeLegend && source.m_staticColorLegendEnabled;
    copy.m_amplitudeLineSpecs       = source.m_amplitudeLineSpecs;
    if (source.m_staticPointSize || !source.m_adaptiveLayout)
        copy.m_staticPointSize = float(source.staticPointSize() * scale / source.devicePixelRatioF());
    if (copy.m_staticHistogram) {
        const auto& legend = *source.m_staticLegend;
        copy.m_staticLegend->setColorScale(legend.colorScale());
        copy.m_staticLegend->setPanelColors(legend.m_background, legend.m_text);
        QFont font = legend.font();
        font.setPixelSize(QFontInfo(font).pixelSize());
        copy.m_staticLegend->setFont(font);
    }
    if (source.m_dataMode == ChartDataMode::Realtime) {
        if (source.m_frequencyTableDirty) {
            copy.m_cycleBuffer = source.m_cycleBuffer;
            copy.rebuildFrequencyTable();
        } else {
            // 只复制已占用的网格，包含尚未在源控件绘制的新计数。
            copy.m_activeCells = source.m_activeCells;
            for (auto& cell : copy.m_activeCells)
                cell.count = source.m_frequencyTable[size_t(cell.phase) * PRPDConstants::AMPLITUDE_BINS + cell.bin];
            copy.m_maxFrequency     = source.m_maxFrequency;
            copy.m_refreshAllCounts = false;
        }
    }
    copy.setConfig(source.config());
    if (!renderGL(copy))
        return;
    if (copy.m_staticUploadFailed ||
        (copy.renderOptions().data && !copy.m_activeCells.empty() && copy.m_pointDataDirty)) {
        result.error = QStringLiteral("PRPD 点数据上传失败");
        return;
    }
    if (source.renderOptions().text) {
        QImage                             metrics(1, 1, QImage::Format_ARGB32_Premultiplied);
        QPainter                           scratch(&metrics);
        QVector<TextRenderer::ScreenLabel> items;
        copy.collectCoordinateText(scratch, items);
        labels(items, copy);
    }
    if (copy.m_dataMode == ChartDataMode::StaticSnapshot) {
        if (!copy.m_staticHistogram || copy.m_staticHistogram->empty()) {
            painter.setPen(source.config().ticks.x.style.color);
            painter.drawText(QRect(QPoint(), size), Qt::AlignCenter, QStringLiteral("暂无分布数据"));
        } else if (copy.m_staticColorLegendEnabled) {
            copy.layoutStaticOverlays();
            painter.save();
            painter.translate(copy.m_staticLegend->pos());
            painter.setFont(copy.m_staticLegend->font());
            copy.m_staticLegend->paintLegend(painter);
            painter.restore();
        }
    }
}

void ReportRenderer::prps(const PRPSChart& source) {
    RestoreContext guard;
    PRPSChart      copy;
    copy.m_reportScale = scale;
    prepare(copy, source, size, options);
    copy.m_paused = true;
    copy.setBackgroundColor(source.m_backgroundcolor);
    copy.m_phaseMin                 = source.m_phaseMin;
    copy.m_phaseMax                 = source.m_phaseMax;
    copy.m_phasePoints              = source.m_phasePoints;
    copy.m_displayLineCount         = source.m_displayLineCount;
    copy.m_pulseColorMode           = source.m_pulseColorMode;
    copy.m_pulseLineWidth           = source.m_pulseLineWidth;
    copy.m_range                    = source.m_range;
    copy.m_dataMode                 = source.m_dataMode;
    copy.m_staticEvents             = source.m_staticEvents;
    copy.m_staticPhaseAxis          = source.m_staticPhaseAxis;
    copy.m_staticAmplitudeAxis      = source.m_staticAmplitudeAxis;
    copy.m_phaseAmplitudePlaneSpecs = source.m_phaseAmplitudePlaneSpecs;
    if (source.m_dataMode == ChartDataMode::Realtime) {
        for (const auto& group : source.m_lineGroups)
            copy.m_lineGroups.push_back(std::make_unique<PRPSChart::LineGroup>(*group));
    }
    copy.setConfig(source.config());
    copy.copyReportView(source);
    if (!renderGL(copy))
        return;
    if (copy.m_staticEventsFailed ||
        (copy.renderOptions().data && std::any_of(copy.m_lineGroups.begin(),
                                                  copy.m_lineGroups.end(),
                                                  [](const auto& g) { return g->instanceBufferDirty; }))) {
        result.error = QStringLiteral("PRPS 事件或周期数据上传失败");
        return;
    }
    if (source.renderOptions().text) {
        QImage                             metrics(1, 1, QImage::Format_ARGB32_Premultiplied);
        QPainter                           scratch(&metrics);
        QVector<TextRenderer::ScreenLabel> items;
        copy.collectFittedLabels(
            scratch, copy.coordinateMatrices(copy.chartMatrices()), copy.isAdaptiveLayoutEnabled(), items);
        labels(items, copy);
    }
    if (copy.m_dataMode == ChartDataMode::StaticSnapshot && (!copy.m_staticEvents || copy.m_staticEvents->empty())) {
        painter.setPen(source.config().ticks.x.style.color);
        painter.drawText(QRect(QPoint(), size), Qt::AlignCenter, QStringLiteral("暂无事件数据"));
    }
}
} // namespace ProGraphics::detail

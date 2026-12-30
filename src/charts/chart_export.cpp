#include <QFileInfo>
#include <QImageWriter>
#include <QPageSize>
#include <QPdfWriter>
#include <QSaveFile>
#include <QThread>
#include <algorithm>
#include <cmath>
#include "prographics/charts/line/line_chart.h"
#include "prographics/charts/prpd/prpd.h"
#include "prographics/charts/prps/prps.h"
#include "report_renderer_p.h"
#ifdef PROGRAPHICS_HAS_SVG
#include <QSvgGenerator>
#endif

namespace ProGraphics {
namespace {
using Options = ChartExportOptions;
using Result  = ChartExportResult;
Result failure(const QString& message) { return {message, {}, {}}; }

QString validate(const BaseGLWidget& chart, const Options& o) {
    if (chart.thread() != QThread::currentThread())
        return QStringLiteral("请在图表所属的 GUI 线程导出");
    const auto width = o.pixelSize.width(), height = o.pixelSize.height();
    if (o.dpi < 36 || o.dpi > 1200 || width <= 0 || height <= 0 || width > 16384 || height > 16384 ||
        qint64(width) * height > 64000000 || width * 96 / o.dpi < 160 || height * 96 / o.dpi < 100)
        return QStringLiteral("导出尺寸或 DPI 超出范围");
    if (o.vectorPointLimit < 1 || o.lineMode < Options::LineMode::Automatic || o.lineMode > Options::LineMode::Raster)
        return QStringLiteral("曲线输出设置无效");
    return {};
}
QFont logicalFont(QFont font, int dpi) {
    if (font.pixelSize() < 0)
        font.setPixelSize(std::max(1, qRound(font.pointSizeF() * dpi / 72.)));
    return font;
}
} // namespace

bool ChartExport::supportsSvg() {
#ifdef PROGRAPHICS_HAS_SVG
    return true;
#else
    return false;
#endif
}

ChartExportResult ChartExport::paint(const BaseGLWidget& chart, QPainter& p, QRectF target, const Options& o) {
    if (const auto error = validate(chart, o); !error.isEmpty())
        return failure(error);
    if (!p.isActive() || !target.isValid() || !std::isfinite(target.x()) || !std::isfinite(target.y()) ||
        !std::isfinite(target.width()) || !std::isfinite(target.height()))
        return failure(QStringLiteral("画笔未启用或目标区域无效"));
    const double scale   = o.dpi / 96.;
    const auto   logical = (QSizeF(o.pixelSize) / scale).toSize();
    // 按实际像素尺寸等比居中，整数排版尺寸的舍入误差不应产生半透明边缘。
    const double fit    = std::min(target.width() / o.pixelSize.width(), target.height() / o.pixelSize.height());
    const QSizeF placed = QSizeF(o.pixelSize) * fit;
    p.save();
    p.translate(target.center() - QPointF(placed.width() * .5, placed.height() * .5));
    p.scale(placed.width() / logical.width(), placed.height() / logical.height());
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform |
                     QPainter::LosslessImageRendering);
    p.setFont(logicalFont(chart.font(), chart.logicalDpiY()));
    detail::ReportRenderer renderer{p, o, {{}, o.pixelSize, {}}, logical, scale};
    renderer.render(chart);
    p.restore();
    return renderer.result;
}

ChartExportResult ChartExport::toImage(const BaseGLWidget& chart, QImage& output, const Options& o) {
    if (const auto error = validate(chart, o); !error.isEmpty())
        return failure(error);
    QImage image(o.pixelSize, QImage::Format_ARGB32_Premultiplied);
    if (image.isNull())
        return failure(QStringLiteral("无法分配导出图像"));
    image.fill(Qt::transparent);
    QPainter   p(&image);
    auto       result   = paint(chart, p, image.rect(), o);
    const bool finished = p.end();
    if (!result.ok())
        return result;
    if (!finished)
        return failure(QStringLiteral("图像绘制失败"));
    image.setDotsPerMeterX(qRound(o.dpi / .0254));
    image.setDotsPerMeterY(image.dotsPerMeterX());
    output              = std::move(image);
    result.rasterPixels = o.pixelSize;
    return result;
}

ChartExportResult ChartExport::save(const BaseGLWidget& chart, const QString& fileName, const Options& o) {
    if (const auto error = validate(chart, o); !error.isEmpty())
        return failure(error);
    const auto suffix = QFileInfo(fileName).suffix().toLower();
    if (suffix == "svg" && !supportsSvg())
        return failure(QStringLiteral("此构建未启用 Qt SVG"));
    if (suffix != "png" && suffix != "pdf" && suffix != "svg")
        return failure(QStringLiteral("文件扩展名须为 png、pdf 或 svg"));
    QSaveFile file(fileName);
    if (!file.open(QIODevice::WriteOnly))
        return failure(file.errorString());
    Result     result;
    const auto writePage = [&](QPaintDevice& device, QRectF page) {
        QPainter p;
        if (!p.begin(&device))
            return failure(QStringLiteral("无法创建输出画笔"));
        const auto r = paint(chart, p, page, o);
        if (!p.end() && r.ok())
            return failure(QStringLiteral("写入报告失败"));
        return r;
    };
    if (suffix == "png") {
        QImage image;
        result = toImage(chart, image, o);
        if (!result.ok())
            return result;
        QImageWriter writer(&file, "png");
        if (!writer.write(image))
            return failure(writer.errorString());
    } else if (suffix == "pdf") {
        QPdfWriter pdf(&file);
        pdf.setTitle(o.title);
        pdf.setCreator(QStringLiteral("ProGraphics"));
        pdf.setResolution(o.dpi);
        const QPageSize page(QSizeF(o.pixelSize) * (25.4 / o.dpi),
                             QPageSize::Millimeter,
                             QStringLiteral("Chart"),
                             QPageSize::ExactMatch);
        if (!pdf.setPageSize(page) || !pdf.setPageMargins({}, QPageLayout::Millimeter))
            return failure(QStringLiteral("PDF 页面尺寸无效"));
        result = writePage(pdf, QRectF(0, 0, pdf.width(), pdf.height()));
    }
#ifdef PROGRAPHICS_HAS_SVG
    else {
        QSvgGenerator svg;
        svg.setOutputDevice(&file);
        svg.setTitle(o.title);
        svg.setResolution(o.dpi);
        svg.setSize(o.pixelSize);
        svg.setViewBox(QRect(QPoint(), o.pixelSize));
        result = writePage(svg, QRectF(QPointF(), o.pixelSize));
    }
#endif
    if (!result.ok())
        return result;
    if (file.error() != QFileDevice::NoError || file.pos() <= 0 || !file.commit())
        return failure(file.errorString());
    return result;
}

void detail::ReportRenderer::labels(QVector<TextRenderer::ScreenLabel>& items, const QWidget& widget) {
    painter.save();
    for (auto& label : items) {
        label.font = logicalFont(label.font, widget.logicalDpiY());
        if (options.transparent)
            label.halo = QColor();
        label.draw(painter);
    }
    painter.restore();
}
void detail::ReportRenderer::render(const BaseGLWidget& source) {
    const auto* two   = qobject_cast<const Coordinate2D*>(&source);
    const auto* three = qobject_cast<const Coordinate3D*>(&source);
    if (!two && !three) {
        result.error = QStringLiteral("不支持此图表类型");
        return;
    }
    if (!options.transparent)
        painter.fillRect(QRect(QPoint(), size), two ? two->m_backgroundcolor : three->m_backgroundcolor);
    if (!options.title.isEmpty()) {
        painter.save();
        QFont f = painter.font();
        f.setBold(true);
        f.setPixelSize(18);
        painter.setFont(f);
        painter.setPen(two ? two->config().names.x.style.color : three->config().names.x.style.color);
        const auto text = painter.fontMetrics().elidedText(options.title, Qt::ElideRight, size.width() - 24);
        painter.drawText(QRect(12, 0, size.width() - 24, titleHeight), Qt::AlignCenter, text);
        painter.restore();
        size.rheight() -= titleHeight;
        painter.translate(0, titleHeight);
    }
    if (const auto* c = qobject_cast<const LineChart*>(&source))
        line(*c);
    else if (const auto* distribution = qobject_cast<const PRPDChart*>(&source))
        prpd(*distribution);
    else if (const auto* sequence = qobject_cast<const PRPSChart*>(&source))
        prps(*sequence);
    else
        result.error = QStringLiteral("不支持此图表类型");
}
} // namespace ProGraphics

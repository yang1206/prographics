#pragma once
#include <QImage>
#include <QRectF>
#include "prographics/prographics_export.h"

class QPainter;

namespace ProGraphics {
class BaseGLWidget;

struct ChartExportOptions {
    enum class LineMode { Automatic, Vector, Raster };
    QSize    pixelSize{2400, 1350}; ///< 包含标题。纸面尺寸由像素数与 dpi 决定。
    int      dpi = 192;
    QString  title;
    bool     transparent        = false;
    bool     includeLegend      = true;
    bool     includeAnnotations = true;
    bool     includeCursors     = true; ///< A/B 读数和多子图当前时间游标，不含悬浮提示框。
    LineMode lineMode           = LineMode::Automatic;
    int      vectorPointLimit   = 50000; ///< 每个绘图区中可见点数的上限，仅自动模式使用。
};
struct ChartExportResult {
    QString error;
    QSize   pixels;
    QSize   rasterPixels; ///< 最大位图图层的实际分辨率，纯矢量时为空。
    bool    ok() const { return error.isEmpty(); }
};

/// 在控件所属 GUI 线程同步导出。失败时保留原文件和调用方的图像。
class PROGRAPHICS_EXPORT ChartExport final {
  public:
    static bool              supportsSvg();
    static ChartExportResult toImage(const BaseGLWidget& chart, QImage& output, const ChartExportOptions& options = {});
    /// 按文件扩展名选择 PNG、PDF 或 SVG。
    static ChartExportResult
    save(const BaseGLWidget& chart, const QString& fileName, const ChartExportOptions& options = {});
    /// 将整张图按原比例居中放入活动画笔的逻辑矩形，供打印、预览和报告拼版使用。
    static ChartExportResult
    paint(const BaseGLWidget& chart, QPainter& painter, QRectF target, const ChartExportOptions& options = {});
};
} // namespace ProGraphics

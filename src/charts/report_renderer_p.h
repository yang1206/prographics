#pragma once
#include <QPainter>
#include "prographics/charts/chart_export.h"
#include "prographics/core/renderer/text_renderer.h"

namespace ProGraphics {
class BaseGLWidget;
class LineChart;
class PRPDChart;
class PRPSChart;

namespace detail {
struct ReportRenderer {
    static constexpr int      titleHeight = 38;
    QPainter&                 painter;
    const ChartExportOptions& options;
    ChartExportResult         result;
    QSize                     size;
    double                    scale;
    void                      render(const BaseGLWidget& source);
    void                      line(const LineChart& source);
    void                      prpd(const PRPDChart& source);
    void                      prps(const PRPSChart& source);
    bool                      renderGL(BaseGLWidget& replica);
    void                      labels(QVector<TextRenderer::ScreenLabel>& items, const QWidget& widget);
    void recordRaster(QSize pixels) { result.rasterPixels = result.rasterPixels.expandedTo(pixels); }
};
} // namespace detail
} // namespace ProGraphics

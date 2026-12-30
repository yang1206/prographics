#pragma once

#include <QPainter>
#include <QPicture>
#include "prographics/charts/chart_export.h"

namespace ProGraphics::Demo {
// 打开预览期间实时图仍在更新。记录一次矢量绘图命令，预览、翻转纸张和打印复用同一帧。
class ChartPrintPage {
  public:
    ProGraphics::ChartExportResult capture(const ProGraphics::BaseGLWidget&       chart,
                                           const ProGraphics::ChartExportOptions& options) {
        pixels = options.pixelSize;
        QPainter recorder(&frame);
        auto     result = ProGraphics::ChartExport::paint(chart, recorder, QRectF(QPointF(), pixels), options);
        if (!recorder.end() && result.ok())
            result.error = QStringLiteral("无法记录打印页面");
        return result;
    }

    void paint(QPainter& painter, QSizeF paper) const {
        if (!painter.isActive() || paper.isEmpty() || pixels.isEmpty())
            return;
        const double fit = qMin(paper.width() / pixels.width(), paper.height() / pixels.height());
        painter.save();
        painter.translate((paper.width() - pixels.width() * fit) * .5, (paper.height() - pixels.height() * fit) * .5);
        // QPicture 回放时自行应用设备 DPI 比例。
        painter.scale(fit * frame.logicalDpiX() / painter.device()->logicalDpiX(),
                      fit * frame.logicalDpiY() / painter.device()->logicalDpiY());
        painter.drawPicture(0, 0, frame);
        painter.restore();
    }

  private:
    QPicture frame;
    QSize    pixels;
};
} // namespace ProGraphics::Demo

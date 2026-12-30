#pragma once
#include "prographics/charts/offline_data.h"
#include <QWidget>

namespace ProGraphics {
namespace detail { struct ReportRenderer; }
/** 逻辑像素绘制的计数色标，可独立放入应用布局；显示 uint64 真值而非对数值。 */
class PROGRAPHICS_EXPORT CountColorLegend : public QWidget {
public:
    explicit CountColorLegend(QWidget* parent = nullptr);
    void setColorScale(const CountColorScale& scale);
    const CountColorScale& colorScale() const { return m_scale; }
    /// 只改变色标面板外观，不改变计数到颜色的映射。
    void setPanelColors(const QColor& background, const QColor& text);
    QSize sizeHint() const override;
protected:
    void paintEvent(QPaintEvent*) override;
private:
    friend struct detail::ReportRenderer;
    void paintLegend(QPainter& painter) const;
    QColor m_background{30, 38, 52, 230};
    QColor m_text{Qt::white};
    CountColorScale m_scale;
    std::vector<CountColorTick> m_ticks;
};
} // namespace ProGraphics

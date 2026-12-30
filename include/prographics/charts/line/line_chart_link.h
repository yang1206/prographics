#pragma once
#include <QObject>
#include <QPointer>
#include <QVector>
#include "prographics/charts/line/line_chart.h"

namespace ProGraphics {
/// 在同一 GUI 线程联动多个折线图。每个控件可指定一个代表子图，不接管控件所有权。
class PROGRAPHICS_EXPORT LineChartLink final : public QObject {
    Q_OBJECT
  public:
    /// 组内坐标 = 本地数据坐标 * scale + offset。比例必须为有限正数。
    struct Mapping {
        int    panel  = -1;
        double xScale = 1, yScale = 1;
        double xOffset = 0, yOffset = 0;
    };
    explicit LineChartLink(QObject* parent = nullptr);
    ~LineChartLink() override;
    bool             addChart(LineChart* chart);
    bool             addChart(LineChart* chart, Mapping mapping);
    bool             removeChart(LineChart* chart);
    void             setViewAxes(Qt::Orientations axes);
    Qt::Orientations viewAxes() const { return m_viewAxes; }
    void             setCrosshairAxes(Qt::Orientations axes);
    Qt::Orientations crosshairAxes() const { return m_cursorAxes; }

  private:
    struct Member {
        QPointer<LineChart>     chart;
        const QObject*          identity = nullptr; // destroyed 发出时弱引用的清空时机因平台而异
        Mapping                 mapping;
        QMetaObject::Connection view, cursor, destroyed;
    };
    void             syncView(LineChart* source);
    void             syncCursor(LineChart* source);
    void             clearCursor();
    QVector<Member>  m_members;
    Qt::Orientations m_viewAxes       = Qt::Horizontal;
    Qt::Orientations m_cursorAxes     = Qt::Horizontal;
    LineChart*       m_cursorSource   = nullptr; // 只作为成员标识，移除或销毁时立即清空
    bool             m_updatingView   = false;
    bool             m_updatingCursor = false;
};
} // namespace ProGraphics

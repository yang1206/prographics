#pragma once
#include "prographics/charts/line/line_chart.h"

namespace ProGraphics {
struct LineChart::Interaction {
    struct Step {
        QVector<View> before, after;
    };
    struct Box {
        QPointF          start, end;
        int              panel;
        Qt::Orientations axes;
    };
    QVector<Annotation>      annotations;
    int                      activeAnnotation = -1;
    std::optional<double>    dragValue;
    QVector<Step>            steps;
    QVector<View>            before;
    int                      index            = 0;
    int                      limit            = 32;
    bool                     boxEnabled       = false;
    bool                     crosshairEnabled = false;
    std::optional<Box>       box;
    std::optional<Crosshair> crosshair;
};
} // namespace ProGraphics

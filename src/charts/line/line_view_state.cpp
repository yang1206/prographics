#include <QJsonArray>
#include "line_axis_p.h"
#include "line_interaction_p.h"

namespace ProGraphics {
namespace {
constexpr double invalid = std::numeric_limits<double>::quiet_NaN();
QJsonObject      axisJson(const detail::Axis& a) {
    return {{"scale", int(a.scale)},
                 {"format", int(a.format)},
                 {"precision", a.precision},
                 {"multiplier", a.multiplier},
                 {"suffix", a.suffix},
                 {"timeUnit", int(a.timeUnit)}};
}
bool readAxis(const QJsonObject& object, detail::Axis& axis) {
    if (!object["suffix"].isString())
        return false;
    axis.scale      = detail::Scale(object["scale"].toInt(-1));
    axis.format     = detail::Format(object["format"].toInt(-1));
    axis.precision  = object["precision"].toInt(-2);
    axis.multiplier = object["multiplier"].toDouble(invalid);
    axis.suffix     = object["suffix"].toString();
    axis.timeUnit   = LineChart::TimeUnit(object["timeUnit"].toInt(-1));
    return detail::validAxis(axis);
}
QJsonArray weights(const QVector<double>& values) {
    QJsonArray result;
    for (double v : values)
        result.append(v);
    return result;
}
bool readWeights(const QJsonValue& json, QVector<double>& values) {
    if (!json.isArray() || json.toArray().size() != values.size())
        return false;
    double     sum   = 0;
    const auto array = json.toArray();
    for (int i = 0; i < values.size(); ++i) {
        const auto v = array.at(i).toDouble();
        if (!(v > 0))
            return false;
        values[i] = v;
        sum += v;
    }
    return std::isfinite(sum) && sum <= std::numeric_limits<double>::max() / INT_MAX;
}
} // namespace

QJsonObject LineChart::saveViewState() const {
    const auto grid = gridState();
    QJsonArray views, markers;
    for (const auto& v : captureView())
        views.append(QJsonArray{v.x.min, v.x.max, v.y.min, v.y.max});
    for (const auto& a : annotations()) {
        markers.append(QJsonObject{{"id", a.id},
                                   {"axis", int(a.axis)},
                                   {"value", a.value},
                                   {"text", a.text},
                                   {"color", a.color.name(QColor::HexArgb)},
                                   {"panel", a.panel},
                                   {"editable", a.editable}});
    }
    return {{"version", 1},
            {"x", axisJson(m_xAxis)},
            {"y", axisJson(m_yAxis)},
            {"views", views},
            {"rows", weights(grid.rows)},
            {"columns", weights(grid.columns)},
            {"linkedAxes", int(grid.linked)},
            {"maximized", grid.maximized},
            {"annotations", markers}};
}
bool LineChart::restoreViewState(const QJsonObject& json) {
    if (json["version"].toInt() != 1 || !json["annotations"].isArray())
        return false;
    AxisOptions x, y;
    if (!readAxis(json["x"].toObject(), x) || !readAxis(json["y"].toObject(), y) || !acceptsScales(x, y))
        return false;
    auto grid = gridState();
    if (!readWeights(json["rows"], grid.rows) || !readWeights(json["columns"], grid.columns))
        return false;
    const int flags = json["linkedAxes"].toInt(-1);
    grid.maximized  = json["maximized"].toInt(-2);
    if (flags < 0 || flags > int(Qt::Horizontal | Qt::Vertical) || (!panelCount() && flags) || grid.maximized < -1 ||
        grid.maximized >= panelCount())
        return false;
    grid.linked       = Qt::Orientations::fromInt(flags);
    const auto ranges = json["views"].toArray();
    if (ranges.size() != std::max(1, panelCount()))
        return false;
    QVector<View> views;
    for (const auto& entry : ranges) {
        const auto v = entry.toArray();
        if (v.size() != 4)
            return false;
        const Range rx{v.at(0).toDouble(invalid), v.at(1).toDouble(invalid)};
        const Range ry{v.at(2).toDouble(invalid), v.at(3).toDouble(invalid)};
        if (!valid(rx) || !valid(ry) || !detail::acceptsRange(rx, x) || !detail::acceptsRange(ry, y))
            return false;
        if (!views.isEmpty() && ((grid.linked.testFlag(Qt::Horizontal) && rx != views.first().x) ||
                                 (grid.linked.testFlag(Qt::Vertical) && ry != views.first().y)))
            return false;
        views.append({rx, ry, {}});
    }
    QVector<Annotation> markers;
    const auto          array = json["annotations"].toArray();
    for (const auto& entry : array) {
        const auto o    = entry.toObject();
        const int  axis = o["axis"].toInt();
        if ((axis != Qt::Horizontal && axis != Qt::Vertical) || !o["text"].isString() || !o["editable"].isBool())
            return false;
        markers.append({o["id"].toString(),
                        Qt::Orientation(axis),
                        o["value"].toDouble(invalid),
                        o["text"].toString(),
                        QColor(o["color"].toString()),
                        o["panel"].toInt(-2),
                        o["editable"].toBool()});
    }
    if (!validAnnotations(markers, x, y))
        return false;

    // 整份快照验证通过后一次性替换，不经由多个 setter 广播中间量程。
    const bool notifyAxes    = x != m_xAxis || y != m_yAxis;
    const bool notifyMarkers = markers != annotations();
    endAnnotation(false);
    cancelBoxZoom();
    cancelSelection();
    applyAxes(x, y);
    applyViewState(std::move(grid), views);
    m_interaction->annotations      = std::move(markers);
    m_interaction->activeAnnotation = -1;
    updateAxesLayout();
    clearViewHistory();
    setCrosshair({});
    if (notifyAxes)
        emit axisOptionsChanged();
    if (notifyMarkers)
        emit annotationsChanged();
    emit viewRangeChanged();
    return true;
}
} // namespace ProGraphics

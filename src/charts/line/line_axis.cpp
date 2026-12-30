#include <QDateTime>
#include <QTimeZone>
#include "line_axis_p.h"

namespace ProGraphics::detail {
double secondsPerUnit(LineChart::TimeUnit unit) {
    using Unit = LineChart::TimeUnit;
    switch (unit) {
        case Unit::Seconds:
            return 1.;
        case Unit::Milliseconds:
            return 1e-3;
        case Unit::Microseconds:
            return 1e-6;
        case Unit::Nanoseconds:
            return 1e-9;
        default:
            return 0;
    }
}

namespace {
bool timeFormat(Format f) { return f == Format::ElapsedTime || f == Format::DateTimeUtc; }

QString clockText(const Axis& axis, double raw, double step) {
    // 先在原始单位分离整秒，避免历元毫秒转成浮点秒后出现伪造的微秒尾数。
    const double perSecond = std::round(1. / secondsPerUnit(axis.timeUnit));
    const double seconds   = raw / perSecond;
    if (!std::isfinite(seconds) || std::abs(seconds) > 8.64e12)
        return {};
    const bool utc       = axis.format == Format::DateTimeUtc;
    int        precision = axis.precision;
    if (precision < 0) {
        precision = step > 0 ? int(std::clamp(std::ceil(-std::log10(step) - 1e-9), 0., 9.)) : 9;
    }
    const auto   scale  = qint64(std::pow(10., precision));
    const double base   = utc ? std::floor(seconds) : std::floor(std::abs(seconds));
    qint64       whole  = qint64(base);
    auto         digits = qRound64(std::fma(-base, perSecond, utc ? raw : std::abs(raw)) * (double(scale) / perSecond));
    if (digits < 0) {
        --whole;
        digits += scale;
    }
    if (digits == scale) {
        ++whole;
        digits = 0;
    }
    QString text;
    if (utc) {
        const auto t = QDateTime::fromSecsSinceEpoch(whole, QTimeZone::utc());
        text         = t.toString(step >= 86400 ? QStringLiteral("yyyy-MM-dd")
                          : step >= 60  ? QStringLiteral("yyyy-MM-dd HH:mm")
                                        : QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    } else {
        text = QStringLiteral("%1:%2:%3")
                   .arg(whole / 3600, 2, 10, QChar('0'))
                   .arg(whole / 60 % 60, 2, 10, QChar('0'))
                   .arg(whole % 60, 2, 10, QChar('0'));
        if (seconds < 0 && (whole || digits))
            text.prepend('-');
    }
    if (precision && (!utc || step < 60)) {
        QString fraction = QString::number(digits).rightJustified(precision, '0');
        if (!step && axis.precision < 0)
            while (fraction.endsWith('0'))
                fraction.chop(1);
        if (!fraction.isEmpty())
            text += '.' + fraction;
    }
    return text;
}
} // namespace

bool validAxis(const Axis& a) {
    return (a.scale == Scale::Linear || a.scale == Scale::Log10) && a.format >= Format::Automatic &&
           a.format <= Format::DateTimeUtc && a.timeUnit >= LineChart::TimeUnit::Unspecified &&
           a.timeUnit <= LineChart::TimeUnit::Nanoseconds && std::isfinite(a.multiplier) && a.multiplier > 0 &&
           a.precision >= -1 && a.precision <= (timeFormat(a.format) ? 9 : 12) &&
           (!timeFormat(a.format) || (!logarithmic(a) && a.multiplier == 1 && secondsPerUnit(a.timeUnit) > 0));
}

QString formatValue(const Axis& a, double value, double interval) {
    if (!std::isfinite(value) || (logarithmic(a) && value <= 0))
        return {};
    QString text;
    if (timeFormat(a.format)) {
        const double unit = secondsPerUnit(a.timeUnit);
        text              = clockText(a, value, interval * unit);
    } else {
        const double v = value * a.multiplier;
        if (!std::isfinite(v))
            return {};
        const int p = a.precision < 0 ? 3 : a.precision;
        switch (a.format) {
            case Format::Fixed:
                text = QString::number(v, 'f', p);
                break;
            case Format::Scientific:
                text = QString::number(v, 'e', p);
                break;
            case Format::Engineering: {
                int e = v == 0 ? 0 : 3 * int(std::floor(std::log10(std::abs(v)) / 3));
                if (e < -321)
                    return QString::number(v, 'e', p) + a.suffix;
                text = QString::number(v / std::pow(10., e), 'f', p);
                if (std::abs(text.toDouble()) >= 1000) {
                    text = QString::number(std::copysign(1., v), 'f', p);
                    e += 3;
                }
                if (e)
                    text += QStringLiteral("e%1").arg(e);
                break;
            }
            default:
                text = QString::number(v,
                                       'g',
                                       a.precision >= 0 ? std::max(a.precision, 1)
                                       : interval > 0   ? 12
                                                        : QLocale::FloatingPointShortest);
        }
    }
    return text.isEmpty() ? text : text + a.suffix;
}

// 返回绘制空间的刻度值。文本始终由原始数据值生成，排版沿用控件的字体实测和避让。
LinearTicks axisTicks(const Axis&                                  axis,
                      AxisRange                                    r,
                      double                                       pixels,
                      bool                                         vertical,
                      const std::function<double(const QString&)>& measure) {
    if (axis == Axis{})
        return linearTicks(r.min, r.max, pixels, vertical, measure);
    LinearTicks out;
    if (!(pixels > 0) || !(r.max > r.min) || !acceptsRange(r, axis))
        return out;
    const auto add = [&](double value, double interval) {
        const auto   label    = formatValue(axis, value, interval);
        const double position = project(value, axis);
        if (!std::isfinite(position) || label.isEmpty() ||
            (!out.values.isEmpty() && (out.values.last().value >= position || out.values.last().text == label)))
            return;
        out.values.append({position, label});
    };
    if (timeFormat(axis.format)) {
        const double unit = secondsPerUnit(axis.timeUnit);
        const double lo = r.min * unit, hi = r.max * unit;
        const double count   = std::clamp(pixels / (vertical                             ? 38.
                                                    : axis.format == Format::DateTimeUtc ? 210.
                                                                                         : 112.),
                                        1.,
                                        512.);
        const double raw     = (hi - lo) / count;
        const double minimum = std::pow(10., -(axis.precision < 0 ? 9 : axis.precision));
        double       step    = std::max(minimum, niceNumber(raw, false));
        if (raw >= 1 && raw <= 86400) {
            for (int v : {1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600, 7200, 10800, 21600, 43200, 86400})
                if (v >= raw) {
                    step = v;
                    break;
                }
        } else if (raw > 86400)
            step = 86400 * niceNumber(raw / 86400, false);
        if (!std::isfinite(step) || !(step > 0))
            return out;
        const double stepRaw = step * std::round(1. / unit);
        const double base    = std::floor(r.min / stepRaw);
        for (int i = 0; i <= int(count) + 3; ++i) {
            const double value = (base + i) * stepRaw;
            if (value > r.max)
                break;
            if (value >= r.min)
                add(value, stepRaw);
        }
    } else if (logarithmic(axis) && std::log10(r.max) - std::log10(r.min) >= 1) {
        const int  start = int(std::floor(std::log10(r.min))), end = int(std::ceil(std::log10(r.max)));
        const bool minor = (end - start) <= 3 && pixels / (end - start) > (vertical ? 85 : 180);
        for (int exponent = start; exponent <= end; ++exponent) {
            const double power = std::pow(10., exponent);
            for (int factor : {1, 2, 5}) {
                if (factor != 1 && !minor)
                    break;
                const double value = factor * power;
                if (value >= r.min && value <= r.max)
                    add(value, power);
            }
        }
    } else {
        const auto ticks = linearTicks(r.min, r.max, pixels, vertical, measure);
        for (const auto& tick : ticks.values)
            add(tick.value, ticks.interval);
    }
    if (out.values.isEmpty()) {
        add(r.min, 0);
        add(r.max, 0);
    }
    return out;
}
} // namespace ProGraphics::detail

namespace ProGraphics {
LineChart::AxisOptions LineChart::axisOptions(Qt::Orientation axis) const {
    return axis == Qt::Horizontal ? m_xAxis : m_yAxis;
}
QString LineChart::formatAxisValue(Qt::Orientation axis, double value) const {
    return detail::formatValue(axis == Qt::Horizontal ? m_xAxis : m_yAxis, value);
}
bool LineChart::validView(Range x, Range y) const {
    return valid(x) && valid(y) && detail::acceptsRange(x, m_xAxis) && detail::acceptsRange(y, m_yAxis);
}
QPointF LineChart::dataToPlotPoint(const QPointF& p, const QRectF& plot, const QRectF& bounds) const {
    if (!detail::logarithmic(m_xAxis) && !detail::logarithmic(m_yAxis))
        return toWidget(p, plot, bounds);
    const auto x = detail::projected({bounds.left(), bounds.right()}, m_xAxis);
    const auto y = detail::projected({bounds.top(), bounds.bottom()}, m_yAxis);
    return toWidget({detail::project(p.x(), m_xAxis), detail::project(p.y(), m_yAxis)},
                    plot,
                    {QPointF(x.min, y.min), QPointF(x.max, y.max)});
}
QPointF LineChart::plotToDataPoint(const QPointF& p, const QRectF& plot, const QRectF& bounds) const {
    if (!detail::logarithmic(m_xAxis) && !detail::logarithmic(m_yAxis))
        return toData(p, plot, bounds);
    const auto x = detail::projected({bounds.left(), bounds.right()}, m_xAxis);
    const auto y = detail::projected({bounds.top(), bounds.bottom()}, m_yAxis);
    const auto v = toData(p, plot, {QPointF(x.min, y.min), QPointF(x.max, y.max)});
    return {p.x() == plot.left()    ? bounds.left()
            : p.x() == plot.right() ? bounds.right()
                                    : detail::inverse(v.x(), m_xAxis),
            p.y() == plot.bottom() ? bounds.top()
            : p.y() == plot.top()  ? bounds.bottom()
                                   : detail::inverse(v.y(), m_yAxis)};
}
} // namespace ProGraphics

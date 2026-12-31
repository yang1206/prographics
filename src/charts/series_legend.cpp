#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>
#include <QWidgetAction>
#include <algorithm>
#include <utility>
#include "series_legend_p.h"

namespace ProGraphics::detail {

namespace {
QFont legendFont(const QWidget& widget, int pixels) {
    auto font = widget.font();
    font.setPixelSize(pixels);
    return font;
}

void paintMarker(QPainter& p, const QColor& color, bool shown, bool dark) {
    // 使用逻辑坐标直接绘制，避免图标经工具栏缩小或被系统生成选中态。
    const QPointF dot(11.5, 0);
    if (!shown) {
        const QColor gray(dark ? "#90a4b8" : "#8699aa");
        p.setPen(QPen(gray, 2.5, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(0, 0), QPointF(4, 0));
        p.drawLine(QPointF(19, 0), QPointF(23, 0));
        p.setPen(QPen(gray, 1.6));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(dot, 3.5, 3.5);
        return;
    }
    const int luminance = qGray(color.rgb());
    if (dark ? luminance < 95 : luminance > 165) {
        const QColor edge = dark ? color.lighter(185) : color.darker(165);
        p.setPen(QPen(edge, 4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(0, 0), QPointF(23, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(edge);
        p.drawEllipse(dot, 5, 5);
    }
    p.setPen(QPen(color, 3, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(0, 0), QPointF(23, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawEllipse(dot, 4.3, 4.3);
}
} // namespace

class SeriesLegend::Button final : public QToolButton {
  public:
    Button(SeriesLegend& bar, QAction* action, QWidget* parent)
        : QToolButton(parent), legend(bar), id(action->data().toString()) {
        setDefaultAction(action);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setAttribute(Qt::WA_Hover);
    }

    QSize sizeHint() const override {
        const QFontMetrics metrics(legendFont(legend, 15));
        const auto         raw   = legend.entries.constFind(id);
        const auto         label = raw == legend.entries.cend() ? text() : raw->name;
        return {48 + std::max(metrics.horizontalAdvance(label), metrics.boundingRect(label).width()),
                std::max(31, metrics.height() + 8)};
    }
    QSize minimumSizeHint() const override { return sizeHint(); }

  protected:
    bool event(QEvent* event) override {
        // 全局样式可能把工具按钮的最小宽度设成 30，覆盖 Qt 布局使用的 minimumSizeHint。
        // 在样式和名称应用之后锁定实际内容宽度，使工具栏只按整项溢出。
        switch (event->type()) {
            case QEvent::Polish:
            case QEvent::StyleChange:
            case QEvent::FontChange:
            case QEvent::ActionChanged: {
                const auto result = QToolButton::event(event);
                setFixedWidth(sizeHint().width());
                return result;
            }
            default:
                return QToolButton::event(event);
        }
    }

    void paintEvent(QPaintEvent*) override {
        const auto item = legend.entries.constFind(id);
        if (item == legend.entries.cend())
            return;
        const bool dark  = legend.textColor.lightness() > 128;
        const bool focus = hasFocus() && testAttribute(Qt::WA_KeyboardFocusChange);
        QPainter   p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (isEnabled() && (underMouse() || focus || isDown())) {
            p.setPen(focus ? QPen(QColor(dark ? "#70bbff" : "#0874b9"), 1.5) : QPen(Qt::NoPen));
            p.setBrush(QColor(dark ? "#344e69" : "#e6edf5"));
            p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 4, 4);
        }
        if (!isEnabled())
            p.setOpacity(0.62);
        p.save();
        p.translate(9, height() * 0.5);
        paintMarker(p, item->color, isChecked(), dark);
        p.restore();
        p.setFont(legendFont(legend, 15));
        p.setPen(isChecked() ? QColor(dark ? "#edf4fc" : "#203449") : QColor(dark ? "#a6b6c7" : "#728299"));
        p.drawText(rect().adjusted(39, 0, -5, 0), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, item->name);
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton)
            return QToolButton::mouseReleaseEvent(event);
        const bool click = isDown() && rect().contains(event->position().toPoint());
        setDown(false);
        if (click)
            legend.deferClick(id);
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton)
            return QToolButton::mouseDoubleClickEvent(event);
        setDown(false);
        legend.isolate(id);
    }
    void keyPressEvent(QKeyEvent* event) override {
        const bool enter = event->key() == Qt::Key_Enter || event->key() == Qt::Key_Return;
        if (!enter && event->key() != Qt::Key_Space)
            return QToolButton::keyPressEvent(event);
        if (event->isAutoRepeat())
            return;
        if (enter && event->modifiers().testFlag(Qt::ShiftModifier))
            legend.isolate(id);
        else
            legend.toggle(id);
    }

  private:
    SeriesLegend& legend;
    const QString id;
};

// 溢出菜单和工具栏共用同一动作，但各自创建按钮，窄窗口仍可独显和键盘操作。
class SeriesLegend::Action final : public QWidgetAction {
  public:
    explicit Action(SeriesLegend& owner) : QWidgetAction(&owner.bar), legend(owner) {}
    QWidget* createWidget(QWidget* parent) override { return new Button(legend, this, parent); }

  private:
    SeriesLegend& legend;
};

SeriesLegend::SeriesLegend(QWidget* parent, std::function<void()> onChanged)
    : QWidget(parent), changed(std::move(onChanged)) {
    bar.setMovable(false);
    bar.setFloatable(false);
    bar.setIconSize({21, 14});
    bar.setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    setAttribute(Qt::WA_NoMousePropagation);
    bar.setContentsMargins(0, 0, 0, 0);
    singleClick.setSingleShot(true);
    singleClick.setTimerType(Qt::PreciseTimer);
    connect(&singleClick, &QTimer::timeout, this, [this] { toggle(pendingId); });
}

void SeriesLegend::deferClick(const QString& id) {
    // 双击首下不触发 QAction，也不产生中间图像、读数或通知。
    const auto previous = pendingId;
    const bool flush    = singleClick.isActive();
    pendingId           = id;
    singleClick.start(QApplication::doubleClickInterval());
    if (flush)
        toggle(previous);
}

void SeriesLegend::toggle(const QString& id) {
    auto item = entries.find(id);
    if (item == entries.end() || !item->allowed)
        return;
    soloId.clear();
    beforeSolo.clear();
    item->selected = !item->selected;
    refresh(*item);
    update();
    changed();
}

void SeriesLegend::isolate(const QString& id) {
    singleClick.stop();
    if (id == soloId) {
        soloId.clear();
        const auto restore = std::exchange(beforeSolo, {});
        if (applySelection(restore))
            changed();
        return;
    }
    if (soloId.isEmpty()) {
        const auto ids = selectedIds();
        beforeSolo     = QSet<QString>(ids.cbegin(), ids.cend());
    }
    soloId = id;
    if (applySelection({id}))
        changed();
}

QStringList SeriesLegend::selectedIds() const {
    QStringList result;
    for (const auto* action : bar.actions()) {
        const auto id = action->data().toString();
        if (allows(id))
            result.append(id);
    }
    return result;
}

bool SeriesLegend::applySelection(const QSet<QString>& ids) {
    bool dirty = false;
    for (auto it = entries.begin(); it != entries.end(); ++it) {
        const bool selected = ids.contains(it.key());
        if (selected == it->selected)
            continue;
        it->selected = selected;
        refresh(*it);
        dirty = true;
    }
    if (dirty)
        update();
    return dirty;
}

void SeriesLegend::setSelectedIds(const QStringList& ids) {
    singleClick.stop();
    // 宿主可能在收到通知时回写同一组 ID。此时保留独显前的组合。
    if (!applySelection(QSet<QString>(ids.cbegin(), ids.cend())))
        return;
    soloId.clear();
    beforeSolo.clear();
    changed();
}

void SeriesLegend::restrictTo(std::optional<QStringList> ids) {
    // 记录首次出现的位置。既能按 ID 快速过滤每帧数据，也能识别同一集合的重排。
    std::optional<IdOrder> next;
    if (ids) {
        next.emplace();
        for (const auto& id : std::as_const(*ids))
            if (!next->contains(id))
                next->insert(id, next->size());
    }
    if (filter == next)
        return;
    filter = std::move(next);
    singleClick.stop();
    if (!filter)
        return;
    for (auto it = entries.begin(); it != entries.end();) {
        if (filter->contains(it.key())) {
            ++it;
            continue;
        }
        beforeSolo.remove(it.key());
        delete it->action;
        it = entries.erase(it);
    }
    if (!soloId.isEmpty() && !entries.contains(soloId)) {
        soloId.clear();
        applySelection(std::exchange(beforeSolo, {}));
    }
    // 按原工具栏顺序逐项插入已排好的前缀。保留动作及选择，仅移动逆序项。
    if (lightweight) {
        for (auto* action : bar.actions())
            placeAction(action);
    }
    layoutBar();
}

void SeriesLegend::resetEntries() {
    singleClick.stop();
    soloId.clear();
    beforeSolo.clear();
    for (const auto& entry : std::as_const(entries))
        delete entry.action;
    entries.clear();
    layoutBar();
}

void SeriesLegend::createAction(const QString& id, Entry& entry) {
    auto* action = lightweight ? new Action(*this) : new QAction(&bar);
    entry.action = action;
    action->setData(id);
    action->setObjectName(QStringLiteral("legend.") + id);
    action->setCheckable(true);
    connect(action, &QAction::triggered, this, [this, id] { toggle(id); });
    placeAction(action);
    if (auto* button = bar.widgetForAction(action))
        button->setCursor(Qt::PointingHandCursor);
}

void SeriesLegend::placeAction(QAction* action) {
    if (lightweight && filter) {
        const auto rank = filter->value(action->data().toString());
        for (auto* other : bar.actions()) {
            if (other == action)
                return;
            if (filter->value(other->data().toString()) > rank) {
                bar.insertAction(other, action);
                return;
            }
        }
    }
    bar.addAction(action);
}

bool SeriesLegend::observe(const QString& id, const QString& label, const QColor& color, bool visible) {
    if (filter && !filter->contains(id))
        return false;
    auto&       entry = entries[id];
    const bool  added = !entry.action;
    const auto& name  = label.isEmpty() ? id : label;
    if (!added && entry.name == name && entry.color == color && entry.allowed == visible)
        return false;
    const bool resized = added || entry.name != name;
    entry.name         = name;
    if (added) {
        if (!soloId.isEmpty()) {
            entry.selected = false;
            beforeSolo.insert(id);
        }
        createAction(id, entry);
    }
    if (!visible && pendingId == id)
        singleClick.stop();
    entry.allowed = visible;
    entry.color   = color;
    refresh(entry);
    if (resized)
        layoutBar();
    return added && entry.selected;
}

void SeriesLegend::setPresentation(bool useLightweight, const QString& caption, bool count) {
    title     = caption;
    showCount = count;
    if (lightweight != useLightweight) {
        singleClick.stop();
        soloId.clear();
        beforeSolo.clear();
        lightweight = useLightweight;
        for (auto* action : bar.actions()) {
            const auto id = action->data().toString();
            delete action;
            auto& entry = entries[id];
            createAction(id, entry);
            refresh(entry);
        }
        applyStyle();
    }
    layoutBar();
}

void SeriesLegend::setColors(QColor color, QColor background, QColor border) {
    if (color == textColor && background == panelColor && border == borderColor)
        return;
    textColor   = color;
    panelColor  = background;
    borderColor = border;
    if (!lightweight)
        applyStyle();
    for (auto& entry : entries)
        refresh(entry);
    update();
}

void SeriesLegend::applyStyle() {
    if (lightweight) {
        bar.setStyleSheet(
            QStringLiteral("QToolBar { border: 0; margin: 0; padding: 0; spacing: 2px; background: transparent; }"
                           "QToolButton#qt_toolbar_ext_button { min-width: 0; min-height: 0; }"));
        return;
    }
    const auto& color      = textColor;
    const auto& background = panelColor;
    const auto& border     = borderColor;
    const bool  dark       = color.lightness() > 128;
    const auto  fill =
        background.isValid() ? background.name(QColor::HexArgb) : QString::fromLatin1(dark ? "#293b50" : "#e9eff6");
    const auto edge =
        border.isValid() ? border.name(QColor::HexArgb) : QString::fromLatin1(dark ? "#566c86" : "#a8b9cc");
    bar.setStyleSheet(
        QStringLiteral("QToolBar { border: 0; margin: 0; padding: 0; spacing: 4px; background: transparent; }"
                       "QToolButton { color: %1; background: %2; border: 1px solid %3;"
                       " border-radius: 5px; margin: 0; min-height: 0; padding: 1px 2px; }"
                       "QToolButton:!checked { color: %4; background: transparent; border: 1px dashed %5; }"
                       "QToolButton:hover, QToolButton:focus { background: %6; border: 1px solid %7; }"
                       "QToolButton:pressed { background: %3; }"
                       "QToolButton:disabled { color: %5; background: transparent; border-color: %5; }")
            .arg(color.name(),
                 fill,
                 edge,
                 dark ? "#a6b6c7" : "#728196",
                 dark ? "#75879b" : "#99a6b5",
                 dark ? "#344e69" : "#d9e8f9",
                 dark ? "#70bbff" : "#006ac1"));
}

void SeriesLegend::refreshClassicIcon(Entry& entry) {
    const bool visible = entry.allowed && entry.selected;
    QPixmap    swatch(bar.iconSize() * 2);
    swatch.setDevicePixelRatio(2);
    swatch.fill(Qt::transparent);
    QPainter painter(&swatch);
    painter.scale(bar.iconSize().width() / 24.0, bar.iconSize().height() / 16.0);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(entry.color);
    painter.drawRoundedRect(QRectF(0, 1, 4, 14), 2, 2);
    const QColor foreground = textColor.isValid() ? textColor : palette().buttonText().color();
    const QColor ink        = visible ? foreground : QColor(foreground.lightness() > 128 ? "#a6b6c7" : "#728196");
    painter.setPen(QPen(ink, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    QPainterPath eye;
    eye.moveTo(9, 8);
    eye.quadTo(16, -2, 23, 8);
    eye.quadTo(16, 18, 9, 8);
    painter.drawPath(eye);
    if (visible) {
        painter.setBrush(ink);
        painter.drawEllipse(QPointF(16, 8), 1.5, 1.5);
    } else {
        painter.drawLine(10, 2, 22, 14);
    }
    painter.end();
    entry.action->setIcon(QIcon(swatch));
}

void SeriesLegend::refresh(Entry& entry) {
    const bool visible = entry.allowed && entry.selected;
    entry.action->setText(QString(entry.name).replace('&', QStringLiteral("&&")));
    if (!lightweight)
        refreshClassicIcon(entry);
    else if (auto* button = bar.widgetForAction(entry.action))
        button->update();
    // 保留既有翻译文件中的上下文。
    const auto tip  = !entry.allowed ? QCoreApplication::translate("ProGraphics::LineChart", "%1 暂不可用")
                      : visible      ? QCoreApplication::translate("ProGraphics::LineChart", "隐藏 %1")
                                     : QCoreApplication::translate("ProGraphics::LineChart", "显示 %1");
    auto       hint = tip.arg(entry.name);
    if (lightweight && entry.allowed)
        hint += QCoreApplication::translate("ProGraphics::LineChart", "，双击或 Shift+Enter 独显 / 恢复");
    entry.action->setToolTip(hint);
    entry.action->setEnabled(entry.allowed);
    entry.action->setChecked(visible);
}

QSize SeriesLegend::sizeHint() const {
    auto size = bar.sizeHint();
    if (lightweight)
        size.setHeight(std::max({size.height(), 31, QFontMetrics(legendFont(*this, 15)).height() + 8}));
    return size;
}

QString SeriesLegend::countText() const {
    const auto count = std::count_if(entries.cbegin(), entries.cend(), [](const Entry& e) { return e.selected; });
    return QCoreApplication::translate("ProGraphics::LineChart", "%1 / %2 可见").arg(count).arg(entries.size());
}

void SeriesLegend::place(const QRect& bounds) {
    const bool resized = bounds.size() != size();
    setGeometry(bounds);
    if (resized)
        layoutBar();
}

void SeriesLegend::layoutBar() {
    int left = 0, right = 0;
    if (lightweight) {
        const QFontMetrics metrics(legendFont(*this, 14));
        if (!title.isEmpty())
            left = metrics.horizontalAdvance(title) + 21;
        if (showCount)
            right = metrics.horizontalAdvance(countText()) + 6;
        // 优先保留完整序列名。只有无法放下所有项时才使用溢出菜单。
        const int ideal = bar.sizeHint().width();
        if (width() < left + right + ideal)
            left = 0;
        if (width() < right + 120 || (width() >= ideal && width() < right + ideal))
            right = 0;
    }
    bar.setGeometry(left, 0, width() - left - right, height());
    update();
}

void SeriesLegend::paintEvent(QPaintEvent*) {
    if (!lightweight)
        return;
    QPainter p(this);
    p.setFont(legendFont(*this, 14));
    p.setPen(QColor(textColor.lightness() > 128 ? "#b0c4d8" : "#5d7285"));
    if (bar.x() > 0)
        p.drawText(rect().adjusted(8, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, title);
    if (bar.x() + bar.width() < width())
        p.drawText(rect(), Qt::AlignRight | Qt::AlignVCenter | Qt::TextSingleLine, countText());
}
} // namespace ProGraphics::detail

#pragma once

#include <QAction>
#include <QCoreApplication>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QSet>
#include <QToolBar>
#include <functional>
#include <optional>
#include <utility>

namespace ProGraphics::detail {

// QToolBar 在空间不足时提供溢出菜单。仅保存序列元信息和用户独立的显隐选择。
class SeriesLegend final : public QToolBar {
public:
    SeriesLegend(QWidget* parent, std::function<void()> onChanged)
        : QToolBar(parent), changed(std::move(onChanged)) {
        setMovable(false);
        setFloatable(false);
        setIconSize({21, 14});
        setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        setAttribute(Qt::WA_NoMousePropagation);
        setContentsMargins(0,0,0,0);
    }

    bool contains(const QString& id) const { return entries.contains(id); }

    bool allows(const QString& id) const {
        const auto entry = entries.constFind(id);
        return entry == entries.cend() || entry->selected;
    }

    void restrictTo(std::optional<QStringList> ids) {
        // Only membership is indexed. observe() still adds actions in series order.
        if (ids) filter.emplace(ids->cbegin(), ids->cend());
        else filter.reset();
        for (auto it = entries.begin(); it != entries.end();) {
            if (filter && !filter->contains(it.key())) {
                delete it->action;
                it = entries.erase(it);
            } else ++it;
        }
    }

    void resetEntries() {
        for (const auto& entry : std::as_const(entries)) delete entry.action;
        entries.clear();
    }

    void observe(const QString& id, const QString& label, const QColor& color, bool visible) {
        if (filter && !filter->contains(id)) return;
        auto& entry = entries[id];
        if (!entry.action) {
            entry.action = addAction(QString());
            entry.action->setObjectName(QStringLiteral("legend.") + id);
            entry.action->setCheckable(true);
            if (auto* button=widgetForAction(entry.action))
                button->setCursor(Qt::PointingHandCursor);
            connect(entry.action, &QAction::triggered, this, [this, id](bool checked) {
                auto& item = entries[id];
                item.selected = checked;
                refresh(item);
                changed();
            });
        }
        const auto& name = label.isEmpty() ? id : label;
        if (entry.name == name && entry.color == color && entry.allowed == visible) return;
        if (entry.name != name) {
            entry.name = name;
            entry.action->setText(QString(name).replace('&',QStringLiteral("&&")));
        }
        entry.allowed = visible;
        entry.color = color;
        refresh(entry);
    }

    void setColors(QColor color, QColor background = {}, QColor border = {}) {
        if (color == textColor && background == panelColor && border == borderColor) return;
        textColor = color;
        panelColor = background;
        borderColor = border;
        const bool dark = color.lightness() > 128;
        const auto fill = background.isValid() ? background.name(QColor::HexArgb)
                                               : QString::fromLatin1(dark ? "#293b50" : "#e9eff6");
        const auto edge = border.isValid() ? border.name(QColor::HexArgb)
                                           : QString::fromLatin1(dark ? "#566c86" : "#a8b9cc");
        setStyleSheet(QStringLiteral(
            "QToolBar { border: 0; margin: 0; padding: 0; spacing: 4px; background: transparent; }"
            "QToolButton { color: %1; background: %2; border: 1px solid %3;"
            " border-radius: 5px; margin: 0; min-height: 0; padding: 1px 2px; }"
            "QToolButton:!checked { color: %4; background: transparent; border: 1px dashed %5; }"
            "QToolButton:hover, QToolButton:focus { background: %6; border: 1px solid %7; }"
            "QToolButton:pressed { background: %3; }"
            "QToolButton:disabled { color: %5; background: transparent; border-color: %5; }")
            .arg(color.name(), fill, edge,
                 dark?"#a6b6c7":"#728196", dark?"#75879b":"#99a6b5",
                 dark?"#344e69":"#d9e8f9", dark?"#70bbff":"#006ac1"));
        for (auto& entry:entries) refresh(entry);
    }

private:
    std::function<void()> changed;
    struct Entry {
        QAction* action = nullptr;
        QString name;
        QColor color;
        bool allowed = true;
        bool selected = true;
    };
    std::optional<QSet<QString>> filter;
    QHash<QString,Entry> entries;
    QColor textColor, panelColor, borderColor;

    void refresh(Entry& entry) {
        const bool visible = entry.allowed && entry.selected;
        QPixmap swatch(iconSize()*2);
        swatch.setDevicePixelRatio(2);
        swatch.fill(Qt::transparent);
        QPainter painter(&swatch);
        painter.scale(iconSize().width()/24.0,iconSize().height()/16.0);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(entry.color);
        painter.drawRoundedRect(QRectF(0,1,4,14),2,2);
        const QColor foreground=textColor.isValid()?textColor:palette().buttonText().color();
        const QColor ink=visible ? foreground : QColor(foreground.lightness()>128?"#a6b6c7":"#728196");
        painter.setPen(QPen(ink,1.3,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        QPainterPath eye;
        eye.moveTo(9,8);
        eye.quadTo(16, -2, 23,8);
        eye.quadTo(16,18,9,8);
        painter.drawPath(eye);
        if (visible) {
            painter.setBrush(ink);
            painter.drawEllipse(QPointF(16,8),1.5,1.5);
        } else {
            painter.drawLine(10,2,22,14);
        }
        painter.end();
        entry.action->setIcon(QIcon(swatch));
        // 保留既有翻译文件中的上下文。
        const auto tip = !entry.allowed ? QCoreApplication::translate("ProGraphics::LineChart", "%1 暂不可用")
            : visible ? QCoreApplication::translate("ProGraphics::LineChart", "隐藏 %1")
                      : QCoreApplication::translate("ProGraphics::LineChart", "显示 %1");
        entry.action->setToolTip(tip.arg(entry.name));
        entry.action->setEnabled(entry.allowed);
        entry.action->setChecked(visible);
    }
};

} // namespace ProGraphics::detail

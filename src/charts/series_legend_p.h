#pragma once

#include <QHash>
#include <QSet>
#include <QTimer>
#include <QToolBar>
#include <functional>
#include <optional>

namespace ProGraphics::detail {

// QToolBar 在空间不足时提供溢出菜单。仅保存序列元信息和用户独立的显隐选择。
class SeriesLegend final : public QWidget {
  public:
    SeriesLegend(QWidget* parent, std::function<void()> onChanged);

    bool allows(const QString& id) const {
        const auto entry = entries.constFind(id);
        return entry == entries.cend() || entry->selected;
    }
    void        restrictTo(std::optional<QStringList> ids);
    void        resetEntries();
    bool        observe(const QString& id, const QString& label, const QColor& color, bool visible);
    QStringList selectedIds() const;
    void        setSelectedIds(const QStringList& ids);
    void        setColors(QColor color, QColor background = {}, QColor border = {});
    void        setPresentation(bool lightweight, const QString& title, bool showCount);
    void        place(const QRect& bounds);
    QSize       sizeHint() const override;

  protected:
    void paintEvent(QPaintEvent* event) override;

  private:
    class Button;
    class Action;
    using IdOrder = QHash<QString, qsizetype>;
    struct Entry {
        QAction* action = nullptr;
        QString  name;
        QColor   color;
        bool     allowed  = true;
        bool     selected = true;
    };
    void    createAction(const QString& id, Entry& entry);
    void    placeAction(QAction* action);
    void    refresh(Entry& entry);
    void    refreshClassicIcon(Entry& entry);
    void    applyStyle();
    void    layoutBar();
    QString countText() const;
    void    deferClick(const QString& id);
    void    toggle(const QString& id);
    void    isolate(const QString& id);
    bool    applySelection(const QSet<QString>& ids);

    std::function<void()>        changed;
    QToolBar                     bar{this};
    std::optional<IdOrder>       filter;
    QHash<QString, Entry>        entries;
    QColor                       textColor, panelColor, borderColor;
    bool                         lightweight = false;
    QString                      title;
    bool                         showCount = false;
    QTimer                       singleClick;
    QString                      pendingId;
    QString                      soloId;
    QSet<QString>                beforeSolo;
};

} // namespace ProGraphics::detail

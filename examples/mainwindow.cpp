#include "mainwindow.h"
#include <QApplication>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QResizeEvent>
#include <QScreen>
#include <QShortcut>
#include <QStackedWidget>
#include <QStyle>
#include <QStyleHints>
#include <QToolButton>
#include <array>
#include "demo_page.h"
#include "line_chart_demo.h"
#include "offline_demo.h"
#include "phase_demo.h"
#include "stress_test_dialog.h"

namespace {
enum class Symbol { Brand, Wave, Stream, Density, Grid, Link, Axis, Pulse, Snapshot, Gauge, Day, Night };
struct Entry {
    const char* id;
    const char* section;
    const char* label;
    const char* keywords;
    const char* source;
    Symbol      icon;
};
constexpr Entry entries[] = {
    {"line", "波形分析", "多序列折线", "LineChart 曲线 波形 图例 等间隔", "line_chart_demo.cpp", Symbol::Wave},
    {"stream", nullptr, "实时滚动", "LineChart 追加 环形 采集 缓存", "line_chart_demo.cpp", Symbol::Stream},
    {"dense", nullptr, "百万点波形", "LineChart 性能 高密度 降采样 极值", "line_chart_demo.cpp", Symbol::Density},
    {"panels", nullptr, "八通道子图", "LineChart 多面板 联动 通道", "panel_page.cpp", Symbol::Grid},
    {"link", "交互测量", "联动测量", "LineChart 框选 缩放 十字光标 双游标 频率", "line_link_demo.cpp", Symbol::Link},
    {"axis", nullptr, "坐标与标注", "LineChart 对数 时间轴 视图 阈值 单位", "line_axis_demo.cpp", Symbol::Axis},
    {"live", "局部放电", "实时 PRPD / PRPS", "局放 自适应 量程 参考线", "phase_demo.cpp", Symbol::Pulse},
    {"offline", nullptr, "离线快照", "PRPD PRPS 选区 相幅 序列 周期 局放", "offline_demo.cpp", Symbol::Snapshot},
    {"stress", "开发工具", "性能压力测试", "PRPD PRPS 压测 FPS CSV", "stress_test_dialog.cpp", Symbol::Gauge}};
// 固定图标栏宽度，留白包含在图标内，标题始终从同一列开始。
constexpr int iconWidth  = 32;
constexpr int iconHeight = 20;
QIcon         symbol(Symbol s, QColor ink) {
    const bool logo = s == Symbol::Brand;
    const int  n    = logo ? 32 : iconHeight;
    QPixmap    pix(iconWidth * 3, n * 3);
    pix.setDevicePixelRatio(3);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate((iconWidth - n) / 2., 0);
    if (logo) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#2963e8"));
        p.drawRoundedRect(QRectF(0, 0, n, n), 8, 8);
        p.translate(3, 3);
        p.scale(1.3, 1.3);
        ink = Qt::white;
    }
    p.setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    const auto line = [&](QPolygonF pts) { p.drawPolyline(pts); };
    switch (s) {
        case Symbol::Brand:
        case Symbol::Stream:
            line({{2, 11}, {5, 11}, {8, 4}, {11.5, 16}, {14, 8}, {16, 11}, {18, 11}});
            break;
        case Symbol::Wave:
            line({{2, 3}, {2, 17}, {18, 17}});
            line({{5, 12}, {9, 7}, {12, 10}, {18, 4}});
            break;
        case Symbol::Density:
            for (int i = 0; i < 7; ++i) {
                const double h = std::array{2., 4., 7., 3., 6., 8., 3.}[i];
                p.drawLine(QPointF(2.5 + i * 2.5, 10 - h), QPointF(2.5 + i * 2.5, 10 + h));
            }
            break;
        case Symbol::Grid:
            for (int x : {2, 11})
                for (int y : {2, 11})
                    p.drawRoundedRect(x, y, 6, 6, 1, 1);
            break;
        case Symbol::Link:
            p.drawEllipse(QPoint(10, 10), 6, 6);
            p.drawLine(1, 10, 6, 10);
            p.drawLine(14, 10, 19, 10);
            p.drawLine(10, 1, 10, 6);
            p.drawLine(10, 14, 10, 19);
            p.drawPoint(10, 10);
            break;
        case Symbol::Axis:
            line({{2, 2}, {2, 17}, {18, 17}});
            line({{6, 5}, {17, 5}, {17, 11}, {13, 11}, {10, 14}, {10, 11}, {6, 11}, {6, 5}});
            break;
        case Symbol::Pulse:
            line({{2, 6}, {10, 2}, {18, 6}, {18, 14}, {10, 18}, {2, 14}, {2, 6}, {10, 10}, {18, 6}});
            p.drawLine(10, 10, 10, 18);
            break;
        case Symbol::Snapshot:
            p.drawRoundedRect(2, 3, 16, 14, 2, 2);
            p.drawEllipse(QPointF(13.5, 7), 1.2, 1.2);
            line({{3, 14}, {7, 9}, {11, 13}, {14, 11}, {17, 14}});
            break;
        case Symbol::Gauge:
            p.drawArc(2, 3, 16, 16, -30 * 16, 240 * 16);
            p.drawLine(10, 12, 14, 7);
            p.drawLine(6, 16, 14, 16);
            break;
        case Symbol::Day:
            p.drawEllipse(QPoint(10, 10), 4, 4);
            p.translate(10, 10);
            for (int i = 0; i < 8; ++i) {
                p.drawLine(0, -7, 0, -9);
                p.rotate(45);
            }
            break;
        case Symbol::Night: {
            QPainterPath moon;
            moon.moveTo(10, 2);
            moon.cubicTo(0, 3, 0, 18, 11, 18);
            moon.quadTo(16, 18, 18, 12);
            moon.cubicTo(11, 15, 6, 7, 10, 2);
            p.drawPath(moon);
            break;
        }
    }
    p.end();
    return QIcon(pix);
}
QToolButton* navigationButton() {
    auto* button = new QToolButton;
    button->setAutoRaise(true);
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setIconSize({iconWidth, iconHeight});
    button->setMinimumHeight(36);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return button;
}

DemoPage* makePage(const QString& id, quint32 seed) {
    if (id == "live")
        return new PhaseDemo;
    if (id == "offline")
        return createOfflineDemo();
    if (id == "link")
        return createLineLinkDemo();
    if (id == "axis")
        return createLineAxisDemo();
    if (id == "panels")
        return createPanelDemo();
    if (id == "stress")
        return createStressDemo();
    const auto kind = id == "stream" ? LineScene::Stream : id == "dense" ? LineScene::Dense : LineScene::Basic;
    return createLineChartDemo(kind, seed);
}
} // namespace

MainWindow::MainWindow() : MainWindow("stream", QRandomGenerator::global()->generate()) {}

MainWindow::MainWindow(const QString& firstPage, quint32 waveformSeed) : seed(waveformSeed) {
    setObjectName("gallery");
    setWindowTitle("ProGraphics · 工业图表示例");
    setWindowIcon(symbol(Symbol::Brand, Qt::white));
    setMinimumSize(850, 560);
    auto* central = new QWidget;
    central->setObjectName("workspace");
    setCentralWidget(central);
    auto* root = new QHBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    sidebar = new QWidget;
    sidebar->setBackgroundRole(QPalette::Base);
    sidebar->setAutoFillBackground(true);
    root->addWidget(sidebar);
    auto* rail = new QVBoxLayout(sidebar);
    rail->setContentsMargins(12, 13, 12, 12);
    rail->setSpacing(8);
    brand = navigationButton();
    brand->setIcon(windowIcon());
    QFont logoFont = brand->font();
    logoFont.setPixelSize(17);
    logoFont.setWeight(QFont::DemiBold);
    brand->setFont(logoFont);
    brand->setIconSize({32, 32});
    brand->setObjectName("brand");
    brand->setFocusPolicy(Qt::NoFocus);
    brand->setToolTip("ProGraphics · 返回实时滚动");
    connect(brand, &QToolButton::clicked, this, [this] { openPage("stream"); });
    rail->addWidget(brand);
    search = new QLineEdit;
    search->setObjectName("filter");
    search->setMinimumHeight(30);
    search->setTextMargins(5, 0, 5, 0);
    search->setClearButtonEnabled(true);
    search->setAccessibleName("搜索示例");
    search->setPlaceholderText("搜索示例");
    search->setToolTip("搜索示例 (Ctrl+F)");
    rail->addWidget(search);
    navigation = new QListWidget;
    navigation->setObjectName("navigation");
    navigation->setFrameShape(QFrame::NoFrame);
    navigation->setIconSize({iconWidth, iconHeight});
    navigation->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    navigation->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    navigation->setSelectionMode(QAbstractItemView::SingleSelection);
    navigation->setEditTriggers(QAbstractItemView::NoEditTriggers);
    for (const auto& e : entries) {
        if (e.section) {
            auto* heading = new QListWidgetItem(QString::fromUtf8(e.section), navigation);
            heading->setFlags(Qt::NoItemFlags);
            heading->setSizeHint({0, 36});
            auto font = navigation->font();
            font.setWeight(QFont::DemiBold);
            font.setPixelSize(12);
            heading->setFont(font);
            headings.append(heading);
        }
        auto* item = new QListWidgetItem(navigation);
        item->setData(Qt::UserRole, QString::fromLatin1(e.id));
        item->setData(Qt::AccessibleTextRole, QString::fromUtf8(e.label));
        item->setToolTip(QString::fromUtf8(e.label));
        item->setSizeHint({0, 38});
        items.insert(e.id, item);
    }
    emptySearch = new QListWidgetItem("没有匹配的示例", navigation);
    emptySearch->setFlags(Qt::NoItemFlags);
    rail->addWidget(navigation, 1);
    // 松开鼠标后再切换页面，避免窄屏下展开导航改变按下位置对应的行。
    const auto activate = [this](QListWidgetItem* item) {
        if (item && item->data(Qt::UserRole).isValid())
            openPage(item->data(Qt::UserRole).toString());
    };
    connect(navigation, &QListWidget::itemClicked, this, activate);
    connect(navigation, &QListWidget::itemActivated, this, activate);
    theme = navigationButton();
    theme->setObjectName("switchTheme");
    auto* footer = new QHBoxLayout;
    footer->setContentsMargins(5, 0, 0, 0);
    footer->addWidget(theme, 0, Qt::AlignLeft);
    rail->addLayout(footer);
    connect(theme, &QToolButton::clicked, this, [this] { applyTheme(!dark); });
    connect(search, &QLineEdit::textChanged, this, [this] { updateNavigation(); });
    connect(search, &QLineEdit::returnPressed, this, [this] {
        for (const auto& e : entries)
            if (!items.value(e.id)->isHidden()) {
                openPage(e.id);
                return;
            }
    });
    auto* find = new QShortcut(QKeySequence::Find, this);
    connect(find, &QShortcut::activated, this, [this] {
        if (!search->isVisible() && currentPage())
            currentPage()->setOptionsVisible(false);
        search->setFocus();
        search->selectAll();
    });
    stack = new QStackedWidget;
    root->addWidget(stack, 1);
    resize(QSize(1340, 850).boundedTo(screen()->availableGeometry().size() - QSize(48, 80)));
    applyTheme(false);
    openPage(firstPage);
}
DemoPage* MainWindow::currentPage() const { return static_cast<DemoPage*>(stack->currentWidget()); }
void      MainWindow::openPage(const QString& id) {
    for (const auto& e : entries) {
        if (id != e.id)
            continue;
        auto*& page = pages[id];
        if (!page) {
            page = makePage(id, seed);
            page->initialize(QString::fromUtf8(e.label), e.source);
            page->setDark(dark);
            stack->addWidget(page);
            connect(page->settings, &QPushButton::toggled, this, &MainWindow::updateNavigation);
        }
        search->clear();
        navigation->setCurrentItem(items.value(id));
        stack->setCurrentWidget(page);
        setWindowTitle(QString::fromUtf8(e.label) + " · ProGraphics");
        updateNavigation();
        navigation->scrollToItem(items.value(id));
        return;
    }
}
void MainWindow::resizeEvent(QResizeEvent* e) {
    QMainWindow::resizeEvent(e);
    updateNavigation();
}
void MainWindow::updateNavigation() {
    // 小屏优先显示场景名称，打开右侧参数时才收起文字。
    const bool           compact = width() < 1080 && currentPage() && currentPage()->settings->isChecked();
    sidebar->setFixedWidth(compact ? 74 : 216);
    const auto mode = compact ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon;
    brand->setToolButtonStyle(mode);
    theme->setToolButtonStyle(mode);
    brand->setText("ProGraphics");
    theme->setText(dark ? "切换浅色" : "切换深色");
    search->setVisible(!compact);
    const auto  query = compact ? QString() : search->text().trimmed();
    int         group = -1, matches = 0;
    QList<bool> visibleGroups(headings.size(), false);
    for (const auto& e : entries) {
        if (e.section)
            ++group;
        auto*      item  = items.value(e.id);
        const auto label = QString::fromUtf8(e.label);
        item->setText(compact ? QString() : label);
        const bool visible = label.contains(query, Qt::CaseInsensitive) ||
                             QString::fromUtf8(e.keywords).contains(query, Qt::CaseInsensitive) ||
                             QString(e.id).contains(query, Qt::CaseInsensitive);
        if (visible) {
            ++matches;
            if (!compact)
                visibleGroups[group] = true;
        }
        item->setHidden(!visible);
    }
    for (int i = 0; i < headings.size(); ++i)
        headings[i]->setHidden(!visibleGroups[i]);
    emptySearch->setHidden(matches != 0);
}

void MainWindow::applyTheme(bool night) {
    dark = night;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    QGuiApplication::styleHints()->setColorScheme(night ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
#else
    // 旧版 Qt 没有颜色方案切换接口。保留控件的默认样式，只切换调色板。
    QPalette pal = qApp->style()->standardPalette();
    if (night) {
        for (auto role : {QPalette::Window, QPalette::Button, QPalette::ToolTipBase})
            pal.setColor(role, QColor("#202832"));
        pal.setColor(QPalette::Base, QColor("#151c25"));
        pal.setColor(QPalette::AlternateBase, QColor("#263344"));
        for (auto role : {QPalette::WindowText, QPalette::ButtonText, QPalette::Text, QPalette::ToolTipText}) {
            pal.setColor(role, QColor("#e6ebf5"));
            pal.setColor(QPalette::Disabled, role, QColor("#93a1b5"));
        }
    }
    qApp->setPalette(pal);
#endif
    const QColor muted = night ? QColor("#b1bfce") : QColor("#526984");
    for (const auto& e : entries)
        items.value(e.id)->setIcon(symbol(e.icon, muted));
    theme->setIcon(symbol(night ? Symbol::Day : Symbol::Night, muted));
    theme->setToolTip(night ? "切换浅色主题" : "切换深色主题");
    theme->setAccessibleName(theme->toolTip());
    for (auto* page : pages)
        page->setDark(night);
    updateNavigation();
}

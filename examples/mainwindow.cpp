#include "mainwindow.h"
#include <QApplication>
#include <QButtonGroup>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QResizeEvent>
#include <QScreen>
#include <QShortcut>
#include <QStackedWidget>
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
QIcon symbol(Symbol s, QColor ink) {
    const bool logo = s == Symbol::Brand;
    const int  n    = logo ? 32 : 20;
    QPixmap    pix(n * 3, n * 3);
    pix.setDevicePixelRatio(3);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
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
    sidebar->setObjectName("sidebar");
    root->addWidget(sidebar);
    auto* rail = new QVBoxLayout(sidebar);
    rail->setContentsMargins(12, 13, 12, 12);
    rail->setSpacing(8);
    brand = new QPushButton(windowIcon(), "ProGraphics");
    brand->setIconSize({32, 32});
    brand->setObjectName("brand");
    brand->setFocusPolicy(Qt::NoFocus);
    brand->setToolTip("ProGraphics · 返回实时滚动");
    connect(brand, &QPushButton::clicked, this, [this] { openPage("stream"); });
    rail->addWidget(brand);
    search = new QLineEdit;
    search->setObjectName("filter");
    search->setClearButtonEnabled(true);
    search->setAccessibleName("搜索示例");
    search->setPlaceholderText("搜索示例");
    search->setToolTip("搜索示例 (Ctrl+F)");
    rail->addWidget(search);
    auto* scroll = new QScrollArea;
    scroll->setObjectName("navigation");
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* menu = new QWidget;
    menu->setObjectName("navItems");
    auto* nav = new QVBoxLayout(menu);
    nav->setContentsMargins(0, 0, 0, 0);
    nav->setSpacing(3);
    auto* group = new QButtonGroup(menu);
    for (const auto& e : entries) {
        if (e.section) {
            auto* label = new QLabel(QString::fromUtf8(e.section));
            label->setObjectName("category");
            nav->addWidget(label);
            headings.append(label);
        }
        auto* item = new QPushButton;
        item->setProperty("nav", true);
        item->setObjectName("nav_" + QString(e.id));
        item->setAccessibleName(QString::fromUtf8(e.label));
        item->setToolTip(item->accessibleName());
        item->setIconSize({19, 19});
        item->setCheckable(true);
        item->setCursor(Qt::PointingHandCursor);
        group->addButton(item);
        buttons.insert(e.id, item);
        nav->addWidget(item);
        connect(item, &QPushButton::clicked, this, [this, id = e.id] { openPage(id); });
    }
    auto* none = new QLabel("没有匹配的示例");
    none->setObjectName("emptySearch");
    none->setWordWrap(true);
    nav->addWidget(none);
    nav->addStretch();
    scroll->setWidget(menu);
    rail->addWidget(scroll, 1);
    theme = new QPushButton;
    theme->setObjectName("switchTheme");
    theme->setIconSize({19, 19});
    rail->addWidget(theme);
    connect(theme, &QPushButton::clicked, this, [this] { applyTheme(!dark); });
    connect(search, &QLineEdit::textChanged, this, [this] { updateNavigation(); });
    connect(search, &QLineEdit::returnPressed, this, [this] {
        for (const auto& e : entries)
            if (!buttons.value(e.id)->isHidden()) {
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
            page->title->setText(QString::fromUtf8(e.label));
            page->setSource(e.source);
            page->setDark(dark);
            stack->addWidget(page);
            connect(page->settings, &QPushButton::toggled, this, &MainWindow::updateNavigation);
        }
        search->clear();
        buttons.value(id)->setChecked(true);
        stack->setCurrentWidget(page);
        setWindowTitle(page->title->text() + " · ProGraphics");
        updateNavigation();
        return;
    }
}
void MainWindow::resizeEvent(QResizeEvent* e) {
    QMainWindow::resizeEvent(e);
    updateNavigation();
}
void MainWindow::updateNavigation() {
    // 小屏优先显示场景名称，打开右侧参数时才收起文字。
    const bool compact = width() < 1080 && currentPage() && currentPage()->settings->isChecked();
    sidebar->setFixedWidth(compact ? 74 : 216);
    brand->setText(compact ? "" : "  ProGraphics");
    theme->setText(compact ? "" : dark ? "  切换浅色" : "  切换深色");
    search->setVisible(!compact);
    const auto  query = compact ? QString() : search->text().trimmed();
    int         group = -1, matches = 0;
    QList<bool> visibleGroups(headings.size(), false);
    for (const auto& e : entries) {
        if (e.section)
            ++group;
        auto* button = buttons.value(e.id);
        button->setText(compact ? "" : "  " + button->accessibleName());
        const bool visible = button->accessibleName().contains(query, Qt::CaseInsensitive) ||
                             QString::fromUtf8(e.keywords).contains(query, Qt::CaseInsensitive) ||
                             QString(e.id).contains(query, Qt::CaseInsensitive);
        if (visible) {
            ++matches;
            if (!compact)
                visibleGroups[group] = true;
        }
        button->setVisible(visible);
    }
    for (int i = 0; i < headings.size(); ++i)
        headings[i]->setVisible(visibleGroups[i]);
    sidebar->findChild<QLabel*>("emptySearch")->setVisible(!matches);
}

void MainWindow::applyTheme(bool night) {
    dark            = night;
    const QColor bg = night ? "#101824" : "#f3f6fb", sheet = night ? "#182334" : "#ffffff",
                 ink = night ? "#e6ebf5" : "#172844", muted = night ? "#a2b3c8" : "#536982",
                 line = night ? "#334359" : "#dce4ee", accent = night ? "#8db9ff" : "#205ad3",
                 selected = night ? "#203e63" : "#e8f0ff", hover = night ? "#26374d" : "#f2f6fa";
    QPalette pal;
    for (auto role : {QPalette::Window, QPalette::Button, QPalette::Base, QPalette::ToolTipBase})
        pal.setColor(role, sheet);
    for (auto role : {QPalette::WindowText, QPalette::ButtonText, QPalette::Text, QPalette::ToolTipText}) {
        pal.setColor(role, ink);
        pal.setColor(QPalette::Disabled, role, night ? QColor("#788aa3") : QColor("#93a1b5"));
    }
    pal.setColor(QPalette::AlternateBase, bg);
    pal.setColor(QPalette::PlaceholderText, muted);
    pal.setColor(QPalette::Highlight, QColor("#2862de"));
    pal.setColor(QPalette::HighlightedText, Qt::white);
    qApp->setPalette(pal);
    const auto css = QString::fromLatin1(R"(
        QWidget#workspace {background:%1}
        QWidget#sidebar {background:%2; border-right:1px solid %3}
        QWidget#navItems, QScrollArea#navigation, QWidget#properties {background:%2}
        QFrame#chartCard, QFrame#codePanel, QScrollArea#inspector {background:%2; border:1px solid %3; border-radius:10px}
        QLabel#pageTitle {font-size:22px;font-weight:600;color:%4}
        QLabel#section {font-size:14px;font-weight:600;padding-top:4px;padding-bottom:5px;border-bottom:1px solid %3}
        QLabel#category {color:%5;font-size:12px;font-weight:600;padding:14px 0 4px 12px}
        QLabel#tip,QLabel#emptySearch {color:%5;font-size:12px;padding:2px}
        QLabel#metricName {color:%5;font-size:12px}
        QLabel#metricValue {font-weight:600;font-size:17px;color:%4}
        QFrame#metrics {background:%1;border-radius:7px}
        QLabel#stressPlan {background:%1;color:%4;border-radius:8px;padding:12px;font-size:16px}
        QPushButton,QComboBox,QAbstractSpinBox,QLineEdit {border:1px solid %3;border-radius:6px;
            padding:4px 10px; min-height:22px; background:%2}
        QComboBox,QAbstractSpinBox {padding-right:18px}
        QLineEdit#filter {background:%1; min-height:24px}
        QPushButton:hover,QComboBox:hover {background:%8;border-color:%5}
        QPushButton:checked {background:%7;color:%6;border-color:%7}
        QPushButton[primary="true"] {background:#2862de;color:white;border-color:#2862de}
        QPushButton[primary="true"]:hover {background:#184aba}
        QPushButton:disabled {color:#8292ab;background:%1;border-color:%3}
        QPushButton[nav="true"],QPushButton#switchTheme,QPushButton#brand {
            text-align:left;padding:7px 12px;border:1px solid transparent;background:transparent;color:%4}
        QPushButton#brand {font-size:18px;font-weight:600;padding:5px 8px}
        QPushButton[nav="true"]:hover,QPushButton#switchTheme:hover {background:%8}
        QPushButton[nav="true"]:checked {background:%7;color:%6;font-weight:600}
        QPushButton:focus,QPushButton[nav="true"]:focus,QLineEdit:focus,QComboBox:focus,QAbstractSpinBox:focus {border-color:%6}
        QCheckBox {spacing:6px;min-height:23px}
        QGroupBox {border:1px solid %3;border-radius:6px;margin-top:10px;padding-top:8px}
        QGroupBox::title {subcontrol-origin:margin;left:7px;padding:0 4px}
        QTabWidget::pane {border:0;border-top:1px solid %3}
        QTabBar::tab {background:%2;color:%5;padding:7px 12px;border-bottom:2px solid transparent}
        QTabBar::tab:selected {color:%6;border-bottom-color:%6}
        QTableWidget {border:1px solid %3;gridline-color:%3}
        QHeaderView::section {background:%1;color:%5;padding:5px;border:0;border-right:1px solid %3}
        QPlainTextEdit {background:%1;border:0px;padding:5px}
        QScrollBar:vertical {width:8px;background:transparent}
        QScrollBar::handle:vertical {background:%3;border-radius:4px;min-height:20px}
        QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical {height:0}
    )")
                         .arg(bg.name(),
                              sheet.name(),
                              line.name(),
                              ink.name(),
                              muted.name(),
                              accent.name(),
                              selected.name(),
                              hover.name());
    setStyleSheet(css);
    for (const auto& e : entries) {
        auto* b    = buttons.value(e.id);
        auto  icon = symbol(e.icon, muted);
        icon.addPixmap(symbol(e.icon, accent).pixmap(38), QIcon::Normal, QIcon::On);
        b->setIcon(icon);
    }
    theme->setIcon(symbol(night ? Symbol::Day : Symbol::Night, muted));
    theme->setToolTip(night ? "切换浅色主题" : "切换深色主题");
    theme->setAccessibleName(theme->toolTip());
    for (auto* page : pages)
        page->setDark(night);
    updateNavigation();
}

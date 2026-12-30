#include "demo_page.h"
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QFile>
#include <QFontDatabase>
#include <QPlainTextEdit>
#include <QTimer>
#include "chart_export_dialog.h"
#include "prographics/charts/base/gl_widget.h"

DemoPage::DemoPage(QWidget* parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(22, 17, 22, 12);
    outer->setSpacing(12);
    auto* header = new QHBoxLayout;
    title        = new QLabel;
    title->setObjectName("pageTitle");
    header->addWidget(title);
    header->addStretch();
    auto* source = new QPushButton(QStringLiteral("查看源码"));
    source->setCheckable(true);
    source->setObjectName("showSource");
    header->addWidget(source);
    settings = new QPushButton(QStringLiteral("参数设置"));
    settings->setObjectName("showOptions");
    settings->setCheckable(true);
    auto* actions  = new QWidget;
    auto* controls = new QHBoxLayout(actions);
    controls->setContentsMargins(0, 0, 0, 0);
    controls->addWidget(settings);
    exports = new QHBoxLayout;
    controls->addLayout(exports);
    header->addWidget(actions);
    outer->addLayout(header);

    preview    = new QWidget;
    auto* body = new QHBoxLayout(preview);
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(14);
    auto* card = new QFrame;
    card->setObjectName("chartCard");
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(10);
    tools = new QHBoxLayout;
    tools->setSpacing(10);
    layout->addLayout(tools);
    canvas = new QVBoxLayout;
    canvas->setSpacing(8);
    layout->addLayout(canvas, 1);
    body->addWidget(card, 1);
    auto* inspector = new QScrollArea;
    inspector->setObjectName("inspector");
    inspector->setFrameShape(QFrame::NoFrame);
    inspector->setWidgetResizable(true);
    inspector->setFixedWidth(282);
    inspector->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* side = new QWidget;
    side->setObjectName("properties");
    options = new QVBoxLayout(side);
    options->setContentsMargins(15, 13, 15, 16);
    options->setSpacing(11);
    options->setAlignment(Qt::AlignTop);
    inspector->setWidget(side);
    body->addWidget(inspector);
    outer->addWidget(preview, 1);
    inspector->hide();
    connect(settings, &QPushButton::toggled, inspector, &QWidget::setVisible);

    auto* code = new QFrame;
    code->setObjectName("codePanel");
    auto* sourceLayout = new QVBoxLayout(code);
    auto* bar          = new QHBoxLayout;
    auto* path         = new QComboBox;
    path->setObjectName("sourcePath");
    auto* copy = new QPushButton(QStringLiteral("复制源码"));
    bar->addWidget(path);
    bar->addStretch();
    bar->addWidget(copy);
    sourceLayout->addLayout(bar);
    auto* text = new QPlainTextEdit;
    text->setObjectName("sourceText");
    text->setReadOnly(true);
    text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    text->setLineWrapMode(QPlainTextEdit::NoWrap);
    text->setMinimumHeight(75);
    sourceLayout->addWidget(text, 1);
    code->hide();
    outer->addWidget(code, 1);
    const auto loadSource = [=] {
        QFile      file(":/" + path->currentText());
        const bool ok = file.open(QIODevice::ReadOnly);
        copy->setEnabled(ok);
        text->setPlainText(ok ? QString::fromUtf8(file.readAll()) : file.errorString());
    };
    connect(path, &QComboBox::activated, this, loadSource);
    connect(source, &QPushButton::toggled, this, [=, this](bool open) {
        if (open && text->document()->isEmpty())
            loadSource();
        source->setText(open ? "返回图表" : "查看源码");
        actions->setVisible(!open);
        preview->setVisible(!open);
        tip->setVisible(!open);
        code->setVisible(open);
        emit activeChanged(isDemoActive());
    });
    connect(copy, &QPushButton::clicked, this, [=] {
        QApplication::clipboard()->setText(text->toPlainText());
        copy->setText(QStringLiteral("已复制"));
        QTimer::singleShot(1200, copy, [copy] { copy->setText(QStringLiteral("复制源码")); });
    });
    tip = new QLabel;
    tip->setObjectName("tip");
    tip->setWordWrap(true);
    tip->setTextFormat(Qt::PlainText);
    outer->addWidget(tip);
}
void DemoPage::setSource(const QString& file) {
    auto* path = findChild<QComboBox*>("sourcePath");
    path->addItem("examples/" + file);
    if (file == "panel_page.cpp")
        path->addItem("examples/panel_data.h");
    if (file == "phase_demo.cpp")
        path->addItem("examples/phase_demo.h");
    if (file == "line_chart_demo.cpp" || file == "panel_page.cpp")
        path->addItem("examples/line_chart_demo.h");
    path->addItem("examples/demo_page.cpp");
    path->addItem("examples/demo_page.h");
}
void DemoPage::section(const QString& name) {
    auto* heading = new QLabel(name);
    heading->setObjectName("section");
    options->addWidget(heading);
}
void DemoPage::field(const QString& name, QWidget* input) {
    auto* row   = new QHBoxLayout;
    auto* label = new QLabel(name);
    label->setBuddy(input);
    input->setAccessibleName(name);
    row->addWidget(label);
    row->addWidget(input, 1);
    options->addLayout(row);
}
QPushButton* DemoPage::report(ProGraphics::BaseGLWidget* chart, const QString& name) {
    auto* button = chartExportButton(chart, name);
    button->setProperty("primary", true);
    exports->addWidget(button);
    return button;
}
void DemoPage::setOptionsVisible(bool visible) { settings->setChecked(visible); }
bool DemoPage::isDemoActive() const { return isVisible() && !preview->isHidden(); }
void DemoPage::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    emit activeChanged(isDemoActive());
}
void DemoPage::hideEvent(QHideEvent* event) {
    emit activeChanged(false);
    QWidget::hideEvent(event);
}
void DemoPage::setDark(bool dark) {
    const auto theme = dark ? ProGraphics::ChartTheme::dark() : ProGraphics::ChartTheme::light();
    for (auto* chart : findChildren<ProGraphics::BaseGLWidget*>())
        chart->setTheme(theme);
}

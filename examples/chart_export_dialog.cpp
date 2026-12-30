#include "chart_export_dialog.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include "prographics/charts/base/gl_widget.h"
#include "prographics/charts/chart_export.h"
#include "prographics/charts/line/line_chart.h"
#ifdef PROGRAPHICS_EXAMPLE_PRINT
#include <QPrintPreviewDialog>
#include <QPrinter>
#include "chart_print_page.h"
#endif

namespace {
using namespace ProGraphics;
void chooseExport(BaseGLWidget* chart) {
    QDialog dialog(chart->window());
    dialog.setWindowTitle(QStringLiteral("图表报告"));
    dialog.setMinimumWidth(430);
    auto* form  = new QFormLayout(&dialog);
    auto* title = new QLineEdit;
    title->setPlaceholderText(QStringLiteral("留空时不显示标题"));
    form->addRow(QStringLiteral("标题"), title);
    auto* type = new QComboBox;
    type->addItems({"PNG", "PDF"});
    if (ChartExport::supportsSvg())
        type->addItem("SVG");
    form->addRow(QStringLiteral("格式"), type);
    auto* dimensions = new QHBoxLayout;
    auto* width      = new QSpinBox;
    auto* height     = new QSpinBox;
    for (auto* field : {width, height}) {
        field->setRange(100, 16384);
        field->setSuffix(" px");
        dimensions->addWidget(field);
    }
    width->setAccessibleName(QStringLiteral("输出宽度"));
    height->setAccessibleName(QStringLiteral("输出高度"));
    width->setValue(2400);
    height->setValue(1350);
    form->addRow(QStringLiteral("宽 × 高"), dimensions);
    auto* dpi = new QSpinBox;
    dpi->setRange(36, 1200);
    dpi->setValue(192);
    form->addRow("DPI", dpi);
    auto* physical = new QLabel;
    form->addRow(QStringLiteral("纸面尺寸"), physical);
    const auto updateSize = [=] {
        physical->setText(QStringLiteral("%1 × %2 mm")
                              .arg(width->value() * 25.4 / dpi->value(), 0, 'f', 1)
                              .arg(height->value() * 25.4 / dpi->value(), 0, 'f', 1));
    };
    updateSize();
    for (auto* field : {width, height, dpi})
        QObject::connect(field, &QSpinBox::valueChanged, &dialog, updateSize);
    auto* transparent = new QCheckBox(QStringLiteral("透明背景"));
    auto* legend      = new QCheckBox(QStringLiteral("图例"));
    auto* annotations = new QCheckBox(QStringLiteral("标注和参考线"));
    auto* cursors     = new QCheckBox(QStringLiteral("游标"));
    cursors->setVisible(qobject_cast<LineChart*>(chart) != nullptr);
    auto* layers = new QHBoxLayout;
    for (auto* check : {transparent, legend, annotations, cursors}) {
        layers->addWidget(check);
        check->setChecked(check != transparent);
    }
    form->addRow(layers);
    const auto options = [=] {
        ChartExportOptions o;
        o.pixelSize          = {width->value(), height->value()};
        o.dpi                = dpi->value();
        o.title              = title->text();
        o.transparent        = transparent->isChecked();
        o.includeLegend      = legend->isChecked();
        o.includeAnnotations = annotations->isChecked();
        o.includeCursors     = cursors->isChecked();
        return o;
    };
    auto* buttons = new QDialogButtonBox;
    form->addRow(buttons);
    auto* save   = buttons->addButton(QStringLiteral("另存为…"), QDialogButtonBox::AcceptRole);
    auto* cancel = buttons->addButton(QStringLiteral("关闭"), QDialogButtonBox::RejectRole);
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    QObject::connect(save, &QPushButton::clicked, &dialog, [&] {
        const auto  ext = type->currentText().toLower();
        QFileDialog picker(&dialog, QStringLiteral("导出图表"));
        picker.setAcceptMode(QFileDialog::AcceptSave);
        picker.setDefaultSuffix(ext);
        picker.setNameFilter(QStringLiteral("%1 (*.%2)").arg(type->currentText(), ext));
        picker.selectFile("chart." + ext);
        if (!picker.exec() || picker.selectedFiles().isEmpty())
            return;
        const auto result = ChartExport::save(*chart, picker.selectedFiles().first(), options());
        if (!result.ok())
            QMessageBox::warning(&dialog, QStringLiteral("导出失败"), result.error);
        else
            dialog.accept();
    });
#ifdef PROGRAPHICS_EXAMPLE_PRINT
    auto* preview = buttons->addButton(QStringLiteral("打印预览…"), QDialogButtonBox::ActionRole);
    QObject::connect(preview, &QPushButton::clicked, &dialog, [&] {
        const auto           o = options();
        Demo::ChartPrintPage snapshot;
        const auto           report = snapshot.capture(*chart, o);
        if (!report.ok()) {
            QMessageBox::warning(&dialog, QStringLiteral("预览失败"), report.error);
            return;
        }
        QPrinter printer(QPrinter::HighResolution);
        printer.setPageOrientation(o.pixelSize.width() > o.pixelSize.height() ? QPageLayout::Landscape
                                                                              : QPageLayout::Portrait);
        QPrintPreviewDialog page(&printer, &dialog);
        QObject::connect(&page, &QPrintPreviewDialog::paintRequested, &page, [&](QPrinter* target) {
            QPainter p(target);
            snapshot.paint(p, target->pageRect(QPrinter::DevicePixel).size());
        });
        page.exec();
    });
#endif
    dialog.exec();
}
} // namespace
QPushButton* chartExportButton(ProGraphics::BaseGLWidget* chart, const QString& label) {
    auto* button = new QPushButton(label);
    QObject::connect(button, &QPushButton::clicked, chart, [chart] { chooseExport(chart); });
    return button;
}

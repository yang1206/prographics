#include <QCommandLineParser>
#include <QTextStream>
#include <QTimer>
#include "gallery_application.h"
#include "line_chart_acceptance.h"
#include "mainwindow.h"
#include "stress_test_dialog.h"

namespace {
int usageError(const QString& message) {
    QTextStream(stderr) << message << "  请使用 --help 查看参数。" << Qt::endl;
    return 2;
}

int runStress(const QCommandLineParser& parser) {
    const QStringList presets{"daily", "dense", "steady", "range"};
    const int         index    = presets.indexOf(parser.value("stress-preset"));
    bool              warmupOk = false, durationOk = false;
    const int         warmup   = parser.value("stress-warmup").toInt(&warmupOk);
    const int         duration = parser.value("stress-duration").toInt(&durationOk);
    const auto        path     = parser.value("stress-auto");
    if (path.trimmed().isEmpty() || index < 0 || !warmupOk || !durationOk || warmup < 1 || warmup > 60 ||
        duration < 1 || duration > 3600)
        return usageError("压测参数或 CSV 路径无效。");

    StressTestDialog window;
    QObject::connect(&window, &StressTestDialog::testFinished, &window, [&window, path](bool completed) {
        // 中途停止且已经开始计时，仍保留部分报告，但通过退出码标明测试未完成。
        const bool saved = window.saveReport(path);
        if (saved)
            QTextStream(stdout) << "压力测试报告已保存  " << path << Qt::endl;
        else
            QTextStream(stderr) << "未生成有效报告，请检查压测状态及输出路径。" << Qt::endl;
        QApplication::exit(completed && saved ? 0 : 2);
    });
    window.show();
    QTimer::singleShot(0, &window, [&] { window.startTest(warmup, duration, index, parser.isSet("stress-adaptive")); });
    return QApplication::exec();
}
} // namespace

int main(int argc, char* argv[]) {
    ProGraphics::Demo::prepareGraphics();
    QApplication       app(argc, argv);
    QCommandLineParser parser;
    parser.setApplicationDescription(
        "ProGraphics 界面验收和自动压力测试。请选择一种模式，需要可用的 OpenGL 图形环境。");
    parser.addHelpOption();
    parser.addOption({"line-auto", "运行图表交互与性能验收，写入 JSON 和截图。", "JSON路径"});
    parser.addOption({"stress-auto", "完成预热和计时后保存压测报告。", "CSV路径"});
    parser.addOption({"stress-preset", "压测预设 daily、dense、steady 或 range。", "预设", "daily"});
    parser.addOption({"stress-warmup", "预热秒数，范围 1～60。", "秒数", "10"});
    parser.addOption({"stress-duration", "计时秒数，范围 1～3600。", "秒数", "60"});
    parser.addOption({"stress-adaptive", "压测时开启 PRPS 自适应布局。"});
    if (!parser.parse(app.arguments()))
        return usageError(parser.errorText());
    if (parser.isSet("help") || app.arguments().size() == 1) {
        QTextStream(stdout) << parser.helpText();
        return 0;
    }
    if (!parser.positionalArguments().isEmpty() ||
        parser.values("line-auto").size() + parser.values("stress-auto").size() != 1)
        return usageError("请指定一次 --line-auto 或 --stress-auto。");

    app.setQuitOnLastWindowClosed(false);
    QObject::connect(&app, &QApplication::lastWindowClosed, &app, [] { QApplication::exit(2); });
    if (parser.isSet("stress-auto"))
        return runStress(parser);
    if (parser.optionNames().size() != 1 || parser.value("line-auto").trimmed().isEmpty())
        return usageError("界面验收只接受 --line-auto 和 JSON 路径。");

    ProGraphics::Demo::applyGalleryStyle(app);
    MainWindow window("line", 0x5eed1234u);
    window.show();
    startLineChartAcceptance(&window, parser.value("line-auto"));
    return app.exec();
}

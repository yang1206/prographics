# 图表报告输出

`ChartExport` 支持 `LineChart`、`PRPDChart` 和 `PRPSChart`。在示例的图表页点击右上角的“导出”。双图页面可按图表分别导出，离线快照导出当前页签。打开导出窗口后，设置标题、宽高、DPI 和图层。所有文件均在本机生成。

## 保存与嵌入

```cpp
#include <prographics/charts/chart_export.h>
#include <prographics/charts/line/line_chart.h>
#include <QDebug>

void saveReport(const ProGraphics::LineChart& chart, const QString& path) {
    ProGraphics::ChartExportOptions options;
    options.title = QStringLiteral("通道测量记录");
    options.pixelSize = {3508, 2480};
    options.dpi = 300;
    const auto result = ProGraphics::ChartExport::save(chart, path, options);
    if (!result.ok())
        qWarning() << result.error;
}
```

- `save` 按文件扩展名选择 PNG、PDF 或 SVG。使用 `QSaveFile` 写入，绘制或写出失败时不覆盖已有文件。
- `toImage(chart, image, options)` 输出 `QImage`。仅成功时替换原图，包含 DPI 元数据。
- `paint(chart, painter, target, options)` 在活动的 `QPainter` 逻辑矩形内等比居中，适合拼版、打印或自定义页眉页脚。调用结束恢复画笔状态。绘制失败时可能已有部分内容写到画布，应放弃该页。
- `result.pixels` 表示请求的报告尺寸。`result.rasterPixels` 给出位图图层的最大宽高，纯矢量时为空。PNG 和 `toImage` 返回整张图像的分辨率。

## 尺寸和排版

默认输出 2400 × 1350 像素、192 DPI。纸面毫米数等于像素数乘 25.4 再除以 DPI。3508 × 2480 像素配 300 DPI 约为横向 A4。PDF 的页面大小由 Qt 按印刷点取整。单独增大 DPI 会缩小排版空间。希望保持纸面大小并提高精度时，请按相同比例增加宽、高和 DPI。

- 宽高各不超过 16384 像素，总像素数不超过 6400 万。DPI 为 36 至 1200，换算为 96 DPI 排版尺寸后至少为 160 × 100。显卡能力、图例、读数和子图数量还会限制可用尺寸。
- 标题留空时不占空间，超长时省略末尾。使用当前主题、量程、可见序列、坐标配置和 PRPS 视角。折线图按输出宽度重排图例和读数。PRPD 和 PRPS 沿用图表的自适应布局开关。
- `transparent` 省去画布底色，保留带底色的标注、图例面板和三维网格面。预览器和打印机可能把透明页面显示为白色。打印浅色纸张建议使用浅色主题。
- `includeLegend`、`includeAnnotations`、`includeCursors` 默认开启，可关闭图例、标注和参考线、双游标与多子图时间游标。测量行沿用坐标格式，仅为单位明确的时间差计算频率。临时提示框、拖拽框和选区不进入报告。

## 矢量和位图

| 内容 | PDF / SVG 输出 |
| --- | --- |
| 普通折线图 | 坐标、网格、文字、图例、标注、游标和曲线保留矢量。SVG 阅读器需要有相应的中文字体 |
| 高密度折线图 | 自动模式按绘图区分别统计可见点和边界相邻点。超过 `vectorPointLimit`（默认 50000）时，仅曲线层按绘图区像素尺寸生成位图。已启用 `PixelExtrema` 的曲线按输出分辨率保留极值 |
| PRPD / PRPS | 在独立 OpenGL 缓冲区重绘实时或静态场景，图形层宽度为请求宽度，高度扣除标题。坐标文字、标题和计数图例单独绘制 |

`lineMode` 可设为 `ChartExportOptions::LineMode::Vector` 强制逐点输出，或 `Raster` 强制曲线层使用位图。逐点输出大型数据会增加导出耗时、文件体积和阅读器负担。

## 打印和部署

示例使用 [ChartPrintPage](../examples/chart_print_page.h) 记录一次 `QPicture`，在预览、切换纸张方向和打印时重复回放同一帧。打印布局按所选打印机的可打印区域缩放。项目本身也可调用 `ChartExport::paint` 将图放在指定区域。

导出需在图表所属 GUI 线程同步调用。折线图不依赖已显示的窗口。PRPD / PRPS 需要原生 OpenGL 4.1，透明输出会多绘制一次场景。导出不调整原窗口、视图或播放参数。大图会占用 GUI 线程时间和额外内存，请勿在实时采样回调或每次刷新时调用。

PNG、PDF 和画笔接口使用已有的 Qt 模块。CMake 默认查找匹配版本的 Qt SVG，可用 `-DPROGRAPHICS_ENABLE_SVG=OFF` 关闭。通过 `ChartExport::supportsSvg()` 查询实际支持情况。启用时应随应用部署 Qt SVG 动态库。示例的打印预览还需要 Qt PrintSupport。升级本批库时请同步重新编译使用该库的应用。

## 回归检查

启用 `PROGRAPHICS_BUILD_TESTS` 后运行 `ctest --test-dir build -C Release -R ProGraphics.ChartExport --output-on-failure`。另启用 `PROGRAPHICS_TEST_OPENGL` 可检查原生上下文中的 PRPD、PRPS、透明背景和上下文恢复。测试默认在自动清理的临时目录写文件。直接运行 `ProGraphicsChartExportTests --preview` 或 `--gl --preview` 会保留生成的报告供人工核对。

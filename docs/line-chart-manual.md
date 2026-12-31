# LineChart 使用说明

`ProGraphics::LineChart` 用于显示一条或多条折线，支持等间隔和非等间隔 X、独立的 X/Y 可视范围、平移、缩放、悬浮读数及双游标。

[报告输出](chart-export.md) 支持按目标尺寸排版、保留矢量曲线和导出双游标测量结果。

## 创建图表

```cpp
#include <prographics/charts/line/line_chart.h>

auto* chart = new ProGraphics::LineChart(parent);
layout->addWidget(chart);
chart->setAxisName('x', "时间", "μs");
chart->setAxisName('y', "幅值", "mV");
```

图表随绘图区宽高独立拉伸。轴、网格、背景和文字样式可使用继承自 `Coordinate2D` 的相应设置方法。

四边留白随刻度、标题和字体自动调整，无需按窗口尺寸设置边距。刻度和标题放在绘图区之外；空间不足时自动减少刻度或暂时隐藏放不下的文字。

刻度自动选择规整间隔，网格与刻度位置一致。同一轴统一小数位数；整数量级显示整数，小量级使用必要的小数位，极大或极小量级使用科学记数法。

## 提交多条序列

等间隔 X 由 `xStart + index * xStep` 确定：

```cpp
ProGraphics::LineChart::Series a;
a.id = "A";
a.color = QColor("#59d8ff");
a.xStart = 0;
a.xStep = 0.01;
a.y = {0, 0.2, 1.8, -0.1, 0};

ProGraphics::LineChart::Series b;
b.id = "B";
b.color = QColor("#f4c95d");
b.x = {0, 0.015, 0.04, 0.1};
b.y = {1, 1.3, 0.8, 1};

if (!chart->setSeries({a, b})) {
    // 检查数据格式，原有快照仍然保留。
}
```

`setSeries()` 一次替换全部序列，两种 X 格式可以混用。`x` 为空时采用等间隔格式；非空时采用显式 X，忽略 `xStart/xStep`。

- `id` 必须非空且在批次内唯一。
- 显式 X 与 Y 数量相同，X 按非递减顺序排列，允许重复 X。
- 等间隔格式的 `xStep` 必须为正。
- 所有坐标必须是有限数值。空序列和空批次合法。
- 无效批次整体返回 `false`，保留原有数据。
- 所有图表接口在 GUI 线程调用；数据可以在工作线程准备，再通过排队连接提交。

首次收到非空数据时自动适配。后续换帧保留当前视图，包括用户的平移、缩放或程序设置的范围。

每次提交保留完整原始采样数组，用于绘制与读数。需要逐帧显示所有输入帧时，可按示例在上一帧 `frameSwapped` 后提交下一帧，以显示完成通知衔接连续供数。

## 实时追加与滚动窗口

采集开始时调用一次 `setSeries()` 注册通道。后续每批只传新采样。下面的 A 通道按 0.01 的间隔递增，B 通道直接传入时间戳。两个通道各保留最近 65,536 点。

```cpp
using Chart = ProGraphics::LineChart;
Chart::Series a, b;
a.id = "A";
a.xStep = 0.01;
b.id = "B";
b.color = QColor("#f4c95d");
chart->setSeries({a, b});

// 在控件所属线程执行，每批只提交一次。SampleBatch 的字段顺序为 id、y、x。
const QVector<Chart::SampleBatch> batch{
    {"A", {0.1, 0.2, 0.4}},
    {"B", {2.0, 2.5}, {0.012, 0.019}}
};
if (!chart->appendSamples(batch, 65536)) {
    // 整批被拒绝，两个通道仍保留原数据。
}
```

- 每批可只更新部分通道。ID 必须已注册且在批内唯一。空批次和已注册通道的空采样不会触发重绘。`maxSamples` 只作用于本次有新点的通道，每次调用都要传入所需上限。0 表示持续增长，负值无效。一次提交大于上限时只保留最新部分。
- 各通道的首批非空采样确定 X 格式。之后显式 X 必须与 Y 等长，且从旧末点开始非递减，允许时间戳相同。非有限值、混用格式、超出缓冲上限或范围溢出都会拒绝整批。切换采样率、重置时间原点或改变格式时重新调用 `setSeries()`。
- 首次非空数据沿用自动适配规则。后续追加保留缩放和平移。若要跟随时间轴，可用最新 X 减去现有可视跨度，调用 `setXRange({latestX - span, latestX})`。多子图使用 `setPanelRange()` 和已配置的联动轴。暂停供数只需停止追加，恢复时继续传下一批。视图冻结期间若继续采集，历史点仍会按上限淘汰。
- `Sample::index` 从当前窗口最早的点算起。追加时双游标随原始采样移动，点被淘汰时清除对应游标。`sampleAt()` 和 `fitToData()` 只使用窗口内的原始点，不对波形做采样简化。
- `sampleCount(id)` 查询当前点数，未知 ID 返回 0。`series()` 返回按时间排列的快照，引用有效到下一次数据或样式修改。回绕后第一次读取会整理数组，连续采集时避免每帧调用。需长期持有时请按值复制。
- 稳定窗口只写入新数据。首次绘制、扩容、窗口重排、整帧替换和 GL 上下文重建可能上传完整波形。绘制前的多次追加会合并。`dataUploadCount()` 按上传帧计数，`dataUploadBytes()` 累计写入的原始波形字节数，包含回绕接缝副本，不含网格、文字、驱动内部拷贝。详见[实时更新基准](line-stream-benchmark.md)。

## 高密度波形

默认模式 `FullResolution` 保留逐点绘制。对于长时间采集的密集波形，可显式启用 `PixelExtrema`。在每条曲线的可见样本数超过绘图区物理像素宽度乘以门槛时，按物理像素列保留首点、最低点、最高点和末点，去掉重复下标后按原始顺序连线。子图分别判断密度。

```cpp
using Mode = ProGraphics::LineChart::SamplingMode;
chart->setSamplingMode(Mode::PixelExtrema);       // 默认门槛为每列 64 个点
chart->setSamplingMode(Mode::PixelExtrema, 32);   // 可选，更早启用
const auto stats = chart->lastDrawStats();       // 上一次实际绘制的统计
chart->setSamplingMode(Mode::FullResolution);    // 恢复逐点绘制
```

- 门槛至少为 4，参数无效时返回 `false` 并保留原配置。`samplingMode()` 与 `samplingThreshold()` 可查询配置。
- 放大后密度低于或等于门槛即自动逐点绘制。极值模式保留每列的幅值范围，列内的细小振荡和半透明线段的重复叠色可能发生变化。需要观察全部细节时请放大或关闭简化。
- 原始采样和双精度坐标始终保留。悬浮、游标、量程适配和 `series()` 都使用原数据。改变显示模式不重传原始波形。环形窗口和显式 X 均可使用。
- `lastDrawStats()` 汇总当前控件各子图上一帧的可见候选点数 `visibleSamples`、实际绘制的样本数 `drawnSamples` 和额外的索引上传量 `indexUploadBytes`。候选点含边缘相邻点。原始波形的累计上传量仍由 `dataUploadBytes()` 单独统计。
- 初次建立极值索引需要额外的 CPU 和内存。视图与数据不变的重绘可复用索引。连续平移、滚动或替换数据时需要更新索引，低密度、光滑曲线可能比逐点画更慢。详见[高密度绘制实测](line-density-benchmark.md)。

## 可见性、颜色与清空

```cpp
chart->setSeriesVisible("A", false);
chart->setSeriesColor("B", QColor("#a6e39d"));
chart->clear();
```

隐藏序列不参与显示、悬浮命中和全幅适配。颜色和可见性修改作用于当前快照；连续提交新快照时，应在新 `Series` 中保留所需的颜色和可见性。`clear()` 清空数据及游标，保留可视范围。

图例默认关闭。调用 `chart->setLegendEnabled(true)` 即可点击系列名隐藏或恢复曲线。也可用 `chart->setLegendEnabled(true, {"A", "B"})` 限定参与图例的 ID，传空列表表示不列出任何项。窗口较窄时，通过图例右侧的展开按钮访问其余项目。

图例按 ID 记住选择。新快照、空批次和临时缺少某个 ID 都保留选择。只有当前快照允许显示、用户已选中且有样本的序列才绘制。`setSeriesVisible` 设置当前快照的显示许可，重新允许后沿用用户选择。`clear()` 或关闭图例会清除图例选择，缩小 ID 列表也会清除被移出项的选择。

默认样式 `Classic` 保持即时单击。可选样式 `Lightweight` 用实线和实心圆表示显示，用灰色虚线和空心圆表示隐藏。标题和计数默认关闭，宽度不足时自动让位给图例项。

```cpp
using Chart = ProGraphics::LineChart;
chart->setLegendStyle(Chart::LegendStyle::Lightweight);
chart->setLegendTitle(QStringLiteral("波形显示"));
chart->setLegendCountVisible(true);
chart->setLegendEnabled(true, {"A", "B", "C"});
// 用 setSeries() 注册序列后，按稳定 ID 选择。无需随每帧重新设置。
chart->setVisibleLegendIds({"A", "C"});
const QStringList selected = chart->visibleLegendIds();
```

- 单击等待系统双击间隔后切换，空格或回车立即切换。允许全部隐藏。双击或 Shift+Enter 独显，再次对同一项操作恢复原组合。切换独显目标时保留最初组合。
- 轻量图例按 `setLegendEnabled(true, ids)` 指定的顺序展示，重复 ID 取首次出现的位置。后到的序列和重新加入的项也按此顺序插入。仅改变顺序会保留选择和独显恢复状态，不触发显隐通知。经典图例仍按添加顺序展示。
- 读取、计数和 `legendVisibilityChanged(const QStringList&)` 均以图例选择为准，独立于快照许可和样本数。返回顺序与图例一致。每次操作使选择集合发生变化时通知一次，单纯更新波形、颜色或许可不会通知。
- 批量设置只作用于已注册的图例项，忽略重复和未知 ID，空列表清空选择。更新可选范围时，移出的项同时退出恢复列表。移除独显目标会恢复保留项的原选择。新增项默认选中，独显期间新增的项在恢复时选中。

## 范围与交互

```cpp
chart->setViewRange({0, 20}, {-5, 5});
chart->setXRange({2, 8});
chart->setYRange({-1, 1});
chart->fitToData();                  // 显示所有可见序列
chart->fitToData(Qt::Horizontal);    // 仅适配 X
chart->setInteractionAxes(Qt::Horizontal); // 默认仅操作 X
```

范围要求 `max > min` 且端点、跨度均有限，无效设置返回 `false`。`viewRangeChanged` 通知可视范围变化。`mapToChart()` / `mapFromChart()` 在控件逻辑坐标与数据坐标之间转换，`plotRect()` 返回逻辑像素绘图区。

| 操作 | 行为 |
| --- | --- |
| 滚轮 | 以鼠标所在数据位置为锚点缩放 |
| 左键拖动 | 平移当前作用轴 |
| Shift + 滚轮 / 左键拖动 | 只改变 X |
| Ctrl + 滚轮 / 左键拖动 | 只改变 Y |
| 双击绘图区 / Home | 恢复所有可见数据的全幅 |
| Alt + 左键点击或拖动 | 放置或移动游标 A，需启用双游标 |
| Alt + 右键点击或拖动 | 放置或移动游标 B，需启用双游标 |
| Esc | 取消进行中的框选，否则清除游标并结束当前拖动 |
| 系统撤销 / 重做快捷键 | 回退或重做本图的视图操作 |

默认操作双轴。`setInteractionAxes()` 可以选择双轴、仅 X 或仅 Y；Shift/Ctrl 临时覆盖该设置。绘图区外的滚轮交由外层控件处理。

调用 `setBoxZoomEnabled(true)` 后，左键拖动改为框选放大。`setCrosshairEnabled(true)` 开启连续坐标十字光标。两项默认关闭。视图历史默认保留最近 32 步，可用 `setViewHistoryLimit(0)` 关闭。参见[测量与跨控件联动](line-interaction.md)。

## 悬浮读数与双游标

```cpp
chart->setHoverEnabled(true);       // 默认启用
chart->setCursorsEnabled(true);     // 默认关闭
chart->setCursor(0, "A", 2);        // A 游标定位到原始采样点
chart->setCursor(1, "B", 1);        // B 游标
auto a = chart->cursor(0);
auto b = chart->cursor(1);
if (a && b) {
    double deltaX = b->x - a->x;
    double deltaY = b->y - a->y;
}
```

悬浮读数仅在真实采样点附近显示，返回序列 ID、原始下标、X 和 Y，不对折线插值。`sampleAt(widgetPosition, radius)` 可直接查询命中点，半径使用逻辑像素，默认 8。

双游标吸附实际可见采样点，显示 A/B 的 X/Y 以及 `B − A` 的 ΔX/ΔY。换帧时按序列 ID 和原始下标更新读数；序列隐藏、移除或下标超出新数据时，相应读数暂时无效。`cursorsChanged` 通知游标或其读数变化。关闭双游标保留位置，`clearCursors()` 清除位置。

`cursorMeasurement()` 返回 ΔX、ΔY 和可选频率。为 `Series::xTimeUnit` 指定时间单位，两点单位相同且间隔有效时才会换算 Hz。轴名称和单位文字不参与计算。

## 坐标与标注

`setAxisOptions()` 配置线性或对数尺度、经过时间、UTC 时间、数值精度和显示单位。`setAnnotations()` 设置可拖动的阈值线或事件线。`saveViewState()` 和 `restoreViewState()` 在相同网格的图表之间保存与恢复 JSON 视图。详见[坐标与标注](line-axes.md)。

## 运行示例

启动 `ProGraphicsExamples`，在左侧“波形分析”中选择“多序列折线”“实时滚动”“百万点波形”或“八通道子图”。自动验收使用独立的 [ProGraphicsBenchmarks](../README.md#自动验收和压测)。

示例的两种整帧模式提供八路各 2,048 点的随机噪声与随机窄尖峰波形，支持等间隔与非等间隔 X。点击“参数设置”选择缩放方向、悬浮读数和双游标。点击“恢复全幅”重置视图。点击绘图区上方的图例可切换对应曲线。

点击“坐标与标注”查看衰减信号，切换对数幅值或毫伏显示，拖动报警阈值后可保存和恢复视图。

点击“联动测量”打开双图示例。电压使用毫秒，电流使用微秒。可分别开关时间轴联动、十字光标和框选放大。初始 A/B 两点相隔 0.5 ms，频率读数为 2,000 Hz。

参数设置中的“布局预设”可切换普通布局、宽且较矮的布局和大字号宽图。调节窗口大小、字体或可视范围后，坐标文字会重新安排空间。

“实时滚动”默认开启“持续供数”，每次为 8 个通道各追加 32 点，每个通道保留 2,048 点。取消勾选可暂停，再次勾选继续采样。“跟随最新数据”控制可视范围是否跟随时间轴右移。

选择“百万点波形”可查看八路共 1,048,576 点的波形，包含独立正负尖峰。可切换“保留极值”，对比底部统计栏中的可见点数、绘制点数和减少比例。示例将门槛设为每列 32 点，放大后自动恢复原始细节。也可勾选“持续供数”观察环形滚动。

“生成上限”可在运行时调整，范围为 1～1,000 帧/秒。实时滚动和百万点波形默认 30 帧/秒，多序列折线默认不限速。例如 5 帧/秒约每 200 ms 生成一帧，30 帧/秒约每 33.3 ms 生成一帧。

当前帧完成显示后才提交下一帧，全部采样点原样交给图表，显示中的帧不会被下一帧覆盖。实际速度同时受设定上限和绘制能力约束。“不限速”表示不额外等待，不保证超过显示器刷新率。切换数据格式或手动载入数据前先停止供数。

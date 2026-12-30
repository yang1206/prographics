# 单画布多子图折线图

使用公开头文件 `<prographics/charts/line/line_chart.h>`，链接 `ProGraphics::ProGraphics`。在 GUI 线程创建一个 LineChart 并加入弹窗布局。只在初始化时设置网格，切换网格会清空数据。默认保持原来的多序列叠加模式，调用 `setPanelGrid(0,0)` 可恢复该模式。

```cpp
using ProGraphics::LineChart;
auto* chart = new LineChart(parent);
chart->setPanelGrid(4, 2);  // 行、列
chart->setLinkedAxes(Qt::Horizontal);
auto cfg = chart->config();
cfg.names.x.text = "Time";
cfg.names.x.unit = "ns";
cfg.names.y.unit = "mV";
chart->setConfig(cfg);
```

完整事件每次只调用一次 setSeries。连续采样可先注册通道，再调用 [appendSamples()](line-chart-manual.md#实时追加与滚动窗口) 追加指定 ID 的新点，未更新的子图保留原数据。按行排列，索引从 0 开始，第一行是 CH1、CH2。空通道保留 id 和槽位，省略末尾通道也会清空对应波形。无效批次返回 false 并保留旧快照，应用需要决定是否清空。

```cpp
// CKP60 的 waves 为 const QVector<PulseDisplayWaveform>&，rateGHz 必须为正。
QVector<LineChart::Series> batch(8);
for (int i = 0; i < 8; ++i) {
    auto& s = batch[i];
    s.id = s.name = QStringLiteral("CH%1").arg(i + 1);
    s.color = QColor::fromHsv((180 + i * 43) % 360, 150, 255);
    s.xStep = 1.0 / rateGHz;
}
for (const auto& wave : waves) {
    if (wave.channelId < 8) batch[wave.channelId].y = wave.voltages;
}
if (!chart->setSeries(std::move(batch))) chart->clear();
```

Qt 容器共享采样数组。提交时校验数据并计算极值，下一次绘制将各序列的双精度数组写入同一顶点缓冲区。等间隔序列只上传 Y，每点 8 字节，8 × 131072 点每次完整上传 8 MiB。显式 X 序列上传 X 和 Y，每点 16 字节。着色器用双精度将样本映射到可见范围，保留全部采样，绘制时按可见 X 范围裁剪。缩放、拖动、分隔调整、游标与放大还原复用波形缓冲区。网格及文字有独立缓存。

## 范围与交互

- 默认联动 X。传入 `{}` 独立操作，传入 `Qt::Horizontal | Qt::Vertical` 联动两轴。启用联动时以第一个子图的范围对齐。调用 `fitToData()` 按联动轴取全体范围，独立轴各自适配。后续换帧保留视图，采样率或长度改变时按需重新适配。
- 用 `setPanelRange(i, x, y)` 指定量程，联动轴会传播到其他子图。独立操作时也可为每区设置相同量程。多图读取 `panelRange(i)`，left/right 为 X 最小和最大值，top/bottom 为 Y 最小和最大值。单图的 setViewRange、xRange、yRange、图例和双游标接口用于叠加模式。
- 在图内滚轮缩放、左拖平移，Shift 限 X，Ctrl 限 Y。轴旁操作只影响相应轴。右键适配，双击放大或还原，也可用 `maximizePanel(i)` 和 `maximizePanel(-1)`。拖动行列交界调整比例，或调用 `setPanelWeights({1,1,1,1},{2,1})`。
- 开启 `setBoxZoomEnabled(true)` 可在子图内框选放大，`undoView()` 和 `redoView()` 一并恢复涉及的子图范围。开启 `setCrosshairEnabled(true)` 后十字光标按 `linkedAxes()` 传播。不同控件之间可指定代表子图建立[跨图联动](line-interaction.md)。
- 默认悬停按同一 X 值显示时间游标，无触发线。外部控制时先 `setHoverEnabled(false)`，再 `setTimeCursor(x)`，传 `std::nullopt` 清除。
- A/B 测量在应用层保存通道号和采样索引。鼠标位置使用逻辑像素，`panelAt(pos)` 未命中返回 -1。用 `mapToPanel(i,pos)` 取数据坐标，等间隔数据以 (x − xStart) / xStep 四舍五入后检查下标。也可用 `sampleAt(pos,radius)` 命中附近的原始点。用 `mapFromPanel(i,point)` 重投影标记，按 `panelPlotRect(i)` 裁剪。隐藏子图映射返回空。

## CKP60 迁移

保留 MultiChannelWaveformChart 作为适配层，将原 QPixmap 波形缓存、自绘刻度和导航事件替换为上述控件。setEvent 负责组装快照，clearEvent 调 clear，resetView 调 fitToData。原有对称量程可从 peakAbsMv 求公共或各自的上下限。录制状态、失败原因、标记读数、文件和回放逻辑由应用继续处理。删除 MultiChannelWaveformChart.cpp 的 linear_ticks_p.h、detail::linearTicks 调用和 cmake/features/dependencies.cmake 中为该源文件追加 src/charts/line 的 set_property。更新库并重新编译调用方。

## 示例与复测

在示例中心选择“波形分析 → 八通道子图”，可切换时间轴联动、模拟 CH6 缺测或在参数设置中改变每通道点数。

独立验证和基准测试仍使用 `ProGraphicsPanels`。启用 `PROGRAPHICS_BUILD_EXAMPLES` 或 `PROGRAPHICS_BUILD_BENCHMARKS` 后，使用 `cmake --build build --config Release --target ProGraphicsPanels` 单独构建该工具。Windows 多配置 Release 示例在 build/bin/Release。Qt 运行库需在 PATH 中。

```powershell
.\build\bin\Release\ProGraphicsPanels.exe 4096
foreach ($n in 1024,4096,131072) {
    & .\build\bin\Release\ProGraphicsPanels.exe $n --verify
    & .\build\bin\Release\ProGraphicsPanels.exe $n --bench
}
```

普通模式交替显示完整事件和 CH6 缺失事件。verify 读回帧缓冲，对比开关数据层的各区像素并检查修改范围与时间游标后上传次数不变。bench 每 33 ms 请求一次更新，交替提交两组预生成的完整事件，共 90 次。interval_ms 是实际定时提交间隔，paint_cpu_ms 为绘制调用的 CPU 侧墙钟时间。GPU 执行耗时需另用图形分析器测量。跨屏复测时在不同缩放率的显示器间移动窗口，检查各区边缘、时间游标、轴刻度及锚点。


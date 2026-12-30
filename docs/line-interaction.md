# LineChart 测量与联动

运行 `ProGraphicsExamples.exe --line`，点击“联动测量”。上图显示电压，下图显示电流。上图在 1 到 3 ms 之间按住 Shift 框选，下图应显示 1,000 到 3,000 μs，两张图的 Y 量程各自保持不变。在上图按撤销，两张图一起回到原时间范围。

## 框选与视图历史

```cpp
chart->setBoxZoomEnabled(true);
chart->setCrosshairEnabled(true);
chart->setViewHistoryLimit(32);
chart->zoomToRect(QRectF(1, -2, 2, 4), Qt::Horizontal); // X 为 1 到 3
chart->undoView();
chart->redoView();
chart->resetView();
```

框选和十字光标默认关闭。框选沿用 `setInteractionAxes()` 的作用轴，Shift 临时限定 X，Ctrl 限定 Y。向任意方向拖动都有效，越界部分裁到绘图区。任一作用轴不足 4 个逻辑像素就取消操作。Esc 取消当前框选，已有数据选区和 Alt 双游标操作优先。关闭框选后恢复左键平移。

`zoomToRect()` 接收数据坐标，矩形参数依次为起点 X、起点 Y、宽度、高度。单图省略子图编号。网格模式传入从 0 开始的第三个参数，按控件的 `setLinkedAxes()` 设置同步其他子图。

- 视图历史默认保留 32 步，设为 0 可关闭。一次平移记一步。滚轮、框选、`zoomToRect()`、`resetView()`、Home 和鼠标恢复全幅也会记录实际发生的范围变化。
- 使用系统撤销、重做快捷键，或连接 `viewHistoryChanged`，根据 `canUndoView()` 和 `canRedoView()` 更新按钮。撤销只恢复该步更改的轴。历史保存在发起操作的控件上。
- 程序直接设置量程、`fitToData()`、数据更新和接收其他图表的范围不增加历史。切换采集任务时可调用 `clearViewHistory()`。`clear()`、切换网格或改变子图联动轴也会清理历史。

## 不同单位的时间轴

在 GUI 线程建立联动。可以先连接空图，等首批数据到达时各自适配未联动的轴。下面以毫秒作为公共时间单位，第一张图的 X 为毫秒，第二张图的 X 为微秒。

```cpp
#include <prographics/charts/line/line_chart_link.h>

auto* group = new ProGraphics::LineChartLink(window);
voltage->setCrosshairEnabled(true);
current->setCrosshairEnabled(true);
group->addChart(voltage);
ProGraphics::LineChartLink::Mapping mapping;
mapping.xScale = 0.001;
group->addChart(current, mapping);
```

- 每个方向的公共坐标等于本地坐标乘以比例再加偏移。比例须为有限正数，偏移须有限。若电流的 0 μs 对应电压的 1 ms，将 `mapping.xOffset` 设为 1。联动不依赖窗口的大小、边距或屏幕缩放率。
- 新成员以第一张已有量程的图为准。默认仅同步 X，十字光标在对方图上显示同一时刻的竖线。`setViewAxes()` 和 `setCrosshairAxes()` 独立控制范围与光标，传 `{}` 暂停对应同步，传 `Qt::Horizontal | Qt::Vertical` 同步两轴。只有量纲一致或提供了正确换算时才适合联动 Y。
- 同一组每个控件只能加入一次。网格模式须用 `mapping.panel` 指定代表子图。跨控件读取该子图的范围和光标，控件内部按 `linkedAxes()` 传播。更换代表子图时先 `removeChart()` 再重新加入。加入失败返回 `false`。组不接管图表所有权，图表销毁时自动移出。
- `crosshair()` 返回连续数据坐标、子图编号和有效轴。只读有效轴的值。通过 `crosshairChanged` 监听变化，调用 `setCrosshair(std::nullopt)` 清除。该光标与吸附原始采样的 A/B 游标独立。

## 双游标频率

```cpp
using Chart = ProGraphics::LineChart;
Chart::Series s;
s.id = "CH1";
s.xStep = 0.25;
s.xTimeUnit = Chart::TimeUnit::Milliseconds;
s.y = {0., 1., 0., -1.};
chart->setSeries({s});
chart->setCursorsEnabled(true);
chart->setCursor(0, s.id, 0);
chart->setCursor(1, s.id, 2);
auto reading = chart->cursorMeasurement(); // ΔX 为 0.5 ms，frequencyHz 为 2000
```

两点有效时返回原始坐标差 B − A。时间单位支持秒、毫秒、微秒和纳秒，默认未指定。仅当两点单位相同且已声明、时间差非零、换算结果有限时才提供 `frequencyHz`。频率取两点时间间隔绝对值的倒数，测量周期信号时应选相邻两个同相位点。轴标题和联动比例不参与推断。任一采样过期后读数为空。

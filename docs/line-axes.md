# LineChart 坐标与标注

运行 `ProGraphicsExamples.exe --line` 后打开“坐标与标注”。示例用一条衰减波形演示时间轴、对数幅值、伏与毫伏切换，以及可编辑的报警阈值和瞬态位置。拖动标注后点“保存视图”，再缩放、修改单位或删除标注，点“恢复视图”即可核对结果。

## 轴和显示单位

```cpp
using Chart = ProGraphics::LineChart;
Chart::AxisOptions time;
time.format = Chart::AxisFormat::ElapsedTime;
time.timeUnit = Chart::TimeUnit::Milliseconds;
time.precision = 2;
chart->setAxisOptions(Qt::Horizontal, time);

Chart::AxisOptions voltage;
voltage.scale = Chart::AxisScale::Log10;
voltage.multiplier = 1000;
voltage.suffix = " mV";
if (!chart->setAxisOptions(Qt::Vertical, voltage))
    return; // 例如已有零值或负值，原设置仍然有效
```

单图和同一控件的所有子图共用轴策略。`Qt::Horizontal` 表示 X，`Qt::Vertical` 表示 Y。使用 `axisOptions()` 读取设置，传入 `{}` 恢复默认线性数值轴。更改策略会发出 `axisOptionsChanged`。

| 格式 | 显示规则 |
| --- | --- |
| `Automatic` | 默认线性刻度随步长自动决定小数位。显式指定精度时为有效数字 |
| `Fixed` | 固定小数位 |
| `Scientific` | 科学计数，指数以 10 为底 |
| `Engineering` | 工程计数，指数取 3 的整数倍 |
| `ElapsedTime` | 有符号的时、分、秒和小数秒，超过 24 小时继续累计 |
| `DateTimeUtc` | Unix 时间戳按 UTC 显示，间隔较大时省去秒或时分 |

- `precision` 默认为 -1。数字格式可指定 0 到 12，固定、科学和工程格式默认保留 3 位小数。时间格式可指定 0 到 9 位小数秒，须声明 `timeUnit`，支持秒、毫秒、微秒和纳秒。时间轴使用线性尺度，`multiplier` 须为 1。
- 数值标签按原值乘以有限正数 `multiplier`，再追加 `suffix`。示例的 0.05 V 显示成 50 mV。`formatAxisValue()` 可在业务面板复用相同格式。刻度、悬浮、双游标及标注读数都使用该策略。UTC 时间差按经过时间显示。
- 数据、量程、拾取、选区、跨图联动及标注的值仍使用原始单位。`Series::xTimeUnit` 独立控制双游标频率换算。使用 Unix 时间戳时须考虑 double 的有效精度，若需纳秒级时间差，建议提交相对时间。

## 对数轴

X、Y 可以分别选用 `Log10`。该轴的量程端点、采样和标注必须严格大于零，包括隐藏序列。等间隔 X 使用正的 `xStart`。量程两端经对数变换后也必须能区分。切换时如果旧视图含有非正留白，会按数据重算相应范围。尺度变更清理旧缩放历史。

`setAxisOptions()`、`setSeries()`、`appendSamples()`、`setViewRange()`、`setPanelRange()` 和 `setAnnotations()` 在输入无效时返回 `false`。多通道提交失败时保留整批旧数据。含零点、负数或已转换成 dB 的数据通常适合使用线性轴。

上传阶段把对数轴的数据转换成双精度绘制坐标。改变尺度需要重新上传，修改显示格式、拖动标注和改变视图复用原有缓冲。等间隔 X 在对数模式下需要额外保存每点一个 double 的 X 坐标。按像素保留极值时按变换后的横向位置分列。

## 标注

```cpp
chart->setAnnotations({
    {"alarm", Qt::Vertical, 0.05, QStringLiteral("报警阈值"), QColor("#f6ad49")},
    {"event", Qt::Horizontal, 7000, QStringLiteral("瞬态"), QColor("#bc9aff"), -1, false}
});
```

`setAnnotations()` 整批替换，ID 须非空且唯一。X 值画竖线，Y 值画横线。单图 `panel` 为 -1，网格中传入从 0 开始的子图索引。`editable` 默认开启，设为 `false` 可锁定位置。传入空列表清除全部标注，切换子图网格也会清除标注。

左键拖动线条，松开提交。Esc 取消拖动。单击线条或按 F6 选中可编辑标注，Shift + F6 可反向切换。使用对应方向键每次移动一个逻辑像素，Delete 删除。启用普通数据选区时，该选区优先处理无修饰键的左键操作。监听 `annotationsChanged` 并读取 `annotations()` 可取得提交后的原始值。标注本身不执行报警判定。

## 保存和恢复

```cpp
const QJsonObject view = chart->saveViewState();
const QByteArray bytes = QJsonDocument(view).toJson(QJsonDocument::Compact);
// 可由应用将 bytes 存入配置，恢复前先建立同样的子图网格。
const bool restored = chart->restoreViewState(QJsonDocument::fromJson(bytes).object());
```

当前版本 1 保存两轴策略、可见范围、子图行列权重、联动轴、最大化位置和标注。应用自行管理波形数据、主题、图例、轴标题和游标。恢复时校验版本、网格结构、量程、标注及当前数据对尺度的兼容性。失败返回 `false` 并保留当前状态。成功后清理旧缩放历史，并通过 `viewRangeChanged` 通知最终量程。已有跨图联动仍然生效。示例只在窗口内保存一份快照，不写磁盘。

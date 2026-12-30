# 图表主题

`LineChart`、`PRPDChart` 和 `PRPSChart` 共用 `BaseGLWidget::setTheme()`。每个实例保存一份主题。已有项目不调用该接口时沿用原配色，宿主窗口的调色板和其他图表不受影响。

## 在设备界面统一配色

```cpp
#include <prographics/charts/chart_theme.h>

auto theme = ProGraphics::ChartTheme::light();
theme.background = QColor("#f7fafc");
theme.tickText = QColor("#40566e");
theme.tickFontSize = 11;
theme.titleFontSize = 12;
theme.selectionFill = QColor(0, 108, 190, 40);

prpd->setTheme(theme);
prps->setTheme(theme);
line->setTheme(theme);

// 单项设置保持可用，例如独立突出幅值轴。
line->setAxisColor('y', QColor("#24598c"));
```

点击示例左下角的“切换深色”或“切换浅色”，所有已打开的页面和新页面都使用选中的主题。切换到深色使用 `chart->setTheme(ProGraphics::ChartTheme::dark())`。

## 设置规则

- 在控件所属线程调用。`setTheme()` 成功返回 `true`。颜色无效、字号超出 0 至 256 或线程不符时返回 `false`，已有设置保持不变。
- `theme()` 返回最近一次应用的主题。首次设置前为空。重复传入相同的值不会刷新坐标，也不会覆盖此后设置的单项样式。换成不同的主题会重新应用主题字段，生效后发出一次 `themeChanged()`。
- `fontFamily` 留空时保留当前坐标字体。字号单位为 pt，0 保留当前值。两套预设默认都不改字号，粗体、斜体和刻度格式化器沿用各轴的设置。
- 在快照里切换主题会同步更新保留的实时坐标样式。切回实时模式后恢复实时量程、轴单位和格式化器。主题不会重置相机、视图范围、通道显隐、游标或已经完成的选区。
- 图例里的通道色块、多面板通道名、幅值参考线、频次色带和脉冲颜色具有数据含义。主题保留这些颜色。浅色和深色背景都要使用的通道色，建议在两种背景上分别检查对比度。

| 字段 | 作用 |
| --- | --- |
| `background`、`axis` | 整个画布和坐标轴 |
| `majorGrid`、`minorGrid`、`sineWave` | 网格线和正弦参考线。三维自适应布局的底面、后墙底色取自主网格色 |
| `tickText`、`titleText` | 刻度和轴名称。折线图悬浮标记使用轴名称颜色 |
| `panelBackground`、`panelText`、`panelBorder` | 折线图读数卡和图例。静态色标与状态提示采用前两项。系统工具提示仍由 Qt 管理 |
| `cursorA`、`cursorB`、`timeCursor` | 折线图双游标和多面板时间游标 |
| `selectionStroke`、`selectionFill` | 二维矩形和多边形选区，填充色可指定透明度 |
| `fontFamily`、`tickFontSize`、`titleFontSize` | 坐标字体族、刻度字号和轴名称字号 |

## 验证

普通测试覆盖主题校验、图例显隐、联动面板和实时与静态模式切换。具备原生 OpenGL 4.1 环境时，可在已有 Qt 构建环境中开启绘制测试。

```sh
cmake -S . -B build -DPROGRAPHICS_BUILD_TESTS=ON -DPROGRAPHICS_TEST_OPENGL=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

`ProGraphics.ThemeGL` 和 `ProGraphics.ThemeGLShared` 使用隐藏的原生窗口，分别按平台默认方式和开启上下文共享的方式运行。测试在内存中比较帧缓冲，并检查相同主题重复应用、切换主题和多窗口交替绘制时的数据上传次数。该测试不衡量可见窗口的显示帧率。

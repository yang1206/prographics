# 工业图表分批改进计划

当前范围为已有的 LineChart、PRPD 和 PRPS。各批次优先保持数据语义、公开调用方式和默认外观稳定。下表列的是工作计划，已提供的接口以各组件使用手册为准。

| 批次 | 工作内容 | 验收重点 |
| --- | --- | --- |
| 1 · 主题与渲染稳定性 | 共享样式配置、深浅色预设、图表实例和 OpenGL 资源隔离 | 重复应用同一主题不重建坐标和文字缓存。切换主题保留原始数据、量程、游标、视角和选区。多窗口轮流绘制结果稳定 |
| 2 · 实时数据 | [折线图批量追加](line-chart-manual.md#实时追加与滚动窗口)、可限长的历史窗口和增量 GPU 更新，保留整批替换入口。[基准与复测](line-stream-benchmark.md) | 对比相同样本下整批替换与增量追加的帧耗时、上传字节、内存。验证环形窗口回绕、游标样本过期、突发数据和暂停恢复 |
| 3 · 高密度显示 | 可见区裁剪、[按像素保留极值](line-chart-manual.md#高密度波形)、缩放后恢复原始细节。[性能实测](line-density-benchmark.md) | 孤立尖峰、窄脉冲和负峰可见。拾取返回原始样本。分别测量静止、平移、缩放和多通道联动 |
| 4 · 测量与联动 | [框选放大、缩放历史与跨图联动](line-interaction.md)，同步十字光标，扩展已有双游标读数 | 按物理坐标联动，避免信号循环。仅对声明了时间单位的序列换算频率。支持独立撤销、恢复全幅和键盘操作 |
| 5 · 坐标与标注 | [时间轴、对数轴、单位与格式化策略、可编辑标注、视图保存恢复](line-axes.md) | 验证正反映射、零值与非正值、极端量程、字体缩放、键盘焦点和无障碍名称 |
| 6 · 报告输出 | [本地高清 PNG、PDF、SVG 和打印](chart-export.md)，按目标尺寸重排图例和文字 | 验证中文字体、单位、透明度和打印尺寸。记录哪些图层可以保持矢量，明确高密度数据和三维图层的栅格分辨率 |

## 每批的验证方法

- 同一硬件、驱动、构建配置、窗口尺寸和固定数据集上比较。把可见窗口、隐藏原生 OpenGL 窗口、仅做逻辑检查的 Qt 离屏平台分别记录。
- 性能结果注明样本数、通道数、输入频率、预热和测量时长，报告帧耗时中位数、P95 和 P99。区分 CPU 提交耗时、GPU 完成耗时及屏幕实际呈现速度。
- 稳定性覆盖多窗口、反复创建和销毁、长时间滚动、异常输入、空数据、DPI 变化和暂停恢复。新增回归用例随修复一起维护。
- 新代码按项目 `.clang-format` 和 `.editorconfig` 处理。旧文件以本次改动的模块为单位整理，便于核对行为差异。

## 设计参考

- [LightningChart JS 主题](https://lightningchart.com/js-charts/docs/more-guides/themes/) 提供预设和可定制的组件样式。ProGraphics 将数据色与界面配色分开，避免改变设备通道和告警的含义。
- [SciChart.js 实时更新](https://www.scichart.com/documentation/js/current/user-manual/what-chart-types/) 的批量更新和 FIFO 历史窗口可供第二批设计参考。
- [TradingView Lightweight Charts 时间轴](https://tradingview.github.io/lightweight-charts/docs/api/interfaces/ITimeScaleApi) 提供可视范围订阅与取消订阅接口，适合参考跨图联动的生命周期设计。
- [Highcharts 导出模块](https://www.highcharts.com/docs/export-module/export-module-overview) 的多格式输出可供报告功能参考。工业项目优先在本地完成渲染和导出。

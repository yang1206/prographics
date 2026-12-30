# ProGraphics

ProGraphics 是基于 Qt Widgets 和 OpenGL 的工业信号图表库，支持实时波形、多通道分析和局部放电数据展示。

[![Windows Build](https://github.com/yang1206/prographics/actions/workflows/windows-build.yml/badge.svg)](https://github.com/yang1206/prographics/actions/workflows/windows-build.yml)
[![macOS Build](https://github.com/yang1206/prographics/actions/workflows/macos-build.yml/badge.svg)](https://github.com/yang1206/prographics/actions/workflows/macos-build.yml)
[![License: LGPL v3](https://img.shields.io/badge/License-LGPL%20v3-blue.svg)](https://www.gnu.org/licenses/lgpl-3.0)


## 特性

- 基于现代 OpenGL (4.1 Core Profile) 的高性能渲染
- PRPD 相幅分布和 PRPS 三维脉冲序列，支持实时数据、静态快照和自适应布局（[使用说明](docs/prpd-prps-manual.md)）
- 三种图表共用可选的深浅色主题，可自定义坐标、图例、游标和选区（[主题设置](docs/chart-theme.md)）
- 通用多序列折线图，支持整帧替换、批量追加、滚动窗口、按像素保留极值、独立 X/Y 缩放、悬浮读数和双游标（[使用说明](docs/line-chart-manual.md)）
- 折线图可框选放大、撤销和重做，支持跨窗口时间轴和十字光标联动、双游标频率读数（[测量与联动](docs/line-interaction.md)）
- 折线图支持时间轴、对数轴、工程计数、单位换算、可编辑标注和 JSON 视图恢复（[坐标与标注](docs/line-axes.md)）
- 单画布多子图折线图，支持分区量程、联动缩放和时间游标（[八通道示例与接口](docs/line_panels.md)）
- 三种图表支持本地高清 PNG、PDF、SVG 输出与打印排版（[报告输出](docs/chart-export.md)）
- 灵活的相机控制系统
- 高质量文本渲染
- 支持材质和纹理系统
- 跨平台支持 (Windows & macOS)

后续工作见[工业图表分批改进计划](docs/industrial-charts.md)。

## 系统要求

### 编译器支持
- Windows: MSVC 2019 或更高版本
- macOS: AppleClang 11.0 或更高版本

### 依赖项
- CMake 3.16+
- Qt 6.0+，可选 Qt SVG（SVG 输出）和 Qt PrintSupport（示例打印预览）
- OpenGL 4.1+ (Core Profile)
- 支持 C++20 的编译器（`ProGraphics::ProGraphics` 会向使用方传递 `cxx_std_20` 要求）

### 平台支持
- Windows 10/11 (仅支持 MSVC)
- macOS 11.0+ (支持 Intel 和 Apple Silicon)

> **注意**: 目前不支持 MinGW 编译器

## 快速开始

### 构建选项

- `BUILD_SHARED_LIBS`: 构建动态库 (默认: ON)
- `PROGRAPHICS_BUILD_EXAMPLES` 构建交互式示例中心，默认开启。
- `PROGRAPHICS_BUILD_BENCHMARKS` 构建自动验收和压力测试程序，默认关闭。
- `PROGRAPHICS_BUILD_TESTS` 构建 CTest 回归测试，默认关闭。

### 运行示例

构建 `ProGraphicsExamples`，Windows 多配置 Release 版本位于 `build/bin/Release`。直接运行会打开实时滚动。左侧可以按名称、图表类型或功能搜索，按 Enter 打开首项。原来的示例页面启动参数已移除。

| 分组 | 示例 |
| --- | --- |
| 波形分析 | 多序列折线、实时滚动、百万点波形、八通道子图 |
| 交互测量 | 联动测量、坐标与标注 |
| 局部放电 | 实时 PRPD / PRPS、离线快照 |
| 开发工具 | 性能压力测试 |

各页顶部提供“查看源码”和“参数设置”。图表页支持[导出](docs/chart-export.md)，压力测试可导出 CSV。切换页面或查看源码时暂停实时供数，返回时沿用当前设置。离开压力测试会结束本次测试。左下角可统一切换深浅色主题。

### 自动验收和压测

原先调用 `ProGraphicsExamples.exe` 的自动化脚本请改用 `ProGraphicsBenchmarks.exe`，保留 `--line-auto` 和 `--stress-auto` 的参数。该目标可独立于示例程序和单元测试构建。运行时会打开真实窗口，需要可用的 OpenGL 4.1 图形环境。

```powershell
cmake -S . -B build -DPROGRAPHICS_BUILD_BENCHMARKS=ON
cmake --build build --config Release --target ProGraphicsBenchmarks
.\build\bin\Release\ProGraphicsBenchmarks.exe --line-auto build/gallery.json
.\build\bin\Release\ProGraphicsBenchmarks.exe --stress-auto build/daily.csv
```

每次仅运行一种模式。界面验收会在 JSON 文件旁保存截图，压测参数见[局放手册](docs/prpd-prps-manual.md#示例与压力测试)。输出目录需提前创建。退出码 0 表示完成且通过，1 表示界面验收失败或报告写入失败，2 表示参数错误、取消或压测失败。

## 安装

### 方法 1：使用 CMake FetchContent（推荐）

在你的 CMakeLists.txt 中添加：

```cmake
include(FetchContent)
FetchContent_Declare(
        ProGraphics
        GIT_REPOSITORY https://github.com/yang1206/prographics.git
        GIT_TAG main
)
FetchContent_MakeAvailable(ProGraphics)
```

然后在你的目标中链接：

```cmake
target_link_libraries(YourTarget PRIVATE ProGraphics::ProGraphics)
```

### 方法 2：手动构建和安装

```bash
# Clone 仓库
git clone https://github.com/yang1206/prographics.git
cd prographics

# Windows (MSVC)
cmake -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
cmake --install build

# macOS
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build
```

然后在你的 CMakeLists.txt 中：

```cmake
find_package(ProGraphics REQUIRED)
target_link_libraries(YourTarget PRIVATE ProGraphics::ProGraphics)
```


## 使用示例

```cpp
#include <QApplication>
#include <QtGui/QSurfaceFormat>
#include <prographics/charts/coordinate/coordinate3d.h>

int main(int argc, char *argv[]) {
    // 设置 OpenGL 格式
    QSurfaceFormat format;
    format.setVersion(4, 1);  // 必须设置为 4.1
    format.setProfile(QSurfaceFormat::CoreProfile);
    QSurfaceFormat::setDefaultFormat(format);
    
    QApplication app(argc, argv);
    
    // 创建 3D 坐标系窗口
    ProGraphics::Coordinate3D coordinate;
    coordinate.resize(800, 600);
    coordinate.show();
    
    return app.exec();
}
```

## 注意事项

1. OpenGL 配置
    - 必须使用 OpenGL 4.1 Core Profile
    - 在程序启动时设置 QSurfaceFormat

2. 编译器兼容性
    - Windows: 仅支持 MSVC 2019+
    - macOS: 需要 AppleClang 14.0+
    - 不支持 MinGW

3. Qt 版本
    - 推荐使用 Qt 6.5.0 或更高版本
    - 确保 Qt 安装时包含 OpenGL 模块

4. 静态链接注意事项
    - 如果使用静态链接，需要遵循 LGPL 许可证要求
    - 建议优先使用动态链接方式

## 许可证

本项目基于 LGPL-3.0 许可证。详情请参阅 [LICENSE](./LICENSE) 文件。

注意：
- 如果以动态链接方式使用本库，你的应用程序可以使用任何许可证
- 如果以静态链接方式使用本库，你的应用程序必须遵循 LGPL 许可证
- 对本库的任何修改都需要以相同的许可证开源
## 贡献

欢迎提交 Issue 和 Pull Request！

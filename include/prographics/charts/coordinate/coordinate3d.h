#pragma once
#include "axis_name.h"
#include "axis_ticks.h"
#include "grid.h"
#include "prographics/charts/base/gl_widget.h"
#include "prographics/core/renderer/text_renderer.h"
#include "prographics/utils/camera.h"
#include "prographics/utils/orbit_controls.h"

namespace ProGraphics {
  class Axis;
  class AxisTicks;
  class AxisName;
  class Grid;
  class CoordinateTextLayer;

  /**
   * @brief 三维坐标系统类
   * 
   * 提供完整的三维坐标系统功能，包括：
   * - 坐标轴的显示和样式配置
   * - 三个平面的网格系统显示和样式配置
   * - 轴名称的显示和位置配置
   * - 刻度的显示和格式化配置
   * - 轨道控制相机视角
   */
  class Coordinate3D : public BaseGLWidget {
    Q_OBJECT

  public:
    /**
         * @brief 3D显示模式枚举
         *
         * 定义3D坐标系的相机行为和显示策略
         */
    enum class DisplayMode3D {
      /**
       * @brief 自由视角模式（默认）
       * 用户完全控制相机，系统不做自动调整
       * 适合需要精确控制视角的场景
       */
      FreeView,
      /**
       * @brief 自适应FOV模式
       * 根据窗口大小自动调整视野角度，保持内容完整可见
       * 小窗口使用更大FOV，大窗口使用更小FOV获得更好细节
       */
      AdaptiveFOV,
      /**
       * @brief 固定视距模式
       * 保持相机到目标的距离不变，但会调整角度和FOV
       * 适合需要保持观察距离一致性的场景
       */
      FixedDistance,
      /**
       * @brief 最佳适应模式
       * 自动调整相机位置和FOV，确保坐标系在任何窗口大小下都完整可见
       * 会覆盖用户的手动调整
       */
      BestFit,
      /**
       * @brief 智能混合模式
       * 结合用户控制和自动调整，在保持用户偏好的同时进行必要的适应
       * 只在窗口变化较大时进行调整
       */
      SmartHybrid,
      /**
       * @brief 锁定纵横比模式
       * 保持3D场景的纵横比不变，可能在窗口中留有空白
       * 类似2D的KeepAspectRatio模式
       */
      KeepAspectRatio
    };


    /**
     * @brief 单个轴的配置结构
     */
    struct AxisConfig {
      bool visible = true; ///< 是否显示该轴
      float thickness = 2.0f; ///< 轴线粗细
      QVector4D color{1.0f, 1.0f, 1.0f, 1.0f}; ///< 轴线颜色
    };

    /**
     * @brief 网格配置结构
     */
    struct GridConfig {
      bool visible = true; ///< 是否显示网格
      float thickness = 1.0f; ///< 网格线粗细
      float spacing = 0.5f; ///< 网格线间距
      QVector4D majorColor{0.5f, 0.5f, 0.5f, 0.5f}; ///< 主网格线颜色
      QVector4D minorColor{0.3f, 0.3f, 0.3f, 0.3f}; ///< 次网格线颜色
      Grid::SineWaveConfig sineWave;
    };

    /**
     * @brief 整体配置结构
     */
    struct Config {
      float size = 5.0f; ///< 坐标系整体大小
      bool enabled = true; ///< 坐标系是否启用
      DisplayMode3D displayMode = DisplayMode3D::FreeView;

      struct DisplaySettings {
        float baseFOV = 50.0f; ///< 基础视野角度
        float minFOV = 20.0f; ///< 最小视野角度
        float maxFOV = 90.0f; ///< 最大视野角度
        float baseDistance = 15.0f; ///< 基础观察距离
        float adaptiveSensitivity = 1.0f; ///< 自适应敏感度 (0.1-2.0)
        bool preserveUserRotation = true; ///< 是否保持用户的旋转设置
      } displaySettings;

      /**
       * @brief 轴线配置组
       */
      struct {
        bool enabled = true; ///< 轴线系统是否启用
        AxisConfig x{true, 2.0f, QVector4D(1.0f, 0.0f, 0.0f, 1.0f)}; ///< X轴配置（红色）
        AxisConfig y{true, 2.0f, QVector4D(0.0f, 1.0f, 0.0f, 1.0f)}; ///< Y轴配置（绿色）
        AxisConfig z{true, 2.0f, QVector4D(0.0f, 0.0f, 1.0f, 1.0f)}; ///< Z轴配置（蓝色）
      } axis;

      /**
       * @brief 网格配置组
       */
      struct {
        bool enabled = true; ///< 网格系统是否启用
        GridConfig xy{
          true, 1.0f, 1.0f, ///< XY平面网格配置
          QVector4D(0.7f, 0.7f, 0.7f, 0.6f),
          QVector4D(0.6f, 0.6f, 0.6f, 0.3f)
        };
        GridConfig xz{
          true, 1.0f, 1.0f, ///< XZ平面网格配置
          QVector4D(0.7f, 0.7f, 0.7f, 0.6f),
          QVector4D(0.6f, 0.6f, 0.6f, 0.3f)
        };
        GridConfig yz{
          false, 1.0f, 0.5f, ///< YZ平面网格配置
          QVector4D(0.7f, 0.7f, 0.7f, 0.6f),
          QVector4D(0.6f, 0.6f, 0.6f, 0.3f)
        };
      } grid;

      /**
       * @brief 轴名称配置组
       */
      struct {
        bool enabled = true; ///< 轴名称系统是否启用
        AxisName::NameConfig x{
          true, "X", "", QVector3D(0.5f, 0.0f, 0.5f), 0.1f, AxisName::Location::End
        }; ///< X轴名称配置
        AxisName::NameConfig y{
          true, "Y", "", QVector3D(-0.5f, 0.5f, 0.0f), 0.1f, AxisName::Location::End
        }; ///< Y轴名称配置
        AxisName::NameConfig z{
          true, "Z", "", QVector3D(-0.5f, 0.0f, 0.0f), 0.1f, AxisName::Location::Middle
        }; ///< Z轴名称配置
      } names;

      /**
       * @brief 刻度配置组
       */
      struct {
        bool enabled = true; ///< 刻度系统是否启用
        AxisTicks::TickConfig x{
          true, QVector3D(0.0f, 0.0f, 0.5f)
        }; /// x轴的默认刻度配置
        AxisTicks::TickConfig y{
          true, QVector3D(-0.2f, 0.0f, 0.0f)
        }; /// y轴的默认刻度配置
        AxisTicks::TickConfig z{
          true, QVector3D(-0.5f, 0.0f, 0.0f)
        }; ///< Z轴的刻度配置
      } ticks;
    };

    /**
     * @brief 构造函数
     * @param parent 父窗口部件
     */
    explicit Coordinate3D(QWidget *parent = nullptr);

    /**
     * @brief 析构函数
     */
    ~Coordinate3D() override;

    void setConfig(const Config &config);

    const Config &config() const { return m_config; }

    // 快捷方法
    void setSize(float size);

    void setEnabled(bool enabled);

    // 轴相关的快捷方法
    void setAxisEnabled(bool enabled);

    void setAxisVisible(char axis, bool visible); // axis: 'x', 'y', 'z'
    void setAxisColor(char axis, const QColor &color);

    void setAxisThickness(char axis, float thickness);

    // 轴名称相关的方法
    void setAxisNameEnabled(bool enabled);

    void setAxisNameVisible(char axis, bool visible);

    void setAxisName(char axis, const QString &name,
                     const QString &unit = QString());

    void setAxisNameLocation(char axis, AxisName::Location location);

    void setAxisNameOffset(char axis, const QVector3D &offset);

    void setAxisNameOffset(char axis, float x, float y, float z = 0.0f) {
      setAxisNameOffset(axis, QVector3D(x, y, z));
    }

    /**
     * @brief 设置轴名称与轴线之间的间距
     *
     * @param axis 指定轴('x', 'y', 'z')
     * @param gap 间距值，表示轴名称与轴线末端之间的距离
     *
     * 当轴名称位置为 Location::End 时，gap 为正值表示向外延伸
     * 当轴名称位置为 Location::Start 时，gap 为正值表示向内缩进
     * 当轴名称位置为 Location::Middle 时，gap 不起作用
     */
    void setAxisNameGap(char axis, float gap);

    void setAxisNameStyle(char axis, const TextRenderer::TextStyle &style);

    // 网格相关的快捷方法
    void setGridEnabled(bool enabled);

    void setGridVisible(const QString &plane,
                        bool visible); // plane: "xy", "xz", "yz"
    void setGridColors(const QString &plane, const QColor &majorColor,
                       const QColor &minorColor);

    void setGridSpacing(const QString &plane, float spacing);

    void setGridThickness(const QString &plane, float thickness);

    /**
     * @brief 设置网格线中正弦波相关配置
     * @param plane
     * @param config
     */
    void setGridSineWaveConfig(const QString &plane, Grid::SineWaveConfig &config);

    // 刻度相关的方法
    void setTicksEnabled(bool enabled);

    void setTicksVisible(char axis, bool visible);

    void setTicksRange(char axis, float min, float max, float step);

    void setTicksOffset(char axis, const QVector3D &offset);

    void setTicksAlignment(char axis, Qt::Alignment alignment);

    void setTicksStyle(char axis, const TextRenderer::TextStyle &style);

    void setTicksFormatter(char axis, std::function<QString(float)> formatter);

    // 组合配置方法
    void setAxisAndGridColor(char axis, const QColor &axisColor,
                             const QColor &gridMajorColor,
                             const QColor &gridMinorColor);


    /**
     * @brief 设置背景颜色
     * @param color
     */
    void setBackgroundColor(QColor color);

    /**
    * @brief 设置3D显示模式
    * @param mode 显示模式
    */
    void setDisplayMode(DisplayMode3D mode);

    /**
        * @brief 获取当前3D显示模式
        * @return 当前显示模式
        */
    DisplayMode3D getDisplayMode() const { return m_config.displayMode; }
    /**
        * @brief 设置显示参数
        * @param settings 显示设置
        */
    void setDisplaySettings(const Config::DisplaySettings &settings);

    /**
     * @brief 获取显示参数
     * @return 当前显示设置
     */
    const Config::DisplaySettings &getDisplaySettings() const { return m_config.displaySettings; }

    /**
     * @brief 重置相机到最佳观察位置
     * 根据当前显示模式调整相机参数
     */
    void resetCameraToOptimalView();

    Camera camera() const { return m_camera; }

  protected:
    void applyTheme(const ChartTheme& theme) override;

    // 同一帧的坐标、文字和图表数据共用一组矩阵，view 可包含图表的局部变换。
    struct ChartMatrices {
      QMatrix4x4 projection;
      QMatrix4x4 view;
    };

    void paintCoordinates(const ChartMatrices &matrices, bool avoidLabelOverlap = false);
    void collectFittedLabels(QPainter& painter, const ChartMatrices& matrices, bool avoidLabelOverlap,
                             QVector<TextRenderer::ScreenLabel>& labels) const;
    void paintCoordinateGeometry(const ChartMatrices &matrices);
    void paintCoordinateText(const ChartMatrices &matrices, bool avoidLabelOverlap = false);
    const QColor& backgroundColor() const { return m_backgroundcolor; }
    Camera &viewCamera() { return m_camera; }
    const Camera &viewCamera() const { return m_camera; }
    OrbitControls &viewControls() { return *m_controls; }
    const OrbitControls &viewControls() const { return *m_controls; }
    // 视口或显示模式改变时只重新取景，显式重置时才恢复初始视角。
    virtual void adjustCameraForDisplayMode(int w, int h, bool reset);

    // 仅调整交给渲染器的副本，保留调用方的原始配置。
    virtual void layoutAxisNames(AxisName::Config &) const {}
    virtual void layoutAxisTicks(AxisTicks::Config &) const {}
    virtual bool usesFrontAxes() const { return false; }
    virtual void layoutGrid(Grid::Config &) const {}
    virtual void collectCoordinateLabels(QPainter& painter, const ChartMatrices& matrices,
                                         QVector<TextRenderer::ScreenLabel>& labels) const;
    void updateNameSystem();
    void updateTickSystem();

    /**
     * @brief 初始化OpenGL对象
     */
    void initializeGLObjects() override;

    /**
     * @brief 绘制OpenGL对象
     */
    void paintGLObjects() override;

    /**
     * @brief 处理窗口大小变化
     * @param w 新的宽度
     * @param h 新的高度
     */
    void resizeGL(int w, int h) override;

    /**
     * @brief 处理鼠标按下事件
     * 用于轨道控制相机视角
     */
    void mousePressEvent(QMouseEvent *event) override;

    /**
     * @brief 处理鼠标移动事件
     * 用于轨道控制相机视角
     */
    void mouseMoveEvent(QMouseEvent *event) override;

    /**
     * @brief 处理鼠标释放事件
     * 用于轨道控制相机视角
     */
    void mouseReleaseEvent(QMouseEvent *event) override;

    /**
     * @brief 处理鼠标滚轮事件
     * 用于轨道控制相机缩放
     */
    void wheelEvent(QWheelEvent *event) override;

  private:
    /**
     * @brief 初始化着色器
     * @return 是否初始化成功
     */
    bool initializeShaders();

    /**
     * @brief 更新轴系统
     */
    void updateAxisSystem();

    /**
     * @brief 更新网格系统
     */
    void updateGridSystem();

    /**
     * @brief 计算最佳相机参数
     * @param windowWidth 窗口宽度
     * @param windowHeight 窗口高度
     * @return 建议的相机参数 {position, fov, distance}
     */
    struct CameraParams {
      QVector3D position;
      float fov;
      float distance;
    };

    CameraParams calculateOptimalCameraParams(int windowWidth, int windowHeight);

  private:
    Config m_config; ///< 当前配置
    Camera m_camera; ///< 相机对象
    std::unique_ptr<OrbitControls> m_controls; ///< 轨道控制器

    std::unique_ptr<Axis> m_axisSystem; ///< 轴系统
    std::unique_ptr<Grid> m_gridSystem; ///< 网格系统
    std::unique_ptr<AxisName> m_nameSystem; ///< 名称系统
    std::unique_ptr<AxisTicks> m_tickSystem; ///< 刻度系统
    std::unique_ptr<CoordinateTextLayer> m_textLayer;

    friend struct detail::ReportRenderer;
    QColor m_backgroundcolor{46, 59, 84}; ///< 背景颜色

    static const char *vertexShaderSource; ///< 顶点着色器源码
    static const char *fragmentShaderSource; ///< 片段着色器源码
  };
} // namespace ProGraphics

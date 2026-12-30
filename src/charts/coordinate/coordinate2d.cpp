//
// Created by Yang1206 on 2025/2/16.
//

#include "prographics/charts/coordinate/coordinate2d.h"
#include "axis_name_reuse_p.h"
#include "coordinate_theme_p.h"
#include "core/renderer/coordinate_text_layer_p.h"
#include "tick_reuse_p.h"

namespace ProGraphics {
  const char *Coordinate2D::vertexShaderSource = R"(
    #version 410 core
    layout (location = 0) in vec3 aPos;
    layout (location = 1) in vec4 aColor;
    uniform mat4 projection;
    uniform mat4 view;
    uniform float pointSize;
    out vec4 vertexColor;
    uniform mat4 model;
    void main() {
        vertexColor = aColor;
        gl_PointSize = pointSize;
        gl_Position = projection * view * model * vec4(aPos, 1.0);
    }
)";

  const char *Coordinate2D::fragmentShaderSource = R"(
    #version 410 core
    in vec4 vertexColor;
    out vec4 FragColor;
    void main() {
        FragColor = vertexColor;
    }
)";

  Coordinate2D::Coordinate2D(QWidget *parent) : BaseGLWidget(parent) {
    m_camera = Camera(CameraType::Free, ProjectionType::Orthographic);
    setupCamera();
  }

  Coordinate2D::~Coordinate2D() {
    makeCurrent();
    m_textLayer.reset();
    m_axisSystem.reset();
    m_gridSystem.reset();
    doneCurrent();
  }

  bool Coordinate2D::applyPlotRect() {
    const QRectF plot = layoutPlotRect();
    if (!plot.isValid()) return false;
    // 将逻辑像素矩形反推到正交投影。数据、辅助线及选区继续共用 m_camera。
    const float sx = m_config.size / plot.width(), sy = m_config.size / plot.height();
    m_camera.setPosition({0, 0, 10});
    m_camera.setOrthographicParams(-plot.left() * sx, (width() - plot.left()) * sx,
                                  (plot.bottom() - height()) * sy, plot.bottom() * sy, .1f, 100.f);
    invalidateCoordinateText();
    return true;
  }

  void Coordinate2D::refreshPlotLayout() {
    if (!applyPlotRect()) return;
    refreshSelectionProjection();
    update();
  }

  bool Coordinate2D::setupCamera() {
    if (applyPlotRect()) return true;
    float size = m_config.size;

    // 计算实际显示区域（包含边距）
    float totalWidth = size + m_config.margin.left + m_config.margin.right;
    float totalHeight = size + m_config.margin.top + m_config.margin.bottom;
    // 计算中心点偏移
    float centerX = (m_config.margin.left - m_config.margin.right) / 2.0f;
    float centerY = (m_config.margin.bottom - m_config.margin.top) / 2.0f;

    // 设置相机位置和目标点
    m_camera.setPosition(QVector3D(size / 2 + centerX, size / 2 + centerY, 10));
    m_camera.setTarget(QVector3D(size / 2 + centerX, size / 2 + centerY, 0));
    // 获取窗口尺寸
    float windowWidth = static_cast<float>(width());
    float windowHeight = static_cast<float>(height());

    // 防止除零错误
    if (windowWidth <= 0) windowWidth = 800;
    if (windowHeight <= 0) windowHeight = 600;

    // 计算窗口和内容的纵横比
    float windowAspect = windowWidth / windowHeight;
    float contentAspect = totalWidth / totalHeight;

    // 根据显示模式计算显示范围
    float displayWidth, displayHeight;

    switch (m_config.displayMode) {
      case DisplayMode::Stretch:
        // 拉伸模式：完全填满窗口
        displayWidth = totalWidth;
        displayHeight = totalHeight;
        break;

      case DisplayMode::KeepAspectRatio:
        // 等比例缩放模式：保持纵横比（原有行为）
        if (windowAspect >= contentAspect) {
          displayWidth = totalWidth * (windowAspect / contentAspect);
          displayHeight = totalHeight;
        } else {
          displayWidth = totalWidth;
          displayHeight = totalHeight * (contentAspect / windowAspect);
        }
        break;

      case DisplayMode::FitWidth:
        // 适应宽度模式：以窗口宽度为准
        displayWidth = totalWidth;
        displayHeight = totalHeight * (windowAspect / contentAspect);
        break;

      case DisplayMode::FitHeight:
        // 适应高度模式：以窗口高度为准
        displayWidth = totalWidth * (contentAspect / windowAspect);
        displayHeight = totalHeight;
        break;

      case DisplayMode::SmartFit:
        // 智能适应模式：根据比例差异选择最佳方式
      {
        float aspectRatio = windowAspect / contentAspect;
        if (aspectRatio > 1.2f) {
          // 窗口明显更宽，适应高度
          displayWidth = totalWidth * aspectRatio;
          displayHeight = totalHeight;
        } else if (aspectRatio < 0.8f) {
          // 窗口明显更高，适应宽度
          displayWidth = totalWidth;
          displayHeight = totalHeight / aspectRatio;
        } else {
          // 比例接近，使用拉伸模式
          displayWidth = totalWidth;
          displayHeight = totalHeight;
        }
      }
      break;

      default:
        // 默认使用等比例缩放
        displayWidth = totalWidth;
        displayHeight = totalHeight;
        break;
    }

    // 设置正交投影参数
    m_camera.setOrthographicParams(
      -displayWidth / 2, displayWidth / 2, // left, right
      -displayHeight / 2, displayHeight / 2, // bottom, top
      0.1f, 100.0f // near, far
    );
    return false;
  }

  bool Coordinate2D::initializeShaders() {
    if (!m_program) {
      m_program = new QOpenGLShaderProgram();
    }

    // 添加着色器
    if (!m_program->addShaderFromSourceCode(QOpenGLShader::Vertex,
                                            vertexShaderSource)) {
      qDebug() << "Vertex shader compilation failed:" << m_program->log();
      return false;
    }

    if (!m_program->addShaderFromSourceCode(QOpenGLShader::Fragment,
                                            fragmentShaderSource)) {
      qDebug() << "Fragment shader compilation failed:" << m_program->log();
      return false;
    }

    // 链接着色器程序
    if (!m_program->link()) {
      qDebug() << "Shader program linking failed:" << m_program->log();
      return false;
    }

    return true;
  }

  void Coordinate2D::initializeGLObjects() {
    // OpenGL 状态设置
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_PROGRAM_POINT_SIZE);

    // 初始化着色器
    if (!initializeShaders()) {
      qDebug() << "Failed to initialize shaders";
      return;
    }

    // 初始化子系统
    m_axisSystem = std::make_unique<Axis>();
    m_axisSystem->initialize();

    m_gridSystem = std::make_unique<Grid>();
    m_gridSystem->initialize();

    m_nameSystem = std::make_unique<AxisName>();
    m_nameSystem->initialize();

    m_tickSystem = std::make_unique<AxisTicks>();
    m_tickSystem->initialize();
    m_textLayer = std::make_unique<CoordinateTextLayer>(*this);

    setConfig(m_config);
  }

  void Coordinate2D::invalidateCoordinateText() {
    if (m_textLayer) m_textLayer->invalidate();
  }

  void Coordinate2D::paintCoordinateGeometry() {
    drawCoordinateGeometry(m_camera.getProjectionMatrix(),m_camera.getViewMatrix(),*m_gridSystem);
  }

  void Coordinate2D::drawCoordinateGeometry(const QMatrix4x4& projection,const QMatrix4x4& model,Grid& grid) {
    m_program->setUniformValue("projection", projection);
    m_program->setUniformValue("view", model);
    drawAxisAndGrid(projection, model, grid);
  }

  void Coordinate2D::drawAxisAndGrid(const QMatrix4x4& projection, const QMatrix4x4& model, Grid& grid) {
    if (m_config.axis.enabled) m_axisSystem->render(projection, model);
    if (m_config.grid.enabled) grid.render(projection, model);
  }

  void Coordinate2D::paintGLObjects() {
    updateCoordinateLayout();
    const QMatrix4x4 model = m_camera.getViewMatrix();
    const QMatrix4x4 projection = m_camera.getProjectionMatrix();
    {
      auto timing = measureRenderStage(RenderStage::Geometry);
      glDisable(GL_SCISSOR_TEST);
      glClearColor(m_backgroundcolor.redF(), m_backgroundcolor.greenF(), m_backgroundcolor.blueF(),
                   m_backgroundcolor.alphaF());
      glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
      if (renderOptions().geometry) {
        glEnable(GL_BLEND);
        m_program->bind();
        m_program->setUniformValue("model", QMatrix4x4());
        paintCoordinateGeometry();
        m_program->release();
      }
    }

    if (renderOptions().text) {
      auto timing = measureRenderStage(RenderStage::Text);
      const auto collect = [&](QPainter& painter,QVector<TextRenderer::ScreenLabel>& labels) {
        collectCoordinateText(painter,labels);
      };
      bool rebuilt = false;
      const bool cached = renderOptions().cachedText && m_textLayer &&
          m_textLayer->render(*this, model, projection, collect, rebuilt);
      recordTextCacheState(cached, rebuilt);
      if (!cached) {
        // 显式关闭缓存或纹理不可用时，使用原有文字路径。
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QVector<TextRenderer::ScreenLabel> labels;
        collect(painter,labels);
        for(const auto& label:labels) {
          painter.setFont(label.font); painter.setPen(label.color); painter.drawText(label.baseline,label.text);
        }
      }
    }
  }

  void Coordinate2D::collectCoordinateText(QPainter& painter,QVector<TextRenderer::ScreenLabel>& labels) {
    const auto view=m_camera.getViewMatrix(),projection=m_camera.getProjectionMatrix();
    if(m_nameSystem) m_nameSystem->collect(painter,view,projection,width(),height(),labels);
    if(m_tickSystem) m_tickSystem->collect(painter,view,projection,width(),height(),labels);
  }

  void Coordinate2D::applyTheme(const ChartTheme& theme) {
    if (m_backgroundcolor != theme.background) setBackgroundColor(theme.background);
    auto next = config();
    if (detail::applyCoordinateTheme(next, theme)) setConfig(next);
  }

  void Coordinate2D::setConfig(const Config &config) {
    recordDiagnosticEvent(DiagnosticEvent::CoordinateConfig);
    m_config = config;
    const bool pixelLayout = setupCamera();
    updateAxisSystem();
    updateGridSystem();
    if (!pixelLayout) {
      updateNameSystem();
      updateTickSystem();
    }
    refreshSelectionProjection();
    update();
  }

  void Coordinate2D::setSize(float size) {
    m_config.size = size;
    const bool pixelLayout = setupCamera();
    updateAxisSystem();
    updateGridSystem();
    if (!pixelLayout) {
      updateNameSystem();
      updateTickSystem();
    }
    refreshSelectionProjection();
    update();
  }

  void Coordinate2D::setEnabled(bool enabled) {
    m_config.enabled = enabled;
    update();
  }

  // 轴相关方法
  void Coordinate2D::setAxisEnabled(bool enabled) {
    m_config.axis.enabled = enabled;
    updateAxisSystem();
    update();
  }

  void Coordinate2D::setAxisVisible(char axis, bool visible) {
    if (axis == 'x') {
      m_config.axis.x.visible = visible;
    } else if (axis == 'y') {
      m_config.axis.y.visible = visible;
    }
    updateAxisSystem();
    update();
  }

  void Coordinate2D::setAxisColor(char axis, const QColor &color) {
    QVector4D vColor = QVector4D(color.redF(), color.greenF(), color.blueF(), color.alphaF());
    if (axis == 'x') {
      m_config.axis.x.color = vColor;
    } else if (axis == 'y') {
      m_config.axis.y.color = vColor;
    }
    updateAxisSystem();
    update();
  }

  void Coordinate2D::setAxisThickness(char axis, float thickness) {
    if (axis == 'x') {
      m_config.axis.x.thickness = thickness;
    } else if (axis == 'y') {
      m_config.axis.y.thickness = thickness;
    }
    updateAxisSystem();
    update();
  }

  // 轴名称相关方法
  void Coordinate2D::setAxisNameEnabled(bool enabled) {
    m_config.names.enabled = enabled;
    updateNameSystem();
    update();
  }

  void Coordinate2D::setAxisNameVisible(char axis, bool visible) {
    if (axis == 'x') {
      m_config.names.x.visible = visible;
    } else if (axis == 'y') {
      m_config.names.y.visible = visible;
    }
    updateNameSystem();
    update();
  }

  void Coordinate2D::setAxisName(char axis, const QString &name,
                                 const QString &unit) {
    if (axis == 'x') {
      m_config.names.x.text = name;
      m_config.names.x.unit = unit;
    } else if (axis == 'y') {
      m_config.names.y.text = name;
      m_config.names.y.unit = unit;
    }
    updateNameSystem();
    update();
  }

  void Coordinate2D::setAxisNameLocation(char axis, AxisName::Location location) {
    if (axis == 'x') {
      m_config.names.x.location = location;
    } else if (axis == 'y') {
      m_config.names.y.location = location;
    }
    updateNameSystem();
    update();
  }

  void Coordinate2D::setAxisNameOffset(char axis, const QVector3D &offset) {
    if (axis == 'x') {
      m_config.names.x.offset = offset;
    } else if (axis == 'y') {
      m_config.names.y.offset = offset;
    }
    updateNameSystem();
    update();
  }

  void Coordinate2D::setAxisNameGap(char axis, float gap) {
    if (axis == 'x') {
      m_config.names.x.gap = gap;
    } else if (axis == 'y') {
      m_config.names.y.gap = gap;
    }
    updateNameSystem();
    update();
  }

  void Coordinate2D::setAxisNameStyle(char axis,
                                      const TextRenderer::TextStyle &style) {
    if (axis == 'x') {
      m_config.names.x.style = style;
    } else if (axis == 'y') {
      m_config.names.y.style = style;
    }
    updateNameSystem();
    update();
  }

  // 网格相关方法
  void Coordinate2D::setGridEnabled(bool enabled) {
    m_config.grid.enabled = enabled;
    updateGridSystem();
    update();
  }

  void Coordinate2D::setGridVisible(bool visible) {
    m_config.grid.xy.visible = visible;
    updateGridSystem();
    update();
  }

  void Coordinate2D::setGridColors(const QColor &majorColor,
                                   const QColor &minorColor) {
    QVector4D vMajorColor = QVector4D(majorColor.redF(), majorColor.greenF(),
                                      majorColor.blueF(), majorColor.alphaF());
    QVector4D vMinorColor = QVector4D(minorColor.redF(), minorColor.greenF(),
                                      minorColor.blueF(), minorColor.alphaF());
    m_config.grid.xy.majorColor = vMajorColor;
    m_config.grid.xy.minorColor = vMinorColor;
    updateGridSystem();
    update();
  }

  void Coordinate2D::setGridSpacing(float spacing) {
    m_config.grid.xy.spacing = spacing;
    updateGridSystem();
    update();
  }

  void Coordinate2D::setGridThickness(float thickness) {
    m_config.grid.xy.thickness = thickness;
    updateGridSystem();
    update();
  }

  void Coordinate2D::setGridSineWaveConfig(Grid::SineWaveConfig &config) {
    m_config.grid.xy.sineWave = config;
    updateGridSystem();
    update();
  }

  // 刻度相关方法
  void Coordinate2D::setTicksEnabled(bool enabled) {
    m_config.ticks.enabled = enabled;
    updateTickSystem();
    update();
  }

  void Coordinate2D::setTicksVisible(char axis, bool visible) {
    if (axis == 'x') {
      m_config.ticks.x.visible = visible;
    } else if (axis == 'y') {
      m_config.ticks.y.visible = visible;
    }
    updateTickSystem();
    update();
  }

  void Coordinate2D::setTicksRange(char axis, float min, float max, float step) {
    if (axis == 'x') {
      m_config.ticks.x.range.min = min;
      m_config.ticks.x.range.max = max;
      m_config.ticks.x.range.step = step;
    } else if (axis == 'y') {
      m_config.ticks.y.range.min = min;
      m_config.ticks.y.range.max = max;
      m_config.ticks.y.range.step = step;
    }
    updateTickSystem();
    refreshSelectionProjection();
    update();
  }

  void Coordinate2D::setTicksOffset(char axis, const QVector3D &offset) {
    if (axis == 'x') {
      m_config.ticks.x.offset = offset;
    } else if (axis == 'y') {
      m_config.ticks.y.offset = offset;
    }
    updateTickSystem();
    update();
  }

  void Coordinate2D::setTicksAlignment(char axis, Qt::Alignment alignment) {
    switch (axis) {
      case 'x':
        m_config.ticks.x.alignment = alignment;
        break;
      case 'y':
        m_config.ticks.y.alignment = alignment;
        break;
    }
    updateTickSystem();
    update();
  }

  void Coordinate2D::setTicksStyle(char axis,
                                   const TextRenderer::TextStyle &style) {
    if (axis == 'x') {
      m_config.ticks.x.style = style;
    } else if (axis == 'y') {
      m_config.ticks.y.style = style;
    }
    updateTickSystem();
    update();
  }

  void Coordinate2D::setTicksFormatter(char axis,
                                       std::function<QString(float)> formatter) {
    if (axis == 'x') {
      m_config.ticks.x.formatter = formatter;
    } else if (axis == 'y') {
      m_config.ticks.y.formatter = formatter;
    }
    updateTickSystem();
    update();
  }

  void Coordinate2D::setMargin(float left, float right, float top, float bottom) {
    m_config.margin.left = left;
    m_config.margin.right = right;
    m_config.margin.top = top;
    m_config.margin.bottom = bottom;
    setupCamera();
    refreshSelectionProjection();
    update();
  }

  void Coordinate2D::setDisplayMode(DisplayMode mode) {
    m_config.displayMode = mode;
    setupCamera();
    refreshSelectionProjection();
    update();
  }

  // 更新系统方法
  void Coordinate2D::updateAxisSystem() {
    if (!m_axisSystem) return;
    Axis::Config axisConfig;
    axisConfig.length = m_config.size;
    if (m_config.axis.enabled) {
      // X轴配置
      axisConfig.xAxisVisible = m_config.axis.x.visible;
      axisConfig.xAxisColor = m_config.axis.x.color;
      axisConfig.xAxisThickness = m_config.axis.x.thickness;
      // Y轴配置
      axisConfig.yAxisVisible = m_config.axis.y.visible;
      axisConfig.yAxisColor = m_config.axis.y.color;
      axisConfig.yAxisThickness = m_config.axis.y.thickness;
      // 禁用Z轴
      axisConfig.zAxisVisible = false;
    }

    m_axisSystem->setConfig(axisConfig);
  }

  void Coordinate2D::setCustomTicks(const QVector<AxisTicks::Tick>& x,const QVector<AxisTicks::Tick>& y) {
    if (m_config.ticks.x.customTicks==x && m_config.ticks.y.customTicks==y) return;
    m_config.ticks.x.customTicks=x; m_config.ticks.y.customTicks=y;
    updateTickSystem(); updateGridSystem(); update();
  }

  void Coordinate2D::updateGridSystem() {
    if (!m_gridSystem) return;
    Grid::Config gridConfig;
    gridConfig.size = m_config.size;
    if (m_config.grid.enabled) {
      // XY平面网格配置
      gridConfig.xy = {
        m_config.grid.xy.visible,
        m_config.grid.xy.thickness,
        m_config.grid.xy.spacing,
        m_config.grid.xy.majorColor,
        m_config.grid.xy.minorColor
      };

      gridConfig.xy.sineWave = m_config.grid.xy.sineWave;
      const auto positions=[this](const QVector<AxisTicks::Tick>& ticks) {
        QVector<float> result; result.reserve(ticks.size());
        for (const auto& tick:ticks) result.append(tick.position*m_config.size);
        return result;
      };
      if (m_config.ticks.x.customTicks) gridConfig.xy.positions1=positions(*m_config.ticks.x.customTicks);
      if (m_config.ticks.y.customTicks) gridConfig.xy.positions2=positions(*m_config.ticks.y.customTicks);
      layoutGrid(gridConfig);
      //禁用XZ和YZ平面网格
      gridConfig.xz.visible = false;
      gridConfig.yz.visible = false;
    }

    m_gridSystem->setConfig(gridConfig);
  }

  void Coordinate2D::updateNameSystem() {
    if (applyPlotRect()) {
      // 坐标单位也可能影响主刻度间隔。
      updateGridSystem();
      refreshSelectionProjection();
      return;
    }
    updateCoordinateLayout();
    if (!m_nameSystem) return;

    AxisName::Config nameConfig;
    nameConfig.size = m_config.size;

    if (m_config.names.enabled) {
      // X轴名称默认偏移
      nameConfig.x = m_config.names.x;
      nameConfig.x.offset = m_config.names.x.offset;

      // Y轴名称默认偏移
      nameConfig.y = m_config.names.y;
      nameConfig.y.offset = m_config.names.y.offset;

      // 禁用Z轴名称
      nameConfig.z.visible = false;
    }

    if (m_textLayer && !sameAxisNameLayout(m_nameSystem->config(), nameConfig)) m_textLayer->invalidate();
    m_nameSystem->setConfig(nameConfig);
  }

  void Coordinate2D::updateTickSystem() {
    if (applyPlotRect()) {
      updateGridSystem();
      refreshSelectionProjection();
      return;
    }
    updateCoordinateLayout();
    if (!m_tickSystem) return;

    AxisTicks::Config tickConfig;
    tickConfig.size = m_config.size;

    if (m_config.ticks.enabled) {
      // X轴刻度配置
      tickConfig.x = m_config.ticks.x;
      // 移除与轴线可见性的绑定
      tickConfig.x.visible = m_config.ticks.x.visible;
      tickConfig.x.offset = m_config.ticks.x.offset;
      tickConfig.x.alignment = Qt::AlignHCenter | Qt::AlignTop;

      // Y轴刻度配置
      tickConfig.y = m_config.ticks.y;
      // 移除与轴线可见性的绑定
      tickConfig.y.visible = m_config.ticks.y.visible;
      tickConfig.y.offset = m_config.ticks.y.offset;
      tickConfig.y.alignment = Qt::AlignVCenter | Qt::AlignRight;

      // 禁用Z轴刻度
      tickConfig.z.visible = false;
    }

    if (canReuseGeneratedTicks(m_tickSystem->config(), tickConfig)) return;
    if (m_textLayer) m_textLayer->invalidate();
    m_tickSystem->setConfig(tickConfig);
  }
} // namespace ProGraphics

#include "prographics/charts/coordinate/grid.h"

namespace ProGraphics {
  namespace {
    Line2D& nextGridLine(std::vector<std::shared_ptr<Line2D>>& lines,size_t& used) {
      if(used==lines.size()) lines.push_back(std::make_shared<Line2D>());
      auto& line=*lines[used++]; line.setVisible(true); return line;
    }
    void finishGridLines(std::vector<std::shared_ptr<Line2D>>& lines,size_t used) {
      for(size_t i=used;i<lines.size();++i) lines[i]->setVisible(false);
      // 留住常用容量；从极密网格切回稀疏网格后不永久持有全部历史对象。
      const size_t retained=std::max(size_t(256),used*2);
      if(lines.size()>retained) lines.resize(retained);
    }
  }
  Grid::SineWaveConfig::SineWaveConfig()
    : visible(false),
      thickness(2.0f),
      color(0.96f, 0.96f, 0.96f, 0.8f),
      amplitude(1.0f) {
  }

  Grid::SineWaveConfig::SineWaveConfig(bool visible, float thickness, const QVector4D &color, float amplitude)
    : visible(visible),
      thickness(thickness),
      color(color),
      amplitude(amplitude) {
  }

  Grid::SineWaveConfig::SineWaveConfig(bool visible, const QVector4D &color) : SineWaveConfig(visible, 2.0f, color, 1.0f) {
  }

  // Grid::PlaneConfig 构造函数实现
  Grid::PlaneConfig::PlaneConfig()
    : visible(true),
      thickness(1.0f),
      spacing(1.0f),
      majorColor(0.5f, 0.5f, 0.5f, 0.5f),
      minorColor(0.3f, 0.3f, 0.3f, 0.3f),
      sineWave() {
  }

  Grid::PlaneConfig::PlaneConfig(bool visible, float thickness, float spacing, const QVector4D &majorColor,
                                 const QVector4D &minorColor)
    : visible(visible),
      thickness(thickness),
      spacing(spacing),
      majorColor(majorColor),
      minorColor(minorColor),
      sineWave() {
  }

  // Grid::Config 构造函数实现
  Grid::Config::Config()
    : size(5.0f),
      xy(true, 1.0f, 1.0f, QVector4D(0.7f, 0.7f, 0.7f, 0.6f), QVector4D(0.6f, 0.6f, 0.6f, 0.3f)),
      xz(true, 1.0f, 1.0f, QVector4D(0.7f, 0.7f, 0.7f, 0.6f), QVector4D(0.6f, 0.6f, 0.6f, 0.3f)),
      yz(true, 1.0f, 0.5f, QVector4D(0.7f, 0.7f, 0.7f, 0.6f), QVector4D(0.6f, 0.6f, 0.6f, 0.3f)) {
  }

  Grid::Config::Config(float size) : size(size) {
    xy = PlaneConfig(true, 1.0f, 1.0f, QVector4D(0.7f, 0.7f, 0.7f, 0.6f), QVector4D(0.6f, 0.6f, 0.6f, 0.3f));
    xz = PlaneConfig(true, 1.0f, 1.0f, QVector4D(0.7f, 0.7f, 0.7f, 0.6f), QVector4D(0.6f, 0.6f, 0.6f, 0.3f));
    yz = PlaneConfig(true, 1.0f, 0.5f, QVector4D(0.7f, 0.7f, 0.7f, 0.6f), QVector4D(0.6f, 0.6f, 0.6f, 0.3f));
  }


  Grid::Grid() {
    m_batchRenderer = std::make_unique<Primitive2DBatch>();

    // 设置默认配置
    Config defaultConfig;
    defaultConfig.xy.sineWave.visible = true;
    defaultConfig.xz.sineWave.visible = true;
    defaultConfig.yz.sineWave.visible = false;
    setConfig(defaultConfig);
  }

  Grid::~Grid() { cleanup(); }

  void Grid::initialize() {
    if (m_initialized)
      return;

    updateGrids();
    updateBatch();
    m_initialized = true;
  }

  void Grid::cleanup() {
    m_initialized = false;
    m_batchRenderer.reset();
    m_xyGridLines.clear();
    m_xzGridLines.clear();
    m_yzGridLines.clear();
  }

  void Grid::render(const QMatrix4x4 &projection, const QMatrix4x4 &view) {
    if (!m_initialized)
      return;

    if (m_batchDirty) {
      updateGrids();
      updateBatch();
    }

    m_batchRenderer->draw(projection, view);
  }

  void Grid::setConfig(const Config &config) {
    // 自定义位置可能仍与调用方共享可写存储，不能据此断定已上传的顶点未变。
    const auto regular = [](const PlaneConfig& plane) { return !plane.positions1 && !plane.positions2; };
    if (m_initialized && !m_batchDirty && regular(config.xy) && regular(config.xz) &&
        regular(config.yz) && m_config == config) return;
    m_config = config;
    // Primitive2D 构造时会初始化 GL 函数；配置可在鼠标事件中更新，几何在当前 GL 绘制中再重建。
    m_batchDirty = true;
  }

  void Grid::generateGridLines(std::vector<std::shared_ptr<Line2D> > &lines,
                               const QVector3D &planeNormal,
                               const PlaneConfig &planeConfig) {
    if (!planeConfig.visible) {
      finishGridLines(lines,0);
      return;
    }
    size_t used=0;

    // 确定平面的两个方向向量
    QVector3D dir1, dir2;
    if (planeNormal == QVector3D(0, 0, 1)) {
      // XY平面
      dir1 = QVector3D(1, 0, 0);
      dir2 = QVector3D(0, 1, 0);
    } else if (planeNormal == QVector3D(0, 1, 0)) {
      // XZ平面
      dir1 = QVector3D(1, 0, 0);
      dir2 = QVector3D(0, 0, 1);
    } else {
      // YZ平面
      dir1 = QVector3D(0, 1, 0);
      dir2 = QVector3D(0, 0, 1);
    }

    if (planeConfig.positions1 || planeConfig.positions2) {
      // 同一平面的显式网格使用相同颜色和线宽。保留各端点原顺序，合并为一组独立线段。
      std::vector<QVector3D> points;
      const auto append=[&](const QVector<float>& positions,const QVector3D& direction,const QVector3D& along) {
        for (float pos:positions) {
          if (!std::isfinite(pos) || pos<0 || pos>m_config.size) continue;
          points.push_back(direction*pos);
          points.push_back(direction*pos+along*m_config.size);
        }
      };
      if (planeConfig.positions1) append(*planeConfig.positions1,dir1,dir2);
      if (planeConfig.positions2) append(*planeConfig.positions2,dir2,dir1);
      if (!points.empty()) {
        auto& line=nextGridLine(lines,used);
        line.setLines(points);
        line.setColor(planeConfig.majorColor);
        Primitive2DStyle style; style.lineWidth=planeConfig.thickness;
        line.setStyle(style);
      }
      finishGridLines(lines,used);
      return;
    }

    // setPoints 不会清除批量端点；切回普通网格前恢复首条线的单线模式。
    if (!lines.empty()) lines.front()->setLines({});

    // 只生成第一象限的网格
    float spacing = planeConfig.spacing;
    int lineCount = static_cast<int>(m_config.size / spacing);

    // 生成平行于dir1方向的线
    for (int i = 0; i <= lineCount; ++i) {
      auto& line=nextGridLine(lines,used);
      float pos = i * spacing;

      // 判断是否为主网格线
      bool isMajor = std::abs(std::fmod(pos, 1.0f)) < 0.001f;
      QVector4D color = isMajor ? planeConfig.majorColor : planeConfig.minorColor;

      QVector3D start = QVector3D(0, 0, 0) + dir1 * pos;
      QVector3D end = dir2 * m_config.size + dir1 * pos;

      line.setPoints(start, end);
      line.setColor(color);

      Primitive2DStyle style;
      style.lineWidth =
          isMajor ? planeConfig.thickness : planeConfig.thickness * 0.5f;
      line.setStyle(style);
    }

    // 生成平行于dir2方向的线
    for (int i = 0; i <= lineCount; ++i) {
      auto& line=nextGridLine(lines,used);
      float pos = i * spacing;

      bool isMajor = std::abs(std::fmod(pos, 1.0f)) < 0.001f;
      QVector4D color = isMajor ? planeConfig.majorColor : planeConfig.minorColor;

      QVector3D start = QVector3D(0, 0, 0) + dir2 * pos;
      QVector3D end = dir1 * m_config.size + dir2 * pos;

      line.setPoints(start, end);
      line.setColor(color);

      Primitive2DStyle style;
      style.lineWidth =
          isMajor ? planeConfig.thickness : planeConfig.thickness * 0.5f;
      line.setStyle(style);
    }
    finishGridLines(lines,used);
  }


  void Grid::generateSineWave(std::vector<std::shared_ptr<Line2D> > &lines,
                              const QVector3D &planeNormal,
                              const SineWaveConfig &config,
                              float size) {
    if (!config.visible) {
      finishGridLines(lines,0);
      return;
    }

    size_t used=0;
    const int segments = 100; // 增加分段数以获得更平滑的曲线

    // 确定平面的两个方向向量
    QVector3D dir1, dir2;
    if (planeNormal == QVector3D(0, 0, 1)) {
      // XY平面
      dir1 = QVector3D(1, 0, 0);
      dir2 = QVector3D(0, 1, 0);
    } else if (planeNormal == QVector3D(0, 1, 0)) {
      // XZ平面
      dir1 = QVector3D(1, 0, 0);
      dir2 = QVector3D(0, 0, 1);
    } else {
      // YZ平面
      dir1 = QVector3D(0, 1, 0);
      dir2 = QVector3D(0, 0, 1);
    }

    for (int i = 0; i < segments; ++i) {
      float t1 = static_cast<float>(i) / segments;
      float t2 = static_cast<float>(i + 1) / segments;

      // x坐标从0到size
      float x1 = size * t1;
      float x2 = size * t2;

      // y坐标在[0, size]范围内变化
      // 将sin的[-1,1]范围映射到[0,size]范围
      float s1 = (sin(2 * M_PI * t1) + 1) * 0.5f * size; // 将[-1,1]映射到[0,size]
      float s2 = (sin(2 * M_PI * t2) + 1) * 0.5f * size;

      QVector3D start = dir1 * x1 + dir2 * s1;
      QVector3D end = dir1 * x2 + dir2 * s2;

      auto& line=nextGridLine(lines,used);
      line.setPoints(start, end);
      line.setColor(config.color);

      Primitive2DStyle style;
      style.lineWidth = config.thickness;
      line.setStyle(style);
    }
    finishGridLines(lines,used);
  }

  void Grid::updateGrids() {
    // 更新XY平面网格
    generateGridLines(m_xyGridLines, QVector3D(0, 0, 1), m_config.xy);

    // 更新XZ平面网格
    generateGridLines(m_xzGridLines, QVector3D(0, 1, 0), m_config.xz);

    // 更新YZ平面网格
    generateGridLines(m_yzGridLines, QVector3D(1, 0, 0), m_config.yz);

    // 更新正弦波
    generateSineWave(m_xySineWaveLines, QVector3D(0, 0, 1), m_config.xy.sineWave, m_config.size);
    generateSineWave(m_xzSineWaveLines, QVector3D(0, 1, 0), m_config.xz.sineWave, m_config.size);
    generateSineWave(m_yzSineWaveLines, QVector3D(1, 0, 0), m_config.yz.sineWave, m_config.size);

    m_batchDirty = true;
  }

  void Grid::updateBatch() {
    if (!m_batchRenderer)
      return;
    m_batchRenderer->begin();

    // 背景面和网格共用坐标变换、顶点缓冲和批次，先画面再画边。
    m_batchRenderer->setSeparateAlphaBlend(false);
    const auto fill = [&](const PlaneConfig& plane, QVector3D u, QVector3D v) {
      const auto& c = plane.fillColor;
      if (!plane.visible || c.w() <= 0.0f) return;
      m_batchRenderer->setSeparateAlphaBlend(true);
      std::vector<float> vertices;
      vertices.reserve(6 * 7);
      for (const auto& p : {QVector3D(), u, u + v, QVector3D(), u + v, v}) {
        vertices.insert(vertices.end(), {p.x(), p.y(), p.z(), c.x(), c.y(), c.z(), c.w()});
      }
      m_batchRenderer->add(vertices, 6, GL_TRIANGLES);
    };
    const QVector3D x(m_config.size, 0, 0), y(0, m_config.size, 0), z(0, 0, m_config.size);
    fill(m_config.xy, x, y);
    fill(m_config.yz, y, z);
    fill(m_config.xz, x, z);

    // 添加所有可见的网格线到批处理中
    // 每条线只有两个端点，按原叠色顺序先写三面网格，再写正弦波。
    const auto groups = {&m_xyGridLines, &m_xzGridLines, &m_yzGridLines,
                         &m_xySineWaveLines, &m_xzSineWaveLines, &m_yzSineWaveLines};
    size_t capacity = 0;
    for (const auto* group : groups) capacity += group->size();
    std::vector<float> vertices;
    vertices.reserve(capacity * 2 * 7);
    for (const auto* group : groups) {
      // 显式位置合并在首个 Line2D，普通网格和正弦波仍直接取单线端点。
      if ((group==&m_xyGridLines && (m_config.xy.positions1 || m_config.xy.positions2)) ||
          (group==&m_xzGridLines && (m_config.xz.positions1 || m_config.xz.positions2)) ||
          (group==&m_yzGridLines && (m_config.yz.positions1 || m_config.yz.positions2))) {
        if (!group->empty() && group->front()->isVisible()) {
          if (vertices.empty()) group->front()->getVertexData(vertices);
          else {
            std::vector<float> packed;
            group->front()->getVertexData(packed);
            vertices.insert(vertices.end(),packed.begin(),packed.end());
          }
        }
        continue;
      }
      for (const auto& line : *group) {
        if (!line->isVisible()) continue;
        const auto& a = line->start();
        const auto& b = line->end();
        const auto c = line->color();
        vertices.insert(vertices.end(), {
            a.x(), a.y(), a.z(), c.x(), c.y(), c.z(), c.w(),
            b.x(), b.y(), b.z(), c.x(), c.y(), c.z(), c.w()});
      }
    }
    if (!vertices.empty())
      m_batchRenderer->add(vertices, static_cast<int>(vertices.size() / 7), GL_LINES);

    m_batchRenderer->end();
    m_batchDirty = false;
  }
} // namespace ProGraphics

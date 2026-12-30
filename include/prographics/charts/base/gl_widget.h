#pragma once
#include "prographics/charts/chart_theme.h"
#include "prographics/prographics_export.h"
#include <QOpenGLBuffer>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLTexture>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>
#include <QSurfaceFormat>
#include <qelapsedtimer.h>
#include <array>
#include <cstddef>
#include <optional>

namespace ProGraphics {
  namespace detail { struct ReportRenderer; }
  /**
   * 专用于本库 QOpenGLWidget 的表面格式：OpenGL 4.1 Core、无多重采样（GL_POINTS 为矩形、开销低）。
   * 在图表构造函数中对此控件调用 setFormat(chartSurfaceFormat()) 即可，无需在 main 里 setDefaultFormat 连累整个进程。
   */
  [[nodiscard]] PROGRAPHICS_EXPORT QSurfaceFormat chartSurfaceFormat();

  class PROGRAPHICS_EXPORT BaseGLWidget : public QOpenGLWidget, protected QOpenGLFunctions {
    Q_OBJECT

  public:
    explicit BaseGLWidget(QWidget *parent = nullptr);

    ~BaseGLWidget() override;

    /// 在所属线程应用主题。未设置时保留旧版样式。无效主题返回 false，已有样式保持不变。
    bool setTheme(const ChartTheme& theme);
    /// 最近一次应用的主题，单独设置的轴样式不回写主题。
    const std::optional<ChartTheme>& theme() const { return m_theme; }

    // 诊断开关不改变数据接收和统计，默认绘制全部层并启用文字缓存。
    struct RenderOptions {
      bool geometry = true;
      bool text = true;
      bool data = true;
      bool referenceLines = true;
      bool cachedText = true;
      bool operator==(const RenderOptions& other) const {
        return geometry == other.geometry && text == other.text && data == other.data &&
            referenceLines == other.referenceLines && cachedText == other.cachedText;
      }
    };
    enum class RenderStage { Geometry, Text, Data, ReferenceLines };
    struct FrameRenderMetrics {
      std::array<qint64, 4> cpuNs{};
      std::array<bool, 4> measured{};
      bool textCacheUsed = false;
      bool textCacheRebuilt = false;
    };
    // 仅启用 render profiling 后累计；读取和重置均在控件所属线程调用，不触发重绘。
    struct RenderDiagnostics {
      quint64 glInitializations = 0, frames = 0;
      quint64 coordinateConfigs = 0, cameraUpdates = 0, animationUpdates = 0;
      quint64 staticSubmissions = 0, staticUploads = 0;
      quint64 textCacheRebuilds = 0, textFallbackFrames = 0;
      qint64 initializeCpuNs = 0, frameCpuNs = 0;
      std::array<qint64, 4> stageCpuNs{};
    };
    void setRenderOptions(const RenderOptions& options) {
      if (m_renderOptions == options) return;
      m_renderOptions = options;
      update();
    }
    const RenderOptions& renderOptions() const { return m_renderOptions; }
    void setRenderProfilingEnabled(bool enabled) {
      m_renderProfiling = enabled;
      resetRenderDiagnostics();
    }
    const FrameRenderMetrics& lastFrameRenderMetrics() const { return m_frameRenderMetrics; }
    const RenderDiagnostics& renderDiagnostics() const { return m_renderDiagnostics; }
    void resetRenderDiagnostics() {
      m_frameRenderMetrics = {};
      m_renderDiagnostics = {};
    }

  signals:
    void themeChanged();

  protected:
    virtual void applyTheme(const ChartTheme&) {}
    void clearChart(const QColor& background);
    double renderPixelRatio() const { return m_reportScale > 0 ? m_reportScale : devicePixelRatioF(); }

    enum class DiagnosticEvent { CoordinateConfig, CameraUpdate, AnimationUpdate, StaticSubmission, StaticUpload };
    void recordDiagnosticEvent(DiagnosticEvent event) {
      if (!m_renderProfiling) return;
      switch (event) {
      case DiagnosticEvent::CoordinateConfig: ++m_renderDiagnostics.coordinateConfigs; break;
      case DiagnosticEvent::CameraUpdate: ++m_renderDiagnostics.cameraUpdates; break;
      case DiagnosticEvent::AnimationUpdate: ++m_renderDiagnostics.animationUpdates; break;
      case DiagnosticEvent::StaticSubmission: ++m_renderDiagnostics.staticSubmissions; break;
      case DiagnosticEvent::StaticUpload: ++m_renderDiagnostics.staticUploads; break;
      }
    }
    class RenderStageScope {
    public:
      RenderStageScope(BaseGLWidget& owner, RenderStage stage)
          : m_owner(owner), m_stage(static_cast<size_t>(stage)), m_enabled(owner.m_renderProfiling) {
        if (m_enabled) m_clock.start();
      }
      ~RenderStageScope() {
        if (!m_enabled) return;
        m_owner.m_frameRenderMetrics.cpuNs[m_stage] += m_clock.nsecsElapsed();
        m_owner.m_frameRenderMetrics.measured[m_stage] = true;
      }
      RenderStageScope(const RenderStageScope&) = delete;
      RenderStageScope& operator=(const RenderStageScope&) = delete;
    private:
      BaseGLWidget& m_owner;
      size_t m_stage;
      bool m_enabled;
      QElapsedTimer m_clock;
    };
    RenderStageScope measureRenderStage(RenderStage stage) { return RenderStageScope(*this, stage); }
    void recordTextCacheState(bool used, bool rebuilt) {
      if (!m_renderProfiling) return;
      m_frameRenderMetrics.textCacheUsed = used;
      m_frameRenderMetrics.textCacheRebuilt = rebuilt;
      if (rebuilt) ++m_renderDiagnostics.textCacheRebuilds;
      if (!used) ++m_renderDiagnostics.textFallbackFrames;
    }

    // OpenGL 基础函数
    void initializeGL() override;

    void paintGL() override;

    void resizeGL(int w, int h) override;

    // 子类需要实现的虚函数
    virtual void initializeGLObjects() = 0;

    virtual void paintGLObjects() = 0;

  protected:
    QOpenGLShaderProgram *m_program;
    QOpenGLVertexArrayObject m_vao;
    QElapsedTimer m_timer;

  private:
    friend struct detail::ReportRenderer;
    QColor m_reportMatte;
    double m_reportScale = 0;
    std::optional<ChartTheme> m_theme;
    RenderOptions m_renderOptions;
    bool m_renderProfiling = false;
    FrameRenderMetrics m_frameRenderMetrics;
    RenderDiagnostics m_renderDiagnostics;
  };
} // namespace ProGraphics

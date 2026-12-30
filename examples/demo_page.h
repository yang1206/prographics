#pragma once
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace ProGraphics {
class BaseGLWidget;
}

// 每页只负责场景数据和交互。布局、导出、参数和源代码入口由示例中心统一提供。
class DemoPage : public QWidget {
    Q_OBJECT
  public:
    explicit DemoPage(QWidget* parent = nullptr);
    void         section(const QString& name);
    void         field(const QString& name, QWidget* input);
    QPushButton* report(ProGraphics::BaseGLWidget* chart, const QString& name = QStringLiteral("导出"));
    void         setOptionsVisible(bool visible);
    bool         isDemoActive() const;
    void         initialize(const QString& name, const QString& file);
    void         setDark(bool dark);
    QHBoxLayout* tools;
    QVBoxLayout* canvas;
    QVBoxLayout* options;
    QHBoxLayout* exports;
    QLabel*      tip;
    QPushButton* settings;
  signals:
    void activeChanged(bool active);

  protected:
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

  private:
    QLabel*  title;
    QWidget* preview;
};

#pragma once
#include <QHash>
#include <QMainWindow>

class DemoPage;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;

class MainWindow final : public QMainWindow {
  public:
    MainWindow();
    MainWindow(const QString& firstPage, quint32 waveformSeed);
    void      openPage(const QString& id);
    DemoPage* currentPage() const;

  protected:
    void resizeEvent(QResizeEvent* event) override;

  private:
    void                         applyTheme(bool dark);
    void                         updateNavigation();
    QStackedWidget*              stack;
    QWidget*                     sidebar;
    QLineEdit*                   search;
    QPushButton*                 theme;
    QPushButton*                 brand;
    QList<QLabel*>               headings;
    QHash<QString, QPushButton*> buttons;
    QHash<QString, DemoPage*>    pages;
    bool                         dark = false;
    const quint32                seed;
};

#pragma once
#include <QHash>
#include <QMainWindow>

class DemoPage;
class QListWidget;
class QListWidgetItem;
class QLineEdit;
class QToolButton;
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
    void                             applyTheme(bool dark);
    void                             updateNavigation();
    QStackedWidget*                  stack;
    QWidget*                         sidebar;
    QLineEdit*                       search;
    QToolButton*                     theme;
    QToolButton*                     brand;
    QListWidget*                     navigation;
    QListWidgetItem*                 emptySearch;
    QList<QListWidgetItem*>          headings;
    QHash<QString, QListWidgetItem*> items;
    QHash<QString, DemoPage*>        pages;
    bool                             dark = false;
    const quint32                    seed;
};

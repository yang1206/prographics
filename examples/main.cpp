#include "gallery_application.h"
#include "mainwindow.h"

int main(int argc, char* argv[]) {
    ProGraphics::Demo::prepareGraphics();
    QApplication app(argc, argv);
    ProGraphics::Demo::applyGalleryStyle(app);
    MainWindow window;
    window.show();
    return app.exec();
}

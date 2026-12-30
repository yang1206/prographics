#include "prographics/utils/orbit_controls.h"
#include <QGuiApplication>
#include <QLineF>
#include <QScopedValueRollback>
#include <cstdlib>
#include <iostream>

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "line " << __LINE__ << ": " << #expression << '\n'; std::exit(EXIT_FAILURE); \
} } while (false)

// Identify the timer delivering updated() without exposing private state or
// assuming a particular screen refresh rate.
class TimerProbe : public QGuiApplication {
public:
    using QGuiApplication::QGuiApplication;
    QTimer* current = nullptr;
    bool notify(QObject* receiver, QEvent* event) override {
        if (event->type() != QEvent::Timer) return QGuiApplication::notify(receiver, event);
        QScopedValueRollback<QTimer*> guard(current, qobject_cast<QTimer*>(receiver));
        return QGuiApplication::notify(receiver, event);
    }
};

int main(int argc, char** argv) {
    TimerProbe app(argc, argv);
    using namespace ProGraphics;
    Camera camera;
    OrbitControls controls(&camera);
    QTimer* timer = nullptr;
    QEventLoop loop;
    controls.handleWheel(120);
    const auto first = QObject::connect(&controls, &OrbitControls::updated, [&] {
        timer = app.current;
        controls.disable();
        loop.quit();
    });
    QTimer::singleShot(3000, &loop, &QEventLoop::quit);
    loop.exec();
    QObject::disconnect(first);
    CHECK(timer && !timer->isActive());
    const auto paused = controls.state().zoomVelocity;
    controls.disable();
    controls.handleWheel(-120);
    CHECK(controls.state().zoomVelocity == paused);
    controls.enable();
    controls.enable();
    CHECK(timer->isActive());

    // Exercise reentrant disable from input as well as from a timer callback.
    controls.disable();
    CHECK(!timer->isActive());
    controls.enable();
    const auto onInput = QObject::connect(&controls, &OrbitControls::updated, &controls, &OrbitControls::disable);
    controls.handleMouseMove({20, 15}, Qt::LeftButton);
    CHECK(!timer->isActive());
    QObject::disconnect(onInput);
    controls.enable();
    CHECK(timer->isActive());
    for (int i = 0; i < 150 && timer->isActive(); ++i)
        CHECK(QMetaObject::invokeMethod(&controls, "updateMotion", Qt::DirectConnection));
    CHECK(!timer->isActive());
    CHECK(controls.state().zoomVelocity < paused);
    CHECK(controls.state().rotationVelocity.lengthSquared() <= 0.0001f);
    controls.disable();
    controls.enable();
    CHECK(!timer->isActive());

    // A grab cancels residual wheel and rotation motion. Holding still and
    // releasing must not reapply the last delta, even on the next timer tick.
    controls.setViewportSize({800, 400});
    controls.handleWheel(1);
    controls.handleMouseMove({36, 28}, Qt::LeftButton);
    CHECK(timer->isActive());
    controls.handleMousePress({200, 160}, Qt::RightButton);
    CHECK(!timer->isActive());
    const auto view = camera.getViewMatrix();
    controls.handleMouseMove({201, 160}, Qt::RightButton);
    CHECK(controls.panOffset() == QPointF(1. / 800, 0));
    controls.handleMouseMove({320, 120}, Qt::RightButton);
    CHECK(QLineF(controls.panOffset(), QPointF(.15, -.10)).length() < 1e-9);
    const auto held = controls.projectionMatrix();
    CHECK(QMetaObject::invokeMethod(&controls, "updateMotion", Qt::DirectConnection));
    CHECK(controls.projectionMatrix() == held);
    controls.handleMouseRelease(Qt::RightButton);
    CHECK(QMetaObject::invokeMethod(&controls, "updateMotion", Qt::DirectConnection));
    CHECK(controls.projectionMatrix() == held && camera.getViewMatrix() == view);
    CHECK(!timer->isActive());
    controls.enableButton(Qt::RightButton, false);
    controls.handleMousePress({80, 70}, Qt::RightButton);
    controls.handleMouseMove({100, 80}, Qt::RightButton);
    CHECK(controls.projectionMatrix() == held);

    // Standalone controls still support world-unit panning without changing zoom.
    controls.enableButton(Qt::RightButton, true);
    controls.setViewportSize({});
    controls.setPanOffset({});
    const auto radius = camera.getOrbitRadius();
    const auto center = camera.getPivotPoint();
    controls.handleMousePress({0, 0}, Qt::RightButton);
    controls.handleMouseMove({100, 20}, Qt::RightButton);
    const auto shift = view.mapVector(camera.getPivotPoint() - center);
    CHECK((shift - QVector3D(-1, .2f, 0)).length() < 1e-5f);
    CHECK(camera.getOrbitRadius() == radius && !timer->isActive());
}

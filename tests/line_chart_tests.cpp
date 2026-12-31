#include "prographics/charts/line/line_chart.h"
#include <QApplication>
#include <QAction>
#include <QToolBar>
#include <QToolButton>
#include <QMouseEvent>
#include <QImage>
#include <QKeyEvent>
#include <QLayout>
#include <QTimer>
#include <QWheelEvent>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

using ProGraphics::LineChart;
#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; std::exit(1); } } while (false)
void near(double a, double b, double tolerance = 1e-6) { CHECK(std::isfinite(a) && std::abs(a-b) < tolerance); }
void mouse(LineChart& c, QEvent::Type type, QPointF p, Qt::MouseButton button,
           Qt::MouseButtons buttons, Qt::KeyboardModifiers mods = {}) {
    QMouseEvent e(type, p, c.mapToGlobal(p), button, buttons, mods);
    QApplication::sendEvent(&c, &e);
}
void wheel(LineChart& c, QPointF p, Qt::KeyboardModifiers mods = {}) {
    QWheelEvent e(p, c.mapToGlobal(p), {}, {0,120}, {}, mods, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&c, &e);
}
void testLegendButtons() {
    LineChart chart;
    chart.resize(900,480);
    auto cfg=chart.config();
    cfg.ticks.x.style.color=QColor("#465670");
    chart.setConfig(cfg);
    QVector<LineChart::Series> batch(8);
    for (int i=0;i<8;++i) {
        auto& s=batch[i];
        s.id=QStringLiteral("CH%1").arg(i+1);
        s.color=QColor::fromHsv(40*i,190,220);
        s.y={0,1};
    }
    CHECK(chart.setSeries(batch));
    chart.setLegendEnabled(true);
    auto* bar=chart.findChild<QToolBar*>();
    CHECK(bar && bar->actions().size()==8);
    auto* action=bar->actions().at(2);
    auto* button=qobject_cast<QToolButton*>(bar->widgetForAction(action));
    CHECK(button && button->isChecked() && button->cursor().shape()==Qt::PointingHandCursor);
    const auto shown=action->icon().pixmap(bar->iconSize()).toImage();
    const auto tip=action->toolTip();
    button->click();
    CHECK(!button->isChecked() && action->toolTip()!=tip);
    CHECK(shown!=action->icon().pixmap(bar->iconSize()).toImage());
    const auto checkLegendFits=[&] {
        bar->layout()->activate();
        CHECK(bar->height()>=bar->sizeHint().height());
        CHECK(bar->geometry().bottom()<chart.plotRect().top());
        for (auto* item:bar->actions()) {
            auto* widget=bar->widgetForAction(item);
            CHECK(widget && !widget->isHidden() && bar->rect().contains(widget->geometry()));
        }
    };
    CHECK(!bar->grab().isNull());
    checkLegendFits();
    // 模拟宿主样式要求的按钮高度大于默认图例高度。
    button->setMinimumHeight(bar->height()+8);
    CHECK(chart.setXRange({0,2}));
    checkLegendFits();
    CHECK(chart.setSeries(batch) && !button->isChecked());
    CHECK(chart.setSeriesVisible("CH3",false) && !button->isEnabled());
    CHECK(chart.setSeriesVisible("CH3",true) && !button->isChecked());
    button->click();
    CHECK(button->isChecked() && action->toolTip()==tip);

    // A filter selects IDs, not button order. Retained actions keep their state.
    button->click();
    chart.setLegendEnabled(true, {"CH7","CH3","CH7","ch1","missing"});
    CHECK(bar->actions().size()==2 && bar->actions().front()==action);
    CHECK(bar->actions().back()->objectName()=="legend.CH7");
    CHECK(chart.setSeries(batch) && !action->isChecked());
    CHECK(bar->actions().size()==2);
    chart.setLegendEnabled(true, {});
    CHECK(chart.setSeries(batch) && bar->actions().isEmpty());
    chart.setLegendEnabled(true);
    CHECK(bar->actions().size()==batch.size());
    for (int i=0;i<batch.size();++i)
        CHECK(bar->actions().at(i)->objectName()=="legend."+batch.at(i).id);
}

void testLightweightLegend() {
    LineChart chart;
    chart.resize(900, 480);
    chart.setLegendStyle(LineChart::LegendStyle::Lightweight);
    chart.setLegendTitle(QStringLiteral("波形显示"));
    chart.setLegendCountVisible(true);
    chart.setLegendEnabled(true, {"A", "B", "C", "A", "missing"});
    QVector<LineChart::Series> data(4);
    for (int i = 0; i < data.size(); ++i) {
        data[i].id = QString(QChar('A' + i));
        data[i].y  = {double(i), double(i + 1)};
    }
    const QStringList initial{"A", "B", "C"}, pair{"A", "C"};
    // 注册顺序与显式顺序不同，且有只在后续快照中出现的序列。
    CHECK(chart.setSeries({data[2]}) && chart.setSeries({data[1], data[0]}));
    CHECK(chart.visibleLegendIds() == initial);
    CHECK(chart.setSeries(data) && chart.visibleLegendIds() == initial);
    auto* bar = chart.findChild<QToolBar*>();
    CHECK(bar && bar->actions().size() == 3);
    const auto button = [&](const QString& id) {
        auto* action = bar->findChild<QAction*>("legend." + id);
        auto* item   = action ? qobject_cast<QToolButton*>(bar->widgetForAction(action)) : nullptr;
        CHECK(item && item->focusPolicy() == Qt::StrongFocus);
        return item;
    };
    int notifications = 0;
    QObject::connect(&chart, &LineChart::legendVisibilityChanged, [&](const QStringList& ids) {
        CHECK(ids == chart.visibleLegendIds());
        ++notifications;
    });
    const auto plot = chart.plotRect();
    chart.setVisibleLegendIds({"C", "missing", "C", "D", "A"});
    chart.setVisibleLegendIds(pair);
    CHECK(notifications == 1 && chart.visibleLegendIds() == pair && !button("B")->isChecked());
    CHECK(chart.setSeriesVisible("C", false) && !button("C")->isEnabled());
    CHECK(chart.visibleLegendIds() == pair && notifications == 1);
    CHECK(chart.setSeries({}) && chart.setSeries({data[2], data[0]}) && chart.setSeries(data));
    CHECK(button("C")->isEnabled() && !button("B")->isChecked() && notifications == 1);
    const QStringList reverse{"C", "B", "A"}, reversePair{"C", "A"};
    chart.setLegendEnabled(true, {"C", "B", "C", "A", "missing"});
    CHECK(notifications == 1 && chart.visibleLegendIds() == reversePair && !button("B")->isChecked());
    const auto actions = bar->actions();
    auto* retained = button("C");
    for (int i = 0; i < 5; ++i) {
        CHECK(chart.setSeries({data[1], data[2], data[0]}));
        CHECK(bar->actions() == actions && button("C") == retained && notifications == 1);
    }
    CHECK(chart.setSeries(data));

    const auto key = [&](const QString& id, int code, Qt::KeyboardModifiers modifiers = {}) {
        QKeyEvent press(QEvent::KeyPress, code, modifiers), release(QEvent::KeyRelease, code, modifiers);
        QApplication::sendEvent(button(id), &press);
        QApplication::sendEvent(button(id), &release);
    };
    const auto click = [&](const QString& id, bool twice) {
        auto* item = button(id);
        const auto pos = QPointF(item->rect().center());
        const auto send = [&](QEvent::Type type) {
            QMouseEvent event(type, pos, item->mapToGlobal(pos), Qt::LeftButton,
                              type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
            QApplication::sendEvent(item, &event);
        };
        const auto before = notifications;
        send(QEvent::MouseButtonPress);
        send(QEvent::MouseButtonRelease);
        CHECK(notifications == before);
        if (twice) {
            send(QEvent::MouseButtonDblClick);
            send(QEvent::MouseButtonRelease);
        }
    };
    click("B", true);
    CHECK(notifications == 2 && chart.visibleLegendIds() == QStringList{"B"});
    chart.setLegendEnabled(true, initial);
    CHECK(notifications == 2 && chart.visibleLegendIds() == QStringList{"B"});
    chart.setVisibleLegendIds(chart.visibleLegendIds());
    CHECK(chart.setSeries(data));
    key("C", Qt::Key_Return, Qt::ShiftModifier);
    CHECK(notifications == 3 && chart.visibleLegendIds() == QStringList{"C"});
    click("C", true);
    CHECK(notifications == 4 && chart.visibleLegendIds() == pair);
    key("A", Qt::Key_Space);
    key("C", Qt::Key_Return);
    CHECK(notifications == 6 && chart.visibleLegendIds().isEmpty());
    key("A", Qt::Key_Enter, Qt::ShiftModifier);
    key("A", Qt::Key_Enter, Qt::ShiftModifier);
    CHECK(notifications == 8 && chart.visibleLegendIds().isEmpty());
    CHECK(chart.plotRect() == plot);
    chart.fitToData();
    CHECK(chart.yRange().min > 2.0); // 不参与图例的 D 仍可绘制。

    // 重排时取消延迟单击，不能误切换移动后占据该位置的项。
    click("A", false);
    chart.setLegendEnabled(true, reverse);
    click("C", false);
    QEventLoop loop;
    QTimer::singleShot(QApplication::doubleClickInterval() + 80, &loop, &QEventLoop::quit);
    loop.exec();
    CHECK(notifications == 9 && chart.visibleLegendIds() == QStringList{"C"});
    click("B", true);
    chart.setLegendEnabled(true, {"A", "C"});
    CHECK(notifications == 11 && chart.visibleLegendIds() == QStringList{"C"});
    chart.setLegendEnabled(true, initial);
    CHECK(notifications == 12 && button("B")->isChecked() && !button("A")->isChecked());
    CHECK(chart.visibleLegendIds() == QStringList({"B", "C"}));
    chart.setLegendStyle(LineChart::LegendStyle::Classic);
    chart.setLegendEnabled(true, reverse);
    CHECK(notifications == 12 && chart.visibleLegendIds() == QStringList({"B", "C"}));
    chart.setLegendStyle(LineChart::LegendStyle::Lightweight);
    CHECK(!button("A")->isChecked() && chart.visibleLegendIds() == QStringList({"C", "B"}) && notifications == 12);
    chart.setVisibleLegendIds({});
    CHECK(notifications == 13 && chart.visibleLegendIds().isEmpty());
    chart.clear();
    CHECK(chart.setSeries(data) && chart.visibleLegendIds() == reverse);
    chart.setLegendEnabled(false);
    CHECK(chart.visibleLegendIds().isEmpty() && notifications == 15);
}

void testSeriesLookup() {
    LineChart chart;
    QVector<LineChart::Series> batch(3);
    for (int i=0;i<batch.size();++i) {
        batch[i].id=QString::number(i);
        batch[i].y={double(i),double(i+1)};
    }
    auto& original=batch[2];
    CHECK(chart.setSeries(batch));
    original.id="renamed";
    CHECK(chart.series().at(2).id=="2" && !chart.setCursor(0,"renamed",1));
    original.id="2";
    CHECK(chart.setCursor(0,"2",1));
    int changes=0;
    QObject::connect(&chart,&LineChart::cursorsChanged,[&]{ ++changes; });
    auto bad=batch;
    bad[0].id="new";
    bad[2].id=bad[1].id;
    CHECK(!chart.setSeries(bad));
    bad[2].id="other";
    bad[2].y[1]=std::numeric_limits<double>::quiet_NaN();
    CHECK(!chart.setSeries(bad));
    CHECK(!chart.setCursor(0,"new",0) && !chart.setSeriesVisible("other",false));
    CHECK(!chart.setSeriesColor("missing",Qt::red) && !chart.setSeriesColor("0",QColor()));
    CHECK(changes==0 && chart.cursor(0) && chart.cursor(0)->y==3);

    // A write must detach shared series without invalidating the lookup or changing the source.
    const auto shared=chart.series();
    CHECK(chart.setSeriesColor("2",Qt::red));
    CHECK(chart.series().at(2).color==Qt::red && shared.at(2).color!=Qt::red);
    CHECK(chart.setSeriesVisible("2",false) && !chart.cursor(0));
    CHECK(changes==1 && shared.at(2).visible && batch.at(2).visible);
    CHECK(chart.setSeriesVisible("2",true) && chart.cursor(0) && changes==2);

    batch.swapItemsAt(0,2);
    batch[0].y[1]=42;
    CHECK(chart.setSeries(batch) && chart.cursor(0) && chart.cursor(0)->y==42);
    CHECK(chart.setSeriesColor("2",Qt::green) && chart.series().first().color==Qt::green);
    CHECK(batch.at(0).color!=Qt::green);
    CHECK(chart.setSeries({batch.at(1)}) && !chart.cursor(0));
    CHECK(!chart.setSeriesColor("2",Qt::red) && !chart.setSeriesVisible("0",false));
    chart.clear();
    CHECK(!chart.setCursor(0,"1",0) && !chart.setSeriesVisible("1",false));
    CHECK(chart.setSeries(batch) && !chart.cursor(0));
}

void testPanels() {
    {
        int changes=0;
        LineChart fixed;
        fixed.resize(800,400);
        CHECK(fixed.setPanelGrid(1,2));
        fixed.setLinkedAxes({});
        QObject::connect(&fixed,&LineChart::viewRangeChanged,[&]{++changes;});
        // Even the default range initializes an empty panel before its first frame.
        CHECK(fixed.setPanelRange(0,{0,1},{0,1}));
        QVector<LineChart::Series> data(2);
        data[0].id="A"; data[1].id="B";
        data[0].y=data[1].y={-4,0,4};
        CHECK(fixed.setSeries(data));
        CHECK(fixed.panelRange(0)==QRectF(0,0,1,1));
        CHECK(fixed.panelRange(1)!=fixed.panelRange(0));
        fixed.setLinkedAxes(Qt::Horizontal|Qt::Vertical);
        CHECK(fixed.panelRange(1)==fixed.panelRange(0));
        CHECK(fixed.setPanelRange(1,{0,1},{0,1}) && changes==3);
        const auto before=fixed.panelPlotRect(1);
        fixed.resize(1400,400);
        CHECK(fixed.setPanelRange(1,{0,1},{0,1}) && changes==4);
        CHECK(fixed.panelPlotRect(1).width()>before.width());
        const auto resized=fixed.panelPlotRect(1);
        fixed.setAxisThickness('x',16);
        CHECK(fixed.setPanelRange(1,{0,1},{0,1}) && changes==5);
        CHECK(fixed.panelPlotRect(1)!=resized);
    }
    LineChart grid;
    grid.resize(1280,960);
    CHECK(grid.setPanelGrid(4,2));
    QVector<LineChart::Series> batch(8);
    for (int i=0;i<8;++i) {
        batch[i].id=QString::number(i);
        batch[i].xStep=0.01;
    }
    for (int count:{1024,4096,131072}) {
        for (int i=0;i<8;++i) {
            batch[i].y.fill(0,count);
            batch[i].y[count/2]=i+1;
        }
        CHECK(grid.setSeries(batch));
        grid.fitToData();
        CHECK(grid.series()[7].y.constData()==batch.at(7).y.constData());
        CHECK(grid.panelRange(7).bottom()>=8);
        for (int i=0;i<8;++i) {
            const auto plot=grid.panelPlotRect(i);
            CHECK(plot.isValid() && grid.panelAt(plot.center())==i);
            CHECK(int(plot.center().x()/640)==i%2 && int(plot.center().y()/240)==i/2);
            const auto px=grid.mapFromPanel(i,{1,0});
            CHECK(px);
            near(grid.mapToPanel(i,*px)->x(),1);
        }
        const auto spike=grid.mapFromPanel(7,{count/2*0.01,8});
        CHECK(spike);
        const auto raw=grid.sampleAt(*spike,1);
        CHECK(raw && raw->index==count/2 && raw->seriesId=="7");
        batch[3].y.clear();
        CHECK(grid.setSeries(batch) && grid.series()[3].y.isEmpty());
        CHECK(grid.series()[4].y[count/2]==5);
    }
    auto center=grid.panelPlotRect(0).center();
    const auto anchor=grid.mapToPanel(0,center).value();
    const auto old=grid.panelRange(1);
    wheel(grid,center);
    near(grid.mapToPanel(0,center)->x(),anchor.x());
    near(grid.mapToPanel(0,center)->y(),anchor.y());
    CHECK(grid.panelRange(1).width()<old.width());
    near(grid.panelRange(1).height(),old.height());
    grid.setLinkedAxes({});
    const auto separate=grid.panelRange(1);
    const auto plot=grid.panelPlotRect(0);
    const auto before=grid.panelRange(0);
    wheel(grid,{plot.left()-3,plot.center().y()});
    CHECK(grid.panelRange(0).height()<before.height());
    near(grid.panelRange(0).width(),before.width());
    mouse(grid,QEvent::MouseButtonPress,center,Qt::LeftButton,Qt::LeftButton);
    mouse(grid,QEvent::MouseMove,center+QPointF(30,10),Qt::NoButton,Qt::LeftButton);
    mouse(grid,QEvent::MouseButtonRelease,center,Qt::LeftButton,{});
    CHECK(grid.panelRange(0).left()!=before.left() && grid.panelRange(1)==separate);
    mouse(grid,QEvent::MouseButtonPress,center,Qt::RightButton,Qt::RightButton);
    near(grid.panelRange(0).left(),0);
    grid.setLinkedAxes(Qt::Horizontal|Qt::Vertical);
    CHECK(grid.setPanelRange(2,{0,42},{-10,10}));
    CHECK(grid.panelRange(7)==grid.panelRange(2));
    mouse(grid,QEvent::MouseButtonPress,{640,100},Qt::LeftButton,Qt::LeftButton);
    mouse(grid,QEvent::MouseMove,{800,100},Qt::NoButton,Qt::LeftButton);
    mouse(grid,QEvent::MouseButtonRelease,{800,100},Qt::LeftButton,{});
    CHECK(grid.panelPlotRect(0).width()>grid.panelPlotRect(1).width());
    CHECK(grid.setPanelWeights({1,1,1,1},{1,2}));
    CHECK(grid.panelPlotRect(0).width()<grid.panelPlotRect(1).width());
    auto* overlay=grid.findChild<QWidget*>(Qt::FindDirectChildrenOnly);
    CHECK(overlay);
    overlay->resize(grid.size()); // Hidden widgets defer resize events until the first render.
    const auto timeImage=[&] {
        QImage image(overlay->size(),QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        overlay->render(&image,{},{},QWidget::RenderFlags{});
        return image;
    };
    grid.setTimeCursor({});
    const auto blank=timeImage();
    grid.setTimeCursor(10);
    const auto left=timeImage();
    CHECK(left!=blank);
    grid.setTimeCursor(35);
    CHECK(timeImage()!=left);
    grid.setTimeCursor(43);
    CHECK(timeImage()==blank);
    grid.setTimeCursor(10);
    CHECK(timeImage()==left);
    grid.setTimeCursor({});
    CHECK(timeImage()==blank);
    CHECK(grid.maximizePanel(3) && !grid.panelPlotRect(1).isValid());
    CHECK(grid.maximizePanel(-1) && grid.panelPlotRect(1).isValid());
    grid.clear();
    CHECK(grid.series().isEmpty());
    CHECK(grid.setPanelGrid(0,0));
}

void testCursorSearch() {
    LineChart chart;
    chart.resize(900,480);
    LineChart::Series a,b;
    a.id="uniform"; b.id="irregular";
    for (int i=0;i<512;++i) {
        a.y.append(std::sin(i*0.1));
        b.x.append(double(i/4)*4);
        b.y.append(std::cos(i*0.17));
    }
    CHECK(chart.setSeries({a,b}));
    CHECK(chart.setViewRange({20,490},{-0.8,0.8}));
    const auto plot=chart.plotRect();
    const double drag=std::hypot(chart.width(),chart.height());
    // Compare hover and Alt-drag with an exhaustive screen-space search, including clipped points.
    for (int k=0;k<=40;++k) {
        const QPointF pos(plot.left()+plot.width()*k/40,plot.center().y()+100*std::sin(k));
        for (double radius : {8.0,drag}) {
            double best=radius*radius;
            QString id;
            qsizetype index=-1;
            for (const auto& s:chart.series()) {
                for (qsizetype i=0;i<s.y.size();++i) {
                    const auto pixel=chart.mapFromChart({s.x.isEmpty()?double(i):s.x[i],s.y[i]}).value();
                    const auto delta=pixel-pos;
                    const double d=QPointF::dotProduct(delta,delta);
                    if (plot.contains(pixel) && d<=best) { best=d; id=s.id; index=i; }
                }
            }
            const auto hit=chart.sampleAt(pos,radius);
            CHECK(bool(hit)==(index>=0));
            if (hit) CHECK(hit->seriesId==id && hit->index==index);
        }
    }
    a.x=b.x={200,200,200,300};
    a.y=b.y={0,0,0,0};
    CHECK(chart.setSeries({a,b}));
    const auto pos=chart.mapFromChart({201,0}).value();
    const auto tie=chart.sampleAt(pos,drag);
    CHECK(tie && tie->seriesId==b.id && tie->index==2);
    chart.setCursorsEnabled(true);
    mouse(chart,QEvent::MouseButtonPress,pos,Qt::LeftButton,Qt::LeftButton,Qt::AltModifier);
    CHECK(chart.cursor(0) && chart.cursor(0)->seriesId==b.id && chart.cursor(0)->index==2);
    mouse(chart,QEvent::MouseButtonRelease,pos,Qt::LeftButton,{});
    b.x.fill(200);
    b.y={-1,0,0,1};
    CHECK(chart.setSeries({b}));
    const auto vertical=chart.sampleAt(pos,drag);
    CHECK(vertical && vertical->index==2);
    CHECK(!chart.sampleAt(pos,0));
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    testCursorSearch();
    testLegendButtons();
    testLightweightLegend();
    testPanels();
    testSeriesLookup();
    LineChart manual;
    CHECK(manual.setViewRange({100,200},{-5,5}));
    LineChart::Series initial; initial.id="initial"; initial.y={0,1};
    CHECK(manual.setSeries({initial})); near(manual.xRange().min,100);
    LineChart c;
    c.resize(1000, 600);
    CHECK(c.setViewRange({-1.56,20.29},{-1.56,20.29}));
    CHECK(c.config().ticks.x.customTicks && c.config().ticks.y.customTicks);
    const auto& regular=*c.config().ticks.y.customTicks;
    CHECK(regular.size()==5 && regular[0].text=="0" && regular[4].text=="20");
    near(regular[0].position,1.56/21.85);
    QVector<LineChart::Series> original;
    for(int channel=0;channel<8;++channel) {
        LineChart::Series raw; raw.id=QString::number(channel); raw.xStep=0.002;
        for(int i=0;i<2048;++i) raw.y.append(i==97?12345.6789:double(i%43)-channel);
        original.append(raw);
    }
    CHECK(c.setSeries(original)); CHECK(c.series().size()==8);
    for(int channel=0;channel<8;++channel) CHECK(c.series()[channel].y==original[channel].y);
    LineChart::Series uniform;
    uniform.id = "pulse"; uniform.xStart = 10; uniform.xStep = 2;
    uniform.y = {0, 1, 9, -2, 0};
    CHECK(c.setSeries({uniform}));
    CHECK(c.setViewRange({10,18}, {-10,10}));
    const auto pixel = c.mapFromChart({14,9}); CHECK(pixel);
    const auto data = c.mapToChart(*pixel); CHECK(data);
    near(data->x(),14); near(data->y(),9);
    const auto spike = c.sampleAt(*pixel, 3); CHECK(spike);
    CHECK(spike->seriesId == "pulse" && spike->index == 2);
    near(spike->x,14); near(spike->y,9);
    CHECK(!c.sampleAt(c.mapFromChart({14,0}).value(),3));
    const auto overlay=c.findChildren<QWidget*>(QString(),Qt::FindDirectChildrenOnly).first();
    overlay->resize(c.size());
    const auto overlayImage=[&] {
        QImage image(c.size(),QImage::Format_ARGB32_Premultiplied); image.fill(Qt::transparent);
        overlay->render(&image,QPoint(),QRegion(),QWidget::DrawChildren); return image;
    };
    const auto noHover=overlayImage();
    mouse(c,QEvent::MouseMove,*pixel,Qt::NoButton,{});
    const auto firstHover=overlayImage();
    CHECK(firstHover!=noHover);
    mouse(c,QEvent::MouseMove,c.mapFromChart({18,0}).value(),Qt::NoButton,{});
    const auto edgeHover=overlayImage();
    CHECK(edgeHover!=noHover && edgeHover!=firstHover);
    mouse(c,QEvent::MouseMove,c.mapFromChart({14,0}).value(),Qt::NoButton,{});
    CHECK(overlayImage()==noHover);
    mouse(c,QEvent::MouseMove,*pixel,Qt::NoButton,{});
    CHECK(overlayImage()==firstHover);
    QEvent leave(QEvent::Leave); QApplication::sendEvent(&c,&leave);
    CHECK(c.setSeries({uniform}));
    CHECK(overlayImage()==noHover); // A new frame must not resurrect the old tooltip.

    // Repeated requests keep notifying observers, even while the A/B overlay is hidden.
    int cursorChanges=0;
    const auto connection=QObject::connect(&c,&LineChart::cursorsChanged,[&]{++cursorChanges;});
    CHECK(c.setCursor(0,"pulse",2));
    CHECK(c.cursor(0) && c.cursor(0)->index==2 && overlayImage()==noHover);
    c.setCursorsEnabled(true);
    const auto shown=overlayImage();
    CHECK(shown!=noHover);
    CHECK(c.setCursor(0,"pulse",2) && overlayImage()==shown);
    CHECK(c.setCursor(1,"pulse",1) && overlayImage()!=shown);
    CHECK(c.setCursor(0,"pulse",3) && c.cursor(0) && c.cursor(0)->index==3);
    c.clearCursors();
    c.clearCursors();
    CHECK(!c.cursor(0) && !c.cursor(1) && overlayImage()==noHover);
    c.setCursorsEnabled(false);
    CHECK(cursorChanges==8);
    QObject::disconnect(connection);

    // Zoom must preserve the data under the mouse, and the other axis.
    const QPointF anchor = c.mapFromChart({12,4}).value();
    wheel(c, anchor, Qt::ShiftModifier);
    near(c.mapToChart(anchor)->x(),12);
    near(c.yRange().min,-10); near(c.yRange().max,10);
    CHECK(c.xRange().max-c.xRange().min < 8);
    const auto x = c.xRange();
    wheel(c, anchor, Qt::ControlModifier);
    near(c.xRange().min,x.min); near(c.xRange().max,x.max);
    near(c.mapToChart(anchor)->y(),4);
    const auto before = c.xRange();
    const QPointF center = c.plotRect().center();
    mouse(c,QEvent::MouseButtonPress,center,Qt::LeftButton,Qt::LeftButton);
    mouse(c,QEvent::MouseMove,center+QPointF(50,20),Qt::NoButton,Qt::LeftButton);
    mouse(c,QEvent::MouseButtonRelease,center+QPointF(50,20),Qt::LeftButton,{});
    CHECK(c.xRange().min < before.min);
    auto panX=c.xRange(); auto panY=c.yRange();
    mouse(c,QEvent::MouseButtonPress,center,Qt::LeftButton,Qt::LeftButton,Qt::ControlModifier);
    mouse(c,QEvent::MouseMove,center+QPointF(50,20),Qt::NoButton,Qt::LeftButton,Qt::ControlModifier);
    mouse(c,QEvent::MouseButtonRelease,center+QPointF(50,20),Qt::LeftButton,{});
    near(c.xRange().min,panX.min); CHECK(c.yRange().min>panY.min);
    c.setInteractionAxes(Qt::Horizontal);
    panY=c.yRange(); wheel(c,c.plotRect().center()); near(c.yRange().min,panY.min);
    c.setInteractionAxes(Qt::Horizontal|Qt::Vertical);
    const auto preservedX = c.xRange(), preservedY = c.yRange();
    uniform.y[2] = 12;
    CHECK(c.setSeries({uniform}));
    near(c.xRange().min,preservedX.min); near(c.yRange().max,preservedY.max);

    // Exact vertical radius and ties must remain inclusive after a failed replacement.
    LineChart::Series lower,upper,empty;
    lower.id="low"; upper.id="high"; empty.id="empty";
    lower.y={-3,-3,-3}; upper.y={3,3,3};
    CHECK(c.setSeries({lower,empty,upper}));
    CHECK(c.setViewRange({0,2},{-5,5}));
    lower.y={8,8,8};
    CHECK(!c.setSeries({lower,lower}));
    for (double y : {-3.,3.}) {
        const auto sample=c.mapFromChart({1,y}).value();
        const auto pos=sample+QPointF(0,y<0?-8:8);
        const double radius=std::abs(sample.y()-pos.y());
        const auto exact=c.sampleAt(pos,radius);
        CHECK(exact && exact->index==1 && exact->y==y);
        CHECK(!c.sampleAt(pos,std::nextafter(radius,0.)));
    }
    lower.y=upper.y;
    CHECK(c.setSeries({lower,upper}));
    const auto tied=c.sampleAt(c.mapFromChart({1,3}).value(),1);
    CHECK(tied && tied->seriesId==upper.id);

    // The irregular path uses actual sorted X values, including duplicate X.
    LineChart::Series irregular;
    irregular.id="irregular"; irregular.x={1,1.1,1.1,4,8}; irregular.y={1,2,7,-3,0};
    CHECK(c.setSeries({irregular}));
    CHECK(c.setViewRange({0,10},{-10,10}));
    auto hit = c.sampleAt(c.mapFromChart({1.1,7}).value(),2);
    CHECK(hit && hit->index == 2); near(hit->x,1.1);
    c.setCursorsEnabled(true);
    CHECK(c.setCursor(0,"irregular",2)); CHECK(c.setCursor(1,"irregular",3));
    near(c.cursor(0)->y,7); near(c.cursor(1)->x-c.cursor(0)->x,2.9);
    CHECK(c.setSeriesVisible("irregular",false));
    CHECK(!c.sampleAt(c.mapFromChart({1.1,7}).value(),2)); CHECK(!c.cursor(0));
    CHECK(c.setSeriesVisible("irregular",true));
    c.fitToData(); near(c.xRange().min,1); near(c.xRange().max,8);
    const auto validRange=c.xRange();
    CHECK(!c.setXRange({2,2})); near(c.xRange().min,validRange.min);
    irregular.x[1]=0; CHECK(!c.setSeries({irregular}));
    CHECK(c.series().first().x[1]==1.1); // Invalid batches are atomic.
    CHECK(!c.setSeries({uniform,uniform}));
    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (double invalid : {inf, -inf, nan}) {
        auto bad = irregular;
        bad.x[1] = invalid;
        CHECK(!c.setSeries({bad}));
        auto invalidY = uniform;
        invalidY.y = {0,1,2,3,4,5,6,7,8};
        for (int i = 0; i < invalidY.y.size(); ++i) {
            invalidY.y[i] = invalid;
            CHECK(!c.setSeries({invalidY}));
            invalidY.y[i] = i;
        }
    }
    auto overflow = uniform;
    overflow.xStep = std::numeric_limits<double>::max();
    overflow.y = {0,1,2};
    CHECK(!c.setSeries({overflow}));
    CHECK(c.series().first().x[1] == 1.1);
    uniform.y[0]=std::numeric_limits<double>::quiet_NaN(); CHECK(!c.setSeries({uniform}));
    uniform.y[0]=0; uniform.xStep=0; CHECK(!c.setSeries({uniform}));
    uniform.xStart=1e12; uniform.xStep=0.001; uniform.y={-2,0,2};
    CHECK(c.setSeries({uniform})); c.fitToData();
    auto precise=c.sampleAt(c.mapFromChart({1e12+0.001,0}).value(),1);
    CHECK(precise && precise->index==1); near(precise->x,1e12+0.001);
    uniform.xStart=1e16; uniform.xStep=0.1; uniform.y={0,1,2,3,4,5,6,7,8,9};
    CHECK(c.setSeries({uniform})); CHECK(c.setViewRange({1e16-10,1e16+10},{-1,10}));
    auto repeated=c.sampleAt(c.mapFromChart({1e16,9}).value(),1);
    CHECK(repeated && repeated->index==9);
    uniform.xStart=0; uniform.xStep=1; uniform.y={-8.5e307,8.5e307};
    CHECK(c.setSeries({uniform})); c.fitToData();
    CHECK(c.yRange().min<=-8.5e307 && c.yRange().max>=8.5e307);
    CHECK(std::isfinite(c.yRange().max-c.yRange().min));
    c.clear(); CHECK(c.series().isEmpty()); CHECK(!c.cursor(0));
    c.fitToData(); CHECK(std::isfinite(c.xRange().min));
    std::cout << "LineChart data, mapping, zoom, pan, snapshot, cursors and empty-data checks passed\n";
}

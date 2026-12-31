#include "prographics/charts/line/line_chart.h"
#include "prographics/charts/prpd/prpd.h"
#include "prographics/charts/prps/prps.h"
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFontMetrics>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QMenu>
#include <QMouseEvent>
#include <QRandomGenerator>
#include <QThread>
#include <QToolBar>
#include <QToolButton>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

using Chart=ProGraphics::LineChart;
#define CHECK(x) do { if(!(x)) { std::cerr<<__LINE__<<": "<<#x<<'\n'; std::exit(1); } } while(false)
class LayoutProbe:public Chart {
public:
    void checkPanelFrame() {
        makeCurrent();
        CHECK(glGetError()==GL_NO_ERROR);
        paintGL();
        CHECK(glGetError()==GL_NO_ERROR);
        doneCurrent();
    }
    QVector<ProGraphics::TextRenderer::ScreenLabel> labels() {
        QImage image(1,1,QImage::Format_RGBA8888_Premultiplied); QPainter painter(&image);
        QVector<ProGraphics::TextRenderer::ScreenLabel> result; collectCoordinateText(painter,result); return result;
    }
};
void checkLayout(LayoutProbe& chart,bool full=true) {
    const auto labels=chart.labels();
    if(full) CHECK(labels.size()>=6);
    QVector<QRectF> occupied;
    for(const auto& label:labels) {
        const auto ink=QRectF(label.bounds).translated(label.baseline);
        CHECK(QRectF(chart.rect()).contains(ink));
        CHECK(!ink.intersects(chart.plotRect().adjusted(-0.5,-0.5,0.5,0.5)));
        for(const auto& previous:occupied) CHECK(!previous.intersects(ink));
        occupied.append(ink);
    }
    CHECK(chart.plotRect().width()>0 && chart.plotRect().height()>0);
}
void settle() { QElapsedTimer t; t.start(); while(t.elapsed()<80) { QApplication::processEvents(); QThread::msleep(1); } }
void style(Chart& chart,int pointSize) {
    auto cfg=chart.config();
    ProGraphics::TextRenderer::TextStyle text; text.fontFamily="Microsoft YaHei"; text.fontSize=pointSize; text.color=QColor("#53627c");
    cfg.ticks.x.style=cfg.ticks.y.style=cfg.names.x.style=cfg.names.y.style=text;
    cfg.axis.x.color=cfg.axis.y.color=QVector4D(0.32f,0.38f,0.48f,1);
    cfg.grid.xy.majorColor=QVector4D(0.6f,0.68f,0.78f,0.65f);
    chart.setConfig(cfg); chart.setBackgroundColor(QColor("#f8fafc"));
    chart.setAxisName('x',QString::fromUtf8("时间轴"),"ns"); chart.setAxisName('y',QString::fromUtf8("电压"),"mV");
    chart.setHoverEnabled(false);
}
QVector<Chart::Series> waveforms() {
    QRandomGenerator random(0x5eed1234); QVector<Chart::Series> result;
    for(int channel=0;channel<8;++channel) {
        Chart::Series s; s.id=QString::number(channel); s.color=QColor::fromHsv(channel*40,220,230); s.xStep=400.0/2047;
        for(int i=0;i<2048;++i) s.y.append((random.generateDouble()-0.5)*(channel==2?0.9:0.15+channel*0.035));
        s.y[384+channel*27]=0.7; result.append(s);
    }
    return result;
}
// 按真实控件的坐标读取用户看到的顺序，独立于 ID 查询和 QAction 的创建顺序。
QStringList visibleLegendLabels(QWidget* container, Qt::Orientation orientation) {
    QMap<int, QString> labels;
    for (auto* item : container->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly)) {
        if (!item->isVisible() || !item->defaultAction() || !item->defaultAction()->objectName().startsWith("legend."))
            continue;
        const auto point = item->mapTo(container, item->rect().center());
        labels.insert(orientation == Qt::Horizontal ? point.x() : point.y(), item->text());
    }
    return labels.values();
}

void checkLightweightLegend(const QString& directory) {
    LayoutProbe chart;
    chart.resize(970, 290);
    style(chart, 11);
    chart.setFont(QFont("Microsoft YaHei", 10));
    chart.setStyleSheet("QToolButton { min-width: 30px; min-height: 30px; }");
    auto data = waveforms();
    QStringList ids;
    const QColor colors[] = {"#4ba278", "#4169e1", "#ff5656", "#ffaf00", "#9370db", "#ff9020", "#00bfc3", "#ff69b4"};
    for (int i = 0; i < data.size(); ++i) {
        data[i].id = data[i].name = QStringLiteral("CH%1").arg(i + 1);
        ids.append(data[i].id);
        data[i].color = colors[i];
    }
    CHECK(chart.setSeries(data));
    chart.setLegendEnabled(true, ids);
    chart.setLegendStyle(Chart::LegendStyle::Lightweight);
    chart.show();
    settle();
    CHECK(chart.isValid());
    const auto plot = chart.plotRect();
    const auto uploads = chart.dataUploadCount();
    auto* bar = chart.findChild<QToolBar*>();
    CHECK(bar && visibleLegendLabels(bar, Qt::Horizontal) == ids);
    const QStringList subset{"CH5", "CH8"};
    chart.setLegendEnabled(true, subset);
    settle();
    CHECK(visibleLegendLabels(bar, Qt::Horizontal) == subset);
    chart.setLegendEnabled(true, ids);
    settle();
    CHECK(chart.grab().save(directory + "/legend-expanded.png"));
    CHECK(visibleLegendLabels(bar, Qt::Horizontal) == ids);
    auto reversed = ids;
    std::reverse(reversed.begin(), reversed.end());
    chart.setLegendEnabled(true, reversed);
    settle();
    CHECK(visibleLegendLabels(bar, Qt::Horizontal) == reversed);
    chart.setLegendEnabled(true, ids);
    chart.setLegendTitle(QStringLiteral("波形显示"));
    chart.setLegendCountVisible(true);
    chart.setVisibleLegendIds({"CH1", "CH2", "CH3", "CH5", "CH7", "CH8"});
    settle();
    CHECK(visibleLegendLabels(bar, Qt::Horizontal) == ids);
    const QRect legend(bar->parentWidget()->geometry());
    CHECK(legend.bottom() < plot.top() && bar->x() > 0 && bar->geometry().right() < legend.width() - 1);
    CHECK(chart.plotRect() == plot && uploads == chart.dataUploadCount());
    CHECK(chart.grab().save(directory + "/legend.png"));
    for (auto* action : bar->actions()) {
        auto* item = bar->widgetForAction(action);
        CHECK(item && item->isVisible() && bar->contentsRect().contains(item->geometry()));
    }
    checkLayout(chart);
    for (const auto& label : chart.labels())
        CHECK(!QRectF(label.bounds).translated(label.baseline).intersects(legend));
    CHECK(chart.setSeriesColor("CH3", QColor("#ffef66")) && chart.setSeriesColor("CH7", QColor("#80ffff")));
    settle();
    CHECK(bar->grab().save(directory + "/legend-pale.png"));
    for (int width : {796, 570, 320}) {
        chart.resize(width, 270);
        settle();
        CHECK(chart.grab().save(directory + QStringLiteral("/legend-%1.png").arg(width)));
        auto* more = bar->findChild<QToolButton*>("qt_toolbar_ext_button");
        CHECK(more && (more->isVisible() == (width < 796)));
        if (more->isVisible()) {
            CHECK(more->isEnabled() && bar->childAt(more->geometry().center()) == more);
            CHECK(more->visibleRegion().boundingRect().width() >= more->iconSize().width());
        }
        for (auto* action : bar->actions()) {
            auto* item = bar->widgetForAction(action);
            if (item->isVisible()) {
                CHECK(item->width() >= item->sizeHint().width());
                CHECK(!more->isVisible() || item->geometry().right() < more->x());
            } else {
                CHECK(more->isVisible() && more->menu() && more->menu()->actions().contains(action));
            }
        }
        if (width == 320) {
            auto* menu = more->menu();
            CHECK(menu);
            menu->popup(more->mapToGlobal(QPoint(0, more->height())));
            settle();
            CHECK(menu->isVisible() && menu->grab().save(directory + "/legend-menu.png"));
            CHECK(visibleLegendLabels(bar, Qt::Horizontal) + visibleLegendLabels(menu, Qt::Vertical) == ids);
            auto* last = bar->actions().last();
            bool toggled = false;
            for (auto* item : menu->findChildren<QToolButton*>()) {
                if (item->defaultAction() != last || !item->isVisible()) continue;
                CHECK(item->width() >= item->sizeHint().width());
                item->click();
                toggled = !chart.visibleLegendIds().contains("CH8");
                break;
            }
            CHECK(toggled);
            menu->hide();
        }
        checkLayout(chart, false);
    }
    CHECK(chart.dataUploadCount() == uploads);
}

void checkLinkedPanelLabels() {
    LayoutProbe grid;
    grid.resize(1200,600);
    CHECK(grid.setPanelGrid(2,2));
    const auto data=waveforms().first(4);
    CHECK(grid.setSeries(data));
    grid.setLinkedAxes(Qt::Horizontal);
    for(int i=0;i<4;++i) CHECK(grid.setPanelRange(i,{0,400},{-1.0-i,1.0+i}));
    for(int size:{10,16}) {
        auto cfg=grid.config();
        cfg.ticks.x.style.fontSize=size;
        cfg.ticks.y.style.italic=true;
        grid.setConfig(cfg);
        CHECK(grid.setPanelRange(0,{0.25,399.25},{-1,1}));
        const auto shared=grid.labels();
        qsizetype index=0;
        for(int i=0;i<4;++i) {
            LayoutProbe cell;
            cell.resize(600,300);
            cell.setConfig(cfg);
            CHECK(cell.setPanelGrid(1,1) && cell.setSeries({data[i]}));
            CHECK(cell.setPanelRange(0,{0.25,399.25},{-1.0-i,1.0+i}));
            const QPointF offset(i%2*600,i/2*300);
            CHECK(cell.panelPlotRect(0).translated(offset)==grid.panelPlotRect(i));
            for(const auto& label:cell.labels()) {
                CHECK(index<shared.size());
                const auto& actual=shared[index++];
                CHECK(actual.text==label.text && actual.bounds==label.bounds && actual.baseline==label.baseline+offset);
                CHECK(actual.color==label.color && actual.font==label.font);
            }
        }
        CHECK(index==shared.size() && index>0);
    }
}
template<class T> void legacyCapture(const QString& directory,const QString& name) {
    T chart; chart.resize(800,450); auto options=chart.renderOptions(); options.data=false; options.referenceLines=false;
    chart.setRenderOptions(options); chart.show(); settle();
    CHECK(chart.isValid()); CHECK(chart.grabFramebuffer().save(directory+"/"+name+"-cached.png"));
    options.cachedText=false; chart.setRenderOptions(options); settle();
    CHECK(chart.grabFramebuffer().save(directory+"/"+name+"-painter.png"));
}
void checkPrpdReset(const QString& directory) {
    ProGraphics::PRPDChart chart;
    chart.resize(800,450);
    chart.show(); settle(); CHECK(chart.isValid());
    const auto empty=chart.grabFramebuffer();
    CHECK(!empty.isNull());
    for(int n:{1024,7,257}) {
        chart.setPhasePoint(n);
        CHECK(chart.grabFramebuffer()==empty);
        const std::vector<float> first(n,-65),second(n,-40);
        chart.addCycleData(first);
        const auto sparse=chart.grabFramebuffer();
        CHECK(sparse!=empty);
        chart.resetData();
        chart.resetData();
        CHECK(chart.grabFramebuffer()==empty);
        for(int i=0;i<100;++i) chart.addCycleData(std::vector<float>(n,-74.95f+0.45f*i));
        CHECK(chart.grabFramebuffer().save(directory+QString("/prpd-dense-%1.png").arg(n)));
        chart.resetData();
        chart.addCycleData(second);
        for(int i=0;i<ProGraphics::PRPDConstants::MAX_CYCLES;++i) chart.addCycleData(first);
        CHECK(chart.grabFramebuffer()==sparse); // The first bin has been evicted.
        chart.resetData();
        std::vector<float> tail(n,std::numeric_limits<float>::quiet_NaN());
        tail.back()=-35;
        chart.addCycleData(tail); // One active cell beyond the next, smaller table.
    }
}
static void checkExplicitGridTransition() {
    ProGraphics::PRPDChart chart;
    chart.setAttribute(Qt::WA_DontShowOnScreen);
    chart.resize(640,360);
    auto options=chart.renderOptions();
    options.text=false; options.data=false;
    chart.setRenderOptions(options);
    chart.show(); settle();
    CHECK(chart.isValid());
    const auto regular=chart.config();
    const auto original=chart.grabFramebuffer();
    auto cfg=regular;
    using Ticks=QVector<ProGraphics::AxisTicks::Tick>;
    cfg.ticks.x.customTicks=Ticks{{0.25f,"X"}};
    cfg.ticks.y.customTicks=Ticks{};
    chart.setConfig(cfg);
    const auto one=chart.grabFramebuffer();
    cfg.ticks.y.customTicks=Ticks{{0.3f,"Y"},{0.8f,"Y2"}};
    chart.setConfig(cfg);
    const auto many=chart.grabFramebuffer();
    CHECK(!many.isNull() && one!=many);
    cfg.ticks.x.customTicks=Ticks{};
    cfg.ticks.y.customTicks=Ticks{};
    chart.setConfig(cfg);
    const auto empty=chart.grabFramebuffer();
    CHECK(empty!=one && empty!=many);
    chart.setConfig(regular);
    CHECK(chart.grabFramebuffer()==original);
}

int main(int argc,char** argv) {
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QSurfaceFormat::setDefaultFormat(ProGraphics::chartSurfaceFormat());
    QApplication app(argc,argv); app.setQuitOnLastWindowClosed(false);
    checkLinkedPanelLabels();
    if(argc>1) {
        checkExplicitGridTransition();
        const QString directory=QString::fromLocal8Bit(argv[1]); CHECK(QDir().mkpath(directory)); QJsonArray observations;
        checkLightweightLegend(directory);
        checkPrpdReset(directory);
        struct Case { const char* name; QSize size; int font; Chart::Range x,y; };
        const Case cases[]={{"normal",{800,500},12,{0,400},{-0.4,1.2}},
            {"wide",{1200,240},12,{0,400},{-0.4,1.2}},
            {"large-font",{1200,280},18,{0,400},{-0.4,1.2}},
            {"long-labels",{1000,260},14,{1e12,1e12+0.002},{-0.00004,0.00006}},
            {"tiny",{180,100},18,{0,400},{-0.4,1.2}}};
        for(const auto& item:cases) {
            LayoutProbe chart; chart.resize(item.size); style(chart,item.font); CHECK(chart.setSeries(waveforms()));
            CHECK(chart.setViewRange(item.x,item.y)); chart.show(); settle(); CHECK(chart.isValid());
            CHECK(chart.grabFramebuffer().save(directory+"/"+item.name+".png"));
            checkLayout(chart,QString::fromLatin1(item.name)!="tiny");
            auto options=chart.renderOptions(); options.cachedText=false; chart.setRenderOptions(options);
            CHECK(chart.grabFramebuffer().save(directory+"/"+item.name+"-painter.png"));
            QJsonArray labels; for(const auto& label:chart.labels()) {
                const auto ink=QRectF(label.bounds).translated(label.baseline);
                labels.append(QJsonObject{{"text",label.text},{"rect",QJsonArray{ink.left(),ink.top(),ink.width(),ink.height()}}});
            }
            const auto plot=chart.plotRect(); observations.append(QJsonObject{{"name",item.name},{"dpr",chart.devicePixelRatioF()},
                {"dpi",chart.logicalDpiX()},{"size",QJsonArray{chart.width(),chart.height()}},
                {"plot",QJsonArray{plot.left(),plot.top(),plot.right(),plot.bottom()}},{"labels",labels}});
        }
        {
            LayoutProbe grid;
            grid.resize(1280,720);
            CHECK(grid.setPanelGrid(4,2) && grid.setSeries(waveforms()));
            grid.show(); settle(); CHECK(grid.isValid());
            grid.checkPanelFrame();
            CHECK(grid.grabFramebuffer().save(directory+"/panels.png"));
            CHECK(grid.maximizePanel(0)); grid.checkPanelFrame();
            CHECK(grid.maximizePanel(-1)); grid.checkPanelFrame();
        }
        legacyCapture<ProGraphics::PRPDChart>(directory,"prpd"); legacyCapture<ProGraphics::PRPSChart>(directory,"prps");
        QFile file(directory+"/layout.json"); CHECK(file.open(QIODevice::WriteOnly)); file.write(QJsonDocument(observations).toJson());
    }
    {
        LayoutProbe grid;
        grid.resize(1200,600);
        CHECK(grid.setPanelGrid(1,2));
        QVector<Chart::Series> data(2);
        data[0].id="Left"; data[1].id="Right";
        data[0].y=data[1].y={0,1,0};
        data[0].color=Qt::green;
        CHECK(grid.setSeries(data));
        const auto before=grid.labels();
        data[0].color=QColor(255,0,0,180);
        data[0].y[1]=2;
        CHECK(grid.setSeries(data));
        const auto after=grid.labels();
        CHECK(before.size()==after.size());
        int recolored=0;
        for (qsizetype i=0;i<before.size();++i) {
            CHECK(before[i].text==after[i].text && before[i].baseline==after[i].baseline);
            if (before[i].color!=after[i].color) {
                CHECK(after[i].text=="Left" && after[i].color==data[0].color);
                ++recolored;
            }
        }
        CHECK(recolored==1);
        grid.setAxisNameEnabled(false);
        CHECK(grid.setSeriesColor("Left",Qt::magenta));
        for (const auto& label:grid.labels()) CHECK(label.color!=Qt::magenta);
    }
    LayoutProbe chart; chart.resize(900,300); style(chart,12); CHECK(chart.setViewRange({0,400},{-0.4,1.2}));
    const auto narrow=chart.plotRect(); chart.resize(1800,300); CHECK(chart.setXRange({0,400}));
    chart.labels(); // Unshown widgets defer resizeEvent; prepare the same layout used immediately before painting.
    const auto wide=chart.plotRect();
    if(std::abs(narrow.left()-wide.left())>=2) std::cerr<<"left gutters: "<<narrow.left()<<", "<<wide.left()<<'\n';
    CHECK(std::abs(narrow.left()-wide.left())<2); // A wider waveform must not double the Y-label gutter.
    CHECK(wide.left()<100); // Four short Y digits require a text gutter, not 14% of a wide widget.
    checkLayout(chart);
    const double originalLeft=chart.plotRect().left(); style(chart,20); checkLayout(chart);
    CHECK(chart.plotRect().left()>originalLeft); // Font setters must update layout before the next paint.
    CHECK(chart.setYRange({-1e8,1e8})); checkLayout(chart);
    CHECK(chart.plotRect().left()>originalLeft+20);
    const auto titled=chart.plotRect(); chart.setAxisNameEnabled(false); checkLayout(chart);
    CHECK(chart.plotRect().height()>titled.height());
    chart.setAxisNameEnabled(true);
    for(const auto size:{QSize(200,120),QSize(60,40),QSize(1,1),QSize(800,500)}) {
        chart.resize(size); CHECK(chart.setXRange({0,401})); checkLayout(chart,size.width()>=300);
    }
    {
        LayoutProbe readings;
        readings.resize(1280,640);
        CHECK(readings.setPanelGrid(1,2));
        QVector<Chart::Series> data(2);
        data[0].id="CH1"; data[1].id="CH2";
        data[0].y=data[1].y={0,1};
        for (const auto& name:{QString("1.24 V"),QString("1.85 V"),QString(120,'W'),QString("0")}) {
            data[0].name=name;
            CHECK(readings.setSeries(data));
            const auto updated=readings.labels();
            LayoutProbe fresh;
            fresh.resize(readings.size());
            CHECK(fresh.setPanelGrid(1,2) && fresh.setSeries(data));
            const auto expected=fresh.labels();
            CHECK(updated.size()==expected.size() && !updated.empty());
            for (qsizetype i=0;i<expected.size();++i) {
                CHECK(updated[i].text==expected[i].text && updated[i].baseline==expected[i].baseline);
                CHECK(updated[i].bounds==expected[i].bounds && updated[i].color==expected[i].color);
            }
        }
    }
    QFont italic("Times New Roman",16); italic.setItalic(true);
    const auto aligned=ProGraphics::TextRenderer::alignedScreenLabel("jfy",italic,Qt::black,{100,200},Qt::AlignRight|Qt::AlignTop,&chart);
    const auto ink=QRectF(aligned.bounds).translated(aligned.baseline);
    CHECK(std::abs(ink.right()-100)<0.01 && std::abs(ink.top()-200)<0.01);
    LayoutProbe panels;
    panels.resize(1200,600);
    CHECK(panels.setPanelGrid(1,2));
    const auto original=panels.labels();
    const auto plot=panels.panelPlotRect(1);
    CHECK(!original.empty() && plot.isValid());
    for (bool visible:{false,true}) {
        panels.setGridVisible(visible);
        panels.setGridColors(visible?Qt::blue:Qt::red,Qt::green);
        const auto labels=panels.labels();
        CHECK(panels.panelPlotRect(1)==plot && labels.size()==original.size());
        for (qsizetype i=0;i<labels.size();++i)
            CHECK(labels[i].text==original[i].text && labels[i].baseline==original[i].baseline);
    }
    panels.setGridThickness(16);
    panels.labels();
    CHECK(panels.panelPlotRect(1)!=plot);
    LayoutProbe interaction; interaction.resize(1078,559);
    for(const auto modifiers:{Qt::ShiftModifier,Qt::ControlModifier,Qt::NoModifier}) {
        CHECK(interaction.setViewRange({0,20.47},{-1,20})); interaction.labels();
        const QPointF data(5,8),pixel=interaction.mapFromChart(data).value();
        QWheelEvent wheel(pixel,interaction.mapToGlobal(pixel),{},{0,120},{},modifiers,Qt::NoScrollPhase,false);
        QApplication::sendEvent(&interaction,&wheel);
        const auto projected=interaction.mapFromChart(data).value();
        if(modifiers!=Qt::ControlModifier) CHECK(std::abs(projected.x()-pixel.x())<0.001);
        else CHECK(interaction.xRange().min==0 && interaction.xRange().max==20.47);
        if(modifiers!=Qt::ShiftModifier) CHECK(std::abs(projected.y()-pixel.y())<0.001);
        else CHECK(interaction.yRange().min==-1 && interaction.yRange().max==20);
        checkLayout(interaction);
    }
    CHECK(interaction.setViewRange({-10,10},{-10,10}));
    const QPointF grabbed(0,0),start=interaction.mapFromChart(grabbed).value();
    const auto sendMouse=[&](QEvent::Type type,QPointF pixel,Qt::MouseButton button,Qt::MouseButtons buttons) {
        QMouseEvent event(type,pixel,interaction.mapToGlobal(pixel),button,buttons,Qt::NoModifier);
        QApplication::sendEvent(&interaction,&event);
    };
    sendMouse(QEvent::MouseButtonPress,start,Qt::LeftButton,Qt::LeftButton);
    for(const QPointF delta:{QPointF(350,60),QPointF(-100,-80),QPointF(15,0)}) {
        sendMouse(QEvent::MouseMove,start+delta,Qt::NoButton,Qt::LeftButton);
        CHECK((interaction.mapFromChart(grabbed).value()-start-delta).manhattanLength()<0.001);
        checkLayout(interaction);
    }
    sendMouse(QEvent::MouseButtonRelease,start,Qt::LeftButton,{});
    QRandomGenerator random(1978);
    for(int i=0;i<80;++i) {
        const double magnitude=std::pow(10.0,int(random.bounded(9u))-4);
        const double x=(random.generateDouble()-0.5)*10*magnitude,y=(random.generateDouble()-0.5)*10*magnitude;
        CHECK(interaction.setViewRange({x,x+magnitude},{y,y+magnitude}));
        const QPointF data(x+magnitude*0.3,y+magnitude*0.6),pixel=interaction.mapFromChart(data).value();
        QWheelEvent wheel(pixel,interaction.mapToGlobal(pixel),{},{0,120},{},{},Qt::NoScrollPhase,false);
        QApplication::sendEvent(&interaction,&wheel);
        CHECK((interaction.mapFromChart(data).value()-pixel).manhattanLength()<0.001);
        checkLayout(interaction);
    }
    std::cout<<"LineChart pixel gutters, glyph baselines, all-edge clearance, font/range changes and tiny-widget checks passed\n";
}

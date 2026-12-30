#include "charts/coordinate/axis_name_reuse_p.h"
#include "core/renderer/coordinate_text_atlas_p.h"
#include "prographics/core/renderer/text_renderer.h"
#include "charts/coordinate/tick_reuse_p.h"
#include <QApplication>
#include <QImage>
#include "prographics/charts/coordinate/axis_ticks.h"
#include <QPainter>
#include <cstdlib>
#include <iostream>

#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; std::exit(1); } } while(false)
using namespace ProGraphics;

void checkTickChanges(QImage& probe) {
    AxisTicks ticks;
    ticks.initialize();
    AxisTicks::Config cfg;
    cfg.size=0.75f;
    cfg.x.range=cfg.y.range=cfg.z.range={0,1,1};
    QPainter painter(&probe);
    auto collect=[&] {
        ticks.setConfig(cfg);
        QVector<TextRenderer::ScreenLabel> result;
        ticks.collect(painter,{}, {},640,360,result);
        return result;
    };
    const auto original=collect();
    CHECK(original.size()==6);
    cfg.y.range={2,4,1};
    const auto changed=collect();
    CHECK(changed.size()==7 && changed[2].text=="2.0" && changed[5].text=="0.0");
    CHECK(changed[1].baseline==original[1].baseline && changed[6].baseline==original[5].baseline);
    cfg.x.style.color=Qt::red;
    cfg.y.visible=false;
    cfg.z.customTicks=QVector<AxisTicks::Tick>{{0.5f,"Z"}};
    const auto custom=collect();
    CHECK(custom.size()==3 && custom[0].color==Qt::red && custom[2].text=="Z");
    int calls=0;
    cfg.x.formatter=[&](float){
        QVector<TextRenderer::ScreenLabel> partial;
        ticks.collect(painter,{}, {},640,360,partial);
        CHECK(partial.size()==calls%2);
        return QString::number(++calls);
    };
    CHECK(collect()[0].text=="1");
    cfg.z.customTicks->first().text="new";
    const auto refreshed=collect();
    CHECK(refreshed[0].text=="3" && refreshed[2].text=="new" && calls==4);
    cfg.x.formatter={}; cfg.z.customTicks.reset(); cfg.y.visible=true;
    CHECK(collect().size()==7);
    cfg.z.visible=false;
    CHECK(collect().size()==5);
    cfg.y.visible=false;
    CHECK(collect().size()==2);
    cfg.z.visible=true;
    CHECK(collect().size()==4);
}

static void checkChangedRows(double dpr,int dpi) {
    const QSize pixels=QSize(960,540)*dpr;
    QVector<TextRenderer::ScreenLabel> labels;
    for(int i=0;i<100;++i) {
        const auto text=QString::number(i);
        labels.append({text,QFont(),Qt::white,{double(i)+3.25,65.75},{0,-20,63,24}});
    }
    CoordinateTextAtlas incremental,full;
    auto compare=[&] {
        full.forgetLabels();
        CHECK(full.rebuild(labels,pixels,dpr,dpi,dpi,8192));
        CHECK(incremental.rebuild(labels,pixels,dpr,dpi,dpi,8192));
        const QRect used(0,0,full.image().width(),full.usedHeight());
        CHECK(incremental.image().copy(used)==full.image().copy(used));
    };
    compare();
    labels.last().text="new";
    compare();
    CHECK(incremental.firstChangedRow()>0);
    labels[53].color=Qt::red;
    compare();
    labels[54].font.setItalic(true);
    compare();
    labels[55].baseline.rx()+=0.125;
    compare();
    labels[50].bounds.setWidth(129);
    labels[51].text.clear();
    compare();
    labels.resize(44);
    compare();
    labels.first().text="first";
    compare();
    CHECK(incremental.firstChangedRow()==0);
    incremental.forgetLabels();
    compare();
    CHECK(incremental.firstChangedRow()==0);
    CHECK(incremental.rebuild({},pixels,dpr,dpi,dpi,8192));
    compare();
    CHECK(incremental.firstChangedRow()==0);
    CHECK(!incremental.rebuild(labels,pixels,dpr,dpi,dpi,16));
    compare();
    CHECK(incremental.firstChangedRow()==0);
    CHECK(incremental.rebuild(labels,pixels,dpr,dpi+10,dpi,8192));
    compare();
    CHECK(incremental.firstChangedRow()==0);
    CHECK(incremental.rebuild(labels,pixels,dpr+0.125,dpi,dpi,8192));
    compare();
    CHECK(incremental.firstChangedRow()==0);
    QFont::insertSubstitution("TestAtlasFamily","Arial");
    compare();
    CHECK(incremental.firstChangedRow()==0);
    QFont::removeSubstitutions("TestAtlasFamily");
}

QImage canvas(QSize pixels,double dpr,int dpi) {
    QImage image(pixels,QImage::Format_RGBA8888_Premultiplied);
    image.setDevicePixelRatio(dpr);
    image.setDotsPerMeterX(qRound(dpi/0.0254)); image.setDotsPerMeterY(qRound(dpi/0.0254));
    image.fill(Qt::transparent); return image;
}
void checkAlternatingLayouts() {
    CoordinateTextAtlas atlas;
    const TextRenderer::ScreenLabel small{"CH",QFont(),Qt::white,{8,24},{0,-20,120,24}};
    auto wide=small;
    wide.bounds.setWidth(3000);
    const QVector<TextRenderer::ScreenLabel> many(256,small);
    const auto rebuild=[&](const QVector<TextRenderer::ScreenLabel>& labels) {
        CHECK(atlas.rebuild(labels,{3840,2160},1,96,96,8192));
        for (const auto& quad:atlas.quads())
            CHECK(quad.sourcePixels.bottom()<atlas.usedHeight());
    };
    rebuild(many);
    CHECK(atlas.image().height()>=2048);
    rebuild({wide});
    CHECK(atlas.image().width()==4096 && atlas.image().height()==32);
    const auto first=atlas.image().copy(atlas.quads().first().sourcePixels);
    rebuild(many);
    const auto* storage=atlas.image().constBits();
    for(int i=0;i<4;++i) {
        rebuild({wide});
        CHECK(atlas.usedHeight()==28);
        CHECK(atlas.image().copy(atlas.quads().first().sourcePixels)==first);
        CHECK(atlas.image().constBits()==storage);
        rebuild(many);
        CHECK(atlas.image().constBits()==storage);
    }
    rebuild({});
    CHECK(atlas.usedHeight()==0);
}
static void checkRepeatedLabels(QImage& probe) {
    TextRenderer r;
    TextRenderer::TextStyle style;
    for(int i=0;i<80;++i) {
        style.bold=i>=40;
        style.fontSize=i>=60?17:12;
        style.color=i%2?Qt::red:Qt::blue;
        r.addLabel(i%4?QStringLiteral("相位"):QStringLiteral("A"),{0,0,0},style);
    }
    QPainter painter(&probe);
    QVector<TextRenderer::ScreenLabel> labels;
    r.collect(painter,{}, {},640,360,labels);
    CHECK(labels.size()==80);
    for(int i=0;i<80;++i) {
        const auto& l=labels[i];
        CHECK(l.font.bold()==(i>=40));
        CHECK(l.font.pointSize()==(i>=60?17:12));
        CHECK(l.color==(i%2?Qt::red:Qt::blue));
        CHECK(l.bounds==QFontMetrics(l.font).boundingRect(l.text));
    }
    CHECK(painter.font()==labels.last().font && painter.pen().color()==labels.last().color);
}
int main(int argc,char** argv) {
    const AxisName::Config names;
    CHECK(sameAxisNameLayout(names,names));
    auto other=names;
    other.x.gap+=0.01f;
    CHECK(!sameAxisNameLayout(names,other));
    other=names; other.y.unit="dBm";
    CHECK(!sameAxisNameLayout(names,other));
    other=names; other.z.style.italic=true;
    CHECK(!sameAxisNameLayout(names,other));
    other=names; other.z.visible=false;
    CHECK(!sameAxisNameLayout(names,other));

    QApplication app(argc,argv);
    checkAlternatingLayouts();
    for(double dpr:{1.0,1.5,2.0}) for(int dpi:{96,120}) {
        const QSize logical(640,360),physical=logical*dpr;
        checkChangedRows(dpr,dpi);
        TextRenderer renderer;
        TextRenderer::TextStyle style; style.fontSize=12;
        auto* first=renderer.addLabel("0.0",{-0.8f,-0.72f,0},style);
        renderer.addLabel("-12.50",{0.0237f,-0.731f,0},style);
        renderer.addLabel(QString::fromUtf8("相位 (°)"),{0,0.8f,0},style);
        style.bold=true; style.color=QColor(255,130,50,170);
        renderer.addLabel(QString::fromUtf8("幅值 (mV)"),{-0.7f,0.5f,0},style);
        style.italic=true; style.bold=false;
        auto* edge=renderer.addLabel("jfy",{-1,0.2f,0},style); renderer.setAlignment(edge,Qt::AlignRight);
        renderer.addLabel("end",{1,-0.1f,0},style);
        QMatrix4x4 matrix;
        auto expected=canvas(physical,dpr,dpi);
        { QPainter p(&expected); p.setRenderHint(QPainter::Antialiasing); renderer.render(p,matrix,matrix,logical.width(),logical.height()); }
        auto probe=canvas({1,1},dpr,dpi);
        checkTickChanges(probe);
        QVector<TextRenderer::ScreenLabel> labels;
        { QPainter p(&probe); renderer.collect(p,matrix,matrix,logical.width(),logical.height(),labels); }
        CoordinateTextAtlas atlas;
        CHECK(atlas.rebuild(labels,physical,dpr,dpi,dpi,8192));
        CHECK(atlas.image().sizeInBytes()<expected.sizeInBytes()/4);
        QImage actual(physical,QImage::Format_RGBA8888_Premultiplied); actual.fill(Qt::transparent);
        { QPainter p(&actual); for(const auto& quad:atlas.quads()) {
            auto tile=atlas.image().copy(quad.sourcePixels); tile.setDevicePixelRatio(1);
            p.drawImage(quad.targetPixels.topLeft(),tile);
        } }
        int maxDifference=0;
        for(int y=0;y<physical.height();++y) for(int x=0;x<physical.width();++x) {
            const auto a=actual.pixelColor(x,y),b=expected.pixelColor(x,y);
            maxDifference=std::max({maxDifference,std::abs(a.red()-b.red()),std::abs(a.green()-b.green()),
                                   std::abs(a.blue()-b.blue()),std::abs(a.alpha()-b.alpha())});
        }
        if(maxDifference>1) {
            actual.save("atlas-actual.png"); expected.save("atlas-expected.png"); atlas.image().save("atlas-packed.png");
            for(const auto& label:labels) std::cerr<<label.text.toStdString()<<" baseline="<<label.baseline.x()<<","<<label.baseline.y()
                <<" bounds="<<label.bounds.x()<<","<<label.bounds.y()<<","<<label.bounds.width()<<","<<label.bounds.height()<<'\n';
            for(const auto& q:atlas.quads()) std::cerr<<"quad "<<q.targetPixels.x()<<","<<q.targetPixels.y()<<","<<q.targetPixels.width()<<","<<q.targetPixels.height()
                <<" <- "<<q.sourcePixels.x()<<","<<q.sourcePixels.y()<<'\n';
        }
        CHECK(maxDifference<=1); // Crop/packing must preserve glyph pixels, including fractional DPI and edge clipping.
        const auto* storage=atlas.image().constBits();
        checkRepeatedLabels(probe);
        renderer.updateLabel(first,"1.0"); labels.clear();
        { QPainter p(&probe); renderer.collect(p,matrix,matrix,logical.width(),logical.height(),labels); }
        CHECK(atlas.rebuild(labels,physical,dpr,dpi,dpi,8192));
        CHECK(atlas.image().constBits()==storage); // Equal-size text updates retain the raster allocation.
        CHECK(atlas.rebuild({},physical,dpr,dpi,dpi,8192)); CHECK(atlas.quads().isEmpty());
        std::cout<<"DPR "<<dpr<<" DPI "<<dpi<<": glyph pixels preserved; compact raster storage reused\n";
    }

    const AxisTicks::Config ticks;
    CHECK(canReuseGeneratedTicks(ticks,ticks));
    auto changed=ticks;
    changed.x.range.step=0.1f;
    CHECK(!canReuseGeneratedTicks(ticks,changed));
    changed=ticks; changed.y.style.color=Qt::red;
    CHECK(!canReuseGeneratedTicks(ticks,changed));
    changed=ticks; changed.z.offset.setX(0.00001f);
    CHECK(!canReuseGeneratedTicks(ticks,changed));
    changed=ticks; changed.y.formatter=[](float v){return QString::number(v);};
    CHECK(!canReuseGeneratedTicks(changed,changed));
    CHECK(!canReuseGeneratedTicks(changed,ticks));
    changed=ticks; changed.x.customTicks.emplace();
    CHECK(!canReuseGeneratedTicks(changed,changed));
}

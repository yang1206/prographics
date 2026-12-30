#pragma once
#include "prographics/core/renderer/text_renderer.h"
#include <QImage>
#include <QGuiApplication>
#include <QHash>
#include <QLocale>
#include <utility>
#include <cmath>
#include <cstring>

namespace ProGraphics {
// 只缓存文字实际覆盖的区域；所有目标位置仍使用原来的 Qt 屏幕排版。
class CoordinateTextAtlas {
public:
    struct Quad { QRect targetPixels,sourcePixels; qsizetype labelIndex; };
    const QImage& image() const { return m_image; }
    int usedHeight() const { return m_usedHeight; }
    int firstChangedRow() const { return m_firstChangedRow; }
    const QVector<Quad>& quads() const { return m_quads; }
    void forgetLabels() { m_previousLabels.clear(); }

    bool rebuild(const QVector<TextRenderer::ScreenLabel>& labels,QSize framePixels,
                 double dpr,int dpiX,int dpiY,int maxTextureSize) {
        m_quads.clear();
        // 空图集或打包失败后，下一次成功绘制必须从首行开始。
        const auto previous=std::exchange(m_previousLabels,{});
        m_usedHeight=0;
        m_firstChangedRow=0;
        if(!std::isfinite(dpr) || dpr<=0 || maxTextureSize<=0) return false;
        int widest=1;
        for(qsizetype i=0;i<labels.size();++i) {
            if(labels[i].text.isEmpty()) continue;
            QRectF ink=labels[i].inkBounds().adjusted(-2,-2,2,2);
            const auto& tick=labels[i].tick;
            if(!tick.isNull()) ink |= QRectF(tick.p1(),tick.p2()).normalized().adjusted(-1,-1,1,1);
            const QRect target=QRectF(ink.topLeft()*dpr,ink.size()*dpr).toAlignedRect().intersected(QRect(QPoint(),framePixels));
            if(target.isEmpty()) continue;
            if(target.width()>maxTextureSize || target.height()>maxTextureSize) return false;
            widest=std::max(widest,target.width());
            m_quads.append({target,{},i});
        }
        if(m_quads.isEmpty()) return true;
        const auto powerOfTwo=[maxTextureSize](int needed) {
            int size=1;
            while(size<needed && size<=maxTextureSize/2) size*=2;
            return size<needed?maxTextureSize:size;
        };
        int width=std::max(powerOfTwo(std::max(widest,std::min(256,maxTextureSize))),m_image.width());
        width=std::min(width,maxTextureSize);
        int usedHeight=0;
        for(;;) {
            int x=0,y=0,rowHeight=0;
            for(auto& quad:m_quads) {
                const auto size=quad.targetPixels.size();
                if(x+size.width()>width) { x=0; y+=rowHeight+1; rowHeight=0; }
                quad.sourcePixels=QRect(QPoint(x,y),size);
                x+=size.width()+1; rowHeight=std::max(rowHeight,size.height());
            }
            usedHeight=y+rowHeight;
            if(usedHeight<=maxTextureSize) break;
            if(width==maxTextureSize) return false;
            width=std::min(width*2,maxTextureSize);
        }
        // 加宽后已重新排版，旧窄图集的行数不再适用。同一宽度下保留容量，避免缩放时来回分配。
        const int retainedHeight=width==m_image.width()?std::min(maxTextureSize,m_image.height()):0;
        const int height=std::max(powerOfTwo(usedHeight),retainedHeight);
        RasterContext context{framePixels,dpr,dpiX,dpiY};
        const auto families=QFont::substitutions();
        for(const auto& family:families) context.substitutes.insert(family,QFont::substitutes(family));
        qsizetype first=0;
        if(m_image.size()!=QSize(width,height)) {
            m_image=QImage(width,height,QImage::Format_RGBA8888_Premultiplied);
        } else if(context==m_context) {
            // 行宽不变时，相同标签前缀必定位于相同图集位置。回退到最后一个相同标签所在行，
            // 覆盖新旧布局中可能在该行换行或消失的标签。
            qsizetype prefix=0;
            while(prefix<labels.size() && prefix<previous.size() &&
                  sameLabel(labels[prefix],previous[prefix])) ++prefix;
            while(first<m_quads.size() && m_quads[first].labelIndex<prefix) ++first;
            if(first>0) {
                const int row=m_quads[--first].sourcePixels.y();
                while(first>0 && m_quads[first-1].sourcePixels.y()==row) --first;
            }
        }
        if(m_image.isNull()) return false;
        m_image.setDevicePixelRatio(dpr);
        m_image.setDotsPerMeterX(qRound(dpiX/0.0254)); m_image.setDotsPerMeterY(qRound(dpiY/0.0254));
        const int startY=m_quads[first].sourcePixels.y();
        m_usedHeight=usedHeight;
        m_firstChangedRow=startY;
        const auto stride=m_image.bytesPerLine();
        std::memset(m_image.bits()+stride*startY,0,stride*(usedHeight-startY));
        QPainter painter(&m_image);
        painter.setRenderHint(QPainter::Antialiasing); painter.setRenderHint(QPainter::TextAntialiasing);
        for(qsizetype i=first;i<m_quads.size();++i) {
            const auto& quad=m_quads[i];
            const auto& label=labels[quad.labelIndex];
            const QRect& source=quad.sourcePixels;
            const QPointF shift=QPointF(source.topLeft()-quad.targetPixels.topLeft())/dpr;
            painter.save();
            painter.setClipRect(QRectF(QPointF(source.topLeft())/dpr,QSizeF(source.size())/dpr));
            // 以整数设备像素平移，保留原始基线的小数部分，避免 150% DPI 的字形相位变化。
            painter.translate(shift);
            label.draw(painter);
            painter.restore();
        }
        m_context=std::move(context);
        m_previousLabels=labels;
        return true;
    }
private:
    static bool sameLabel(const TextRenderer::ScreenLabel& a,const TextRenderer::ScreenLabel& b) {
        const auto& [textA,fontA,colorA,posA,boundsA,rotationA,tickA,haloA]=a;
        const auto& [textB,fontB,colorB,posB,boundsB,rotationB,tickB,haloB]=b;
        if(rotationA!=rotationB || haloA!=haloB || tickA.x1()!=tickB.x1() ||
           tickA.y1()!=tickB.y1() || tickA.x2()!=tickB.x2() || tickA.y2()!=tickB.y2()) return false;
        return textA==textB && fontA==fontB && fontA.resolveMask()==fontB.resolveMask() &&
               colorA==colorB && posA.x()==posB.x() && posA.y()==posB.y() && boundsA==boundsB;
    }
    QVector<TextRenderer::ScreenLabel> m_previousLabels;
    struct RasterContext {
        QSize pixels;
        double dpr=0;
        int dpiX=0,dpiY=0;
        QFont appFont=QGuiApplication::font();
        uint resolveMask=appFont.resolveMask();
        Qt::LayoutDirection direction=QGuiApplication::layoutDirection();
        QLocale locale;
        QHash<QString,QStringList> substitutes;
        bool operator==(const RasterContext&) const = default;
    } m_context;
    int m_firstChangedRow=0;
    QImage m_image;
    int m_usedHeight=0;
    QVector<Quad> m_quads;
};
} // namespace ProGraphics

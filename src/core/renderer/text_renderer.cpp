//
// Created by admin on 2025/2/8.
//

#include "prographics/core/renderer/text_renderer.h"
#include <QHash>
#include <optional>

namespace ProGraphics {
  TextRenderer::ScreenLabel TextRenderer::alignedScreenLabel(const QString& text,const QFont& font,const QColor& color,
                                                             QPointF anchor,Qt::Alignment alignment,const QPaintDevice* device) {
    const QRect bounds=QFontMetrics(font,device).boundingRect(text);
    const QRectF ink(bounds);
    if(alignment.testFlag(Qt::AlignRight)) anchor.rx()-=ink.right();
    else if(alignment.testFlag(Qt::AlignHCenter)) anchor.rx()-=ink.center().x();
    else anchor.rx()-=ink.left();
    if(alignment.testFlag(Qt::AlignBottom)) anchor.ry()-=ink.bottom();
    else if(alignment.testFlag(Qt::AlignVCenter)) anchor.ry()-=ink.center().y();
    else anchor.ry()-=ink.top();
    return {text,font,color,anchor,bounds};
  }

  TextRenderer::Label *TextRenderer::addLabel(const QString &text,
                                              const QVector3D &position,
                                              const TextStyle &style) {
    auto label = std::make_unique<Label>();
    label->text = text;
    label->position = position;
    label->style = style;

    Label *ptr = label.get();
    m_labels.push_back(std::move(label));
    return ptr;
  }

  void TextRenderer::removeLabel(Label *label) {
    if (!m_labels.empty() && m_labels.back().get() == label) {
      m_labels.pop_back();
      return;
    }
    auto it =
        std::find_if(m_labels.begin(), m_labels.end(),
                     [label](const auto &ptr) { return ptr.get() == label; });
    if (it != m_labels.end()) {
      m_labels.erase(it);
    }
  }

  void TextRenderer::clear() { m_labels.clear(); }

  QVector2D TextRenderer::worldToScreen(const QVector3D &worldPos,
                                        const QMatrix4x4 &viewMatrix,
                                        const QMatrix4x4 &projectionMatrix,
                                        int width, int height) {
    // 输入参数有效性检查
    if (width <= 0 || height <= 0) {
        return QVector2D(-1, -1); // 返回无效坐标
    }

    QVector4D clipSpace =
        projectionMatrix * viewMatrix * QVector4D(worldPos, 1.0f);

    // 更严格的w分量检查，避免除零和极小值问题
    if (qAbs(clipSpace.w()) < 0.0001f)
        return QVector2D(-1, -1);

    // 执行透视除法
    QVector3D ndc = QVector3D(clipSpace.x() / clipSpace.w(),
                              clipSpace.y() / clipSpace.w(),
                              clipSpace.z() / clipSpace.w());
    
    // 确保NDC在有效范围内，否则返回无效坐标
    if (ndc.x() < -1.0f || ndc.x() > 1.0f || 
        ndc.y() < -1.0f || ndc.y() > 1.0f) {
        return QVector2D(-1, -1);
    }

    // 转换为屏幕坐标
    float screenX = (ndc.x() + 1.0f) * width / 2.0f;
    float screenY = (1.0f - ndc.y()) * height / 2.0f;
    
    return QVector2D(screenX, screenY);
  }

  void TextRenderer::render(QPainter &painter, const QMatrix4x4 &viewMatrix,
                            const QMatrix4x4 &projectionMatrix, int width,
                            int height) {
    QVector<ScreenLabel> labels;
    collect(painter,viewMatrix,projectionMatrix,width,height,labels);
    for(const auto& label:labels) {
        painter.setFont(label.font); painter.setPen(label.color);
        painter.drawText(label.baseline,label.text);
    }
  }

  void TextRenderer::collect(QPainter& painter,const QMatrix4x4& viewMatrix,
                             const QMatrix4x4& projectionMatrix,int width,int height,
                             QVector<ScreenLabel>& output) {
    // 输入参数有效性检查
    if (width <= 0 || height <= 0 || m_labels.empty()) {
        return;
    }

    painter.setRenderHint(QPainter::TextAntialiasing);
    // 只在这次投影内复用字体度量。不同设备、DPI、字体库和下一帧均重新解析。
    const TextStyle* previous=nullptr;
    std::optional<QFontMetrics> metrics;
    QHash<QString,QRect> bounds;

    for (const auto &label: m_labels) {
        if (!label || !label->visible)
            continue;

        // 计算屏幕位置
        QVector2D screenPos = worldToScreen(label->position, viewMatrix,
                                        projectionMatrix, width, height);
        
        // 检查计算得到的屏幕坐标是否有效
        if (screenPos.x() < 0 || screenPos.y() < 0 || 
            screenPos.x() > width || screenPos.y() > height) {
            continue;  // 跳过视口外的标签
        }

        const auto& style=label->style;
        const bool sameFont=previous && previous->fontFamily==style.fontFamily &&
            previous->fontFamily.isNull()==style.fontFamily.isNull() &&
            previous->fontSize==style.fontSize && previous->bold==style.bold && previous->italic==style.italic;
        if (!sameFont) {
            QFont font(style.fontFamily,style.fontSize);
            font.setBold(style.bold);
            font.setItalic(style.italic);
            painter.setFont(font);
            metrics.emplace(painter.font());
            bounds.clear();
        }
        painter.setPen(style.color);
        previous=&style;

        // 缓存同一字体下最多 32 个标签，限制大量不同数值刻度的临时空间。
        QRect textRect;
        const auto it=bounds.constFind(label->text);
        if (it!=bounds.cend()) {
            textRect=it.value();
        } else {
            textRect=metrics->boundingRect(label->text);
            if (sameFont && bounds.size()<32) bounds.insert(label->text,textRect);
        }

        // 根据对齐方式调整位置
        if (label->alignment & Qt::AlignRight)
            screenPos.setX(screenPos.x() - textRect.width());
        else if (label->alignment & Qt::AlignHCenter)
            screenPos.setX(screenPos.x() - textRect.width() / 2);

        if (label->alignment & Qt::AlignBottom)
            screenPos.setY(screenPos.y() + textRect.height());
        else if (label->alignment & Qt::AlignVCenter)
            screenPos.setY(screenPos.y() + textRect.height() / 2);

        // 应用偏移
        screenPos += QVector2D(label->offsetX, label->offsetY);

        // 确保最终位置在屏幕内
        float finalX = qBound(0.0f, screenPos.x(), static_cast<float>(width));
        float finalY = qBound(0.0f, screenPos.y(), static_cast<float>(height));

        output.append({label->text,painter.font(),label->style.color,QPointF(finalX,finalY),textRect});
    }
  }

  void TextRenderer::updateLabel(Label *label, const QString &text) {
    if (label)
      label->text = text;
  }

  void TextRenderer::updateLabel(Label *label, const QVector3D &position) {
    if (label)
      label->position = position;
  }

  void TextRenderer::updateLabel(Label *label, const TextStyle &style) {
    if (label)
      label->style = style;
  }

  void TextRenderer::setAlignment(Label *label, Qt::Alignment alignment) {
    if (label) {
      label->alignment = alignment;
    }
  }
} // namespace ProGraphics

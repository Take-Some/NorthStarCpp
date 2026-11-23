// NorthStar Material Graph — editor-only expression cards.
// UE 5.3 Material Editor informed interaction/layout; this is an original
// Qt painting implementation and does not depend on Slate or Unreal sources.
#pragma once
#include <QGraphicsRectItem>
#include <QGradient>
#include <QJsonArray>
#include <QJsonObject>
#include <QPainter>
#include <QImage>
#include <memory>
#include <QPainterPath>
#include <QStyleOptionGraphicsItem>
#include <QFont>
#include <QColor>
#include <algorithm>
#include <cmath>

namespace northstarcpp::editor::material_visual {

inline QColor category_color(QString const& operation) {
    if(operation=="material_output")return QColor("#a57a4a");
    if(operation=="function_input")return QColor("#347e73");
    if(operation=="function")return QColor("#766398");
    if(operation=="texture")return QColor("#367c94");
    if(operation=="parameter")return QColor("#6878a5");
    if(operation=="scalar" || operation=="vector2" ||
       operation=="vector3" || operation=="color")return QColor("#8b7550");
    return QColor("#485d78");
}
inline bool has_literal_preview(QString const& operation) {
    return operation=="scalar" || operation=="vector2" ||
           operation=="vector3" || operation=="color" ||
           operation=="texture";
}
inline QString output_label(QString const& op) {
    if(op=="texture")return "RGBA";
    if(op=="scalar")return "R";
    if(op=="vector2")return "RG";
    if(op=="vector3")return "RGB";
    if(op=="color")return "RGBA";
    return "OUT";
}
// A single graphics item draws the node body, rounded category header and
// an editor-only swatch for authored literal data. The actual *compiled*
// node preview still runs through the engine.render GPU preview viewport.
class ExpressionCard final : public QGraphicsRectItem {
public:
    ExpressionCard(QRectF bounds,QJsonObject descriptor,
                   QGraphicsItem* parent=nullptr)
        :QGraphicsRectItem(bounds,parent),node_(std::move(descriptor)) {
        setPen(QPen(QColor("#65768a"),1.3));
        setBrush(Qt::NoBrush);
        setCacheMode(QGraphicsItem::DeviceCoordinateCache);
    }
    void setTexturePreview(QImage image,QString reference) {
        texturePreview_=std::move(image);
        textureReference_=std::move(reference);
        update();
    }
    bool hasTexturePreview() const noexcept {return !texturePreview_.isNull();}
    void setGpuExpressionPreview(QImage image) {
        // A screenshot from the actual engine.render GPU preview, never
        // an approximation of the material graph from QPainter.
        gpuPreview_=std::move(image);
        gpuAtlas_.reset();gpuAtlasSource_={};
        // Reserve enough space for the GPU thumbnail and its footer;
        // the prior 184px card clipped the image out entirely.
        if(!gpuPreview_.isNull() && rect().height()<204)
            setRect(QRectF(rect().topLeft(),QSizeF(rect().width(),204)));
        update();
    }
    void setGpuExpressionAtlas(std::shared_ptr<QImage> atlas,QRect source) {
        gpuPreview_={};
        gpuAtlas_=std::move(atlas);
        gpuAtlasSource_=source;
        if(hasGpuExpressionPreview() && rect().height()<204)
            setRect(QRectF(rect().topLeft(),QSizeF(rect().width(),204)));
        update();
    }
    bool gpuPreviewUsesAtlas() const noexcept {
        return gpuAtlas_ && !gpuAtlasSource_.isEmpty();
    }
    bool hasGpuExpressionPreview() const noexcept {
        return !gpuPreview_.isNull() ||
               (gpuAtlas_ && !gpuAtlasSource_.isEmpty());
    }
    void paint(QPainter* p,QStyleOptionGraphicsItem const*,QWidget*) override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing,true);
        const auto op=node_.value("op").toString();
        auto r=rect().adjusted(1.5,1.5,-1.5,-1.5);
        QPainterPath shape;shape.addRoundedRect(r,7,7);
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(0,0,0,65));
        p->drawRoundedRect(r.translated(3,4),7,7);
        QLinearGradient fill(r.topLeft(),r.bottomLeft());
        fill.setColorAt(0,QColor("#293039"));
        fill.setColorAt(1,QColor("#171e28"));
        p->fillPath(shape,fill);
        p->save();
        p->setClipPath(shape);
        QRectF top(r.left(),r.top(),r.width(),31);
        auto accent=category_color(op);
        QLinearGradient header(top.topLeft(),top.bottomRight());
        header.setColorAt(0,accent.darker(155));
        header.setColorAt(.65,accent.darker(128));
        header.setColorAt(1,accent.darker(172));
        p->fillRect(top,header);
        p->fillRect(QRectF(top.left(),top.bottom()-2,top.width(),2),
                    accent.lighter(124));
        p->setPen(QColor(255,255,255,24));
        p->drawLine(QPointF(top.left()+3,top.top()+1),
                    QPointF(top.right()-3,top.top()+1));
        p->restore();
        QColor border=pen().color();
        qreal borderWidth=1.3;
        if(border==QColor("#f16c76")) {
            borderWidth=2.6; // Compiler failure outranks selection.
        }else if(isSelected()) {
            border=QColor("#eca955");borderWidth=2.6;
        }else if(data(1).toBool()) {
            border=QColor("#78b8ea");borderWidth=2.0;
        }
        p->setPen(QPen(border,borderWidth));
        p->setBrush(Qt::NoBrush);
        p->drawPath(shape);
        if(data(1).toBool()) {
            p->setPen(QColor("#b6e3ff"));
            QFont badgeFont=p->font();
            badgeFont.setPixelSize(9);
            badgeFont.setBold(true);
            p->setFont(badgeFont);
            p->drawText(QRectF(r.left()+8,r.bottom()-20,r.width()-16,14),
                        Qt::AlignRight,QStringLiteral("GPU PREVIEW"));
        }
        if(has_literal_preview(op)||hasGpuExpressionPreview())
            drawLiteralPreview(p,op,r);
        p->restore();
    }
private:
    void drawLiteralPreview(QPainter* p,QString const& op,QRectF const& card) {
        // Not a simulated shader render: only literal/texture channel data
        // is represented. Shader evaluation belongs to the GPU viewport.
        QRectF tile(card.left()+14,card.top()+75,
                    op=="texture"?card.width()-94:card.width()-28,
                    hasGpuExpressionPreview()?83:(op=="texture"?83:56));
        if(tile.bottom()>card.bottom()-29)return;
        QPainterPath round;round.addRoundedRect(tile,4,4);
        p->save();p->setClipPath(round);
        p->fillRect(tile,QColor("#10161e"));
        for(int y=0;y<4;++y)
            for(int x=0;x<12;++x)
                if((x+y)&1)
                    p->fillRect(QRectF(tile.left()+x*tile.width()/12.,
                        tile.top()+y*tile.height()/4.,
                        tile.width()/12.+.5,tile.height()/4.+.5),
                        QColor("#27323d"));
        auto values=node_.value("value").toArray();
        QColor pigment("#7a96b1");
        if(op=="scalar") {
            double v=std::clamp(node_.value("value").toDouble(),0.,1.);
            pigment=QColor::fromRgbF(v,v,v);
        }else if(op=="color" || op=="vector3" || op=="vector2") {
            auto component=[&](int i,double fallback) {
                return i<values.size()?
                    std::clamp(values[i].toDouble(fallback),0.,1.):fallback;
            };
            pigment=QColor::fromRgbF(component(0,0.),
                component(1,0.),component(2,0.));
        }
        if(gpuAtlas_) {
            p->drawImage(tile,*gpuAtlas_,gpuAtlasSource_);
        }else if(!gpuPreview_.isNull()) {
            auto const scaled=gpuPreview_.scaled(
                tile.size().toSize(),Qt::KeepAspectRatio,
                Qt::SmoothTransformation);
            p->drawImage(QPointF(tile.center().x()-scaled.width()/2.,
                                 tile.center().y()-scaled.height()/2.),scaled);
        }else if(op!="texture") {
            p->fillRect(tile.adjusted(0,0,0,-14),pigment);
        }else if(!texturePreview_.isNull()) {
            // Real decoded texture texels from this material's VFS binding.
            // This thumbnail is NOT shader-expression GPU evaluation.
            auto const scaled=texturePreview_.scaled(
                tile.size().toSize(),Qt::KeepAspectRatio,
                Qt::SmoothTransformation);
            p->drawImage(QPointF(tile.center().x()-scaled.width()/2.,
                                 tile.center().y()-scaled.height()/2.),scaled);
        }else {
            // Texture nodes are slot references; no image exists in a
            // graph document. Do not display a fabricated texture thumbnail.
            p->setPen(QColor("#9cb7c5"));
            auto text=QStringLiteral("TEXTURE SLOT  •  ")+
                      node_.value("slot").toString("base_color").toUpper();
            QFont mono=p->font();mono.setPixelSize(10);mono.setBold(true);
            p->setFont(mono);
            p->drawText(tile,Qt::AlignCenter,text);
        }
        p->setPen(QColor("#d6e0e7"));
        QFont label=p->font();label.setPixelSize(10);
        p->setFont(label);
        if(hasGpuExpressionPreview()) {
            p->fillRect(QRectF(tile.left(),tile.bottom()-15,tile.width(),15),
                        QColor(10,16,22,215));
            p->drawText(QRectF(tile.left()+6,tile.bottom()-15,tile.width()-12,15),
                        Qt::AlignVCenter|Qt::AlignLeft,
                        QStringLiteral("ENGINE.RENDER GPU"));
        }else if(op!="texture") {
            auto title=op=="scalar"?
                QString("VALUE  %1").arg(node_.value("value").toDouble(),0,'g',4):
                QStringLiteral("AUTHORED CONSTANT");
            p->fillRect(QRectF(tile.left(),tile.bottom()-15,tile.width(),15),
                        QColor(10,16,22,215));
            p->drawText(QRectF(tile.left()+6,tile.bottom()-15,tile.width()-12,15),
                        Qt::AlignVCenter|Qt::AlignLeft,title);
        }
        p->restore();
        p->setPen(QPen(QColor("#647483"),.85));
        p->drawRoundedRect(tile,4,4);
    }
    QJsonObject node_;
    QImage texturePreview_;
    QImage gpuPreview_;
    std::shared_ptr<QImage> gpuAtlas_;
    QRect gpuAtlasSource_;
    QString textureReference_;
};

} // namespace northstarcpp::editor::material_visual

// NorthStar viewport pictograms: built-in, DPI-scalable, no font dependencies.
#pragma once
#include <QIcon>
#include <QPixmap>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QPen>
#include <cmath>
namespace northstarcpp::editor {
enum class ViewportGlyph {
    Perspective, Top, Bottom, Left, Right, Front, Back,
    Lit, Unlit, Wireframe, LitWire, Gpu, Show,
    Select, Move, Rotate, Scale, World, Local,
    GridSnap, AngleSnap, ScaleSnap, Speed, Camera, Options,
    Grid, Gizmo, Outline, Collider, Navigation, Frustum, Volumes,
    Icons, Debug, Skylight, Directional, Shadows, Fog, PostFX,
    Exposure, Reflections, Focus, FrameAll, Immersive, Bookmarks
};
inline QIcon viewportIcon(ViewportGlyph type) {
    const auto paint=[type](int size) {
        QPixmap pic(size,size);pic.fill(Qt::transparent);
        QPainter p(&pic);p.setRenderHint(QPainter::Antialiasing);
        p.scale(double(size)/24.,double(size)/24.);
        p.setPen(QPen(QColor("#dce9f4"),1.8,Qt::SolidLine,
                      Qt::RoundCap,Qt::RoundJoin));
        auto line=[&](qreal x,qreal y,qreal u,qreal v) {
            p.drawLine(QPointF(x,y),QPointF(u,v));
        };
        auto oval=[&](qreal x,qreal y,qreal r) {
            p.drawEllipse(QPointF(x,y),r,r);
        };
        auto box=[&](qreal x,qreal y,qreal w,qreal h) {
            p.drawRoundedRect(QRectF(x,y,w,h),1.6,1.6);
        };
        auto path=[&](std::initializer_list<QPointF> pts) {
            p.drawPolyline(QPolygonF(QList<QPointF>(pts)));
        };
        auto sun=[&]() {
            oval(12,12,3.4);
            for(int i=0;i<8;++i) {
                double t=i*3.141592653589793/4.;
                line(12+5.5*std::cos(t),12+5.5*std::sin(t),
                     12+8.5*std::cos(t),12+8.5*std::sin(t));
            }
        };
        switch(type) {
        case ViewportGlyph::Perspective:case ViewportGlyph::Camera:
            box(3,7,12,10);oval(9,12,2.5);path({{15,9},{21,6},{21,18},{15,15}});break;
        case ViewportGlyph::Top:case ViewportGlyph::Bottom:
        case ViewportGlyph::Left:case ViewportGlyph::Right:
        case ViewportGlyph::Front:case ViewportGlyph::Back: {
            box(4,4,16,16);
            if(type==ViewportGlyph::Top)path({{8,14},{12,9},{16,14}});
            if(type==ViewportGlyph::Bottom)path({{8,10},{12,15},{16,10}});
            if(type==ViewportGlyph::Left)path({{14,8},{9,12},{14,16}});
            if(type==ViewportGlyph::Right)path({{10,8},{15,12},{10,16}});
            if(type==ViewportGlyph::Front)oval(12,12,4);
            if(type==ViewportGlyph::Back){oval(12,12,3);oval(12,12,6);}
            break;
        }
        case ViewportGlyph::Lit:case ViewportGlyph::Directional:sun();break;
        case ViewportGlyph::Unlit:sun();line(4,20,20,4);break;
        case ViewportGlyph::Skylight:
            p.drawArc(QRectF(3,4,18,18),0,180*16);line(3,13,21,13);oval(12,10,2);break;
        case ViewportGlyph::Wireframe:case ViewportGlyph::LitWire:case ViewportGlyph::Local:
            path({{12,3},{20,7},{20,17},{12,21},{4,17},{4,7},{12,3}});
            line(4,7,12,11);line(20,7,12,11);line(12,11,12,21);
            if(type==ViewportGlyph::LitWire)oval(19,5,2);break;
        case ViewportGlyph::Gpu:
            box(6,6,12,12);box(9,9,6,6);
            for(int k=0;k<3;++k){int a=8+k*4;line(a,3,a,6);line(a,18,a,21);line(3,a,6,a);line(18,a,21,a);}
            break;
        case ViewportGlyph::Show:p.drawEllipse(QRectF(2,7,20,10));oval(12,12,3);break;
        case ViewportGlyph::Select:
            p.setBrush(QColor("#dce9f4"));
            p.drawPolygon(QPolygonF({{4,3},{5,20},{9,15},{12,21},{15,19},{12,13},{19,12}}));break;
        case ViewportGlyph::Move:case ViewportGlyph::Gizmo:
            line(12,3,12,21);line(3,12,21,12);
            path({{9,6},{12,3},{15,6}});path({{9,18},{12,21},{15,18}});
            path({{6,9},{3,12},{6,15}});path({{18,9},{21,12},{18,15}});break;
        case ViewportGlyph::Rotate:case ViewportGlyph::AngleSnap:
            p.drawArc(QRectF(4,4,16,16),35*16,275*16);path({{18,4},{21,7},{16,8}});
            if(type==ViewportGlyph::AngleSnap)oval(12,12,2);break;
        case ViewportGlyph::Scale:case ViewportGlyph::ScaleSnap:
            line(5,19,19,5);path({{13,5},{19,5},{19,11}});
            path({{5,13},{5,19},{11,19}});break;
        case ViewportGlyph::World:
            oval(12,12,9);p.drawEllipse(QRectF(8,3,8,18));line(3,12,21,12);break;
        case ViewportGlyph::Grid:case ViewportGlyph::GridSnap:
            for(int k=0;k<4;++k){qreal a=5+4.5*k;line(a,4,a,20);line(4,a,20,a);}
            if(type==ViewportGlyph::GridSnap){p.setBrush(QColor("#edbb79"));oval(12,12,2.2);}break;
        case ViewportGlyph::Speed:
            p.drawArc(QRectF(3,4,18,18),0,180*16);line(5,12,19,12);
            line(12,12,17,7);oval(12,12,1);break;
        case ViewportGlyph::Options:
            for(qreal y:{6.,12.,18.})line(3,y,21,y);
            for(const QPointF a:QList<QPointF>{{9,6},{16,12},{7,18}}){
                p.setBrush(QColor("#263444"));oval(a.x(),a.y(),2);
            }break;
        case ViewportGlyph::Outline:
            box(6,6,12,12);p.setPen(QPen(QColor("#edbb79"),1.5,Qt::DashLine));
            box(3,3,18,18);break;
        case ViewportGlyph::Collider:
            path({{7,3},{17,3},{22,12},{17,21},{7,21},{2,12},{7,3}});oval(12,12,3);break;
        case ViewportGlyph::Navigation:
            path({{5,18},{5,6},{12,10},{19,6},{19,18},{12,14},{5,18}});break;
        case ViewportGlyph::Frustum:
            path({{4,8},{12,3},{20,8},{16,20},{8,20},{4,8}});line(12,3,12,12);break;
        case ViewportGlyph::Volumes:box(3,4,14,14);box(7,7,14,14);break;
        case ViewportGlyph::Icons:oval(12,12,8);oval(12,12,2);break;
        case ViewportGlyph::Debug:
            box(7,6,10,14);line(4,10,7,10);line(17,10,20,10);
            line(4,16,7,16);line(17,16,20,16);break;
        case ViewportGlyph::Shadows:case ViewportGlyph::Exposure:
            oval(12,12,8);p.setPen(Qt::NoPen);p.setBrush(QColor("#dce9f4"));
            p.drawPie(QRectF(4,4,16,16),
                      (type==ViewportGlyph::Shadows?90:270)*16,180*16);break;
        case ViewportGlyph::Fog:
            line(3,8,21,8);line(5,12,19,12);line(3,16,21,16);break;
        case ViewportGlyph::PostFX:
            path({{12,2},{14,9},{21,12},{14,14},{12,21},{10,14},{3,12},{10,9},{12,2}});break;
        case ViewportGlyph::Reflections:
            path({{3,6},{10,4},{10,20},{3,18},{3,6}});
            path({{21,6},{14,4},{14,20},{21,18},{21,6}});line(12,3,12,21);break;
        case ViewportGlyph::Focus:
            oval(12,12,6);oval(12,12,1.5);
            line(12,2,12,6);line(12,18,12,22);
            line(2,12,6,12);line(18,12,22,12);break;
        case ViewportGlyph::FrameAll:case ViewportGlyph::Immersive:
            path({{9,3},{3,3},{3,9}});path({{15,3},{21,3},{21,9}});
            path({{3,15},{3,21},{9,21}});path({{15,21},{21,21},{21,15}});
            if(type==ViewportGlyph::Immersive)line(9,12,15,12);break;
        case ViewportGlyph::Bookmarks:
            path({{6,3},{18,3},{18,21},{12,17},{6,21},{6,3}});break;
        }
        p.end();return pic;
    };
    QIcon result;
    result.addPixmap(paint(24));result.addPixmap(paint(48));
    return result;
}
} // namespace northstarcpp::editor

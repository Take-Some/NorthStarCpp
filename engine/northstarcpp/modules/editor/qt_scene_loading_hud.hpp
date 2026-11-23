// NorthStar Engine — procedural, lightweight loader HUD.
// No external resources, GPU dependencies, fake telemetry or project assets.
// The source for the progress indicator is always real loader checkpoints.
#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRectF>
#include <QWidget>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace northstarcpp::editor::loadinghud {

inline void paintBackdrop(QPainter& painter,QRectF const& panel,
                          qint64 elapsedMs,int completed,int total,
                          bool motionEnabled) {
    painter.save();
    painter.translate(panel.topLeft());
    painter.scale(panel.width()/850.0,panel.height()/480.0);
    constexpr qreal w=850.0,h=480.0;
    const qreal seconds=motionEnabled ? qreal(elapsedMs)/1000.0 : 0.0;
    const qreal sweep=std::fmod(seconds*75.0,520.0)-25.0;
    const qreal fraction=qreal(std::clamp(completed,0,std::max(total,1)))/
                         qreal(std::max(total,1));

    // Technical field lines. Opacities are deliberately subtle so the
    // original embedded brand artwork and dynamic loading text remain clear.
    painter.setPen(QPen(QColor(85,156,218,20),.6));
    for(int x=22;x<850;x+=32)
        painter.drawLine(QPointF(x,18),QPointF(x,h-16));
    for(int y=21;y<480;y+=32)
        painter.drawLine(QPointF(18,y),QPointF(w-18,y));

    // A restrained scan pulse; animation is decorative, never progress data.
    if(motionEnabled) {
        QLinearGradient scan(0,sweep-44,0,sweep+44);
        scan.setColorAt(0,QColor(44,157,245,0));
        scan.setColorAt(.5,QColor(46,164,255,20));
        scan.setColorAt(1,QColor(44,157,245,0));
        painter.fillRect(QRectF(12,sweep-44,w-24,88),scan);
        painter.setPen(QPen(QColor(122,205,255,38),.8));
        painter.drawLine(QPointF(12,sweep),QPointF(w-12,sweep));
    }

    // Blueprint routing beneath the decorative emblem, at the right.
    painter.setPen(QPen(QColor(51,165,251,55),1.0));
    QPainterPath conduit;
    conduit.moveTo(510,92);
    conduit.lineTo(556,92);
    conduit.lineTo(579,115);
    conduit.lineTo(650,115);
    conduit.moveTo(540,330);
    conduit.lineTo(583,330);
    conduit.lineTo(605,352);
    conduit.lineTo(797,352);
    painter.drawPath(conduit);

    const QPointF center(692,226);
    const qreal pulse=motionEnabled ? (std::sin(seconds*2.1)+1.0)*.5 : .35;
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(64,159,240,38+int(pulse*30)),1.2));
    painter.drawEllipse(center,107,107);
    painter.setPen(QPen(QColor(100,209,255,70),1.3));
    painter.drawArc(QRectF(center.x()-98,center.y()-98,196,196),
                    int((20+seconds*17)*16),76*16);
    painter.drawArc(QRectF(center.x()-98,center.y()-98,196,196),
                    int((197+seconds*11)*16),33*16);
    painter.setPen(QPen(QColor(129,212,255,38),.85));
    for(int i=0;i<48;++i) {
        const qreal angle=qreal(i)*2.0*M_PI/48.0;
        const qreal radius=i%4==0?109.0:112.0;
        const qreal outer=i%4==0?119.0:115.0;
        painter.drawLine(
            center+QPointF(std::cos(angle)*radius,std::sin(angle)*radius),
            center+QPointF(std::cos(angle)*outer,std::sin(angle)*outer));
    }

    // Native, deterministic particle motes (no allocations/particles system).
    if(motionEnabled) {
        for(int i=0;i<14;++i) {
            const qreal x=548+qreal((i*103)%245);
            const qreal y=62+std::fmod(qreal(i*71)+seconds*(8+i%3*5),345.0);
            const int alpha=24+(i%4)*15;
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(106,198,255,alpha));
            painter.drawEllipse(QPointF(x,y),i%5==0?1.5:0.8,i%5==0?1.5:0.8);
        }
    }

    // Minimal footer guide: avoid decorative corner brackets competing with
    // the typography and real checkpoint matrix.
    // Only actual completed stages can advance this underline.
    painter.setPen(QPen(QColor(55,136,204,75),1.0));
    painter.drawLine(QPointF(50,463),QPointF(800,463));
    if(fraction>0.) {
        painter.setPen(QPen(QColor(83,211,255,210),2.0,
                            Qt::SolidLine,Qt::RoundCap));
        painter.drawLine(QPointF(50,463),
                         QPointF(50+750*fraction,463));
    }
    painter.restore();
}

// Dedicated widget for real (not predicted) boot/scene checkpoint status.
// Animating the active marker never alters the number of completed stages.
class StageRail final:public QWidget {
public:
    explicit StageRail(QWidget* parent=nullptr):QWidget(parent) {
        setObjectName("northstarLoaderStageRail");
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFixedHeight(39);
        clock_.start();
        setStages(0,8);
    }

    void setStages(int completed,int total) {
        total_=std::clamp(total,1,64);
        completed_=std::clamp(completed,0,total_);
        setProperty("completedStages",completed_);
        setProperty("totalStages",total_);
        setAccessibleDescription(
            QString("%1 of %2 actual loading checkpoints completed")
                .arg(completed_).arg(total_));
        update();
    }

    void setMotionEnabled(bool enabled) {
        motion_enabled_=enabled;
        update();
    }

    int completedStages() const {return completed_;}
    int totalStages() const {return total_;}

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if(width()<=0)return;
        constexpr qreal spacing=5.0;
        const qreal usable=width()-qreal(total_-1)*spacing;
        if(usable<=0.)return;
        const qreal segment=usable/qreal(total_);
        const qreal seconds=qreal(clock_.elapsed())/1000.0;
        const qreal pulse=motion_enabled_ ?
            (1.0+std::sin(seconds*5.1))*.5 : .65;
        auto font=p.font();
        font.setFamily("Consolas");
        font.setPointSizeF(8);
        font.setWeight(QFont::DemiBold);
        p.setFont(font);
        for(int i=0;i<total_;++i) {
            const bool done=i<completed_;
            const bool current=i==completed_ && completed_<total_;
            const qreal x=qreal(i)*(segment+spacing);
            const QRectF segmentRect(x,5,segment,9);
            p.setPen(QPen(
                done?QColor(96,206,255,220):
                current?QColor(114,211,255,90+int(110*pulse)):
                        QColor(90,148,207,52),.9));
            p.setBrush(
                done?QColor(65,167,242,178):
                current?QColor(62,157,239,27+int(pulse*66)):
                        QColor(51,96,143,38));
            p.drawRoundedRect(segmentRect,2.2,2.2);
            if(current) {
                p.setPen(QPen(QColor(149,222,255,120+int(100*pulse)),1.3));
                p.drawLine(QPointF(x+2,17),QPointF(x+segment-2,17));
            }
            // Stage indices make the order auditable. Skip overlapping labels
            // for extreme stage counts instead of drawing unreadable text.
            if(total_<=18 || i%std::max(1,total_/12)==0) {
                p.setPen(done?QColor(127,206,255,175):
                         current?QColor(205,239,255,230):
                                 QColor(113,150,192,125));
                p.drawText(QRectF(x,22,segment,13),
                           Qt::AlignHCenter|Qt::AlignVCenter,
                           QString("%1").arg(i+1,2,10,QChar('0')));
            }
        }
    }

private:
    QElapsedTimer clock_;
    int completed_=0;
    int total_=8;
    bool motion_enabled_=true;
};

} // namespace northstarcpp::editor::loadinghud

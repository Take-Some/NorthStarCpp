// Frameless NorthStar preloading window: drag, progress, lifecycle regression.
// Uses the same dialog class in the isolated helper and in-process fallback.
#include "qt_scene_loading_dialog.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QLabel>
#include <QMouseEvent>
#include <QProgressBar>
#include <QToolButton>
#include <QPoint>
#include <QWidget>

#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition,char const* message) {
    if(!condition)throw std::runtime_error(message);
}

void dispatchMouse(QWidget* target,QEvent::Type type,QPoint local,
                   QPoint global,Qt::MouseButton button,Qt::MouseButtons buttons) {
    QMouseEvent event(type,QPointF(local),QPointF(global),
                      button,buttons,Qt::NoModifier);
    QCoreApplication::sendEvent(target,&event);
}

void drag(QWidget* target,QPoint delta) {
    const QPoint local(8,8);
    const QPoint origin=target->mapToGlobal(local);
    dispatchMouse(target,QEvent::MouseButtonPress,local,origin,
                  Qt::LeftButton,Qt::LeftButton);
    dispatchMouse(target,QEvent::MouseMove,local+delta,origin+delta,
                  Qt::NoButton,Qt::LeftButton);
    dispatchMouse(target,QEvent::MouseButtonRelease,local+delta,origin+delta,
                  Qt::LeftButton,Qt::NoButton);
}

} // namespace

int main(int argc,char** argv) {
    QApplication app(argc,argv);
    try {
        northstarcpp::editor::QtSceneLoadingDialog dialog("Test project");
        dialog.show();
        app.processEvents();
        auto* brand=dialog.findChild<QLabel*>("levelLoadBrand");
        auto* phase=dialog.findChild<QLabel*>("levelLoadPhase");
        auto* progress=dialog.findChild<QProgressBar*>("levelLoadProgress");
        auto* rail=static_cast<northstarcpp::editor::loadinghud::StageRail*>(
            dialog.findChild<QWidget*>("northstarLoaderStageRail"));
        auto* percent=dialog.findChild<QLabel*>("levelLoadPercent");
        auto* motion=dialog.findChild<QToolButton*>(
            "northstarLoadingMotionToggle");
        auto* spinner=static_cast<
            northstarcpp::editor::QtNorthStarLoadingSpinner*>(
                dialog.findChild<QWidget*>("northstarLoadingSpinner"));
        require(brand && phase && progress && rail && percent && motion && spinner,
                "Loading dialog HUD widgets missing");
        require(motion->isChecked() && spinner->isAnimating(),
                "Loader should begin with motion enabled");
        require(dialog.windowFlags().testFlag(Qt::FramelessWindowHint),
                "Preloader lost frameless behavior");
        require(progress->value()==0,"Initial progress incorrect");

        // A child label must be draggable even though it receives mouse input.
        const QPoint first=dialog.pos();
        drag(brand,{43,29});
        require(dialog.pos()==first+QPoint(43,29),
                "Title label drag did not move the frameless dialog");
        dialog.advance(3,"Loading YMAT","Verifying texture dependencies");
        require(progress->value()==3 && phase->text()=="Loading YMAT",
                "Dragging interfered with progress updates");

        const QPoint second=dialog.pos();
        drag(phase,{-16,19});
        require(dialog.pos()==second+QPoint(-16,19),
                "Status label drag did not move the dialog");

        // Empty panel background is also draggable, not just Qt label widgets.
        const QPoint third=dialog.pos();
        drag(&dialog,{25,12});
        require(dialog.pos()==third+QPoint(25,12),
                "Panel background drag did not move the dialog");

        // Right mouse must not start a drag.
        const QPoint beforeRight=dialog.pos();
        const QPoint local(7,7);
        const QPoint global=brand->mapToGlobal(local);
        dispatchMouse(brand,QEvent::MouseButtonPress,local,global,
                      Qt::RightButton,Qt::RightButton);
        dispatchMouse(brand,QEvent::MouseMove,local+QPoint(21,12),
                      global+QPoint(21,12),Qt::NoButton,Qt::RightButton);
        dispatchMouse(brand,QEvent::MouseButtonRelease,local,global,
                      Qt::RightButton,Qt::NoButton);
        require(dialog.pos()==beforeRight,"Right click moved the loader");

        // A manually relocated window must retain its position when re-shown.
        dialog.hide();
        dialog.show();
        app.processEvents();
        require(dialog.pos()==beforeRight,
                "Preloader snapped back to screen center after being dragged");
        require(progress->value()==3,"Progress state lost across re-show");

        // Extended 13-step boot pipeline: never invent progress on a timer.
        dialog.configureStages(13,4);
        require(rail->totalStages()==13 && rail->completedStages()==0 &&
                progress->maximum()==13 && percent->text()=="0%",
                "Boot pipeline stage reset or initial percent is wrong");
        dialog.advance(7,"Streaming map","Waiting for real native assets");
        require(rail->completedStages()==7 && progress->value()==7 &&
                percent->text()=="54%",
                "Real stage count and displayed percentage diverged");

        // Motion is an opt-in visual toggle, never a loader cancellation.
        motion->click();
        require(!motion->isChecked() && motion->text()=="FX  OFF" &&
                !spinner->isAnimating() && progress->value()==7,
                "Disabling visual FX stopped or altered project loading");
        dialog.advance(8,"Uploading resources","GPU residency queued");
        require(progress->value()==8 && rail->completedStages()==8 &&
                percent->text()=="62%",
                "Progress stopped while reduced motion mode was active");
        motion->click();
        require(motion->isChecked() && spinner->isAnimating(),
                "Re-enabling loader motion failed");

        const auto frame=dialog.grab().toImage();
        require(!frame.isNull() && frame.width()==dialog.width() &&
                frame.height()==dialog.height(),
                "Cinematic loading HUD did not render to the Qt surface");
        dialog.close();
        std::cout<<"NorthStar loading window drag/progress/re-show: PASS\n";
        return 0;
    }catch(std::exception const& error) {
        std::cerr<<"NorthStar loading window drag: "<<error.what()<<'\n';
        return 1;
    }
}

// NorthStarCpp Qt timeline interaction QA: event-loop driven user gestures.
// Offscreen Qt checks callback, native XML serialization and Cancel/Save semantics.
// It does not certify graphics-provider GPU pixel output.
#include "../engine/northstarcpp/modules/editor/qt_sky_timecycle_editor.hpp"
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QFile>
#include <QDir>
#include <QPixmap>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>
namespace sky=northstarcpp::editor::sky_timeline;
static void verify(bool condition,char const* message) {
    if(!condition)throw std::runtime_error(message);
}
int main(int argc,char** argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication app(argc,argv);
    try {
        QTemporaryDir work;
        verify(work.isValid(),"Cannot create temporary Qt TimeCycle project");
        const auto xml=work.path()+"/timecycles/test.xml";
        verify(QDir().mkpath(work.path()+"/timecycles"),"Cannot create XML folder");
        const QByteArray initial=R"xml(<?xml version="1.0" encoding="UTF-8"?>
<timecycle version="1">
  <key hour="0" sunIntensity=".1" moonIntensity=".5" cloudCoverage=".3"
       fogDensity=".02" haze=".4" starDensity=".7"/>
  <key hour="12" sunIntensity="1.3" moonIntensity=".1" cloudCoverage=".5"
       fogDensity=".01" haze=".2" starDensity=".1"/>
  <volume id="qt_test_rain" kind="weather" shape="box"
          x="1" y="2" z="3" hx="8" hy="4" hz="7"
          radius="6" fade="2" strength="1" priority="10" enabled="true"
          precipitation="rain" precipitationIntensity=".7"
          sunIntensity=".6" moonIntensity=".2" cloudCoverage=".8"
          fogDensity=".09" haze=".7" starDensity=".1"/>
</timecycle>)xml";
        {
            QFile out(xml);
            verify(out.open(QIODevice::WriteOnly),"Cannot open initial XML");
            verify(out.write(initial)==initial.size(),"Cannot write initial XML");
        }
        int callback_count=0;
        double latest=-1;
        std::string failure;
        auto callback=[&](double hour){++callback_count;latest=hour;};
        auto interaction=[&](bool save) {
            QTimer::singleShot(0,[&,save] {
                std::fprintf(stderr,"[QT QA] event loop callback save=%d\n",int(save));
                std::fflush(stderr);
                QDialog* dlg=qobject_cast<QDialog*>(
                    QApplication::activeModalWidget());
                if(!dlg) {
                    for(auto* widget:QApplication::topLevelWidgets())
                        if(widget->objectName()=="skyTimeCycleTimeline")
                            dlg=qobject_cast<QDialog*>(widget);
                }
                if(!dlg) {
                    failure="TimeCycle dialog did not become active";
                    QApplication::exit(2);return;
                }
                std::fprintf(stderr,"[QT QA] dialog discovered\n");
                std::fflush(stderr);
                auto* clock=dlg->findChild<QSlider*>("skyTimeCycleClock");
                auto* debugger=dlg->findChild<QLabel*>("skyTimeCycleDebugger");
                auto* keys=dlg->findChild<QTableWidget*>("skyTimeCycleKeys");
                auto* zones=dlg->findChild<QTableWidget*>("skyTimeCycleVolumes");
                auto* buttons=dlg->findChild<QDialogButtonBox*>();
                if(!clock||!debugger||!keys||!zones||!buttons) {
                    failure="TimeCycle Qt controls were not mounted";
                    dlg->reject();return;
                }
                if(zones->rowCount()!=1 || keys->rowCount()!=2) {
                    failure="Authored XML rows not displayed";dlg->reject();return;
                }
                clock->setValue(save?1035:570);
                std::fprintf(stderr,"[QT QA] moved clock\n");
                std::fflush(stderr);
                if(debugger->text().contains("Invalid TimeCycle")) {
                    failure="Timeline debugger produced invalid sample";
                    dlg->reject();return;
                }
                if(save) {
                    keys->item(1,2)->setText("0.18");
                    auto* saveButton=buttons->button(QDialogButtonBox::Save);
                    if(!saveButton){failure="Save action missing";dlg->reject();return;}
                    saveButton->click();
                }else {
                    auto* cancelButton=buttons->button(QDialogButtonBox::Cancel);
                    if(!cancelButton){failure="Cancel action missing";dlg->reject();return;}
                    cancelButton->click();
                }
            });
        };
        interaction(false);
        const bool saved_cancel=sky::edit(nullptr,xml,12.,callback);
        verify(!saved_cancel,"Cancel unexpectedly saved XML");
        {
            QFile file(xml);
            verify(file.open(QIODevice::ReadOnly),"Cannot read cancelled XML");
            verify(file.readAll()==initial,"Cancel mutated project XML asset");
        }
        verify(failure.empty(),failure.c_str());
        verify(callback_count==1 && std::abs(latest-9.5)<.001,
            "GUI scrub did not call native GPU-preview callback with 9:30");
        interaction(true);
        const bool saved=sky::edit(nullptr,xml,12.,callback);
        verify(failure.empty(),failure.c_str());
        verify(saved,"Qt Save did not accept TimeCycle changes");
        verify(callback_count==2 && std::abs(latest-17.25)<.001,
               "GUI did not issue 17:15 GPU scrub");
        QFile file(xml);
        verify(file.open(QIODevice::ReadOnly),"Cannot read saved XML");
        const auto data=file.readAll().toStdString();
        const auto profile=northstarcpp::timecycle_profile::parse(data);
        verify(profile.keys.size()==2 && profile.volumes.size()==1,
               "Qt save did not preserve keyframe/volume structure");
        verify(std::abs(profile.keys[1].values.moon_intensity-.18)<.0001,
               "Qt save lost edited material timecycle parameter");
        verify(profile.volumes[0].precipitation==
               northstarcpp::SkyPrecipitation::Rain &&
               std::abs(profile.volumes[0].precipitation_intensity-.7)<.0001,
               "Qt XML save lost rain type/intensity");
        std::puts("PASS Qt TimeCycle timeline: scrub callback, Cancel, Save, XML reload");
        return 0;
    }catch(std::exception const& e) {
        std::fprintf(stderr,"FAIL Qt TimeCycle timeline: %s\n",e.what());
        return 1;
    }
}

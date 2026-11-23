#include "../../engine/northstarcpp/modules/editor/qt_terrain_studio.hpp"
#include "../../engine/northstarcpp/modules/editor/qt_editor_viewport.hpp"
#include "../../engine/northstarcpp/modules/editor/qt_landscape_heightmap.hpp"
#include <northstarcpp/terrain_authoring.hpp>
#include <QApplication>
#include <QDialog>
#include <QDockWidget>
#include <QMainWindow>
#include <QScrollArea>
#include <QFormLayout>
#include <QGroupBox>
#include <QLineEdit>
#include <QToolButton>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QDialogButtonBox>
#include <QComboBox>
#include <QTabBar>
#include <QMouseEvent>
#include <QSpinBox>
#include <QKeyEvent>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <boost/property_tree/json_parser.hpp>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>
int main(int argc,char** argv) {
    QApplication application(argc,argv);
    QTemporaryDir tmp;
    if(!tmp.isValid())throw std::runtime_error("Temp project unavailable");
    const std::filesystem::path project(tmp.path().toStdString());
    bool visited=false,painted=false;
    QTimer::singleShot(35,[&] {
        QDialog* dialog=nullptr;
        for(auto* item:QApplication::topLevelWidgets()) {
            auto* candidate=qobject_cast<QDialog*>(item);
            if(candidate && candidate->windowTitle().contains("Terrain & Landscape"))
                dialog=candidate;
        }
        if(!dialog)return;
        visited=true;
        QWidget* canvas=nullptr;
        for(auto* widget:dialog->findChildren<QWidget*>())
            if(widget->minimumWidth()>=350 && widget->minimumHeight()>=350) {
                canvas=widget;break;
            }
        if(canvas) {
            QPointF pos(canvas->width()/2.,canvas->height()/2.);
            QMouseEvent stroke(QEvent::MouseButtonPress,pos,pos,pos,Qt::LeftButton,
                               Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(canvas,&stroke);
            QMouseEvent release(QEvent::MouseButtonRelease,pos,pos,pos,Qt::LeftButton,
                                Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(canvas,&release);
            QMouseEvent subtract(QEvent::MouseButtonPress,pos,pos,pos,Qt::LeftButton,
                                 Qt::LeftButton,Qt::ShiftModifier);
            QApplication::sendEvent(canvas,&subtract);
            QApplication::sendEvent(canvas,&release);
            QKeyEvent undo(QEvent::KeyPress,Qt::Key_Z,Qt::ControlModifier);
            QKeyEvent redo(QEvent::KeyPress,Qt::Key_Y,Qt::ControlModifier);
            QApplication::sendEvent(canvas,&undo);
            QApplication::sendEvent(canvas,&redo);
            QApplication::sendEvent(canvas,&undo);
            painted=true;
        }
        auto* box=dialog->findChild<QDialogButtonBox*>();
        if(box && box->button(QDialogButtonBox::Save))
            box->button(QDialogButtonBox::Save)->click();
        else dialog->reject();
    });
    QTimer::singleShot(5000,[] {
        for(auto* widget:QApplication::topLevelWidgets())
            if(auto* dialog=qobject_cast<QDialog*>(widget))dialog->reject();
    });
    northstarcpp::editor::openTerrainStudio(
        nullptr,project/"level.nscene","TestPawn",32.,32.);
    if(!visited||!painted)throw std::runtime_error("Qt terrain map was not painted");
    auto file=project/"assets/streaming/landscape.nterrain.xml";
    if(!std::filesystem::is_regular_file(file))
        throw std::runtime_error("Qt terrain did not save native XML asset");
    auto doc=northstarcpp::world::TerrainEditDocument::load(file);
    if(!doc.modified_heights() || doc.height_delta(32.,32.)<=0.)
        throw std::runtime_error("Qt terrain brush did not modify elevation");
    boost::property_tree::ptree config;
    boost::property_tree::read_json(
        (project/"assets/streaming/procedural_terrain.json").string(),config);
    if(!config.get<bool>("enabled") || 
       config.get<std::string>("edit_asset")!="assets/streaming/landscape.nterrain.xml")
        throw std::runtime_error("Qt terrain did not register runtime asset");
    std::optional<northstarcpp::editor::LandscapeCreateRequest> created;
    QTimer::singleShot(40,[&] {
        for(auto* widget:QApplication::topLevelWidgets()) {
            auto* dialog=qobject_cast<QDialog*>(widget);
            if(!dialog || !dialog->windowTitle().contains("Terrain"))continue;
            auto* button=dialog->findChild<QPushButton*>(
                "createLandscapeEntityButton");
            if(button)button->click();
            dialog->accept();
        }
    });
    northstarcpp::editor::openTerrainStudio(
        nullptr,project/"level.nscene","",0,0,nullptr,
        [&](northstarcpp::editor::LandscapeCreateRequest const& request){
            created=request;
            return true;
        });
    if(!created || created->name!="Landscape" ||
       !created->definition.terrain.finite ||
       created->definition.components_x!=8 ||
       created->definition.components_z!=8)
        throw std::runtime_error("Qt Manage did not prepare finite Landscape Entity");
    auto const createdFile=project/created->definition.asset;
    if(!std::filesystem::exists(createdFile))
        throw std::runtime_error("Qt Manage did not save landscape XML asset");
    boost::property_tree::read_json(
        (project/"assets/streaming/procedural_terrain.json").string(),config);
    if(!config.get<bool>("finite") ||
       config.get<std::string>("edit_asset")!=created->definition.asset)
        throw std::runtime_error("Qt Manage did not publish placed Landscape config");
    namespace heightmaps=northstarcpp::editor::landscape;
    heightmaps::Heightmap source{{9,9},std::vector<std::uint16_t>(81)};
    for(std::size_t i=0;i<source.samples.size();++i)
        source.samples[i]=std::uint16_t(30001u+i*321u);
    const auto png=tmp.filePath("heightmap.png");
    const auto raw=tmp.filePath("heightmap.r16");
    heightmaps::writeHeightmap(png,source,false);
    heightmaps::writeHeightmap(raw,source,false);
    if(heightmaps::readHeightmap(png,{}).samples!=source.samples ||
       heightmaps::readHeightmap(raw,source.size).samples!=source.samples)
        throw std::runtime_error("Heightmap roundtrip lost 16-bit precision");
    const auto fitted=heightmaps::fitHeightmap(source,{5,7},true,true);
    if(fitted.samples.front()!=source.samples[72] || fitted.samples.back()!=source.samples[8])
        throw std::runtime_error("Heightmap flip/resample did not keep the source endpoints");
    std::optional<northstarcpp::editor::LandscapeCreateRequest> imported;
    QTimer::singleShot(40,[&] {
        for(auto* widget:QApplication::topLevelWidgets()) {
            auto* dialog=qobject_cast<QDialog*>(widget);
            if(!dialog || !dialog->windowTitle().contains("Terrain & Landscape"))continue;
            dialog->findChild<QLineEdit*>("landscapeName")->setText("Imported Heights");
            dialog->findChild<QComboBox*>("landscapeHeightSource")->setCurrentIndex(1);
            dialog->findChild<QLineEdit*>("landscapeHeightmapFile")->setText(png);
            dialog->findChild<QComboBox*>("landscapeComponentResolution")->setCurrentIndex(0);
            dialog->findChild<QComboBox*>("landscapeSectionsPerComponent")->setCurrentIndex(1);
            dialog->findChild<QCheckBox*>("landscapeEnableEditLayers")->setChecked(true);
            dialog->findChild<QSpinBox*>("landscapeComponentsX")->setValue(1);
            dialog->findChild<QSpinBox*>("landscapeComponentsZ")->setValue(1);
            dialog->findChild<QPushButton*>("createLandscapeEntityButton")->click();
            dialog->accept();
        }
    });
    northstarcpp::editor::openTerrainStudio(
        nullptr,project/"height_lab.nscene","",0,0,nullptr,
        [&](northstarcpp::editor::LandscapeCreateRequest const& request) {
            imported=request;
            return true;
        });
    if(!imported)
        throw std::runtime_error("Import from File did not create a Landscape");
    const auto importedDoc=northstarcpp::world::TerrainEditDocument::load(
        project/imported->definition.asset);
    if(importedDoc.edit_layer_count()!=2 || importedDoc.config().sections_per_axis!=2 ||
       imported->definition.terrain.sections_per_axis!=2)
        throw std::runtime_error("Landscape Create did not persist Edit Layers and 2x2 sections");
    if(importedDoc.export_heightmap_r16(heightmaps::minDefaultHeight,
        heightmaps::maxDefaultHeight,[](double,double){return 0.;})!=source.samples)
        throw std::runtime_error("Imported Landscape did not retain PNG heights");

    QTimer::singleShot(40,[&] {
        for(auto* widget:QApplication::topLevelWidgets()) {
            auto* dialog=qobject_cast<QDialog*>(widget);
            if(!dialog || !dialog->windowTitle().contains("Terrain & Landscape"))continue;
            auto* tabs=dialog->findChild<QTabBar*>("landscapeModeTabs");
            auto* tools=dialog->findChild<QComboBox*>("landscapeSculptTool");
            auto* copy=dialog->findChild<QPushButton*>("landscapeCopyHeights");
            auto* paste=dialog->findChild<QPushButton*>("landscapePasteHeights");
            auto* mirror=dialog->findChild<QPushButton*>("landscapeMirrorHeights");
            QWidget* canvas=nullptr;
            for(auto* candidate:dialog->findChildren<QWidget*>())
                if(candidate->minimumWidth()>=350 && candidate->minimumHeight()>=350) {
                    canvas=candidate;
                    break;
                }
            if(!canvas || !tabs || !tools || !copy || !paste || !mirror)
                throw std::runtime_error("Landscape height region controls missing");
            const auto click=[&](double x,double z) {
                QPointF pos(canvas->width()*(x/512.+.5),canvas->height()*(z/512.+.5));
                QMouseEvent down(QEvent::MouseButtonPress,pos,pos,pos,Qt::LeftButton,
                                 Qt::LeftButton,Qt::NoModifier);
                QMouseEvent up(QEvent::MouseButtonRelease,pos,pos,pos,Qt::LeftButton,
                               Qt::NoButton,Qt::NoModifier);
                QApplication::sendEvent(canvas,&down);
                QApplication::sendEvent(canvas,&up);
            };
            tabs->setCurrentIndex(1);
            tools->setCurrentIndex(tools->findText("Region Copy / Paste"));
            if(!tools->isVisible() || !copy->isVisible())
                throw std::runtime_error("Height region must keep the Sculpt tool selector visible");
            click(-24.,-24.);
            click(-8.,-8.);
            copy->click();
            paste->click();
            click(16.,16.);
            tools->setCurrentIndex(tools->findText("Mirror"));
            mirror->click();
            auto* layers=dialog->findChild<QComboBox*>("landscapeActiveEditLayer");
            auto* visible=dialog->findChild<QCheckBox*>("landscapeLayerVisible");
            auto* properties=dialog->findChild<QToolButton*>("landscapeEditLayerProperties");
            if(!layers || layers->count()!=2 || !visible || !properties || !visible->isHidden())
                throw std::runtime_error("Landscape layer properties did not open compactly");
            properties->setChecked(true);
            if(visible->isHidden())
                throw std::runtime_error("Landscape layer visibility control is inaccessible");
            tools->setCurrentIndex(tools->findText("Visibility"));
            if(tools->currentText()!="Visibility")
                throw std::runtime_error("Landscape Visibility is unavailable");
            click(0.,0.);
            visible->click();
            visible->click();
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        }
    });
    northstarcpp::editor::openTerrainStudio(
        nullptr,project/"height_lab.nscene","",0,0,nullptr,{},imported);
    const auto editedHeights=northstarcpp::world::TerrainEditDocument::load(
        project/imported->definition.asset);
    if(!editedHeights.visibility_hole(1.,1.) || !editedHeights.edit_layer(1).visible)
        throw std::runtime_error("Visibility stroke was lost after toggling and reloading a layer");
    const auto mirrored=editedHeights.export_heightmap_r16(
            heightmaps::minDefaultHeight,heightmaps::maxDefaultHeight,
            [](double,double){return 0.;});
    if(mirrored[60]!=source.samples[20] || mirrored[21]!=source.samples[19])
        throw std::runtime_error("Qt Landscape region paste or mirror did not reach the heightmap");

    bool selectedOpened=false;
    QTimer::singleShot(40,[&] {
        for(auto* widget:QApplication::topLevelWidgets()) {
            auto* dialog=qobject_cast<QDialog*>(widget);
            if(!dialog || !dialog->windowTitle().contains("Terrain"))continue;
            selectedOpened=
                dialog->findChild<QPushButton*>("createLandscapeEntityButton")==nullptr;
            auto* tabs=dialog->findChild<QTabBar*>("landscapeModeTabs");
            auto* action=dialog->findChild<QComboBox*>("landscapeComponentAction");
            if(!tabs || tabs->currentIndex()!=0 || !action)
                throw std::runtime_error("Manage tab not active for selected Landscape");
            action->setCurrentIndex(2); // Delete component
            for(auto* canvas:dialog->findChildren<QWidget*>()) {
                if(canvas->minimumWidth()<350 || canvas->minimumHeight()<350)
                    continue;
                QPointF click(canvas->width()*.0625,canvas->height()*.0625);
                QMouseEvent down(QEvent::MouseButtonPress,click,click,click,
                     Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
                QApplication::sendEvent(canvas,&down);
                break;
            }
            if(auto* box=dialog->findChild<QDialogButtonBox*>()) {
                if(auto* save=box->button(QDialogButtonBox::Save))
                    save->click();
            }
        }
    });
    northstarcpp::editor::openTerrainStudio(
        nullptr,project/"level.nscene","",0.,0.,nullptr,{},created);
    if(!selectedOpened || !std::filesystem::exists(createdFile))
        throw std::runtime_error("Selected Landscape editing reopened wrong asset");
    auto edited=northstarcpp::world::TerrainEditDocument::load(createdFile);
    if(edited.component_enabled({0,0}) || edited.disabled_components()!=1)
        throw std::runtime_error("Qt Manage Delete did not persist component mask");
    QTimer::singleShot(40,[&] {
        for(auto* widget:QApplication::topLevelWidgets()) {
            auto* dialog=qobject_cast<QDialog*>(widget);
            if(!dialog || !dialog->windowTitle().contains("Terrain"))continue;
            auto* action=dialog->findChild<QComboBox*>("landscapeComponentAction");
            if(!action)continue;
            action->setCurrentIndex(1); // Add / Restore component
            for(auto* canvas:dialog->findChildren<QWidget*>()) {
                if(canvas->minimumWidth()<350 || canvas->minimumHeight()<350)
                    continue;
                QPointF click(canvas->width()*.0625,canvas->height()*.0625);
                QMouseEvent down(QEvent::MouseButtonPress,click,click,click,
                     Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
                QApplication::sendEvent(canvas,&down);
                break;
            }
            if(auto* box=dialog->findChild<QDialogButtonBox*>())
                if(auto* save=box->button(QDialogButtonBox::Save))save->click();
        }
    });
    northstarcpp::editor::openTerrainStudio(
        nullptr,project/"level.nscene","",0.,0.,nullptr,{},created);
    edited=northstarcpp::world::TerrainEditDocument::load(createdFile);
    if(!edited.component_enabled({0,0}) || edited.disabled_components()!=0)
        throw std::runtime_error("Qt Manage Add did not restore component");
    {
        QMainWindow host;
        auto* viewport=new northstarcpp::editor::QtEditorViewport(&host);
        host.setCentralWidget(viewport);
        viewport->resize(640,480);
        // Reproduce the user bug: Landscape LMB was swallowed by orbit mode.
        int pressed=0,released=0,stamped=0;
        bool inverted=false;
        viewport->setTerrainBrush(
            [](double,double){return 0.;},
            [&](double,double){++stamped;},
            20.,[&]{++pressed;},[&]{++released;},1.,{},
            [&](bool subtract){inverted=subtract;});
        viewport->setOrbitMode(true,{0.f,0.f,0.f},30.f);
        viewport->setOrbitAngles(0.f,-.8f);
        QPointF center(viewport->width()*.5,viewport->height()*.5);
        QMouseEvent down(QEvent::MouseButtonPress,center,center,center,
                         Qt::LeftButton,Qt::LeftButton,Qt::ShiftModifier);
        QApplication::sendEvent(viewport,&down);
        QMouseEvent up(QEvent::MouseButtonRelease,center,center,center,
                       Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(viewport,&up);
        if(pressed!=1 || released!=1 || stamped!=1 || !inverted)
            throw std::runtime_error(
                "Orbit-camera Landscape LMB does not reach Sculpt stamp");
        viewport->clearTerrainBrush();

        // A missing YMAT must not suppress editable terrain, and a brush
        // revision must become the new preview height without resetting it.
        northstarcpp::world::TerrainConfig previewCfg{};
        previewCfg.finite=true;previewCfg.components_x=2;
        previewCfg.components_z=2;previewCfg.radius=2;
        auto beforeEdits=std::make_shared<northstarcpp::world::TerrainEditDocument>(
            previewCfg);
        viewport->setTerrainPreview(previewCfg,beforeEdits,"");
        auto start=viewport->terrainPreviewHeightAt(0.,0.);
        if(!start)
            throw std::runtime_error("Untextured Landscape preview was not initialized");
        auto afterEdits=std::make_shared<northstarcpp::world::TerrainEditDocument>(
            *beforeEdits);
        northstarcpp::world::TerrainBrush sculpt{};
        sculpt.x=0.;sculpt.z=0.;sculpt.radius_m=12.;
        sculpt.strength=5.;
        afterEdits->apply(sculpt,[](double,double){return 0.;});
        viewport->setTerrainPreview(previewCfg,afterEdits,"");
        auto result=viewport->terrainPreviewHeightAt(0.,0.);
        if(!result || *result<=*start+1.)
            throw std::runtime_error(
                "Sculpt revision not visible: before="+std::to_string(*start)+
                " after="+(result?std::to_string(*result):"none")+
                " edit_delta="+std::to_string(afterEdits->height_delta(0.,0.))+" count="+std::to_string(afterEdits->modified_heights())+" rev="+std::to_string(afterEdits->revision()));
        viewport->clearTerrainPreview();
        const auto blankProject=project/"blank";
        std::filesystem::create_directory(blankProject);
        std::optional<northstarcpp::editor::LandscapeCreateRequest> fromBlank;
        northstarcpp::editor::openTerrainStudio(
            &host,blankProject/"level.nscene","TestPawn",0,0,viewport,
            [&](auto const& request){fromBlank=request;return true;});
        auto* blankDock=host.findChild<QDockWidget*>("northstarLandscapeDock");
        if(!blankDock)throw std::runtime_error("Blank landscape panel missing");
        host.resize(1000,700);
        host.show();
        QApplication::processEvents();
        auto* blankTabs=blankDock->findChild<QTabBar*>("landscapeModeTabs");
        auto* blankCreate=blankDock->findChild<QPushButton*>("createLandscapeEntityButton");
        auto* blankActions=blankDock->findChild<QDialogButtonBox*>("landscapeActions");
        auto* save=blankActions?blankActions->button(QDialogButtonBox::Save):nullptr;
        if(!blankTabs || !blankCreate || !save || blankTabs->currentIndex()!=0 ||
           blankTabs->isTabEnabled(1) || blankTabs->isTabEnabled(2) ||
           blankTabs->isTabEnabled(3) || save->isEnabled() ||
           viewport->terrainBrushActive() || viewport->terrainPreviewHeightAt(0.,0.) ||
           std::filesystem::exists(blankProject/"assets"))
            throw std::runtime_error("Blank project exposes phantom terrain authoring");
        blankCreate->click();
        if(!fromBlank || blankTabs->currentIndex()!=1 || !blankTabs->isTabEnabled(2) ||
           !blankTabs->isTabEnabled(3) || !save->isEnabled() ||
           !viewport->terrainBrushActive() || !viewport->terrainPreviewHeightAt(0.,0.))
            throw std::runtime_error("Creating a Landscape did not enable editing and enter Sculpt");
        northstarcpp::editor::openTerrainStudio(
            &host,project/"level.nscene","",0,0,viewport,{},created);
        auto* dock=host.findChild<QDockWidget*>("northstarLandscapeDock");
        if(!dock || !dock->widget() ||
           host.dockWidgetArea(dock)!=Qt::LeftDockWidgetArea)
            throw std::runtime_error("Landscape must open in the left editor dock");
        auto* tabs=dock->findChild<QTabBar*>("landscapeModeTabs");
        auto* scroll=dock->findChild<QScrollArea*>("landscapeSettingsScroll");
        auto* brush=dock->findChild<QGroupBox*>("landscapeBrushSettings");
        auto* create=dock->findChild<QGroupBox*>("landscapeComponentTools");
        auto* tool=dock->findChild<QComboBox*>("landscapeSculptTool");
        auto* spline=dock->findChild<QGroupBox*>("landscapeSplineTools");
        auto* targets=dock->findChild<QGroupBox*>("landscapeTargetLayers");
        auto* overview=dock->findChild<QGroupBox*>("landscapeOverviewSettings");
        auto* material=dock->findChild<QLineEdit*>("landscapeYmatReference");
        auto* foliage=dock->findChild<QLineEdit*>("landscapeFoliagePrefab");
        if(!tabs || !scroll || !brush || !create || !material || !foliage ||
           !tool || !spline || !targets || !overview)
            throw std::runtime_error("Missing responsive Landscape Mode controls");
        host.resize(1000,700);
        host.show();
        QApplication::processEvents();
        host.resizeDocks({dock},{300},Qt::Horizontal);
        QApplication::processEvents();
        const int rightmostTab=tabs->tabRect(tabs->count()-1).right();
        if(dock->width()>340 || rightmostTab>=tabs->width())
            throw std::runtime_error("Landscape mode tabs do not fit in a narrow dock");
        if(scroll->isAncestorOf(tabs) || scroll->isAncestorOf(tool))
            throw std::runtime_error("Landscape mode and tool controls scroll out of view");
        if(!brush->isHidden() || create->isHidden() || !overview->isHidden())
            throw std::runtime_error("Manage mode shows irrelevant brush or overview settings");
        tool->setCurrentIndex(tool->findText("Import / Export"));
        if(tool->currentIndex()<0 || !create->isHidden() || !spline->isHidden() ||
           viewport->terrainBrushActive())
            throw std::runtime_error("Heightmap tools still capture terrain strokes");
        tool->setCurrentIndex(tool->findText("Splines"));
        if(tool->currentIndex()<0 || spline->isHidden() || !brush->isHidden() ||
           !viewport->terrainBrushActive())
            throw std::runtime_error("Splines must be accessible through Manage");
        dock->hide();
        if(viewport->terrainBrushActive() || !viewport->terrainPreviewHeightAt(0.,0.))
            throw std::runtime_error("Hidden Landscape mode still owns input or lost its terrain preview");
        dock->show();
        if(!viewport->terrainBrushActive())
            throw std::runtime_error("Reopened Landscape mode did not resume its brush");
        tabs->setCurrentIndex(1);
        if(brush->isHidden() || !create->isHidden() || tool->findText("Lower")>=0)
            throw std::runtime_error("Sculpt tools are duplicated or show unrelated settings");
        auto* radius=dock->findChild<QDoubleSpinBox*>("landscapeBrushRadius");
        if(!radius)throw std::runtime_error("Missing brush radius control");
        const auto initialRadius=radius->value();
        QKeyEvent larger(QEvent::KeyPress,Qt::Key_BracketRight,Qt::NoModifier);
        QKeyEvent smaller(QEvent::KeyPress,Qt::Key_BracketLeft,Qt::NoModifier);
        QApplication::sendEvent(viewport,&larger);
        if(radius->value()<=initialRadius)
            throw std::runtime_error("Right bracket did not grow Landscape brush");
        QApplication::sendEvent(viewport,&smaller);
        if(std::abs(radius->value()-initialRadius)>.01)
            throw std::runtime_error("Left bracket did not restore the Landscape brush radius");
        auto* falloff=dock->findChild<QDoubleSpinBox*>("landscapeFalloffPercent");
        auto* profile=dock->findChild<QComboBox*>("landscapeBrushProfile");
        auto* shape=dock->findChild<QComboBox*>("landscapeBrushShape");
        auto* advancedToggle=dock->findChild<QToolButton*>("landscapeBrushAdvancedToggle");
        auto* advanced=dock->findChild<QGroupBox*>("landscapeBrushAdvanced");
        auto* clamp=dock->findChild<QCheckBox*>("landscapeClampEnabled");
        auto* minHeight=dock->findChild<QDoubleSpinBox*>("landscapeClampMin");
        if(!falloff || !profile || !shape || !tool || !advancedToggle ||
           !advanced || !clamp || !minHeight || profile->count()!=4 ||
           shape->count()!=3 || tool->findText("Ramp (two-click)")<0 ||
           tool->findText("Erosion (thermal)")<0 || tool->findText("Retopologize")<0 ||
           tool->findText("Splines")>=0 || tool->itemIcon(tool->findText("Sculpt")).isNull())
            throw std::runtime_error("UE-style brush tools/falloff profiles unavailable");
        falloff->setValue(37.);
        profile->setCurrentIndex(2); // Spherical
        shape->setCurrentIndex(2);   // Pattern
        advancedToggle->setChecked(true);
        if(advanced->isHidden())
            throw std::runtime_error("Advanced Landscape brush options are inaccessible");
        auto* advancedForm=qobject_cast<QFormLayout*>(advanced->layout());
        auto* texture=dock->findChild<QGroupBox*>("landscapeBrushTexture");
        auto* tile=dock->findChild<QDoubleSpinBox*>("landscapePatternTile");
        if(!advancedForm || !texture || texture->isHidden() || !tile || tile->isHidden())
            throw std::runtime_error("Pattern tile scale was not exposed");
        clamp->setChecked(false);
        if(advancedForm->isRowVisible(minHeight))
            throw std::runtime_error("Disabling height clamping still exposes min/max");
        clamp->setChecked(true);
        if(!advancedForm->isRowVisible(minHeight))
            throw std::runtime_error("Enabled height clamp is hidden");
        tabs->setCurrentIndex(2);
        auto* targetForm=qobject_cast<QFormLayout*>(targets->layout());
        auto* settingsLayout=scroll->widget()->layout();
        if(!targetForm || targets->isHidden() || !targetForm->isRowVisible(material) ||
           targetForm->isRowVisible(foliage) ||
           settingsLayout->indexOf(targets)>=settingsLayout->indexOf(brush))
            throw std::runtime_error("Paint mode must expose its own target layers");
        tabs->setCurrentIndex(3);
        if(targetForm->isRowVisible(material) ||
           !targetForm->isRowVisible(foliage))
            throw std::runtime_error("Foliage mode must expose its own targets");
        tabs->setCurrentIndex(0);
        if(tool->currentText()!="Splines")
            throw std::runtime_error("Landscape lost the active Manage tool when switching modes");
        auto* actions=dock->findChild<QDialogButtonBox*>("landscapeActions");
        if(!actions || !actions->button(QDialogButtonBox::Save) ||
           scroll->horizontalScrollBarPolicy()!=Qt::ScrollBarAlwaysOff)
            throw std::runtime_error("Landscape dock footer or scroll layout invalid");
        actions->button(QDialogButtonBox::Save)->click();
        if(!dock->widget())
            throw std::runtime_error("Saving Landscape unexpectedly closed dock");
        auto* toggle=dock->findChild<QPushButton*>("landscapeOverviewToggle");
        if(!toggle || !toggle->isCheckable())
            throw std::runtime_error("Docked Landscape missing overview toggle");
        toggle->setChecked(true);
        if(!toggle->isChecked() || overview->isHidden())
            throw std::runtime_error("Docked 2D overview controls are inaccessible in Manage");
        dock->close();
        QApplication::processEvents();
        if(viewport->terrainBrushActive() || !viewport->hasTerrainPreview() ||
           !viewport->terrainPreviewHeightAt(0.,0.))
            throw std::runtime_error("Leaving Landscape mode hid authored terrain");
    }
    std::cout<<"PASS Qt Landscape: Sculpt, Create, Manage, Dock, Save\n";
}

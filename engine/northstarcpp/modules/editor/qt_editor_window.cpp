#include "qt_editor_window.hpp"
#include <northstarcpp/character_appearance.hpp>
#include "qt_scene_loading_dialog.hpp"
#include <QEventLoop>
#include <QProgressBar>
#include <QStatusBar>
#include <QStackedWidget>
#include "../shared/console_diagnostics.hpp"
#include "qt_editor_scene_api.hpp"
#include "qt_editor_asset_transactions.hpp"
#include "qt_editor_script_console.hpp"
#include "qt_character_model_picker.hpp"
#include "qt_place_actors_panel.hpp"
#include "../render/shared/lighting/render_light_components.hpp"
#include <northstarcpp/scene_camera_actor.hpp>
#include <northstarcpp/scene_pawn.hpp>
#include <northstarcpp/player_controller.hpp>
#include "qt_actor_tree_widget.hpp"
#include "qt_editor_window_paths.hpp"
#include "qt_native_ui_preview.hpp"
#include "qt_play_surface.hpp"
#include "qt_inspector_scroll.hpp"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include "qt_editor_viewport.hpp"
#include "qt_content_browser.hpp"
#include "qt_content_drawer.hpp"
#include <northstarcpp/sky_project_config.hpp>
#include <northstarcpp/landscape_entity.hpp>
#include <northstarcpp/terrain_authoring.hpp>
#include <boost/property_tree/json_parser.hpp>
#include "qt_camera_studio.hpp"
#include "qt_asset_preview_dialog.hpp"
#include "qt_material_asset_dialog.hpp"
#include "qt_prefab_preview.hpp"
#include "editor_prefab.hpp"
#include "qt_material_authoring.hpp"
#include "diagnostics/qt_asset_warnings.hpp"
#include "qt_material_instances.hpp"
#include "qt_material_graph_editor.hpp"
#include "qt_material_gpu_preview.hpp"
#include <QtConcurrent/QtConcurrent>
#include <QFutureWatcher>
#include <QAbstractItemView>
#include <northstarcpp/editor_asset_catalog.hpp>
#include <northstarcpp/scene_component_registry.hpp>
#include <northstarcpp/player_character_components.hpp>
#include <northstarcpp/player_blueprint.hpp>
#include <northstarcpp/collision_authoring.hpp>
#include <northstarcpp/collision_mesh.hpp>
#include <northstarcpp/collision_hulls.hpp>
#include "qt_collision_project_settings.hpp"
#include <northstarcpp/geometry_scene.hpp>
#include <northstarcpp/provider_inspector.hpp>
#include <northstarcpp/skeletal_animation.hpp>
#include <QClipboard>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QImage>
#include <QPixmap>
#include <QCryptographicHash>
#include <QComboBox>
#include <QIcon>
#include <QProcess>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QThread>
#include <QTimer>
#include <QPointer>
#include <QRegularExpression>
#include <QCloseEvent>
#include <QDir>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QSpinBox>
#include <QGroupBox>
#include <QDockWidget>
#include <QDropEvent>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMenu>
#include <QHeaderView>
#include <QHash>
#include <QSet>
#include <QMessageBox>
#include <QPlainTextEdit>
#include "qt_text_asset_editor.hpp"
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QVariantList>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QStyle>
#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <QShortcut>
#include <QToolBar>
#include <QToolButton>
#include <QTabWidget>
#include <QSplitter>
#include <QScrollArea>
#include <QScrollBar>
#include <QSizePolicy>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>
#include <QWidget>
#include <QVector3D>
#include <algorithm>
#include <vector>
#include <iterator>
#include <iostream>
#include <array>
#include <tuple>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <stdexcept>
#include <string>
#include <sstream>

namespace northstarcpp::editor {
namespace fs=std::filesystem;
using namespace window_detail;
namespace {
// Vector-painted, editor-owned glyphs: no bright Windows file icons.
QIcon paintOutlinerGlyph(int kind) {
    QPixmap canvas(18,18);
    canvas.fill(Qt::transparent);
    QPainter p(&canvas);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor("#8ea9c7"),1.4,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    if(kind==0) { // Actor layer
        p.setBrush(QColor("#52677d"));
        p.drawRoundedRect(QRectF(1.6,5.2,14.8,10),1.8,1.8);
        p.drawRoundedRect(QRectF(1.7,3.7,7.6,4.2),1.1,1.1);
    } else if(kind==1) { // Player
        p.setBrush(QColor("#7197bf"));
        p.drawEllipse(QRectF(6.2,2.2,5.4,5.4));
        p.drawRoundedRect(QRectF(3.5,10.1,11.0,5.7),2.4,2.4);
    } else if(kind==2 || kind==4) { // Procedural / primitive
        p.setBrush(QColor("#36546e"));
        QPolygonF top({{9,2.5},{15,6},{9,9.1},{3,6}});
        p.drawPolygon(top);
        p.drawLine(QPointF(3,6),QPointF(3,12.5));
        p.drawLine(QPointF(3,12.5),QPointF(9,16));
        p.drawLine(QPointF(9,16),QPointF(15,12.5));
        p.drawLine(QPointF(15,12.5),QPointF(15,6));
        p.drawLine(QPointF(9,9.1),QPointF(9,16));
    } else if(kind==5) { // Independent scene camera
        p.setPen(QPen(QColor("#9dcee8"),1.35));
        p.setBrush(QColor("#365a73"));
        p.drawRoundedRect(QRectF(1.8,5,11.1,9),1.9,1.9);
        p.drawPolygon(QPolygonF{{13.3,7},{17,5.4},{17,13.5},{13.3,11.7}});
        p.drawEllipse(QRectF(6.1,7,3.4,4.1));
    } else if(kind==6) { // Point light
        p.setPen(QPen(QColor("#f0d584"),1.55));
        p.setBrush(QColor("#b78b37"));
        p.drawEllipse(QPointF(9,9),3.4,3.4);
        for(int i=0;i<8;++i) {
            constexpr float pi=3.14159265358979323846f;
            auto const theta=float(i)*pi/4.f;
            p.drawLine(QPointF(9+5.5*std::cos(theta),9+5.5*std::sin(theta)),
                       QPointF(9+7.5*std::cos(theta),9+7.5*std::sin(theta)));
        }
    } else if(kind==7) { // Spot light
        p.setPen(QPen(QColor("#f1d996"),1.5));
        p.setBrush(QColor("#947338"));
        p.drawRoundedRect(QRectF(2,2.8,8,6.4),1.7,1.7);
        p.drawPolygon(QPolygonF{{9.7,4.2},{16.5,1.9},{16.5,15.2},{9.7,8.5}});
    } else if(kind==8) { // Directional light — sun glyph
        p.setPen(QPen(QColor("#f1d996"),1.6));
        p.setBrush(QColor("#b78b37"));
        p.drawEllipse(QPointF(9,9),3.5,3.5);
        for(int i=0;i<4;++i) {
            constexpr float pi=3.14159265358979323846f;
            auto angle=float(i)*pi/2.f;
            p.drawLine(QPointF(9+5*std::cos(angle),9+5*std::sin(angle)),
                       QPointF(9+8*std::cos(angle),9+8*std::sin(angle)));
        }
    } else if(kind==9) { // Sky light — hemispherical glow
        p.setPen(QPen(QColor("#96bfff"),1.5));
        p.setBrush(QColor("#4964a0"));
        p.drawArc(QRectF(2,4,14,14),0,180*16);
        p.drawLine(QPointF(2,11),QPointF(16,11));
        p.drawLine(QPointF(9,2),QPointF(9,5));
    } else { // Mesh / imported asset
        p.setBrush(QColor("#355c75"));
        p.drawRoundedRect(QRectF(3.1,2.7,11.8,12.7),1.5,1.5);
        p.setPen(QPen(QColor("#a0c9dc"),1.2));
        p.drawLine(QPointF(5,12),QPointF(8,7.4));
        p.drawLine(QPointF(8,7.4),QPointF(10,10.6));
        p.drawLine(QPointF(10,10.6),QPointF(13,6.5));
    }
    return QIcon(canvas);
}
QIcon paintOutlinerEyeGlyph(bool visible) {
    QPixmap canvas(18,18);
    canvas.fill(Qt::transparent);
    QPainter p(&canvas);
    p.setRenderHint(QPainter::Antialiasing);
    auto const color=visible?QColor("#9aafc4"):QColor("#627184");
    p.setPen(QPen(color,1.5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    QPainterPath eye;
    eye.moveTo(1.4,9);
    eye.cubicTo(5.2,3.4,12.8,3.4,16.6,9);
    eye.cubicTo(12.8,14.6,5.2,14.6,1.4,9);
    p.drawPath(eye);
    p.setBrush(color);
    p.drawEllipse(QPointF(9,9),2,2);
    if(!visible) {
        p.setPen(QPen(QColor("#d0948b"),2.0,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(QPointF(3,15),QPointF(15,3));
    }
    return QIcon(canvas);
}
// Rasterize each stable Outliner icon once rather than for every actor in every
// scene refresh. QIcon is implicitly shared and cheap to copy.
QIcon outlinerGlyph(int kind) {
    static const auto cached=[] {
        std::array<QIcon,8> icons;
        for(std::size_t i=0;i<icons.size();++i)
            icons[i]=paintOutlinerGlyph(static_cast<int>(i));
        return icons;
    }();
    return cached[static_cast<std::size_t>(kind>=0 && kind<=7?kind:3)];
}
QIcon outlinerEyeGlyph(bool visible) {
    static const std::array<QIcon,2> cached{
        paintOutlinerEyeGlyph(false),paintOutlinerEyeGlyph(true)};
    return cached[visible?1u:0u];
}
// Validate material component references before accepting scene edits.
bool validateMaterialComponent(void*,std::uint32_t version,
                               void const* payload,std::size_t size) {
    if(version!=1 || !payload || size==0 || size>1024)return false;
    std::string ref(static_cast<char const*>(payload),size);
    return safe_virtual_path(ref) &&
        material_authoring::is_material(from8(ref));
}
}
QtEditorWindow::QtEditorWindow(QWidget* parent):QMainWindow(parent) {
    setObjectName("northstarQtEditor");
    setWindowTitle("NorthStar Editor — Qt");
    resize(1600,940);
    setMinimumSize(900,460);
    setDockNestingEnabled(true);
    setDockOptions(QMainWindow::AllowNestedDocks |
                   QMainWindow::AllowTabbedDocks |
                   QMainWindow::AnimatedDocks |
                   QMainWindow::GroupedDragging);
    scene_=make_startup_scene();
    // Smooth, per-pixel gizmo interaction by default. Snapping remains
    // explicitly available in the authoring toolbar.
    gizmoOptions_.snap=false;
    editor_tools::promote_to_v3(scene_);
    register_geometry_primitive_component();
    (void)player_character::register_schemas();
    (void)player_blueprint::register_schemas();
    (void)register_scene_component_type({
        editor_tools::actor_material_component_type,1,1,
        validateMaterialComponent,nullptr});


    (void)register_scene_component_type({
        collision_authoring::component_type,1,4,
        [](void*,std::uint32_t v,void const* d,std::size_t n)->bool {
            return (v>=1 && v<=4) && d && n>0 && n<=512 &&
                collision_authoring::deserialize(std::string(static_cast<char const*>(d),n),v).has_value();
        },nullptr});
    reflection_api_lease_=engine_api_registry_->publishOwned<IComponentReflection>(
        {"engine.editor.reflection.components","northstar.editor",1,0,
         api::ApiContext::editor},
        std::make_shared<NativeComponentReflection>());
    scene_api_lease_=engine_api_registry_->publishOwned<IEditorSceneApi>(
        {"engine.editor.scene","northstar.editor",1,0,api::ApiContext::editor},
        make_qt_editor_scene_api(this,scene_api_alive_,
            [this] {
                std::vector<EditorSceneObject> records;
                records.reserve(scene_.objects.size());
                for(auto const& object:scene_.objects)
                    records.push_back({object.node.id,object.name,
                                       object.node.visible});
                return records;
            },
            [this](std::uint64_t id,std::string const& name) {
                return renameObjectViaApi(id,name);
            }));
    scene_query_api_lease_=engine_api_registry_->publishOwned<IEditorSceneQueryApi>(
        {"engine.editor.scene.query","northstar.editor",1,0,
         api::ApiContext::editor},
        make_qt_editor_scene_query_api(this,scene_api_alive_,
            [this] {
                EditorSceneSummary result;
                result.name=scene_.name;
                result.version=scene_.version;
                result.object_count=scene_.objects.size();
                result.component_count=scene_.components.size();
                result.layer_count=scene_.layers.size();
                result.cell_count=scene_.cells.size();
                result.volume_count=scene_.volumes.size();
                result.portal_count=scene_.portals.size();
                if(selection_>=0 &&
                   std::size_t(selection_)<scene_.objects.size())
                    result.selected_id=scene_.objects[std::size_t(selection_)].node.id;
                result.dirty=dirty_;
                return result;
            },
            [this](std::uint64_t id)->std::optional<EditorSceneObjectDetails> {
                if(!id)return std::nullopt;
                auto const found=std::find_if(
                    scene_.objects.begin(),scene_.objects.end(),
                    [id](SceneObject const& value){return value.node.id==id;});
                if(found==scene_.objects.end())return std::nullopt;
                auto const& item=*found;
                EditorSceneObjectDetails out;
                out.id=item.node.id;
                out.parent_id=item.node.parent;
                out.name=item.name;
                out.layer=item.node.layer;
                out.cell=item.node.cell;
                out.room=item.node.room;
                out.asset=item.node.asset;
                out.script=item.node.script;
                out.visible=item.node.visible;
                out.collision=item.node.collision;
                out.position={item.position.x,item.position.y,item.position.z};
                out.rotation={item.node.rotation.x,item.node.rotation.y,item.node.rotation.z};
                out.scale={item.node.scale.x,item.node.scale.y,item.node.scale.z};
                out.size=item.size;
                out.mass=item.mass;
                out.color=item.color;
                return out;
            },
            [this](std::uint64_t id) {
                if(id && std::none_of(scene_.objects.begin(),scene_.objects.end(),
                    [id](SceneObject const& item){return item.node.id==id;}))
                    throw std::out_of_range("Scene entity does not exist");
                std::vector<EditorSceneComponentDetails> out;
                for(auto const& component:scene_.components) {
                    if(component.entity_id!=id)continue;
                    out.push_back({component.entity_id,component.type,
                                   component.version,component.payload.size()});
                }
                return out;
            }));
    scene_data_api_lease_=engine_api_registry_->publishOwned<IEditorSceneDataApi>(
        {"engine.editor.scene.data","northstar.editor",1,0,
         api::ApiContext::editor},
        make_qt_editor_scene_data_api(this,scene_api_alive_,
            [this](std::uint32_t page,std::uint64_t revision) {
                if(!revision || revision!=scene_api_revision_)
                    throw std::runtime_error("Scene revision changed; refresh page query");
                EditorSceneObjectPage result;
                result.revision=scene_api_revision_;
                result.total=scene_.objects.size();
                result.page_index=page;
                constexpr std::size_t pageSize=128;
                // Avoid overflow on 32-bit systems, and return an empty page
                // when a mod requests beyond the end of the scene.
                if(static_cast<std::uint64_t>(page) >=
                   (result.total+pageSize-1)/pageSize)return result;
                auto const begin=std::size_t(page)*pageSize;
                auto const end=std::min(scene_.objects.size(),begin+pageSize);
                result.objects.reserve(end-begin);
                for(auto i=begin;i<end;++i) {
                    auto const& object=scene_.objects[i];
                    result.objects.push_back(
                        {object.node.id,object.name,object.node.visible});
                }
                return result;
            },
            [this](std::uint64_t id,std::string const& type,
                   std::uint64_t revision)->std::optional<EditorComponentFields> {
                if(!revision || revision!=scene_api_revision_)
                    throw std::runtime_error("Scene revision changed; refresh component query");
                if(id && std::none_of(scene_.objects.begin(),scene_.objects.end(),
                    [id](SceneObject const& obj){return obj.node.id==id;}))
                    throw std::out_of_range("Component actor ID does not exist");
                SceneComponentBlob const* selected=nullptr;
                for(auto const& component:scene_.components) {
                    if(component.entity_id!=id || component.type!=type)continue;
                    if(selected)throw std::runtime_error(
                        "Component query ambiguous: duplicate type on entity");
                    selected=&component;
                }
                if(!selected)return std::nullopt;
                auto const schema=scene_component_schema(type);
                if(!schema || selected->version<schema->min_version ||
                   selected->version>schema->max_version ||
                   schema->editor_fields.size()>128 ||
                   !validate_scene_component_blob(*selected))
                    return std::nullopt; // opaque/invalid component is not reflected
                EditorComponentFields result;
                result.entity_id=id;
                result.type=type;
                result.version=selected->version;
                result.fields.reserve(schema->editor_fields.size());
                for(auto const& field:schema->editor_fields) {
                    if(field.label.empty() || field.label.size()>128 ||
                       std::count_if(schema->editor_fields.begin(),
                           schema->editor_fields.end(),
                           [&](SceneComponentField const& other){
                               return other.label==field.label;
                           })!=1)
                        throw std::runtime_error("Ambiguous component Reflection field");
                    auto scalar=read_scene_component_field(*selected,field);
                    if(!scalar)throw std::runtime_error(
                        "Malformed component Reflection offset or scalar");
                    result.fields.push_back({
                        field.label,field.kind==SceneComponentFieldKind::UInt32?
                                    "uint32":"float32",*scalar});
                }
                return result;
            }));
    commands_api_lease_=engine_api_registry_->publishOwned<IEditorCommandsApi>(
        {"engine.editor.commands","northstar.editor",1,0,api::ApiContext::editor},
        make_qt_editor_commands_api(this,scene_api_alive_,
            [this]{return scene_api_revision_;},
            [this](EditorCommandBatch const& batch){
                return applyCommandsViaApi(batch);
            }));
    materials_api_lease_=engine_api_registry_->publishOwned<IEditorMaterialsApi>(
        {"engine.editor.materials","northstar.editor",1,0,api::ApiContext::editor},
        make_qt_editor_materials_api(this,scene_api_alive_,
            [this](std::uint64_t id) {
                auto found=std::find_if(scene_.objects.begin(),scene_.objects.end(),
                    [id](SceneObject const& o){return o.node.id==id;});
                if(!id || found==scene_.objects.end())
                    throw std::out_of_range("Material target object not found");
                return editor_tools::actor_material(
                    scene_,std::size_t(found-scene_.objects.begin()));
            }));
    assets_api_lease_=engine_api_registry_->publishOwned<IEditorAssetTransactionsApi>(
        {"engine.editor.assets","northstar.editor",1,0,api::ApiContext::editor},
        make_qt_editor_asset_transactions_api(this,scene_api_alive_,[this] {
            if(file_.empty())
                throw std::runtime_error("Open a project scene before editing assets");
            auto const root=file_.parent_path();
            if(!asset_transactions_ || asset_transactions_root_!=root) {
                asset_transactions_=std::make_shared<EditorAssetTransactions>(root);
                asset_transactions_root_=root;
            }
            return asset_transactions_;
        },[this](std::string const& ref) {
            recordAuthoringChange(ref);
        }));
    runtime_data_api_lease_=engine_api_registry_->publishOwned<IEditorRuntimeDataApi>(
        {"engine.editor.runtime","northstar.editor",1,0,api::ApiContext::editor},
        make_qt_editor_runtime_data_api(this,scene_api_alive_,
            [] {return inspect_engine_providers();}));
    vehicles_api_lease_=engine_api_registry_->publishOwned<IEditorVehiclesApi>(
        {"engine.editor.vehicles","northstar.editor",1,0,api::ApiContext::editor},
        make_qt_editor_vehicles_api(this,scene_api_alive_,
            [this](std::uint64_t id) {
                auto found=std::find_if(scene_.objects.begin(),scene_.objects.end(),
                    [id](SceneObject const& o){return id && o.node.id==id;});
                if(found==scene_.objects.end())
                    throw std::out_of_range("Vehicle actor ID not found");
                EditorVehicleAuthoringState result;
                result.entity_id=id;
                result.name=found->name;
                result.asset_reference=found->node.asset;
                result.mass_kg=found->mass;
                result.collision=found->node.collision;
                for(auto const& component:scene_.components)
                    if(component.entity_id==id &&
                       (component.type.rfind("engine.vehicle.",0)==0 ||
                        component.type.rfind("northstarcpp.vehicle.",0)==0))
                        result.component_types.push_back(component.type);
                return result;
            },
            [this](std::uint64_t id,float mass,bool collision,std::uint64_t rev) {
                auto commands=engine_api_registry_->resolve<IEditorCommandsApi>(
                    "engine.editor.commands",api::ApiContext::editor);
                if(!commands)
                    throw std::runtime_error("Editor Commands API unavailable");
                EditorCommand weight;
                weight.kind=EditorCommandKind::set_mass;
                weight.entity_id=id;
                weight.value[0]=mass;
                EditorCommand contact;
                contact.kind=EditorCommandKind::set_collision;
                contact.entity_id=id;
                contact.flag=collision;
                return commands->execute({{weight,contact},rev});
            }));
    QElapsedTimer startupTimer;
    startupTimer.start();
    setupUi();
    startup_phase_ms_[0]=double(startupTimer.nsecsElapsed())/1e6;
    startupTimer.restart();
    restoreWorkspace();
    startup_phase_ms_[1]=double(startupTimer.nsecsElapsed())/1e6;
    startupTimer.restart();
    updateAll();
    startup_phase_ms_[2]=double(startupTimer.nsecsElapsed())/1e6;
}
QtEditorWindow::~QtEditorWindow() {
    resetLandscapeMode();
    scene_api_alive_->store(false,std::memory_order_release);
    // Stop the independent V8 worker while scene/history/registry members are
    // still valid. Deleting only the base QWidget children later is too late.
    if(scriptConsoleDock_) {
        delete scriptConsoleDock_;
        scriptConsoleDock_=nullptr;
        scriptConsole_=nullptr;
    }
    vehicles_api_lease_.reset();
    runtime_data_api_lease_.reset();
    materials_api_lease_.reset();
    assets_api_lease_.reset();
    asset_transactions_.reset();
    commands_api_lease_.reset();
    scene_data_api_lease_.reset();
    scene_query_api_lease_.reset();
    scene_api_lease_.reset();
}

EditorSceneReceipt QtEditorWindow::renameObjectViaApi(
    std::uint64_t id,std::string const& name) {
    EditorCommand command;
    command.kind=EditorCommandKind::rename;
    command.entity_id=id;
    command.text=name;
    auto result=applyCommandsViaApi({{std::move(command)},0});
    return {result.changed,id,result.revision,"renameObject"};
}
QString QtEditorWindow::sceneTitle() const {
    return QString("NorthStar Editor — %1%2")
        .arg(file_.empty()?"Untitled":qpath(file_.filename()),dirty_?" *":"");
}
void QtEditorWindow::log(QString const& line) {
    if(messages_)messages_->appendPlainText(line);
    statusBar()->showMessage(line,6000);
    // QA-only diagnostics survive a Windows GUI-subsystem process without
    // an attached stdout/stderr console; avoid disk I/O for normal UI logs.
    if(line.startsWith("smoke:")) {
        auto const name=QString("NorthStarQtEditor-smoke-%1.log")
            .arg(QCoreApplication::applicationPid());
        QFile report(QDir(QDir::tempPath()).filePath(name));
        if(report.open(QIODevice::WriteOnly|QIODevice::Append)) {
            report.write(line.toUtf8());
            report.write("\n",1);
        }
    }
}
void QtEditorWindow::updateOutliner() {
    std::uint64_t signature=14695981039346656037ull;
    auto mix=[&](std::uint64_t value) {signature^=value;signature*=1099511628211ull;};
    auto mix_text=[&](std::string const& s) {
        mix(s.size());for(unsigned char ch:s)mix(ch);
    };
    // Presentation-only signature: transforms never change the tree.
    mix(scene_.objects.size());
    for(auto const& object:scene_.objects) {
        mix(object.node.id);mix(object.node.parent);
        mix(object.node.visible?1:0);
        mix_text(object.name);mix_text(object.node.layer);mix_text(object.node.asset);
    }
    mix(scene_.components.size());
    for(auto const& component:scene_.components) {
        mix(component.entity_id);mix(component.version);
        mix_text(component.type);mix(component.payload.size());
        if(component.type=="engine.render.light" ||
           component.type==player_character::pawn_type ||
           component.type==player_blueprint::controller_type)
            mix_text(component.payload);
    }
    auto const filterBytes=outlinerSearch_->text().trimmed().toUtf8();
    mix(filterBytes.size());
    for(unsigned char ch:filterBytes)mix(ch);
    auto* sort=outlinerDock_->findChild<QAction*>("outlinerSort");
    bool const sortByName=sort && sort->isChecked();
    mix(sortByName);
    if(outlinerContentValid_ && outlinerContentHash_==signature) {
        QSignalBlocker selectionBlock(outliner_);
        uiSync_=true;
        outliner_->clearSelection();
        QTreeWidgetItem* active=nullptr;
        for(auto const id:selectedActorIds_) {
            auto* item=outlinerItemsById_.value(quint64(id),nullptr);
            if(item)item->setSelected(true);
        }
        if(selection_>=0 && std::size_t(selection_)<scene_.objects.size())
            active=outlinerItemsById_.value(quint64(scene_.objects[selection_].node.id),nullptr);
        outliner_->setCurrentItem(active,0,QItemSelectionModel::NoUpdate);
        uiSync_=false;
        updateOutlinerSelectionControls();
        updateCefOutliner();
        return;
    }
    QSignalBlocker block(outliner_);
    uiSync_=true;
    // Capture open/closed branches only from the unfiltered tree. While
    // searching, expand ancestors but do NOT destroy saved expansion state.
    auto const wasFiltered=outliner_->property("outlinerFiltered").toBool();
    QSet<QString> collapsed;
    for(auto const& key:outliner_->property("outlinerCollapsedKeys").toStringList())
        collapsed.insert(key);
    if(!wasFiltered) {
        collapsed.clear();
        QTreeWidgetItemIterator previous(outliner_);
        while(*previous) {
            auto* item=*previous;
            if(item->childCount()>0 && !item->isExpanded()) {
                auto const id=item->data(0,Qt::UserRole).toInt();
                collapsed.insert(id>=0?
                    QString("actor:%1").arg(item->data(0,Qt::UserRole+1).toULongLong()):
                    QString("layer:%1").arg(item->text(0)));
            }
            ++previous;
        }
    }
    QStringList saved;
    for(auto const& key:collapsed)saved.append(key);
    outliner_->setProperty("outlinerCollapsedKeys",saved);
    outliner_->setProperty("outlinerFiltered",!outlinerSearch_->text().trimmed().isEmpty());
    outliner_->setSortingEnabled(false);
    // Retain actor rows across hierarchy changes. Detach every actor before
    // clearing layer folders so Qt does not delete reusable child rows.
    auto reusableActors=std::move(outlinerItemsById_);
    outlinerItemsById_.clear();
    outlinerContentValid_=false;
    for(auto* item:reusableActors) {
        if(auto* parent=item->parent())parent->removeChild(item);
        else {
            int const top=outliner_->indexOfTopLevelItem(item);
            if(top>=0)(void)outliner_->takeTopLevelItem(top);
        }
    }
    outliner_->clear();
    QString const filter=outlinerSearch_->text().trimmed();
    std::unordered_map<std::uint64_t,std::size_t> byId;
    byId.reserve(scene_.objects.size());
    for(std::size_t i=0;i<scene_.objects.size();++i)
        byId.emplace(scene_.objects[i].node.id,i);
    for(auto it=selectedActorIds_.begin();it!=selectedActorIds_.end();)
        it=byId.count(*it)?std::next(it):selectedActorIds_.erase(it);
    if(selectedActorIds_.empty() && selection_>=0 &&
       std::size_t(selection_)<scene_.objects.size())
        selectedActorIds_.insert(scene_.objects[std::size_t(selection_)].node.id);
    std::unordered_set<std::uint64_t> geometryIds,cameraIds,pointLightIds,
        spotLightIds,directionalLightIds,skyLightIds;
    std::unordered_set<std::uint64_t> pawnIds,controllerIds,motorIds;
    auto const startupPawn=scene_pawn::startup_pawn(scene_).id;
    geometryIds.reserve(scene_.components.size());
    for(auto const& component:scene_.components) {
        if(component.type==geometry_primitive_component)
            geometryIds.insert(component.entity_id);
        else if(component.type==scene_camera::type ||
                component.type==player_blueprint::camera_attachment_type)
            cameraIds.insert(component.entity_id);
        else if(component.type==player_blueprint::controller_type)
            controllerIds.insert(component.entity_id);
        else if(component.type==player_character::motor_type)
            motorIds.insert(component.entity_id);
        else if(component.type==player_character::pawn_type &&
                player_character::detail::pawn_valid(nullptr,component.version,
                    component.payload.data(),component.payload.size()))
            pawnIds.insert(component.entity_id);
        else if(component.type=="engine.render.light") {
            try {
                auto source=render::decode_scene_light(component);
                auto& bucket=source.kind==render::LightKind::Spot?spotLightIds:
                    source.kind==render::LightKind::Directional?directionalLightIds:
                    source.kind==render::LightKind::Sky?skyLightIds:pointLightIds;
                bucket.insert(component.entity_id);
            }catch(std::exception const&) {
                // Invalid component remains inspectable as an opaque blob.
            }
        }
    }

    struct SearchTerm { QString field; QString text; bool excluded; };
    std::vector<SearchTerm> terms;
    // A field prefix is optional, and both field values and free-text terms
    // may be quoted. Unknown prefixes remain searchable literal text.
    static QRegularExpression const token(
        R"ns((-?)(?:(name|layer|asset|id|type|is):)?(?:"([^"]+)"|(\S+)))ns",
        QRegularExpression::CaseInsensitiveOption);
    for(auto tokens=token.globalMatch(filter);tokens.hasNext();) {
        auto const part=tokens.next();
        terms.push_back({part.captured(2).toLower(),
                         part.captured(part.capturedLength(3)>0?3:4),
                         part.capturedLength(1)>0});
    }
    auto matches=[&](SceneObject const& actor) {
        auto const procedural=geometryIds.count(actor.node.id)!=0;
        QString const kind=pawnIds.count(actor.node.id)?"pawn":
            controllerIds.count(actor.node.id)?"controller":
            cameraIds.count(actor.node.id)?"camera":
            motorIds.count(actor.node.id)?"motor":
            (pointLightIds.count(actor.node.id)||spotLightIds.count(actor.node.id)||
             directionalLightIds.count(actor.node.id)||skyLightIds.count(actor.node.id))?"light":
            procedural?"geometry":actor.node.asset.empty()?"primitive":"mesh";
        QString nameText,layerText,assetText,idText;
        bool textDecoded=false;
        for(auto const& [field,term,excluded]:terms) {
            bool matched=false;
            if(field=="type") {
                auto type=term;
                if(type.compare("player",Qt::CaseInsensitive)==0)type="pawn";
                matched=kind.contains(type,Qt::CaseInsensitive);
            } else if(field=="is") {
                auto const state=term.toLower();
                if(state=="startup")
                    matched=pawnIds.count(actor.node.id) && actor.node.id==startupPawn;
                else if(state=="hidden")matched=!actor.node.visible;
                else if(state=="visible")matched=actor.node.visible;
            } else {
                // Decode UTF-8 fields once per actor, not once per search term.
                if(!textDecoded) {
                    nameText=from8(actor.name);
                    layerText=actor.node.layer.empty()?"Default":from8(actor.node.layer);
                    assetText=from8(actor.node.asset);
                    idText=QString::number(actor.node.id);
                    textDecoded=true;
                }
                if(field=="name")matched=nameText.contains(term,Qt::CaseInsensitive);
                else if(field=="layer")matched=layerText.contains(term,Qt::CaseInsensitive);
                else if(field=="asset")matched=assetText.contains(term,Qt::CaseInsensitive);
                else if(field=="id")matched=idText==term;
                else matched=nameText.contains(term,Qt::CaseInsensitive) ||
                        layerText.contains(term,Qt::CaseInsensitive) ||
                        assetText.contains(term,Qt::CaseInsensitive) ||
                        idText.contains(term) ||
                        kind.contains(term,Qt::CaseInsensitive);
            }
            if(matched==excluded)return false;
        }
        return true;
    };
    std::vector<bool> visible(scene_.objects.size(),filter.isEmpty());
    std::size_t matchCount=0;
    if(!filter.isEmpty()) {
        for(std::size_t i=0;i<scene_.objects.size();++i) {
            auto const& object=scene_.objects[i];
            if(!matches(object))continue;
            ++matchCount;
            visible[i]=true;
            // A match in a child must also show its ancestor chain.
            auto parent=object.node.parent;
            std::size_t guard=0;
            while(parent && guard++<scene_.objects.size()) {
                auto it=byId.find(parent);
                if(it==byId.end() || it->second==i)break;
                if(visible[it->second])break;
                visible[it->second]=true;
                parent=scene_.objects[it->second].node.parent;
            }
        }
    }
    std::unordered_map<std::string,QTreeWidgetItem*> layers;
    std::vector<QTreeWidgetItem*> entries(scene_.objects.size(),nullptr);
    QTreeWidgetItem* active=nullptr;
    for(std::size_t i=0;i<scene_.objects.size();++i) {
        if(!visible[i])continue;
        auto const& object=scene_.objects[i];
        bool const procedural=geometryIds.count(object.node.id)!=0;
        auto* item=reusableActors.take(quint64(object.node.id));
        if(!item)item=new QTreeWidgetItem({from8(object.name)});
        else item->setText(0,from8(object.name));
        item->setData(0,Qt::UserRole,int(i));
        item->setData(0,Qt::UserRole+1,qulonglong(object.node.id));
        item->setFlags(item->flags()|Qt::ItemIsEditable);
        bool const pawn=pawnIds.count(object.node.id)!=0;
        auto const kind=pawn?(object.node.id==startupPawn?"Startup Pawn":"Pawn"):
            controllerIds.count(object.node.id)?"Player Controller":
            cameraIds.count(object.node.id)?"Camera":
            motorIds.count(object.node.id)?"Character Motor":
            pointLightIds.count(object.node.id)?"Point Light":
            spotLightIds.count(object.node.id)?"Spot Light":
            directionalLightIds.count(object.node.id)?"Directional Light":
            skyLightIds.count(object.node.id)?"Sky Light":
            procedural?"Geometry":object.node.asset.empty()?"Primitive":"Static Mesh";
        item->setToolTip(0,QString("%1  |  ID %2\nLayer: %3")
                              .arg(kind).arg(object.node.id)
                              .arg(from8(object.node.layer)));
        item->setToolTip(1,object.node.visible?"Hide in Editor":"Show in Editor");
        item->setIcon(0,outlinerGlyph(
            pawn || controllerIds.count(object.node.id)?1:
            cameraIds.count(object.node.id)?5:
            pointLightIds.count(object.node.id)?6:
            spotLightIds.count(object.node.id)?7:
            directionalLightIds.count(object.node.id)?8:
            skyLightIds.count(object.node.id)?9:
            procedural?2:object.node.asset.empty()?4:3));
        item->setIcon(1,outlinerEyeGlyph(object.node.visible));
        item->setTextAlignment(1,Qt::AlignCenter);
        item->setForeground(0,object.node.visible?QBrush{}:
            QBrush(QColor("#8393a6")));
        entries[i]=item;
        if(int(i)==selection_)active=item;
    }
    for(std::size_t i=0;i<scene_.objects.size();++i) {
        if(!entries[i])continue;
        auto const& object=scene_.objects[i];
        QTreeWidgetItem* parent=nullptr;
        if(object.node.parent) {
            auto it=byId.find(object.node.parent);
            if(it!=byId.end() && it->second!=i)
                parent=entries[it->second];
        }
        if(parent) {
            parent->addChild(entries[i]);
        } else {
            auto layer=object.node.layer.empty()?
                std::string("Default"):object.node.layer;
            auto it=layers.find(layer);
            if(it==layers.end()) {
                auto* folder=new QTreeWidgetItem(outliner_,{from8(layer)});
                folder->setData(0,Qt::UserRole,-1);
                folder->setIcon(0,outlinerGlyph(0));
                folder->setToolTip(0,"Actor layer: "+from8(layer));
                folder->setForeground(0,QBrush(QColor("#b6c6d9")));
                QFont layerFont=folder->font(0);
                layerFont.setWeight(QFont::DemiBold);
                folder->setFont(0,layerFont);
                folder->setExpanded(true);
                it=layers.emplace(layer,folder).first;
            }
            it->second->addChild(entries[i]);
        }
    }
    if(sortByName)
        outliner_->sortItems(0,Qt::AscendingOrder);
    if(!filter.isEmpty())
        outliner_->expandAll();
    else {
        QTreeWidgetItemIterator iter(outliner_);
        while(*iter) {
            auto* item=*iter;
            if(item->childCount()>0) {
                auto const index=item->data(0,Qt::UserRole).toInt();
                auto const key=index>=0?
                    QString("actor:%1").arg(item->data(0,Qt::UserRole+1).toULongLong()):
                    QString("layer:%1").arg(item->text(0));
                item->setExpanded(!collapsed.contains(key));
            }
            ++iter;
        }
    }
    if(auto* count=outlinerDock_->findChild<QLabel*>("outlinerCount")) {
        count->setProperty("sceneSummary",filter.isEmpty()
            ?QString("%1 actors  |  %2 layers")
                .arg(scene_.objects.size()).arg(layers.size())
            :QString("%1 of %2 actors match")
                .arg(matchCount).arg(scene_.objects.size()));
    }
    if(active)
        outliner_->setCurrentItem(active,0,QItemSelectionModel::NoUpdate);
    for(std::size_t i=0;i<entries.size();++i)
        if(entries[i] && selectedActorIds_.count(scene_.objects[i].node.id))
            entries[i]->setSelected(true);
    for(std::size_t i=0;i<entries.size();++i)
        if(entries[i])outlinerItemsById_.insert(quint64(scene_.objects[i].node.id),entries[i]);
    // Only removed/filtered-out actors are actually destroyed.
    for(auto* item:reusableActors)delete item;
    outlinerContentHash_=signature;
    outlinerContentValid_=true;
    uiSync_=false;
    updateOutlinerSelectionControls();
    updateCefOutliner();
}
void QtEditorWindow::refreshProviderInspector() {
    if(!providers_)return;
    providers_->clear();
    int available=0;
    auto runtime=engine_api_registry_->resolve<IEditorRuntimeDataApi>(
        "engine.editor.runtime",api::ApiContext::editor);
    for(auto const& status:runtime?runtime->listProviders():
                           std::vector<ProviderResolution>{}) {
        QString capability=QString::fromStdString(status.capability);
        if(!status.requested_provider.empty())
            capability+=" ["+QString::fromStdString(status.requested_provider)+"]";
        auto* row=new QTreeWidgetItem(providers_,{
            capability,
            QString::fromStdString(status.provider),
            QString::fromStdString(status.version),
            QString::fromStdString(status.source),
            QString::number(status.api_abi)+
                (status.available?" / OK":" / Unavailable")
        });
        if(status.available)++available;
        if(!status.error.empty()) {
            auto const message=QString::fromStdString(status.error);
            for(int c=0;c<5;++c)row->setToolTip(c,message);
            row->setForeground(4,QBrush(QColor("#e8a56e")));
        }
        if(status.external)row->setForeground(3,QBrush(QColor("#8dd3ae")));
    }
    if(publicApis_) {
        publicApis_->clear();
        for(auto const& service:
            engine_api_registry_->describe(api::ApiContext::editor)) {
            new QTreeWidgetItem(publicApis_,{
                QString::fromStdString(service.name),
                QString::fromStdString(service.provider),
                QString("%1.%2").arg(service.major).arg(service.minor),
                service.context==api::ApiContext::editor?"Editor":"Runtime"});
        }
    }
    statusBar()->showMessage(QString("Engine provider resolution: %1/%2 compatible")
        .arg(available).arg(providers_->topLevelItemCount()),4000);
}

void QtEditorWindow::updateInspector() {
    viewport_->setSelected(selection_,selectedActorIds_);
    updateOutlinerSelectionControls();
    inspectorDirtyScalars_.clear();
    inspectorDirtyChecks_.clear();
    updateComponentInspector();
    bool valid=selection_>=0 && std::size_t(selection_)<scene_.objects.size();
    // Synchronize model parts from persisted Scene V3 component, never from
    // a transient cached virtual YDD key or an unrelated actor's selection.
    if(appearanceApply_)appearanceApply_->setEnabled(
        valid && selectedActorIds_.size()<=1 &&
        scene_.objects[std::size_t(selection_)].node.asset.size()>4 &&
        scene_.objects[std::size_t(selection_)].node.asset.substr(
            scene_.objects[std::size_t(selection_)].node.asset.size()-4)==".ydd");
    AppearanceSnapshot appearance;
    if(valid) {
        auto const& actor=scene_.objects[std::size_t(selection_)];
        for(std::size_t i=0;i<appearance_slot_count-1;++i)
            appearance.parts[i].model=actor.node.asset;
        for(auto const& blob:scene_.components)
            if(blob.entity_id==actor.node.id &&
               blob.type==character_appearance_component_type &&
               blob.version==1) {
                try {appearance=parse_appearance_snapshot(blob.payload);}
                catch(std::exception const&) {}
                break;
            }
    }
    for(std::size_t i=0;i<appearanceSlots_.size();++i) {
        if(!appearanceSlots_[i])continue;
        QSignalBlocker blocked(appearanceSlots_[i]);
        appearanceSlots_[i]->setEnabled(
            valid && selectedActorIds_.size()<=1 &&appearanceApply_ &&
            appearanceApply_->isEnabled());
        appearanceSlots_[i]->setText(valid?
            from8(appearance.parts[i].model):QString{});
    }
    for(QWidget* w:std::initializer_list<QWidget*>{objectName_,assetPath_,
                     visualPrefabPath_,visualPrefabApply_,
                     px_,py_,pz_,rx_,ry_,rz_,sx_,sy_,sz_,size_,mass_,
                     visible_,collision_,materialPicker_,colliderShape_,
                     colliderX_,colliderY_,colliderZ_,colliderOffsetX_,
                     colliderOffsetY_,colliderOffsetZ_,colliderObjectType_,
                     colliderSplits_,colliderGenerate_,colliderHullPreview_,
                     colliderPreset_,colliderSavePreset_,colliderEditChannels_})
        w->setEnabled(valid);
    refreshMaterialChoices();
    QSignalBlocker materialBlock(materialPicker_);
    if(!valid) {
        QSignalBlocker a(objectName_),b(assetPath_),c(visualPrefabPath_);
        visualPrefabPath_->clear();
        materialPicker_->setCurrentIndex(0);
        materialEditButton_->setEnabled(false);
        if(lightSettings_)lightSettings_->setVisible(false);
        objectName_->clear();assetPath_->clear();
        if(updateDetailsFilter_)updateDetailsFilter_();
        return;
    }
    auto const& o=scene_.objects[std::size_t(selection_)];
    if(lightSettings_) {
        bool isLight=false;
        if(selectedActorIds_.size()<=1)for(auto const& component:scene_.components)
            if(component.type=="engine.render.light" &&
               component.entity_id==o.node.id) {
                try {
                    auto source=render::decode_scene_light(component);
                    auto const& gpu=source.gpu;
                    QSignalBlocker typeBlock(lightType_);
                    lightType_->setCurrentIndex(int(source.kind));
                    const std::array<QDoubleSpinBox*,9> inputs{
                        lightIntensity_,lightRange_,lightCone_,
                        lightR_,lightG_,lightB_,
                        lightDirX_,lightDirY_,lightDirZ_};
                    const std::array<double,9> values{
                        gpu.color_intensity[3],gpu.position_range[3],
                        source.kind==render::LightKind::Spot?
                            std::acos(std::clamp(double(gpu.direction_cone[3]),0.,1.))*
                                180./3.14159265358979323846:40.,
                        gpu.color_intensity[0],gpu.color_intensity[1],
                        gpu.color_intensity[2],
                        gpu.direction_cone[0],gpu.direction_cone[1],
                        gpu.direction_cone[2]};
                    for(std::size_t i=0;i<inputs.size();++i) {
                        QSignalBlocker blocked(inputs[i]);
                        inputs[i]->setValue(values[i]);
                    }
                    bool localized=source.kind==render::LightKind::Point ||
                                   source.kind==render::LightKind::Spot;
                    lightRange_->setEnabled(localized);
                    lightCone_->setEnabled(source.kind==render::LightKind::Spot);
                    bool oriented=source.kind==render::LightKind::Spot ||
                                  source.kind==render::LightKind::Directional;
                    for(auto* box:{lightDirX_,lightDirY_,lightDirZ_})
                        box->setEnabled(oriented);
                    isLight=true;
                }catch(std::exception const&) {isLight=false;}
                break;
            }
        lightSettings_->setVisible(isLight);
    }
    auto materialService=engine_api_registry_->resolve<IEditorMaterialsApi>(
        "engine.editor.materials",api::ApiContext::editor);
    auto const material=materialService?from8(materialService->getAssigned(
        scene_.objects[std::size_t(selection_)].node.id)):QString{};
    int materialIndex=materialPicker_->findData(material);
    if(materialIndex<0 && !material.isEmpty()) {
        materialPicker_->addItem("Missing: "+material,material);
        materialIndex=materialPicker_->count()-1;
    }
    materialPicker_->setCurrentIndex(std::max(materialIndex,0));
    // The selected actor may use a material far below the initial popup
    // screen. Prioritize that sphere even when the project has many assets.
    if(materialPicker_->currentIndex()>0)
        queueMaterialPreviews(materialPicker_->currentIndex());
    materialEditButton_->setEnabled(
        material.endsWith(".ymat",Qt::CaseInsensitive) &&
        cachedMaterials_.contains(material));
    QSignalBlocker a(objectName_),b(assetPath_),c(visualPrefabPath_);
    visualPrefabPath_->setText(from8(visual_prefab::reference(scene_,o.node.id)));
    objectName_->setText(from8(o.name));
    assetPath_->setText(from8(o.node.asset));
    auto const actorScalars=[](SceneObject const& actor) {
        return std::array<float,11>{actor.position.x,actor.position.y,
            actor.position.z,actor.node.rotation.x,actor.node.rotation.y,
            actor.node.rotation.z,actor.node.scale.x,actor.node.scale.y,
            actor.node.scale.z,actor.size,actor.mass};
    };
    std::array<QDoubleSpinBox*,11> const scalarFields{
        px_,py_,pz_,rx_,ry_,rz_,sx_,sy_,sz_,size_,mass_};
    auto const primary=actorScalars(o);
    auto const multi=selectedActorIds_.size()>1;
    std::array<bool,11> mixed{};
    bool mixedVisible=false,mixedCollision=false;
    if(multi) {
        for(auto const& actor:scene_.objects) {
            if(!selectedActorIds_.count(actor.node.id))continue;
            auto const values=actorScalars(actor);
            for(std::size_t i=0;i<scalarFields.size();++i)
                if(std::abs(values[i]-primary[i])>0.00001f)mixed[i]=true;
            mixedVisible |= actor.node.visible!=o.node.visible;
            mixedCollision |= actor.node.collision!=o.node.collision;
        }
    }
    for(std::size_t i=0;i<scalarFields.size();++i) {
        auto* field=scalarFields[i];
        QSignalBlocker blocker(field);
        field->setSuffix(mixed[i]?QStringLiteral("  *"):QString{});
        field->setProperty("mixedValues",mixed[i]);
        field->setValue(primary[i]);
    }
    {
        QSignalBlocker visibleBlock(visible_),collisionBlock(collision_);
        visible_->setTristate(multi);
        collision_->setTristate(multi);
        visible_->setCheckState(mixedVisible?Qt::PartiallyChecked:
            o.node.visible?Qt::Checked:Qt::Unchecked);
        collision_->setCheckState(mixedCollision?Qt::PartiallyChecked:
            o.node.collision?Qt::Checked:Qt::Unchecked);
    }
    auto const col=collision_authoring::for_object(scene_,o);
    QSignalBlocker blockCollider(colliderShape_);
    colliderShape_->setCurrentIndex(int(col.shape));
    QSignalBlocker typeBlock(colliderObjectType_);
    QSignalBlocker splitsBlock(colliderSplits_);
    colliderObjectType_->setCurrentIndex(int(col.object_type));
    colliderSplits_->setValue(int(col.splits_num));
    {
        auto settings=collision_project::defaults();
        try {
            if(!file_.empty())settings=collision_project::load(file_.parent_path());
        }catch(std::exception const&) {}
        QSignalBlocker blocked(colliderPreset_);
        colliderPreset_->clear();
        colliderPreset_->addItem("Custom");
        for(auto const& preset:settings.presets)
            colliderPreset_->addItem(preset.name);
        auto index=colliderPreset_->findText(QString::fromStdString(col.preset));
        colliderPreset_->setCurrentIndex(index<0?0:index);
        for(std::size_t i=0;i<16;++i) {
            colliderObjectType_->setItemText(int(i),settings.names[i]);
            if(auto* form=qobject_cast<QFormLayout*>(
                   colliderResponses_[i]->parentWidget()->layout()))
                if(auto* label=qobject_cast<QLabel*>(
                       form->labelForField(colliderResponses_[i])))
                    label->setText(settings.names[i]);
        }
    }
    {
        QSignalBlocker previewBlock(colliderHullPreview_);
        colliderHullPreview_->clear();
        colliderHullPreview_->addItem("All convex hulls");
        if(auto cooked=collision_hulls::lookup(scene_,o.node.id);
           cooked && cooked->source==o.node.asset &&
           cooked->splits_num==col.splits_num)
            for(std::size_t h=0;h<cooked->hulls.size();++h)
                colliderHullPreview_->addItem(QString("Hull %1 (%2 vertices)")
                    .arg(h+1).arg(cooked->hulls[h].xyz.size()/3));
    }
    if(viewport_) {
        viewport_->setCollisionHullPreview(-1);
        if(collisionHullPreviewForcedProxy_) {
            viewport_->setDrawMode(QtEditorViewport::DrawMode::EngineGpu);
            collisionHullPreviewForcedProxy_=false;
        }
    }
    for(std::size_t i=0;i<colliderResponses_.size();++i) {
        QSignalBlocker blocked(colliderResponses_[i]);
        colliderResponses_[i]->setCurrentIndex(int(col.responses[i]));
    }
    colliderSplits_->setEnabled(col.shape==collision_authoring::Shape::AutoConvex);
    colliderGenerate_->setEnabled(col.shape==collision_authoring::Shape::AutoConvex ||
                                  col.shape==collision_authoring::Shape::ComplexMesh);
    colliderX_->setValue(col.dimensions.x);
    colliderY_->setValue(col.dimensions.y);
    colliderZ_->setValue(col.dimensions.z);
    colliderOffsetX_->setValue(col.offset.x);
    colliderOffsetY_->setValue(col.offset.y);
    colliderOffsetZ_->setValue(col.offset.z);
    // Names and asset references are per-actor, not shared batch properties.
    objectName_->setEnabled(!multi);
    assetPath_->setEnabled(!multi);
    visualPrefabPath_->setEnabled(!multi);
    visualPrefabApply_->setEnabled(!multi);
    materialPicker_->setEnabled(!multi);
    if(multi) {
        materialEditButton_->setEnabled(false);
        colliderGenerate_->setEnabled(false);
    }
    auto const hint=multi?
        QString("Multiple actors: editing a value applies it to every selection. "
                "Unchanged fields retain each actor's original value.") :
        QString();
    for(auto* field:scalarFields)
        field->setToolTip(field->property("mixedValues").toBool()?
            QString("Mixed values (*): editing sets one value for all selected "
                    "actors; other properties are preserved.") : hint);
    for(auto* field:{visible_,collision_})
        field->setToolTip(field->checkState()==Qt::PartiallyChecked?
            QString("Mixed boolean values: click to assign to all actors."):hint);
    // Collider authoring currently replaces one full compound record.
    // Prevent overwriting non-primary actors until per-field patching exists.
    for(auto* field:std::initializer_list<QWidget*>{colliderShape_,
        colliderObjectType_,colliderSplits_,colliderX_,colliderY_,colliderZ_,
        colliderOffsetX_,colliderOffsetY_,colliderOffsetZ_,colliderHullPreview_})
        field->setEnabled(!multi);
    if(updateDetailsFilter_)updateDetailsFilter_();
}
void QtEditorWindow::updateComponentInspector() {
    if(!components_)return;
    QSignalBlocker block(components_);
    int const previous=components_->currentItem()?
        components_->currentItem()->data(0,Qt::UserRole).toInt():-1;
    components_->clear();
    std::uint64_t entity=0;
    if(selection_>=0 && std::size_t(selection_)<scene_.objects.size())
        entity=scene_.objects[std::size_t(selection_)].node.id;
    QTreeWidgetItem* restore=nullptr;
    auto reflection=engine_api_registry_->resolve<IComponentReflection>(
        "engine.editor.reflection.components",api::ApiContext::editor);
    for(std::size_t i=0;i<scene_.components.size();++i) {
        auto const& entry=scene_.components[i];
        if(entry.entity_id!=entity)continue;
        auto schema=reflection?reflection->schema(entry.type):
            std::optional<SceneComponentSchemaInfo>{};
        QString provider="Opaque / Unavailable";
        if(schema) {
            provider=entry.version>=schema->min_version &&
                     entry.version<=schema->max_version ?
                     "Registered" : "Unknown Version";
        }
        auto* row=new QTreeWidgetItem(components_,{
            from8(entry.type),QString::number(entry.version),
            QString::number(entry.payload.size()),provider});
        row->setData(0,Qt::UserRole,static_cast<int>(i));
        row->setToolTip(0,QString("%1\nEntity %2 · %3")
                            .arg(from8(entry.type)).arg(entry.entity_id).arg(provider));
        // Public schema metadata drives read-only component details.
        if(schema && provider=="Registered" && reflection) {
            for(auto const& field:schema->editor_fields) {
                auto value=reflection->read(entry,field);
                if(!value)continue;
                bool const isFloat=std::holds_alternative<float>(*value);
                QString const text=isFloat?
                    QString::number(std::get<float>(*value),'g',7):
                    QString::number(std::get<std::uint32_t>(*value));
                auto* fieldRow=new QTreeWidgetItem(row,{
                    from8(field.label),QString::number(field.offset),
                    text,isFloat?"Float32":"UInt32"});
                fieldRow->setData(0,Qt::UserRole,static_cast<int>(i));
                fieldRow->setToolTip(0,"Public component reflection (read-only)");
            }
        }
        if(provider!="Registered")
            row->setForeground(3,QColor("#e4bd7d"));
        if(static_cast<int>(i)==previous)restore=row;
    }
    if(restore)components_->setCurrentItem(restore);
    components_->resizeColumnToContents(1);
    components_->resizeColumnToContents(2);
}
void QtEditorWindow::editComponent(bool create) {
    if(!components_)return;
    int index=-1;
    if(!create && components_->currentItem()) {
        index=components_->currentItem()->data(0,Qt::UserRole).toInt();
        if(index<0 || std::size_t(index)>=scene_.components.size())return;
    }
    if(!create && index<0)return;
    auto reflection=engine_api_registry_->resolve<IComponentReflection>(
        "engine.editor.reflection.components",api::ApiContext::editor);
    auto schemas=reflection?reflection->schemas():
        std::vector<SceneComponentSchemaInfo>{};
    SceneComponentBlob existing;
    const bool batchEdit=!create && selectedActorIds_.size()>1;
    if(index>=0)existing=scene_.components[std::size_t(index)];
    else {
        if(selection_>=0 && std::size_t(selection_)<scene_.objects.size())
            existing.entity_id=scene_.objects[std::size_t(selection_)].node.id;
        if(!schemas.empty()) {
            existing.type=schemas.front().type;
            existing.version=schemas.front().min_version;
        } else {
            existing.type="com.example.component";
        }
    }
    if(existing.payload.size()>131072) {
        QMessageBox::information(this,"Large Binary Component",
            "This payload exceeds the interactive raw-editor limit (128 KiB). "
            "Its original bytes remain intact. Use a plugin-specific editor "
            "or a streaming binary tool to modify it.");
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(create?"Add ECS Component":"Edit ECS Component");
    dialog.resize(650,480);
    auto* fields=new QFormLayout(&dialog);
    auto* type=new QComboBox(&dialog);
    type->setObjectName("componentSchemaType");
    type->setEditable(true);
    type->setInsertPolicy(QComboBox::NoInsert);
    for(auto const& schema:schemas)
        type->addItem(from8(schema.type));
    type->setCurrentText(from8(existing.type));
    fields->addRow("Stable Type ID",type);
    auto* version=new QLineEdit(QString::number(existing.version),&dialog);
    version->setObjectName("componentSchemaVersion");
    fields->addRow("Schema Version",version);
    auto* payload=text_assets::createSourceEditor(&dialog,text_assets::Format::Plain,false);
    payload->setObjectName("componentHexPayload");
    payload->setPlainText(QString::fromLatin1(
        QByteArray(existing.payload.data(),int(existing.payload.size())).toHex(' ')));
    payload->setPlaceholderText("Hexadecimal bytes (empty is permitted)");
    payload->setMinimumHeight(230);
    fields->addRow("Binary Payload (hex)",payload);
    // Reflection metadata is a value snapshot: no plugin function pointers
    // survive provider unload. Raw bytes remain the lossless source of truth.
    auto* typedGroup=new QGroupBox("Typed ECS Properties",&dialog);
    typedGroup->setObjectName("componentTypedProperties");
    auto* typedForm=new QFormLayout(typedGroup);
    auto touchedFields=std::make_shared<std::unordered_set<std::string>>();
    std::vector<std::pair<SceneComponentField,QDoubleSpinBox*>> typedControls;
    auto const currentSchema=reflection?reflection->schema(existing.type):
        std::optional<SceneComponentSchemaInfo>{};
    // Details is a consumer of the same value-only Engine API as V8 mods.
    // Detached, schema-validated scalar values come from scene.data;
    // only a not-yet-added component uses its local draft payload.
    auto sceneData=engine_api_registry_->resolve<IEditorSceneDataApi>(
        "engine.editor.scene.data",api::ApiContext::editor);
    auto sceneValues=(!create && sceneData)?
        sceneData->getComponentFields(
            existing.entity_id,existing.type,scene_api_revision_):
        std::optional<EditorComponentFields>{};
    if(currentSchema && existing.version>=currentSchema->min_version &&
       existing.version<=currentSchema->max_version) {
        for(auto const& field:currentSchema->editor_fields) {
            std::optional<SceneComponentFieldValue> scalar;
            if(sceneValues) {
                auto value=std::find_if(sceneValues->fields.begin(),
                    sceneValues->fields.end(),
                    [&](EditorReflectedScalar const& v) {
                        return v.field==field.label;
                    });
                if(value!=sceneValues->fields.end())
                    scalar=value->value;
            }else if(create && reflection) {
                scalar=reflection->read(existing,field);
            }
            if(!scalar)continue; // missing/unknown payload remains opaque
            auto* control=new QDoubleSpinBox(typedGroup);
            control->setObjectName(
                "componentProperty_"+from8(field.label).replace(' ','_'));
            auto const integer=field.kind==SceneComponentFieldKind::UInt32;
            control->setDecimals(integer?0:6);
            control->setRange(integer?0.0:-1000000.0,
                              integer?4294967295.0:1000000.0);
            control->setSingleStep(integer?1.0:0.1);
            control->setKeyboardTracking(false);
            control->setValue(integer?
                static_cast<double>(std::get<std::uint32_t>(*scalar)):
                static_cast<double>(std::get<float>(*scalar)));
            typedForm->addRow(from8(field.label),control);
            typedControls.emplace_back(field,control);
            connect(control,QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                &dialog,[touchedFields,label=field.label](double) {
                    touchedFields->insert(label);
                });
            connect(control,QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                &dialog,[payload,existing,field,integer](double input) {
                    auto hex=payload->toPlainText();
                    hex.remove(QRegularExpression("\\s+"));
                    if(hex.size()%2 ||
                       hex.contains(QRegularExpression("[^0-9a-fA-F]")))return;
                    auto const bytes=QByteArray::fromHex(hex.toLatin1());
                    SceneComponentBlob value=existing;
                    value.payload.assign(bytes.constData(),
                                         static_cast<std::size_t>(bytes.size()));
                    SceneComponentFieldValue scalar=integer?
                        SceneComponentFieldValue{
                            static_cast<std::uint32_t>(input)}:
                        SceneComponentFieldValue{static_cast<float>(input)};
                    if(!write_scene_component_field(value,field,scalar))return;
                    QSignalBlocker guard(payload);
                    payload->setPlainText(QString::fromLatin1(
                        QByteArray(value.payload.data(),
                                   static_cast<int>(value.payload.size()))
                            .toHex(' ')));
                });
        }
    }
    typedGroup->setVisible(!typedControls.empty());
    if(batchEdit) {
        type->setEnabled(false);
        version->setReadOnly(true);
        payload->setReadOnly(true);
        auto* explanation=new QLabel(
            "Editing multiple actors: only properties changed here are "
            "applied to matching components. Other component fields, versions "
            "and unknown bytes remain untouched. Changes use one Undo step.",
            &dialog);
        explanation->setObjectName("componentBatchEditHint");
        explanation->setWordWrap(true);
        fields->addRow(explanation);
        if(typedControls.empty()) {
            QMessageBox::information(this,"Batch Component Editing",
                "This component has no registered editable scalar fields. "
                "Select one actor to edit its opaque binary payload.");
            return;
        }
    }
    if(!typedControls.empty()) {
        fields->addRow(typedGroup);
        // Keep typed controls consistent when raw bytes are pasted by hand.
        connect(payload,&QPlainTextEdit::textChanged,&dialog,
            [payload,typedGroup,typedControls] {
                auto hex=payload->toPlainText();
                hex.remove(QRegularExpression("\\s+"));
                bool const valid=hex.size()%2==0 &&
                    !hex.contains(QRegularExpression("[^0-9a-fA-F]"));
                auto const bytes=valid?QByteArray::fromHex(hex.toLatin1()):
                    QByteArray{};
                SceneComponentBlob current;
                current.payload.assign(bytes.constData(),
                                       static_cast<std::size_t>(bytes.size()));
                for(auto const& pair:typedControls) {
                    auto const scalar=valid?
                        read_scene_component_field(current,pair.first):
                        std::nullopt;
                    pair.second->setEnabled(scalar.has_value());
                    if(scalar) {
                        QSignalBlocker blocker(pair.second);
                        pair.second->setValue(
                            std::holds_alternative<std::uint32_t>(*scalar)?
                            static_cast<double>(std::get<std::uint32_t>(*scalar)):
                            static_cast<double>(std::get<float>(*scalar)));
                    }
                }
                typedGroup->setToolTip(valid?QString{}:
                    QString("Fix invalid hex bytes before editing properties"));
            });
        auto toggleTyped=[type,version,typedGroup,existing] {
            typedGroup->setVisible(
                type->currentText()==QString::fromStdString(existing.type) &&
                version->text()==QString::number(existing.version));
        };
        connect(type,&QComboBox::currentTextChanged,&dialog,toggleTyped);
        connect(version,&QLineEdit::textChanged,&dialog,toggleTyped);
    }
    auto* schemaMessage=new QLabel(&dialog);
    schemaMessage->setWordWrap(true);
    fields->addRow(schemaMessage);
    auto refreshSchema=[type,schemaMessage] {
        auto info=scene_component_schema(utf8(type->currentText().trimmed()));
        schemaMessage->setText(info?
            QString("Plugin schema registered: versions %1-%2. "
                    "Validation will run before committing.")
                .arg(info->min_version).arg(info->max_version):
            QString("Provider unavailable: payload is opaque. "
                    "Existing component bytes are never interpreted."));
    };
    connect(type,&QComboBox::currentTextChanged,&dialog,refreshSchema);
    refreshSchema();
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|
                                      QDialogButtonBox::Cancel,&dialog);
    fields->addRow(buttons);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    SceneComponentBlob edited;
    connect(buttons,&QDialogButtonBox::accepted,&dialog,[&] {
        bool ok=false;
        auto ver=version->text().trimmed().toUInt(&ok);
        if(!ok || ver==0) {
            QMessageBox::warning(&dialog,"Invalid Version",
                "Component version must be between 1 and 4294967295.");
            return;
        }
        auto hex=payload->toPlainText();
        hex.remove(QRegularExpression("\\s+"));
        if(hex.size()%2 || hex.contains(QRegularExpression("[^0-9a-fA-F]")) ||
           hex.size()>2097152) {
            QMessageBox::warning(&dialog,"Invalid Binary Payload",
                "Enter even-length hexadecimal bytes, up to 1 MiB.");
            return;
        }
        auto bytes=QByteArray::fromHex(hex.toLatin1());
        edited.entity_id=existing.entity_id;
        edited.type=utf8(type->currentText().trimmed());
        edited.version=ver;
        edited.payload.assign(bytes.constData(),std::size_t(bytes.size()));
        if(!validate_scene_component_blob(edited)) {
            QMessageBox::warning(&dialog,"Component Validation Failed",
                "The plugin schema rejected this component or its payload.");
            return;
        }
        if(batchEdit && touchedFields->empty()) {
            QMessageBox::information(&dialog,"No Changes",
                "Change at least one typed property to edit the selected actors.");
            return;
        }
        dialog.accept();
    });
    if(dialog.exec()!=QDialog::Accepted)return;
    if(create) {
        // Scene v1/v2 promotion still needs its legacy identity remap.
        // All v3 component creates use the shared atomic command executor.
        if(scene_.version!=3) {
            editScene([&](Scene& scene) {
                editor_tools::promote_to_v3(scene);
                if(selection_>=0 && std::size_t(selection_)<scene.objects.size())
                    edited.entity_id=scene.objects[std::size_t(selection_)].node.id;
                scene.components.push_back(edited);
            });
        }else {
            EditorCommand command;
            command.kind=EditorCommandKind::create_component;
            command.entity_id=edited.entity_id;
            command.component_blob=std::move(edited);
            try {
                auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
                    "engine.editor.commands",api::ApiContext::editor);
                if(!service)throw std::runtime_error("Editor Commands unavailable");
                service->execute({{std::move(command)},scene_api_revision_});
            }catch(std::exception const& e) {
                log("Component create rejected: "+from8(e.what()));
            }
        }
    } else if(batchEdit) {
        // Compute/validate the entire batch before issuing the single undoable
        // editScene transaction. Never memcpy the primary actor's raw payload
        // over other actors' unknown fields or plugin-owned bytes.
        std::unordered_map<std::uint64_t,SceneComponentBlob> patches;
        for(auto const id:selectedActorIds_) {
            SceneComponentBlob const* source=nullptr;
            for(auto const& candidate:scene_.components) {
                if(candidate.entity_id!=id || candidate.type!=edited.type)
                    continue;
                if(source) {
                    QMessageBox::warning(this,"Ambiguous Component",
                        "Selected actors contain duplicate components of this type.");
                    return;
                }
                source=&candidate;
            }
            if(!source || source->version!=edited.version) {
                QMessageBox::warning(this,"Incompatible Selection",
                    "Every selected actor must have a component of the same "
                    "registered type and schema version. No changes were applied.");
                return;
            }
            auto candidate=*source;
            for(auto const& field:currentSchema->editor_fields) {
                if(!touchedFields->count(field.label))continue;
                auto value=read_scene_component_field(edited,field);
                if(!value || !write_scene_component_field(candidate,field,*value)) {
                    QMessageBox::warning(this,"Invalid Property",
                        "A selected component cannot accept the changed field.");
                    return;
                }
            }
            if(!validate_scene_component_blob(candidate)) {
                QMessageBox::warning(this,"Component Validation Failed",
                    "A selected component failed plugin validation. "
                    "The batch was not applied.");
                return;
            }
            patches.emplace(id,std::move(candidate));
        }
        // The old editor prepared entire replacement opaque blobs here.
        // Dispatch only the touched schema fields through the authoritative
        // versioned Editor Commands service: other bytes remain untouched.
        try {
            EditorCommandBatch batch;
            batch.expected_revision=scene_api_revision_;
            for(auto const id:selectedActorIds_) {
                auto const patch=patches.find(id);
                if(patch==patches.end())
                    throw std::runtime_error("Incomplete batch field selection");
                for(auto const& field:currentSchema->editor_fields) {
                    if(!touchedFields->count(field.label))continue;
                    auto scalar=read_scene_component_field(edited,field);
                    if(!scalar)throw std::runtime_error("Typed component value unavailable");
                    EditorCommand command;
                    command.kind=EditorCommandKind::set_component_field;
                    command.entity_id=id;
                    command.component_type=edited.type;
                    command.component_version=edited.version;
                    command.field_label=field.label;
                    command.field_value=*scalar;
                    batch.operations.push_back(std::move(command));
                }
            }
            auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
                "engine.editor.commands",api::ApiContext::editor);
            if(!service)throw std::runtime_error("Editor Commands provider unavailable");
            service->execute(batch);
        }catch(std::exception const& e) {
            log("Component batch rejected: "+from8(e.what()));
        }
    } else {
        // When only registered scalar fields were edited, use the same
        // transactional API as multi-selection and scripts. Raw-hex/type/
        // version changes remain explicitly legacy opaque editing.
        bool typedOnly=existing.entity_id!=0 && currentSchema.has_value() &&
            edited.type==existing.type && edited.version==existing.version &&
            !touchedFields->empty();
        std::vector<EditorCommand> operations;
        if(typedOnly) {
            auto probe=existing;
            for(auto const& field:currentSchema->editor_fields) {
                if(!touchedFields->count(field.label))continue;
                auto value=read_scene_component_field(edited,field);
                if(!value || !write_scene_component_field(probe,field,*value)) {
                    typedOnly=false;break;
                }
                EditorCommand command;
                command.kind=EditorCommandKind::set_component_field;
                command.entity_id=existing.entity_id;
                command.component_type=edited.type;
                command.component_version=edited.version;
                command.field_label=field.label;
                command.field_value=*value;
                operations.push_back(std::move(command));
            }
            // Any byte not explained by a typed field is raw authoring.
            typedOnly=typedOnly && operations.size()==touchedFields->size() &&
                probe.payload==edited.payload;
        }
        if(typedOnly) {
            try {
                auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
                    "engine.editor.commands",api::ApiContext::editor);
                if(!service)throw std::runtime_error("Editor Commands provider unavailable");
                service->execute({std::move(operations),scene_api_revision_});
            }catch(std::exception const& e) {
                log("Component field rejected: "+from8(e.what()));
            }
        }else {
            if(scene_.version!=3) {
                editScene([&](Scene& scene) {
                    scene.components[std::size_t(index)]=edited;
                });
            }else {
                // Native-only opaque edits still require a revisioned command.
                EditorCommandBatch batch;
                batch.expected_revision=scene_api_revision_;
                if(edited.type!=existing.type || edited.version!=existing.version) {
                    // An opaque type/version migration is a distinct explicit
                    // remove+create transaction, never a blind replace.
                    EditorCommand remove;
                    remove.kind=EditorCommandKind::remove_component;
                    remove.entity_id=existing.entity_id;
                    remove.component_type=existing.type;
                    remove.component_version=existing.version;
                    batch.operations.push_back(std::move(remove));
                    EditorCommand create;
                    create.kind=EditorCommandKind::create_component;
                    create.entity_id=edited.entity_id;
                    create.component_blob=std::move(edited);
                    batch.operations.push_back(std::move(create));
                }else {
                    EditorCommand replace;
                    replace.kind=EditorCommandKind::replace_component;
                    replace.entity_id=edited.entity_id;
                    replace.component_blob=std::move(edited);
                    batch.operations.push_back(std::move(replace));
                }
                try {
                    auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
                        "engine.editor.commands",api::ApiContext::editor);
                    if(!service)throw std::runtime_error("Editor Commands unavailable");
                    service->execute(batch);
                }catch(std::exception const& e) {
                    log("Component replacement rejected: "+from8(e.what()));
                }
            }
        }
    }
}
void QtEditorWindow::deleteComponent() {
    if(!components_ || !components_->currentItem())return;
    auto index=components_->currentItem()->data(0,Qt::UserRole).toInt();
    if(index<0 || std::size_t(index)>=scene_.components.size())return;
    auto const name=from8(scene_.components[std::size_t(index)].type);
    if(QMessageBox::question(this,"Remove ECS Component",
        "Remove "+name+" from this entity? The operation is undoable.",
        QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)
        return;
    auto const& removed=scene_.components[std::size_t(index)];
    EditorCommand command;
    command.kind=EditorCommandKind::remove_component;
    command.entity_id=removed.entity_id;
    command.component_type=removed.type;
    command.component_version=removed.version;
    try {
        auto service=engine_api_registry_->resolve<IEditorCommandsApi>(
            "engine.editor.commands",api::ApiContext::editor);
        if(!service)throw std::runtime_error("Editor Commands unavailable");
        service->execute({{std::move(command)},scene_api_revision_});
    }catch(std::exception const& e) {
        log("Component remove rejected: "+from8(e.what()));
    }
}
void QtEditorWindow::updateDependencies() {
    dependencies_->clear();
    if(file_.empty())return;
    QDir root(folderRoot(file_));
    auto const shared=sharedMaterialRoot();
    for(std::size_t i=0;i<scene_.objects.size();++i) {
        auto const& object=scene_.objects[i];
        if(!object.node.asset.empty()) {
            auto const ref=from8(object.node.asset);
            auto const physical=ref.section('@',0,0);
            auto const found=QFileInfo::exists(root.filePath(physical)) ||
                QFileInfo::exists(QDir(qpath(shared)).filePath(physical));
            auto* row=new QTreeWidgetItem(dependencies_,{
                ref,found?"Available":"Missing"});
            row->setForeground(1,QBrush(QColor(found?"#8bc98b":"#ed8a8a")));
            row->setToolTip(0,"Mesh: "+from8(object.name));
        }
        auto const material=from8(editor_tools::actor_material(scene_,i));
        if(material.isEmpty())continue;
        auto const found=availableMaterial(native(folderRoot(file_)),material) ||
                         availableMaterial(shared,material);
        auto* row=new QTreeWidgetItem(dependencies_,{
            material,found?"Available Material":"Missing Material"});
        row->setForeground(1,QBrush(QColor(found?"#8bc98b":"#ed8a8a")));
        row->setToolTip(0,"Assigned material for: "+from8(object.name));
    }
    dependencies_->resizeColumnToContents(0);
}
void QtEditorWindow::updateAll() {
    viewport_->setScene(&scene_);
    syncLandscapeViewport();
    updateOutliner();
    updateInspector();
    updateDependencies();
    undoAction_->setEnabled(authoring_cursor_>0);
    redoAction_->setEnabled(authoring_cursor_<authoring_history_.size());
    setWindowTitle(sceneTitle());
    // Builtin Qt Status Bar consumes the same public query service as V8.
    // No second copy of the editor's metadata is maintained in the UI.
    auto queries=engine_api_registry_->resolve<IEditorSceneQueryApi>(
        "engine.editor.scene.query",api::ApiContext::editor);
    if(queries) {
        auto const summary=queries->summary();
        statusBar()->showMessage(QString("%1 actors  ·  Scene V%2")
            .arg(summary.object_count).arg(summary.version),4000);
    }else {
        statusBar()->showMessage("Scene Query API unavailable",4000);
    }
}
void QtEditorWindow::chooseObject(int index,bool preserveMulti,bool scrollToActor) {
    if(index<0 || std::size_t(index)>=scene_.objects.size())index=-1;
    selection_=index;
    if(!preserveMulti) {
        selectedActorIds_.clear();
        if(index>=0)selectedActorIds_.insert(scene_.objects[std::size_t(index)].node.id);
    }
    // Keep the search and its rows stable while selecting in the viewport.
    auto* selected=index>=0?outlinerItemsById_.value(
        quint64(scene_.objects[std::size_t(index)].node.id),nullptr):nullptr;
    if(index>=0 && scene_.version<3 &&
       (!selected || selected->data(0,Qt::UserRole).toInt()!=index)) {
        selected=nullptr;
        for(QTreeWidgetItemIterator row(outliner_);*row;++row)
            if((*row)->data(0,Qt::UserRole).toInt()==index) {
                selected=*row;
                break;
            }
    }
    {
        QSignalBlocker block(outliner_);
        if(!preserveMulti)outliner_->clearSelection();
        if(selected) {
            if(!preserveMulti)selected->setSelected(true);
            if(scrollToActor) {
                for(auto* parent=selected->parent();parent;parent=parent->parent())
                    parent->setExpanded(true);
                outliner_->setCurrentItem(selected,0,QItemSelectionModel::NoUpdate);
                outliner_->scrollToItem(selected,QAbstractItemView::EnsureVisible);
            }
        } else {
            outliner_->setCurrentItem(nullptr,0,QItemSelectionModel::NoUpdate);
        }
    }
    updateInspector();
}
bool QtEditorWindow::openScene(QString const& file,
                               QtSceneLoadingDialog* startupLoader) {
    // A project launch reuses the already-visible process startup window.
    // Opening another scene from the editor creates its own local dialog.
    std::unique_ptr<QtSceneLoadingDialog> localLoading;
    QtSceneLoadingDialog* loading=startupLoader;
    if(!loading) {
        localLoading=std::make_unique<QtSceneLoadingDialog>(
            QFileInfo(file).fileName(),this);
        loading=localLoading.get();
        if(!loading->startIsolated()) {
            loading->show();
            loading->raise();
        }
    }
    auto phase=[&](int completed,QString const& title,QString const& detail) {
        auto const previous=loading->currentPhase().toUtf8();
        auto const elapsed=loading->advanceScene(completed,title,detail);
        auto const current=title.toUtf8();
        northstarcpp::diagnostics::console::logf(
            "[INFO] [qt.editor.scene.load] previous=%s duration_ms=%lld "
            "completed=%d/8 next=%s elapsed_ms=%lld\n",
            previous.constData(),static_cast<long long>(elapsed),completed,
            current.constData(),static_cast<long long>(loading->elapsedMs()));
    };
    phase(0,"Preparing level","Resolving the selected scene and project.");
    try {
        auto path=native(file);
        phase(1,"Reading and decoding map",
              "Parsing NSCN/NEF scene data on a worker thread.");
        // Keep the Qt event loop responsive while the scene is parsed.
        // Only transfer the completed Scene to editor-owned state on this thread.
        using LoadResult=std::pair<std::shared_ptr<Scene>,std::string>;
        QFutureWatcher<LoadResult> watcher;
        QEventLoop events;
        QObject::connect(&watcher,&QFutureWatcher<LoadResult>::finished,
                         &events,&QEventLoop::quit);
        watcher.setFuture(QtConcurrent::run([path]() -> LoadResult {
            try {
                return {std::make_shared<Scene>(load_scene(path)),{}};
            } catch(std::exception const& error) {
                return {nullptr,error.what()};
            } catch(...) {
                return {nullptr,"Unknown scene loader exception"};
            }
        }));
        if(!watcher.isFinished())events.exec();
        auto parsed=watcher.result();
        if(!parsed.first)
            throw std::runtime_error(parsed.second);
        auto next=std::move(*parsed.first);
        phase(2,"Validating entities and components",
              QString("%1 actors, %2 ECS components")
                .arg(next.objects.size()).arg(next.components.size()));
        validate_scene(next);
        phase(3,"Activating map and scene state",
              "Switching the editor to the validated level.");
        if(!file_.empty()) {
            auto settings=editorSettings();
            settings.setValue(sceneCameraKey(file_)+"/LastCamera",
                              cameraValues(viewport_->camera()));
        }
        resetLandscapeMode();
        scene_=std::move(next);
        file_=fs::absolute(path);
        if(scriptConsole_)
            scriptConsole_->setProjectRoot(qpath(file_.parent_path()));
        history_.clear();authoring_history_.clear();authoring_cursor_=0;
        dirty_=false;selection_=-1;
        ++scene_api_revision_;
        phase(4,"Resolving project and indexing assets",
              "Binding the project VFS and Content Browser.");
        // Recover the engine mount if its previous directory was moved.
        if(browser_->sharedContentRoot().isEmpty() ||
           !QFileInfo(browser_->sharedContentRoot()).isDir()) {
            auto const shared=asset_paths::locate_shared_root(file_.parent_path());
            if(!shared.empty())
                browser_->setSharedContentRoot(qpath(shared));
        }
        // A content-index scan can finish well after the binary map opens.
        // Keep a visible non-blocking status until the actual indexReport arrives.
        if(auto* previous=statusBar()->findChild<QWidget*>(
               "northstarSceneAssetIndexIndicator")) {
            QObject::disconnect(browser_,nullptr,previous,nullptr);
            statusBar()->removeWidget(previous);
            previous->deleteLater();
        }
        browser_->setProjectScene(qpath(file_));
        if(!browser_->catalogReady() && !browser_->contentRoot().isEmpty()) {
            auto* indicator=new QWidget(statusBar());
            indicator->setObjectName("northstarSceneAssetIndexIndicator");
            auto* layout=new QHBoxLayout(indicator);
            layout->setContentsMargins(3,0,3,0);
            layout->setSpacing(8);
            auto* label=new QLabel("Indexing map assets...",indicator);
            auto* busy=new QProgressBar(indicator);
            busy->setRange(0,0);
            busy->setTextVisible(false);
            busy->setFixedSize(88,11);
            layout->addWidget(label);
            layout->addWidget(busy);
            statusBar()->addPermanentWidget(indicator);
            QObject::connect(browser_,&QtContentBrowser::indexReport,
                             indicator,
                [this,indicator](quint64,int project,int shared,
                                 qint64 elapsed,QString const& state) {
                    if(state=="STALE")return;
                    if(state=="PASS") {
                        statusBar()->showMessage(
                            QString("Asset catalog ready: %1 project / %2 shared (%3 ms)")
                                .arg(project).arg(shared).arg(elapsed),7000);
                    } else if(state=="FAIL") {
                        statusBar()->showMessage(
                            "Map assets: indexing failed; inspect Content Browser and engine logs.",
                            15000);
                    } else if(state=="EMPTY") {
                        statusBar()->showMessage("Map has no indexed asset roots.",7000);
                    } else return;
                    statusBar()->removeWidget(indicator);
                    indicator->deleteLater();
                });
        }
        phase(5,"Preparing viewport and graphics resources",
              "Binding scene geometry, materials and environment to the viewport.");
        viewport_->setAssetSources(project_sky::find_root(file_),file_);
        // Project manifests own the runtime mode.
        QFile projectManifest(QDir(qpath(file_.parent_path())).filePath(
            "northstarcpp.project.json"));
        if(projectManifest.open(QIODevice::ReadOnly)) {
            auto document=QJsonDocument::fromJson(projectManifest.readAll());
            if(document.isObject()) {
                auto mode=document.object().value("game_mode").toString().toLower();
                if(mode=="fps")fpsModeAction_->setChecked(true);
                else if(mode=="explore")exploreModeAction_->setChecked(true);
                else {
                    fpsModeAction_->setChecked(false);
                    exploreModeAction_->setChecked(false);
                }
            }
        }
        phase(6,"Restoring map camera and editor state",
              "Applying scene-specific camera settings.");
        auto settings=editorSettings();
        applyCameraValues(viewport_,settings.value(
            sceneCameraKey(file_)+"/LastCamera"));
        phase(7,"Building scene panels",
              "Updating Outliner, Details, dependencies and viewport scene.");
        updateAll();
        if(scriptConsole_) {
            QJsonObject data;
            data.insert("scene",from8(scene_.name));
            data.insert("revision",QString::number(scene_api_revision_));
            scriptConsole_->emitExtensionEvent(
                "northstar.editor.scene.opened",
                QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact)));
        }
        phase(8,"Level metadata ready",
              "Map opened. GPU residency and streamed content may continue asynchronously.");
        log(QString("Opened %1 (%2 actors, %3 components) in %4 ms")
            .arg(file).arg(scene_.objects.size()).arg(scene_.components.size())
            .arg(loading->elapsedMs()));
        if(localLoading)loading->close();
        return true;
    } catch(std::exception const& e) {
        auto const failedPhase=loading->currentPhase();
        auto const elapsed=loading->elapsedMs();
        log(QString("Open scene failed during '%1' after %2 ms: %3")
            .arg(failedPhase).arg(elapsed).arg(from8(e.what())));
        statusBar()->showMessage(QString("Map load failed [%1]: %2")
            .arg(failedPhase,from8(e.what())),15000);
        northstarcpp::diagnostics::console::logf(
            "[ERROR] [qt.editor.scene.load] phase=%s elapsed_ms=%lld error=%s\n",
            failedPhase.toUtf8().constData(),
            static_cast<long long>(elapsed),e.what());
        if(localLoading)loading->close();
        return false;
    }
}
bool QtEditorWindow::saveScene(QString path) {
    try {
        fs::path target=file_;
        // Explicit programmatic paths must not trigger an interactive dialog.
        if(!path.isEmpty() && path!="*save-as*")target=native(path);
        if(path=="*save-as*" || target.empty()) {
            QFileDialog dialog(this,"Save NorthStar Binary Scene",qpath(target));
            dialog.setNameFilter("NorthStar Binary Scenes (*.nscn);;All Files (*)");
            dialog.setAcceptMode(QFileDialog::AcceptSave);
            dialog.setOption(QFileDialog::DontUseNativeDialog,true);
            if(dialog.exec()!=QDialog::Accepted || dialog.selectedFiles().isEmpty())
                return false;
            target=native(dialog.selectedFiles().front());
        }
        if(target.extension()!=".nscn" && target.extension()!=".nscene")
            target+=fs::path(".nscn");
        save_scene(scene_,target);
        bool changed=file_!=target;
        if(file_.parent_path()!=target.parent_path())resetLandscapeMode();
        file_=target;
        if(scriptConsole_)
            scriptConsole_->setProjectRoot(qpath(file_.parent_path()));
        dirty_=false;
        if(changed) {
            browser_->setProjectScene(qpath(file_));
            viewport_->setAssetSources(project_sky::find_root(file_),file_);
        }
        updateAll();
        log("Saved NSCN binary scene: "+qpath(file_));
        if(scriptConsole_) {
            QJsonObject data;
            data.insert("scene",from8(scene_.name));
            data.insert("revision",QString::number(scene_api_revision_));
            scriptConsole_->emitExtensionEvent(
                "northstar.editor.scene.saved",
                QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact)));
        }
        return true;
    } catch(std::exception const& e) {
        log("Save failed: "+from8(e.what()));
        northstarcpp::diagnostics::console::logf("[ERROR] [qt.editor.save] %s code=%d\n",e.what(),dynamic_cast<std::system_error const*>(&e)?dynamic_cast<std::system_error const*>(&e)->code().value():-1);
        return false;
    }
}
void QtEditorWindow::recordAuthoringChange(std::string assetReference) {
    if(authoring_cursor_<authoring_history_.size())
        authoring_history_.resize(authoring_cursor_);
    authoring_history_.push_back({
        assetReference.empty(),std::move(assetReference)});
    // Scene History has a 32-checkpoint budget; keep shared operations bounded
    // below that, including large binary asset document snapshots.
    constexpr std::size_t limit=16;
    if(authoring_history_.size()>limit)
        authoring_history_.erase(authoring_history_.begin());
    authoring_cursor_=authoring_history_.size();
    if(undoAction_)undoAction_->setEnabled(true);
    if(redoAction_)redoAction_->setEnabled(false);
}
void QtEditorWindow::undo() {
    if(!authoring_cursor_)return;
    auto const entry=authoring_history_[authoring_cursor_-1];
    try {
        if(entry.scene) {
            Scene result;
            std::size_t index=0;
            if(!history_.undo(scene_,selection_<0?0:std::size_t(selection_),
                              result,index))
                throw std::runtime_error("Scene Undo history exhausted");
            scene_=std::move(result);
            selection_=index<scene_.objects.size()?int(index):-1;
            dirty_=true;++scene_api_revision_;
        }else {
            auto service=engine_api_registry_->resolve<IEditorAssetTransactionsApi>(
                "engine.editor.assets",api::ApiContext::editor);
            if(!service)
                throw std::runtime_error("Asset Transactions API unavailable");
            auto const snapshot=service->read(entry.asset_reference);
            service->undo(entry.asset_reference,snapshot.revision);
            if(browser_)browser_->refresh();
            if(viewport_ && !file_.empty())
                viewport_->setAssetSources(project_sky::find_root(file_),file_);
            refreshMaterialChoices(true);
        }
        --authoring_cursor_;
        updateAll();
    }catch(std::exception const& error) {
        log("Undo rejected: "+from8(error.what()));
    }
}
void QtEditorWindow::redo() {
    if(authoring_cursor_>=authoring_history_.size())return;
    auto const entry=authoring_history_[authoring_cursor_];
    try {
        if(entry.scene) {
            Scene result;
            std::size_t index=0;
            if(!history_.redo(scene_,selection_<0?0:std::size_t(selection_),
                              result,index))
                throw std::runtime_error("Scene Redo history exhausted");
            scene_=std::move(result);
            selection_=index<scene_.objects.size()?int(index):-1;
            dirty_=true;++scene_api_revision_;
        }else {
            auto service=engine_api_registry_->resolve<IEditorAssetTransactionsApi>(
                "engine.editor.assets",api::ApiContext::editor);
            if(!service)
                throw std::runtime_error("Asset Transactions API unavailable");
            auto const snapshot=service->read(entry.asset_reference);
            service->redo(entry.asset_reference,snapshot.revision);
            if(browser_)browser_->refresh();
            if(viewport_ && !file_.empty())
                viewport_->setAssetSources(project_sky::find_root(file_),file_);
            refreshMaterialChoices(true);
        }
        ++authoring_cursor_;
        updateAll();
    }catch(std::exception const& error) {
        log("Redo rejected: "+from8(error.what()));
    }
}
bool QtEditorWindow::confirmDiscard() {
    if(!dirty_)return true;
    auto response=QMessageBox::question(this,"Unsaved Scene",
        "Save changes before switching scenes?",QMessageBox::Save|
        QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Save);
    if(response==QMessageBox::Cancel)return false;
    return response!=QMessageBox::Save || saveScene();
}
void QtEditorWindow::wireAssetMutation(QtContentBrowser* content) {
    if(!content)return;
    connect(content,&QtContentBrowser::selectActorsUsingAssetRequested,
            this,&QtEditorWindow::selectActorsUsingAsset);
    content->setSkySceneProvider([this] {return qpath(file_);});
    connect(content,&QtContentBrowser::sceneSkyPreviewTime,this,[this](double hour) {
        if(viewport_->previewSceneSkyTime(hour))
            log(QString("GPU TimeCycle preview: %1 h").arg(hour,0,'f',2));
    });
    connect(content,&QtContentBrowser::sceneSkyChanged,this,[this] {
        viewport_->reloadSceneSky();
        log("Updated sky for "+qpath(file_));
    });
    content->setMutationPreflight([this] {
        if(!dirty_)return true;
        auto choice=QMessageBox::question(this,"Save Before Asset Move",
            "Your scene has unsaved changes. Save before rewriting references?",
            QMessageBox::Save|QMessageBox::Cancel,QMessageBox::Cancel);
        return choice==QMessageBox::Save && saveScene();
    });
    connect(content,&QtContentBrowser::assetReferencesRemapped,this,
            [this](QMap<QString,QString> const& changes) {
        bool updated=false;
        for(auto& object:scene_.objects) {
            auto relink=[&](std::string& value) {
                auto old=QString::fromUtf8(value.c_str());
                auto it=changes.constFind(old);
                if(it==changes.cend())return;
                value=it.value().toUtf8().toStdString();
                updated=true;
            };
            relink(object.node.asset);
            relink(object.node.script);
        }
        if(updated) {
            dirty_=true;
            updateAll(); // Sync live editor state with rewritten disk scene.
            log("Asset references updated in the active scene");
        }
    });
}

void QtEditorWindow::selectActorsUsingAsset(
    QString const& reference,bool sharedAsset,bool wholeContainer) {
    if(embeddedPlay_ || !browser_ || reference.isEmpty())return;
    auto const asset=reference.toUtf8().toStdString();
    auto const separator=asset.rfind('@');
    auto const container=asset.substr(0,separator);
    auto const projectCatalog=browser_->assetCatalogApi(false);
    auto const* local=projectCatalog?projectCatalog->find(container):nullptr;
    // A project container takes precedence over the shared container, even
    // when only the shared copy contains a particular entry.
    if(sharedAsset && local && (!local->directory || local->is_list_file())) {
        statusBar()->showMessage("Project assets override this shared path in the scene",5000);
        return;
    }
    auto const catalog=sharedAsset?browser_->assetCatalogApi(true):projectCatalog;
    auto const* library=catalog?catalog->find(container):nullptr;
    bool const soleEntry=separator!=std::string::npos &&
        library && library->virtual_child_count==1;
    auto const prefix=container+"@";
    auto matches=[&](std::string const& candidate) {
        return candidate==asset ||
            (soleEntry && candidate==container) ||
            (wholeContainer && candidate.compare(0,prefix.size(),prefix)==0);
    };
    std::unordered_set<std::uint64_t> boundActors;
    auto const kind=kind_from_extension(fs::u8path(container));
    if(kind==AssetKind::material) {
        for(auto const& component:scene_.components)
            if(component.type==editor_tools::actor_material_component_type &&
               component.version==1 && matches(component.payload))
                boundActors.insert(component.entity_id);
    }
    if(kind==AssetKind::prefab) {
        for(auto const& [id,prefab]:visual_prefab::links(scene_))
            if(matches(prefab))boundActors.insert(id);
    }
    std::unordered_set<std::uint64_t> matchingActors;
    int primary=-1;
    for(std::size_t index=0;index<scene_.objects.size();++index) {
        auto const& node=scene_.objects[index].node;
        if(!matches(node.asset) && !matches(node.script) &&
           !boundActors.count(node.id))continue;
        matchingActors.insert(node.id);
        if(primary<0 || int(index)==selection_)primary=int(index);
    }
    if(primary<0) {
        statusBar()->showMessage("No actors in this scene directly reference "+reference,5000);
        return;
    }
    if(immersiveViewport_)toggleImmersiveViewport();
    if(contentDrawer_)contentDrawer_->hide();
    outlinerDock_->show();
    outlinerDock_->raise();
    selectedActorIds_=std::move(matchingActors);
    selection_=primary;
    if(!outlinerSearch_->text().isEmpty() &&
       std::any_of(selectedActorIds_.begin(),selectedActorIds_.end(),
           [this](auto id){return !outlinerItemsById_.contains(quint64(id));}))
        outlinerSearch_->clear();
    else
        updateOutliner();
    for(auto id:selectedActorIds_) {
        auto* row=outlinerItemsById_.value(quint64(id),nullptr);
        for(auto* parent=row?row->parent():nullptr;parent;parent=parent->parent())
            parent->setExpanded(true);
    }
    chooseObject(primary,true);
    outlinerStack_->currentWidget()->setFocus(Qt::OtherFocusReason);
    statusBar()->showMessage(
        QString("Selected %1 actor(s) using %2").arg(selectedActorIds_.size()).arg(reference),
        5000);
}

void QtEditorWindow::showContentBrowser(QString const& virtualReference) {
    if(!contentDock_ || !browser_)return;
    if(dockWidgetArea(contentDock_)==Qt::NoDockWidgetArea)
        addDockWidget(Qt::BottomDockWidgetArea,contentDock_);
    // QMainWindow::restoreState can resurrect an old floating layout even
    // when Floatable was removed from the current dock features.
    if(contentDock_->isFloating())
        contentDock_->setFloating(false);
    contentDock_->show();
    contentDock_->raise();
    if(!virtualReference.isEmpty())
        browser_->revealAsset(virtualReference,true);
    else browser_->focusSearch();
}

void QtEditorWindow::syncLegacyTerrainViewport() {
    auto const settingsPath=file_.parent_path()/
        "assets/streaming/procedural_terrain.json";
    if(!fs::is_regular_file(settingsPath)) {
        if(viewport_->hasTerrainPreview())viewport_->clearTerrainPreview();
        landscapeViewportSignature_.clear();
        return;
    }
    boost::property_tree::ptree settings;
    boost::property_tree::read_json(settingsPath.string(),settings);
    auto const reference=settings.get<std::string>(
        "edit_asset","assets/streaming/landscape.nterrain.xml");
    if(reference.size()>300 || reference.rfind("assets/streaming/",0)!=0 ||
       reference.find("..")!=std::string::npos ||
       reference.find('\\')!=std::string::npos ||
       reference.find(':')!=std::string::npos)
        throw std::invalid_argument("Unsafe legacy terrain edit asset reference");
    if(!settings.get<bool>("enabled",false) &&
       !fs::is_regular_file(file_.parent_path()/reference)) {
        if(viewport_->hasTerrainPreview())viewport_->clearTerrainPreview();
        landscapeViewportSignature_.clear();
        return;
    }
    world::TerrainConfig config;
    config.seed=settings.get<std::uint32_t>("seed",config.seed);
    config.width_m=settings.get<double>("chunk_width_m",config.width_m);
    config.quads_per_axis=settings.get<std::uint32_t>(
        "render_quads",config.quads_per_axis);
    config.sections_per_axis=settings.get<std::uint32_t>("sections_per_axis",1u);
    config.collision_quads=settings.get<std::uint32_t>(
        "collision_quads",config.collision_quads);
    config.radius=settings.get<std::uint32_t>("radius_chunks",config.radius);
    config.max_lod=settings.get<std::uint32_t>("max_lod",config.max_lod);
    config.vertical_scale_m=settings.get<double>(
        "vertical_scale_m",config.vertical_scale_m);
    config.base_height_m=settings.get<double>(
        "base_height_m",config.base_height_m);
    config.finite=settings.get<bool>("finite",false);
    config.components_x=settings.get<std::uint32_t>("components_x",0);
    config.components_z=settings.get<std::uint32_t>("components_z",0);
    config.origin_x=settings.get<double>("origin_x",0.);
    config.origin_y=settings.get<double>("origin_y",0.);
    config.origin_z=settings.get<double>("origin_z",0.);
    config.yaw_degrees=settings.get<double>("yaw_degrees",0.);
    std::error_code ec;
    auto const modified=fs::last_write_time(settingsPath,ec);
    syncAuthoredTerrain(config,reference,
        settings.get<std::string>("material",""),
        file_.lexically_normal().string()+"|legacy|"+
        (ec?"missing":std::to_string(modified.time_since_epoch().count())));
}
void QtEditorWindow::syncAuthoredTerrain(
    world::TerrainConfig const& config,std::string const& reference,
    std::string const& defaultMaterial,std::string signature) {
    // All viewport modes use the persisted Landscape definition and edit data,
    // never a separate editor-specific plane or temporary material.
    if(reference.size()>300 || reference.rfind("assets/streaming/",0)!=0 ||
       reference.find("..")!=std::string::npos ||
       reference.find('\\')!=std::string::npos ||
       reference.find(':')!=std::string::npos)
        throw std::invalid_argument("Unsafe Landscape edit asset reference");
    config.validate();
    auto const asset=file_.parent_path()/reference;
    std::error_code ec;
    auto const modified=fs::last_write_time(asset,ec);
    signature+="|"+reference+"|"+defaultMaterial+"|"+
        (ec?"missing":std::to_string(modified.time_since_epoch().count()));
    if(signature==landscapeViewportSignature_)return;
    auto edits=fs::is_regular_file(asset)?
        world::TerrainEditDocument::load(asset):
        world::TerrainEditDocument(config);
    edits.reconcile_layout(config);
    auto material=edits.materials()[0];
    if(material.empty())material=defaultMaterial;
    viewport_->setTerrainPreview(config,
        std::make_shared<world::TerrainEditDocument>(std::move(edits)),
        std::move(material));
    landscapeViewportSignature_=std::move(signature);
}
void QtEditorWindow::syncLandscapeViewport() {
    // Landscape geometry is scene-owned; tool switching must only disable
    // brush input and transient gizmos, never the renderable ground.
    if(!viewport_)return;
    if(auto* dock=findChild<QDockWidget*>("northstarLandscapeDock",
                                         Qt::FindDirectChildrenOnly);
       dock && !dock->isHidden())
        return; // Preserve active sculpt/paint edits from Landscape Studio.
    const auto clear=[this] {
        if(viewport_->hasTerrainPreview())viewport_->clearTerrainPreview();
        landscapeViewportSignature_.clear();
    };
    if(file_.empty()) {clear();return;}
    try {
        auto const entity=std::find_if(scene_.components.begin(),scene_.components.end(),
            [](SceneComponentBlob const& component) {
                return component.type==world::landscape_component_type;
            });
        if(entity==scene_.components.end()) {
            syncLegacyTerrainViewport();
            return;
        }
        auto const actor=std::find_if(scene_.objects.begin(),scene_.objects.end(),
            [&](SceneObject const& object) {
                return object.node.id==entity->entity_id;
            });
        if(actor==scene_.objects.end())
            throw std::runtime_error("Landscape component has no scene actor");
        auto const definition=world::decode_landscape_component(*entity);
        auto config=definition.terrain;
        config.finite=true;
        config.components_x=definition.components_x;
        config.components_z=definition.components_z;
        config.origin_x=actor->position.x;
        config.origin_y=actor->position.y;
        config.origin_z=actor->position.z;
        config.yaw_degrees=actor->node.rotation.y;
        syncAuthoredTerrain(config,definition.asset,definition.material,
            entity->payload+"|"+std::to_string(entity->entity_id)+
            "|"+std::to_string(config.origin_x)+
            "|"+std::to_string(config.origin_y)+
            "|"+std::to_string(config.origin_z)+
            "|"+std::to_string(config.yaw_degrees));
    } catch(std::exception const& error) {
        clear();
        log("Landscape viewport: "+from8(error.what()));
    }
}
void QtEditorWindow::resetLandscapeMode() {
    delete findChild<QDockWidget*>("northstarLandscapeDock",Qt::FindDirectChildrenOnly);
}

}

#include "qt_editor_viewport.hpp"
#include "../viewport/viewport_preview_settings.hpp"
#include "../shared/console_diagnostics.hpp"
#include "../viewport/editor_grid.hpp"
#include <northstarcpp/sky_project_config.hpp>
#include <northstarcpp/terrain_authoring.hpp>
#include "editor_tools.hpp"
#include "editor_visual_prefab.hpp"
#include "qt_material_authoring.hpp"
#include <northstarcpp/collision_service.hpp>
#include <northstarcpp/collision_wireframe.hpp>
#include <northstarcpp/player_character_components.hpp>
#include <northstarcpp/geometry_service.hpp>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDragLeaveEvent>
#include <QLabel>
#include <QToolTip>
#include <QDropEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QTabletEvent>
#include <QKeyEvent>
#include <QFocusEvent>
#include <QTimer>
#include <QResizeEvent>
#include <QCoreApplication>
#include <QByteArray>
#include <QElapsedTimer>
#include <QThread>
#include <QDebug>
#include <cstdlib>
#include <QPaintEngine>
#include <QPolygonF>
#include <QLineF>
#include <QFont>
#include <QPainter>
#include <QPen>
#include <QWheelEvent>
#include <QVector3D>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>
#include <unordered_set>
#include <unordered_map>
#include <stdexcept>
#ifdef _WIN32
#include "../viewport/viewport.hpp"
#endif
namespace northstarcpp::editor {
// Terrain preview, landscape picking and brush operations.
void QtEditorViewport::setLandscapePlacementPreview(
    Vector3 center,float yawDegrees,double sizeX,double sizeZ,
    std::function<void(Vector3)> onPlace) {
    if(!std::isfinite(center.x)||!std::isfinite(center.y)||
       !std::isfinite(center.z)||!std::isfinite(yawDegrees)||
       !std::isfinite(sizeX)||!std::isfinite(sizeZ)||
       sizeX<8.||sizeZ<8.||sizeX>1.e6||sizeZ>1.e6||!onPlace)
        throw std::invalid_argument("Invalid landscape placement preview");
    landscape_placement_=LandscapePlacement{center,yawDegrees,sizeX,sizeZ,std::move(onPlace)};
    setCursor(Qt::CrossCursor);
    gpu_dirty_=true;update();
}
void QtEditorViewport::clearLandscapePlacementPreview() noexcept {
    landscape_placement_.reset();
    if(!terrain_stamp_)unsetCursor();
    gpu_dirty_=true;update();
}
std::array<Vector3,4> QtEditorViewport::landscapeCorners() const {
    std::array<Vector3,4> corners{};
    if(!landscape_placement_)return corners;
    auto const& p=*landscape_placement_;
    double const angle=double(p.yaw_degrees)*3.141592653589793/180.;
    double c=std::cos(angle),s=std::sin(angle);
    std::array<std::array<double,2>,4> local{{{-p.size_x/2.,-p.size_z/2.},
        {p.size_x/2.,-p.size_z/2.},{p.size_x/2.,p.size_z/2.},
        {-p.size_x/2.,p.size_z/2.}}};
    for(std::size_t i=0;i<4;++i) {
        double x=local[i][0],z=local[i][1];
        corners[i]={float(p.center.x+c*x-s*z),p.center.y,
                    float(p.center.z+s*x+c*z)};
    }
    return corners;
}
void QtEditorViewport::appendLandscapePreview(Scene& scene) const {
    if(!landscape_placement_)return;
    auto corners=landscapeCorners();
    std::uint64_t id=0;
    for(auto const& a:scene.objects)id=std::max(id,a.node.id);
    for(int edge=0;edge<4;++edge) {
        auto a=corners[edge],b=corners[(edge+1)%4];
        // Short independent segments track the heightfield contour rather
        // than drawing a rectangle floating above an irregular landscape.
        constexpr int parts=8;
        for(int j=0;j<parts;++j) {
            double t0=double(j)/parts,t1=double(j+1)/parts;
            Vector3 v0{float(a.x+(b.x-a.x)*t0),0.f,float(a.z+(b.z-a.z)*t0)};
            Vector3 v1{float(a.x+(b.x-a.x)*t1),0.f,float(a.z+(b.z-a.z)*t1)};
            double const len=std::hypot(double(v1.x)-v0.x,double(v1.z)-v0.z);
            SceneObject marker;
            marker.name="Landscape placement (preview only)";
            marker.node.id=++id;
            marker.position={float((v0.x+v1.x)*.5f),
                terrain_height_sampler_?
                    float(terrain_height_sampler_((v0.x+v1.x)*.5,
                                                   (v0.z+v1.z)*.5)+.65):
                    landscape_placement_->center.y+.65f,
                float((v0.z+v1.z)*.5f)};
            marker.size=1.f;
            marker.color=0x36e0bf;
            marker.node.rotation.y=
                float(-std::atan2(double(v1.z)-v0.z,double(v1.x)-v0.x)
                      *180./3.141592653589793);
            marker.node.scale={float(len),.12f,.12f};
            marker.node.collision=false;
            scene.objects.push_back(std::move(marker));
        }
    }
}
void QtEditorViewport::setTerrainPreview(
    world::TerrainConfig config,
    std::shared_ptr<const world::TerrainEditDocument> edits,
    std::string materialReference) {
    config.validate();
    if(materialReference.size()>512 || materialReference.find("..")!=std::string::npos ||
       materialReference.find('\\')!=std::string::npos ||
       materialReference.find(':')!=std::string::npos)
        throw std::invalid_argument("Unsafe terrain YMAT reference");
    if(!edits)
        throw std::invalid_argument("Terrain preview requires authored edit document");
    auto const same=[&](world::TerrainConfig const& a,world::TerrainConfig const& b) {
        return a.seed==b.seed && a.quads_per_axis==b.quads_per_axis &&
            a.sections_per_axis==b.sections_per_axis &&
            a.collision_quads==b.collision_quads &&
            a.radius==b.radius && a.max_lod==b.max_lod &&
            a.width_m==b.width_m && a.vertical_scale_m==b.vertical_scale_m &&
            a.base_height_m==b.base_height_m && a.skirt_depth_m==b.skirt_depth_m &&
            a.finite==b.finite && a.components_x==b.components_x &&
            a.components_z==b.components_z &&
            a.origin_x==b.origin_x && a.origin_y==b.origin_y &&
            a.origin_z==b.origin_z && a.yaw_degrees==b.yaw_degrees;
    };
    if(terrain_preview_streamer_ && terrain_preview_config_ &&
       terrain_preview_edits_ && same(*terrain_preview_config_,config)) {
        // Sculpt edits must update existing GPU chunks, not clear the entire
        // resident cache on every mouse movement (which hid live deformation).
        auto const dirty=edits->changed_from(*terrain_preview_edits_);
        terrain_preview_streamer_->replace_edits(edits,dirty);
        terrain_preview_edits_=std::move(edits);
        terrain_preview_material_=std::move(materialReference);
        gpu_dirty_=true;
        update();
        return;
    }
    // A new Landscape or a genuine topology/config change requires a reset.
    auto streamer=std::make_unique<world::TerrainStreamer>(config,edits);
    terrain_preview_streamer_=std::move(streamer);
    terrain_preview_edits_=std::move(edits);
    terrain_preview_config_=config;
    terrain_preview_chunks_.clear();
    terrain_preview_material_=std::move(materialReference);
    gpu_dirty_=true;
    update();
}
std::optional<double> QtEditorViewport::terrainPreviewHeightAt(
    double x,double z) const {
    if(!terrain_preview_streamer_ || !std::isfinite(x) || !std::isfinite(z))
        return std::nullopt;
    return terrain_preview_streamer_->terrain().height(x,z);
}
void QtEditorViewport::frameLandscape(world::TerrainConfig const& cfg) {
    cfg.validate();
    // Position the camera over the authored finite footprint, instead of
    // framing the tiny 0.01-m SceneObject marker used by Landscape actors.
    const double sx=(cfg.finite?cfg.components_x:2*cfg.radius+1)*cfg.width_m;
    const double sz=(cfg.finite?cfg.components_z:2*cfg.radius+1)*cfg.width_m;
    const double span=std::clamp(std::max(sx,sz),24.,20000.);
    CameraPose pose=camera_.pose;
    pose.yaw=0.f;
    pose.pitch=-0.82f;
    const double distance=std::clamp(span*.80+30.,28.,18000.);
    auto const dx=std::cos(double(pose.pitch));
    auto const dy=std::sin(double(pose.pitch));
    pose.position={
        static_cast<float>(cfg.origin_x),
        static_cast<float>(cfg.origin_y-dy*distance),
        static_cast<float>(cfg.origin_z-dx*distance)};
    // An authoring focus is not an orbit-preview camera.
    orbit_mode_=false;
    setCameraPose(pose);
}
void QtEditorViewport::clearTerrainPreview() noexcept {
    terrain_preview_streamer_.reset();
    terrain_preview_config_.reset();
    terrain_preview_edits_.reset();
    terrain_preview_chunks_.clear();
    terrain_preview_material_.clear();
    gpu_dirty_=true;
    update();
}
void QtEditorViewport::setTerrainRegionOutline(
    std::optional<std::array<Vector3,4>> corners,bool regionMode) {
    terrain_region_outline_=std::move(corners);
    terrain_region_mode_=regionMode;
    gpu_dirty_=true;
    update();
}

void QtEditorViewport::appendTerrainBrushOutline(Scene& scene) const {
    if(!terrain_stamp_ || !terrain_height_sampler_)return;
    if(terrain_region_mode_ ? !terrain_region_outline_ : !terrain_brush_cursor_)return;
    std::uint64_t id=0;
    for(auto const& actor:scene.objects)id=std::max(id,actor.node.id);
    const auto line=[&](double x0,double z0,double x1,double z1,
                        std::uint32_t color,double thickness) {
        const double midX=(x0+x1)*.5,midZ=(z0+z1)*.5;
        const double length=std::hypot(x1-x0,z1-z0);
        const double height=terrain_height_sampler_(midX,midZ);
        if(!std::isfinite(height) || length==0.)return;
        SceneObject indicator;
        indicator.name="Landscape outline (editor only)";
        indicator.node.id=++id;
        indicator.node.collision=false;
        indicator.node.visible=true;
        indicator.position={float(midX),float(height+.18),float(midZ)};
        indicator.size=1.f;
        indicator.color=color;
        indicator.node.rotation.y=float(-std::atan2(z1-z0,x1-x0)*180./3.141592653589793);
        indicator.node.scale={float(length),float(thickness),float(thickness)};
        scene.objects.push_back(std::move(indicator));
    };
    if(terrain_region_mode_) {
        const auto& corners=*terrain_region_outline_;
        constexpr int segments=12;
        for(std::size_t i=0;i<corners.size();++i) {
            const auto& a=corners[i];
            const auto& b=corners[(i+1)%corners.size()];
            for(int j=0;j<segments;++j) {
                const double t=double(j)/segments,u=double(j+1)/segments;
                line(a.x+(b.x-a.x)*t,a.z+(b.z-a.z)*t,
                     a.x+(b.x-a.x)*u,a.z+(b.z-a.z)*u,0xffc96b,.12);
            }
        }
        return;
    }
    auto const center=*terrain_brush_cursor_;
    constexpr double tau=6.2831853071795864769;
    constexpr int segments=48;
    const auto ring=[&](double radius,std::uint32_t color,double thickness) {
        if(radius<=0.)return;
        for(int segment=0;segment<segments;++segment) {
            const double a=segment*tau/segments,b=(segment+1)*tau/segments;
            line(double(center.x)+std::cos(a)*radius,double(center.z)+std::sin(a)*radius,
                 double(center.x)+std::cos(b)*radius,double(center.z)+std::sin(b)*radius,
                 color,thickness);
        }
    };
    ring(terrain_brush_radius_,0x38e7c5,.12);
    const double core=terrain_brush_radius_*(1.-terrain_brush_falloff_);
    if(core>terrain_brush_radius_*.015 && core<terrain_brush_radius_*.985)
        ring(core,0xffc96b,.09);
}
void QtEditorViewport::setTerrainBrush(
    std::function<double(double,double)> heightSampler,
    std::function<void(double,double)> applyStroke,double radiusMeters,
    std::function<void()> onBegin,std::function<void()> onEnd,
    double falloffFraction,std::function<void(double)> onPressure,
    std::function<void(bool)> onSubtract) {
    if(!heightSampler || !applyStroke || !std::isfinite(radiusMeters) ||
       radiusMeters<=0 || radiusMeters>512 ||
       !std::isfinite(falloffFraction) || falloffFraction<0. ||
       falloffFraction>1.)
        throw std::invalid_argument("Invalid viewport terrain brush binding");
    terrain_height_sampler_=std::move(heightSampler);
    terrain_stamp_=std::move(applyStroke);
    terrain_begin_=std::move(onBegin);
    terrain_end_=std::move(onEnd);
    terrain_pen_pressure_=std::move(onPressure);
    terrain_subtract_=std::move(onSubtract);
    terrain_brush_radius_=radiusMeters;
    terrain_brush_falloff_=falloffFraction;
    terrain_brush_cursor_.reset();
    terrain_last_stamp_={-10000,-10000};
    setCursor(Qt::CrossCursor);
    update();
}
void QtEditorViewport::clearTerrainBrush() noexcept {
    if(terrain_stroke_dragging_ && terrain_end_)terrain_end_();
    terrain_stroke_dragging_=false;
    terrain_begin_={};terrain_end_={};
    terrain_pen_pressure_={};
    terrain_subtract_={};
    terrain_region_outline_.reset();
    terrain_region_mode_=false;
    terrain_stamp_={};
    terrain_height_sampler_={};
    terrain_brush_cursor_.reset();
    terrain_last_stamp_={-10000,-10000};
    unsetCursor();
    update();
}
std::optional<Vector3> QtEditorViewport::terrainSurfaceAt(QPoint p) const {
    if(!terrain_height_sampler_ || width()<=0 || height()<=0)
        return std::nullopt;
    auto const ray=camera_.screen_ray(float(p.x()),float(p.y()),
                                     float(width()),float(height()));
    auto evaluate=[&](double distance)->std::optional<double> {
        const double x=double(ray.origin.x)+distance*ray.direction.x;
        const double z=double(ray.origin.z)+distance*ray.direction.z;
        if(!std::isfinite(x)||!std::isfinite(z) ||
           std::abs(x)>9.e6 || std::abs(z)>9.e6)return std::nullopt;
        const double ground=terrain_height_sampler_(x,z);
        if(!std::isfinite(ground))return std::nullopt;
        return double(ray.origin.y)+distance*ray.direction.y-ground;
    };
    // Ray/heightfield intersection. Traverse along the actual camera ray,
    // then refine the first above-to-below surface crossing.
    auto previous=evaluate(0.);
    if(!previous)return std::nullopt;
    // Both sides of the terrain are editable. A camera slightly below the
    // heightfield must not turn every LMB press into an unexplained no-op.
    const bool startedAbove=*previous>=0.;
    double last=0.;
    for(double t=.5;t<=10000.;) {
        auto value=evaluate(t);
        if(!value)return std::nullopt;
        if(startedAbove?*value<=0.:*value>=0.) {
            double lo=last,hi=t;
            for(int i=0;i<18;++i) {
                double mid=(lo+hi)*.5;
                auto y=evaluate(mid);
                if(!y)return std::nullopt;
                if((startedAbove && *y>0.) || (!startedAbove && *y<0.))
                    lo=mid;
                else hi=mid;
            }
            double hit=(lo+hi)*.5;
            double x=double(ray.origin.x)+ray.direction.x*hit;
            double z=double(ray.origin.z)+ray.direction.z*hit;
            return Vector3{float(x),float(terrain_height_sampler_(x,z)),float(z)};
        }
        last=t;
        t+=std::clamp(t*.025,.5,30.);
    }
    return std::nullopt;
}
void QtEditorViewport::stampTerrain(QPoint p,Qt::KeyboardModifiers modifiers) {
    if(!terrain_stamp_)return;
    auto hit=terrainSurfaceAt(p);
    terrain_brush_cursor_=hit;
    if(!hit) {
        emit terrainBrushMissed(
            "Sculpt: no terrain under cursor. Use Focus Landscape and click the visible surface.");
        return;
    }
    try {
        if(terrain_subtract_)terrain_subtract_(modifiers.testFlag(Qt::ShiftModifier));
        terrain_stamp_(hit->x,hit->z);
    } catch(std::exception const& error) {
        emit gpuUnavailable(QString("Terrain stroke failed: %1").arg(error.what()));
    }
    gpu_dirty_=true;
    update();
}
Vector3 QtEditorViewport::groundAt(QPoint p) const {
    auto ray=camera_.screen_ray(float(p.x()),float(p.y()),
                                float(width()),float(height()));
    if(std::abs(ray.direction.y)>1.e-5f) {
        float t=-ray.origin.y/ray.direction.y;
        if(t>0.f && t<30000.f) {
            return {std::clamp(ray.origin.x+ray.direction.x*t,-900000.f,900000.f),
                    0.f,
                    std::clamp(ray.origin.z+ray.direction.z*t,-900000.f,900000.f)};
        }
    }
    return {0.f,0.f,0.f};
}
} // namespace northstarcpp::editor

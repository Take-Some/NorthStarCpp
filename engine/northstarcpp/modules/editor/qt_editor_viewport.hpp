// Native engine.render is the default Windows authoring view.
// Qt CPU proxies remain explicit diagnostics or a provider fallback.
#pragma once
#include "editor_camera.hpp"
#include "qt_editor_gizmo.hpp"
#include "viewport_frame_profile.hpp"
#include <northstarcpp/scene.hpp>
#include <northstarcpp/world_foundation.hpp>
#include <array>
#include <functional>
#include <QPoint>
#include <QPixmap>
#include <northstarcpp/frame_clock.hpp>
#include <QSet>
#include <QString>
#include <QVector3D>
#include <QWidget>
#include <filesystem>
#include <memory>
#include <optional>
#include <cstdint>
class QDragEnterEvent;
class QDropEvent;
class QDragMoveEvent;
class QDragLeaveEvent;
class QLabel;
class QMouseEvent;
class QWheelEvent;
class QKeyEvent;
class QFocusEvent;
class QTabletEvent;
class QTimer;
class QEvent;
class QResizeEvent;
namespace northstarcpp::editor {
class QtEditorViewport final : public QWidget {
    Q_OBJECT
public:
    explicit QtEditorViewport(QWidget* parent=nullptr);
    ~QtEditorViewport() override;
    void setAssetSources(std::filesystem::path projectRoot,std::filesystem::path scene={});
    void reloadSceneSky();
    std::size_t queueCompiledShader(QString const& absolutePath,QByteArray const& spirv);
    bool gpuActive() const noexcept;
    QString gpuError() const {return gpu_error_;}
    bool renderGpuNow();
    // Capture actual GPU viewport HWND pixels, never fabricated scene art.
    QPixmap captureRenderedFrame();
    // Returns last native GPU frame's host-side submission summary.
    QString gpuAssetSummary() const;
    ViewportFrameQuantiles cpuSubmissionQuantiles() const {
        return host_frame_profile_.summarize();
    }
    void setScene(Scene const* value);
    void setSelected(int index);
    // Live terrain authoring: one source of height, including pending brush edits.
    // Callbacks belong to the active Terrain Studio, not to a second scene model.
    void setTerrainBrush(std::function<double(double,double)> heightSampler,
                         std::function<void(double,double)> applyStroke,
                         double radiusMeters=8.0,
                         std::function<void()> onStrokeBegin={},
                         std::function<void()> onStrokeEnd={},
                         double falloffFraction=1.0,
                         std::function<void(double)> onTabletPressure={},
                         std::function<void(bool)> onSubtract={});
    void clearTerrainBrush() noexcept;
    void setTerrainRegionOutline(std::optional<std::array<Vector3,4>> corners,
                                 bool regionMode);
    // Render the SAME authored terrain meshes as Player via Viewport::draw.
    void setTerrainPreview(world::TerrainConfig config,
                           std::shared_ptr<const world::TerrainEditDocument> edits,
                           std::string materialReference);
    void clearTerrainPreview() noexcept;
    std::optional<double> terrainPreviewHeightAt(double x,double z) const;
    void frameLandscape(world::TerrainConfig const& config);
    // Transient authoring-only placement outline, never persisted to Scene.
    void setLandscapePlacementPreview(Vector3 center,float yawDegrees,
                                      double sizeX,double sizeZ,
                                      std::function<void(Vector3)> onPlace);
    void clearLandscapePlacementPreview() noexcept;
    bool terrainBrushActive() const noexcept {return bool(terrain_stamp_);}
    std::optional<Vector3> terrainSurfaceAt(QPoint point) const;
    void setGizmoMode(int index);
    void setGizmoLocal(bool enabled);
    int hoveredGizmoAxis() const noexcept {return hovered_axis_;}
    GizmoScreenGeometry gizmoGeometry() const;
    int selected() const noexcept {return selected_;}
    void frameSelected();
    void frameAll();
    // EngineGpu uses the same YDD/YDR+YMAT/YTD material path as Player.
    // Shaded/Wireframe remain explicit low-cost proxy diagnostics.
    enum class DrawMode:int {
        Shaded=0, Wireframe=1, ShadedWireframe=2, EngineGpu=3
    };
    void setDrawMode(DrawMode mode);
    DrawMode drawMode() const noexcept {return draw_mode_;}
    // Disable editor gizmo/picking for immutable GPU mesh instancing in previews.
    void setAssetPreviewMode(bool enabled) {
        asset_preview_mode_=enabled;
        gpu_dirty_=true;update();
    }
    void setShowGrid(bool enabled);
    void setShowCollisions(bool enabled);
    bool showCollisions() const noexcept {return show_collisions_;}
    void setCollisionHullPreview(int index) { collision_hull_preview_=index;update(); }
    int collisionHullPreview() const noexcept {return collision_hull_preview_;}
    bool showGrid() const noexcept {return show_grid_;}
    void setFlySpeed(float metersPerSecond);
    float flySpeed() const noexcept {return fly_speed_;}
    editor_tools::EditorCamera const& camera() const noexcept {return camera_;}
    void setCameraPose(CameraPose pose);
    // Preview Studio orbit; opt-in and isolated from the scene fly-camera.
    void setOrbitMode(bool enabled,Vector3 target={0.f,1.f,0.f},
                      float distance=4.2f);
    void setOrbitAngles(float yaw,float pitch);
    bool orbitMode() const noexcept {return orbit_mode_;}
    float orbitDistance() const noexcept {return orbit_distance_;}
    void advanceFly(float elapsedSeconds);
signals:
    void terrainBrushMissed(QString reason);
    void flySpeedChanged(float metersPerSecond);
    void selectionChanged(int index);
    void assetDropped(QString path, QVector3D position,int targetActor);
    void placeableDropped(QString typeId,QVector3D position);
    void gizmoDelta(int mode,int axis,float delta);
    void gizmoModeRequested(int mode);
    void gizmoDragStarted();
    void gizmoDragFinished();
    void gpuUnavailable(QString error);
    void shaderReloadResult(QString result);
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    bool event(QEvent*) override;
    bool eventFilter(QObject*,QEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void tabletEvent(QTabletEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void keyReleaseEvent(QKeyEvent*) override;
    void focusOutEvent(QFocusEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dragMoveEvent(QDragMoveEvent*) override;
    void dragLeaveEvent(QDragLeaveEvent*) override;
    void dropEvent(QDropEvent*) override;
private:
    Scene const* scene_{};
    std::optional<Scene> visual_preview_scene_; // never changes the authored Scene
    QString visual_prefab_warning_;
    void refreshVisualPrefabPreview();
    editor_tools::EditorCamera camera_;
    int selected_=-1, gizmo_=0, drag_axis_=-1, hovered_axis_=-1;
    bool gizmo_local_=false;
    GizmoHit drag_handle_{};
    float drag_world_length_=0.f;
    bool rotating_=false;
    bool orbit_mode_=false;
    float orbit_distance_=4.2f;
    Vector3 orbit_target_{0.f,1.f,0.f};
    bool panning_=false;
    bool show_grid_=true;
    bool asset_preview_mode_=false;
    bool show_collisions_=false;
    int collision_hull_preview_=-1;
    DrawMode draw_mode_=DrawMode::Shaded; // activated after Qt window show
    float fly_speed_=12.f;
    QSet<int> held_keys_;
    northstarcpp::timing::FrameClock fly_clock_;
    QTimer* fly_timer_{};
    QTimer* gpu_timer_{};
    QLabel* dropCue_{};
    QLabel* dropGhost_{}; // transient placement marker; never authored as an actor
    QWidget* gpu_surface_{};
    struct GpuState;
    std::unique_ptr<GpuState> gpu_;
    std::optional<std::uint64_t> pending_gpu_pick_;
    std::filesystem::path asset_root_,sky_scene_;
    bool gpu_dirty_=true;
    QString gpu_error_;
    ViewportFrameProfile host_frame_profile_;
    void updateOrbitCamera();
    void ensureGpu();
    void drawGpu();
    QPoint previous_;
    void stampTerrain(QPoint point,Qt::KeyboardModifiers modifiers);
    std::function<double(double,double)> terrain_height_sampler_;
    std::function<void(double,double)> terrain_stamp_;
    std::function<void()> terrain_begin_,terrain_end_;
    std::function<void(double)> terrain_pen_pressure_;
    std::function<void(bool)> terrain_subtract_;
    bool terrain_stroke_dragging_=false;
    double terrain_brush_radius_=8.0;
    double terrain_brush_falloff_=1.0;
    std::optional<Vector3> terrain_brush_cursor_;
    std::optional<std::array<Vector3,4>> terrain_region_outline_;
    bool terrain_region_mode_=false;
    QPoint terrain_last_stamp_{-10000,-10000};
    std::unique_ptr<world::TerrainStreamer> terrain_preview_streamer_;
    std::optional<world::TerrainConfig> terrain_preview_config_;
    std::shared_ptr<const world::TerrainEditDocument> terrain_preview_edits_;
    std::map<world::ChunkKey,world::TerrainChunk> terrain_preview_chunks_;
    std::string terrain_preview_material_;
    struct LandscapePlacement {
        Vector3 center{};
        float yaw_degrees=0.f;
        double size_x=0.,size_z=0.;
        std::function<void(Vector3)> on_place;
    };
    std::optional<LandscapePlacement> landscape_placement_;
    std::array<Vector3,4> landscapeCorners() const;
    void appendLandscapePreview(Scene& scene) const;
    void appendTerrainBrushOutline(Scene& scene) const;

    QPointF projected(Vector3 p) const;
    Vector3 groundAt(QPoint pos) const;
};
}

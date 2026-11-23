// NorthStar Terrain Authoring v1: persistent, world-space, provider-neutral edits.
// CPU data is immutable once handed to an async terrain streamer.
#pragma once
#include <northstarcpp/world_foundation.hpp>
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace northstarcpp::world {
enum class TerrainBrushMode : std::uint8_t {
    Raise, Lower, Flatten, Smooth, Noise, Paint, FoliageScatter, FoliageErase,
    Erosion, HydraulicErosion, Ramp, Erase, PaintSmooth, PaintFlatten, PaintNoise, Visibility, Retopologize
};
enum class TerrainBrushFalloff : std::uint8_t {
    Smooth, Linear, Spherical, Tip
};
enum class TerrainBrushShape : std::uint8_t {
    Circle, Alpha, Pattern
};
enum class TerrainNoiseMode : std::uint8_t { Both, Add, Subtract };
struct TerrainBrushMask {
    std::uint32_t width=0,height=0;
    std::vector<std::uint8_t> grayscale;
};
struct TerrainBrush {
    TerrainBrushMode mode=TerrainBrushMode::Raise;
    double x=0, z=0, radius_m=4, strength=1, target_height_m=0;
    std::uint32_t layer=0, seed=1, count=8;
    double falloff_fraction=1.0; 
    TerrainBrushFalloff falloff=TerrainBrushFalloff::Smooth;
    TerrainBrushShape shape=TerrainBrushShape::Circle;
    double pressure=1.0;
    bool clamp_height=true;
    double min_height_m=-10000.0,max_height_m=10000.0;
    std::shared_ptr<const TerrainBrushMask> alpha_mask{};
    double alpha_angle_degrees=0.0;
    double pattern_tile_m=16.0;
    std::uint32_t smooth_kernel=1;
    bool flatten_raise_only=false,flatten_lower_only=false;
    double end_x=0,end_z=0;
    bool subtract=false;
    bool clay=false;
    TerrainNoiseMode noise_mode=TerrainNoiseMode::Both;
    double noise_scale_m=16.0;
    std::uint32_t erosion_iterations=8;
    double erosion_talus=.05;
    double hydraulic_rain_m=.20;
    double hydraulic_capacity=1.;
    double hydraulic_evaporation=.28;
};
struct TerrainDirtyRegion {
    double min_x=0.,min_z=0.,max_x=0.,max_z=0.;
    bool all=false,heights=false,weights=false,foliage=false,topology=false;
    bool geometry() const noexcept {return heights||weights;}
};
struct TerrainSplinePoint {
    double x=0.,z=0.,height=0.;
};
struct TerrainSpline {
    double half_width_m=4.,falloff_m=4.;
    std::vector<TerrainSplinePoint> points;
};
struct TerrainEditLayer {
    std::string name;
    double opacity=1.;
    bool visible=true;
    bool locked=false;
};
struct TerrainHeightRegion {
    double min_x=0.,min_z=0.,spacing_m=0.;
    std::uint32_t width=0,height=0;
    std::vector<std::optional<double>> heights;
};
struct TerrainFoliageInstance {
    std::uint64_t id=0;
    std::uint32_t species=0;
    double x=0, z=0;
    float yaw=0, scale=1;
};
// Sparse edit grid uses GLOBAL integer sample keys. Adjacent chunks and all
// visual LODs query the same bilinearly interpolated height delta/masks.
class TerrainEditDocument {
public:
    explicit TerrainEditDocument(TerrainConfig config={});
    TerrainConfig const& config() const noexcept {return config_;}
    std::uint64_t revision() const noexcept {return revision_;}
    std::size_t modified_heights() const noexcept {return height_deltas_.size();}
    std::size_t modified_weights() const noexcept {return splat_weights_.size();}
    std::vector<TerrainFoliageInstance> const& foliage() const noexcept {return foliage_;}
    // Sparse disabled tile set. All cells exist by default, including legacy XML.
    // Upgrade legacy edit XML to the selected Scene V3 finite grid.
    void reconcile_layout(TerrainConfig const& authoritative);
    bool component_enabled(ChunkKey key) const noexcept;
    void set_component_enabled(ChunkKey key,bool enabled);
    std::size_t disabled_components() const noexcept {return disabled_components_.size();}
    std::array<std::string,4> const& materials() const noexcept {return materials_;}
    void set_material(std::uint32_t layer,std::string reference);
    std::array<std::string,4> const& foliage_species() const noexcept {return foliage_species_;}
    void set_foliage_species(std::uint32_t species,std::string prefab_reference);
    // A stroke is atomic: invalid input cannot partially mutate the asset.
    // The callback must return UNEDITED height and may use TerrainProvider(cfg).
    void apply(TerrainBrush brush,
               std::function<double(double,double)> const& base_height);
    std::size_t edit_layer_count() const noexcept {return layers_.size();}
    std::size_t active_edit_layer() const noexcept {return active_layer_;}
    TerrainEditLayer const& edit_layer(std::size_t index) const;
    void select_edit_layer(std::size_t index);
    void add_edit_layer(std::string name);
    void update_edit_layer(std::size_t index,TerrainEditLayer options);
    void move_edit_layer(std::size_t from,std::size_t to);
    void remove_edit_layer(std::size_t index);
    TerrainSpline const* edit_layer_spline(std::size_t index) const;
    void edit_spline(std::string name,std::optional<std::size_t> index,TerrainSpline spline,
        std::function<double(double,double)> const& base);
    bool visibility_hole(double local_x,double local_z) const;
    bool has_visibility_holes(double min_x,double min_z,double width) const;
    std::array<double,2> vertex_offset(double local_x,double local_z) const;
    bool has_vertex_offsets(double min_x,double min_z,double width) const;
    double height_delta(double world_x,double world_z) const;
    std::array<float,4> weights(double world_x,double world_z) const;
    TerrainDirtyRegion changed_from(TerrainEditDocument const& previous) const;
    // Raw unsigned 16-bit heightmaps: (components*quads+1)^2 samples,
    // row-major X fastest, Z increases per row. Heights in local meters.
    void import_heightmap_r16(std::vector<std::uint16_t> const& samples,
                              double min_m,double max_m,
                              std::function<double(double,double)> const& base);
    std::vector<std::uint16_t> export_heightmap_r16(
                              double min_m,double max_m,
                              std::function<double(double,double)> const& base) const;
    // Capture and stamp a grid-aligned rectangle of absolute local heights.
    // Samples belonging only to disabled components are left empty.
    TerrainHeightRegion copy_height_region(double x1,double z1,double x2,double z2,
        std::function<double(double,double)> const& base) const;
    void paste_height_region(TerrainHeightRegion const& region,double min_x,double min_z,
        std::function<double(double,double)> const& base);
    void save(std::filesystem::path const& file) const;
    static TerrainEditDocument load(std::filesystem::path const& file);
private:
    using Key=std::pair<std::int32_t,std::int32_t>;
    TerrainConfig config_;
    using Heights=std::map<Key,double>;
    using Weights=std::map<Key,std::array<float,4>>;
    using Visibility=std::map<Key,bool>;
    using VertexOffsets=std::map<Key,std::array<double,2>>;
    struct LayerData {
        TerrainEditLayer options;
        Heights heights;
        Weights weights;
        Visibility visibility;
        std::optional<TerrainSpline> spline;
        VertexOffsets offsets;
    };
    Heights height_deltas_;
    Weights splat_weights_;
    Visibility visibility_;
    VertexOffsets offsets_;
    std::vector<LayerData> layers_;
    std::size_t active_layer_=0;
    void verify_active_layer() const;
    void refresh_composite(std::vector<LayerData> candidate);
    void commit_samples(Heights heights,Weights weights);
    void commit_visibility(Visibility visibility);
    void apply_visibility(TerrainBrush const& brush);
    void apply_retopology(TerrainBrush const& brush,
        std::function<double(double,double)> const& base);
    void apply_erosion(TerrainBrush const& brush,
        std::function<double(double,double)> const& base);
    std::vector<TerrainFoliageInstance> foliage_;
    std::set<ChunkKey> disabled_components_;
    std::array<std::string,4> materials_{};
    std::array<std::string,4> foliage_species_{};
    std::uint64_t revision_=0;
    double step() const noexcept;
    static Key cell(double x,double z,double spacing);
    bool contains_local(double x,double z) const noexcept;
    static void validate_coordinate(double x,double z);
    static std::array<float,4> normalize(std::array<float,4> v);
};
} // namespace northstarcpp::world

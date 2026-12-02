#pragma once
// NorthStarCpp
// Author: Kayla Verner
// Updated: 2026

#include <northstarcpp/geometry.hpp>
#include <northstarcpp/core/math_standalone.h>
#include <northstarcpp/render_plugin.h>
#include <northstarcpp/render_editor_grid_api.h>
#include "../shared/editor/editor_grid_constants.hpp"
#include "../shared/editor/editor_grid_hlsl.hpp"
#include <ui_quad.h>
#include <northstarcpp/render_triangles_api.h>
#include <northstarcpp/render_surfaces_api.h>
#include <northstarcpp/render_materials_api.h>
#include <northstarcpp/render_skinning_api.h>
#include <northstarcpp/render_deformation_api.h>
#include <northstarcpp/render_lights_api.h>
#include "../shared/materials/material_hlsl.hpp"
#include "../shared/materials/material_variants.hpp"
#include <northstarcpp/render_character_api.h>
#include <northstarcpp/scene.hpp>
#include "module_provider.hpp"
#include "shader_compiler.hpp"
#include "renderer_geometry.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <d3d11.h>
#include <wrl/client.h>
#include <d3dcompiler.h>
#include <dxgi1_2.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <cstddef>
#include <memory>
#include <cstdio>
#include <stdexcept>
#include <vector>
#include <unordered_set>
#include <unordered_map>
#include <future>
#include <chrono>
#include <cstdint>
#include <limits>


namespace northstarcpp::render::d3d11::detail {
using namespace northstarcpp::module_provider;
using northstarcpp::render::d3d11::geometry::Vertex;
using northstarcpp::render::d3d11::geometry::add_cube;
using northstarcpp::shaders::authored_material_shader;
using northstarcpp::render::d3d11::shader_compiler::compile;
using northstarcpp::render::d3d11::shader_compiler::compile_sky;
using northstarcpp::render::d3d11::shader_compiler::compile_character;
using northstarcpp::render::d3d11::shader_compiler::compile_authored_material;

template <typename T>
class Com {
public:
    ~Com() { reset(); }
    Com() = default;
    Com(Com const&) = delete;
    Com& operator=(Com const&) = delete;
    T* operator->() const { return pointer; }
    T* get() const { return pointer; }
    T** put() { reset(); return &pointer; }
    void reset()
    {
        if (pointer)
            pointer->Release();
        pointer = nullptr;
    }
    void swap(Com& other) noexcept
    {
        std::swap(pointer,other.pointer);
    }

private:
    T* pointer = nullptr;
};

inline void check(HRESULT result, char const* action)
{
    if (FAILED(result)) {
        char code[20]{};
        std::snprintf(code, sizeof(code), " (0x%08lx)", static_cast<unsigned long>(result));
        throw std::runtime_error(std::string(action) + code);
    }
}



struct SkyVertex {
    float x, y, z, u, v;
};
struct MaterialParams {
    float base_color[4];
    float factors[4]; // roughness, metallic, unlit, padding
    std::uint32_t present[4]; // bitmask, padding
};
static_assert(sizeof(MaterialParams)==48);
struct CachedTexture {
    Com<ID3D11Texture2D> gpu;
    Com<ID3D11ShaderResourceView> view;
};
struct MaterialPixelVariant {
    Com<ID3D11PixelShader> shader;
};
struct MaterialDraw {
    std::shared_ptr<MaterialPixelVariant> shader_variant;
    std::string variant_key;
    unsigned blend_mode=0;
    std::uint32_t first=0,count=0;
    MaterialParams params{};
    std::array<std::shared_ptr<CachedTexture>,5> maps{};
};
struct SkinnedMaterialDraw {
    MaterialDraw material;
    std::vector<float> palette; // Row-major float4x4 per joint.
};
static_assert(sizeof(NorthStarSkinMaterialVertex)==80,
              "Native skinning vertex layout changed");


static_assert(sizeof(SkyVertex) == sizeof(NorthStarSkyVertex));

constexpr unsigned grid_vertices = 84;
// Dynamic GPU buffer grows with visible geometry, bounded by the D3D11
// ByteWidth representation, never the number of authored scene objects.
constexpr std::size_t max_vertex_capacity =
    std::numeric_limits<UINT>::max()/sizeof(Vertex);
constexpr unsigned min_vertex_capacity = 4096;

struct CharacterBatch {
    UINT start = 0, count = 0;
    float cutoff[4]{};
    Com<ID3D11ShaderResourceView> texture;
};

struct RendererState {
    HWND window;
    unsigned width = 0, height = 0;
    Com<ID3D11Device> device;
    Com<ID3D11DeviceContext> context;
    Com<IDXGISwapChain1> swap_chain;
    Com<ID3D11RenderTargetView> render_target;
    Com<ID3D11DepthStencilView> depth;
    Com<ID3D11VertexShader> vertex_shader;
    Com<ID3D11PixelShader> pixel_shader;
    Com<ID3D11InputLayout> layout;
    Com<ID3D11VertexShader> character_vs;
    Com<ID3D11PixelShader> character_ps;
    Com<ID3D11InputLayout> character_layout;
    Com<ID3D11Buffer> character_material, character_vertices, character_indices;
    std::vector<CharacterBatch> character_parts;
    std::uint32_t character_vertex_count = 0;
    bool character_visible = false;
    Com<ID3D11VertexShader> authored_vs;
    Com<ID3D11VertexShader> skinned_vs;
    Com<ID3D11InputLayout> skinned_layout;
    Com<ID3D11Buffer> skinned_palette_buffer, skinned_vertex_buffer;
    std::size_t skinned_vertex_capacity=0;
    std::vector<NorthStarSkinMaterialVertex> skinned_vertices;
    bool skinned_vertices_dirty=true;
    std::vector<SkinnedMaterialDraw> skinned_draws;
    struct ResidentMesh {
        uint32_t vertices=0,joints=0,groups=0;
        uint64_t last=0;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> input,uv,color_srv,topology[7];
        Microsoft::WRL::ComPtr<ID3D11Buffer> indices;
        std::vector<NorthStarDeformRange> colors;
        std::vector<MaterialDraw> materials;
    };
    struct ResidentPose {
        uint64_t mesh_key=0,last=UINT64_MAX;
        uint64_t rendered=UINT64_MAX;
        bool previous_valid=false;
        std::array<float,16> world{},previous_world{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> palette,skin,final,anchors,points,previous;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> palette_srv,skin_srv,final_srv,previous_srv;
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> skin_uav,final_uav,anchors_uav,points_uav,previous_uav;
    };
    uint64_t resident_frame=0;
    std::unordered_map<uint64_t,std::unique_ptr<ResidentMesh>> resident_meshes;
    std::unordered_map<uint64_t,std::unique_ptr<ResidentPose>> resident_poses;
    std::vector<uint64_t> resident_active;
    NorthStarDeformStats resident_stats{};
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> resident_skin,resident_anchor,resident_project,resident_fused,resident_finish;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> resident_vs;
    Microsoft::WRL::ComPtr<ID3D11Buffer> resident_settings,resident_world;
    void resident_init();
    void resident_begin();
    bool resident_has(uint64_t) const;
    void resident_register(NorthStarDeformMesh const&);
    void resident_register_skin(NorthStarResidentSkinMesh const&);
    void resident_submit(NorthStarDeformPose const&);
    void resident_readback(uint64_t,NorthStarMaterialVertex*,uint32_t,bool previous=false);
    void draw_resident_characters();
    void draw_resident_wetness(float eye_x,float eye_y,float eye_z);
    // Immutable scene snapshots for the experimental refractive eye pass.
    Microsoft::WRL::ComPtr<ID3D11Texture2D> eye_color_copy,eye_depth_copy;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> eye_color_srv,eye_depth_srv;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> eye_optics_ps;
    unsigned eye_copy_width=0,eye_copy_height=0;
    void snapshot_eye_scene();
    bool resident_capture_requested=false;
    uint32_t resident_capture_w=0,resident_capture_h=0;
    std::vector<uint8_t> resident_capture_pixels;
    void capture_frame();


    Com<ID3D11PixelShader> authored_ps;
    Com<ID3D11InputLayout> authored_layout;
    Com<ID3D11BlendState> material_alpha_blend,material_additive_blend,material_modulate_blend;
    Com<ID3D11DepthStencilState> material_transparent_depth;
    Com<ID3D11Buffer> authored_material,authored_camera,material_gpu_vertices;
    Com<ID3D11Buffer> dynamic_light_buffer;
    std::vector<NorthStarRenderLight> dynamic_lights;
    bool dynamic_lights_dirty=true;
    std::unordered_map<std::string,std::shared_ptr<MaterialPixelVariant>>
        material_shader_cache;
    std::unordered_map<std::string,std::future<std::vector<std::uint8_t>>>
        material_shader_pending;
    std::unordered_set<std::string> material_shader_failed;
    std::unordered_set<std::string> material_shader_retry;
    std::size_t material_gpu_capacity=0;
    std::vector<NorthStarMaterialVertex> material_cpu_vertices;
    std::vector<MaterialDraw> material_draws;
    std::unordered_map<std::uint64_t,std::shared_ptr<CachedTexture>> material_texture_cache;
    std::uint64_t material_texture_cache_bytes=0;
    std::uint64_t material_texture_cache_budget=512ull*1024ull*1024ull;
    Com<ID3D11Buffer> vertex_buffer;
    unsigned vertex_buffer_capacity=0;
    unsigned underutilized_frames=0;
    unsigned vertex_buffer_reallocations=0;
    Com<ID3D11Buffer> camera;
    // Optional fullscreen editor overlay, never part of gameplay frames.
    NorthStarRenderEditorGridSettings editor_grid{};
    Com<ID3D11VertexShader> grid_vs;
    Com<ID3D11PixelShader> grid_ps,grid_temporal_ps,grid_composite_ps;
    Com<ID3D11Buffer> grid_constants,grid_previous_buffer;
    Com<ID3D11SamplerState> grid_sampler;
    std::array<Com<ID3D11Texture2D>,2> grid_history_textures;
    std::array<Com<ID3D11RenderTargetView>,2> grid_history_rtvs;
    std::array<Com<ID3D11ShaderResourceView>,2> grid_history_srvs;
    northstarcpp::render::EditorGridConstants grid_previous_values{};
    bool grid_history_valid=false;
    unsigned grid_history_index=0,grid_frame_index=0;
    Com<ID3D11BlendState> grid_blend;
    Com<ID3D11DepthStencilState> grid_no_depth;
    Com<ID3D11RasterizerState> rasterizer;
    Com<ID3D11VertexShader> sky_vertex_shader;
    Com<ID3D11PixelShader> sky_pixel_shader;
    Com<ID3D11InputLayout> sky_layout;
    Com<ID3D11SamplerState> sky_sampler;
    Com<ID3D11DepthStencilState> sky_no_depth;
    Com<ID3D11Buffer> sky_tint, sky_vertex_buffer, sky_index_buffer;
    Com<ID3D11Texture2D> sky_texture;
    Com<ID3D11ShaderResourceView> sky_view;
    unsigned sky_index_count = 0;
    std::uint64_t sky_gpu_bytes=0;
    std::vector<Vertex> vertices;
    std::vector<Vertex> mesh_triangles;
    struct PickCube {
        northstarcpp::math::float4x4 transform;
        std::uint32_t id_color=0;
    };
    std::vector<PickCube> pick_cubes;
    std::vector<Vertex> pick_cube_vertices;
    std::array<Com<ID3D11Texture2D>,9> surface_textures;
    std::array<Com<ID3D11ShaderResourceView>,9> surface_views;
    std::vector<std::uint32_t> surface_ids;
    explicit RendererState(HWND target, bool software);
    HRESULT create_device(D3D_DRIVER_TYPE driver);
    void resize(unsigned new_width, unsigned new_height);
    void verify_frame(std::uint32_t mode);
    void set_editor_grid(NorthStarRenderEditorGridSettings const* value);
    void draw_editor_grid(NorthStarRenderFrame const& frame);
    void draw_fps_overlay(NorthStarRenderFrame const& frame);
    void set_sky(NorthStarSky const* source);
    NorthStarRenderMemoryStats memory_stats() const;
    void draw_sky(northstarcpp::math::float3 const& direction,
                  northstarcpp::math::float3 const& up,
                  northstarcpp::math::float4x4 const& projection);
    void ensure_vertex_capacity(std::size_t required);
    void set_character(NorthStarCharacterPart const* parts, std::uint32_t count);
    void set_character_pose(NorthStarCharacterVertex const* data, std::uint32_t count);
    void draw_character();
    std::shared_ptr<CachedTexture> upload_material_texture(
        NorthStarMaterialTexture const& image,bool is_srgb);
    void set_dynamic_lights(const NorthStarRenderLight* lights,
                            std::uint32_t count);
    void upload_dynamic_lights();
    void set_material_batches(NorthStarMaterialBatch const* batches,std::uint32_t count);
    void set_material_batches_v2(NorthStarMaterialBatchV2 const* batches,
                                 std::uint32_t count);
    std::shared_ptr<MaterialPixelVariant> material_shader_variant(
        std::string const& prefix);
    void resolve_material_shader_variants();
    void set_skinned_material_batches(
        NorthStarSkinnedMaterialBatch const* batches,std::uint32_t count);
    void draw_skinned_materials();
    void draw_authored_materials();
    void set_triangles(NorthStarRenderTriangleVertex const* src,std::uint32_t count);
    void set_surface_texture(NorthStarSurfaceTexture const& image);
    void set_cube_surfaces(std::uint32_t const* ids,std::uint32_t count);
    void draw(NorthStarRenderFrame const& frame);
    // GPU ID pass for visible primitive cubes, excluding editor gizmos and meshes.
    int pick_cube(std::uint32_t x,std::uint32_t y);
};
}

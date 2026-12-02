#pragma once
// NorthStarCpp Vulkan Win32 backend, private to engine.render provider.
// Stable C ABI 5; Vulkan objects do not escape the module boundary.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include <windows.h>
#include <vulkan/vulkan.h>
#include <northstarcpp/render_plugin.h>
#include <northstarcpp/render_postfx_api.h>
#include <northstarcpp/render_preview_api.h>
#include "../shared/postfx/postfx_look.hpp"
#include <northstarcpp/render_ui_api.h>
#include <northstarcpp/render_triangles_api.h>
#include <northstarcpp/render_materials_api.h>
#include <northstarcpp/render_rigid_instances_api.h>
#include <northstarcpp/render_foliage_api.h>
#include "../shared/weather/foliage_contact_trail.hpp"
#include <cstddef>
#include "../shared/materials/translucent_triangle_order.hpp"
#include <northstarcpp/render_skinning_api.h>
#include <northstarcpp/render_deformation_api.h>
#include <northstarcpp/render_surfaces_api.h>
#include <northstarcpp/render_lights_api.h>
#include <northstarcpp/render_timing_api.h>
#include <northstarcpp/render_material_timing_api.h>
#include "../shared/diagnostics/material_timing_identity.hpp"
#include <northstarcpp/render_sky_api.h>
#include "../shared/sky/sky_layers_gpu.hpp"
#include "../shared/shadows/shadow_pcss_settings.hpp"
#include <northstarcpp/render_device_api.h>
#include <northstarcpp/render_pick_api.h>
#include <northstarcpp/render_shader_reload_api.h>
#include "../shared/graph/render_graph.hpp"
#include "../shared/occlusion/hiz_pyramid_plan.hpp"
#include "../shared/occlusion/hiz_candidates.hpp"
#include "renderer_frame_projection.hpp"
#include <optional>
#include "renderer_frame_diagnostics.hpp"
#include "../shared/deferred/gbuffer_semantics.hpp"
#include "../shared/temporal/temporal_history.hpp"
#include "../shared/temporal/temporal_instance_history.hpp"
#include "../shared/lighting/tiled_light_cache.hpp"
#include "../shared/graph/render_graph_vulkan_executor.hpp"
#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <future>
#include <filesystem>
#include <chrono>
#include <mutex>
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>

namespace northstarcpp::render::vulkan {
struct ColoredVertex {
    float clip[4];
    float color[4];
    float world[3];
    float surface=0.f;
};
struct MaterialClipVertex {
    float clip[4];
    float uv[2];
    float normal[3];
    float tint[4];
    float params[4];
    float world[3];
};
struct MaterialSource {
    std::vector<NorthStarMaterialVertex> vertices;
    std::uint64_t vertex_revision=0;
    std::array<float,4> tint{};
    std::array<std::vector<std::uint8_t>,5> textures;
    // Private equality proof for immutable retained bytes, never host pointer identity.
    std::array<std::uint64_t,5> texture_content_ids{};
    std::array<std::uint32_t,5> widths{},heights{};
    float roughness=1.f,metallic=0.f;
    std::uint32_t unlit=0,shading_model=0;
    bool rigid_foliage_wind=false;
    bool rigid_interactive_grass=false;
    bool sky_cloud_fields=false; // Packed cloud/flow data is linear UNORM.
    std::uint32_t blend_mode=0;
    float alpha_cutoff=0.5f;
    std::string variant_prefix;
};
struct SkinSource {
    MaterialSource material;
    std::vector<NorthStarSkinMaterialVertex> vertices;
    std::vector<float> palette; // Packed native row-major matrices.
};
struct SkinDraw {
    std::uint32_t palette_offset=0; // float index in the packed palette buffer
    std::uint32_t first=0,count=0;
    VkPipeline pipeline=VK_NULL_HANDLE;
    VkPipeline gbuffer_pipeline=VK_NULL_HANDLE;
    VkDescriptorSet textures=VK_NULL_HANDLE;
};
struct SkinComputePush {
    float camera[4]{};
    float angles[4]{};
    float projection[4]{};
    float tint[4]{};
    float params[4]{};
    std::uint32_t offsets[4]{};
};
static_assert(sizeof(MaterialClipVertex)==80);
static_assert(sizeof(NorthStarSkinMaterialVertex)==80);
static_assert(sizeof(SkinComputePush)==96);
struct MaterialTextureGpu {
    VkImage image=VK_NULL_HANDLE;
    VkDeviceMemory memory=VK_NULL_HANDLE;
    VkImageView view=VK_NULL_HANDLE;
    std::uint32_t width=0,height=0;
    VkFormat format=VK_FORMAT_UNDEFINED;
    std::uint32_t mip_policy=0; // 0: ordinary GPU mips, 1: masked alpha coverage
    float mip_alpha_reference=0.f; // Requested policy, including a logged fallback
    std::vector<std::uint8_t> source_bytes; // guards against hash collisions
};
struct RigidBuffer {
    VkBuffer handle=VK_NULL_HANDLE;
    VkDeviceMemory memory=VK_NULL_HANDLE;
};
struct RigidMeshGpu {
    RigidBuffer geometry;
    RigidBuffer staging;
    VkDeviceSize vertex_bytes=0;
    std::uint32_t index_count=0;
    float origin_radius=0.f; // Conservative immutable mesh sphere for contact rejection.
};
struct RigidDraw {
    std::uint64_t mesh_key=0;
    std::uint32_t material_index=0;
    std::uint32_t first_index=0,index_count=0;
    std::uint32_t first_instance=0,instance_count=0;
};
struct RigidMaterialPush {
    float eye[4]{};
    float angles[4]{};
    float projection[4]{};
    float tint[4]{};
    float params[4]{};
};
inline constexpr std::array<VkVertexInputBindingDescription,2> rigid_bindings{{
    {0,sizeof(NorthStarMaterialVertex),VK_VERTEX_INPUT_RATE_VERTEX},
    {1,28*sizeof(float),VK_VERTEX_INPUT_RATE_INSTANCE},
}};
inline constexpr std::array<VkVertexInputAttributeDescription,10> rigid_attributes{{
    {0,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(NorthStarMaterialVertex,x)},
    {1,0,VK_FORMAT_R32G32_SFLOAT,offsetof(NorthStarMaterialVertex,u)},
    {2,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(NorthStarMaterialVertex,nx)},
    {3,1,VK_FORMAT_R32G32B32A32_SFLOAT,0},
    {4,1,VK_FORMAT_R32G32B32A32_SFLOAT,4*sizeof(float)},
    {5,1,VK_FORMAT_R32G32B32A32_SFLOAT,8*sizeof(float)},
    {6,1,VK_FORMAT_R32G32B32A32_SFLOAT,12*sizeof(float)},
    {7,1,VK_FORMAT_R32G32B32A32_SFLOAT,16*sizeof(float)},
    {8,1,VK_FORMAT_R32G32B32A32_SFLOAT,20*sizeof(float)},
    {9,1,VK_FORMAT_R32G32B32A32_SFLOAT,24*sizeof(float)},
}};
struct MaterialDraw {
    std::uint32_t first=0,count=0;
    std::uint32_t source_index=0;
    VkDescriptorSet textures=VK_NULL_HANDLE;
    VkPipeline pipeline=VK_NULL_HANDLE;
    VkPipeline gbuffer_pipeline=VK_NULL_HANDLE;
    std::uint32_t blend_mode=0;
    bool is_sky=false; // GPU sky is a background, never a shadow caster.
};
static_assert(sizeof(VkDrawIndirectCommand)==16);
struct Renderer {
    explicit Renderer(HWND window, bool software);
    ~Renderer() noexcept;
    Renderer(const Renderer&)=delete;
    Renderer& operator=(const Renderer&)=delete;
    void draw(const NorthStarRenderFrame& frame);
    void set_temporal_instances(const NorthStarRenderTemporalInstance* items, std::uint32_t count) {
        temporal_instances_.stage(items,count);
    }
    int pick_cube(std::uint32_t x,std::uint32_t y);
    void set_pick_triangles(const NorthStarRenderPickVertex*,std::uint32_t);
    void set_pick_cubes(const std::uint64_t*,std::uint32_t);
    std::uint64_t pick_entity(std::uint32_t,std::uint32_t);
    bool enqueue_async_pick(NorthStarRenderPickAsyncRequest const&);
    NorthStarRenderPickAsyncResult poll_async_pick(std::uint64_t);
    void invalidate_async_pick(std::uint64_t) noexcept;
    std::vector<ColoredVertex> build_pick_vertices(std::vector<std::uint64_t>&);
    void set_triangles(const NorthStarRenderTriangleVertex* vertices,std::uint32_t count);
    void set_material_batches(const NorthStarMaterialBatch* batches,
                              std::uint32_t count);
    void set_material_batches_v2(const NorthStarMaterialBatchV2* batches,
                                 std::uint32_t count);
    void set_skinned_material_batches(
        const NorthStarSkinnedMaterialBatch* batches,std::uint32_t count);
    void upload_rigid_mesh(const NorthStarRigidMesh& mesh);
    void clear_rigid_meshes();
    void release_rigid_meshes(const std::uint64_t* keys,std::uint32_t count);
    void set_rigid_instances(const NorthStarRigidInstance* items,std::uint32_t count);
    void set_foliage_frame(const NorthStarFoliageFrame&,const NorthStarRigidFoliageMotion*,std::uint32_t);
    void rigid_stats(NorthStarRigidInstanceStats& stats) const noexcept;
    void resident_begin();
    bool resident_has(uint64_t)const;
    void resident_register(NorthStarDeformMesh const&);
    void resident_register_skin(NorthStarResidentSkinMesh const&);
    void resident_register_impl(NorthStarDeformMesh const&,NorthStarResidentSkinMesh const*,NorthStarGpuClothMesh const* cloth=nullptr);
    void resident_register_cloth(NorthStarGpuClothMesh const&);
    void resident_submit_cloth(NorthStarGpuClothPose const&);
    void resident_submit_cloth_contact(NorthStarGpuClothContactPose const&);
    void resident_submit(NorthStarDeformPose const&);
    void resident_readback(uint64_t,NorthStarMaterialVertex*,uint32_t,bool previous=false);
    NorthStarDeformStats resident_stats()const {
        auto s=resident_stats_;s.active_instances=uint32_t(resident_active_.size());s.resident_meshes=uint32_t(resident_meshes_.size());return s;
    }

    void set_world_texture(const NorthStarSurfaceTexture& texture);
    void set_cube_surfaces(const std::uint32_t* ids,std::uint32_t count);
    void set_material_references(const char* const* refs,std::uint32_t count);
    void set_film_look(NorthStarRenderPostFxSettings const& settings);
    NorthStarRenderPostFxSettings get_film_look() const noexcept {return film_look_;}
    void queue_material_stage_spirv(const char* ref,std::uint32_t stage,
        const std::uint32_t* spirv,std::uint32_t words);
    void queue_material_fragment_spirv(const char* ref,
        const std::uint32_t* spirv,std::uint32_t words);
    bool shader_reload_status(const char* ref,NorthStarShaderReloadStatus& status) const;
    void set_lights(const NorthStarRenderLight* lights,std::uint32_t count);
    void set_sky(const NorthStarSky* source);
    void set_gpu_sky_uniforms(const NorthStarGpuSkyUniforms* source,
        const NorthStarGpuCelestialUniforms* celestial=nullptr);
    void set_cloud_layers(NorthStarGpuCloudLayers const* p) {
        if(p)northstarcpp::render::validate_sky_layers(*p);
        gpu_cloud_layers_=p?*p:NorthStarGpuCloudLayers{};
    }
    // Capture requests submit an image->staging copy with the next frame.
    // read_capture() polls the already-submitted fence without waiting.
    void request_capture();
    bool read_capture(std::uint8_t* pixels,std::uint32_t capacity,
                      std::uint32_t* width,std::uint32_t* height);
    void complete_capture();
    void set_ui_hover_fx(const NorthStarRenderUiHoverFx* fx) noexcept {
        ui_hover_fx_=fx?*fx:NorthStarRenderUiHoverFx{};
    }
    void set_ui_fragment_spirv(const std::uint32_t* words,std::uint32_t count);
    void set_ui_materials(const NorthStarRenderUiMaterial* regions,std::uint32_t count);
    void set_ui_rgba(const std::uint8_t* pixels,std::uint32_t width,
                     std::uint32_t height,std::uint32_t stride);
    bool timing(NorthStarRenderTimingStats& stats);
    NorthStarResidentTimingStats resident_timing_stats();
    bool material_timing(NorthStarMaterialTimingReport& out);
    bool device_info(NorthStarRenderDeviceInfo& result) const noexcept;
    // Editor preview is an ABI capability. Keep provider-private members
    // encapsulated: external C callbacks must not access renderer fields.
    std::uint32_t available_preview_caps() const noexcept {
        std::uint32_t caps=
            NORTHSTARCPP_PREVIEW_SKYLIGHT|NORTHSTARCPP_PREVIEW_DIRECTIONAL;
        if(csm_enabled_)caps|=NORTHSTARCPP_PREVIEW_SHADOWS;
        if(hdr_enabled_||deferred_enabled_)
            caps|=NORTHSTARCPP_PREVIEW_POSTFX|NORTHSTARCPP_PREVIEW_EXPOSURE;
        if(deferred_enabled_)caps|=NORTHSTARCPP_PREVIEW_REFLECTIONS;
        return caps;
    }
    void set_preview_enabled(std::uint32_t enabled) noexcept {
        preview_enabled_=enabled;
    }
    std::uint32_t preview_enabled() const noexcept {
        return preview_enabled_;
    }
private:
    struct HotBuild;
    void shutdown() noexcept;
    void create_swapchain();
    void destroy_swapchain() noexcept;
    void create_pipeline();
    void create_pipeline_cache();
    void save_pipeline_cache() noexcept;
    VkResult create_cached_graphics_pipelines(
        std::uint32_t count,const VkGraphicsPipelineCreateInfo* infos,
        VkPipeline* result);
    void destroy_pipeline() noexcept;
    void create_vertex_buffer();
    void destroy_vertex_buffer() noexcept;
    void create_material_resources();
    void ensure_material_vertex_capacity(VkDeviceSize required_bytes);
    void destroy_material_resources() noexcept;
    RigidBuffer create_rigid_buffer(VkDeviceSize bytes,VkBufferUsageFlags usage,
                                   VkMemoryPropertyFlags memory);
    void destroy_rigid_buffer(RigidBuffer& buffer) noexcept;
    void destroy_rigid_meshes() noexcept;
    void collect_rigid_uploads() noexcept;
    void upload_rigid_transforms();
    void record_rigid_uploads(VkCommandBuffer cmd);
    void draw_rigid_materials(VkCommandBuffer cmd,bool deferred,
                              const NorthStarRenderFrame& frame);
    void draw_rigid_geometry(VkCommandBuffer cmd,const RigidDraw& draw);
    void create_material_pipeline();
    void pump_shader_reload();
    void stop_shader_reload() noexcept;
    HotBuild build_shader_override(const std::array<std::vector<std::uint32_t>,3>& code,
                                   std::uint32_t blend_mode);
    VkPipeline create_pipeline_for_material_fragment(VkShaderModule fragment,
                                                     std::uint32_t blend_mode,
                                                     bool deferred=false,
                                                     VkShaderModule vertex_override=VK_NULL_HANDLE,
                                                     bool rigid=false,
                                                     bool water_temporal=false);
    VkPipeline material_graph_pipeline(const std::string& prefix,
                                       std::uint32_t blend_mode,
                                       bool deferred=false,bool rigid=false);
    void reset_material_textures();
    void collect_material_transfers(bool device_idle=false) noexcept;
    void upload_material_textures();
    MaterialTextureGpu upload_material_texture(const MaterialSource& batch,
                                                std::uint32_t slot,
                                                bool allow_coverage=true);
    void stage_material_batches(const NorthStarMaterialBatch* batches,
                                std::uint32_t count, bool clear_graph);
    void collect_material_vertices(const FrameProjection& projection);
    void prepare_material_draws(const FrameProjection& projection, bool reuse_vertices);
    void mark_material_vertices_dirty(std::size_t first, std::size_t end);
    void append_translucent_material_draws();
    void upload_light_buffer();
    void create_skin_resources();
    void ensure_skin_buffers();
    void destroy_skin_resources() noexcept;
    void create_world_resources();
    void destroy_world_resources() noexcept;
    void create_world_pipeline();
    void upload_skin_geometry();
    void record_skin_compute(VkCommandBuffer command,
                             const NorthStarRenderFrame& frame);
    void create_readback();
    void destroy_readback() noexcept;
    void create_depth();
    void create_water_resources();
    void destroy_water_resources() noexcept;
    void ensure_water_history_resources();
    void destroy_water_history_resources() noexcept;
    bool has_water_materials() const noexcept;
    void record_water_pass(VkCommandBuffer cmd,VkImage color_image,VkImageView color_view);
    void create_deferred_resources();
    void record_ssao_pass(VkCommandBuffer command);
    void create_ssao_resource();
    void create_hiz_resources();
    void destroy_hiz_resources() noexcept;
    void record_hiz_pass(VkCommandBuffer command);
    void create_hiz_cull_resources();
    void destroy_hiz_cull_resources() noexcept;
    void prepare_hiz_cull_candidates(bool deferred, const NorthStarRenderFrame& frame,
                                     const FrameProjection& projection);
    void record_hiz_cull_pass(VkCommandBuffer command);
    void poll_hiz_cull_qa();
    void create_hdr_resources();
    void create_hdr_forward_graph();
    void destroy_hdr_resources() noexcept;
    void create_hdr_pipelines();
    void record_hdr_luminance(VkCommandBuffer cmd);
    void record_hdr_luminance_copy(VkCommandBuffer cmd);
    void collect_hdr_exposure();
    void record_hdr_velocity(VkCommandBuffer command);
    void record_hdr_bloom(VkCommandBuffer command,unsigned level);
    void record_hdr_compositor(VkCommandBuffer command,std::uint32_t image);
    void create_csm_resources();
    void destroy_csm_resources() noexcept;
    void create_csm_pipelines();
    void record_csm_pass(VkCommandBuffer command);
    void update_csm_matrices();
    void destroy_ssao_resource() noexcept;
    void destroy_deferred_resources() noexcept;
    void create_deferred_pipelines();
    void record_gbuffer(VkCommandBuffer command,const NorthStarRenderFrame& frame);
    void update_deferred_tiles(const NorthStarRenderFrame& frame);
    void record_deferred_resolve(VkCommandBuffer command,std::uint32_t image);
    void record_deferred_forward(VkCommandBuffer command,std::uint32_t image,NorthStarRenderFrame const& frame);
    void destroy_depth() noexcept;
    void record_opaque(VkCommandBuffer cmd,std::uint32_t image,
                       const NorthStarRenderFrame& frame);
    void ensure_ui_resources();
    void destroy_ui_resources() noexcept;
    void record_ui_overlay(VkCommandBuffer cmd,std::uint32_t image);
    void record_readback(VkCommandBuffer cmd,std::uint32_t image,
                         const NorthStarRenderFrame& frame,bool deferred=false);
    void validate_readback(const NorthStarRenderFrame& frame);
    std::uint32_t find_memory_type(std::uint32_t bits,
                                   VkMemoryPropertyFlags flags) const;
    void collect_vertices(const NorthStarRenderFrame& frame, const FrameProjection& projection);
    void prepare_primitive_draws(const NorthStarRenderFrame& frame, const FrameProjection& projection);
    HWND hwnd_=nullptr;
    VkInstance instance_=VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger_=VK_NULL_HANDLE;
    std::atomic<std::uint32_t> validation_errors_{0};
    VkSurfaceKHR surface_=VK_NULL_HANDLE;
    VkPhysicalDevice physical_=VK_NULL_HANDLE;
    VkDevice device_=VK_NULL_HANDLE;
    VkPipelineCache pipeline_cache_=VK_NULL_HANDLE;
    std::filesystem::path pipeline_cache_path_;
    std::mutex pipeline_cache_mutex_;
    VkQueue queue_=VK_NULL_HANDLE;
    std::uint32_t family_=0;
    VkSwapchainKHR swapchain_=VK_NULL_HANDLE;
    VkFormat format_=VK_FORMAT_UNDEFINED;
    VkFormat depth_format_=VK_FORMAT_UNDEFINED;
    VkColorSpaceKHR color_space_=VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    bool hdr_colorspace_extension_enabled_=false;
    bool hdr_metadata_extension_enabled_=false;
    bool hdr10_output_requested_=false;
    bool hdr10_output_=false;
    PFN_vkSetHdrMetadataEXT set_hdr_metadata_=nullptr;
    // Real offscreen Vulkan MRT targets. Provider-private, opt-in until
    // authored YDD/YDR and skinned material paths have deferred PSOs.
    bool deferred_enabled_=false;
    bool ssao_enabled_=false;
    bool hiz_enabled_=false; // opt-in until hardware validation is complete
    // Opt-in screen-space sun contact shadows (not a replacement for CSM).
    bool contact_shadows_enabled_=false;
    // Editor-only preview controls; pipeline layouts remain immutable.
    std::uint32_t preview_enabled_=NORTHSTARCPP_PREVIEW_ALL;
    bool csm_enabled_=false;
    northstarcpp::render::PcssSettings pcss_settings_{};
    bool hdr_enabled_=false;
    bool auto_exposure_enabled_=false;
    bool velocity_enabled_=false;
    bool velocity_debug_=false;
    bool exposure_pending_=false;
    float adapted_exposure_ev_=0.f;
    float exposure_speed_up_=1.5f;
    float exposure_speed_down_=2.5f;
    std::chrono::steady_clock::time_point exposure_last_frame_{};
    static constexpr std::uint32_t luminance_dim_=8;
    VkImage luminance_image_=VK_NULL_HANDLE;
    VkDeviceMemory luminance_memory_=VK_NULL_HANDLE;
    VkImageView luminance_view_=VK_NULL_HANDLE;
    VkBuffer luminance_readback_buffer_=VK_NULL_HANDLE;
    VkDeviceMemory luminance_readback_memory_=VK_NULL_HANDLE;
    VkDescriptorSet luminance_descriptor_set_=VK_NULL_HANDLE;
    VkPipeline luminance_pipeline_=VK_NULL_HANDLE;
    static constexpr VkFormat hdr_format_=VK_FORMAT_R16G16B16A16_SFLOAT;
    static constexpr unsigned bloom_levels_=4;
    float bloom_strength_=0.18f;
    float bloom_threshold_=1.05f;
    float bloom_soft_knee_=0.525f;
    unsigned bloom_quality_=3; // 0=off, 1=low, 2=medium, 3=high
    unsigned active_bloom_levels_=bloom_levels_;
    VkImage velocity_image_=VK_NULL_HANDLE;
    VkDeviceMemory velocity_memory_=VK_NULL_HANDLE;
    VkImageView velocity_view_=VK_NULL_HANDLE;
    VkPipeline velocity_pipeline_=VK_NULL_HANDLE;
    VkImage hdr_scene_image_=VK_NULL_HANDLE;
    VkDeviceMemory hdr_scene_memory_=VK_NULL_HANDLE;
    VkImageView hdr_scene_view_=VK_NULL_HANDLE;
    VkImage water_scene_image_=VK_NULL_HANDLE;
    VkDeviceMemory water_scene_memory_=VK_NULL_HANDLE;
    VkImageView water_scene_view_=VK_NULL_HANDLE;
    VkSampler water_scene_sampler_=VK_NULL_HANDLE;
    VkSampler water_depth_sampler_=VK_NULL_HANDLE;
    bool water_scene_initialized_=false;
    // Reflection-only ping-pong history; allocated lazily for HDR lake scenes.
    // Geometry is RGBA32F (world hit + lake height), radiance is RGBA16F.
    std::array<VkImage,2> water_history_images_{},water_history_hit_images_{};
    std::array<VkDeviceMemory,2> water_history_memories_{},water_history_hit_memories_{};
    std::array<VkImageView,2> water_history_views_{},water_history_hit_views_{};
    std::array<bool,2> water_history_initialized_{};
    unsigned water_history_write_=0;
    bool water_history_valid_=false,water_history_recorded_=false;
    bool water_history_supported_=true,water_history_usable_=false;
    std::uint64_t water_history_scene_revision_=0,water_history_frames_=0;
    northstarcpp::render::TemporalCamera water_history_camera_{};
    std::chrono::steady_clock::time_point water_history_last_frame_{};
    std::array<VkImage,bloom_levels_> bloom_images_{};
    std::array<VkDeviceMemory,bloom_levels_> bloom_memories_{};
    std::array<VkImageView,bloom_levels_> bloom_views_{};
    std::array<VkExtent2D,bloom_levels_> bloom_extents_{};
    VkSampler hdr_sampler_=VK_NULL_HANDLE;
    VkDescriptorSetLayout bloom_set_layout_=VK_NULL_HANDLE;
    VkDescriptorSetLayout composite_set_layout_=VK_NULL_HANDLE;
    VkDescriptorPool hdr_descriptor_pool_=VK_NULL_HANDLE;
    std::array<VkDescriptorSet,bloom_levels_> bloom_descriptor_sets_{};
    VkDescriptorSet composite_descriptor_set_=VK_NULL_HANDLE;
    VkPipelineLayout bloom_pipeline_layout_=VK_NULL_HANDLE;
    VkPipelineLayout composite_pipeline_layout_=VK_NULL_HANDLE;
    VkPipeline bloom_pipeline_=VK_NULL_HANDLE;
    VkPipeline composite_pipeline_=VK_NULL_HANDLE;
    bool gbuffer_v2_=false;
    bool gbuffer_normal_snorm8_=false;
    float height_fog_density_=0.f;
    NorthStarRenderPostFxSettings film_look_=northstarcpp::render::neutral_postfx();
    std::uint32_t film_frame_=0;
    std::array<VkFormat,4> gbuffer_formats_{{
        VK_FORMAT_R8G8B8A8_UNORM,
        VK_FORMAT_R16G16B16A16_SFLOAT,
        VK_FORMAT_R16G16B16A16_SFLOAT,
        VK_FORMAT_R8G8B8A8_UNORM}};
    std::array<VkImage,4> gbuffer_images_{};
    std::array<VkDeviceMemory,4> gbuffer_memories_{};
    std::array<VkImageView,4> gbuffer_views_{};
    VkSampler gbuffer_sampler_=VK_NULL_HANDLE;
    VkBuffer deferred_tile_buffer_=VK_NULL_HANDLE;
    VkDeviceMemory deferred_tile_memory_=VK_NULL_HANDLE;
    VkDeviceSize deferred_tile_bytes_=0;
    VkBuffer deferred_weather_buffer_=VK_NULL_HANDLE;
    VkDeviceMemory deferred_weather_memory_=VK_NULL_HANDLE;
    void* deferred_weather_data_=nullptr;
    std::uint32_t deferred_tile_columns_=0,deferred_tile_rows_=0;
    northstarcpp::render::TileLightCache deferred_tile_cache_;
    VkDescriptorSetLayout gbuffer_layout_=VK_NULL_HANDLE;
    VkDescriptorPool gbuffer_pool_=VK_NULL_HANDLE;
    VkDescriptorSet gbuffer_set_=VK_NULL_HANDLE;
    VkPipeline gbuffer_pipeline_=VK_NULL_HANDLE;
    VkPipeline deferred_resolve_pipeline_=VK_NULL_HANDLE;
    VkPipeline ssao_pipeline_=VK_NULL_HANDLE;
    VkImage ssao_image_=VK_NULL_HANDLE;
    VkDeviceMemory ssao_memory_=VK_NULL_HANDLE;
    VkImageView ssao_view_=VK_NULL_HANDLE;
    VkExtent2D ssao_extent_{};
    static constexpr std::uint32_t csm_cascades_=3;
    static constexpr std::uint32_t csm_resolution_=1024;
    struct alignas(16) CsmUniform {
        float matrices[csm_cascades_][16]{};
        float splits[4]{};
        // Direction from world surface to sun, w=daylight multiplier.
        float sun_direction[4]{};
        float pcss_filter[4]{};
        float pcss_cascade_lod[4]{}; // adaptive quality, pad to std140
    } csm_uniform_{};
    VkImage csm_image_=VK_NULL_HANDLE;
    bool csm_forward_ready_=false;
    VkDeviceMemory csm_image_memory_=VK_NULL_HANDLE;
    VkImageView csm_array_view_=VK_NULL_HANDLE;
    std::array<VkImageView,csm_cascades_> csm_layer_views_{};
    VkSampler csm_sampler_=VK_NULL_HANDLE;
    VkBuffer csm_buffer_=VK_NULL_HANDLE;
    VkDeviceMemory csm_buffer_memory_=VK_NULL_HANDLE;
    VkDescriptorSetLayout csm_descriptor_layout_=VK_NULL_HANDLE;
    VkDescriptorPool csm_descriptor_pool_=VK_NULL_HANDLE;
    VkDescriptorSet csm_descriptor_set_=VK_NULL_HANDLE;
    VkPipelineLayout csm_pipeline_layout_=VK_NULL_HANDLE;
    VkPipeline csm_primitive_pipeline_=VK_NULL_HANDLE;
    VkPipeline csm_material_pipeline_=VK_NULL_HANDLE;
    VkPipeline csm_rigid_pipeline_=VK_NULL_HANDLE;
    VkPipelineLayout deferred_resolve_layout_=VK_NULL_HANDLE;
    VkImage depth_image_=VK_NULL_HANDLE;
    VkDeviceMemory depth_memory_=VK_NULL_HANDLE;
    VkImageView depth_view_=VK_NULL_HANDLE;
    // Real compute-generated conservative max-depth pyramid, mip 0 = half-res.
    VkImage hiz_image_=VK_NULL_HANDLE;
    VkDeviceMemory hiz_memory_=VK_NULL_HANDLE;
    VkSampler hiz_sampler_=VK_NULL_HANDLE;
    std::vector<VkImageView> hiz_mip_views_;
    VkImageView hiz_all_mips_view_=VK_NULL_HANDLE;
    std::vector<northstarcpp::render::HiZMip> hiz_mip_sizes_;
    VkDescriptorSetLayout hiz_set_layout_=VK_NULL_HANDLE;
    VkDescriptorPool hiz_pool_=VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> hiz_sets_;
    VkPipelineLayout hiz_pipeline_layout_=VK_NULL_HANDLE;
    VkPipeline hiz_pipeline_=VK_NULL_HANDLE;
    VkBuffer hiz_debug_buffer_=VK_NULL_HANDLE;
    VkDeviceMemory hiz_debug_memory_=VK_NULL_HANDLE;
    bool hiz_debug_capture_=false;
    std::uint64_t hiz_frames_submitted_=0;
    northstarcpp::render::HiZTemporalHistory hiz_history_;
    // Per-material GPU visibility. Generated indirect commands retain each
    // material descriptor/PSO binding; zero instance count suppresses hidden
    // shading without touching the picking or shadow caster passes.
    bool hiz_cull_enabled_=false,hiz_cull_ready_=false;
    bool hiz_cull_dispatched_=false,hiz_cull_submitted_=false;
    bool hiz_recorded_this_frame_=false,hiz_cull_qa_=false;
    std::uint32_t hiz_cull_draw_count_=0,hiz_cull_qa_count_=0;
    std::uint32_t hiz_cull_capacity_=0; // grows with material demand after GPU fence
    VkDescriptorSetLayout hiz_cull_layout_=VK_NULL_HANDLE;
    VkDescriptorPool hiz_cull_pool_=VK_NULL_HANDLE;
    VkDescriptorSet hiz_cull_set_=VK_NULL_HANDLE;
    VkPipelineLayout hiz_cull_pipeline_layout_=VK_NULL_HANDLE;
    VkPipeline hiz_cull_pipeline_=VK_NULL_HANDLE;
    VkBuffer hiz_cull_candidates_=VK_NULL_HANDLE;
    VkDeviceMemory hiz_cull_candidate_memory_=VK_NULL_HANDLE;
    VkBuffer hiz_cull_indirect_=VK_NULL_HANDLE;
    VkDeviceMemory hiz_cull_indirect_memory_=VK_NULL_HANDLE;
    VkBuffer hiz_cull_qa_buffer_=VK_NULL_HANDLE;
    VkDeviceMemory hiz_cull_qa_memory_=VK_NULL_HANDLE;
    std::vector<HiZCullCandidate> hiz_candidates_scratch_;
    std::optional<HiZCandidateKey> hiz_uploaded_candidates_;

    VkExtent2D extent_{};
    std::vector<VkImage> images_;
    std::vector<VkImageView> image_views_;
    VkCommandPool command_pool_=VK_NULL_HANDLE;
    // Texture uploads are independently fenced and must never be allocated
    // from the per-frame pool, which is reset on every draw()/GPU pick().
    VkCommandPool material_transfer_pool_=VK_NULL_HANDLE;
    VkCommandBuffer command_=VK_NULL_HANDLE;
    VkSemaphore available_=VK_NULL_HANDLE;
    // Present semaphore is owned by the acquired image, not by the CPU
    // frame. The image cannot be reacquired before the previous present wait.
    std::vector<VkSemaphore> present_ready_;
    VkFence completed_=VK_NULL_HANDLE;
    VkQueryPool timing_queries_=VK_NULL_HANDLE;
    VkQueryPool material_timing_queries_=VK_NULL_HANDLE;
    std::array<NorthStarMaterialTimingSample,
        NORTHSTARCPP_MATERIAL_TIMING_MAX_SCOPES> material_timing_scopes_{};
    std::uint32_t material_timing_count_=0;
    std::uint32_t material_timing_truncated_=0;
    bool material_timing_pending_=false;
    // Metadata is copied with the completed query values before the next
    // frame reuses the pool and scope array.
    NorthStarMaterialTimingReport last_material_timing_{};
    void collect_completed_material_timing();
    double timestamp_period_ns_=0.0;
    std::uint32_t timestamp_valid_bits_=0;
    NorthStarRenderTimingStats last_timing_{};
    NorthStarResidentTimingStats last_resident_timing_{};
    uint64_t resident_timing_frame_=0;
    uint32_t resident_timing_instances_=0;
    VulkanFrameDiagnostics diagnostics_;
    bool timing_pending_=false;
    bool water_timing_recorded_=false;
    void collect_completed_gpu_timing();
    northstarcpp::render::TemporalHistoryTracker temporal_tracker_;
    northstarcpp::render::TemporalFrameState temporal_frame_{};
    northstarcpp::render::TemporalInstanceHistory temporal_instances_;
    VkShaderModule vertex_shader_=VK_NULL_HANDLE;
    VkShaderModule fragment_shader_=VK_NULL_HANDLE;
    VkShaderModule pick_id_fragment_shader_=VK_NULL_HANDLE;
    VkPipelineLayout pipeline_layout_=VK_NULL_HANDLE;
    VkPipeline pipeline_=VK_NULL_HANDLE;
    VkPipeline pipeline_hdr_=VK_NULL_HANDLE;
    VkPipeline pick_pipeline_=VK_NULL_HANDLE;
    VkShaderModule material_vertex_shader_=VK_NULL_HANDLE;
    VkShaderModule material_fragment_shader_=VK_NULL_HANDLE;
    VkPipelineLayout material_pipeline_layout_=VK_NULL_HANDLE;
    VkPipeline material_pipeline_=VK_NULL_HANDLE;
    VkPipeline material_gbuffer_pipeline_=VK_NULL_HANDLE;
    std::unordered_map<std::string,VkPipeline> material_variant_pipelines_;
    struct HotMaterial {
        std::array<std::vector<std::uint32_t>,3> stages;
        VkPipeline installed_forward=VK_NULL_HANDLE;
        VkPipeline installed_gbuffer=VK_NULL_HANDLE;
        std::uint64_t revision=0,installed_revision=0;
        std::uint32_t blend_mode=0,state=NS_SHADER_RELOAD_UNKNOWN;
        std::string error;
    };
    struct HotBuild {
        VkPipeline forward=VK_NULL_HANDLE;
        VkPipeline gbuffer=VK_NULL_HANDLE;
        std::string error;
    };
    std::vector<std::string> material_references_;
    std::unordered_map<std::string,HotMaterial> hot_materials_;
    std::deque<std::string> hot_pending_;
    std::future<HotBuild> hot_worker_;
    std::string hot_build_key_;
    std::uint64_t hot_build_revision_=0,hot_sequence_=0;
    VkDescriptorSetLayout material_set_layout_=VK_NULL_HANDLE;
    VkDescriptorPool material_descriptor_pool_=VK_NULL_HANDLE;
    VkSampler material_sampler_=VK_NULL_HANDLE;
    VkBuffer material_vertices_buffer_=VK_NULL_HANDLE;
    VkDeviceMemory material_vertices_memory_=VK_NULL_HANDLE;
    VkBuffer lights_buffer_=VK_NULL_HANDLE;
    std::size_t dynamic_light_capacity_=256;
    VkDeviceMemory lights_memory_=VK_NULL_HANDLE;
    VkBuffer sky_uniform_buffer_=VK_NULL_HANDLE;
    VkDeviceMemory sky_uniform_memory_=VK_NULL_HANDLE;
    NorthStarGpuSkyUniforms gpu_sky_uniforms_{};
    NorthStarGpuCelestialUniforms gpu_sky_celestial_{0.f,1.f,0.f,0.f};
    NorthStarGpuCloudLayers gpu_cloud_layers_{};
    std::vector<NorthStarRenderLight> dynamic_lights_;
    bool lights_dirty_=true;
    std::uint32_t lights_primary_sun_plus_one_=0;
    bool lights_has_sky_source_=false;
    struct PendingMaterialTransfer {
        VkBuffer staging=VK_NULL_HANDLE;
        VkDeviceMemory staging_memory=VK_NULL_HANDLE;
        VkCommandBuffer command=VK_NULL_HANDLE;
        VkFence fence=VK_NULL_HANDLE;
    };
    // Real GPU transfer submissions are retired by VkFence, not queue-idle
    // waits. Same-queue graphics submissions see copies in order.
    std::vector<PendingMaterialTransfer> pending_material_transfers_;
    // Protect destination images of uploads from aborted render submissions.
    std::vector<MaterialTextureGpu> retired_material_textures_;
    std::unordered_map<std::uint64_t,MaterialTextureGpu> material_texture_cache_;
    std::vector<MaterialSource> material_sources_;
    std::uint64_t next_material_texture_content_id_=1; // 0: exhausted, safe full comparisons.
    // Spare CPU geometry owns no active frame data. Validate into it, then
    // swap atomically; animated material batches retain their allocation.
    std::vector<MaterialSource> material_submission_scratch_;
    VkPipeline rigid_material_pipeline_=VK_NULL_HANDLE;
    VkPipeline rigid_gbuffer_pipeline_=VK_NULL_HANDLE;
    std::unordered_map<std::uint64_t,RigidMeshGpu> rigid_meshes_;
    std::vector<std::uint64_t> rigid_uploads_pending_,rigid_uploads_in_flight_;
    std::vector<MaterialSource> rigid_material_sources_;
    std::vector<RigidDraw> rigid_draws_;
    struct ResidentMesh {
        uint32_t vertices=0,joints=0,groups=0,colors=0;
        uint32_t cloth_triangles=0,cloth_members=0,cloth_edges=0,cloth_iterations=0;
        float cloth_offset=0,cloth_compliance=0,cloth_gravity=0,cloth_damping=0,cloth_follow=0;

        uint64_t last=0;
        size_t material_first=0;
        std::array<RigidBuffer,10> source{};
        std::array<VkDeviceSize,10> sizes{};
        RigidBuffer indices;
        std::vector<NorthStarDeformRange> sections;
    };
    struct ResidentPose {
        uint64_t mesh_key=0,last=UINT64_MAX;
        uint64_t rendered=UINT64_MAX;
        bool previous_valid=false;
        float cloth_dt=0;bool cloth_reset=true;
        uint32_t cloth_capsules=0;
        std::array<float,16> world{};
        RigidBuffer palette,skin,anchors,points,output,previous;
        VkDescriptorPool pool=VK_NULL_HANDLE;
        VkDescriptorSet set=VK_NULL_HANDLE;
    };
    uint64_t resident_frame_=0;
    std::unordered_map<uint64_t,ResidentMesh> resident_meshes_;
    std::unordered_map<uint64_t,ResidentPose> resident_poses_;
    std::vector<uint64_t> resident_active_;
    std::vector<MaterialSource> resident_material_sources_;
    NorthStarDeformStats resident_stats_{};
    VkPipeline resident_pipeline_=VK_NULL_HANDLE;
    VkPipelineLayout resident_pipeline_layout_=VK_NULL_HANDLE;
    VkDescriptorSetLayout resident_set_layout_=VK_NULL_HANDLE;
    VkShaderModule resident_shader_=VK_NULL_HANDLE;
    RigidBuffer resident_identity_;
    void resident_init();
    void destroy_resident_pose(ResidentPose&)noexcept;
    void destroy_resident_mesh(ResidentMesh&)noexcept;
    void destroy_resident()noexcept;
    void record_resident_compute(VkCommandBuffer);
    void draw_resident_geometry(VkCommandBuffer,ResidentPose const&,ResidentMesh const&,NorthStarDeformRange);
    void draw_resident_materials(VkCommandBuffer,bool,NorthStarRenderFrame const&,bool wetness=false);
    bool has_resident_wetness()const;
    void draw_resident_shadows(VkCommandBuffer);

    // Private interleaved stream: original world matrix + three foliage attributes.
    std::vector<std::array<float,28>> rigid_transforms_;
    std::vector<NorthStarRigidFoliageMotion> foliage_motion_;
    weather::FoliageContactTrail foliage_contact_;
    bool foliage_frame_pending_=false;
    RigidBuffer rigid_transform_buffer_;
    VkDeviceSize rigid_transform_capacity_=0;
    std::uint64_t rigid_geometry_bytes_=0;
    std::uint64_t rigid_uploaded_bytes_=0;
    std::uint64_t rigid_drawn_indices_=0;
    // Sky is a regular unlit textured material, kept separate from the
    // authored batches and rendered camera-relative at background depth.
    // A changed sky is staged once; ordinary frames move the retained mesh.
    MaterialSource sky_pending_source_;
    bool sky_enabled_=false,sky_pending_=false;
    std::size_t material_sky_index_=static_cast<std::size_t>(-1);
    // Opaque ranges can keep their projected vertices when another batch changes.
    struct ProjectedMaterialRange {
        std::uint64_t revision=0;
        std::size_t first=0,count=0;
    };
    struct MaterialUploadRange { std::size_t first,end; };
    std::vector<ProjectedMaterialRange> projected_material_ranges_;
    std::vector<MaterialUploadRange> material_upload_ranges_;
    std::vector<MaterialClipVertex> material_frame_vertices_;
    std::vector<MaterialDraw> material_draws_;
    std::vector<TranslucentTriangle> translucent_triangles_scratch_;
    std::vector<TranslucentTriangle> translucent_sort_scratch_;
    // Project blended vertices separately; only their sorted tail is appended.
    std::vector<MaterialClipVertex> translucent_vertices_scratch_;
    std::vector<MaterialDraw> translucent_draws_scratch_;
    struct TranslucentSourceKey {
        std::uint32_t source_index=0;
        std::uint64_t vertex_revision=0;
        std::size_t vertex_count=0;
        VkPipeline pipeline=VK_NULL_HANDLE,gbuffer_pipeline=VK_NULL_HANDLE;
        VkDescriptorSet textures=VK_NULL_HANDLE;
        std::array<float,4> tint{},params{};
        bool is_sky=false;
        bool operator==(const TranslucentSourceKey& other) const noexcept {
            return source_index==other.source_index &&
                vertex_revision==other.vertex_revision && vertex_count==other.vertex_count &&
                pipeline==other.pipeline && gbuffer_pipeline==other.gbuffer_pipeline &&
                textures==other.textures && tint==other.tint && params==other.params &&
                is_sky==other.is_sky;
        }
    };
    std::vector<TranslucentSourceKey> translucent_cache_sources_,translucent_source_keys_scratch_;
    std::vector<MaterialDraw> translucent_cached_draws_;
    std::vector<MaterialClipVertex> material_sky_vertices_scratch_;
    std::size_t translucent_cache_first_=0,translucent_cache_count_=0;
    std::uint64_t translucent_cache_pipeline_revision_=0;
    bool translucent_cache_valid_=false;
    std::vector<VkDescriptorSet> material_sets_;
    std::vector<SkinSource> skinned_sources_;
    std::vector<SkinDraw> skin_draws_;
    struct SkinBuffer {
        VkBuffer handle=VK_NULL_HANDLE;
        VkDeviceMemory memory=VK_NULL_HANDLE;
        VkDeviceSize capacity=0;
    };
    void destroy_skin_buffer(SkinBuffer& buffer) noexcept;
    SkinBuffer skin_input_,skin_output_,skin_palette_;
    VkDeviceSize skin_vertex_count_=0,skin_palette_floats_=0;
    // Immutable skinned mesh topology is uploaded only when it actually changes.
    bool skin_geometry_dirty_=true;
    VkDescriptorSetLayout skin_set_layout_=VK_NULL_HANDLE;
    VkDescriptorPool skin_descriptor_pool_=VK_NULL_HANDLE;
    VkDescriptorSet skin_set_=VK_NULL_HANDLE;
    VkPipelineLayout skin_pipeline_layout_=VK_NULL_HANDLE;
    VkShaderModule skin_shader_=VK_NULL_HANDLE;
    VkPipeline skin_pipeline_=VK_NULL_HANDLE;
    std::array<MaterialTextureGpu,9> world_textures_{};
    std::array<bool,9> world_texture_resident_{};
    std::vector<std::uint32_t> world_surface_ids_;
    VkDescriptorSetLayout world_set_layout_=VK_NULL_HANDLE;
    VkDescriptorPool world_descriptor_pool_=VK_NULL_HANDLE;
    VkDescriptorSet world_set_=VK_NULL_HANDLE;
    VkSampler world_sampler_=VK_NULL_HANDLE;
    VkShaderModule world_vs_=VK_NULL_HANDLE,world_fs_=VK_NULL_HANDLE;
    VkPipelineLayout world_pipeline_layout_=VK_NULL_HANDLE;
    VkPipeline world_pipeline_=VK_NULL_HANDLE;
    VkPipeline world_pipeline_hdr_=VK_NULL_HANDLE;
    bool material_textures_dirty_=true;
    std::uint64_t material_mip_policy_signature_=0;
    bool material_mip_policy_signature_valid_=false;
    // Full-detail native vehicles are never downsampled to satisfy a GPU cap.
    // MaterialClipVertex is 80 bytes; 8M input vertices need up to 640 MiB.
    static constexpr VkDeviceSize max_material_vertex_bytes_=
        VkDeviceSize(NORTHSTARCPP_RENDER_MATERIAL_MAX_VERTICES)*sizeof(MaterialClipVertex);
    VkDeviceSize material_vertex_capacity_bytes_=0;
    VkBuffer vertices_buffer_=VK_NULL_HANDLE;
    VkDeviceMemory vertices_memory_=VK_NULL_HANDLE;
    VkBuffer readback_buffer_=VK_NULL_HANDLE;
    VkDeviceMemory readback_memory_=VK_NULL_HANDLE;
    VkDeviceSize readback_capacity_=0;
    bool capture_requested_=false;
    bool capture_inflight_=false;
    VkDeviceSize capture_emissive_offset_=0;
    std::uint32_t capture_width_=0,capture_height_=0;
    std::vector<std::uint8_t> capture_rgba_;
    static constexpr VkDeviceSize max_vertex_bytes_=16ull*1024*1024;
    std::vector<NorthStarRenderTriangleVertex> scene_;
    // Updated when an accepted source changes, independently of projection.
    std::uint64_t triangle_input_revision_=0;
    std::uint64_t material_input_revision_=0;
    std::array<float,11> material_projection_key_{};
    std::uint64_t material_projection_input_revision_=0;
    std::uint64_t material_projection_pipeline_revision_=0;
    std::uint64_t material_pipeline_revision_=0;
    bool material_projection_cached_=false;
    bool material_projection_sky_=false;
    bool material_projection_deferred_=false;
    std::uint64_t material_projection_reuse_hits_=0;
    std::vector<ColoredVertex> frame_vertices_;
    struct PickCubeRange {std::uint32_t first=0,count=0;};
    std::vector<PickCubeRange> pick_cube_ranges_;
    std::vector<NorthStarRenderPickVertex> pick_world_vertices_;
    std::vector<std::uint64_t> pick_cube_ids_;
    NorthStarRenderFrame pick_camera_{};
    bool pick_entity_mode_=false;
    std::uint64_t last_picked_entity_=0;
    struct AsyncPickSlot {
        bool active=false;
        std::uint64_t request_id=0,scene_generation=0;
        std::uint32_t width=0,height=0;
        VkFence fence=VK_NULL_HANDLE;
        VkCommandPool pool=VK_NULL_HANDLE;
        VkCommandBuffer command=VK_NULL_HANDLE;
        VkBuffer vertices=VK_NULL_HANDLE,readback=VK_NULL_HANDLE;
        VkDeviceMemory vertices_memory=VK_NULL_HANDLE;
        VkDeviceMemory readback_memory=VK_NULL_HANDLE;
        VkDeviceSize vertices_capacity=0;
        VkImage color=VK_NULL_HANDLE,depth=VK_NULL_HANDLE;
        VkImageView color_view=VK_NULL_HANDLE,depth_view=VK_NULL_HANDLE;
        VkDeviceMemory color_memory=VK_NULL_HANDLE,depth_memory=VK_NULL_HANDLE;
        std::vector<std::uint64_t> tokens;
    };
    std::array<AsyncPickSlot,3> async_pick_slots_{};
    std::uint64_t minimum_pick_generation_=0;
    void destroy_async_pick() noexcept;
    std::uint32_t render_vertices_=0;
    std::array<float,4> sky_clear_{0.055f,0.075f,0.105f,1.f};
    // Native Vulkan RGBA8 engine.ui compositor, independent of world materials.
    std::vector<std::uint8_t> ui_cpu_rgba_;
    NorthStarRenderUiHoverFx ui_hover_fx_{};
    // std140: header vec4 + 12 * (rect, effect parameters, tint).
    struct alignas(16) UiGpuMaterial {
        float rect[4]{},parameters[4]{},tint[4]{};
    };
    struct alignas(16) UiGpuMaterials {
        float header[4]{};
        std::array<UiGpuMaterial,NORTHSTARCPP_RENDER_UI_MAX_MATERIALS> items{};
    };
    UiGpuMaterials ui_gpu_materials_{};
    bool ui_materials_dirty_=true;
    VkBuffer ui_materials_buffer_=VK_NULL_HANDLE;
    VkDeviceMemory ui_materials_memory_=VK_NULL_HANDLE;
    std::vector<std::uint32_t> ui_fragment_spirv_; // Project shader override.
    bool ui_upload_dirty_=true;
    std::uint32_t ui_width_=0,ui_height_=0,ui_gpu_width_=0,ui_gpu_height_=0;
    VkImage ui_image_=VK_NULL_HANDLE;
    VkDeviceMemory ui_image_memory_=VK_NULL_HANDLE;
    VkImageView ui_view_=VK_NULL_HANDLE;
    VkBuffer ui_staging_=VK_NULL_HANDLE;
    VkDeviceMemory ui_staging_memory_=VK_NULL_HANDLE;
    VkImageLayout ui_image_layout_=VK_IMAGE_LAYOUT_UNDEFINED;
    VkSampler ui_sampler_=VK_NULL_HANDLE;
    VkDescriptorSetLayout ui_set_layout_=VK_NULL_HANDLE;
    VkDescriptorPool ui_descriptor_pool_=VK_NULL_HANDLE;
    VkDescriptorSet ui_descriptor_set_=VK_NULL_HANDLE;
    VkPipelineLayout ui_pipeline_layout_=VK_NULL_HANDLE;
    VkPipeline ui_pipeline_=VK_NULL_HANDLE;
    northstarcpp::render::RenderGraphPlan graph_plan_;
    northstarcpp::render::RenderGraphPlan hdr_forward_graph_plan_;
    northstarcpp::render::RenderGraphPlan deferred_graph_plan_;
    bool swapchain_transfer_src_=false;
    std::vector<bool> swapchain_seen_;
};
}

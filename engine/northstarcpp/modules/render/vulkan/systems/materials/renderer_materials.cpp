#include "../shared/sky/engine_sky_generated.hpp"
// Vulkan material ABI v1. Native GPU texture sampling and GGX PBR.
// CPU copies of all host-owned vertices/texels, bounded and lazy GPU uploads.
#include "renderer_private.hpp"
#include "deferred_light_selection.hpp"
#include "terrain_sampling.hpp"
#include "alpha_coverage_mips.hpp"
#include "renderer_material_submission.hpp"
#include "../../shared/frame_memory_counters.hpp"
#include "material_spirv.hpp"
#include "material_graph_glsl.hpp"
#include "../shared/lighting/render_light_validation.hpp"
#include "../shared/weather/weather_gpu_parameters.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>

namespace frame_memory = northstarcpp::diagnostics::frame_memory;

namespace northstarcpp::render::vulkan {
// GPU Sky GLSL std140 set0/binding6 mirrors these two consecutive
// provider-neutral arrays exactly. Catch ABI drift during compilation.
static_assert(sizeof(NorthStarGpuSkyUniforms)==12432); // ABI v4 spatial atmosphere
static_assert(sizeof(NorthStarGpuCelestialUniforms)==16);
static_assert(offsetof(NorthStarGpuSkyUniforms,sun_direction)==0);
static_assert(offsetof(NorthStarGpuSkyUniforms,atmosphere)==32);
static_assert(offsetof(NorthStarGpuSkyUniforms,camera_world)==80);
static_assert(sizeof(NorthStarGpuCloudLayers)==96);
namespace {
struct MaterialMipPolicy {
    std::uint32_t kind=0;
    float reference=0.f;
};
bool alpha_coverage_enabled() noexcept {
    static const bool enabled=[] {
        const char* value=std::getenv("NORTHSTARCPP_ALPHA_COVERAGE_MIPS");
        return !(value&&std::strcmp(value,"0")==0);
    }();
    return enabled;
}
MaterialMipPolicy material_mip_policy(const MaterialSource& source,std::uint32_t slot) noexcept {
    if(!alpha_coverage_enabled() || slot!=0 || source.sky_cloud_fields || source.blend_mode!=1 ||
       source.textures[slot].empty() || (source.widths[slot]<=1&&source.heights[slot]<=1) ||
       !std::isfinite(source.alpha_cutoff) || source.alpha_cutoff<=0.f || source.alpha_cutoff>=1.f ||
       !std::isfinite(source.tint[3]) || source.tint[3]<=0.f)return {};
    // Both the packed cutoff and graph cutoff are tested by material.frag.
    // Constant material opacity is already folded into tint.a by v2 staging.
    float const packed=std::round(source.alpha_cutoff*255.f)/255.f;
    float const reference=std::max(source.alpha_cutoff,packed)/source.tint[3];
    if(!std::isfinite(reference)||reference<=0.f||reference>=1.f)return {};
    return {1,reference};
}
std::uint64_t mip_policy_key(MaterialMipPolicy policy) noexcept {
    std::uint32_t bits=0;
    static_assert(sizeof(bits)==sizeof(policy.reference));
    std::memcpy(&bits,&policy.reference,sizeof(bits));
    return (std::uint64_t(policy.kind)<<32u)|bits;
}
void check(VkResult result,const char* name) {
    if(result!=VK_SUCCESS)
        throw std::runtime_error(std::string(name)+" failed: VkResult="+
                                 std::to_string(static_cast<int>(result)));
}
std::uint64_t hash_texture(std::uint8_t const* data,std::size_t count,
                           std::uint32_t width,std::uint32_t height,VkFormat format,
                           MaterialMipPolicy policy) {
    std::uint64_t hash=14695981039346656037ull;
    auto add=[&](std::uint8_t n) {hash^=n;hash*=1099511628211ull;};
    for(unsigned i=0;i<4;++i) {
        add(static_cast<std::uint8_t>(width>>(i*8)));
        add(static_cast<std::uint8_t>(height>>(i*8)));
        add(static_cast<std::uint8_t>(static_cast<unsigned>(format)>>(i*8)));
    }
    auto const policy_bits=mip_policy_key(policy);
    for(unsigned i=0;i<8;++i)add(static_cast<std::uint8_t>(policy_bits>>(i*8u)));
    for(std::size_t i=0;i<count;++i)add(data[i]);
    return hash;
}
std::array<std::uint8_t,4> fallback_rgba(std::uint32_t slot) {
    if(slot==1)return {128,128,255,255}; // +Z tangent-space normal
    if(slot==4)return {0,0,0,255};      // no emission
    return {255,255,255,255};            // identity for albedo, roughness, metal
}
}
void Renderer::set_material_batches(const NorthStarMaterialBatch* batches,
                                    std::uint32_t count) {
    stage_material_batches(batches,count,true);
}

void Renderer::stage_material_batches(const NorthStarMaterialBatch* batches,
                                      std::uint32_t count,bool clear_graph) {
    if(count>NORTHSTARCPP_RENDER_MATERIAL_MAX_BATCHES || (count&&!batches))
        throw std::invalid_argument("Vulkan material batch count/pointer invalid");
    const auto source_count=std::size_t(count)+(sky_enabled_?1u:0u);
    if (sky_enabled_ && !sky_pending_ && material_sky_index_>=material_sources_.size())
        throw std::logic_error("Vulkan sky material residency lost");
    auto& next=material_submission_scratch_;
    frame_memory::reserve(next,source_count);
    next.resize(source_count);
    std::uint64_t total_vertices=0;
    // Scene sky is an additional stable unlit material batch, not an
    // authored material index and must not invalidate ordinary batches.
    bool textures_same=(source_count==material_sources_.size()) &&
                       !sky_pending_;
    MaterialTextureComparisons texture_comparisons(next_material_texture_content_id_,
        material_texture_comparison_stats(MaterialTextureSubmission::ordinary));
    bool vertex_inputs_changed=false;
    bool graph_cleared=false;
    std::uint64_t changed_geometry_mask=0;
    VkPhysicalDeviceProperties gpu_properties{};
    vkGetPhysicalDeviceProperties(physical_,&gpu_properties);
    for(std::uint32_t i=0;i<count;++i) {
        auto const& input=batches[i];
        if(!input.vertices||input.vertex_count==0||
           input.vertex_count%3||input.vertex_count>NORTHSTARCPP_RENDER_MATERIAL_MAX_VERTICES)
            throw std::invalid_argument("Vulkan material triangles are invalid");
        total_vertices+=input.vertex_count;
        if(total_vertices*sizeof(MaterialClipVertex)>max_material_vertex_bytes_)
            throw std::invalid_argument("Vulkan material vertex capacity exceeded");
        if(!std::isfinite(input.metallic)||!std::isfinite(input.roughness)||
           input.metallic<0||input.metallic>1||
           input.roughness<0||input.roughness>1||input.unlit>1)
            throw std::invalid_argument("Invalid Vulkan PBR material parameters");
        MaterialSource source;
        // This is the spare generation, never the active material source.
        // Failed validation may discard scratch capacity but cannot alter
        // the currently submitted geometry or texture ownership.
        source.vertices.swap(next[i].vertices);
        source.vertices.clear();
        auto const* previous=i<material_sources_.size() &&
            i!=material_sky_index_?&material_sources_[i]:nullptr;
        for(unsigned component=0;component<4;++component) {
            if(!std::isfinite(input.base_color[component]))
                throw std::invalid_argument("Invalid material base color");
            source.tint[component]=input.base_color[component];
        }
        source.roughness=input.roughness;
        source.metallic=input.metallic;
        source.unlit=input.unlit;source.shading_model=northstar_material_shading_model(input.reserved);
        for(std::uint32_t k=0;k<NORTHSTARCPP_RENDER_MATERIAL_TEXTURE_SLOTS;++k) {
            auto const& image=input.textures[k];
            if(!image.rgba8) {
                if(image.width||image.height||image.data_bytes)
                    throw std::invalid_argument("Incomplete Vulkan texture slot");
                textures_same &= stage_material_texture(source,previous,k,image,&texture_comparisons);
                continue;
            }
            if(!image.width||!image.height||
               image.width>gpu_properties.limits.maxImageDimension2D||
               image.height>gpu_properties.limits.maxImageDimension2D||
               static_cast<std::uint64_t>(image.width)*image.height*4!=image.data_bytes)
                throw std::invalid_argument("Malformed Vulkan RGBA8 material texture");
            textures_same &= stage_material_texture(source,previous,k,image,&texture_comparisons);
        }
        const bool geometry_changed=!previous ||
            !matches_geometry(previous->vertices,input.vertices,input.vertex_count);
        const bool constants_changed=previous &&
            (std::memcmp(source.tint.data(),previous->tint.data(),sizeof(source.tint))!=0 ||
             std::memcmp(&source.roughness,&previous->roughness,sizeof(float))!=0 ||
             std::memcmp(&source.metallic,&previous->metallic,sizeof(float))!=0 ||
             source.unlit!=previous->unlit || source.shading_model!=previous->shading_model);
        bool texture_mask_changed=false;
        if(previous) {
            for(std::size_t slot=0;slot<source.widths.size();++slot)
                texture_mask_changed |= bool(source.widths[slot])!=bool(previous->widths[slot]);
            graph_cleared |= clear_graph &&
                (!previous->variant_prefix.empty() || previous->blend_mode!=0);
        }
        const bool vertices_changed=geometry_changed || constants_changed || texture_mask_changed;
        source.vertex_revision=vertices_changed ? material_input_revision_+1 :
            previous->vertex_revision;
        vertex_inputs_changed |= vertices_changed;
        if(geometry_changed) {
            if(i<64)changed_geometry_mask|=std::uint64_t{1}<<i;
            {
            MaterialCpuTimer validate_timer(MaterialCpuPhase::geometry_validate);
            for(std::uint32_t k=0;k<input.vertex_count;++k) {
                auto const& vertex=input.vertices[k];
                if(!std::isfinite(vertex.x)||!std::isfinite(vertex.y)||
                   !std::isfinite(vertex.z)||!std::isfinite(vertex.nx)||
                   !std::isfinite(vertex.ny)||!std::isfinite(vertex.nz)||
                   !std::isfinite(vertex.u)||!std::isfinite(vertex.v))
                    throw std::invalid_argument("Vulkan material geometry contains NaN/Inf");
            }
            }
            MaterialCpuTimer assign_timer(MaterialCpuPhase::geometry_assign);
            frame_memory::assign(source.vertices,input.vertices,input.vertices+input.vertex_count,
                &NorthStarFrameMemoryCounters::geometry_copy_bytes);
        }
        next[i]=std::move(source);
    }
    for(std::size_t i=0;i<std::min(next.size(),material_sources_.size());++i) {
        if(i==material_sky_index_)continue;
        adopt_retained_textures(next[i],material_sources_[i]);
        if(next[i].vertices.empty())next[i].vertices.swap(material_sources_[i].vertices);
    }
    if(sky_enabled_) {
        if(sky_pending_) {
            next[count]=std::move(sky_pending_source_);
            sky_pending_=false;
            textures_same=false;
        } else {
            next[count]=std::move(material_sources_[material_sky_index_]);
        }
        material_sky_index_=count;
    } else {
        material_sky_index_=static_cast<std::size_t>(-1);
    }
    if(std::getenv("NORTHSTARCPP_TRACE_VULKAN_MATERIALS")) {
        static unsigned updates=0;
        if(updates++<3 || updates%45==0)
            std::fprintf(stderr,
                "[QA.VK.inputs] batches=%u textures_same=%u vertex_changed=%u"
                " graph_shader_revision=%llu old_count=%zu next_count=%zu changed_mask=%llx\n",
                count,unsigned(textures_same),unsigned(vertex_inputs_changed),
                static_cast<unsigned long long>(material_pipeline_revision_),
                material_sources_.size(),next.size(),
                static_cast<unsigned long long>(changed_geometry_mask));
    }
    material_sources_.swap(next); // Atomic update after all validation.
    texture_comparisons.commit();
    // Retain spare geometry only, with a CPU cache budget independent of
    // the accepted geometry limit. Large scenes still render in full.
    std::size_t remaining_scratch_bytes=64u*1024u*1024u;
    for(auto& spare:next) {
        const auto capacity=spare.vertices.capacity();
        if(capacity>remaining_scratch_bytes/sizeof(NorthStarMaterialVertex))
            std::vector<NorthStarMaterialVertex>{}.swap(spare.vertices);
        else {
            remaining_scratch_bytes-=capacity*sizeof(NorthStarMaterialVertex);
            spare.vertices.clear();
        }
        for(auto& texture:spare.textures)std::vector<std::uint8_t>{}.swap(texture);
        spare.texture_content_ids.fill(0);
    }
    if(!textures_same)material_textures_dirty_=true;
    if(!textures_same || vertex_inputs_changed || graph_cleared)++material_input_revision_;
}
void Renderer::set_material_batches_v2(
    const NorthStarMaterialBatchV2* batches,std::uint32_t count)
{
    if(count>NORTHSTARCPP_RENDER_MATERIAL_MAX_BATCHES || (count&&!batches))
        throw std::invalid_argument("Invalid Vulkan Material Graph v2 batches");
    std::vector<NorthStarMaterialBatch> base;
    std::vector<std::string> programs;
    frame_memory::reserve(base,count);programs.reserve(count);
    for(std::uint32_t i=0;i<count;++i) {
        const auto& batch=batches[i];
        if(!std::isfinite(batch.opacity)||batch.opacity<0.f||batch.opacity>1.f)
            throw std::invalid_argument("Invalid Vulkan material opacity");
        auto program=validated_material_graph_glsl(
            batch.graph_hlsl_defines,batch.graph_hlsl_bytes,
            batch.blend_mode,batch.alpha_cutoff);
        programs.push_back(
            (batch.graph_hlsl_bytes||batch.blend_mode!=0)?program:std::string{});
        auto material=batch.material;
        material.base_color[3]*=batch.opacity;
        base.push_back(material);
    }
    // Shader variants are not part of the v1 material comparison. Account
    // for their changes before v1 replaces the retained source objects.
    bool graph_changed=false;
    for(std::uint32_t i=0;i<count;++i) {
        if(i<material_sources_.size() && alpha_coverage_enabled() &&
           (material_sources_[i].blend_mode==1||batches[i].blend_mode==1) &&
           (material_sources_[i].blend_mode!=batches[i].blend_mode ||
            material_sources_[i].alpha_cutoff!=batches[i].alpha_cutoff))
            material_textures_dirty_=true;
        if(i>=material_sources_.size() ||
           material_sources_[i].variant_prefix!=programs[i] ||
           material_sources_[i].blend_mode!=batches[i].blend_mode ||
           material_sources_[i].alpha_cutoff!=batches[i].alpha_cutoff) {
            graph_changed=true;
            break;
        }
    }
    stage_material_batches(base.data(),count,false);
    if(graph_changed)++material_input_revision_;
    for(std::uint32_t i=0;i<count;++i) {
        material_sources_[i].variant_prefix=std::move(programs[i]);
        material_sources_[i].blend_mode=batches[i].blend_mode;
        material_sources_[i].alpha_cutoff=batches[i].alpha_cutoff;
    }
}
void Renderer::set_lights(const NorthStarRenderLight* lights,
                          std::uint32_t count) {
    dynamic_lights_=northstarcpp::render::validated_render_lights(lights,count);
    lights_dirty_=true;
}
void Renderer::upload_light_buffer() {
    static_assert(NORTHSTARCPP_LIGHT_DIRECTIONAL_TAG==-2.f);
    static_assert(NORTHSTARCPP_LIGHT_SKY_TAG==-3.f);
    // Sky can move without another set_lights() call. Recompute the compact
    // selection before the dirty early return, without reuploading unchanged records.
    auto const sun=make_deferred_weather(gpu_sky_uniforms_,gpu_cloud_layers_,false).sun;
    auto const selected=select_deferred_lights(dynamic_lights_.data(),
        static_cast<std::uint32_t>(dynamic_lights_.size()),sun);
    bool const selection_changed=selected.sun_index_plus_one!=lights_primary_sun_plus_one_ ||
        selected.has_sky_source!=lights_has_sky_source_;
    if(selection_changed)lights_dirty_=true;
    if(!lights_dirty_)return;
    if(dynamic_lights_.size()>dynamic_light_capacity_) {
        // A scene owns all lights. GPU upload capacity grows on demand;
        // never impose an authoring limit of 256 sources.
        std::size_t next=dynamic_light_capacity_;
        while(next<dynamic_lights_.size()) {
            if(next>UINT32_MAX/2u)
                throw std::length_error("Vulkan dynamic-light storage exceeds 32-bit indexing");
            next*=2u;
        }
        // Descriptor rewrites must not race a submitted frame. This fence
        // happens only on exponential growth, not every frame.
        check(vkDeviceWaitIdle(device_),"vkDeviceWaitIdle(light buffer growth)");
        VkBuffer buffer=VK_NULL_HANDLE;
        VkDeviceMemory memory=VK_NULL_HANDLE;
        try {
            VkBufferCreateInfo create{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            create.size=16+VkDeviceSize(next)*sizeof(NorthStarRenderLight);
            create.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
            check(vkCreateBuffer(device_,&create,nullptr,&buffer),
                  "vkCreateBuffer(grow dynamic lights)");
            VkMemoryRequirements req{};
            vkGetBufferMemoryRequirements(device_,buffer,&req);
            VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            allocation.allocationSize=req.size;
            allocation.memoryTypeIndex=find_memory_type(req.memoryTypeBits,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            check(vkAllocateMemory(device_,&allocation,nullptr,&memory),
                  "vkAllocateMemory(grow dynamic lights)");
            check(vkBindBufferMemory(device_,buffer,memory,0),
                  "vkBindBufferMemory(grow dynamic lights)");
        } catch(...) {
            if(buffer)vkDestroyBuffer(device_,buffer,nullptr);
            if(memory)vkFreeMemory(device_,memory,nullptr);
            throw;
        }
        if(lights_buffer_)vkDestroyBuffer(device_,lights_buffer_,nullptr);
        if(lights_memory_)vkFreeMemory(device_,lights_memory_,nullptr);
        lights_buffer_=buffer;
        lights_memory_=memory;
        dynamic_light_capacity_=next;
        std::fprintf(stderr,"[INFO] [engine.render] vulkan.light_gpu_capacity=%zu active=%zu\n",dynamic_light_capacity_,dynamic_lights_.size());
        VkDescriptorBufferInfo info{lights_buffer_,0,
            VkDeviceSize(16+next*sizeof(NorthStarRenderLight))};
        for(auto set:material_sets_) {
            if(!set)continue;
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write.dstSet=set;write.dstBinding=5;
            write.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            write.descriptorCount=1;write.pBufferInfo=&info;
            vkUpdateDescriptorSets(device_,1,&write,0,nullptr);
        }
        if(gbuffer_set_) {
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write.dstSet=gbuffer_set_;write.dstBinding=4;
            write.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            write.descriptorCount=1;write.pBufferInfo=&info;
            vkUpdateDescriptorSets(device_,1,&write,0,nullptr);
        }
    }
    auto const bytes=std::size_t(16+dynamic_lights_.size()*sizeof(NorthStarRenderLight));
    void* mapped=nullptr;
    check(vkMapMemory(device_,lights_memory_,0,bytes,0,&mapped),
          "vkMapMemory(dynamic lights)");
    auto* dst=static_cast<std::uint8_t*>(mapped);
    const float header[4]{static_cast<float>(dynamic_lights_.size()),
        static_cast<float>(selected.sun_index_plus_one),selected.has_sky_source?1.f:0.f,0.f};
    std::memcpy(dst,header,sizeof(header));
    if(!dynamic_lights_.empty())
        std::memcpy(dst+16,dynamic_lights_.data(),
                    dynamic_lights_.size()*sizeof(NorthStarRenderLight));
    vkUnmapMemory(device_,lights_memory_);
    lights_primary_sun_plus_one_=selected.sun_index_plus_one;
    lights_has_sky_source_=selected.has_sky_source;
    if(selection_changed)
        std::fprintf(stderr,"[render.vulkan.lights] primary_sun_index_plus_one=%u sky_source=%u count=%zu\n",
            selected.sun_index_plus_one,unsigned(selected.has_sky_source),dynamic_lights_.size());
    lights_dirty_=false;
}
// Full-resolution vertex streams grow on demand; native YDR is never
// tessellated down or replaced by proxy meshes. A small empty scene keeps a
// small upload buffer. Growth happens only after the previous GPU work ends.
void Renderer::ensure_material_vertex_capacity(VkDeviceSize required_bytes) {
    if(required_bytes<=material_vertex_capacity_bytes_)return;
    material_projection_cached_=false;
    if(required_bytes>max_material_vertex_bytes_)
        throw std::length_error("Vulkan high-detail material capacity exceeded");
    VkDeviceSize next=std::max<VkDeviceSize>(material_vertex_capacity_bytes_,
                                              4ull*1024*1024);
    while(next<required_bytes)
        next=std::min(next*2,max_material_vertex_bytes_);
    VkBufferCreateInfo descriptor{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    descriptor.size=next;
    descriptor.usage=VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    VkBuffer next_buffer=VK_NULL_HANDLE;
    check(vkCreateBuffer(device_,&descriptor,nullptr,&next_buffer),
          "vkCreateBuffer(high-detail material vertices)");
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(device_,next_buffer,&requirements);
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.allocationSize=requirements.size;
    allocation.memoryTypeIndex=find_memory_type(requirements.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkDeviceMemory next_memory=VK_NULL_HANDLE;
    auto result=vkAllocateMemory(device_,&allocation,nullptr,&next_memory);
    if(result!=VK_SUCCESS) {
        vkDestroyBuffer(device_,next_buffer,nullptr);
        check(result,"vkAllocateMemory(high-detail material vertices)");
    }
    result=vkBindBufferMemory(device_,next_buffer,next_memory,0);
    if(result!=VK_SUCCESS) {
        vkFreeMemory(device_,next_memory,nullptr);
        vkDestroyBuffer(device_,next_buffer,nullptr);
        check(result,"vkBindBufferMemory(high-detail material vertices)");
    }
    check(diagnostics_.time_wait(VulkanWaitKind::device_idle, [&] { return vkDeviceWaitIdle(device_); }),"vkDeviceWaitIdle(material buffer resize)");
    if(material_vertices_buffer_)
        vkDestroyBuffer(device_,material_vertices_buffer_,nullptr);
    if(material_vertices_memory_)
        vkFreeMemory(device_,material_vertices_memory_,nullptr);
    material_vertices_buffer_=next_buffer;
    material_vertices_memory_=next_memory;
    material_vertex_capacity_bytes_=next;
    diagnostics_.add(VulkanCounter::material_buffer_grows);
    std::fprintf(stderr,
        "[INFO] [engine.render] vulkan.material_vertex_capacity_bytes=%llu\\n",
        static_cast<unsigned long long>(next));
}

void Renderer::create_material_resources() {
    material_projection_cached_=false;
    VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    material_vertex_capacity_bytes_=4ull*1024*1024;
    buffer.size=material_vertex_capacity_bytes_;
    buffer.usage=VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    check(vkCreateBuffer(device_,&buffer,nullptr,&material_vertices_buffer_),
          "vkCreateBuffer(material vertices)");
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(device_,material_vertices_buffer_,&req);
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.allocationSize=req.size;
    allocation.memoryTypeIndex=find_memory_type(req.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    check(vkAllocateMemory(device_,&allocation,nullptr,&material_vertices_memory_),
          "vkAllocateMemory(material vertices)");
    check(vkBindBufferMemory(device_,material_vertices_buffer_,material_vertices_memory_,0),
          "vkBindBufferMemory(material vertices)");

    auto const lightingBytes=16+sizeof(NorthStarRenderLight)*dynamic_light_capacity_;
    VkBufferCreateInfo lighting{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    lighting.size=lightingBytes;lighting.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    check(vkCreateBuffer(device_,&lighting,nullptr,&lights_buffer_),
          "vkCreateBuffer(dynamic lights)");
    vkGetBufferMemoryRequirements(device_,lights_buffer_,&req);
    VkMemoryAllocateInfo lightAllocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    lightAllocation.allocationSize=req.size;
    lightAllocation.memoryTypeIndex=find_memory_type(req.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    check(vkAllocateMemory(device_,&lightAllocation,nullptr,&lights_memory_),
          "vkAllocateMemory(dynamic lights)");
    check(vkBindBufferMemory(device_,lights_buffer_,lights_memory_,0),
          "vkBindBufferMemory(dynamic lights)");

    VkBufferCreateInfo skyBuffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    skyBuffer.size=(sizeof(NorthStarGpuSkyUniforms)+sizeof(NorthStarGpuCloudLayers)+
            sizeof(NorthStarGpuCelestialUniforms)+terrain_sampling::sky_private_tail_bytes+sizeof(weather::FoliageContactUniform));
    skyBuffer.usage=VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    check(vkCreateBuffer(device_,&skyBuffer,nullptr,&sky_uniform_buffer_),
          "vkCreateBuffer(GPU Sky uniforms)");
    vkGetBufferMemoryRequirements(device_,sky_uniform_buffer_,&req);
    VkMemoryAllocateInfo skyAllocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    skyAllocation.allocationSize=req.size;
    skyAllocation.memoryTypeIndex=find_memory_type(req.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    check(vkAllocateMemory(device_,&skyAllocation,nullptr,&sky_uniform_memory_),
          "vkAllocateMemory(GPU Sky uniforms)");
    check(vkBindBufferMemory(device_,sky_uniform_buffer_,sky_uniform_memory_,0),
          "vkBindBufferMemory(GPU Sky uniforms)");

    std::array<VkDescriptorSetLayoutBinding,11> bindings{};
    for(std::uint32_t i=0;i<5;++i) {
        bindings[i].binding=i;bindings[i].descriptorType=
            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[i].descriptorCount=1;
        bindings[i].stageFlags=VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    bindings[5].binding=5;
    bindings[5].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[5].descriptorCount=1;
    bindings[5].stageFlags=VK_SHADER_STAGE_FRAGMENT_BIT;
    bindings[6].binding=6;
    bindings[6].descriptorType=VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    bindings[6].descriptorCount=1;
    bindings[6].stageFlags=VK_SHADER_STAGE_FRAGMENT_BIT|VK_SHADER_STAGE_VERTEX_BIT;
    for(std::uint32_t i=7;i<11;++i) {
        bindings[i].binding=i;
        bindings[i].descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[i].descriptorCount=1;
        bindings[i].stageFlags=VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    VkDescriptorSetLayoutCreateInfo layout{
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    layout.bindingCount=static_cast<std::uint32_t>(bindings.size());
    layout.pBindings=bindings.data();
    check(vkCreateDescriptorSetLayout(device_,&layout,nullptr,&material_set_layout_),
          "vkCreateDescriptorSetLayout(material)");
    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.magFilter=VK_FILTER_LINEAR;
    sampler.minFilter=VK_FILTER_LINEAR;
    sampler.mipmapMode=VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sampler.addressModeU=VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler.addressModeV=VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler.addressModeW=VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler.maxLod=VK_LOD_CLAMP_NONE;
    check(vkCreateSampler(device_,&sampler,nullptr,&material_sampler_),
          "vkCreateSampler(material)");
    material_textures_dirty_=true;
}
void Renderer::collect_material_transfers(bool device_idle) noexcept {
    if(!device_)return;
    for(auto it=pending_material_transfers_.begin();
        it!=pending_material_transfers_.end();) {
        // VK_NOT_READY means the GPU still owns the command/staging memory.
        if(!device_idle &&
           vkGetFenceStatus(device_,it->fence)!=VK_SUCCESS) {
            ++it;
            continue;
        }
        vkDestroyFence(device_,it->fence,nullptr);
        vkFreeCommandBuffers(device_,material_transfer_pool_,1,&it->command);
        vkDestroyBuffer(device_,it->staging,nullptr);
        vkFreeMemory(device_,it->staging_memory,nullptr);
        it=pending_material_transfers_.erase(it);
    }
    if(pending_material_transfers_.empty()) {
        for(auto& tex:retired_material_textures_) {
            if(tex.view)vkDestroyImageView(device_,tex.view,nullptr);
            if(tex.image)vkDestroyImage(device_,tex.image,nullptr);
            if(tex.memory)vkFreeMemory(device_,tex.memory,nullptr);
        }
        retired_material_textures_.clear();
    }
}
void Renderer::reset_material_textures() {
    // A failed frame can submit copies without later signaling the frame
    // fence. Their destination images remain live until the copy fences.
    collect_material_transfers();
    if(!pending_material_transfers_.empty())
        retired_material_textures_.reserve(
            retired_material_textures_.size()+material_texture_cache_.size());
    for(auto& item:material_texture_cache_) {
        auto& texture=item.second;
        if(!pending_material_transfers_.empty()) {
            retired_material_textures_.push_back(std::move(texture));
        } else {
            if(texture.view)vkDestroyImageView(device_,texture.view,nullptr);
            if(texture.image)vkDestroyImage(device_,texture.image,nullptr);
            if(texture.memory)vkFreeMemory(device_,texture.memory,nullptr);
        }
    }
    material_texture_cache_.clear();
    material_sets_.clear();
    if(material_descriptor_pool_)
        vkDestroyDescriptorPool(device_,material_descriptor_pool_,nullptr);
    material_descriptor_pool_=VK_NULL_HANDLE;
    const auto source_count=material_sources_.size()+skinned_sources_.size()+rigid_material_sources_.size()+resident_material_sources_.size();
    if(source_count>UINT32_MAX/9u)
        throw std::length_error("Vulkan material descriptor count overflow");
    const auto capacity=static_cast<std::uint32_t>(std::max<std::size_t>(1,source_count));
    VkDescriptorPoolSize sizes[3]{
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,9u*capacity},
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,capacity},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,capacity}};
    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.maxSets=capacity;
    pool.poolSizeCount=3;pool.pPoolSizes=sizes;
    check(vkCreateDescriptorPool(device_,&pool,nullptr,&material_descriptor_pool_),
          "vkCreateDescriptorPool(material)");
}
void Renderer::destroy_material_resources() noexcept {
    material_projection_cached_=false;
    if(!device_)return;
    // Renderer::shutdown() performed vkDeviceWaitIdle before teardown.
    collect_material_transfers(true);
    for(auto& item:material_texture_cache_) {
        auto& tex=item.second;
        if(tex.view)vkDestroyImageView(device_,tex.view,nullptr);
        if(tex.image)vkDestroyImage(device_,tex.image,nullptr);
        if(tex.memory)vkFreeMemory(device_,tex.memory,nullptr);
    }
    material_texture_cache_.clear();
    if(material_descriptor_pool_)vkDestroyDescriptorPool(device_,material_descriptor_pool_,nullptr);
    if(material_sampler_)vkDestroySampler(device_,material_sampler_,nullptr);
    if(material_set_layout_)vkDestroyDescriptorSetLayout(device_,material_set_layout_,nullptr);
    if(material_vertices_buffer_)vkDestroyBuffer(device_,material_vertices_buffer_,nullptr);
    if(material_vertices_memory_)vkFreeMemory(device_,material_vertices_memory_,nullptr);
    if(lights_buffer_)vkDestroyBuffer(device_,lights_buffer_,nullptr);
    if(lights_memory_)vkFreeMemory(device_,lights_memory_,nullptr);
    if(sky_uniform_buffer_)vkDestroyBuffer(device_,sky_uniform_buffer_,nullptr);
    if(sky_uniform_memory_)vkFreeMemory(device_,sky_uniform_memory_,nullptr);
    sky_uniform_buffer_=VK_NULL_HANDLE;
    sky_uniform_memory_=VK_NULL_HANDLE;
    material_descriptor_pool_=VK_NULL_HANDLE;
    material_sampler_=VK_NULL_HANDLE;
    material_set_layout_=VK_NULL_HANDLE;
    material_vertices_buffer_=VK_NULL_HANDLE;
    material_vertices_memory_=VK_NULL_HANDLE;
    lights_buffer_=VK_NULL_HANDLE;lights_memory_=VK_NULL_HANDLE;
    dynamic_lights_.clear();lights_dirty_=true;
    material_sets_.clear();material_sources_.clear();material_draws_.clear();
    material_submission_scratch_.clear();
    translucent_cache_valid_=false;
    translucent_cache_sources_.clear();translucent_cached_draws_.clear();
    material_mip_policy_signature_valid_=false;
    ++material_input_revision_;
    material_frame_vertices_.clear();
}
MaterialTextureGpu Renderer::upload_material_texture(
    const MaterialSource& source,std::uint32_t slot,bool allow_coverage)
{
    auto const& values=source.textures[slot];
    auto const defaults=fallback_rgba(slot);
    auto const* data=values.empty()?defaults.data():values.data();
    auto const count=values.empty()?defaults.size():values.size();
    auto const width=values.empty()?1u:source.widths[slot];
    auto const height=values.empty()?1u:source.heights[slot];
    auto const format=(slot==4||(slot==0&&!source.sky_cloud_fields))?
        VK_FORMAT_R8G8B8A8_SRGB:VK_FORMAT_R8G8B8A8_UNORM;
    auto const mip_policy=material_mip_policy(source,slot);

    // Build a complete mip pyramid once, during residency upload. Sky
    // field textures encode data and must retain their original sampling.
    VkFormatProperties format_props{};
    vkGetPhysicalDeviceFormatProperties(physical_,format,&format_props);
    constexpr VkFormatFeatureFlags mip_features=
        VK_FORMAT_FEATURE_BLIT_SRC_BIT|VK_FORMAT_FEATURE_BLIT_DST_BIT|
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    std::uint32_t material_mip_levels=1;
    if(!source.sky_cloud_fields &&
       (format_props.optimalTilingFeatures&mip_features)==mip_features) {
        for(auto dimension=std::max(width,height);dimension>1;dimension/=2)
            ++material_mip_levels;
    }
    MaterialTextureGpu texture;
    texture.width=width;texture.height=height;texture.format=format;
    texture.mip_policy=mip_policy.kind;texture.mip_alpha_reference=mip_policy.reference;
    frame_memory::assign(texture.source_bytes,data,data+count,
        &NorthStarFrameMemoryCounters::texture_copy_bytes);
    auto const& raw=texture.source_bytes;
    alpha_coverage::Chain coverage;
    if(allow_coverage && mip_policy.kind==1) {
        coverage=alpha_coverage::build(raw.data(),raw.size(),width,height,
                                      mip_policy.reference,format==VK_FORMAT_R8G8B8A8_SRGB);
        if(coverage.status!=alpha_coverage::Status::ready)
            std::fprintf(stderr,"[render.vulkan.material_mips] alpha_coverage=fallback reason=%s"
                " width=%u height=%u cutoff=%.7g\n",alpha_coverage::status_name(coverage.status),
                width,height,mip_policy.reference);
    }
    bool const coverage_upload=allow_coverage && mip_policy.kind==1 &&
        coverage.status==alpha_coverage::Status::ready;
    if(coverage_upload)material_mip_levels=static_cast<std::uint32_t>(coverage.levels.size());
    auto const* upload_data=coverage_upload?coverage.pixels.data():raw.data();
    auto const upload_bytes=coverage_upload?coverage.pixels.size():raw.size();
    diagnostics_.add(VulkanCounter::texture_upload_bytes,upload_bytes);
    diagnostics_.add(VulkanCounter::texture_uploads);
    VkBuffer staging=VK_NULL_HANDLE;
    VkDeviceMemory staging_memory=VK_NULL_HANDLE;
    VkCommandBuffer cmd=VK_NULL_HANDLE;
    VkFence transfer_fence=VK_NULL_HANDLE;
    bool submitted=false;
    VkResult upload_error=VK_SUCCESS;
    auto check_upload=[&](VkResult result,const char* operation) {
        if(result!=VK_SUCCESS)upload_error=result;
        check(result,operation);
    };
    auto cleanup_temp=[&] {
        if(transfer_fence)vkDestroyFence(device_,transfer_fence,nullptr);
        if(cmd)vkFreeCommandBuffers(device_,material_transfer_pool_,1,&cmd);
        if(staging)vkDestroyBuffer(device_,staging,nullptr);
        if(staging_memory)vkFreeMemory(device_,staging_memory,nullptr);
        cmd=VK_NULL_HANDLE;staging=VK_NULL_HANDLE;
        staging_memory=VK_NULL_HANDLE;
    };
    try {
        VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        image.imageType=VK_IMAGE_TYPE_2D;image.extent={width,height,1};
        image.format=format;image.mipLevels=material_mip_levels;image.arrayLayers=1;
        image.samples=VK_SAMPLE_COUNT_1_BIT;
        image.tiling=VK_IMAGE_TILING_OPTIMAL;
        image.usage=VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT;
        if(material_mip_levels>1&&!coverage_upload)image.usage|=VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        image.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
        check_upload(vkCreateImage(device_,&image,nullptr,&texture.image),
              "vkCreateImage(material)");
        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(device_,texture.image,&req);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize=req.size;
        ai.memoryTypeIndex=find_memory_type(req.memoryTypeBits,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        check_upload(vkAllocateMemory(device_,&ai,nullptr,&texture.memory),
              "vkAllocateMemory(material)");
        check_upload(vkBindImageMemory(device_,texture.image,texture.memory,0),
              "vkBindImageMemory(material)");
        VkImageViewCreateInfo iv{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        iv.image=texture.image;iv.viewType=VK_IMAGE_VIEW_TYPE_2D;
        iv.format=format;iv.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        iv.subresourceRange.levelCount=material_mip_levels;iv.subresourceRange.layerCount=1;
        check_upload(vkCreateImageView(device_,&iv,nullptr,&texture.view),
              "vkCreateImageView(material)");

        VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        buffer.size=upload_bytes;buffer.usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        check_upload(vkCreateBuffer(device_,&buffer,nullptr,&staging),
              "vkCreateBuffer(material staging)");
        vkGetBufferMemoryRequirements(device_,staging,&req);
        ai.allocationSize=req.size;
        ai.memoryTypeIndex=find_memory_type(req.memoryTypeBits,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        check_upload(vkAllocateMemory(device_,&ai,nullptr,&staging_memory),
              "vkAllocateMemory(material staging)");
        check_upload(vkBindBufferMemory(device_,staging,staging_memory,0),
              "vkBindBufferMemory(material staging)");
        void* mapped=nullptr;
        check_upload(vkMapMemory(device_,staging_memory,0,upload_bytes,0,&mapped),
              "vkMapMemory(material staging)");
        std::memcpy(mapped,upload_data,upload_bytes);
        frame_memory::copied(&NorthStarFrameMemoryCounters::texture_copy_bytes,upload_bytes);
        vkUnmapMemory(device_,staging_memory);

        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool=material_transfer_pool_;alloc.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        alloc.commandBufferCount=1;
        check_upload(vkAllocateCommandBuffers(device_,&alloc,&cmd),
              "vkAllocateCommandBuffers(material upload)");
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check_upload(vkBeginCommandBuffer(cmd,&begin),"vkBeginCommandBuffer(material upload)");
        VkImageSubresourceRange range{};
        range.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        range.levelCount=material_mip_levels;range.layerCount=1;
        VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        barrier.srcStageMask=VK_PIPELINE_STAGE_2_NONE;
        barrier.srcAccessMask=VK_ACCESS_2_NONE;
        barrier.dstStageMask=VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        barrier.dstAccessMask=VK_ACCESS_2_TRANSFER_WRITE_BIT;
        barrier.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        barrier.image=texture.image;barrier.subresourceRange=range;
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.imageMemoryBarrierCount=1;
        dependency.pImageMemoryBarriers=&barrier;
        vkCmdPipelineBarrier2(cmd,&dependency);
        if(coverage_upload) {
            // RGBA8 dimensions have at most 32 mip levels; each packed level
            // starts on a four-byte texel boundary in the one staging buffer.
            std::array<VkBufferImageCopy,32> copies{};
            for(std::uint32_t level=0;level<material_mip_levels;++level) {
                auto const& mip=coverage.levels[level];
                copies[level].bufferOffset=mip.offset;
                copies[level].imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,level,0,1};
                copies[level].imageExtent={mip.width,mip.height,1};
            }
            vkCmdCopyBufferToImage(cmd,staging,texture.image,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,material_mip_levels,copies.data());
        } else {
            VkBufferImageCopy copy{};
            copy.imageSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
            copy.imageSubresource.layerCount=1;
            copy.imageExtent={width,height,1};
            vkCmdCopyBufferToImage(cmd,staging,texture.image,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&copy);
        }
        // Each level transitions independently: transfer destination,
        // blit source, and finally fragment shader sampled read.
        std::int32_t mip_w=static_cast<std::int32_t>(width);
        std::int32_t mip_h=static_cast<std::int32_t>(height);
        barrier.subresourceRange.levelCount=1;
        for(std::uint32_t level=1;!coverage_upload&&level<material_mip_levels;++level) {
            barrier.subresourceRange.baseMipLevel=level-1;
            barrier.srcStageMask=VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
            barrier.srcAccessMask=VK_ACCESS_2_TRANSFER_WRITE_BIT;
            barrier.dstStageMask=VK_PIPELINE_STAGE_2_BLIT_BIT;
            barrier.dstAccessMask=VK_ACCESS_2_TRANSFER_READ_BIT;
            barrier.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            vkCmdPipelineBarrier2(cmd,&dependency);
            const auto next_w=std::max(1,mip_w/2);
            const auto next_h=std::max(1,mip_h/2);
            VkImageBlit blit{};
            blit.srcSubresource={VK_IMAGE_ASPECT_COLOR_BIT,level-1,0,1};
            blit.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,level,0,1};
            blit.srcOffsets[1]={mip_w,mip_h,1};
            blit.dstOffsets[1]={next_w,next_h,1};
            vkCmdBlitImage(cmd,texture.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                texture.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&blit,VK_FILTER_LINEAR);
            barrier.srcStageMask=VK_PIPELINE_STAGE_2_BLIT_BIT;
            barrier.srcAccessMask=VK_ACCESS_2_TRANSFER_READ_BIT;
            barrier.dstStageMask=VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
            barrier.dstAccessMask=VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
            barrier.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            barrier.newLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            vkCmdPipelineBarrier2(cmd,&dependency);
            mip_w=next_w;mip_h=next_h;
        }
        barrier.subresourceRange.baseMipLevel=coverage_upload?0u:material_mip_levels-1;
        barrier.subresourceRange.levelCount=coverage_upload?material_mip_levels:1u;
        barrier.srcStageMask=VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        barrier.srcAccessMask=VK_ACCESS_2_TRANSFER_WRITE_BIT;
        barrier.dstStageMask=VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        barrier.dstAccessMask=VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        barrier.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        vkCmdPipelineBarrier2(cmd,&dependency);
        check_upload(vkEndCommandBuffer(cmd),"vkEndCommandBuffer(material upload)");
        // Preallocate host bookkeeping before submission; after a successful
        // vkQueueSubmit, no vector growth may throw and drop an in-use buffer.
        pending_material_transfers_.reserve(pending_material_transfers_.size()+1);
        VkFenceCreateInfo fence_info{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        check_upload(vkCreateFence(device_,&fence_info,nullptr,&transfer_fence),
            "vkCreateFence(material upload)");
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;
        check_upload(vkQueueSubmit(queue_,1,&submit,transfer_fence),
              "vkQueueSubmit(material upload)");
        submitted=true;
        pending_material_transfers_.push_back(
            {staging,staging_memory,cmd,transfer_fence});
        staging=VK_NULL_HANDLE;
        staging_memory=VK_NULL_HANDLE;
        cmd=VK_NULL_HANDLE;
        transfer_fence=VK_NULL_HANDLE;
        if(coverage_upload)
            std::fprintf(stderr,"[render.vulkan.material_mips] alpha_coverage=enabled"
                " width=%u height=%u levels=%u cutoff=%.7g base_coverage=%.6f"
                " max_discrete_error=%.6f\n",width,height,material_mip_levels,
                mip_policy.reference,coverage.base_coverage,coverage.max_coverage_error);
        return texture; // GPU queue advances asynchronously; no CPU wait.
    }catch(...) {
        bool host_allocation_failure=false;
        try {throw;}catch(const std::bad_alloc&) {host_allocation_failure=true;}catch(...) {}
        // Errors after submission must not free resources still in GPU use.
        // This expensive fallback is restricted to exceptional failures.
        if(submitted)
            diagnostics_.time_wait(VulkanWaitKind::texture_queue_idle,
                [&] {return vkQueueWaitIdle(queue_);});
        cleanup_temp();
        if(texture.view)vkDestroyImageView(device_,texture.view,nullptr);
        if(texture.image)vkDestroyImage(device_,texture.image,nullptr);
        if(texture.memory)vkFreeMemory(device_,texture.memory,nullptr);
        if(coverage_upload&&!submitted && (host_allocation_failure ||
           upload_error==VK_ERROR_OUT_OF_HOST_MEMORY || upload_error==VK_ERROR_OUT_OF_DEVICE_MEMORY)) {
            std::fprintf(stderr,"[render.vulkan.material_mips] alpha_coverage=fallback"
                " reason=upload_out_of_memory width=%u height=%u cutoff=%.7g\n",
                width,height,mip_policy.reference);
            // Release optional CPU data before retrying the original base-only
            // staging/GPU-blit path. A second failure follows normal error handling.
            coverage=alpha_coverage::Chain{};
            std::vector<std::uint8_t>().swap(texture.source_bytes);
            return upload_material_texture(source,slot,false);
        }
        throw;
    }
}
void Renderer::upload_material_textures() {
    // Rigid/resident submissions can change cutoff/opacity without replacing
    // texel bytes. Check only their compact mip policy, never hash image bytes
    // on an otherwise unchanged frame.
    std::uint64_t mip_signature=14695981039346656037ull;
    auto add_policy=[&](MaterialSource const& source) {
        auto const key=mip_policy_key(material_mip_policy(source,0));
        for(unsigned i=0;i<8;++i) {
            mip_signature^=static_cast<std::uint8_t>(key>>(i*8u));
            mip_signature*=1099511628211ull;
        }
    };
    for(auto const& source:material_sources_)add_policy(source);
    for(auto const& source:skinned_sources_)add_policy(source.material);
    for(auto const& source:rigid_material_sources_)add_policy(source);
    for(auto const& source:resident_material_sources_)add_policy(source);
    if(!material_mip_policy_signature_valid_ || mip_signature!=material_mip_policy_signature_)
        material_textures_dirty_=true;
    if(!material_textures_dirty_)return;
    static bool policy_logged=false;
    if(!policy_logged) {
        std::fprintf(stderr,"[render.vulkan.material_mips] alpha_coverage_policy=%s\n",
                     alpha_coverage_enabled()?"enabled":"disabled");
        policy_logged=true;
    }
    diagnostics_.add(VulkanCounter::texture_descriptor_rebuilds);
    // Material draw records borrow descriptor sets even when all vertices match.
    ++material_pipeline_revision_;
    // Renderer::draw() has already waited for the previous graphics frame
    // fence. Material copies precede that submission on the same queue;
    // no material descriptor/image from the prior frame is still in use.
    // Avoid stalling unrelated GPU queues via vkDeviceWaitIdle here.
    reset_material_textures();
    const auto total=material_sources_.size()+skinned_sources_.size()+rigid_material_sources_.size()+resident_material_sources_.size();
    material_sets_.resize(total,VK_NULL_HANDLE);
    for(std::size_t batch_id=0;batch_id<total;++batch_id) {
        auto const material_end=material_sources_.size();
        auto const skin_end=material_end+skinned_sources_.size();
        auto const& source=batch_id<material_end?material_sources_[batch_id]:
            batch_id<skin_end?skinned_sources_[batch_id-material_end].material:
            batch_id<skin_end+rigid_material_sources_.size()?rigid_material_sources_[batch_id-skin_end]:
            resident_material_sources_[batch_id-skin_end-rigid_material_sources_.size()];
        std::array<VkDescriptorImageInfo,5> images{};
        for(std::uint32_t slot=0;slot<5;++slot) {
            auto const& bytes=source.textures[slot];
            auto const defaults=fallback_rgba(slot);
            auto const* data=bytes.empty()?defaults.data():bytes.data();
            auto const count=bytes.empty()?defaults.size():bytes.size();
            auto const width=bytes.empty()?1u:source.widths[slot];
            auto const height=bytes.empty()?1u:source.heights[slot];
            auto const format=(slot==4||(slot==0&&!source.sky_cloud_fields))?
                VK_FORMAT_R8G8B8A8_SRGB:VK_FORMAT_R8G8B8A8_UNORM;
            auto const mip_policy=material_mip_policy(source,slot);
            auto key=hash_texture(data,count,width,height,format,mip_policy);
            while(true) {
                auto it=material_texture_cache_.find(key);
                if(it==material_texture_cache_.end()) {
                    auto image=upload_material_texture(source,slot);
                    it=material_texture_cache_.emplace(key,std::move(image)).first;
                }
                if(it->second.width==width&&it->second.height==height &&
                   it->second.mip_policy==mip_policy.kind &&
                   it->second.mip_alpha_reference==mip_policy.reference &&
                   it->second.format==format&&it->second.source_bytes.size()==count&&
                   std::memcmp(it->second.source_bytes.data(),data,count)==0) {
                    images[slot]={material_sampler_,it->second.view,
                                  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
                    break;
                }
                ++key; // Deterministic handling of an actual hash collision.
            }
        }
        VkDescriptorSetAllocateInfo allocate{
            VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocate.descriptorPool=material_descriptor_pool_;
        allocate.descriptorSetCount=1;
        allocate.pSetLayouts=&material_set_layout_;
        check(vkAllocateDescriptorSets(device_,&allocate,&material_sets_[batch_id]),
              "vkAllocateDescriptorSets(material)");
        std::array<VkWriteDescriptorSet,5> writes{};
        for(std::uint32_t slot=0;slot<5;++slot) {
            auto& write=writes[slot];
            write.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            write.dstSet=material_sets_[batch_id];
            write.dstBinding=slot;
            write.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            write.descriptorCount=1;
            write.pImageInfo=&images[slot];
        }
        VkDescriptorBufferInfo lightBuffer{lights_buffer_,0,
            16+sizeof(NorthStarRenderLight)*dynamic_light_capacity_};
        VkWriteDescriptorSet lightWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        lightWrite.dstSet=material_sets_[batch_id];
        lightWrite.dstBinding=5;
        lightWrite.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        lightWrite.descriptorCount=1;
        lightWrite.pBufferInfo=&lightBuffer;
        vkUpdateDescriptorSets(device_,static_cast<std::uint32_t>(writes.size()),
                               writes.data(),0,nullptr);
        vkUpdateDescriptorSets(device_,1,&lightWrite,0,nullptr);
        VkDescriptorBufferInfo skyBufferInfo{
            sky_uniform_buffer_,0,(sizeof(NorthStarGpuSkyUniforms)+sizeof(NorthStarGpuCloudLayers)+
            sizeof(NorthStarGpuCelestialUniforms)+terrain_sampling::sky_private_tail_bytes+sizeof(weather::FoliageContactUniform))};
        VkWriteDescriptorSet skyWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        skyWrite.dstSet=material_sets_[batch_id];
        skyWrite.dstBinding=6;
        skyWrite.descriptorType=VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        skyWrite.descriptorCount=1;
        skyWrite.pBufferInfo=&skyBufferInfo;
        vkUpdateDescriptorSets(device_,1,&skyWrite,0,nullptr);
        if(!water_scene_view_||!water_scene_sampler_||!water_depth_sampler_||!depth_view_)
            throw std::runtime_error("Vulkan water descriptors are not initialized");
        VkDescriptorImageInfo waterColor{water_scene_sampler_,water_scene_view_,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo waterDepth{water_depth_sampler_,depth_view_,
            VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        // History bindings are unused by ordinary material shader variants.
        // Start them with a valid fallback; water draws replace them after
        // the frame fence with the correct read side of the ping-pong pair.
        VkWriteDescriptorSet waterWrites[4]{};
        for(unsigned i=0;i<4;++i) {
            waterWrites[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            waterWrites[i].dstSet=material_sets_[batch_id];
            waterWrites[i].dstBinding=7u+i;
            waterWrites[i].descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            waterWrites[i].descriptorCount=1;
        }
        waterWrites[0].pImageInfo=&waterColor;
        waterWrites[1].pImageInfo=&waterDepth;
        waterWrites[2].pImageInfo=&waterColor;
        waterWrites[3].pImageInfo=&waterColor;
        vkUpdateDescriptorSets(device_,4,waterWrites,0,nullptr);
    }
    material_textures_dirty_=false;
    material_mip_policy_signature_=mip_signature;
    material_mip_policy_signature_valid_=true;
}
void Renderer::create_material_pipeline() {
    ++material_pipeline_revision_;
    const auto shader=[&](const std::uint32_t* words,std::size_t count,
                          VkShaderModule& target) {
        VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        ci.codeSize=count*4;ci.pCode=words;
        check(vkCreateShaderModule(device_,&ci,nullptr,&target),
              "vkCreateShaderModule(material)");
    };
    shader(shaders::material_vertex,std::size(shaders::material_vertex),
           material_vertex_shader_);
    if(csm_enabled_)
        shader(shaders::material_fragment_csm,
               std::size(shaders::material_fragment_csm),
               material_fragment_shader_);
    else
        shader(shaders::material_fragment,
               std::size(shaders::material_fragment),
               material_fragment_shader_);
    VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    std::array<VkDescriptorSetLayout,2> layouts{
        material_set_layout_,csm_descriptor_layout_};
    layout.setLayoutCount=csm_enabled_?2u:1u;
    layout.pSetLayouts=layouts.data();
    const VkPushConstantRange rigid_push{VK_SHADER_STAGE_VERTEX_BIT,0,sizeof(RigidMaterialPush)};
    layout.pushConstantRangeCount=1;
    layout.pPushConstantRanges=&rigid_push;
    check(vkCreatePipelineLayout(device_,&layout,nullptr,&material_pipeline_layout_),
          "vkCreatePipelineLayout(material)");
    material_pipeline_=create_pipeline_for_material_fragment(
        material_fragment_shader_,0);
    VkShaderModule rigid_vertex=VK_NULL_HANDLE;
    shader(shaders::material_rigid_vertex,std::size(shaders::material_rigid_vertex),
           rigid_vertex);
    try {
        rigid_material_pipeline_=create_pipeline_for_material_fragment(
            material_fragment_shader_,0,false,rigid_vertex,true);
        if(deferred_enabled_) {
            VkShaderModuleCreateInfo gb{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            gb.codeSize=gbuffer_v2_?
                sizeof(shaders::material_gbuffer_fragment_v2):
                sizeof(shaders::material_gbuffer_fragment);
            gb.pCode=gbuffer_v2_?shaders::material_gbuffer_fragment_v2:
                                   shaders::material_gbuffer_fragment;
            VkShaderModule module=VK_NULL_HANDLE;
            check(vkCreateShaderModule(device_,&gb,nullptr,&module),
                  "vkCreateShaderModule(material GBuffer)");
            try {
                material_gbuffer_pipeline_=create_pipeline_for_material_fragment(
                    module,0,true);
                rigid_gbuffer_pipeline_=create_pipeline_for_material_fragment(
                    module,0,true,rigid_vertex,true);
            } catch(...) {
                vkDestroyShaderModule(device_,module,nullptr);
                throw;
            }
            vkDestroyShaderModule(device_,module,nullptr);
        }
    } catch(...) {
        vkDestroyShaderModule(device_,rigid_vertex,nullptr);
        throw;
    }
    vkDestroyShaderModule(device_,rigid_vertex,nullptr);
}
VkPipeline Renderer::create_pipeline_for_material_fragment(
    VkShaderModule fragment,std::uint32_t blend_mode,bool deferred,
    VkShaderModule vertex_override,bool rigid,bool water_temporal) {
    if(deferred && blend_mode>=2)
        throw std::invalid_argument("Translucent GBuffer material is unsupported");
    if(!fragment||blend_mode>4)
        throw std::invalid_argument("Invalid Vulkan material pipeline variant");
    VkPipelineShaderStageCreateInfo stages[2]{};
    for(unsigned i=0;i<2;++i) {
        stages[i].sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage=i?VK_SHADER_STAGE_FRAGMENT_BIT:VK_SHADER_STAGE_VERTEX_BIT;
        stages[i].module=i?fragment:(vertex_override?vertex_override:material_vertex_shader_);
        stages[i].pName="main";
    }
    VkVertexInputBindingDescription binding{0,sizeof(MaterialClipVertex),
                                             VK_VERTEX_INPUT_RATE_VERTEX};
    std::array<VkVertexInputAttributeDescription,6> attributes{{
        {0,0,VK_FORMAT_R32G32B32A32_SFLOAT,offsetof(MaterialClipVertex,clip)},
        {1,0,VK_FORMAT_R32G32_SFLOAT,offsetof(MaterialClipVertex,uv)},
        {2,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(MaterialClipVertex,normal)},
        {3,0,VK_FORMAT_R32G32B32A32_SFLOAT,offsetof(MaterialClipVertex,tint)},
        {4,0,VK_FORMAT_R32G32B32A32_SFLOAT,offsetof(MaterialClipVertex,params)},
        {5,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(MaterialClipVertex,world)}
    }};
    VkPipelineVertexInputStateCreateInfo vertex{
        VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vertex.vertexBindingDescriptionCount=1;vertex.pVertexBindingDescriptions=&binding;
    vertex.vertexAttributeDescriptionCount=static_cast<std::uint32_t>(attributes.size());
    vertex.pVertexAttributeDescriptions=attributes.data();
    if(rigid) {
        vertex.vertexBindingDescriptionCount=static_cast<std::uint32_t>(rigid_bindings.size());
        vertex.pVertexBindingDescriptions=rigid_bindings.data();
        vertex.vertexAttributeDescriptionCount=static_cast<std::uint32_t>(rigid_attributes.size());
        vertex.pVertexAttributeDescriptions=rigid_attributes.data();
    }
    VkPipelineInputAssemblyStateCreateInfo assembly{
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{
        VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount=1;viewport.scissorCount=1;
    VkPipelineRasterizationStateCreateInfo raster{
        VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode=VK_POLYGON_MODE_FILL;
    raster.cullMode=VK_CULL_MODE_NONE;
    raster.frontFace=VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth=1.f;
    VkPipelineMultisampleStateCreateInfo multisample{
        VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depth{
        VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depth.depthTestEnable=VK_TRUE;
    depth.depthWriteEnable=blend_mode>=2?VK_FALSE:VK_TRUE;
    depth.depthCompareOp=VK_COMPARE_OP_LESS;
    std::array<VkPipelineColorBlendAttachmentState,4> writes{};
    for(auto& write:writes)
        write.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|
                             VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
    // Water already composites transmission exactly once and outputs alpha 1.
    // Disable blending on all MRTs so history confidence/geometry stay exact
    // and no independentBlend device feature is required.
    if(blend_mode>=2 && !water_temporal) {
        writes[0].blendEnable=VK_TRUE;
        writes[0].srcColorBlendFactor=blend_mode==4?VK_BLEND_FACTOR_ZERO:VK_BLEND_FACTOR_SRC_ALPHA;
        writes[0].dstColorBlendFactor=blend_mode==3?VK_BLEND_FACTOR_ONE:(blend_mode==4?VK_BLEND_FACTOR_SRC_COLOR:VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
        writes[0].colorBlendOp=VK_BLEND_OP_ADD;
        writes[0].srcAlphaBlendFactor=blend_mode>=3?VK_BLEND_FACTOR_ZERO:VK_BLEND_FACTOR_ONE;
        writes[0].dstAlphaBlendFactor=blend_mode>=3?VK_BLEND_FACTOR_ONE:VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        writes[0].alphaBlendOp=VK_BLEND_OP_ADD;
    }
    VkPipelineColorBlendStateCreateInfo blend{
        VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount=water_temporal?3u:(deferred?(gbuffer_v2_?4u:3u):1u);
    blend.pAttachments=writes.data();
    VkDynamicState dynamic_states[]{VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{
        VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount=2;dynamic.pDynamicStates=dynamic_states;
    VkPipelineRenderingCreateInfo rendering{
        VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount=blend.attachmentCount;
    VkFormat forward_format=hdr_enabled_?hdr_format_:format_;
    const std::array<VkFormat,3> water_formats{
        forward_format,VK_FORMAT_R16G16B16A16_SFLOAT,VK_FORMAT_R32G32B32A32_SFLOAT};
    rendering.pColorAttachmentFormats=water_temporal?water_formats.data():
        (deferred?gbuffer_formats_.data():&forward_format);
    rendering.depthAttachmentFormat=depth_format_;
    VkGraphicsPipelineCreateInfo pipeline{
        VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    pipeline.pNext=&rendering;
    pipeline.stageCount=2;pipeline.pStages=stages;
    pipeline.pVertexInputState=&vertex;
    pipeline.pInputAssemblyState=&assembly;
    pipeline.pViewportState=&viewport;
    pipeline.pRasterizationState=&raster;
    pipeline.pMultisampleState=&multisample;
    pipeline.pDepthStencilState=&depth;
    pipeline.pColorBlendState=&blend;
    pipeline.pDynamicState=&dynamic;
    pipeline.layout=material_pipeline_layout_;
    VkPipeline created=VK_NULL_HANDLE;
    check(create_cached_graphics_pipelines(1,&pipeline,&created),
          "vkCreateGraphicsPipelines(material)");
    return created;
}
VkPipeline Renderer::material_graph_pipeline(
    const std::string& prefix,std::uint32_t blend_mode,bool deferred,bool rigid) {
    if(prefix.empty() && blend_mode==0)
        return rigid?(deferred?rigid_gbuffer_pipeline_:rigid_material_pipeline_):(deferred?material_gbuffer_pipeline_:material_pipeline_);
    auto key=std::string(rigid?"R|":"")+(deferred?"G|":"F|")+std::to_string(blend_mode)+"|"+prefix;
    if(auto found=material_variant_pipelines_.find(key);
       found!=material_variant_pipelines_.end())return found->second;
    if(material_variant_pipelines_.size()>=128)
        throw std::runtime_error("Vulkan material graph PSO budget exceeded");
    std::string glsl(shaders::material_fragment_glsl);
    auto const directive=glsl.find('\n');
    if(directive==std::string::npos || glsl.rfind("#version",0)!=0)
        throw std::logic_error("Invalid embedded Vulkan Material Graph GLSL");
    glsl.insert(directive+1,
        (deferred?std::string("#define NS_GBUFFER 1\n")+
             (gbuffer_v2_?std::string("#define NS_GBUFFER_V2 1\n"):
                           std::string{}):std::string{})+
        (!deferred && csm_enabled_?
            std::string("#define NS_FORWARD_CSM 1\n"):std::string{})+
        prefix);
    if(prefix.find("NS_GPU_SKY")!=std::string::npos) {
        const auto main_pos=glsl.find("void main() {");
        if(main_pos==std::string::npos)
            throw std::logic_error("GPU Sky missing GLSL fragment entrypoint");
        glsl.insert(main_pos,northstarcpp::shaders::sky_atmosphere_glsl);
    }
    auto bytecode=compile_material_fragment_spirv(glsl);
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize=bytecode.size()*sizeof(std::uint32_t);
    ci.pCode=bytecode.data();
    VkShaderModule module=VK_NULL_HANDLE;
    check(vkCreateShaderModule(device_,&ci,nullptr,&module),
          "vkCreateShaderModule(Material Graph SPIR-V)");
    VkShaderModule vertex=VK_NULL_HANDLE;
    try {
        if(rigid){
            VkShaderModuleCreateInfo vi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            vi.codeSize=sizeof(shaders::material_rigid_vertex);vi.pCode=shaders::material_rigid_vertex;
            check(vkCreateShaderModule(device_,&vi,nullptr,&vertex),"Resident masked rigid vertex");
        }
        const bool water_temporal=!deferred && !rigid &&
            prefix.find("#define NS_WATER_TEMPORAL 1")!=std::string::npos;
        auto pipeline=create_pipeline_for_material_fragment(
            module,blend_mode,deferred,vertex,rigid,water_temporal);
        material_variant_pipelines_.emplace(key,pipeline);
        if(vertex)vkDestroyShaderModule(device_,vertex,nullptr);
        vkDestroyShaderModule(device_,module,nullptr);
        return pipeline;
    }catch(...) {
        if(vertex)vkDestroyShaderModule(device_,vertex,nullptr);
        vkDestroyShaderModule(device_,module,nullptr);
        throw;
    }
}
void Renderer::collect_material_vertices(const FrameProjection& projection) {
    // Reuse the projected mesh and its resident GPU buffer only when every
    // input that influences clip-space vertices or draw PSOs is unchanged.
    const std::array<float,11> key{
        projection.eye[0],projection.eye[1],projection.eye[2],
        projection.near_clip,projection.far_clip,projection.factor,
        projection.aspect,projection.cy,projection.sy,projection.cp,projection.sp};
    const bool gpu_sky=gpu_sky_uniforms_.flags[0]>.5f;
    const bool reuse_vertices=material_projection_cached_ &&
        material_projection_key_==key && material_vertices_buffer_ && material_vertices_memory_;
    if(reuse_vertices &&
       material_projection_input_revision_==material_input_revision_ &&
       material_projection_pipeline_revision_==material_pipeline_revision_ &&
       material_projection_sky_==gpu_sky &&
       material_projection_deferred_==deferred_enabled_) {
        ++material_projection_reuse_hits_;
        return;
    }
    material_projection_cached_=false; // exceptions must not reuse stale data
    prepare_material_draws(projection,reuse_vertices);
    auto const bytes=material_frame_vertices_.size()*sizeof(MaterialClipVertex);
    if(bytes>max_material_vertex_bytes_)
        throw std::runtime_error("Vulkan transformed material buffer overflow");
    if(bytes>material_vertex_capacity_bytes_) {
        ensure_material_vertex_capacity(static_cast<VkDeviceSize>(bytes));
        material_upload_ranges_.clear();
        mark_material_vertices_dirty(0,material_frame_vertices_.size());
    }
    if(!material_upload_ranges_.empty()) {
        void* mapped=nullptr;
        check(vkMapMemory(device_,material_vertices_memory_,0,bytes,0,&mapped),
              "vkMapMemory(material vertices)");
        std::size_t uploaded=0;
        auto* destination=static_cast<unsigned char*>(mapped);
        for(auto const& range:material_upload_ranges_) {
            auto const size=(range.end-range.first)*sizeof(MaterialClipVertex);
            std::memcpy(destination+range.first*sizeof(MaterialClipVertex),
                        material_frame_vertices_.data()+range.first,size);
            uploaded+=size;
        }
        vkUnmapMemory(device_,material_vertices_memory_);
        diagnostics_.add(VulkanCounter::material_vertex_upload_bytes,uploaded);
        frame_memory::copied(&NorthStarFrameMemoryCounters::geometry_copy_bytes,uploaded);
    }
    material_projection_key_=key;
    material_projection_input_revision_=material_input_revision_;
    material_projection_pipeline_revision_=material_pipeline_revision_;
    material_projection_sky_=gpu_sky;
    material_projection_deferred_=deferred_enabled_;
    material_projection_cached_=true;
}
} // namespace northstarcpp::render::vulkan

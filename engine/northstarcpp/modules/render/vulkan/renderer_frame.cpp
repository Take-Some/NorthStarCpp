#include "renderer_private.hpp"
#include "renderer_material_cpu_profile.hpp"
#include "terrain_sampling.hpp"
#include "../shared/diagnostics/gpu_capture_ppm.hpp"
#include "../shared/diagnostics/fp16_emissive_stats.hpp"
#include "../shared/fog/height_fog.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string>

namespace northstarcpp::render::vulkan {
namespace {
void check(VkResult code,const char* action) {
    if(code!=VK_SUCCESS)
        throw std::runtime_error(std::string(action)+": VkResult="+
                                 std::to_string(static_cast<int>(code)));
}
}
void Renderer::set_sky(const NorthStarSky* source) {
    if(!source) {
        sky_enabled_=false;sky_pending_=false;sky_pending_source_={};
        if(material_sky_index_<material_sources_.size()) {
            material_sources_.erase(material_sources_.begin()+
                                    static_cast<std::ptrdiff_t>(material_sky_index_));
            ++material_input_revision_;
        }
        material_sky_index_=static_cast<std::size_t>(-1);
        material_textures_dirty_=true;
        sky_clear_={0.037f,0.055f,0.09f,1.f};return;
    }
    // Convert the authored YDD/YTD sky mesh and RGBA8 texture into a
    // regular unlit material. Ordinary Vulkan materials can render a dome.
    if(!source->vertices||!source->indices||!source->rgba8||
       !source->vertex_count||!source->index_count||
       source->index_count%3u||source->vertex_count>200000u||
       source->index_count>1200000u||!source->width||!source->height||
       source->width>8192u||source->height>8192u||
       std::uint64_t(source->width)*source->height*4u>64ull*1024*1024 ||
       !std::isfinite(source->tint_r)||!std::isfinite(source->tint_g)||
       !std::isfinite(source->tint_b))
        throw std::invalid_argument("Invalid Vulkan sky mesh or texture");
    MaterialSource sky{};
    sky.tint={source->tint_r,source->tint_g,source->tint_b,1.f};
    sky.metallic=0.f;sky.roughness=1.f;sky.unlit=1u;
    sky.sky_cloud_fields=gpu_sky_uniforms_.flags[0]>.5f;
    sky.widths[0]=source->width;sky.heights[0]=source->height;
    const auto bytes=std::size_t(source->width)*source->height*4u;
    sky.textures[0].assign(source->rgba8,source->rgba8+bytes);
    sky.vertices.reserve(source->index_count);
    for(std::uint32_t i=0;i<source->index_count;++i) {
        const auto index=source->indices[i];
        if(index>=source->vertex_count)
            throw std::invalid_argument("Sky index out of bounds");
        const auto& v=source->vertices[index];
        if(!std::isfinite(v.x)||!std::isfinite(v.y)||
           !std::isfinite(v.z)||!std::isfinite(v.u)||!std::isfinite(v.v))
            throw std::invalid_argument("Sky vertex contains NaN/Inf");
        sky.vertices.push_back({v.x,v.y,v.z,0.f,1.f,0.f,v.u,v.v});
    }
    // set_sky() is a first-class render API, independent of calls to
    // set_material_batches(). Keep the authored batch list untouched and
    // directly update the resident sky slot, including sky-only scenes.
    if(material_sky_index_<material_sources_.size()) {
        material_sources_[material_sky_index_]=std::move(sky);
    }else {
        material_sources_.push_back(std::move(sky));
        material_sky_index_=material_sources_.size()-1;
    }
    sky_enabled_=true;sky_pending_=false;
    material_textures_dirty_=true;
    ++material_input_revision_;
}
void Renderer::set_gpu_sky_uniforms(const NorthStarGpuSkyUniforms* source,
    const NorthStarGpuCelestialUniforms* celestial) {
    if(!source) {gpu_sky_uniforms_={}; gpu_sky_celestial_={0.f,1.f,0.f,0.f};height_fog_density_=0.f;return;}
    auto const* values=reinterpret_cast<float const*>(source);
    for(std::size_t i=0;i<sizeof(*source)/sizeof(float);++i)
        if(!std::isfinite(values[i]))
            throw std::invalid_argument("Non-finite Vulkan GPU Sky uniforms");
    if(source->atmosphere[0]<0.f||source->atmosphere[0]>1.f||
       source->atmosphere[1]<0.f||source->atmosphere[1]>1.f||
       source->cloud[0]<0.f||source->cloud[0]>1.f||
       source->cloud[2]<0.f)
        throw std::invalid_argument("Vulkan Sky uniform value outside range");
    if(source->sun_direction[3]<0.f||source->sun_direction[3]>.25f)
        throw std::invalid_argument("Vulkan sky fog density out of range");
    if(celestial &&
       (!std::isfinite(celestial->latitude_sine) || std::abs(celestial->latitude_sine)>1.f ||
        !std::isfinite(celestial->latitude_cosine) || celestial->latitude_cosine<0.f ||
        celestial->latitude_cosine>1.f || !std::isfinite(celestial->sidereal_angle) ||
        std::abs(celestial->sidereal_angle)>3.142f || !std::isfinite(celestial->star_density) ||
        celestial->star_density<0.f || celestial->star_density>1.f))
        throw std::invalid_argument("Invalid Vulkan celestial uniforms");
    gpu_sky_celestial_=celestial?*celestial:NorthStarGpuCelestialUniforms{0.f,1.f,0.f,0.f};
    gpu_sky_uniforms_=*source; // no GPU wait or texture updates
    height_fog_density_=source->flags[0]>.5f?
        source->sun_direction[3]:0.f;
}
void Renderer::request_capture() {
    if(capture_requested_ || capture_inflight_)
        throw std::runtime_error("Vulkan GPU capture already pending");
    capture_rgba_.clear();
    capture_width_=capture_height_=0;
    capture_emissive_offset_=0;
    capture_requested_=true;
}
void Renderer::complete_capture() {
    if(!capture_inflight_)return;
    auto const status=vkGetFenceStatus(device_,completed_);
    if(status==VK_NOT_READY)return; // Poll: never submit or wait on this path.
    check(status,"vkGetFenceStatus(async capture)");
    auto const bytes=std::size_t(capture_width_)*capture_height_*4u;
    if(!bytes||bytes>readback_capacity_)
        throw std::runtime_error("Vulkan async GPU capture staging overflow");
    void* mapped=nullptr;
    const auto map_bytes=capture_emissive_offset_?
        capture_emissive_offset_+std::size_t(capture_width_)*capture_height_*8u:bytes;
    if(map_bytes>readback_capacity_)throw std::runtime_error("FP16 readback overflow");
    check(vkMapMemory(device_,readback_memory_,0,map_bytes,0,&mapped),
          "vkMapMemory(async capture)");
    auto const* source=static_cast<const std::uint8_t*>(mapped);
    capture_rgba_.resize(bytes);
    // Public capture ABI expects RGBA8; Vulkan swapchain is usually BGRA8.
    const bool bgra=format_==VK_FORMAT_B8G8R8A8_UNORM||
                    format_==VK_FORMAT_B8G8R8A8_SRGB;
    const bool packed10=format_==VK_FORMAT_A2B10G10R10_UNORM_PACK32;
    for(std::size_t i=0;i<bytes;i+=4) {
        if(packed10) {
            std::uint32_t pixel=0;
            std::memcpy(&pixel,source+i,sizeof(pixel));
            capture_rgba_[i]=static_cast<std::uint8_t>(((pixel&1023u)*255u+511u)/1023u);
            capture_rgba_[i+1]=static_cast<std::uint8_t>((((pixel>>10u)&1023u)*255u+511u)/1023u);
            capture_rgba_[i+2]=static_cast<std::uint8_t>((((pixel>>20u)&1023u)*255u+511u)/1023u);
            capture_rgba_[i+3]=255;
        } else {
            capture_rgba_[i]=source[i+(bgra?2:0)];
            capture_rgba_[i+1]=source[i+1];
            capture_rgba_[i+2]=source[i+(bgra?0:2)];
            capture_rgba_[i+3]=source[i+3];
        }
    }
    if(capture_emissive_offset_)
        northstarcpp::render::diagnostics::report_fp16_emissive(
            "vulkan",source+capture_emissive_offset_,capture_width_,
            capture_height_,std::size_t(capture_width_)*8u);
    capture_emissive_offset_=0;
    vkUnmapMemory(device_,readback_memory_);
    capture_inflight_=false;
}
bool Renderer::read_capture(std::uint8_t* pixels,std::uint32_t capacity,
                             std::uint32_t* width,std::uint32_t* height) {
    if(!width||!height)
        throw std::invalid_argument("Vulkan capture width/height pointers missing");
    complete_capture();
    if(capture_rgba_.empty())return false;
    *width=capture_width_;*height=capture_height_;
    if(!pixels && !capacity)return true;
    if(!pixels||capacity<capture_rgba_.size())
        throw std::invalid_argument("Vulkan capture output buffer too small");
    std::memcpy(pixels,capture_rgba_.data(),capture_rgba_.size());
    return true;
}
bool Renderer::device_info(NorthStarRenderDeviceInfo& result) const noexcept {
    if(!physical_)return false;
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(physical_,&props);
    result={};
    result.abi_version=NORTHSTARCPP_RENDER_DEVICE_ABI;
    result.struct_size=sizeof(result);
    result.backend=NORTHSTARCPP_RENDER_DEVICE_VULKAN;
    result.software=props.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU?1u:0u;
    result.vendor_id=props.vendorID;result.device_id=props.deviceID;
    result.api_version=props.apiVersion;
    std::strncpy(result.adapter_name_utf8,props.deviceName,
                 sizeof(result.adapter_name_utf8)-1);
    return true;
}
bool Renderer::timing(NorthStarRenderTimingStats& stats) {
    if(timing_pending_) {
        const auto status=vkGetFenceStatus(device_,completed_);
        if(status!=VK_NOT_READY) {
            check(status,"vkGetFenceStatus(frame timing)");
            collect_completed_gpu_timing();
            timing_pending_=false;
        }
    }
    stats=last_timing_;
    return stats.valid!=0;
}
NorthStarResidentTimingStats Renderer::resident_timing_stats(){
    if(timing_pending_){
        const auto status=vkGetFenceStatus(device_,completed_);
        if(status==VK_NOT_READY)return last_resident_timing_;
        check(status,"vkGetFenceStatus(resident timing)");
        collect_completed_gpu_timing();timing_pending_=false;
    }
    return last_resident_timing_;
}
bool Renderer::material_timing(NorthStarMaterialTimingReport& result) {
    if(material_timing_pending_) {
        // Query availability alone can describe the old contents of a pool
        // whose reset is still queued. Its submission fence owns the result.
        const auto status=vkGetFenceStatus(device_,completed_);
        if(status!=VK_NOT_READY) {
            check(status,"vkGetFenceStatus(material timing)");
            collect_completed_material_timing();
        }
    }
    result=last_material_timing_;
    result.struct_size=sizeof(result);
    return result.valid!=0;
}
void Renderer::collect_completed_material_timing() {
    if(!material_timing_pending_)return;
    NorthStarMaterialTimingReport result{};
    result.struct_size=sizeof(result);
    if(!material_timing_queries_ || !timestamp_period_ns_ ||
       !timestamp_valid_bits_ || !material_timing_count_) {
        last_material_timing_=result;
        material_timing_pending_=false;
        return;
    }
    std::array<std::uint64_t,2u*NORTHSTARCPP_MATERIAL_TIMING_MAX_SCOPES> ticks{};
    auto const count=2u*material_timing_count_;
    auto status=vkGetQueryPoolResults(device_,material_timing_queries_,
        0,count,sizeof(std::uint64_t)*count,ticks.data(),
        sizeof(std::uint64_t),VK_QUERY_RESULT_64_BIT);
    if(status==VK_NOT_READY)return;
    check(status,"vkGetQueryPoolResults(material timing)");
    auto const mask=timestamp_valid_bits_>=64?
        UINT64_MAX:((std::uint64_t{1}<<timestamp_valid_bits_)-1);
    result.scope_count=material_timing_count_;
    result.truncated=material_timing_truncated_;
    result.timestamp_frequency_hz=static_cast<std::uint64_t>(
        1e9/timestamp_period_ns_);
    for(unsigned i=0;i<material_timing_count_;++i) {
        auto entry=material_timing_scopes_[i];
        const auto start=ticks[2u*i]&mask;
        const auto end=ticks[2u*i+1u]&mask;
        const auto delta=(end-start)&mask;
        // VK_SUCCESS establishes query availability. Counter zero and equal
        // timestamps are valid, including at a coarse timestamp resolution.
        entry.gpu_ms=double(delta)*timestamp_period_ns_/1e6;
        entry.valid=1;
        result.scopes[i]=entry;
    }
    result.valid=1;
    last_material_timing_=result;
    material_timing_pending_=false;
}
void Renderer::collect_vertices(const NorthStarRenderFrame& frame,
                                const FrameProjection& projection) {
    prepare_primitive_draws(frame,projection);
    if(frame_vertices_.size()*sizeof(ColoredVertex)>max_vertex_bytes_)
        throw std::runtime_error("Vulkan vertex staging capacity exceeded");
    render_vertices_=static_cast<std::uint32_t>(frame_vertices_.size());
    if(render_vertices_) {
        void* mapped=nullptr;
        check(vkMapMemory(device_,vertices_memory_,0,
            frame_vertices_.size()*sizeof(ColoredVertex),0,&mapped),"vkMapMemory(vertices)");
        std::memcpy(mapped,frame_vertices_.data(),
            frame_vertices_.size()*sizeof(ColoredVertex));
        vkUnmapMemory(device_,vertices_memory_);
    }
}
void Renderer::record_opaque(VkCommandBuffer cmd,std::uint32_t image,
                              const NorthStarRenderFrame& frame) {
    VkRenderingAttachmentInfo attachment{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    const bool world_hdr=hdr_enabled_&&std::any_of(
        world_surface_ids_.begin(),world_surface_ids_.end(),
        [](std::uint32_t id){return id!=0;});
    attachment.imageView=world_hdr?hdr_scene_view_:image_views_.at(image);
    attachment.imageLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachment.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachment.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
    for(unsigned i=0;i<4;++i)attachment.clearValue.color.float32[i]=sky_clear_[i];
    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea.extent=extent_;
    rendering.layerCount=1;
    rendering.colorAttachmentCount=1;
    rendering.pColorAttachments=&attachment;
    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    depth.imageView=depth_view_;
    depth.imageLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depth.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.storeOp=has_water_materials()?VK_ATTACHMENT_STORE_OP_STORE:
        VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.clearValue.depthStencil={1.f,0};
    rendering.pDepthAttachment=&depth;
    vkCmdBeginRendering(cmd,&rendering);
    if(render_vertices_) {
        VkViewport viewport{0.f,0.f,static_cast<float>(extent_.width),
                            static_cast<float>(extent_.height),0.f,1.f};
        VkRect2D scissor{};scissor.extent=extent_;
        vkCmdSetViewport(cmd,0,1,&viewport);
        vkCmdSetScissor(cmd,0,1,&scissor);
        const bool textured_world=std::any_of(
            world_surface_ids_.begin(),world_surface_ids_.end(),
            [](std::uint32_t id){return id>0;});
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
                          textured_world?
                           (world_hdr?world_pipeline_hdr_:world_pipeline_):
                           (world_hdr?pipeline_hdr_:pipeline_));
        // Forward fog push: camera origin and density, sky-derived haze tint.
        // Both primitive and BCn world pipelines use this 32-byte layout.
        struct ForwardAtmosphere {float camera[4];float haze[4];} fog{};
        static_assert(sizeof(fog)==32);
        fog.camera[0]=frame.camera_x;
        fog.camera[1]=frame.camera_y;
        fog.camera[2]=frame.camera_z;
        fog.camera[3]=height_fog_density_;
        const float daylight=std::clamp(gpu_sky_uniforms_.atmosphere[0],0.f,1.f);
        const float night_haze[3]={.055f,.075f,.11f};
        const float day_haze[3]={.23f,.315f,.395f};
        for(unsigned c=0;c<3;++c)
            fog.haze[c]=night_haze[c]+daylight*(day_haze[c]-night_haze[c]);
        vkCmdPushConstants(cmd,textured_world?world_pipeline_layout_:pipeline_layout_,
            VK_SHADER_STAGE_FRAGMENT_BIT,0,sizeof(fog),&fog);
        if(textured_world) {
            vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
                world_pipeline_layout_,0,1,&world_set_,0,nullptr);
            if(csm_enabled_)
                vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
                    world_pipeline_layout_,1,1,&csm_descriptor_set_,0,nullptr);
        }
        const VkDeviceSize offset=0;
        vkCmdBindVertexBuffers(cmd,0,1,&vertices_buffer_,&offset);
        vkCmdDraw(cmd,render_vertices_,1,0,0);
    }
    if(!material_draws_.empty()||!skin_draws_.empty()||!rigid_draws_.empty()||!resident_active_.empty()) {
        VkViewport viewport{0.f,0.f,static_cast<float>(extent_.width),
                            static_cast<float>(extent_.height),0.f,1.f};
        VkRect2D scissor{};scissor.extent=extent_;
        vkCmdSetViewport(cmd,0,1,&viewport);
        vkCmdSetScissor(cmd,0,1,&scissor);
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,material_pipeline_);
        if(csm_enabled_)
            vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
                material_pipeline_layout_,1,1,&csm_descriptor_set_,0,nullptr);
        draw_rigid_materials(cmd,false,frame);
        draw_resident_materials(cmd,false,frame);
        const VkDeviceSize offset=0;
        vkCmdBindVertexBuffers(cmd,0,1,&material_vertices_buffer_,&offset);
        // Draw opaque/masked before translucent irrespective of host order.
        for(unsigned pass=0;pass<2;++pass) {
            if(pass==0 && !skin_draws_.empty()) {
                vkCmdBindVertexBuffers(cmd,0,1,&skin_output_.handle,&offset);
                for(const auto& skin:skin_draws_) {
                    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
                                      skin.pipeline);
                    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
                        material_pipeline_layout_,0,1,&skin.textures,0,nullptr);
                    vkCmdDraw(cmd,skin.count,1,skin.first,0);
                }
                vkCmdBindVertexBuffers(cmd,0,1,&material_vertices_buffer_,&offset);
            }
            for(const auto& batch:material_draws_) {
                if((batch.blend_mode>=2)!=(pass==1))continue;
                if(pass==1 && batch.source_index<material_sources_.size() &&
                   material_sources_[batch.source_index].shading_model==6u)continue;
                vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,batch.pipeline);
                vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
                    material_pipeline_layout_,0,1,&batch.textures,0,nullptr);
                vkCmdDraw(cmd,batch.count,1,batch.first,0);
            }
        }
    }
    if(has_resident_wetness())draw_resident_materials(cmd,false,frame,true);
    vkCmdEndRendering(cmd);
    if(has_water_materials())record_water_pass(cmd,
        world_hdr?hdr_scene_image_:images_.at(image),
        world_hdr?hdr_scene_view_:image_views_.at(image));
}

bool Renderer::has_water_materials() const noexcept {
    for(const auto& draw:material_draws_)
        if(draw.blend_mode>=2u && draw.source_index<material_sources_.size() &&
           material_sources_[draw.source_index].shading_model==6u)return true;
    return false;
}

void Renderer::record_water_pass(VkCommandBuffer cmd,VkImage color_image,VkImageView color_view) {
    if(!has_water_materials())return;
    if(!water_scene_image_||!water_scene_view_||!depth_view_)
        throw std::runtime_error("Vulkan water pass resources unavailable");
    const bool profile=timing_queries_ && !water_timing_recorded_ &&
        std::getenv("NORTHSTARCPP_WATER_PROFILE") &&
        std::strcmp(std::getenv("NORTHSTARCPP_WATER_PROFILE"),"1")==0;
    if(profile)vkCmdWriteTimestamp2(cmd,VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,7);
    VkImageMemoryBarrier2 barriers[3]{};
    for(auto& barrier:barriers)barrier.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    barriers[0].srcStageMask=VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    barriers[0].srcAccessMask=VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    barriers[0].dstStageMask=VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    barriers[0].dstAccessMask=VK_ACCESS_2_TRANSFER_READ_BIT;
    barriers[0].oldLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barriers[0].newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barriers[0].srcQueueFamilyIndex=barriers[0].dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
    barriers[0].image=color_image;
    barriers[0].subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
    barriers[0].subresourceRange.levelCount=barriers[0].subresourceRange.layerCount=1;
    barriers[1].srcStageMask=water_scene_initialized_?VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT:VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
    barriers[1].srcAccessMask=water_scene_initialized_?VK_ACCESS_2_SHADER_SAMPLED_READ_BIT:0;
    barriers[1].dstStageMask=VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    barriers[1].dstAccessMask=VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barriers[1].oldLayout=water_scene_initialized_?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_UNDEFINED;
    barriers[1].newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barriers[1].srcQueueFamilyIndex=barriers[1].dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
    barriers[1].image=water_scene_image_;
    barriers[1].subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
    barriers[1].subresourceRange.levelCount=barriers[1].subresourceRange.layerCount=1;
    barriers[2].srcStageMask=VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    barriers[2].srcAccessMask=VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    barriers[2].dstStageMask=VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    barriers[2].dstAccessMask=VK_ACCESS_2_SHADER_SAMPLED_READ_BIT|VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    barriers[2].oldLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    barriers[2].newLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    barriers[2].srcQueueFamilyIndex=barriers[2].dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
    barriers[2].image=depth_image_;
    barriers[2].subresourceRange.aspectMask=VK_IMAGE_ASPECT_DEPTH_BIT;
    barriers[2].subresourceRange.levelCount=barriers[2].subresourceRange.layerCount=1;
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.imageMemoryBarrierCount=3;dependency.pImageMemoryBarriers=barriers;
    vkCmdPipelineBarrier2(cmd,&dependency);
    VkImageCopy copy{};
    copy.srcSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
    copy.srcSubresource.layerCount=1;
    copy.dstSubresource=copy.srcSubresource;
    copy.extent={extent_.width,extent_.height,1};
    vkCmdCopyImage(cmd,color_image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        water_scene_image_,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&copy);
    VkImageMemoryBarrier2 after[2]{};
    for(auto& barrier:after)barrier.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    after[0].srcStageMask=VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    after[0].srcAccessMask=VK_ACCESS_2_TRANSFER_READ_BIT;
    after[0].dstStageMask=VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    after[0].dstAccessMask=VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    after[0].oldLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    after[0].newLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    after[0].srcQueueFamilyIndex=after[0].dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
    after[0].image=color_image;
    after[0].subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
    after[0].subresourceRange.levelCount=after[0].subresourceRange.layerCount=1;
    after[1].srcStageMask=VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    after[1].srcAccessMask=VK_ACCESS_2_TRANSFER_WRITE_BIT;
    after[1].dstStageMask=VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    after[1].dstAccessMask=VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    after[1].oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    after[1].newLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    after[1].srcQueueFamilyIndex=after[1].dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
    after[1].image=water_scene_image_;
    after[1].subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
    after[1].subresourceRange.levelCount=after[1].subresourceRange.layerCount=1;
    dependency.imageMemoryBarrierCount=2;dependency.pImageMemoryBarriers=after;
    vkCmdPipelineBarrier2(cmd,&dependency);
    water_scene_initialized_=true;
    const bool temporal=water_history_views_[0]!=VK_NULL_HANDLE;
    const unsigned history_write=water_history_write_,history_read=1u-history_write;
    // Both sides have real layouts even on the first frame; the read side is
    // cleared before it can ever be referenced by a descriptor. No read/write
    // feedback loop and no extra queue wait are introduced.
    auto history_transition=[&](unsigned side,VkImageLayout old_layout,
        VkImageLayout new_layout,VkPipelineStageFlags2 source_stage,
        VkAccessFlags2 source_access,VkPipelineStageFlags2 destination_stage,
        VkAccessFlags2 destination_access) {
        std::array<VkImageMemoryBarrier2,2> history_barriers{};
        const VkImage history_images[]{water_history_images_[side],water_history_hit_images_[side]};
        for(unsigned i=0;i<2;++i) {
            auto& barrier=history_barriers[i];
            barrier.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
            barrier.srcStageMask=source_stage;barrier.srcAccessMask=source_access;
            barrier.dstStageMask=destination_stage;barrier.dstAccessMask=destination_access;
            barrier.oldLayout=old_layout;barrier.newLayout=new_layout;
            barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
            barrier.image=history_images[i];
            barrier.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        }
        VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        info.imageMemoryBarrierCount=2;info.pImageMemoryBarriers=history_barriers.data();
        vkCmdPipelineBarrier2(cmd,&info);
    };
    if(temporal) {
        if(!water_history_initialized_[history_read]) {
            history_transition(history_read,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,0,VK_PIPELINE_STAGE_2_TRANSFER_BIT,VK_ACCESS_2_TRANSFER_WRITE_BIT);
            const VkClearColorValue clear{};
            const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
            vkCmdClearColorImage(cmd,water_history_images_[history_read],
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,&clear,1,&range);
            vkCmdClearColorImage(cmd,water_history_hit_images_[history_read],
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,&clear,1,&range);
            history_transition(history_read,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_PIPELINE_STAGE_2_TRANSFER_BIT,VK_ACCESS_2_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            water_history_initialized_[history_read]=true;
        }
        history_transition(history_write,
            water_history_initialized_[history_write]?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            water_history_initialized_[history_write]?
                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT:
                VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
            water_history_initialized_[history_write]?
                VK_ACCESS_2_SHADER_SAMPLED_READ_BIT|VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT:0,
            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    }
    std::array<VkRenderingAttachmentInfo,3> colors{};
    for(auto& color:colors) {
        color.sType=VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        color.imageLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;color.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
    }
    colors[0].imageView=color_view;colors[0].loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;
    if(temporal) {
        colors[1].imageView=water_history_views_[history_write];
        colors[2].imageView=water_history_hit_views_[history_write];
    }
    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    depth.imageView=depth_view_;depth.imageLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    depth.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;depth.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea.extent=extent_;rendering.layerCount=1;
    rendering.colorAttachmentCount=temporal?3u:1u;rendering.pColorAttachments=colors.data();
    rendering.pDepthAttachment=&depth;
    vkCmdBeginRendering(cmd,&rendering);
    VkViewport viewport{0.f,0.f,float(extent_.width),float(extent_.height),0.f,1.f};
    VkRect2D scissor{};scissor.extent=extent_;
    vkCmdSetViewport(cmd,0,1,&viewport);vkCmdSetScissor(cmd,0,1,&scissor);
    const VkDeviceSize offset=0;
    vkCmdBindVertexBuffers(cmd,0,1,&material_vertices_buffer_,&offset);
    if(csm_enabled_)vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
        material_pipeline_layout_,1,1,&csm_descriptor_set_,0,nullptr);
    std::uint64_t water_batches=0,water_vertices=0;
    for(const auto& batch:material_draws_) {
        if(batch.blend_mode<2u || batch.source_index>=material_sources_.size() ||
           material_sources_[batch.source_index].shading_model!=6u)continue;
        ++water_batches;water_vertices+=batch.count;
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,batch.pipeline);
        vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
            material_pipeline_layout_,0,1,&batch.textures,0,nullptr);
        vkCmdDraw(cmd,batch.count,1,batch.first,0);
    }
    static bool waterDrawLogged=false;
    if(!waterDrawLogged) {
        std::fprintf(stderr,
            "[INFO] [render.vulkan.water] pass=screen_refraction batches=%llu vertices=%llu scene_copy=1 depth_sample=1\n",
            static_cast<unsigned long long>(water_batches),
            static_cast<unsigned long long>(water_vertices));
        waterDrawLogged=true;
    }
    vkCmdEndRendering(cmd);
    if(temporal) {
        history_transition(history_write,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
            VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        water_history_initialized_[history_write]=true;
        water_history_recorded_=true;
        if(water_history_frames_<3 || water_history_frames_%120==0 || !water_history_usable_)
            std::fprintf(stderr,
                "[INFO] [render.vulkan.water] temporal=1 history_valid=%u frame=%llu camera_reset=%u\n",
                unsigned(water_history_usable_),static_cast<unsigned long long>(water_history_frames_),
                static_cast<unsigned>(temporal_frame_.reset));
    }
    VkImageMemoryBarrier2 restore{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    restore.srcStageMask=VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    restore.srcAccessMask=VK_ACCESS_2_SHADER_SAMPLED_READ_BIT|VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    restore.dstStageMask=VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    restore.dstAccessMask=VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT|VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    restore.oldLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    restore.newLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    restore.srcQueueFamilyIndex=restore.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
    restore.image=depth_image_;
    restore.subresourceRange.aspectMask=VK_IMAGE_ASPECT_DEPTH_BIT;
    restore.subresourceRange.levelCount=restore.subresourceRange.layerCount=1;
    dependency.imageMemoryBarrierCount=1;dependency.pImageMemoryBarriers=&restore;
    vkCmdPipelineBarrier2(cmd,&dependency);
    if(profile) {
        vkCmdWriteTimestamp2(cmd,VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,8);
        water_timing_recorded_=true;
    }
}
void Renderer::record_readback(VkCommandBuffer cmd,std::uint32_t image,
                               const NorthStarRenderFrame& frame,bool deferred) {
    if(!frame.verify_pixels && !capture_requested_)return;
    VkBufferImageCopy copy{};
    copy.imageSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount=1;
    copy.imageExtent={extent_.width,extent_.height,1};
    vkCmdCopyImageToBuffer(cmd,images_.at(image),VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           readback_buffer_,1,&copy);
    if(deferred && capture_requested_ && !frame.verify_pixels &&
       std::getenv("NORTHSTARCPP_QA_LIGHTNING_GPU_CAPTURE_BMP")) {
        capture_emissive_offset_=(VkDeviceSize(extent_.width)*extent_.height*4u+7u)&~VkDeviceSize(7u);
        if(capture_emissive_offset_+VkDeviceSize(extent_.width)*extent_.height*8u>readback_capacity_)
            throw std::runtime_error("FP16 capture staging capacity");
        VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        barrier.srcStageMask=VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        barrier.srcAccessMask=VK_ACCESS_2_MEMORY_WRITE_BIT|VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        barrier.dstStageMask=VK_PIPELINE_STAGE_2_TRANSFER_BIT;
        barrier.dstAccessMask=VK_ACCESS_2_TRANSFER_READ_BIT;
        barrier.oldLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        barrier.image=gbuffer_images_[2];
        barrier.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        barrier.subresourceRange.levelCount=barrier.subresourceRange.layerCount=1;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.imageMemoryBarrierCount=1;dep.pImageMemoryBarriers=&barrier;
        vkCmdPipelineBarrier2(cmd,&dep);
        copy.bufferOffset=capture_emissive_offset_;
        vkCmdCopyImageToBuffer(cmd,gbuffer_images_[2],VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               readback_buffer_,1,&copy);
        barrier.srcStageMask=VK_PIPELINE_STAGE_2_TRANSFER_BIT;
        barrier.srcAccessMask=VK_ACCESS_2_TRANSFER_READ_BIT;
        barrier.dstStageMask=VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        barrier.dstAccessMask=VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        barrier.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        barrier.newLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        vkCmdPipelineBarrier2(cmd,&dep);
    }
}
void Renderer::validate_readback(const NorthStarRenderFrame& frame) {
    if(!frame.verify_pixels)return;
    if(frame.verify_pixels!=1 && frame.verify_pixels!=2 &&
       frame.verify_pixels!=3 && frame.verify_pixels!=4 &&
       frame.verify_pixels!=5 && frame.verify_pixels!=6 &&
       frame.verify_pixels!=7 && frame.verify_pixels!=8 &&
       frame.verify_pixels!=9 &&
       frame.verify_pixels!=10 && frame.verify_pixels!=11)
        throw std::runtime_error("Vulkan requested readback mode is unsupported");
    void* data=nullptr;
    const auto bytes=static_cast<VkDeviceSize>(extent_.width)*extent_.height*4;
    if(bytes>readback_capacity_)throw std::runtime_error("Vulkan readback buffer too small");
    check(vkMapMemory(device_,readback_memory_,0,bytes,0,&data),
          "vkMapMemory(readback)");
    auto const* pixels=static_cast<const std::uint8_t*>(data);
    northstarcpp::render::diagnostics::capture_ppm_if_requested(
        pixels,extent_.width,extent_.height,extent_.width*4u,true,
        frame.verify_pixels);
    if(frame.verify_pixels==8) {
        const size_t center=(static_cast<size_t>(extent_.height/2)*
                             extent_.width+extent_.width/2)*4;
        // Vulkan swapchain is BGRA8. UI texture itself is RGBA8.
        const bool ok=!ui_cpu_rgba_.empty() && center+3<bytes &&
                      pixels[center+2]>200 && pixels[center+1]<80 &&
                      pixels[center]<80;
        vkUnmapMemory(device_,readback_memory_);
        if(!ok)throw std::runtime_error(
            "Vulkan GPU engine.ui compositing readback mismatch");
        return;
    }
    if(frame.verify_pixels==9) {
        // Camera-near clipping regression: a GREEN triangle intersects
        // the near plane (or the player stands above a 50m ground slab).
        // Hardware clipping must retain its visible centre; the legacy
        // per-vertex reject incorrectly removed the entire primitive.
        auto const center=(static_cast<std::size_t>(extent_.height/2)*
                           extent_.width+extent_.width/2)*4;
        bool const floor_visible=center+3<bytes &&
            pixels[center+1]>170 &&
            pixels[center+2]<100 && pixels[center]<100;
        std::uint64_t green_pixels=0;
        int x_min=static_cast<int>(extent_.width),x_max=-1;
        int y_min=static_cast<int>(extent_.height),y_max=-1;
        for(std::uint32_t y=0;y<extent_.height;++y) {
            for(std::uint32_t x=0;x<extent_.width;++x) {
                const auto p=(std::size_t(y)*extent_.width+x)*4;
                if(p+3<bytes && pixels[p+1]>150 &&
                   pixels[p+1]>pixels[p]+40 &&
                   pixels[p+1]>pixels[p+2]+40) {
                    ++green_pixels;
                    x_min=std::min(x_min,static_cast<int>(x));
                    x_max=std::max(x_max,static_cast<int>(x));
                    y_min=std::min(y_min,static_cast<int>(y));
                    y_max=std::max(y_max,static_cast<int>(y));
                }
            }
        }
        const auto diagnostic="green="+std::to_string(green_pixels)+
            " bounds="+std::to_string(x_min)+","+
            std::to_string(y_min)+".."+std::to_string(x_max)+","+
            std::to_string(y_max)+" BGRA="+
            std::to_string(pixels[center])+","+
            std::to_string(pixels[center+1])+","+
            std::to_string(pixels[center+2])+
            " pitch="+std::to_string(frame.camera_pitch)+
            " count="+std::to_string(frame.count)+
            " vertices="+std::to_string(render_vertices_);
        vkUnmapMemory(device_,readback_memory_);
        if(!floor_visible)
            throw std::runtime_error(
                "Vulkan near-plane clip lost visible floor triangle: "+diagnostic);
        return;
    }
    if(frame.verify_pixels==4) {
        // Hardware depth acceptance: the near GREEN triangle must occlude
        // the far RED one, irrespective of geometry submission order.
        // Vulkan swapchain formats are BGRA8, so green is component 1.
        auto const center=(static_cast<std::size_t>(extent_.height/2)*
                           extent_.width+extent_.width/2)*4;
        bool const near_visible=center+3<bytes &&
            pixels[center+1]>170 &&
            pixels[center+2]<100 &&
            pixels[center+0]<100;
        vkUnmapMemory(device_,readback_memory_);
        if(!near_visible)
            throw std::runtime_error("Vulkan depth occlusion GPU readback mismatch");
        return;
    }
    if(frame.verify_pixels==7) {
        // Native BC1 world surfaces: each authored surface group has a
        // distinct GPU-sampled color in the central visible cube pixel.
        auto const center=(static_cast<std::size_t>(extent_.height/2)*
                           extent_.width+extent_.width/2)*4;
        const auto id=world_surface_ids_.empty()?0u:world_surface_ids_[0];
        bool valid=id>=1&&id<=3&&center+3<bytes;
        if(valid) {
            const int expected=id==1?2:id==2?1:0; // BGRA swapchain.
            // Compare dominant BCn selector hue, not a fixed absolute
            // intensity. SDR and HDR apply different exposure/tone curves:
            // the same correct selector can yield 48 in SDR and >85 in HDR.
            unsigned const dominant=pixels[center+expected];
            valid=dominant>32;
            for(int channel=0;channel<3;++channel)
                if(channel!=expected&&pixels[center+channel]>
                   std::max(30u,unsigned(float(dominant)*.60f)))
                    valid=false;
        }
        // Preserve actual RGB in the error, not just a binary mismatch.
        const unsigned r=center+3<bytes?pixels[center+0]:0u;
        const unsigned g=center+3<bytes?pixels[center+1]:0u;
        const unsigned b=center+3<bytes?pixels[center+2]:0u;
        vkUnmapMemory(device_,readback_memory_);
        if(!valid)
            throw std::runtime_error(
                "Vulkan BC1/BC5 world surface GPU color/selector mismatch: "
                "id="+std::to_string(id)+" rgb=("+
                std::to_string(r)+","+std::to_string(g)+","+
                std::to_string(b)+")");
        return;
    }
    if(frame.verify_pixels==5) {
        // PBR light acceptance: a lit white quad must brighten the central
        // pixel above ambient under a strong nearby physical point light.
        auto const center=(static_cast<std::size_t>(extent_.height/2)*
                           extent_.width+extent_.width/2)*4;
        auto const lit=!material_draws_.empty()&&!dynamic_lights_.empty() &&
            std::any_of(material_sources_.begin(),material_sources_.end(),
                [](auto const& source){return source.unlit==0;}) &&
            center+3<bytes &&
            (pixels[center]>110||pixels[center+1]>110||pixels[center+2]>110);
        vkUnmapMemory(device_,readback_memory_);
        if(!lit)
            throw std::runtime_error("Vulkan point/spot GPU lighting readback failed");
        return;
    }
    if(frame.verify_pixels==2 || frame.verify_pixels==3 ||
       frame.verify_pixels==6) {
        std::uint64_t red=0,green=0;
        for(std::size_t index=0;index+3<bytes;index+=4) {
            auto const* pixel=pixels+index;
            if(pixel[2]>130 && pixel[1]<90 && pixel[0]<90)++red;
            if(pixel[1]>130 && pixel[2]<90 && pixel[0]<90)++green;
        }
        vkUnmapMemory(device_,readback_memory_);
        if(frame.verify_pixels==2) {
            if((material_draws_.empty()&&skin_draws_.empty())||
               red<100||green<100)
                throw std::runtime_error(
                    "Vulkan textured GPU readback lacks two sampled UV colors");
        }else if(frame.verify_pixels==6) {
            if(skin_draws_.empty()||red>25||green>25)
                throw std::runtime_error(
                    "Vulkan GPU bone matrix translation was not applied");
        }else if(material_draws_.empty() || green<100 || red>25)
            throw std::runtime_error(
                "Vulkan generated Material Graph GPU color mismatch");
        return;
    }
    // Basic verification needs a single qualifying pixel. The other modes
    // already inspected the exact pixels needed for their own assertions.
    const unsigned threshold=render_vertices_?96u:0u;
    bool visible=false;
    for(std::size_t i=0;i<bytes;i+=4) {
        if(pixels[i]>threshold || pixels[i+1]>threshold || pixels[i+2]>threshold) {
            visible=true;
            break;
        }
    }
    vkUnmapMemory(device_,readback_memory_);
    if(!visible)
        throw std::runtime_error("Vulkan pixel readback is empty or missing rendered geometry");
}
void Renderer::draw(const NorthStarRenderFrame& frame) {
    if(frame.verify_pixels>3 && frame.verify_pixels!=9 &&
       frame.verify_pixels!=4 &&
       frame.verify_pixels!=5 && frame.verify_pixels!=6 &&
       frame.verify_pixels!=7 && frame.verify_pixels!=8 &&
       frame.verify_pixels!=10 && frame.verify_pixels!=11)
        throw std::runtime_error("Vulkan unsupported GPU verification mode");
    if(!device_||!swapchain_)throw std::runtime_error("Vulkan renderer not initialized");
    check(diagnostics_.time_wait(VulkanWaitKind::frame_fence, [&] { return vkWaitForFences(device_,1,&completed_,VK_TRUE,10'000'000'000ull); }),
          "vkWaitForFences");
    collect_rigid_uploads();
    upload_rigid_transforms();
    complete_capture();
    poll_hiz_cull_qa(); // GPU output from the fenced preceding frame
    collect_material_transfers(); // poll fences; never wait for transfer jobs
    if(timing_pending_) {
        collect_completed_gpu_timing();
        timing_pending_=false;
    }
    // Publish the old values and their scope metadata before the pool and
    // arrays are reset for this frame. Polling after every draw can then
    // return the latest completed report even while the new GPU work runs.
    collect_completed_material_timing();
    collect_hdr_exposure();
    pump_shader_reload();
    RECT client{};
    if(!GetClientRect(hwnd_,&client))throw std::runtime_error("Vulkan GetClientRect failed");
    const auto width=static_cast<std::uint32_t>(std::max<LONG>(1,client.right-client.left));
    const auto height=static_cast<std::uint32_t>(std::max<LONG>(1,client.bottom-client.top));
    if(extent_.width!=width||extent_.height!=height) {
        check(diagnostics_.time_wait(VulkanWaitKind::device_idle, [&] { return vkDeviceWaitIdle(device_); }),"vkDeviceWaitIdle(resize)");
        destroy_swapchain();create_swapchain();
        temporal_tracker_.invalidate();
    }
    northstarcpp::render::TemporalCamera camera{};
    camera.position={frame.camera_x,frame.camera_y,frame.camera_z};
    camera.yaw=frame.camera_yaw;camera.pitch=frame.camera_pitch;
    camera.roll=frame.camera_roll;
    camera.fov_y_degrees=frame.camera_fov_y_degrees>1.f?
        frame.camera_fov_y_degrees:70.f;
    camera.near_clip=frame.camera_near_clip>0.f?
        frame.camera_near_clip:.1f;
    camera.far_clip=frame.camera_far_clip>camera.near_clip?
        frame.camera_far_clip:250.f;
    camera.width=extent_.width;camera.height=extent_.height;
    camera.first_person=frame.first_person||frame.camera_override;
    temporal_frame_=temporal_tracker_.begin(camera);
    if(!temporal_frame_.history_valid)temporal_instances_.invalidate();
    // The previous compute and vertex reads are complete. Grow before
    // acquiring a swapchain image so allocation failure leaves it untouched.
    ensure_skin_buffers();
    std::uint32_t image=0;
    auto acquired=diagnostics_.time_wait(VulkanWaitKind::image_acquire, [&] { return vkAcquireNextImageKHR(device_,swapchain_,UINT64_MAX,available_,
                                        VK_NULL_HANDLE,&image); });
    if(acquired==VK_ERROR_OUT_OF_DATE_KHR) {
        check(diagnostics_.time_wait(VulkanWaitKind::device_idle, [&] { return vkDeviceWaitIdle(device_); }),"vkDeviceWaitIdle(out-of-date)");
        destroy_swapchain();create_swapchain();
        acquired=vkAcquireNextImageKHR(device_,swapchain_,UINT64_MAX,available_,
                                      VK_NULL_HANDLE,&image);
    }
    if(acquired!=VK_SUCCESS&&acquired!=VK_SUBOPTIMAL_KHR)
        check(acquired,"vkAcquireNextImageKHR");
    ensure_water_history_resources();
    water_history_recorded_=false;
    const auto water_frame_time=std::chrono::steady_clock::now();
    const float water_frame_seconds=water_history_valid_?
        std::chrono::duration<float>(water_frame_time-water_history_last_frame_).count():1.f/60.f;
    // Only water geometry/material changes invalidate the whole lake history;
    // animated characters elsewhere are handled by per-pixel hit rejection.
    std::uint64_t water_scene_revision=1469598103934665603ull;
    for(std::size_t i=0;i<material_sources_.size();++i) {
        const auto& source=material_sources_[i];
        if(source.shading_model!=6u || source.blend_mode<2u)continue;
        water_scene_revision^=source.vertex_revision+i;
        water_scene_revision*=1099511628211ull;
        water_scene_revision^=source.vertices.size();
        water_scene_revision*=1099511628211ull;
    }
    water_history_usable_=water_history_views_[0] && water_history_valid_ &&
        water_history_initialized_[1u-water_history_write_] &&
        temporal_frame_.history_valid && water_scene_revision==water_history_scene_revision_ &&
        water_frame_seconds>0.f && water_frame_seconds<.25f;
    pick_camera_=frame; // Copy camera scalars for the ID pass; no pointers dereferenced.
    const FrameProjection projection(frame,extent_.width,extent_.height);
    collect_vertices(frame,projection);
    upload_light_buffer();
    if(sky_uniform_memory_) {
        gpu_sky_uniforms_.camera_world[0]=frame.camera_x;
        gpu_sky_uniforms_.camera_world[1]=frame.camera_y;
        gpu_sky_uniforms_.camera_world[2]=frame.camera_z;
        // w is the provider-neutral cloud morphology; don't overwrite it.
        // Provider-local camera projection appended to the shared sky ABI.
        static const auto water_setting=[](const char* name,int fallback,int hi) {
            const char* value=std::getenv(name);
            if(!value||!*value)return fallback;
            char* end=nullptr;
            const long n=std::strtol(value,&end,10);
            return end&&!*end?static_cast<int>(std::clamp(n,0L,static_cast<long>(hi))):fallback;
        };
        static const int water_quality=water_setting("NORTHSTARCPP_WATER_QUALITY",2,3);
        static const int water_debug=water_setting("NORTHSTARCPP_WATER_DEBUG",0,4);
        const auto& previous=water_history_usable_?water_history_camera_:camera;
        const float previous_factor=1.f/std::tan(previous.fov_y_degrees*3.14159265f/360.f);
        const float previous_aspect=float(previous.width)/float(previous.height);
        // Decay in wall time rather than freezing highlights at low frame rates.
        const float history_weight=std::pow(.85f,std::clamp(water_frame_seconds*60.f,.25f,8.f));
        const float water_camera[28]={projection.cy,projection.sy,projection.cp,projection.sp,
            projection.factor/projection.aspect,projection.factor,projection.near_clip,projection.far_clip,
            static_cast<float>(water_quality),static_cast<float>(water_debug),water_history_views_[0]?1.f:0.f,0.f,
            std::cos(previous.yaw),std::sin(previous.yaw),std::cos(previous.pitch),std::sin(previous.pitch),
            previous_factor/previous_aspect,previous_factor,previous.near_clip,previous.far_clip,
            previous.position[0],previous.position[1],previous.position[2],0.f,
            water_history_usable_?1.f:0.f,history_weight,0.f,0.f};
        static const auto terrain_repeat=[] {
            auto values=terrain_sampling::default_repeat_m;
            const char* setting=std::getenv("NORTHSTARCPP_TERRAIN_REPEAT_METERS");
            const bool provided=setting&&*setting;
            const bool accepted=provided&&terrain_sampling::parse_repeat_meters(setting,values);
            std::fprintf(stderr,"[render.vulkan.terrain] repeat_meters=%.7g,%.7g,%.7g,%.7g source=%s\n",
                values[0],values[1],values[2],values[3],
                accepted?"override":(provided?"invalid_override_default":"default"));
            return values;
        }();
        void* mapped=nullptr;
        static_assert(sizeof(NorthStarGpuCloudLayers)==96);
        static_assert(sizeof(water_camera)==terrain_sampling::water_tail_floats*sizeof(float));
        static_assert(sizeof(terrain_repeat)==terrain_sampling::repeat_floats*sizeof(float));
        check(vkMapMemory(device_,sky_uniform_memory_,0,
            sizeof(gpu_sky_uniforms_)+sizeof(gpu_cloud_layers_)+sizeof(gpu_sky_celestial_)+
                terrain_sampling::sky_private_tail_bytes+sizeof(weather::FoliageContactUniform),0,&mapped),
            "vkMapMemory(Sky UBO v2)");
        std::memcpy(mapped,&gpu_sky_uniforms_,sizeof(gpu_sky_uniforms_));
        std::memcpy(static_cast<std::uint8_t*>(mapped)+
                        sizeof(gpu_sky_uniforms_),&gpu_cloud_layers_,
                    sizeof(gpu_cloud_layers_));
        std::memcpy(static_cast<std::uint8_t*>(mapped)+
                        sizeof(gpu_sky_uniforms_)+sizeof(gpu_cloud_layers_),
                    &gpu_sky_celestial_,sizeof(gpu_sky_celestial_));
        std::memcpy(static_cast<std::uint8_t*>(mapped)+sizeof(gpu_sky_uniforms_)+
                        sizeof(gpu_cloud_layers_)+sizeof(gpu_sky_celestial_),
                    water_camera,sizeof(water_camera));
        std::memcpy(static_cast<std::uint8_t*>(mapped)+sizeof(gpu_sky_uniforms_)+
                        sizeof(gpu_cloud_layers_)+sizeof(gpu_sky_celestial_)+sizeof(water_camera),
                    terrain_repeat.data(),sizeof(terrain_repeat));
        constexpr std::size_t foliage_offset=sizeof(gpu_sky_uniforms_)+sizeof(gpu_cloud_layers_)+
            sizeof(gpu_sky_celestial_)+terrain_sampling::sky_private_tail_bytes;
        static_assert(foliage_offset==12672);
        std::memcpy(static_cast<std::uint8_t*>(mapped)+foliage_offset,
            &foliage_contact_.uniform(),sizeof(weather::FoliageContactUniform));
        vkUnmapMemory(device_,sky_uniform_memory_);
    }

    if(deferred_enabled_)update_deferred_tiles(frame);
    upload_material_textures();
    if(water_history_views_[0]) {
        const unsigned read=1u-water_history_write_;
        const VkDescriptorImageInfo images[]{
            {water_depth_sampler_,water_history_views_[read],VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {water_depth_sampler_,water_history_hit_views_[read],VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
        for(std::size_t i=0;i<material_sources_.size();++i) {
            if(material_sources_[i].shading_model!=6u || material_sources_[i].blend_mode<2u)continue;
            std::array<VkWriteDescriptorSet,2> writes{};
            for(unsigned j=0;j<2;++j) {
                auto& write=writes[j];
                write.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                write.dstSet=material_sets_.at(i);write.dstBinding=9u+j;
                write.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                write.descriptorCount=1;write.pImageInfo=&images[j];
            }
            vkUpdateDescriptorSets(device_,2,writes.data(),0,nullptr);
        }
    }
    collect_material_vertices(projection);
    upload_skin_geometry();
    if(std::getenv("NORTHSTARCPP_TRACE_VULKAN_MATERIALS")) {
        static unsigned trace_frame=0;
        if(trace_frame++<12 || trace_frame%45==0)
            std::fprintf(stderr,
                "[QA.VK] deferred=%u scene_tri=%u material_sources=%zu"
                " material_draws=%zu skin_sources=%zu skin_draws=%zu"
                " skin_vertices=%llu material_sets=%zu material_projection_reuse_hits=%llu revision=%llu cached_revision=%llu\\n",
                unsigned(deferred_enabled_),render_vertices_,
                material_sources_.size(),material_draws_.size(),
                skinned_sources_.size(),skin_draws_.size(),
                static_cast<unsigned long long>(skin_vertex_count_),
                material_sets_.size(),
                static_cast<unsigned long long>(material_projection_reuse_hits_),
                static_cast<unsigned long long>(material_input_revision_),
                static_cast<unsigned long long>(material_projection_input_revision_));
    }
    ensure_ui_resources();
    check(vkResetCommandPool(device_,command_pool_,0),"vkResetCommandPool");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(command_,&begin),"vkBeginCommandBuffer");
    material_timing_count_=0;
    material_timing_truncated_=0;
    material_timing_pending_=false;
    if(material_timing_queries_)
        vkCmdResetQueryPool(command_,material_timing_queries_,0,
            2u*NORTHSTARCPP_MATERIAL_TIMING_MAX_SCOPES);
    if(timing_queries_) {
        water_timing_recorded_=false;
        vkCmdResetQueryPool(command_,timing_queries_,0,9);
        vkCmdWriteTimestamp2(command_,VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                            timing_queries_,0);
    }
    record_rigid_uploads(command_);
    record_skin_compute(command_,frame);
    if(timing_queries_)vkCmdWriteTimestamp2(command_,VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,5);
    record_resident_compute(command_);
    if(timing_queries_)vkCmdWriteTimestamp2(command_,VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,6);
    // World BCn surfaces retain the proven forward path until their
    // texture/material attributes have dedicated MRT emitters.
    bool const textured_world=std::any_of(world_surface_ids_.begin(),
        world_surface_ids_.end(),[](std::uint32_t id){return id!=0;});
    bool const deferred=deferred_enabled_&&!textured_world;
    prepare_hiz_cull_candidates(deferred,frame,projection);
    bool const forward_hdr=hdr_enabled_&&textured_world;
    auto const& execution=deferred?deferred_graph_plan_:
        (forward_hdr?hdr_forward_graph_plan_:graph_plan_);
    VkImageSubresourceRange subresource{};
    subresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
    subresource.levelCount=1;subresource.layerCount=1;
    std::array<northstarcpp::render::VulkanGraphImage,16> bindings{};
    const std::size_t base_count=6u+(ssao_enabled_?1u:0u)+
                                  (csm_enabled_?1u:0u);
    const std::size_t binding_count=deferred?
        base_count+(hdr_enabled_?1u+bloom_levels_+
                    (auto_exposure_enabled_?1u:0u)+
                    (velocity_enabled_?1u:0u):0u):
        (forward_hdr?3u+bloom_levels_+
                    (auto_exposure_enabled_?1u:0u)+
                    (velocity_enabled_?1u:0u):2u);
    bindings[0]={images_[image],subresource,VK_QUEUE_FAMILY_IGNORED,
                 VK_QUEUE_FAMILY_IGNORED,!swapchain_seen_.at(image)};
    auto depth_range=subresource;
    depth_range.aspectMask=VK_IMAGE_ASPECT_DEPTH_BIT;
    bindings[1]={depth_image_,depth_range,VK_QUEUE_FAMILY_IGNORED,
                 VK_QUEUE_FAMILY_IGNORED};
    if(deferred)
        for(unsigned i=0;i<(gbuffer_v2_?4u:3u);++i)
            bindings[2+i]={gbuffer_images_[i],subresource,
                VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED};
    if(deferred&&ssao_enabled_)
        bindings[6]={ssao_image_,subresource,
            VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED};
    if(deferred&&csm_enabled_) {
        auto shadow_range=depth_range;
        shadow_range.layerCount=csm_cascades_;
        bindings[6u+(ssao_enabled_?1u:0u)]={csm_image_,shadow_range,
            VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED};
    }
    if(deferred&&hdr_enabled_) {
        bindings[base_count]={hdr_scene_image_,subresource,
            VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED};
        // Resource order: scene, optional luminance meter, then bloom levels.
        const unsigned first_bloom=base_count+1u+
                                   (auto_exposure_enabled_?1u:0u);
        if(auto_exposure_enabled_)
            bindings[base_count+1u]={luminance_image_,subresource,
                VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED};
        for(unsigned i=0;i<bloom_levels_;++i)
            bindings[first_bloom+i]={bloom_images_[i],subresource,
                VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED};
        if(velocity_enabled_)
            bindings[first_bloom+bloom_levels_]={velocity_image_,subresource,
                VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED};
    }
    if(forward_hdr) {
        bindings[2]={hdr_scene_image_,subresource,
            VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED};
        for(unsigned i=0;i<bloom_levels_;++i)
            bindings[3+i]={bloom_images_[i],subresource,
                VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED};
        if(auto_exposure_enabled_)
            bindings[3+bloom_levels_]={luminance_image_,subresource,
                VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED};
        if(velocity_enabled_)
            bindings[3+bloom_levels_+(auto_exposure_enabled_?1u:0u)]={
                velocity_image_,subresource,
                VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED};
    }
    // Contract diagnostics are attached to the renderer, not hidden behind
    // the generic RenderGraph executor exception. The planner's resource IDs
    // and the binding table must describe exactly the same image set.
    if(command_==VK_NULL_HANDLE || !vkCmdPipelineBarrier2 ||
       binding_count!=execution.lifetimes.size())
        throw std::runtime_error(
            "Vulkan graph command/bindings mismatch: command="+
            std::to_string(command_!=VK_NULL_HANDLE)+
            " sync2="+std::to_string(vkCmdPipelineBarrier2!=nullptr)+
            " bindings="+std::to_string(binding_count)+
            " lifetimes="+std::to_string(execution.lifetimes.size())+
            " deferred="+std::to_string(deferred)+
            " gbuffer_v2="+std::to_string(gbuffer_v2_));
    if(csm_enabled_ && !deferred) {
        // Reuse the deferred CSM depth array in the textured forward graph.
        VkImageMemoryBarrier2 to_depth{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        to_depth.srcStageMask=csm_forward_ready_?
            VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT:VK_PIPELINE_STAGE_2_NONE;
        to_depth.srcAccessMask=csm_forward_ready_?
            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT:VK_ACCESS_2_NONE;
        to_depth.dstStageMask=VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT|
                              VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
        to_depth.dstAccessMask=VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        to_depth.oldLayout=csm_forward_ready_?
            VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:
            VK_IMAGE_LAYOUT_UNDEFINED;
        to_depth.newLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        to_depth.image=csm_image_;
        to_depth.subresourceRange.aspectMask=VK_IMAGE_ASPECT_DEPTH_BIT;
        to_depth.subresourceRange.levelCount=1;
        to_depth.subresourceRange.layerCount=csm_cascades_;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.imageMemoryBarrierCount=1;dep.pImageMemoryBarriers=&to_depth;
        vkCmdPipelineBarrier2(command_,&dep);
        record_csm_pass(command_);
        VkImageMemoryBarrier2 to_read=to_depth;
        to_read.srcStageMask=VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT|
                             VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
        to_read.srcAccessMask=VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        to_read.dstStageMask=VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        to_read.dstAccessMask=VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        to_read.oldLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        to_read.newLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
        dep.pImageMemoryBarriers=&to_read;
        vkCmdPipelineBarrier2(command_,&dep);
        csm_forward_ready_=true;
    } else if(deferred) {
        csm_forward_ready_=false; // RenderGraph owns deferred transitions.
    }
    // Previous-frame Hi-Z reads and GPU indirect commands run before MRT.
    if(deferred)record_hiz_cull_pass(command_);
    northstarcpp::render::record_vulkan_graph(
        command_,vkCmdPipelineBarrier2,execution,bindings.data(),binding_count,
        [&](northstarcpp::render::PassId pass,VkCommandBuffer cmd) {
            if(deferred) {
                auto adjusted=pass;
                if(ssao_enabled_) {
                    if(adjusted==1u){record_ssao_pass(cmd);return;}
                    if(adjusted>1u)--adjusted;
                }
                if(csm_enabled_) {
                    if(adjusted==1u){record_csm_pass(cmd);return;}
                    if(adjusted>1u)--adjusted;
                }
                if(hdr_enabled_&&adjusted>=3u) {
                    auto hdr_index=adjusted-3u;
                    if(velocity_enabled_) {
                        if(hdr_index==0u){record_hdr_velocity(cmd);return;}
                        --hdr_index;
                    }
                    if(auto_exposure_enabled_) {
                        if(hdr_index==0u) {record_hdr_luminance(cmd);return;}
                        if(hdr_index==1u) {record_hdr_luminance_copy(cmd);return;}
                        hdr_index-=2u;
                    }
                    if(hdr_index<active_bloom_levels_) {
                        record_hdr_bloom(cmd,hdr_index);
                    } else if(hdr_index==active_bloom_levels_) {
                        record_hdr_compositor(cmd,image);
                    } else if(hdr_index==active_bloom_levels_+1u) {
                        record_ui_overlay(cmd,image);
                        if(timing_queries_)vkCmdWriteTimestamp2(cmd,
                            VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,3);
                    } else if(hdr_index==active_bloom_levels_+2u) {
                        record_readback(cmd,image,frame,true);
                    } else if(hdr_index==active_bloom_levels_+3u) {
                        if(timing_queries_)vkCmdWriteTimestamp2(cmd,
                            VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,4);
                    } else throw std::logic_error("Unknown Vulkan HDR pass");
                    return;
                }
                switch(adjusted) {
                case 0:
                    record_gbuffer(cmd,frame);
                    if(timing_queries_)vkCmdWriteTimestamp2(cmd,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,1);
                    break;
                case 1:
                    record_deferred_resolve(cmd,image);
                    break;
                case 2:
                    record_deferred_forward(cmd,image,frame);
                    if(timing_queries_)vkCmdWriteTimestamp2(cmd,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,2);
                    break;
                case 3:
                    record_ui_overlay(cmd,image);
                    if(timing_queries_)vkCmdWriteTimestamp2(cmd,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,3);
                    break;
                case 4:
                    record_readback(cmd,image,frame,true);
                    break;
                case 5:
                    if(timing_queries_)vkCmdWriteTimestamp2(cmd,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,4);
                    break;
                default:throw std::logic_error("Unknown Vulkan deferred pass");
                }
            } else {
                if(forward_hdr) {
                    if(pass==0u) {
                        record_opaque(cmd,image,frame);
                        if(timing_queries_)vkCmdWriteTimestamp2(cmd,
                            VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,1);
                        return;
                    }
                    auto post=pass-1u;
                    if(velocity_enabled_) {
                        if(post==0u){record_hdr_velocity(cmd);return;}
                        --post;
                    }
                    if(auto_exposure_enabled_) {
                        if(post==0u){record_hdr_luminance(cmd);return;}
                        if(post==1u){record_hdr_luminance_copy(cmd);return;}
                        post-=2u;
                    }
                    if(post<active_bloom_levels_) {
                        record_hdr_bloom(cmd,post);
                    } else if(post==active_bloom_levels_) {
                        record_hdr_compositor(cmd,image);
                        if(timing_queries_)vkCmdWriteTimestamp2(cmd,
                            VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,2);
                    } else if(post==active_bloom_levels_+1u) {
                        record_ui_overlay(cmd,image);
                        if(timing_queries_)vkCmdWriteTimestamp2(cmd,
                            VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,3);
                    } else if(post==active_bloom_levels_+2u) {
                        record_readback(cmd,image,frame);
                    } else if(post==active_bloom_levels_+3u) {
                        if(timing_queries_)vkCmdWriteTimestamp2(cmd,
                            VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,4);
                    } else throw std::logic_error("Unknown Vulkan HDR forward pass");
                    return;
                }
                switch(pass) {
                case 0:
                    record_opaque(cmd,image,frame);
                    if(timing_queries_)vkCmdWriteTimestamp2(cmd,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,1);
                    break;
                case 1:
                    record_ui_overlay(cmd,image);
                    if(timing_queries_) {
                        vkCmdWriteTimestamp2(cmd,
                            VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,2);
                        vkCmdWriteTimestamp2(cmd,
                            VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,3);
                    }
                    break;
                case 2:record_readback(cmd,image,frame);break;
                case 3:
                    if(timing_queries_)vkCmdWriteTimestamp2(cmd,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,timing_queries_,4);
                    break;
                default:throw std::logic_error("Unknown Vulkan forward pass");
                }
            }
        });
    check(vkEndCommandBuffer(command_),"vkEndCommandBuffer");
    check(vkResetFences(device_,1,&completed_),"vkResetFences");
    VkPipelineStageFlags stage=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.waitSemaphoreCount=1;submit.pWaitSemaphores=&available_;
    submit.pWaitDstStageMask=&stage;
    submit.commandBufferCount=1;submit.pCommandBuffers=&command_;
    submit.signalSemaphoreCount=1;
    VkSemaphore const presented_signal=present_ready_.at(image);
    submit.pSignalSemaphores=&presented_signal;
    check(vkQueueSubmit(queue_,1,&submit,completed_),"vkQueueSubmit");
    rigid_uploads_pending_.swap(rigid_uploads_in_flight_);
    if(hiz_recorded_this_frame_ && hiz_cull_enabled_)
        hiz_history_.published();
    if(capture_requested_) {
        capture_requested_=false;
        capture_inflight_=true;
        capture_width_=extent_.width;
        capture_height_=extent_.height;
    }
    timing_pending_=timing_queries_!=VK_NULL_HANDLE;
    resident_timing_frame_=resident_frame_;resident_timing_instances_=uint32_t(resident_active_.size());
    material_timing_pending_=material_timing_queries_!=VK_NULL_HANDLE;
    swapchain_seen_[image]=true;
    VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    present.waitSemaphoreCount=1;
    present.pWaitSemaphores=&presented_signal;
    present.swapchainCount=1;present.pSwapchains=&swapchain_;
    present.pImageIndices=&image;
    const auto result=vkQueuePresentKHR(queue_,&present);
    if(result!=VK_SUCCESS&&result!=VK_SUBOPTIMAL_KHR&&result!=VK_ERROR_OUT_OF_DATE_KHR)
        check(result,"vkQueuePresentKHR");
    // Swapchain-image-indexed present semaphores avoid a forced queue idle on
    // every frame. A GPU readback explicitly waits for its own submission.
    if(frame.verify_pixels) {
        check(diagnostics_.time_wait(VulkanWaitKind::frame_fence, [&] { return vkWaitForFences(device_,1,&completed_,VK_TRUE,10'000'000'000ull); }),
              "vkWaitForFences(pixel verification)");
        if(timing_pending_) {
            collect_completed_gpu_timing();
            timing_pending_=false;
        }
        validate_readback(frame);
    }
    if(validation_errors_.load()>0)
        throw std::runtime_error("Vulkan validation reported GPU errors");
    if(result==VK_ERROR_OUT_OF_DATE_KHR) {
        check(diagnostics_.time_wait(VulkanWaitKind::device_idle, [&] { return vkDeviceWaitIdle(device_); }),"vkDeviceWaitIdle(out-of-date present)");
        destroy_swapchain();create_swapchain();
    }
    // Only a successfully submitted/presented frame advances instance pose.
    if(water_history_recorded_) {
        water_history_write_=1u-water_history_write_;
        water_history_valid_=true;
        water_history_camera_=camera;
        water_history_last_frame_=water_frame_time;
        water_history_scene_revision_=water_scene_revision;
        ++water_history_frames_;
    } else {
        water_history_valid_=false;
    }
    temporal_instances_.commit();
    for(auto id:resident_active_)resident_poses_.at(id).rendered=resident_frame_;
    material_cpu_profile_end_frame();
    diagnostics_.end_frame();
}
void Renderer::collect_completed_gpu_timing() {
    if(timing_queries_) {
        if(water_timing_recorded_ && timestamp_valid_bits_>0 && timestamp_valid_bits_<=64 &&
           timestamp_period_ns_>0. && std::isfinite(timestamp_period_ns_)) {
            std::uint64_t water_ticks[2]{};
            const auto result=vkGetQueryPoolResults(device_,timing_queries_,7,2,
                sizeof(water_ticks),water_ticks,sizeof(std::uint64_t),VK_QUERY_RESULT_64_BIT);
            if(result==VK_SUCCESS) {
                const auto mask=timestamp_valid_bits_==64?UINT64_MAX:
                    ((std::uint64_t{1}<<timestamp_valid_bits_)-1);
                const double ms=double((water_ticks[1]-water_ticks[0])&mask)*timestamp_period_ns_/1e6;
                std::fprintf(stderr,"[INFO] [render.vulkan.water] gpu_pass_ms=%.6f\n",ms);
            }
        }
        last_resident_timing_={};
        std::uint64_t ticks[7]{};
        auto result=vkGetQueryPoolResults(device_,timing_queries_,0,7,
            sizeof(ticks),ticks,sizeof(std::uint64_t),
            VK_QUERY_RESULT_64_BIT);
        if(result==VK_SUCCESS && timestamp_valid_bits_>0 &&
           timestamp_valid_bits_<=64 && timestamp_period_ns_>0. &&
           std::isfinite(timestamp_period_ns_)) {
            const auto mask=timestamp_valid_bits_>=64?
                UINT64_MAX:((std::uint64_t{1}<<timestamp_valid_bits_)-1);
            auto const delta=[&](unsigned begin,unsigned end) {
                return (ticks[end]-ticks[begin])&mask;
            };
            const auto opaque_end=delta(0,1);
            const auto deferred_end=delta(0,2);
            const auto postfx_end=delta(0,3);
            const auto elapsed=delta(0,4);
            // Ordered offsets allow equal timestamps and counter wrap
            // without overflowing a sum of unsigned timestamp deltas.
            if(opaque_end<=deferred_end && deferred_end<=postfx_end &&
               postfx_end<=elapsed) {
                const auto ms=timestamp_period_ns_/1e6;
                last_timing_={};
                last_timing_.gpu_timestamp_frequency_hz=static_cast<std::uint64_t>(
                    1e9/timestamp_period_ns_);
                last_timing_.total_gpu_ms=delta(0,4)*ms;
                last_timing_.opaque_gpu_ms=delta(0,1)*ms;
                last_timing_.deferred_gpu_ms=delta(1,2)*ms;
                last_timing_.postfx_gpu_ms=delta(2,3)*ms;
                last_timing_.hud_gpu_ms=delta(3,4)*ms;
                last_timing_.valid=1;
                if(resident_timing_instances_&&delta(5,6)>0&&
                   delta(0,5)+delta(5,6)+delta(6,1)==delta(0,1)){
                    last_resident_timing_.frame_serial=resident_timing_frame_;
                    last_resident_timing_.active_instances=resident_timing_instances_;
                    last_resident_timing_.compute_gpu_ms=delta(5,6)*ms;
                    last_resident_timing_.total_gpu_ms=last_timing_.total_gpu_ms;
                    last_resident_timing_.valid=1;
                }
            }else last_timing_={};
        }else last_timing_={};
    }
}
}

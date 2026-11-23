// Vulkan GPU Hi-Z depth pyramid for NorthStarCpp's native deferred pass.
// Depth is conventional Z: MAX is a conservative farthest-occluder reduction.
// Each level is a separate R32F storage/sampled mip on one device-local image.
// This is a GPU execution path, not just an offline RenderGraph plan.
#include "renderer_private.hpp"
#include "deferred_spirv.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace northstarcpp::render::vulkan {
namespace {
void require(VkResult result,const char* purpose) {
    if(result!=VK_SUCCESS)
        throw std::runtime_error(std::string(purpose)+
                                 " returned "+std::to_string(result));
}
struct HiZPush {
    std::int32_t source_width,source_height;
    std::int32_t output_width,output_height;
    std::uint32_t reversed_z;
};
static_assert(sizeof(HiZPush)==20);
}
void Renderer::destroy_hiz_resources() noexcept {
    if(!device_)return;
    destroy_hiz_cull_resources();
    if(hiz_all_mips_view_)
        vkDestroyImageView(device_,hiz_all_mips_view_,nullptr);
    hiz_all_mips_view_=VK_NULL_HANDLE;
    if(hiz_pipeline_)vkDestroyPipeline(device_,hiz_pipeline_,nullptr);
    if(hiz_pipeline_layout_)
        vkDestroyPipelineLayout(device_,hiz_pipeline_layout_,nullptr);
    if(hiz_pool_)vkDestroyDescriptorPool(device_,hiz_pool_,nullptr);
    if(hiz_set_layout_)
        vkDestroyDescriptorSetLayout(device_,hiz_set_layout_,nullptr);
    for(auto view:hiz_mip_views_)
        if(view)vkDestroyImageView(device_,view,nullptr);
    if(hiz_sampler_)vkDestroySampler(device_,hiz_sampler_,nullptr);
    if(hiz_image_)vkDestroyImage(device_,hiz_image_,nullptr);
    if(hiz_memory_)vkFreeMemory(device_,hiz_memory_,nullptr);
    if(hiz_debug_buffer_)vkDestroyBuffer(device_,hiz_debug_buffer_,nullptr);
    if(hiz_debug_memory_)vkFreeMemory(device_,hiz_debug_memory_,nullptr);
    hiz_pipeline_=VK_NULL_HANDLE;
    hiz_pipeline_layout_=VK_NULL_HANDLE;
    hiz_pool_=VK_NULL_HANDLE;
    hiz_set_layout_=VK_NULL_HANDLE;
    hiz_sampler_=VK_NULL_HANDLE;
    hiz_image_=VK_NULL_HANDLE;
    hiz_memory_=VK_NULL_HANDLE;
    hiz_debug_buffer_=VK_NULL_HANDLE;
    hiz_debug_memory_=VK_NULL_HANDLE;
    hiz_debug_capture_=false;
    hiz_sets_.clear();
    hiz_mip_views_.clear();
    hiz_mip_sizes_.clear();
    hiz_frames_submitted_=0;
    hiz_history_={};
}
void Renderer::create_hiz_resources() {
    destroy_hiz_resources();
    // Until GPU occlusion decisions are consumed by draw submissions, the
    // pyramid is opt-in: avoid spending GPU cycles without a downstream user.
    char flag[8]{};
    hiz_enabled_=deferred_enabled_ &&
        GetEnvironmentVariableA("NORTHSTARCPP_ENABLE_HIZ",
             flag,DWORD(sizeof(flag)))==1 && flag[0]=='1';
    if(!hiz_enabled_)return;
    VkFormatProperties format{};
    vkGetPhysicalDeviceFormatProperties(
        physical_,VK_FORMAT_R32_SFLOAT,&format);
    constexpr auto required=VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT|
                            VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    if((format.optimalTilingFeatures&required)!=required) {
        std::fprintf(stderr,"[WARN] [render.vulkan.hiz] "
                            "R32F storage/sampling unavailable; disabled\n");
        hiz_enabled_=false;
        return;
    }
    try {
        hiz_mip_sizes_=northstarcpp::render::hiz_mip_sizes(
            extent_.width,extent_.height);
        const auto count=static_cast<std::uint32_t>(hiz_mip_sizes_.size());
        VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        image.imageType=VK_IMAGE_TYPE_2D;
        // Vulkan requires floor(log2(max(base extent)))+1 total mips.
        // Our conservative ceil-halving chain may need one more level
        // than an unpadded NPOT image permits (e.g. 248x173 -> 9 mips).
        // Pad storage to powers of two; each dispatch still writes only
        // valid active texels, and reads clamp to explicit source_size.
        auto next_pow2=[](std::uint32_t value) {
            std::uint32_t v=1;
            while(v<value)v*=2;
            return v;
        };
        image.extent={next_pow2(hiz_mip_sizes_.front().width),
                      next_pow2(hiz_mip_sizes_.front().height),1};
        image.mipLevels=count;image.arrayLayers=1;
        image.format=VK_FORMAT_R32_SFLOAT;
        image.samples=VK_SAMPLE_COUNT_1_BIT;
        image.tiling=VK_IMAGE_TILING_OPTIMAL;
        image.usage=VK_IMAGE_USAGE_STORAGE_BIT|
                    VK_IMAGE_USAGE_SAMPLED_BIT|
                    VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        require(vkCreateImage(device_,&image,nullptr,&hiz_image_),
                "vkCreateImage(HiZ)");
        VkMemoryRequirements memory_requirements{};
        vkGetImageMemoryRequirements(device_,hiz_image_,&memory_requirements);
        VkMemoryAllocateInfo allocation{
            VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.allocationSize=memory_requirements.size;
        allocation.memoryTypeIndex=find_memory_type(
            memory_requirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        require(vkAllocateMemory(device_,&allocation,nullptr,&hiz_memory_),
                "vkAllocateMemory(HiZ)");
        require(vkBindImageMemory(device_,hiz_image_,hiz_memory_,0),
                "vkBindImageMemory(HiZ)");

        hiz_mip_views_.resize(count,VK_NULL_HANDLE);
        for(std::uint32_t i=0;i<count;++i) {
            VkImageViewCreateInfo desc{
                VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            desc.image=hiz_image_;
            desc.viewType=VK_IMAGE_VIEW_TYPE_2D;
            desc.format=VK_FORMAT_R32_SFLOAT;
            desc.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
            desc.subresourceRange.baseMipLevel=i;
            desc.subresourceRange.levelCount=1;
            desc.subresourceRange.layerCount=1;
            require(vkCreateImageView(device_,&desc,nullptr,
                   &hiz_mip_views_[i]),"vkCreateImageView(HiZ mip)");
        }
        // Occlusion compute needs access to the entire previous pyramid.
        VkImageViewCreateInfo all_mips{
            VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        all_mips.image=hiz_image_;
        all_mips.viewType=VK_IMAGE_VIEW_TYPE_2D;
        all_mips.format=VK_FORMAT_R32_SFLOAT;
        all_mips.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        all_mips.subresourceRange.levelCount=count;
        all_mips.subresourceRange.layerCount=1;
        require(vkCreateImageView(device_,&all_mips,nullptr,
                                 &hiz_all_mips_view_),
                "vkCreateImageView(HiZ all mip levels)");
        VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sampler.magFilter=sampler.minFilter=VK_FILTER_NEAREST;
        sampler.mipmapMode=VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sampler.addressModeU=sampler.addressModeV=
            sampler.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        require(vkCreateSampler(device_,&sampler,nullptr,&hiz_sampler_),
                "vkCreateSampler(HiZ)");

        std::array<VkDescriptorSetLayoutBinding,2> entries{};
        entries[0].binding=0;
        entries[0].descriptorCount=1;
        entries[0].descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        entries[0].stageFlags=VK_SHADER_STAGE_COMPUTE_BIT;
        entries[1].binding=1;
        entries[1].descriptorCount=1;
        entries[1].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        entries[1].stageFlags=VK_SHADER_STAGE_COMPUTE_BIT;
        VkDescriptorSetLayoutCreateInfo layout{
            VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        layout.bindingCount=static_cast<std::uint32_t>(entries.size());
        layout.pBindings=entries.data();
        require(vkCreateDescriptorSetLayout(device_,&layout,nullptr,
                &hiz_set_layout_),"vkCreateDescriptorSetLayout(HiZ)");

        std::array<VkDescriptorPoolSize,2> pool_sizes{{
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,count},
            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,count}
        }};
        VkDescriptorPoolCreateInfo pool{
            VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pool.maxSets=count;
        pool.poolSizeCount=2;
        pool.pPoolSizes=pool_sizes.data();
        require(vkCreateDescriptorPool(device_,&pool,nullptr,&hiz_pool_),
                "vkCreateDescriptorPool(HiZ)");
        std::vector<VkDescriptorSetLayout> layouts(count,hiz_set_layout_);
        hiz_sets_.resize(count,VK_NULL_HANDLE);
        VkDescriptorSetAllocateInfo set_info{
            VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        set_info.descriptorPool=hiz_pool_;
        set_info.descriptorSetCount=count;
        set_info.pSetLayouts=layouts.data();
        require(vkAllocateDescriptorSets(device_,&set_info,hiz_sets_.data()),
                "vkAllocateDescriptorSets(HiZ)");
        for(std::uint32_t i=0;i<count;++i) {
            VkDescriptorImageInfo src{};
            src.sampler=hiz_sampler_;
            src.imageView=i==0?depth_view_:hiz_mip_views_[i-1];
            src.imageLayout=i==0?
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:
                VK_IMAGE_LAYOUT_GENERAL;
            VkDescriptorImageInfo dst{};
            dst.imageView=hiz_mip_views_[i];
            dst.imageLayout=VK_IMAGE_LAYOUT_GENERAL;
            std::array<VkWriteDescriptorSet,2> writes{};
            for(auto& w:writes) {
                w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                w.dstSet=hiz_sets_[i];
                w.descriptorCount=1;
            }
            writes[0].dstBinding=0;
            writes[0].descriptorType=
                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[0].pImageInfo=&src;
            writes[1].dstBinding=1;
            writes[1].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
            writes[1].pImageInfo=&dst;
            vkUpdateDescriptorSets(device_,2,writes.data(),0,nullptr);
        }

        VkPushConstantRange push{
            VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(HiZPush)};
        VkPipelineLayoutCreateInfo pipeline_layout{
            VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pipeline_layout.setLayoutCount=1;
        pipeline_layout.pSetLayouts=&hiz_set_layout_;
        pipeline_layout.pushConstantRangeCount=1;
        pipeline_layout.pPushConstantRanges=&push;
        require(vkCreatePipelineLayout(device_,&pipeline_layout,nullptr,
                &hiz_pipeline_layout_),"vkCreatePipelineLayout(HiZ)");

        VkShaderModuleCreateInfo module_info{
            VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        module_info.codeSize=sizeof(shaders::hiz_reduce_compute);
        module_info.pCode=shaders::hiz_reduce_compute;
        VkShaderModule module=VK_NULL_HANDLE;
        require(vkCreateShaderModule(device_,&module_info,nullptr,&module),
                "vkCreateShaderModule(HiZ)");
        VkPipelineShaderStageCreateInfo stage{
            VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;
        stage.module=module;stage.pName="main";
        VkComputePipelineCreateInfo pipeline{
            VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        pipeline.stage=stage;
        pipeline.layout=hiz_pipeline_layout_;
        VkResult const compiled=vkCreateComputePipelines(
            device_,VK_NULL_HANDLE,1,&pipeline,nullptr,&hiz_pipeline_);
        vkDestroyShaderModule(device_,module,nullptr);
        require(compiled,"vkCreateComputePipelines(HiZ)");

        char debug[8]{};
        hiz_debug_capture_=GetEnvironmentVariableA(
            "NORTHSTARCPP_HIZ_VERIFY",debug,DWORD(sizeof(debug)))==1 &&
            debug[0]=='1';
        if(hiz_debug_capture_) {
            VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            buffer.size=sizeof(float);
            buffer.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
            require(vkCreateBuffer(device_,&buffer,nullptr,
                    &hiz_debug_buffer_),"vkCreateBuffer(HiZ QA)");
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device_,hiz_debug_buffer_,
                                          &requirements);
            VkMemoryAllocateInfo host{
                VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            host.allocationSize=requirements.size;
            host.memoryTypeIndex=find_memory_type(
                requirements.memoryTypeBits,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|
                VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            require(vkAllocateMemory(device_,&host,nullptr,
                    &hiz_debug_memory_),"vkAllocateMemory(HiZ QA)");
            require(vkBindBufferMemory(device_,hiz_debug_buffer_,
                    hiz_debug_memory_,0),"vkBindBufferMemory(HiZ QA)");
        }
        // Indirect visibility is optional; preserve HiZ and direct draws.
        try {create_hiz_cull_resources();}
        catch(std::exception const& error) {
            std::fprintf(stderr,
                "[WARN] [render.vulkan.hiz.cull] disabled: %s\n",
                error.what());
            destroy_hiz_cull_resources();
        }
        std::fprintf(stderr,
            "[INFO] [render.vulkan.hiz] GPU max-depth pyramid enabled "
            "%ux%u -> %zu mip levels; capture=%d\n",
            unsigned(extent_.width),unsigned(extent_.height),
            hiz_mip_sizes_.size(),int(hiz_debug_capture_));
    } catch(...) {
        destroy_hiz_resources();
        hiz_enabled_=false;
        throw;
    }
}
void Renderer::record_hiz_pass(VkCommandBuffer cmd) {
    if(!hiz_enabled_ || hiz_sets_.empty())return;
    // Previous frame is fenced. Throw away old mip contents, preserving the
    // imported opaque-depth image. This must be after GBuffer depth->sample.
    VkImageMemoryBarrier2 prepare{
        VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    // GPU culler sampled LAST frame's hierarchy earlier in this command
    // buffer. Prevent its reads from racing this frame's pyramid writes.
    prepare.srcStageMask=hiz_cull_dispatched_?
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT:VK_PIPELINE_STAGE_2_NONE;
    prepare.srcAccessMask=hiz_cull_dispatched_?
        VK_ACCESS_2_SHADER_SAMPLED_READ_BIT:VK_ACCESS_2_NONE;
    prepare.dstStageMask=VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    prepare.dstAccessMask=VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    prepare.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;
    prepare.newLayout=VK_IMAGE_LAYOUT_GENERAL;
    prepare.image=hiz_image_;
    prepare.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
    prepare.subresourceRange.levelCount=
        static_cast<std::uint32_t>(hiz_mip_sizes_.size());
    prepare.subresourceRange.layerCount=1;
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.imageMemoryBarrierCount=1;
    dependency.pImageMemoryBarriers=&prepare;
    vkCmdPipelineBarrier2(cmd,&dependency);

    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,hiz_pipeline_);
    for(std::size_t i=0;i<hiz_mip_sizes_.size();++i) {
        if(i) {
            // Previous mip storage write is now sampled by this dispatch.
            VkImageMemoryBarrier2 ready{
                VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            ready.srcStageMask=VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
            ready.srcAccessMask=VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
            ready.dstStageMask=VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
            ready.dstAccessMask=VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
            ready.oldLayout=ready.newLayout=VK_IMAGE_LAYOUT_GENERAL;
            ready.image=hiz_image_;
            ready.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
            ready.subresourceRange.baseMipLevel=
                static_cast<std::uint32_t>(i-1);
            ready.subresourceRange.levelCount=1;
            ready.subresourceRange.layerCount=1;
            dependency.pImageMemoryBarriers=&ready;
            vkCmdPipelineBarrier2(cmd,&dependency);
        }
        auto const src=i? hiz_mip_sizes_[i-1]:
            northstarcpp::render::HiZMip{extent_.width,extent_.height};
        auto const dst=hiz_mip_sizes_[i];
        const HiZPush push{static_cast<std::int32_t>(src.width),
                           static_cast<std::int32_t>(src.height),
                           static_cast<std::int32_t>(dst.width),
                           static_cast<std::int32_t>(dst.height),0u};
        VkDescriptorSet set=hiz_sets_[i];
        vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,
            hiz_pipeline_layout_,0,1,&set,0,nullptr);
        vkCmdPushConstants(cmd,hiz_pipeline_layout_,
            VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(push),&push);
        vkCmdDispatch(cmd,(dst.width+7u)/8u,(dst.height+7u)/8u,1);
    }
    if(hiz_debug_capture_) {
        // GPU QA: copy the level-zero centre depth, not the coarsest mip,
        // which is 1.0 whenever any background pixel is visible.
        VkImageMemoryBarrier2 to_copy{
            VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        to_copy.srcStageMask=VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
        to_copy.srcAccessMask=VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT|
                              VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        to_copy.dstStageMask=VK_PIPELINE_STAGE_2_COPY_BIT;
        to_copy.dstAccessMask=VK_ACCESS_2_TRANSFER_READ_BIT;
        to_copy.oldLayout=VK_IMAGE_LAYOUT_GENERAL;
        to_copy.newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        to_copy.image=hiz_image_;
        to_copy.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        to_copy.subresourceRange.levelCount=1;
        to_copy.subresourceRange.layerCount=1;
        dependency.pImageMemoryBarriers=&to_copy;
        vkCmdPipelineBarrier2(cmd,&dependency);
        VkBufferImageCopy region{};
        region.imageSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        region.imageSubresource.layerCount=1;
        region.imageOffset={static_cast<std::int32_t>(
            hiz_mip_sizes_[0].width/2u),static_cast<std::int32_t>(
            hiz_mip_sizes_[0].height/2u),0};
        region.imageExtent={1,1,1};
        vkCmdCopyImageToBuffer(cmd,hiz_image_,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,hiz_debug_buffer_,
            1,&region);
    }
    ++hiz_frames_submitted_;
    hiz_recorded_this_frame_=true;
}
} // namespace northstarcpp::render::vulkan

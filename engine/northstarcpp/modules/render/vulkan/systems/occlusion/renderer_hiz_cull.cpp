// Vulkan previous-frame Hi-Z visibility -> indirect material draws.
// Vulkan Render ABI remains unchanged; occlusion is conservatively opt-in.
// This stage never modifies shadow casters, GPU picking or translucent draws.
#include "renderer_private.hpp"
#include "deferred_spirv.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace northstarcpp::render::vulkan {
namespace {
void check(VkResult status,char const* action) {
    if(status!=VK_SUCCESS)
        throw std::runtime_error(std::string(action)+": VkResult="+
                                 std::to_string(static_cast<int>(status)));
}
bool environment_enabled(char const* name) noexcept {
    char buffer[8]{};
    return GetEnvironmentVariableA(name,buffer,DWORD(sizeof(buffer)))==1 &&
           buffer[0]=='1';
}
struct CullPush {
    std::uint32_t draw_count=0,viewport_width=0,viewport_height=0,mip_count=0;
};
static_assert(sizeof(CullPush)==16);
} // namespace

void Renderer::destroy_hiz_cull_resources() noexcept {
    if(!device_)return;
    if(hiz_cull_pipeline_)
        vkDestroyPipeline(device_,hiz_cull_pipeline_,nullptr);
    if(hiz_cull_pipeline_layout_)
        vkDestroyPipelineLayout(device_,hiz_cull_pipeline_layout_,nullptr);
    if(hiz_cull_pool_)
        vkDestroyDescriptorPool(device_,hiz_cull_pool_,nullptr);
    if(hiz_cull_layout_)
        vkDestroyDescriptorSetLayout(device_,hiz_cull_layout_,nullptr);
    if(hiz_cull_candidates_)
        vkDestroyBuffer(device_,hiz_cull_candidates_,nullptr);
    if(hiz_cull_candidate_memory_)
        vkFreeMemory(device_,hiz_cull_candidate_memory_,nullptr);
    if(hiz_cull_indirect_)
        vkDestroyBuffer(device_,hiz_cull_indirect_,nullptr);
    if(hiz_cull_indirect_memory_)
        vkFreeMemory(device_,hiz_cull_indirect_memory_,nullptr);
    if(hiz_cull_qa_buffer_)
        vkDestroyBuffer(device_,hiz_cull_qa_buffer_,nullptr);
    if(hiz_cull_qa_memory_)
        vkFreeMemory(device_,hiz_cull_qa_memory_,nullptr);
    hiz_cull_pipeline_=VK_NULL_HANDLE;
    hiz_cull_pipeline_layout_=VK_NULL_HANDLE;
    hiz_cull_pool_=VK_NULL_HANDLE;
    hiz_cull_layout_=VK_NULL_HANDLE;
    hiz_cull_set_=VK_NULL_HANDLE;
    hiz_cull_candidates_=hiz_cull_indirect_=hiz_cull_qa_buffer_=VK_NULL_HANDLE;
    hiz_cull_candidate_memory_=hiz_cull_indirect_memory_=
        hiz_cull_qa_memory_=VK_NULL_HANDLE;
    hiz_cull_enabled_=hiz_cull_ready_=hiz_cull_dispatched_=false;
    hiz_cull_submitted_=hiz_cull_qa_=false;
    hiz_cull_draw_count_=hiz_cull_qa_count_=0;
    hiz_cull_capacity_=0;
    hiz_candidates_scratch_.clear();
    hiz_uploaded_candidates_.reset();
}
void Renderer::create_hiz_cull_resources() {
    destroy_hiz_cull_resources();
    if(!hiz_enabled_||!environment_enabled("NORTHSTARCPP_ENABLE_HIZ_CULL"))
        return;
    // Allocate to actual material demand. The 32-bit shader index and
    // 48-byte structured candidate ABI impose an addressability limit,
    // not an arbitrary small-scene limit.
    const auto demanded=std::max<std::size_t>(64u,material_draws_.size());
    constexpr auto max_addressable=
        std::size_t(UINT32_MAX)/sizeof(HiZCullCandidate);
    std::size_t capacity=64u;
    while(capacity<demanded && capacity<=max_addressable/2u)
        capacity*=2u;
    if(capacity<demanded || capacity>max_addressable)
        throw std::length_error("HiZ GPU candidate addressability overflow");
    hiz_cull_capacity_=static_cast<std::uint32_t>(capacity);
    hiz_cull_qa_=environment_enabled("NORTHSTARCPP_HIZ_CULL_VERIFY");
    try {
        std::array<VkDescriptorSetLayoutBinding,3> bindings{};
        bindings[0]={0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,
                     VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
        bindings[1]={1,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,
                     VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
        bindings[2]={2,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,
                     VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo layout{
            VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        layout.bindingCount=std::uint32_t(bindings.size());
        layout.pBindings=bindings.data();
        check(vkCreateDescriptorSetLayout(device_,&layout,nullptr,
              &hiz_cull_layout_),"vkCreateDescriptorSetLayout(HiZ cull)");

        std::array<VkDescriptorPoolSize,2> sizes{{
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2}
        }};
        VkDescriptorPoolCreateInfo pool{
            VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pool.maxSets=1;pool.poolSizeCount=std::uint32_t(sizes.size());
        pool.pPoolSizes=sizes.data();
        check(vkCreateDescriptorPool(device_,&pool,nullptr,&hiz_cull_pool_),
              "vkCreateDescriptorPool(HiZ cull)");
        VkDescriptorSetAllocateInfo allocation{
            VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocation.descriptorPool=hiz_cull_pool_;
        allocation.descriptorSetCount=1;
        allocation.pSetLayouts=&hiz_cull_layout_;
        check(vkAllocateDescriptorSets(device_,&allocation,&hiz_cull_set_),
              "vkAllocateDescriptorSets(HiZ cull)");

        auto const create_buffer=[&](VkDeviceSize bytes,
                                     VkBufferUsageFlags usage,
                                     VkMemoryPropertyFlags memory_flags,
                                     VkBuffer& buffer,VkDeviceMemory& memory) {
            VkBufferCreateInfo desc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            desc.size=bytes;desc.usage=usage;
            check(vkCreateBuffer(device_,&desc,nullptr,&buffer),
                  "vkCreateBuffer(HiZ cull)");
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device_,buffer,&requirements);
            VkMemoryAllocateInfo alloc{
                VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            alloc.allocationSize=requirements.size;
            alloc.memoryTypeIndex=find_memory_type(
                requirements.memoryTypeBits,memory_flags);
            check(vkAllocateMemory(device_,&alloc,nullptr,&memory),
                  "vkAllocateMemory(HiZ cull)");
            check(vkBindBufferMemory(device_,buffer,memory,0),
                  "vkBindBufferMemory(HiZ cull)");
        };
        VkDeviceSize const candidate_bytes=
            VkDeviceSize(hiz_cull_capacity_)*sizeof(HiZCullCandidate);
        VkDeviceSize const draw_bytes=
            VkDeviceSize(hiz_cull_capacity_)*sizeof(VkDrawIndirectCommand);
        create_buffer(candidate_bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|
                VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            hiz_cull_candidates_,hiz_cull_candidate_memory_);
        create_buffer(draw_bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|
                VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT|
                VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
            hiz_cull_indirect_,hiz_cull_indirect_memory_);
        if(hiz_cull_qa_) {
            create_buffer(draw_bytes,VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|
                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                hiz_cull_qa_buffer_,hiz_cull_qa_memory_);
        }

        VkDescriptorImageInfo image{};
        image.sampler=hiz_sampler_;
        image.imageView=hiz_all_mips_view_;
        image.imageLayout=VK_IMAGE_LAYOUT_GENERAL;
        VkDescriptorBufferInfo candidates{
            hiz_cull_candidates_,0,candidate_bytes};
        VkDescriptorBufferInfo output{
            hiz_cull_indirect_,0,draw_bytes};
        std::array<VkWriteDescriptorSet,3> updates{};
        for(std::uint32_t i=0;i<3;++i) {
            auto& update=updates[i];
            update.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            update.dstSet=hiz_cull_set_;
            update.dstBinding=i;
            update.descriptorCount=1;
        }
        updates[0].descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        updates[0].pImageInfo=&image;
        updates[1].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        updates[1].pBufferInfo=&candidates;
        updates[2].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        updates[2].pBufferInfo=&output;
        vkUpdateDescriptorSets(device_,std::uint32_t(updates.size()),
                               updates.data(),0,nullptr);
        VkPushConstantRange range{
            VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(CullPush)};
        VkPipelineLayoutCreateInfo pipeline_layout{
            VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pipeline_layout.setLayoutCount=1;
        pipeline_layout.pSetLayouts=&hiz_cull_layout_;
        pipeline_layout.pushConstantRangeCount=1;
        pipeline_layout.pPushConstantRanges=&range;
        check(vkCreatePipelineLayout(device_,&pipeline_layout,nullptr,
                                    &hiz_cull_pipeline_layout_),
              "vkCreatePipelineLayout(HiZ cull)");
        VkShaderModuleCreateInfo module_info{
            VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        module_info.codeSize=sizeof(shaders::hiz_cull_compute);
        module_info.pCode=shaders::hiz_cull_compute;
        VkShaderModule module=VK_NULL_HANDLE;
        check(vkCreateShaderModule(device_,&module_info,nullptr,&module),
              "vkCreateShaderModule(HiZ cull)");
        VkPipelineShaderStageCreateInfo stage{
            VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;
        stage.module=module;stage.pName="main";
        VkComputePipelineCreateInfo pipeline{
            VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        pipeline.stage=stage;
        pipeline.layout=hiz_cull_pipeline_layout_;
        VkResult compiled=vkCreateComputePipelines(
            device_,VK_NULL_HANDLE,1,&pipeline,nullptr,&hiz_cull_pipeline_);
        vkDestroyShaderModule(device_,module,nullptr);
        check(compiled,"vkCreateComputePipelines(HiZ cull)");
        hiz_cull_enabled_=true;
        std::fprintf(stderr,
            "[INFO] [render.vulkan.hiz.cull] GPU indirect material culling "
            "enabled (capacity=%u, conservative history, verification=%u)\n",
            unsigned(hiz_cull_capacity_),unsigned(hiz_cull_qa_));
    } catch(...) {
        destroy_hiz_cull_resources();
        throw;
    }
}
void Renderer::prepare_hiz_cull_candidates(bool deferred, const NorthStarRenderFrame& frame,
                                           const FrameProjection& projection) {
    hiz_cull_ready_=false;
    hiz_cull_dispatched_=false;
    hiz_cull_draw_count_=0;
    hiz_recorded_this_frame_=false;
    if(!hiz_cull_enabled_)return;
    if(material_draws_.size()>hiz_cull_capacity_) {
        // Called after the previous frame fence: resize cannot race
        // in-flight indirect reads or compute writes.
        try {create_hiz_cull_resources();}
        catch(std::exception const& error) {
            std::fprintf(stderr,
                "[WARN] [render.vulkan.hiz.cull] growth failed; "
                "falling back to direct draws: %s\n",error.what());
            destroy_hiz_cull_resources();
            return;
        }
    }
    if(!deferred || !skinned_sources_.empty() ||
       std::any_of(material_draws_.begin(),material_draws_.end(),
                   [](MaterialDraw const& d){return d.blend_mode==1u;})) {
        hiz_history_.begin_frame(extent_.width,extent_.height,0,true);
        return;
    }
    // Geometry and material draw state can both change which passes write
    // depth. Require matching inputs before the old pyramid can cull a draw.
    HiZFingerprint fingerprint;
    projection.append_fingerprint(fingerprint);
    fingerprint.append(triangle_input_revision_);
    fingerprint.append(material_input_revision_);
    fingerprint.append(gpu_sky_uniforms_.flags[0]>.5f);
    // Cubes are supplied per frame. Hash the compact inputs before expansion
    // to 36 vertices each; world-surface draws already bypass deferred Hi-Z.
    static_assert(sizeof(NorthStarRenderCube)==14*sizeof(float));
    fingerprint.append(frame.selected);
    fingerprint.append_bytes(frame.cubes,std::size_t(frame.count)*sizeof(*frame.cubes));
    auto const candidate_count=static_cast<std::uint32_t>(material_draws_.size());
    fingerprint.append(candidate_count);
    for (auto const& draw:material_draws_)
        fingerprint.append_draw(draw.first,draw.count,draw.blend_mode,
                                draw.gbuffer_pipeline,draw.is_sky);
    auto const signature=fingerprint.value();
    hiz_history_.begin_frame(extent_.width,extent_.height,signature,
                             !temporal_frame_.history_valid);
    if(!hiz_history_.eligible_for_occlusion() ||
       hiz_debug_capture_ || material_draws_.empty())
        return;

    const HiZCandidateKey key{signature,extent_.width,extent_.height};
    if (!hiz_uploaded_candidates_ || !(*hiz_uploaded_candidates_ == key)) {
        hiz_candidates_scratch_.clear();
        hiz_candidates_scratch_.reserve(material_draws_.size());
        const float margin_x=2.f/float(extent_.width),margin_y=2.f/float(extent_.height);
        auto clip_at=[&](std::size_t index) {
            auto const& clip=material_frame_vertices_[index].clip;
            return HiZClipPosition{clip[0],clip[1],clip[2],clip[3]};
        };
        for (auto const& draw:material_draws_)
            hiz_candidates_scratch_.push_back(make_hiz_candidate(draw.first,draw.count,
                material_frame_vertices_.size(),!draw.is_sky&&draw.blend_mode==0&&draw.gbuffer_pipeline,
                margin_x,margin_y,clip_at));
        auto const length=VkDeviceSize(hiz_candidates_scratch_.size())*sizeof(HiZCullCandidate);
        void* mapped=nullptr;
        check(vkMapMemory(device_,hiz_cull_candidate_memory_,0,length,0,&mapped),
              "vkMapMemory(HiZ cull candidates)");
        std::memcpy(mapped,hiz_candidates_scratch_.data(),std::size_t(length));
        vkUnmapMemory(device_,hiz_cull_candidate_memory_);
        hiz_uploaded_candidates_=key;
    }
    hiz_cull_draw_count_=candidate_count;
    hiz_cull_ready_=true;
}
void Renderer::record_hiz_cull_pass(VkCommandBuffer cmd) {
    if(!hiz_cull_enabled_||!hiz_cull_ready_||!hiz_cull_draw_count_)return;
    // The prior frame's pyramid is resident with GENERAL layout and the
    // previous queue's fence has been waited before this frame began.
    VkImageMemoryBarrier2 ready{
        VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    ready.srcStageMask=VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    ready.srcAccessMask=VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    ready.dstStageMask=VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    ready.dstAccessMask=VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    ready.oldLayout=ready.newLayout=VK_IMAGE_LAYOUT_GENERAL;
    ready.image=hiz_image_;
    ready.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
    ready.subresourceRange.levelCount=std::uint32_t(hiz_mip_sizes_.size());
    ready.subresourceRange.layerCount=1;
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount=1;dep.pImageMemoryBarriers=&ready;
    vkCmdPipelineBarrier2(cmd,&dep);

    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,hiz_cull_pipeline_);
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,
        hiz_cull_pipeline_layout_,0,1,&hiz_cull_set_,0,nullptr);
    CullPush push{hiz_cull_draw_count_,extent_.width,extent_.height,
                  std::uint32_t(hiz_mip_sizes_.size())};
    vkCmdPushConstants(cmd,hiz_cull_pipeline_layout_,
                       VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(push),&push);
    vkCmdDispatch(cmd,(hiz_cull_draw_count_+63u)/64u,1u,1u);
    VkBufferMemoryBarrier2 command_ready{
        VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
    command_ready.srcStageMask=VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    command_ready.srcAccessMask=VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    command_ready.dstStageMask=VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT|
                               VK_PIPELINE_STAGE_2_COPY_BIT;
    command_ready.dstAccessMask=VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT|
                                VK_ACCESS_2_TRANSFER_READ_BIT;
    command_ready.buffer=hiz_cull_indirect_;
    command_ready.offset=0;
    command_ready.size=VkDeviceSize(hiz_cull_draw_count_)*
                       sizeof(VkDrawIndirectCommand);
    dep.imageMemoryBarrierCount=0;dep.pImageMemoryBarriers=nullptr;
    dep.bufferMemoryBarrierCount=1;dep.pBufferMemoryBarriers=&command_ready;
    vkCmdPipelineBarrier2(cmd,&dep);
    if(hiz_cull_qa_) {
        VkBufferCopy region{
            0,0,VkDeviceSize(hiz_cull_draw_count_)*
                sizeof(VkDrawIndirectCommand)};
        vkCmdCopyBuffer(cmd,hiz_cull_indirect_,hiz_cull_qa_buffer_,
                        1,&region);
        hiz_cull_qa_count_=hiz_cull_draw_count_;
        hiz_cull_submitted_=true;
    }
    hiz_cull_dispatched_=true;
}
void Renderer::poll_hiz_cull_qa() {
    if(!hiz_cull_submitted_||!hiz_cull_qa_||!hiz_cull_qa_count_)return;
    // Called strictly after the per-frame fence; QA reads asynchronous
    // transfer results from the previous submission, never stalls rendering.
    VkDeviceSize bytes=VkDeviceSize(hiz_cull_qa_count_)*
                       sizeof(VkDrawIndirectCommand);
    void* mapped=nullptr;
    check(vkMapMemory(device_,hiz_cull_qa_memory_,0,bytes,0,&mapped),
          "vkMapMemory(HiZ GPU QA readback)");
    auto const* commands=static_cast<VkDrawIndirectCommand const*>(mapped);
    unsigned suppressed=0;
    for(std::uint32_t i=0;i<hiz_cull_qa_count_;++i)
        if(commands[i].vertexCount && commands[i].instanceCount==0u)
            ++suppressed;
    vkUnmapMemory(device_,hiz_cull_qa_memory_);
    std::fprintf(stderr,
        "[INFO] [render.vulkan.hiz.cull] GPU readback candidates=%u "
        "suppressed=%u\n",hiz_cull_qa_count_,suppressed);
    hiz_cull_submitted_=false;
    hiz_cull_qa_count_=0;
    char expected[16]{};
    if(GetEnvironmentVariableA("NORTHSTARCPP_HIZ_EXPECT_CULLED",
            expected,DWORD(sizeof(expected)))>0) {
        unsigned minimum=0;
        if(std::sscanf(expected,"%u",&minimum)==1 && suppressed<minimum)
            throw std::runtime_error(
                "HiZ GPU visibility QA: expected >= "+
                std::to_string(minimum)+" hidden draws, got "+
                std::to_string(suppressed));
    }
}
} // namespace northstarcpp::render::vulkan

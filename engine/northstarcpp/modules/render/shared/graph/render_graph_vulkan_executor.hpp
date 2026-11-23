#pragma once
// Provider-independent Vulkan Sync2 command-buffer executor for RenderGraph.
// The caller owns VkDevice, VkCommandBuffer, VkImage resources and render-pass
// recording. This executor emits layout/access/sync2 barriers in plan order;
// it does not implement a NorthStar engine.render Vulkan GPU provider.
#include "render_graph_vulkan_sync.hpp"
#include "../../../shared/frame_memory_counters.hpp"
#include <array>
#include <functional>
#include <stdexcept>
#include <vector>

namespace northstarcpp::render {
struct VulkanGraphImage {
    VkImage image=VK_NULL_HANDLE;
    VkImageSubresourceRange range{};
    std::uint32_t src_queue_family=VK_QUEUE_FAMILY_IGNORED;
    std::uint32_t dst_queue_family=VK_QUEUE_FAMILY_IGNORED;
    bool discard_on_first_use=false;
    // Buffer-backed graph resources use a VkBufferMemoryBarrier2 rather than
    // incorrectly treating a storage buffer as an image transition.
    VkBuffer buffer=VK_NULL_HANDLE;
    VkDeviceSize buffer_offset=0,buffer_size=VK_WHOLE_SIZE;
};
inline void record_vulkan_graph(
    VkCommandBuffer command,PFN_vkCmdPipelineBarrier2 cmd_barrier,
    const RenderGraphPlan& plan,
    VulkanGraphImage const* images,std::size_t image_count,
    const std::function<void(PassId,VkCommandBuffer)>& pass_recorder) {
    if(command==VK_NULL_HANDLE || !cmd_barrier || !pass_recorder ||
       (image_count && !images) || image_count!=plan.lifetimes.size())
        throw std::invalid_argument("Incomplete Vulkan graph execution contract");

    // Small passes record barriers in place. Bigger passes share one
    // overflow allocation across the execution.
    std::array<VkImageMemoryBarrier2,8> inline_barriers;
    std::array<VkBufferMemoryBarrier2,8> inline_buffer_barriers;
    std::vector<VkImageMemoryBarrier2> overflow;
    std::vector<VkBufferMemoryBarrier2> overflow_buffer;
    for(std::size_t index=0;index<plan.passes.size();++index) {
        auto const& pass=plan.passes[index];
        auto const count=pass.transitions.size();
        std::size_t image_need=0,buffer_need=0;
        for(auto const& transition:pass.transitions) {
            if(transition.resource>=image_count)
                throw std::out_of_range("Vulkan graph resource ID outside binding table");
            if(images[transition.resource].buffer!=VK_NULL_HANDLE)++buffer_need;
            else ++image_need;
        }
        auto* barriers=inline_barriers.data();
        auto* buffer_barriers=inline_buffer_barriers.data();
        if(image_need>inline_barriers.size()) {
            diagnostics::frame_memory::resize(overflow,image_need);
            barriers=overflow.data();
        }
        if(buffer_need>inline_buffer_barriers.size()) {
            diagnostics::frame_memory::resize(overflow_buffer,buffer_need);
            buffer_barriers=overflow_buffer.data();
        }
        std::uint32_t image_transitions=0,buffer_transitions=0;
        for(std::size_t i=0;i<count;++i) {
            auto transition=pass.transitions[i];
            if(transition.resource>=image_count)
                throw std::out_of_range("Vulkan graph resource ID outside binding table");
            auto const& resource=images[transition.resource];
            if(resource.discard_on_first_use &&
               plan.lifetimes[transition.resource].first==static_cast<int>(index))
                transition.before=ResourceAccess::Undefined;
            if(resource.buffer!=VK_NULL_HANDLE) {
                if(resource.image!=VK_NULL_HANDLE)
                    throw std::invalid_argument(
                        "Vulkan graph resource cannot be image and buffer");
                buffer_barriers[buffer_transitions++]=vulkan_sync2_buffer_barrier(
                    transition,resource.buffer,resource.buffer_offset,
                    resource.buffer_size,
                    resource.src_queue_family,resource.dst_queue_family);
            }else{
                barriers[image_transitions++]=vulkan_sync2_image_barrier(
                    transition,resource.image,resource.range,
                    resource.src_queue_family,resource.dst_queue_family);
            }
        }
        if(count) {
            VkDependencyInfo deps{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            deps.imageMemoryBarrierCount=image_transitions;
            deps.pImageMemoryBarriers=image_transitions?barriers:nullptr;
            deps.bufferMemoryBarrierCount=buffer_transitions;
            deps.pBufferMemoryBarriers=buffer_transitions?buffer_barriers:nullptr;
            cmd_barrier(command,&deps);
        }
        pass_recorder(pass.id,command);
    }
}

inline void record_vulkan_graph(
    VkCommandBuffer command,PFN_vkCmdPipelineBarrier2 cmd_barrier,
    const RenderGraphPlan& plan,
    const std::vector<VulkanGraphImage>& images,
    const std::function<void(PassId,VkCommandBuffer)>& pass_recorder) {
    record_vulkan_graph(command,cmd_barrier,plan,images.data(),images.size(),pass_recorder);
}
} // namespace northstarcpp::render

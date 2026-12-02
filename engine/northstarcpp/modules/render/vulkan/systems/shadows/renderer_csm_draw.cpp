// Vulkan 1.3 depth-only 3-cascade rendering: native geometry + skinned mesh.
#include "renderer_private.hpp"
#include "deferred_spirv.hpp"
#include "material_spirv.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>
namespace northstarcpp::render::vulkan {
namespace {
void shadow_check(VkResult code,const char* what) {
    if(code!=VK_SUCCESS)throw std::runtime_error(
        std::string(what)+" VkResult="+std::to_string(int(code)));
}
}
void Renderer::create_csm_pipelines() {
    if(!csm_enabled_)return;
    VkShaderModule vertex=VK_NULL_HANDLE;
    VkShaderModuleCreateInfo shader{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    shader.codeSize=sizeof(shaders::deferred_shadow_vertex);
    shader.pCode=shaders::deferred_shadow_vertex;
    shadow_check(vkCreateShaderModule(device_,&shader,nullptr,&vertex),
                 "vkCreateShaderModule(CSM)");
    VkShaderModule rigid_vertex=VK_NULL_HANDLE,rigid_fragment=VK_NULL_HANDLE;
    try {
        const std::array<VkPushConstantRange,2> pushes{{
            {VK_SHADER_STAGE_VERTEX_BIT,0,4},
            {VK_SHADER_STAGE_FRAGMENT_BIT,4,12}}};
        const std::array<VkDescriptorSetLayout,2> descriptor_layouts{
            csm_descriptor_layout_,material_set_layout_};
        VkPipelineLayoutCreateInfo layout{
            VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layout.setLayoutCount=static_cast<std::uint32_t>(descriptor_layouts.size());
        layout.pSetLayouts=descriptor_layouts.data();
        layout.pushConstantRangeCount=static_cast<std::uint32_t>(pushes.size());
        layout.pPushConstantRanges=pushes.data();
        shadow_check(vkCreatePipelineLayout(device_,&layout,nullptr,
                     &csm_pipeline_layout_),"vkCreatePipelineLayout(CSM)");
        VkPipelineShaderStageCreateInfo stage{
            VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        stage.stage=VK_SHADER_STAGE_VERTEX_BIT;
        stage.module=vertex;stage.pName="main";
        VkVertexInputBindingDescription binding{
            0,sizeof(ColoredVertex),VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription attribute{
            0,0,VK_FORMAT_R32G32B32_SFLOAT,
            offsetof(ColoredVertex,world)};
        VkPipelineVertexInputStateCreateInfo input{
            VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        input.vertexBindingDescriptionCount=1;
        input.pVertexBindingDescriptions=&binding;
        input.vertexAttributeDescriptionCount=1;
        input.pVertexAttributeDescriptions=&attribute;
        VkPipelineInputAssemblyStateCreateInfo assembly{
            VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{
            VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount=viewport.scissorCount=1;
        VkPipelineRasterizationStateCreateInfo raster{
            VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.polygonMode=VK_POLYGON_MODE_FILL;
        raster.cullMode=VK_CULL_MODE_NONE;
        raster.lineWidth=1.f;raster.depthBiasEnable=VK_TRUE;
        VkPipelineMultisampleStateCreateInfo multisample{
            VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        multisample.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo depth{
            VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        depth.depthTestEnable=depth.depthWriteEnable=VK_TRUE;
        depth.depthCompareOp=VK_COMPARE_OP_LESS;
        VkPipelineColorBlendStateCreateInfo blend{
            VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        VkDynamicState dynamics[]{
            VK_DYNAMIC_STATE_VIEWPORT,
            VK_DYNAMIC_STATE_SCISSOR,
            VK_DYNAMIC_STATE_DEPTH_BIAS};
        VkPipelineDynamicStateCreateInfo dynamic{
            VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dynamic.dynamicStateCount=3;dynamic.pDynamicStates=dynamics;
        VkPipelineRenderingCreateInfo rendering{
            VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rendering.colorAttachmentCount=0;
        rendering.depthAttachmentFormat=VK_FORMAT_D32_SFLOAT;
        VkGraphicsPipelineCreateInfo pipeline{
            VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        pipeline.pNext=&rendering;
        pipeline.stageCount=1;pipeline.pStages=&stage;
        pipeline.pVertexInputState=&input;
        pipeline.pInputAssemblyState=&assembly;
        pipeline.pViewportState=&viewport;
        pipeline.pRasterizationState=&raster;
        pipeline.pMultisampleState=&multisample;
        pipeline.pDepthStencilState=&depth;
        pipeline.pColorBlendState=&blend;
        pipeline.pDynamicState=&dynamic;
        pipeline.layout=csm_pipeline_layout_;
        shadow_check(create_cached_graphics_pipelines(1,&pipeline,&csm_primitive_pipeline_),
                     "vkCreateGraphicsPipelines(CSM primitive)");
        binding.stride=sizeof(MaterialClipVertex);
        attribute.offset=offsetof(MaterialClipVertex,world);
        shadow_check(create_cached_graphics_pipelines(1,&pipeline,&csm_material_pipeline_),
                     "vkCreateGraphicsPipelines(CSM material)");
        shader.codeSize=sizeof(shaders::rigid_shadow_vertex);
        shader.pCode=shaders::rigid_shadow_vertex;
        shadow_check(vkCreateShaderModule(device_,&shader,nullptr,&rigid_vertex),
                     "vkCreateShaderModule(rigid CSM)");
        stage.module=rigid_vertex;
        shader.codeSize=sizeof(shaders::rigid_shadow_alpha_fragment);
        shader.pCode=shaders::rigid_shadow_alpha_fragment;
        shadow_check(vkCreateShaderModule(device_,&shader,nullptr,&rigid_fragment),
            "vkCreateShaderModule(rigid CSM alpha)");
        std::array<VkPipelineShaderStageCreateInfo,2> rigid_stages{stage,stage};
        rigid_stages[1].stage=VK_SHADER_STAGE_FRAGMENT_BIT;
        rigid_stages[1].module=rigid_fragment;
        pipeline.stageCount=static_cast<std::uint32_t>(rigid_stages.size());
        pipeline.pStages=rigid_stages.data();
        const VkVertexInputAttributeDescription rigid_shadow_attributes[]{
            rigid_attributes[0],rigid_attributes[1],rigid_attributes[3],rigid_attributes[4],
            rigid_attributes[5],rigid_attributes[6],rigid_attributes[7],
            rigid_attributes[8],rigid_attributes[9]};
        input.vertexBindingDescriptionCount=static_cast<std::uint32_t>(rigid_bindings.size());
        input.pVertexBindingDescriptions=rigid_bindings.data();
        input.vertexAttributeDescriptionCount=static_cast<std::uint32_t>(std::size(rigid_shadow_attributes));
        input.pVertexAttributeDescriptions=rigid_shadow_attributes;
        shadow_check(create_cached_graphics_pipelines(1,&pipeline,&csm_rigid_pipeline_),
                     "vkCreateGraphicsPipelines(rigid CSM)");
    } catch(...) {
        if(rigid_fragment)vkDestroyShaderModule(device_,rigid_fragment,nullptr);
        if(rigid_vertex)vkDestroyShaderModule(device_,rigid_vertex,nullptr);
        vkDestroyShaderModule(device_,vertex,nullptr);
        throw;
    }
    vkDestroyShaderModule(device_,rigid_fragment,nullptr);
    vkDestroyShaderModule(device_,rigid_vertex,nullptr);
    vkDestroyShaderModule(device_,vertex,nullptr);
}
void Renderer::record_csm_pass(VkCommandBuffer cmd) {
    if(!csm_enabled_)return;
    update_csm_matrices();
    const VkDeviceSize offset=0;
    VkViewport viewport{0,0,float(csm_resolution_),
                        float(csm_resolution_),0,1};
    VkRect2D scissor{};scissor.extent={csm_resolution_,csm_resolution_};
    for(unsigned cascade=0;cascade<csm_cascades_;++cascade) {
        VkRenderingAttachmentInfo depth{
            VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        depth.imageView=csm_layer_views_[cascade];
        depth.imageLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        depth.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;
        depth.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
        depth.clearValue.depthStencil={1.f,0u};
        VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
        info.renderArea.extent={csm_resolution_,csm_resolution_};
        info.layerCount=1;info.pDepthAttachment=&depth;
        vkCmdBeginRendering(cmd,&info);
        vkCmdSetViewport(cmd,0,1,&viewport);
        vkCmdSetScissor(cmd,0,1,&scissor);
        vkCmdSetDepthBias(cmd,1.25f,0.f,1.75f);
        vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
            csm_pipeline_layout_,0,1,&csm_descriptor_set_,0,nullptr);
        vkCmdPushConstants(cmd,csm_pipeline_layout_,VK_SHADER_STAGE_VERTEX_BIT,
                           0,sizeof(cascade),&cascade);
        if(render_vertices_) {
            vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
                              csm_primitive_pipeline_);
            vkCmdBindVertexBuffers(cmd,0,1,&vertices_buffer_,&offset);
            vkCmdDraw(cmd,render_vertices_,1,0,0);
        }
        if(!skin_draws_.empty()) {
            vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
                              csm_material_pipeline_);
            vkCmdBindVertexBuffers(cmd,0,1,&skin_output_.handle,&offset);
            for(auto const& draw:skin_draws_)
                if(draw.gbuffer_pipeline && draw.count)
                    vkCmdDraw(cmd,draw.count,1,draw.first,0);
        }
        if(!material_draws_.empty()) {
            vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
                              csm_material_pipeline_);
            vkCmdBindVertexBuffers(cmd,0,1,&material_vertices_buffer_,&offset);
            for(auto const& draw:material_draws_) {
                // Alpha-masked casters need a separate cutout fragment shader.
                // Skip rather than creating an incorrect solid shadow.
                if(!draw.is_sky && draw.blend_mode==0 &&
                   draw.gbuffer_pipeline && draw.count)
                    vkCmdDraw(cmd,draw.count,1,draw.first,0);
            }
        }
        if(!rigid_draws_.empty()) {
            vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,csm_rigid_pipeline_);
            const auto descriptor_start=material_sources_.size()+skinned_sources_.size();
            std::uint32_t current_material=UINT32_MAX;
            for(const auto& draw:rigid_draws_) {
                if(draw.material_index!=current_material) {
                    current_material=draw.material_index;
                    const auto& material=rigid_material_sources_[current_material];
                    const auto cutoff=static_cast<std::uint32_t>(
                        std::lround(std::clamp(material.alpha_cutoff,0.f,1.f)*255.f));
                    const std::uint32_t flags=(material.textures[0].empty()?0u:1u) |
                        (material.blend_mode==1?1u<<5u:0u) | (cutoff<<6u);
                    struct ShadowMaterial {std::uint32_t flags;float cutoff,alpha;};
                    static_assert(sizeof(ShadowMaterial)==12);
                    const ShadowMaterial material_push{flags,material.alpha_cutoff,material.tint[3]};
                    vkCmdPushConstants(cmd,csm_pipeline_layout_,VK_SHADER_STAGE_FRAGMENT_BIT,
                        4,sizeof(material_push),&material_push);
                    const auto set=material_sets_.at(descriptor_start+current_material);
                    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
                        csm_pipeline_layout_,1,1,&set,0,nullptr);
                }
                draw_rigid_geometry(cmd,draw);
            }
        }
        draw_resident_shadows(cmd);
        vkCmdEndRendering(cmd);
    }
}
} // namespace northstarcpp::render::vulkan

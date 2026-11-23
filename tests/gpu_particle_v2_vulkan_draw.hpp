#pragma once
// Real Vulkan vkCmdDrawIndirect: compute compacted SSBO -> graphics color image.
// Created only for QA; the Player renderer must own its frame-graph resources.
struct VulkanParticleIndirectDraw {
    VkDevice device=VK_NULL_HANDLE;
    VkImage image=VK_NULL_HANDLE;
    VkDeviceMemory memory=VK_NULL_HANDLE;
    VkImageView view=VK_NULL_HANDLE;
    VkRenderPass render_pass=VK_NULL_HANDLE;
    VkFramebuffer framebuffer=VK_NULL_HANDLE;
    VkShaderModule vertex=VK_NULL_HANDLE,fragment=VK_NULL_HANDLE;
    VkPipeline pipeline=VK_NULL_HANDLE;
    static constexpr std::uint32_t width=64u,height=64u;
    ~VulkanParticleIndirectDraw(){
        if(!device)return;
        if(pipeline)vkDestroyPipeline(device,pipeline,nullptr);
        if(vertex)vkDestroyShaderModule(device,vertex,nullptr);
        if(fragment)vkDestroyShaderModule(device,fragment,nullptr);
        if(framebuffer)vkDestroyFramebuffer(device,framebuffer,nullptr);
        if(render_pass)vkDestroyRenderPass(device,render_pass,nullptr);
        if(view)vkDestroyImageView(device,view,nullptr);
        if(image)vkDestroyImage(device,image,nullptr);
        if(memory)vkFreeMemory(device,memory,nullptr);
    }
    void create(VkDevice dev,VkPhysicalDevice physical,
                VkPipelineLayout layout,char const* vs,char const* ps) {
        device=dev;
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType=VK_IMAGE_TYPE_2D;
        info.extent={width,height,1};
        info.mipLevels=1;info.arrayLayers=1;
        info.format=VK_FORMAT_R8G8B8A8_UNORM;
        info.tiling=VK_IMAGE_TILING_OPTIMAL;
        info.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
        info.usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|
                   VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        info.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
        info.samples=VK_SAMPLE_COUNT_1_BIT;
        vk(vkCreateImage(device,&info,nullptr,&image),"Create VFX color target");
        VkMemoryRequirements needed{};vkGetImageMemoryRequirements(device,image,&needed);
        VkPhysicalDeviceMemoryProperties props{};
        vkGetPhysicalDeviceMemoryProperties(physical,&props);
        unsigned type=props.memoryTypeCount;
        for(unsigned i=0;i<props.memoryTypeCount;++i) {
            if((needed.memoryTypeBits&(1u<<i)) &&
               (props.memoryTypes[i].propertyFlags&VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
                type=i;break;
            }
        }
        if(type==props.memoryTypeCount) {
            for(unsigned i=0;i<props.memoryTypeCount;++i)
                if(needed.memoryTypeBits&(1u<<i)){type=i;break;}
        }
        require(type<props.memoryTypeCount,"No color image memory type");
        VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocate.allocationSize=needed.size;allocate.memoryTypeIndex=type;
        vk(vkAllocateMemory(device,&allocate,nullptr,&memory),"Allocate VFX color memory");
        vk(vkBindImageMemory(device,image,memory,0),"Bind VFX color image");
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image=image;vi.viewType=VK_IMAGE_VIEW_TYPE_2D;
        vi.format=info.format;
        vi.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        vi.subresourceRange.levelCount=1;vi.subresourceRange.layerCount=1;
        vk(vkCreateImageView(device,&vi,nullptr,&view),"Create VFX color view");
        VkAttachmentDescription attachment{};
        attachment.format=info.format;attachment.samples=VK_SAMPLE_COUNT_1_BIT;
        attachment.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachment.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
        attachment.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
        attachment.finalLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        VkAttachmentReference color{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount=1;sub.pColorAttachments=&color;
        VkSubpassDependency dependency{};
        dependency.srcSubpass=VK_SUBPASS_EXTERNAL;
        dependency.dstSubpass=0;
        dependency.srcStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependency.dstStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependency.dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        rp.attachmentCount=1;rp.pAttachments=&attachment;
        rp.subpassCount=1;rp.pSubpasses=&sub;
        rp.dependencyCount=1;rp.pDependencies=&dependency;
        vk(vkCreateRenderPass(device,&rp,nullptr,&render_pass),"Create VFX renderpass");
        VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fb.renderPass=render_pass;fb.attachmentCount=1;fb.pAttachments=&view;
        fb.width=width;fb.height=height;fb.layers=1;
        vk(vkCreateFramebuffer(device,&fb,nullptr,&framebuffer),"Create VFX framebuffer");
        auto make_shader=[&](const char* path,VkShaderModule& dst){
            auto const words=load(path);
            VkShaderModuleCreateInfo mod{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            mod.codeSize=words.size()*4u;mod.pCode=words.data();
            vk(vkCreateShaderModule(device,&mod,nullptr,&dst),"Create VFX draw module");
        };
        make_shader(vs,vertex);make_shader(ps,fragment);
        VkPipelineShaderStageCreateInfo stages[2]{};
        for(auto& stage:stages){
            stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stage.pName="main";
        }
        stages[0].stage=VK_SHADER_STAGE_VERTEX_BIT;stages[0].module=vertex;
        stages[1].stage=VK_SHADER_STAGE_FRAGMENT_BIT;stages[1].module=fragment;
        VkPipelineVertexInputStateCreateInfo vertex_input{
            VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo assembly{
            VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkViewport vp{0.f,0.f,float(width),float(height),0.f,1.f};
        VkRect2D rect{};rect.extent={width,height};
        VkPipelineViewportStateCreateInfo viewport{
            VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount=1;viewport.pViewports=&vp;
        viewport.scissorCount=1;viewport.pScissors=&rect;
        VkPipelineRasterizationStateCreateInfo raster{
            VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.polygonMode=VK_POLYGON_MODE_FILL;raster.cullMode=VK_CULL_MODE_NONE;
        raster.frontFace=VK_FRONT_FACE_COUNTER_CLOCKWISE;
        raster.lineWidth=1.f;
        VkPipelineMultisampleStateCreateInfo ms{
            VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState blend{};
        blend.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|
            VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo blending{
            VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blending.attachmentCount=1;blending.pAttachments=&blend;
        VkGraphicsPipelineCreateInfo graphics{
            VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        graphics.stageCount=2;graphics.pStages=stages;
        graphics.pVertexInputState=&vertex_input;
        graphics.pInputAssemblyState=&assembly;
        graphics.pViewportState=&viewport;
        graphics.pRasterizationState=&raster;
        graphics.pMultisampleState=&ms;
        graphics.pColorBlendState=&blending;
        graphics.layout=layout;
        graphics.renderPass=render_pass;
        vk(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&graphics,
            nullptr,&pipeline),"Create VFX indirect graphics pipeline");
    }
    void record(VkCommandBuffer cmd,VkPipelineLayout layout,
                VkDescriptorSet descriptor,VkBuffer indirect,VkBuffer image_readback) {
        VkClearValue clear{};clear.color.float32[3]=1.f;
        VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        begin.renderPass=render_pass;begin.framebuffer=framebuffer;
        begin.renderArea.extent={width,height};
        begin.clearValueCount=1;begin.pClearValues=&clear;
        vkCmdBeginRenderPass(cmd,&begin,VK_SUBPASS_CONTENTS_INLINE);
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline);
        vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
            layout,0,1,&descriptor,0,nullptr);
        vkCmdDrawIndirect(cmd,indirect,0,1,sizeof(DrawInstancedIndirect));
        vkCmdEndRenderPass(cmd);
        VkImageMemoryBarrier color_barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        color_barrier.srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        color_barrier.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
        color_barrier.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        color_barrier.newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        color_barrier.srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        color_barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        color_barrier.image=image;
        color_barrier.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        color_barrier.subresourceRange.levelCount=1;
        color_barrier.subresourceRange.layerCount=1;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,
            1,&color_barrier);
        VkBufferImageCopy copy{};
        copy.imageSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        copy.imageSubresource.layerCount=1;
        copy.imageExtent={width,height,1};
        vkCmdCopyImageToBuffer(cmd,image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            image_readback,1,&copy);
        VkMemoryBarrier read_barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        read_barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        read_barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_HOST_BIT,0,1,&read_barrier,0,nullptr,0,nullptr);
    }
    void verify(Scope& scope,Buffer const& staging) const {
        void* mapped=nullptr;
        vk(vkMapMemory(scope.device,staging.memory,0,staging.length,0,&mapped),
           "Map VFX draw readback");
        const auto* pixels=static_cast<const unsigned char*>(mapped);
        auto center=(width/2*width+width/2)*4u;
        bool ok=pixels[center]>160&&pixels[center+1]>10&&pixels[center+2]<120;
        vkUnmapMemory(scope.device,staging.memory);
        require(ok,"vkCmdDrawIndirect generated no visible particle pixels");
    }
};

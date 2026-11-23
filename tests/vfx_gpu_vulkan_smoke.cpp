// NorthStar Engine.VFX: real Vulkan compute dispatch and SSBO readback QA.
// This checks a GPU kernel on actual installed Vulkan hardware, not a CPU
// approximation; it does not claim a graphics-provider render-path hookup.
#define VK_NO_PROTOTYPES_NOT_DEFINED 0
#include <vulkan/vulkan.h>
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <string>

namespace {
void require(bool ok,char const* what) {
    if(!ok)throw std::runtime_error(what);
}
void check(VkResult result,char const* name) {
    if(result!=VK_SUCCESS)
        throw std::runtime_error(std::string(name)+": Vulkan error "+std::to_string(result));
}
struct alignas(16) Particle {
    float position_age[4];
    float velocity_drag[4];
    float params[4];
};
static_assert(sizeof(Particle)==48,"GPU particle layout must be std430/48 bytes");
struct Step {float dt;std::uint32_t count;};
static_assert(sizeof(Step)==8);
struct GpuScope {
    VkInstance instance{};
    VkDevice device{};
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    VkDescriptorSetLayout set_layout{};
    VkDescriptorPool descriptor_pool{};
    VkPipelineLayout pipeline_layout{};
    VkShaderModule shader{};
    VkPipeline pipeline{};
    VkCommandPool commands{};
    ~GpuScope() {
        if(device) {
            vkDeviceWaitIdle(device);
            if(commands)vkDestroyCommandPool(device,commands,nullptr);
            if(pipeline)vkDestroyPipeline(device,pipeline,nullptr);
            if(shader)vkDestroyShaderModule(device,shader,nullptr);
            if(pipeline_layout)vkDestroyPipelineLayout(device,pipeline_layout,nullptr);
            if(descriptor_pool)vkDestroyDescriptorPool(device,descriptor_pool,nullptr);
            if(set_layout)vkDestroyDescriptorSetLayout(device,set_layout,nullptr);
            if(buffer)vkDestroyBuffer(device,buffer,nullptr);
            if(memory)vkFreeMemory(device,memory,nullptr);
            vkDestroyDevice(device,nullptr);
        }
        if(instance)vkDestroyInstance(instance,nullptr);
    }
};
std::vector<std::uint32_t> shader_words(char const* path) {
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    require(bool(file),"VFX compute SPIR-V shader not found");
    auto const bytes=file.tellg();
    require(bytes>0&&bytes<131072 && bytes%4==0,"Invalid VFX compute SPIR-V length");
    std::vector<std::uint32_t> data(std::size_t(bytes)/4u,0);
    file.seekg(0);
    file.read(reinterpret_cast<char*>(data.data()),bytes);
    require(bool(file) && data[0]==0x07230203,"Invalid VFX SPIR-V contents");
    return data;
}
}
int main(int argc,char** argv) {
 try {
    require(argc==2,"Expected compiled compute shader path");
    auto const spirv=shader_words(argv[1]);
    GpuScope scope{};
    VkApplicationInfo application{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    application.pApplicationName="NorthStar VFX GPU Compute QA";
    application.apiVersion=VK_API_VERSION_1_0;
    VkInstanceCreateInfo instance_info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    instance_info.pApplicationInfo=&application;
    auto const instance_result=vkCreateInstance(&instance_info,nullptr,&scope.instance);
    if(instance_result==VK_ERROR_INCOMPATIBLE_DRIVER)return 77;
    check(instance_result,"vkCreateInstance");
    std::uint32_t count=0;
    check(vkEnumeratePhysicalDevices(scope.instance,&count,nullptr),
          "vkEnumeratePhysicalDevices(count)");
    if(count==0)return 77;
    std::vector<VkPhysicalDevice> devices(count);
    check(vkEnumeratePhysicalDevices(scope.instance,&count,devices.data()),
          "vkEnumeratePhysicalDevices");
    VkPhysicalDevice physical=VK_NULL_HANDLE;
    std::uint32_t queue_family=0;
    int best=-1;
    std::string name;
    for(auto candidate:devices) {
        VkPhysicalDeviceProperties info{};
        vkGetPhysicalDeviceProperties(candidate,&info);
        std::uint32_t queues=0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate,&queues,nullptr);
        std::vector<VkQueueFamilyProperties> families(queues);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate,&queues,families.data());
        for(std::uint32_t i=0;i<queues;++i) {
            if(!(families[i].queueFlags&VK_QUEUE_COMPUTE_BIT))continue;
            const int rank=info.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU?
                3:info.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU?2:1;
            if(rank>best) {
                best=rank;
                physical=candidate;
                queue_family=i;
                name=info.deviceName;
            }
        }
    }
    if(!physical)return 77;
    float priority=1.f;
    VkDeviceQueueCreateInfo queue_info{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queue_info.queueFamilyIndex=queue_family;
    queue_info.queueCount=1;queue_info.pQueuePriorities=&priority;
    VkDeviceCreateInfo device_info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    device_info.queueCreateInfoCount=1;
    device_info.pQueueCreateInfos=&queue_info;
    check(vkCreateDevice(physical,&device_info,nullptr,&scope.device),
        "vkCreateDevice");
    VkQueue queue{};
    vkGetDeviceQueue(scope.device,queue_family,0,&queue);
    constexpr std::uint32_t particles_count=8192;
    std::vector<Particle> input(particles_count);
    for(std::uint32_t i=0;i<particles_count;++i) {
        auto& p=input[i];
        p.position_age[0]=float(i%10);
        p.position_age[1]=2.f;
        p.position_age[2]=float(i%100)/10.f;
        p.velocity_drag[0]=3.f;
        p.velocity_drag[1]=6.f;
        p.velocity_drag[2]=0.f;
        p.velocity_drag[3]=2.f;
        p.params[0]=(i==1)?0.02f:10.f;
        p.params[1]=9.81f;
        p.params[2]=.03f;
        p.params[3]=1.f;
    }
    VkBufferCreateInfo buffer_info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    buffer_info.size=input.size()*sizeof(Particle);
    buffer_info.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
    check(vkCreateBuffer(scope.device,&buffer_info,nullptr,&scope.buffer),
        "vkCreateBuffer");
    VkMemoryRequirements memory_requirements{};
    vkGetBufferMemoryRequirements(scope.device,scope.buffer,&memory_requirements);
    VkPhysicalDeviceMemoryProperties properties{};
    vkGetPhysicalDeviceMemoryProperties(physical,&properties);
    bool selected=false;
    std::uint32_t type=0;
    for(std::uint32_t i=0;i<properties.memoryTypeCount;++i)
        if((memory_requirements.memoryTypeBits&(1u<<i)) &&
           (properties.memoryTypes[i].propertyFlags &
                (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|
                 VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))==
                (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|
                 VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) {
            selected=true;type=i;break;
        }
    if(!selected)return 77;
    VkMemoryAllocateInfo memory{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    memory.allocationSize=memory_requirements.size;
    memory.memoryTypeIndex=type;
    check(vkAllocateMemory(scope.device,&memory,nullptr,&scope.memory),
          "vkAllocateMemory");
    check(vkBindBufferMemory(scope.device,scope.buffer,scope.memory,0),
          "vkBindBufferMemory");
    void* mapping=nullptr;
    check(vkMapMemory(scope.device,scope.memory,0,buffer_info.size,0,&mapping),
          "vkMapMemory(input)");
    std::memcpy(mapping,input.data(),buffer_info.size);
    vkUnmapMemory(scope.device,scope.memory);

    VkDescriptorSetLayoutBinding binding{};
    binding.binding=0;binding.descriptorCount=1;
    binding.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    binding.stageFlags=VK_SHADER_STAGE_COMPUTE_BIT;
    VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    layout.bindingCount=1;layout.pBindings=&binding;
    check(vkCreateDescriptorSetLayout(scope.device,&layout,nullptr,
         &scope.set_layout),"vkCreateDescriptorSetLayout");
    VkDescriptorPoolSize pool_size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1};
    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.maxSets=1;pool.poolSizeCount=1;pool.pPoolSizes=&pool_size;
    check(vkCreateDescriptorPool(scope.device,&pool,nullptr,
         &scope.descriptor_pool),"vkCreateDescriptorPool");
    VkDescriptorSetAllocateInfo set_info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    set_info.descriptorPool=scope.descriptor_pool;
    set_info.descriptorSetCount=1;
    set_info.pSetLayouts=&scope.set_layout;
    VkDescriptorSet set{};
    check(vkAllocateDescriptorSets(scope.device,&set_info,&set),
          "vkAllocateDescriptorSets");
    VkDescriptorBufferInfo descriptor{scope.buffer,0,buffer_info.size};
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet=set;write.dstBinding=0;write.descriptorCount=1;
    write.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    write.pBufferInfo=&descriptor;
    vkUpdateDescriptorSets(scope.device,1,&write,0,nullptr);

    VkShaderModuleCreateInfo module{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    module.codeSize=spirv.size()*sizeof(std::uint32_t);
    module.pCode=spirv.data();
    check(vkCreateShaderModule(scope.device,&module,nullptr,&scope.shader),
         "vkCreateShaderModule");
    VkPushConstantRange push{};
    push.stageFlags=VK_SHADER_STAGE_COMPUTE_BIT;
    push.size=sizeof(Step);
    VkPipelineLayoutCreateInfo pipeline_layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pipeline_layout.setLayoutCount=1;
    pipeline_layout.pSetLayouts=&scope.set_layout;
    pipeline_layout.pushConstantRangeCount=1;
    pipeline_layout.pPushConstantRanges=&push;
    check(vkCreatePipelineLayout(scope.device,&pipeline_layout,nullptr,
        &scope.pipeline_layout),"vkCreatePipelineLayout");
    VkComputePipelineCreateInfo compute{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    compute.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    compute.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;
    compute.stage.module=scope.shader;
    compute.stage.pName="main";
    compute.layout=scope.pipeline_layout;
    check(vkCreateComputePipelines(scope.device,VK_NULL_HANDLE,1,&compute,nullptr,
        &scope.pipeline),"vkCreateComputePipelines");
    VkCommandPoolCreateInfo cmdpool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cmdpool.queueFamilyIndex=queue_family;
    check(vkCreateCommandPool(scope.device,&cmdpool,nullptr,&scope.commands),
        "vkCreateCommandPool");
    VkCommandBufferAllocateInfo cmdinfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cmdinfo.commandPool=scope.commands;
    cmdinfo.commandBufferCount=1;
    cmdinfo.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    VkCommandBuffer cmd{};
    check(vkAllocateCommandBuffers(scope.device,&cmdinfo,&cmd),
          "vkAllocateCommandBuffers");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(cmd,&begin),"vkBeginCommandBuffer");
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,scope.pipeline);
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,
        scope.pipeline_layout,0,1,&set,0,nullptr);
    constexpr std::uint32_t steps=60;
    constexpr float dt=.01f;
    const Step step{dt,particles_count};
    for(std::uint32_t i=0;i<steps;++i) {
        vkCmdPushConstants(cmd,scope.pipeline_layout,
            VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(step),&step);
        vkCmdDispatch(cmd,(particles_count+63u)/64u,1,1);
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
        barrier.dstAccessMask=i==steps-1?VK_ACCESS_HOST_READ_BIT:
            VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            i==steps-1?VK_PIPELINE_STAGE_HOST_BIT:
                       VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            0,1,&barrier,0,nullptr,0,nullptr);
    }
    check(vkEndCommandBuffer(cmd),"vkEndCommandBuffer");
    VkSubmitInfo submission{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submission.commandBufferCount=1;
    submission.pCommandBuffers=&cmd;
    check(vkQueueSubmit(queue,1,&submission,VK_NULL_HANDLE),
         "vkQueueSubmit");
    check(vkQueueWaitIdle(queue),"vkQueueWaitIdle");
    mapping=nullptr;
    check(vkMapMemory(scope.device,scope.memory,0,buffer_info.size,0,&mapping),
          "vkMapMemory(output)");
    std::vector<Particle> actual(input.size());
    std::memcpy(actual.data(),mapping,buffer_info.size);
    vkUnmapMemory(scope.device,scope.memory);
    float expected_x=input[0].position_age[0];
    float expected_y=input[0].position_age[1];
    float expected_age=0.f;
    float vx=3.f,vy=6.f;
    for(std::uint32_t i=0;i<steps;++i) {
        const float attenuation=std::exp(-2.f*dt);
        const float distance=(1.f-attenuation)/2.f;
        expected_x+=vx*distance;
        expected_y+=vy*distance-.5f*9.81f*dt*dt;
        vx*=attenuation;vy=vy*attenuation-9.81f*dt;
        expected_age+=dt;
    }
    require(std::abs(actual[0].position_age[0]-expected_x)<.006f,
        "GPU X particle integration differs from CPU reference");
    require(std::abs(actual[0].position_age[1]-expected_y)<.006f,
        "GPU Y gravity integration differs from CPU reference");
    require(std::abs(actual[0].position_age[3]-expected_age)<.0002f,
        "GPU age evolution differs");
    require(std::abs(actual[1].position_age[3]-.02f)<.0001f,
        "Expired GPU particle failed to stop evolving");
    require(std::abs(actual[4096].position_age[0]-
         (input[4096].position_age[0]+expected_x))<.006f,
        "GPU global dispatch failed beyond first workgroup");
    std::cout<<"PASS NorthStar GPU particle compute: Vulkan "<<name
             <<", "<<particles_count<<" SSBO entries, "
             <<steps<<" GPU dispatches, age/drag/gravity/expiry\n";
    return 0;
 }catch(std::exception const& e) {
    std::cerr<<"FAIL NorthStar GPU particle compute: "<<e.what()<<"\n";
    return 1;
 }
}

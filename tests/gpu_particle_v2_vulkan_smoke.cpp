// NorthStar GPU VFX2 Vulkan: actual 3-stage compute dispatch and SSBO readback.
#include <vulkan/vulkan.h>
#include "../engine/northstarcpp/modules/render/shared/vfx/gpu_particles.hpp"
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace northstarcpp::render::particles;
namespace {
void require(bool v,const char* why){if(!v)throw std::runtime_error(why);}
void vk(VkResult rc,const char* why){if(rc!=VK_SUCCESS)throw std::runtime_error(why);}
std::vector<std::uint32_t> load(char const* filename){
 std::ifstream f(filename,std::ios::binary|std::ios::ate);
 require(bool(f),"SPIR-V missing");auto n=f.tellg();
 require(n>0&&n<131072&&n%4==0,"SPIR-V length");
 std::vector<std::uint32_t> words(size_t(n)/4u);
 f.seekg(0);f.read(reinterpret_cast<char*>(words.data()),n);
 require(bool(f)&&words[0]==0x07230203u,"SPIR-V magic");
 return words;
}
struct Buffer {VkBuffer value=VK_NULL_HANDLE;VkDeviceMemory memory=VK_NULL_HANDLE;VkDeviceSize length=0;};
struct Scope {
 VkInstance instance=VK_NULL_HANDLE;
 VkDevice device=VK_NULL_HANDLE;
 std::array<Buffer,8> buffers{};
 VkDescriptorSetLayout set_layout=VK_NULL_HANDLE;
 VkDescriptorPool descriptor_pool=VK_NULL_HANDLE;
 VkPipelineLayout pipeline_layout=VK_NULL_HANDLE;
 std::array<VkShaderModule,3> shaders{};
 std::array<VkPipeline,3> pipelines{};
 VkCommandPool pool=VK_NULL_HANDLE;
 ~Scope(){
  if(device) {
   vkDeviceWaitIdle(device);
   if(pool)vkDestroyCommandPool(device,pool,nullptr);
   for(auto p:pipelines)if(p)vkDestroyPipeline(device,p,nullptr);
   for(auto s:shaders)if(s)vkDestroyShaderModule(device,s,nullptr);
   if(pipeline_layout)vkDestroyPipelineLayout(device,pipeline_layout,nullptr);
   if(descriptor_pool)vkDestroyDescriptorPool(device,descriptor_pool,nullptr);
   if(set_layout)vkDestroyDescriptorSetLayout(device,set_layout,nullptr);
   for(auto const& b:buffers){
    if(b.value)vkDestroyBuffer(device,b.value,nullptr);
    if(b.memory)vkFreeMemory(device,b.memory,nullptr);
   }
   vkDestroyDevice(device,nullptr);
  }
  if(instance)vkDestroyInstance(instance,nullptr);
 }
};
Buffer make_buffer(Scope& context,VkPhysicalDevice physical,VkDeviceSize bytes,
                   VkBufferUsageFlags usage){
 Buffer b{};b.length=bytes;
 VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
 info.size=bytes;info.usage=usage;info.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
 vk(vkCreateBuffer(context.device,&info,nullptr,&b.value),"Create SSBO");
 VkMemoryRequirements req{};vkGetBufferMemoryRequirements(context.device,b.value,&req);
 VkPhysicalDeviceMemoryProperties props{};vkGetPhysicalDeviceMemoryProperties(physical,&props);
 unsigned type=props.memoryTypeCount;
 for(unsigned i=0;i<props.memoryTypeCount;++i)if((req.memoryTypeBits&(1u<<i))&&
    (props.memoryTypes[i].propertyFlags&(VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|
      VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))==
      (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)){
   type=i;break;
 }
 require(type<props.memoryTypeCount,"No coherent GPU SSBO memory");
 VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
 alloc.allocationSize=req.size;alloc.memoryTypeIndex=type;
 vk(vkAllocateMemory(context.device,&alloc,nullptr,&b.memory),"Allocate SSBO");
 vk(vkBindBufferMemory(context.device,b.value,b.memory,0),"Bind SSBO");
 return b;
}
void write(Scope& context,Buffer const& b,const void* data,size_t n){
 void* mapped=nullptr;
 vk(vkMapMemory(context.device,b.memory,0,b.length,0,&mapped),"Map SSBO");
 std::memcpy(mapped,data,n);vkUnmapMemory(context.device,b.memory);
}
template<class T>T read(Scope& context,Buffer const& b){
 T result{};void* mapped=nullptr;
 vk(vkMapMemory(context.device,b.memory,0,b.length,0,&mapped),"Read SSBO");
 std::memcpy(&result,mapped,sizeof(T));vkUnmapMemory(context.device,b.memory);
 return result;
}
}
#include "gpu_particle_v2_vulkan_draw.hpp"
int main(int argc,char** argv){
try{
 require(argc==6,"Three compute and two graphics SPIR-V paths required");
 std::array<std::vector<std::uint32_t>,3> words{
     load(argv[1]),load(argv[2]),load(argv[3])};
 Scope context{};
 VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
 app.pApplicationName="NorthStar GPU VFX2";app.apiVersion=VK_API_VERSION_1_1;
 VkInstanceCreateInfo inst{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
 inst.pApplicationInfo=&app;
 auto ir=vkCreateInstance(&inst,nullptr,&context.instance);
 if(ir==VK_ERROR_INCOMPATIBLE_DRIVER)return 77;
 vk(ir,"Create Vulkan instance");
 std::uint32_t count=0;
 vk(vkEnumeratePhysicalDevices(context.instance,&count,nullptr),"Find GPU count");
 if(!count)return 77;
 std::vector<VkPhysicalDevice> devices(count);
 vk(vkEnumeratePhysicalDevices(context.instance,&count,devices.data()),"Enumerate GPU");
 VkPhysicalDevice physical=VK_NULL_HANDLE;std::uint32_t family=0;
 int best=-1;std::string name;
 for(auto device:devices){
  VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(device,&props);
  unsigned n=0;vkGetPhysicalDeviceQueueFamilyProperties(device,&n,nullptr);
  std::vector<VkQueueFamilyProperties> families(n);
  vkGetPhysicalDeviceQueueFamilyProperties(device,&n,families.data());
  for(unsigned i=0;i<n;++i)if((families[i].queueFlags & (VK_QUEUE_COMPUTE_BIT|VK_QUEUE_GRAPHICS_BIT)) ==
         (VK_QUEUE_COMPUTE_BIT|VK_QUEUE_GRAPHICS_BIT)){
   int rank=props.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU?3:
            props.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU?2:1;
   if(rank>best){best=rank;physical=device;family=i;name=props.deviceName;}
  }
 }
 if(!physical)return 77;
 float priority=1.f;
 VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
 q.queueFamilyIndex=family;q.queueCount=1;q.pQueuePriorities=&priority;
 VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
 di.queueCreateInfoCount=1;di.pQueueCreateInfos=&q;
 vk(vkCreateDevice(physical,&di,nullptr,&context.device),"Create Vulkan device");
 VkQueue queue=VK_NULL_HANDLE;vkGetDeviceQueue(context.device,family,0,&queue);
 constexpr unsigned capacity=64;
 GpuParticle particle{};
 particle.position_age={0.f,2.f,0.f,0.f};
 particle.velocity_life={1.f,0.f,0.f,10.f};
 particle.visual={.2f,1.f,0.f,0.f};
 particle.metadata={2u,17u,1u,0u};
 GpuEmitter emitter{};
 emitter.position_rate={1.f,3.f,0.f,20.f};
 emitter.velocity_spread={0.f,1.f,0.f,0.f};
 emitter.lifetime_size={1.f,1.f,.15f,0.f};
 emitter.metadata={2u,123u,99u,2u};
 GpuFrame frame{};frame.time_wind={.1f,0.f,0.f,0.f};
 frame.counts_flags={2u,capacity,1u,0u};
 context.buffers[0]=make_buffer(context,physical,sizeof(frame),
      VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
 context.buffers[1]=make_buffer(context,physical,2*sizeof(particle),
      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
 context.buffers[2]=make_buffer(context,physical,sizeof(emitter),
      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
 context.buffers[3]=make_buffer(context,physical,capacity*sizeof(GpuParticle),
      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
 context.buffers[4]=make_buffer(context,physical,16,
      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
 context.buffers[5]=make_buffer(context,physical,16,
      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
 context.buffers[6]=make_buffer(context,physical,capacity*4,
      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
 context.buffers[7]=make_buffer(context,physical,64u*64u*4u,
      VK_BUFFER_USAGE_TRANSFER_DST_BIT);
 write(context,context.buffers[0],&frame,sizeof(frame));
 GpuParticle initial[2]{particle,particle};
 initial[1].velocity_life[3]=.05f;
 write(context,context.buffers[1],initial,sizeof(initial));
 write(context,context.buffers[2],&emitter,sizeof(emitter));
 std::array<std::uint32_t,4> clear{};
 write(context,context.buffers[4],clear.data(),16);
 const std::array<unsigned,7> bindings{0u,1u,2u,4u,5u,6u,7u};
 std::array<VkDescriptorSetLayoutBinding,7> layout{};
 for(unsigned i=0;i<7;++i){
  layout[i].binding=bindings[i];
  layout[i].descriptorCount=1;
  layout[i].descriptorType=i==0?VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
      VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  layout[i].stageFlags=VK_SHADER_STAGE_COMPUTE_BIT|
      (bindings[i]==4u?VK_SHADER_STAGE_VERTEX_BIT:0u);
 }
 VkDescriptorSetLayoutCreateInfo layout_info{
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
 layout_info.bindingCount=7;layout_info.pBindings=layout.data();
 vk(vkCreateDescriptorSetLayout(context.device,&layout_info,nullptr,
    &context.set_layout),"Set layout");
 VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1},
                               {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,6}};
 VkDescriptorPoolCreateInfo pool_info{
      VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
 pool_info.maxSets=1;pool_info.poolSizeCount=2;pool_info.pPoolSizes=sizes;
 vk(vkCreateDescriptorPool(context.device,&pool_info,nullptr,
    &context.descriptor_pool),"Descriptor pool");
 VkDescriptorSetAllocateInfo set_info{
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
 set_info.descriptorPool=context.descriptor_pool;
 set_info.descriptorSetCount=1;set_info.pSetLayouts=&context.set_layout;
 VkDescriptorSet descriptor=VK_NULL_HANDLE;
 vk(vkAllocateDescriptorSets(context.device,&set_info,&descriptor),"Allocate set");
 std::array<VkDescriptorBufferInfo,7> buffer_info{};
 std::array<VkWriteDescriptorSet,7> writes{};
 for(unsigned i=0;i<7;++i){
  auto const& b=context.buffers[i];
  buffer_info[i]={b.value,0,b.length};
  writes[i]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  writes[i].dstSet=descriptor;
  writes[i].dstBinding=bindings[i];
  writes[i].descriptorCount=1;
  writes[i].descriptorType=layout[i].descriptorType;
  writes[i].pBufferInfo=&buffer_info[i];
 }
 vkUpdateDescriptorSets(context.device,7,writes.data(),0,nullptr);
 VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
 pl.setLayoutCount=1;pl.pSetLayouts=&context.set_layout;
 vk(vkCreatePipelineLayout(context.device,&pl,nullptr,
    &context.pipeline_layout),"Pipeline layout");
 for(unsigned i=0;i<3;++i){
  VkShaderModuleCreateInfo module{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
  module.codeSize=words[i].size()*4u;module.pCode=words[i].data();
  vk(vkCreateShaderModule(context.device,&module,nullptr,
      &context.shaders[i]),"Shader module");
  VkComputePipelineCreateInfo c{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
  c.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
  c.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;
  c.stage.module=context.shaders[i];c.stage.pName="main";
  c.layout=context.pipeline_layout;
  vk(vkCreateComputePipelines(context.device,VK_NULL_HANDLE,1,&c,
      nullptr,&context.pipelines[i]),"GPU particle compute pipeline");
 }
 VulkanParticleIndirectDraw graphics;
 graphics.create(context.device,physical,context.pipeline_layout,argv[4],argv[5]);
 VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
 cp.queueFamilyIndex=family;
 vk(vkCreateCommandPool(context.device,&cp,nullptr,&context.pool),"Command pool");
 VkCommandBufferAllocateInfo allocate{
      VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
 allocate.commandPool=context.pool;
 allocate.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;allocate.commandBufferCount=1;
 VkCommandBuffer cmd=VK_NULL_HANDLE;
 vk(vkAllocateCommandBuffers(context.device,&allocate,&cmd),"Command buffer");
 VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
 begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
 vk(vkBeginCommandBuffer(cmd,&begin),"Begin commands");
 for(unsigned i=0;i<3;++i){
  vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,context.pipelines[i]);
  vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,
     context.pipeline_layout,0,1,&descriptor,0,nullptr);
  vkCmdDispatch(cmd,1u,1u,1u);
  VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
  barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
  barrier.dstAccessMask=i==2?
       (VK_ACCESS_HOST_READ_BIT|VK_ACCESS_INDIRECT_COMMAND_READ_BIT|
        VK_ACCESS_SHADER_READ_BIT):
       (VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT);
  vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
      i==2?(VK_PIPELINE_STAGE_HOST_BIT|
              VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT|
              VK_PIPELINE_STAGE_VERTEX_SHADER_BIT):
           VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
      0,1,&barrier,0,nullptr,0,nullptr);
 }
 graphics.record(cmd,context.pipeline_layout,descriptor,
       context.buffers[5].value,context.buffers[7].value);
 vk(vkEndCommandBuffer(cmd),"End commands");
 VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
 submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;
 vk(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE),"Queue submit");
 vk(vkQueueWaitIdle(queue),"Queue wait");
 graphics.verify(context,context.buffers[7]);
 const auto actual=read<GpuParticle>(context,context.buffers[3]);
 const auto counts=read<std::array<std::uint32_t,4>>(context,context.buffers[4]);
 const auto args=read<DrawInstancedIndirect>(context,context.buffers[5]);
 require(counts[0]==3u&&counts[1]==1u&&counts[2]==0u,
         "GPU compacted counters invalid");
 require(args.vertex_count==6u&&args.instance_count==3u,
         "GPU indirect draw args invalid");
 require(std::abs(actual.position_age[0]-(1.f-std::exp(-.1f)))<.005f,
         "GPU drag integration invalid");
 std::cout<<"PASS GPU VFX2 Vulkan "<<name
          <<" three compute passes / compacted SSBO / indirect draw"<<std::endl;
 return 0;


}catch(std::exception const& e){
 std::cerr<<"FAIL GPU VFX2 Vulkan "<<e.what()<<"\n";return 1;
}
}

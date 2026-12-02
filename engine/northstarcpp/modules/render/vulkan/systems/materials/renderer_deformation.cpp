// Native Vulkan deformation; persistent device-local mesh and reusable world-space VB.
#include "renderer_private.hpp"
#include "material_spirv.hpp"
#include "../shared/materials/material_variants.hpp"
#include "../shared/graph/render_graph_vulkan_sync.hpp"
#include "../shared/materials/character_deformation_source.hpp"
namespace northstarcpp::render::vulkan {
namespace {
namespace deform=northstarcpp::render::deformation;
constexpr unsigned bindings=15;
void checked(VkResult r,char const* action){if(r!=VK_SUCCESS)throw std::runtime_error(std::string(action)+": "+std::to_string(int(r)));}
struct Push {uint32_t phase,vertices,joints,groups,colors,iterations;float offset,stretch;std::array<float,16> world;
 float dt=0,compliance=0,damping=0,follow=0,gravity=0;uint32_t reset=0,member_count=0,cloth_triangles=0;
};
static_assert(sizeof(Push)==128);
void write(VkDevice d,RigidBuffer const& b,void const* data,VkDeviceSize bytes){
 void* p=nullptr;checked(vkMapMemory(d,b.memory,0,bytes,0,&p),"Map resident upload");std::memcpy(p,data,size_t(bytes));vkUnmapMemory(d,b.memory);
}
void barrier(VkCommandBuffer cmd,VkPipelineStageFlags2 src,VkAccessFlags2 sa,VkPipelineStageFlags2 dst,VkAccessFlags2 da){
 VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};b.srcStageMask=src;b.srcAccessMask=sa;b.dstStageMask=dst;b.dstAccessMask=da;
 VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};dep.memoryBarrierCount=1;dep.pMemoryBarriers=&b;vkCmdPipelineBarrier2(cmd,&dep);
}
}
void Renderer::resident_init(){
 if(resident_pipeline_)return;
 VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(physical_,&props);auto const& l=props.limits;
 if(l.maxPerStageDescriptorStorageBuffers<bindings||l.maxDescriptorSetStorageBuffers<bindings||l.maxComputeWorkGroupInvocations<256||l.maxComputeWorkGroupSize[0]<256||l.maxPushConstantsSize<sizeof(Push))throw std::runtime_error("Vulkan resident compute capability unavailable");
 try{
  std::array<VkDescriptorSetLayoutBinding,bindings> rows{};
  for(uint32_t i=0;i<rows.size();++i)rows[i]={i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
  VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};layout.bindingCount=uint32_t(rows.size());layout.pBindings=rows.data();
  checked(vkCreateDescriptorSetLayout(device_,&layout,nullptr,&resident_set_layout_),"Resident set layout");
  VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(Push)};
  VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&resident_set_layout_;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&range;
  checked(vkCreatePipelineLayout(device_,&pl,nullptr,&resident_pipeline_layout_),"Resident pipeline layout");
  VkShaderModuleCreateInfo sh{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sh.codeSize=sizeof(shaders::character_deformation_compute);sh.pCode=shaders::character_deformation_compute;
  checked(vkCreateShaderModule(device_,&sh,nullptr,&resident_shader_),"Resident shader");
  VkComputePipelineCreateInfo ps{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};ps.layout=resident_pipeline_layout_;ps.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};ps.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;ps.stage.module=resident_shader_;ps.stage.pName="main";
  checked(vkCreateComputePipelines(device_,VK_NULL_HANDLE,1,&ps,nullptr,&resident_pipeline_),"Resident pipeline");
  resident_identity_=create_rigid_buffer(64,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  constexpr std::array<float,16> identity{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};write(device_,resident_identity_,identity.data(),64);
 }catch(...){destroy_resident();throw;}
}
void Renderer::destroy_resident_pose(ResidentPose& p)noexcept{
 if(p.pool)vkDestroyDescriptorPool(device_,p.pool,nullptr);
 for(auto* b:{&p.palette,&p.skin,&p.anchors,&p.points,&p.output,&p.previous})destroy_rigid_buffer(*b);p={};
}
void Renderer::destroy_resident_mesh(ResidentMesh& m)noexcept{
 for(auto& b:m.source)destroy_rigid_buffer(b);destroy_rigid_buffer(m.indices);m={};
}
void Renderer::destroy_resident()noexcept{
 if(!device_)return;
 for(auto& [id,p]:resident_poses_)destroy_resident_pose(p);
 for(auto& [id,m]:resident_meshes_)destroy_resident_mesh(m);
 resident_poses_.clear();resident_meshes_.clear();resident_active_.clear();resident_material_sources_.clear();destroy_rigid_buffer(resident_identity_);
 if(resident_pipeline_)vkDestroyPipeline(device_,resident_pipeline_,nullptr);
 if(resident_shader_)vkDestroyShaderModule(device_,resident_shader_,nullptr);
 if(resident_pipeline_layout_)vkDestroyPipelineLayout(device_,resident_pipeline_layout_,nullptr);
 if(resident_set_layout_)vkDestroyDescriptorSetLayout(device_,resident_set_layout_,nullptr);
 resident_pipeline_=VK_NULL_HANDLE;resident_shader_=VK_NULL_HANDLE;resident_pipeline_layout_=VK_NULL_HANDLE;resident_set_layout_=VK_NULL_HANDLE;
}
void Renderer::resident_begin(){
 ++resident_frame_;resident_active_.clear();
 if(!resident_poses_.empty())checked(vkWaitForFences(device_,1,&completed_,VK_TRUE,10'000'000'000ull),"Wait resident poses");
 for(auto i=resident_poses_.begin();i!=resident_poses_.end();)if(resident_frame_-i->second.last>120){destroy_resident_pose(i->second);i=resident_poses_.erase(i);}else ++i;
 for(auto i=resident_meshes_.begin();i!=resident_meshes_.end();)if(resident_frame_-i->second.last>120){
  auto first=i->second.material_first,n=i->second.sections.size();
  resident_material_sources_.erase(resident_material_sources_.begin()+first,resident_material_sources_.begin()+first+n);
  for(auto& [key,m]:resident_meshes_)if(m.material_first>first)m.material_first-=n;
  destroy_resident_mesh(i->second);i=resident_meshes_.erase(i);material_textures_dirty_=true;
 }else ++i;
}
bool Renderer::resident_has(uint64_t key)const{return resident_meshes_.count(key)!=0;}
void Renderer::resident_register(NorthStarDeformMesh const& m){resident_register_impl(m,nullptr);}
void Renderer::resident_register_skin(NorthStarResidentSkinMesh const& skin){
 if(resident_has(skin.mesh_key))return;
 auto validated=deform::prepare_skin(skin);
 std::vector<NorthStarDeformSection> sections;
 auto m=deform::skin_mesh_view(skin,sections);resident_register_impl(m,&skin);
}
void Renderer::resident_register_cloth(NorthStarGpuClothMesh const& c){
 auto const& m=c.topology;
 if(resident_has(m.mesh_key))return;
 auto range=[](float v,float lo,float hi){return std::isfinite(v)&&v>=lo&&v<=hi;};
 if(!c.mobility||!c.materials||!range(c.max_offset,.001f,.05f)||!range(c.compliance,0.f,.01f)||
    !range(c.gravity,0.f,30.f)||!range(c.damping,0.f,1.f)||!range(c.follow,0.f,1.f)||
    c.iterations<1||c.iterations>12||!m.triangle_count||!m.group_count||!m.edge_count)
    throw std::invalid_argument("Invalid GPU cloth settings");
 auto validated=deform::prepare(m);
 for(uint32_t i=0;i<m.edge_count;++i)if(m.edges[i].pad>1)throw std::invalid_argument("Unknown cloth constraint");
 std::vector<uint8_t> visited(m.vertex_count,0);
 for(uint32_t i=0;i<m.group_count;++i){
  if(!range(c.mobility[i],0.f,1.f))throw std::invalid_argument("Invalid cloth mobility");
  auto g=m.groups[i];
  for(uint32_t k=0;k<g.count;++k){
   auto v=m.members[g.start+k];
   if(visited[v]++||m.vertex_group[v]!=i)throw std::invalid_argument("Invalid cloth transfer mapping");
  }
 }
 for(uint32_t i=0;i<m.vertex_count;++i)if((m.vertex_group[i]!=UINT32_MAX)!=bool(visited[i]))throw std::invalid_argument("Incomplete cloth transfer mapping");
 NorthStarResidentSkinMesh skin{m.mesh_key,m.vertices,m.vertex_count,m.joint_count,m.indices,m.index_count,c.materials,m.section_count};
 auto validated_skin=deform::prepare_skin(skin);
 for(uint32_t i=0;i<m.section_count;++i)
  if(c.materials[i].first_index!=m.sections[i].first_index||c.materials[i].index_count!=m.sections[i].index_count)
   throw std::invalid_argument("Cloth section mapping");
 resident_register_impl(m,&skin,&c);
}
void Renderer::resident_register_impl(NorthStarDeformMesh const& m,NorthStarResidentSkinMesh const* skin,NorthStarGpuClothMesh const* cloth){
 if(resident_has(m.mesh_key))return;
 auto prepared=skin&&!cloth?deform::prepare_skin(*skin):deform::prepare(m);resident_init();
 ResidentMesh dst{};dst.vertices=m.vertex_count;dst.joints=m.joint_count;dst.groups=m.group_count;dst.colors=m.color_count;dst.last=resident_frame_;dst.material_first=resident_material_sources_.size();
 if(cloth){
  dst.cloth_triangles=m.triangle_count;dst.cloth_members=m.member_count;dst.cloth_edges=m.edge_count;dst.cloth_iterations=cloth->iterations;
  dst.cloth_offset=cloth->max_offset;dst.cloth_compliance=cloth->compliance;dst.cloth_gravity=cloth->gravity;dst.cloth_damping=cloth->damping;dst.cloth_follow=cloth->follow;
 }
 std::vector<MaterialSource> materials;materials.reserve(m.section_count);
 VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(physical_,&props);
 for(uint32_t i=0;i<m.section_count;++i){
  auto const& sec=m.sections[i];auto const& src=sec.material;MaterialSource d{};
  if(skin){
   auto const& policy=skin->sections[i].material;d.blend_mode=policy.blend_mode;d.alpha_cutoff=policy.alpha_cutoff;
   if(d.blend_mode==1){
    d.variant_prefix=northstarcpp::shaders::material_shader_prefix(nullptr,0,1,d.alpha_cutoff);
    // Compile compatible rigid variants during registration, not the draw.
    material_graph_pipeline(d.variant_prefix,1,false,true);
    if(deferred_enabled_)material_graph_pipeline(d.variant_prefix,1,true,true);
   }else if(d.blend_mode==2){
    d.variant_prefix=northstarcpp::shaders::material_shader_prefix(nullptr,0,2,0.f);
    material_graph_pipeline(d.variant_prefix,2,false,true);
   }
  }
  std::copy_n(src.base_color,4,d.tint.begin());d.roughness=src.roughness;d.metallic=src.metallic;d.unlit=src.unlit;d.shading_model=northstar_material_shading_model(src.reserved);
  for(unsigned k=0;k<5;++k){auto const& t=src.textures[k];if(!t.rgba8&&!t.width&&!t.height&&!t.data_bytes)continue;
   if(!t.rgba8||!t.width||!t.height||t.width>props.limits.maxImageDimension2D||t.height>props.limits.maxImageDimension2D||uint64_t(t.width)*t.height*4!=t.data_bytes)throw std::invalid_argument("Malformed resident Vulkan texture");
   d.widths[k]=t.width;d.heights[k]=t.height;d.textures[k].assign(t.rgba8,t.rgba8+t.data_bytes);}
  materials.push_back(std::move(d));dst.sections.push_back({sec.first_index,sec.index_count});
 }
 resident_material_sources_.reserve(resident_material_sources_.size()+materials.size());
 VkCommandPool pool=VK_NULL_HANDLE;VkFence fence=VK_NULL_HANDLE;std::vector<RigidBuffer> staging;bool submitted=false;
 auto cleanup=[&]{for(auto& b:staging)destroy_rigid_buffer(b);if(fence)vkDestroyFence(device_,fence,nullptr);if(pool)vkDestroyCommandPool(device_,pool,nullptr);};
 try{
  VkCommandPoolCreateInfo pd{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pd.queueFamilyIndex=family_;pd.flags=VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
  checked(vkCreateCommandPool(device_,&pd,nullptr,&pool),"Resident upload pool");
  VkCommandBufferAllocateInfo ad{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ad.commandPool=pool;ad.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ad.commandBufferCount=1;
  VkCommandBuffer cmd=VK_NULL_HANDLE;checked(vkAllocateCommandBuffers(device_,&ad,&cmd),"Resident upload command");
  VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;checked(vkBeginCommandBuffer(cmd,&begin),"Begin resident upload");
  staging.reserve(11);
  auto source=[&](RigidBuffer& gpu,void const* data,VkDeviceSize bytes,VkBufferUsageFlags usage){
   if(!bytes||bytes>props.limits.maxStorageBufferRange)throw std::length_error("Resident storage range");
   gpu=create_rigid_buffer(bytes,usage|VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
   staging.push_back(create_rigid_buffer(bytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT));
   write(device_,staging.back(),data,bytes);VkBufferCopy copy{0,0,bytes};vkCmdCopyBuffer(cmd,staging.back().handle,gpu.handle,1,&copy);
  };
  auto set=[&](unsigned i,void const* data,VkDeviceSize bytes){source(dst.source[i],data,bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);dst.sizes[i]=bytes;};
  set(0,prepared.input.data(),VkDeviceSize(m.vertex_count)*96);if(!skin||cloth){set(1,m.groups,VkDeviceSize(m.group_count)*8);
  if(cloth){
   std::vector<uint32_t> packed(m.members,m.members+m.member_count);packed.resize(size_t(m.member_count)+m.group_count);
   std::memcpy(packed.data()+m.member_count,cloth->mobility,size_t(m.group_count)*4);
   set(2,packed.data(),VkDeviceSize(packed.size())*4);
  }else set(2,m.members,VkDeviceSize(m.member_count)*4);
  set(3,m.edges,VkDeviceSize(m.edge_count)*16);set(4,m.vertex_group,VkDeviceSize(m.vertex_count)*4);set(5,m.adjacency,VkDeviceSize(m.vertex_count)*8);
  set(6,m.faces,VkDeviceSize(m.face_count)*4);set(7,m.triangles,VkDeviceSize(m.triangle_count)*16);set(8,m.colors,VkDeviceSize(m.color_count)*8);}set(9,prepared.uv.data(),VkDeviceSize(m.vertex_count)*8);
  source(dst.indices,m.indices,VkDeviceSize(m.index_count)*4,VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
  barrier(cmd,VK_PIPELINE_STAGE_2_COPY_BIT,VK_ACCESS_2_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT,VK_ACCESS_2_SHADER_STORAGE_READ_BIT|VK_ACCESS_2_INDEX_READ_BIT);
  checked(vkEndCommandBuffer(cmd),"End resident upload");
  VkFenceCreateInfo fd{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};checked(vkCreateFence(device_,&fd,nullptr,&fence),"Resident upload fence");
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;checked(vkQueueSubmit(queue_,1,&submit,fence),"Submit resident upload");submitted=true;
  checked(vkWaitForFences(device_,1,&fence,VK_TRUE,10'000'000'000ull),"Wait resident upload");submitted=false;
  resident_meshes_.emplace(m.mesh_key,std::move(dst));for(auto& b:dst.source)b={};dst.indices={};
  for(auto& d:materials)resident_material_sources_.push_back(std::move(d));
  material_textures_dirty_=true;++resident_stats_.mesh_uploads;resident_stats_.source_upload_bytes+=cloth?deform::source_bytes(m)+uint64_t(m.group_count)*4:skin?uint64_t(m.vertex_count)*104+uint64_t(m.index_count)*4:deform::source_bytes(m);cleanup();
 }catch(...){if(submitted)(void)vkDeviceWaitIdle(device_);cleanup();destroy_resident_mesh(dst);throw;}
}
void Renderer::resident_submit(NorthStarDeformPose const& p){
 auto it=resident_meshes_.find(p.mesh_key);if(it==resident_meshes_.end())throw std::invalid_argument("Unknown Vulkan resident mesh");
 auto& m=it->second;deform::validate_pose(p,m.joints);auto& q=resident_poses_[p.entity_id];
 if(q.mesh_key!=p.mesh_key){
  ResidentPose next{};next.mesh_key=p.mesh_key;next.last=UINT64_MAX;
  try{
   auto gpu=[&](VkDeviceSize bytes,VkBufferUsageFlags flags=0){return create_rigid_buffer(bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|flags,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);};
   const VkDeviceSize palette_bytes=VkDeviceSize(m.joints)*64+(m.cloth_triangles?NORTHSTARCPP_GPU_CLOTH_MAX_CAPSULES*32:0);
   next.palette=create_rigid_buffer(palette_bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
   const VkDeviceSize point_bytes=std::max<VkDeviceSize>(16,(VkDeviceSize(m.groups)*(m.cloth_triangles?3:1)+m.cloth_edges)*16);
   VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(physical_,&props);
   if(point_bytes>props.limits.maxStorageBufferRange)throw std::length_error("GPU cloth state exceeds storage buffer range");
   next.skin=gpu(VkDeviceSize(m.vertices)*32);next.anchors=gpu(std::max<VkDeviceSize>(16,VkDeviceSize(m.groups)*16));next.points=gpu(point_bytes);next.output=gpu(VkDeviceSize(m.vertices)*32,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
   if(std::getenv("NORTHSTARCPP_ENABLE_CHARACTER_HISTORY"))
    next.previous=gpu(VkDeviceSize(m.vertices)*32,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT);

   VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,bindings};VkDescriptorPoolCreateInfo pd{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pd.maxSets=1;pd.poolSizeCount=1;pd.pPoolSizes=&size;
   checked(vkCreateDescriptorPool(device_,&pd,nullptr,&next.pool),"Resident descriptor pool");
   VkDescriptorSetAllocateInfo ad{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};ad.descriptorPool=next.pool;ad.descriptorSetCount=1;ad.pSetLayouts=&resident_set_layout_;
   checked(vkAllocateDescriptorSets(device_,&ad,&next.set),"Resident set");
   std::array<VkDescriptorBufferInfo,bindings> info{};auto put=[&](unsigned i,RigidBuffer const& b,VkDeviceSize n){info[i]={b.handle,0,n};};
   put(0,m.source[0],m.sizes[0]);put(1,next.palette,palette_bytes);put(2,next.skin,VkDeviceSize(m.vertices)*32);
   for(unsigned i=1;i<=7;++i){if(m.groups)put(i+2,m.source[i],m.sizes[i]);else put(i+2,m.source[0],96);}
   put(10,next.anchors,std::max<VkDeviceSize>(16,VkDeviceSize(m.groups)*16));put(11,next.points,point_bytes);if(m.groups)put(12,m.source[8],m.sizes[8]);else put(12,m.source[0],96);put(13,m.source[9],m.sizes[9]);put(14,next.output,VkDeviceSize(m.vertices)*32);
   std::array<VkWriteDescriptorSet,bindings> writes{};
   for(uint32_t i=0;i<bindings;++i){auto& w=writes[i];w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;w.dstSet=next.set;w.dstBinding=i;w.descriptorCount=1;w.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w.pBufferInfo=&info[i];}
   vkUpdateDescriptorSets(device_,bindings,writes.data(),0,nullptr);
  }catch(...){destroy_resident_pose(next);throw;}
  destroy_resident_pose(q);q=next;
 }
 if(q.last==resident_frame_)throw std::invalid_argument("Duplicate Vulkan resident entity");
 q.previous_valid=q.previous.handle&&q.rendered!=UINT64_MAX&&q.rendered+1==resident_frame_;
 if(q.previous_valid){
  std::swap(q.output,q.previous);
  VkDescriptorBufferInfo info{q.output.handle,0,VkDeviceSize(m.vertices)*32};
  VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w.dstSet=q.set;w.dstBinding=14;w.descriptorCount=1;w.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w.pBufferInfo=&info;
  vkUpdateDescriptorSets(device_,1,&w,0,nullptr);
 }

 q.cloth_reset=true;q.cloth_dt=0;q.cloth_capsules=0;
 q.last=m.last=resident_frame_;std::copy_n(p.world,16,q.world.begin());write(device_,q.palette,p.palette,VkDeviceSize(m.joints)*64);
 resident_stats_.palette_upload_bytes+=uint64_t(m.joints)*64;resident_active_.push_back(p.entity_id);
}
void Renderer::resident_submit_cloth(NorthStarGpuClothPose const& p){
 auto const& m=resident_meshes_.at(p.skin.mesh_key);
 if(!m.cloth_triangles||!std::isfinite(p.dt)||p.dt<0)throw std::invalid_argument("Invalid cloth pose");
 auto it=resident_poses_.find(p.skin.entity_id);
 bool reset=p.reset||p.dt<=0||p.dt>1.f/15.f||it==resident_poses_.end();
 if(!reset){
  auto const& q=it->second;
  reset=q.mesh_key!=p.skin.mesh_key||q.rendered==UINT64_MAX||q.rendered+1!=resident_frame_;
  float dx=q.world[12]-p.skin.world[12],dy=q.world[13]-p.skin.world[13],dz=q.world[14]-p.skin.world[14];
  reset=reset||dx*dx+dy*dy+dz*dz>1.f;
 }
 resident_submit(p.skin);auto& q=resident_poses_.at(p.skin.entity_id);
 q.cloth_reset=reset;q.cloth_dt=std::clamp(p.dt,1.f/240.f,1.f/15.f);
}
void Renderer::resident_submit_cloth_contact(NorthStarGpuClothContactPose const& p){
 if(p.capsule_count>NORTHSTARCPP_GPU_CLOTH_MAX_CAPSULES||(p.capsule_count&&!p.capsules))
    throw std::invalid_argument("Invalid GPU cloth capsule count");
 static_assert(sizeof(NorthStarGpuClothCapsule)==32);
 for(uint32_t i=0;i<p.capsule_count;++i){
    auto const& c=p.capsules[i];
    for(float v:c.start)if(!std::isfinite(v)||std::abs(v)>10000.f)throw std::invalid_argument("Invalid capsule start");
    for(float v:c.end)if(!std::isfinite(v)||std::abs(v)>10000.f)throw std::invalid_argument("Invalid capsule end");
    if(!std::isfinite(c.radius)||c.radius<=0||c.radius>1.f||
       !std::isfinite(c.margin)||c.margin<0||c.margin>.04f)
       throw std::invalid_argument("Invalid capsule radius/margin");
 }
 resident_submit_cloth(p.cloth);
 auto& q=resident_poses_.at(p.cloth.skin.entity_id);
 if(p.capsule_count){
   void* ptr=nullptr;checked(vkMapMemory(device_,q.palette.memory,0,VK_WHOLE_SIZE,0,&ptr),"Map cloth capsules");
   std::memcpy(static_cast<char*>(ptr)+VkDeviceSize(p.cloth.skin.joint_count)*64,p.capsules,size_t(p.capsule_count)*32);
   vkUnmapMemory(device_,q.palette.memory);
 }
 q.cloth_capsules=p.capsule_count;
}
void Renderer::record_resident_compute(VkCommandBuffer cmd){
 if(resident_active_.empty())return;
 barrier(cmd,VK_PIPELINE_STAGE_2_HOST_BIT|VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT|VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
  VK_ACCESS_2_HOST_WRITE_BIT|VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT|VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
  VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_SHADER_STORAGE_READ_BIT|VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
 vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,resident_pipeline_);
 const bool staged=!std::getenv("NORTHSTARCPP_QA_LEGACY_CLOTH_SCHEDULE")&&
    std::any_of(resident_active_.begin(),resident_active_.end(),[&](auto id){
        return resident_meshes_.at(resident_poses_.at(id).mesh_key).cloth_triangles!=0;
    });
 auto between=[&]{barrier(cmd,VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,VK_ACCESS_2_SHADER_STORAGE_READ_BIT|VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);};
 auto record=[&](uint64_t id,unsigned stage){
  auto const& p=resident_poses_.at(id);auto const& m=resident_meshes_.at(p.mesh_key);
  if((stage==1||stage==2)&&!m.groups)return;
  vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,resident_pipeline_layout_,0,1,&p.set,0,nullptr);
  Push s{0,m.vertices,m.joints,m.groups,m.colors,24,.025f,1.5f,p.world};
  auto dispatch=[&](unsigned phase,uint32_t groups){s.phase=phase;vkCmdPushConstants(cmd,resident_pipeline_layout_,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(s),&s);vkCmdDispatch(cmd,groups,1,1);++resident_stats_.compute_dispatches;};
  if(m.cloth_triangles){
   s.dt=p.cloth_dt;s.reset=(p.cloth_reset?1u:0u)|(p.cloth_capsules<<1u)|(std::getenv("NORTHSTARCPP_EXPERIMENTAL_VULKAN_CLOTH_SELF_CONTACT")?64u:0u);s.member_count=m.cloth_members;s.cloth_triangles=m.cloth_triangles;
   s.offset=m.cloth_offset;s.compliance=m.cloth_compliance;s.gravity=m.cloth_gravity;s.damping=m.cloth_damping;s.follow=m.cloth_follow;s.iterations=m.cloth_iterations;
  }
  switch(stage){
   case 0:dispatch(0,(m.vertices+255)/256);break;
   case 1:dispatch(m.cloth_triangles?4:1,(m.groups+255)/256);break;
   case 2:dispatch(m.cloth_triangles?5:2,1);break;
   case 3:dispatch(3,(m.vertices+255)/256);break;
  }
 };
 if(staged){
  // Independent entity buffers: issue every job of a phase before the
  // global memory dependency. No dependency exists between actors.
  for(unsigned phase=0;phase<4;++phase){
   for(auto id:resident_active_)record(id,phase);
   if(phase!=3)between();
  }
 }else for(auto id:resident_active_){
  record(id,0);between();
  if(resident_meshes_.at(resident_poses_.at(id).mesh_key).groups){
   record(id,1);between();record(id,2);between();
  }
  record(id,3);
 }
 // Typed buffer subgraph, executed before the existing image pass graph.
 using namespace northstarcpp::render;
 static const auto plan=[] {
  RenderGraph graph;auto v=graph.add_resource("character output",true,ResourceAccess::VertexRead,ResourceKind::Buffer);
  auto c=graph.add_pass({"character deformation",{}, {v},{},{{v,ResourceAccess::StorageWrite}}});
  graph.add_pass({"character geometry consumers",{v},{},{c},{{v,ResourceAccess::VertexRead}}});
  return graph.compile();
 }();
 auto const& edge=plan.passes.at(1).transitions.at(0);
 std::vector<VkBufferMemoryBarrier2> barriers;barriers.reserve(resident_active_.size());
 for(auto id:resident_active_)barriers.push_back(vulkan_sync2_buffer_barrier(edge,resident_poses_.at(id).output.handle));
 VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};dep.bufferMemoryBarrierCount=uint32_t(barriers.size());dep.pBufferMemoryBarriers=barriers.data();vkCmdPipelineBarrier2(cmd,&dep);
}
void Renderer::draw_resident_geometry(VkCommandBuffer cmd,ResidentPose const& p,ResidentMesh const& m,NorthStarDeformRange section){
 VkBuffer buffers[]={p.output.handle,resident_identity_.handle};VkDeviceSize offsets[]={0,0};
 vkCmdBindVertexBuffers(cmd,0,2,buffers,offsets);vkCmdBindIndexBuffer(cmd,m.indices.handle,0,VK_INDEX_TYPE_UINT32);
 vkCmdDrawIndexed(cmd,section.count,1,section.start,0,0);++resident_stats_.indexed_draws;
}
bool Renderer::has_resident_wetness()const{
 for(auto id:resident_active_){
  auto const& m=resident_meshes_.at(resident_poses_.at(id).mesh_key);
  for(size_t i=0;i<m.sections.size();++i)if(resident_material_sources_.at(m.material_first+i).blend_mode==2)return true;
 }
 return false;
}
void Renderer::draw_resident_materials(VkCommandBuffer cmd,bool deferred,NorthStarRenderFrame const& frame,bool wetness){
 if(resident_active_.empty())return;
 vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,deferred?rigid_gbuffer_pipeline_:rigid_material_pipeline_);
 if(csm_enabled_&&!deferred)vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,material_pipeline_layout_,1,1,&csm_descriptor_set_,0,nullptr);
 const FrameProjection projection(frame,extent_.width,extent_.height);RigidMaterialPush push{};
 std::copy(projection.eye.begin(),projection.eye.end(),push.eye);
 push.angles[0]=projection.cy;push.angles[1]=projection.sy;push.angles[2]=projection.cp;push.angles[3]=projection.sp;
 push.projection[0]=projection.factor/projection.aspect;push.projection[1]=projection.factor;push.projection[2]=projection.near_clip;push.projection[3]=projection.far_clip;
 auto start=material_sources_.size()+skinned_sources_.size()+rigid_material_sources_.size();
 auto active=resident_active_;
 if(wetness){
  auto distance=[&](uint64_t id){auto const& w=resident_poses_.at(id).world;
   float x=w[12]-projection.eye[0],y=w[13]-projection.eye[1],z=w[14]-projection.eye[2];return x*x+y*y+z*z;};
  std::stable_sort(active.begin(),active.end(),[&](auto a,auto b){return distance(a)>distance(b);});
 }
 for(auto id:active){
  auto const& p=resident_poses_.at(id);auto const& m=resident_meshes_.at(p.mesh_key);
  for(size_t i=0;i<m.sections.size();++i){
   auto const& src=resident_material_sources_.at(m.material_first+i);
   if((src.blend_mode==2)!=wetness)continue;
   auto pipeline=src.blend_mode!=0?material_graph_pipeline(src.variant_prefix,src.blend_mode,deferred,true):
      (deferred?rigid_gbuffer_pipeline_:rigid_material_pipeline_);
   vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline);
   std::copy(src.tint.begin(),src.tint.end(),push.tint);push.params[0]=src.metallic;push.params[1]=src.roughness;push.params[2]=src.unlit?1.f:0.f;
   unsigned slots=0;for(unsigned k=0;k<5;++k)if(!src.textures[k].empty())slots|=1u<<k;push.params[3]=float(slots|(src.shading_model<<8u));
   auto set=material_sets_.at(start+m.material_first+i);
   vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,material_pipeline_layout_,0,1,&set,0,nullptr);
   vkCmdPushConstants(cmd,material_pipeline_layout_,VK_SHADER_STAGE_VERTEX_BIT,0,sizeof(push),&push);
   draw_resident_geometry(cmd,p,m,m.sections[i]);
  }
 }
}
void Renderer::draw_resident_shadows(VkCommandBuffer cmd){
 if(resident_active_.empty())return;
 vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,csm_rigid_pipeline_);
 for(auto id:resident_active_){auto const& p=resident_poses_.at(id);auto const& m=resident_meshes_.at(p.mesh_key);for(size_t i=0;i<m.sections.size();++i)if(resident_material_sources_.at(m.material_first+i).blend_mode==0)draw_resident_geometry(cmd,p,m,m.sections[i]);}
}
void Renderer::resident_readback(uint64_t entity,NorthStarMaterialVertex* out,uint32_t count,bool previous){
 auto const& q=resident_poses_.at(entity);auto const& m=resident_meshes_.at(q.mesh_key);
 if(q.rendered!=resident_frame_||count!=m.vertices||(previous&&!q.previous_valid))throw std::invalid_argument("No current resident output or incorrect vertex count");
 checked(vkWaitForFences(device_,1,&completed_,VK_TRUE,10'000'000'000ull),"QA wait frame");
 auto source=previous?q.previous.handle:q.output.handle;
 auto const bytes=VkDeviceSize(count)*sizeof(NorthStarMaterialVertex);
 RigidBuffer rb{};VkCommandPool pool=VK_NULL_HANDLE;VkFence fence=VK_NULL_HANDLE;bool submitted=false;
 auto cleanup=[&]{destroy_rigid_buffer(rb);if(fence)vkDestroyFence(device_,fence,nullptr);if(pool)vkDestroyCommandPool(device_,pool,nullptr);};
 try{
  rb=create_rigid_buffer(bytes,VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  VkCommandPoolCreateInfo pd{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pd.queueFamilyIndex=family_;pd.flags=VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;checked(vkCreateCommandPool(device_,&pd,nullptr,&pool),"QA pool");
  VkCommandBufferAllocateInfo ad{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ad.commandPool=pool;ad.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ad.commandBufferCount=1;
  VkCommandBuffer cmd=VK_NULL_HANDLE;checked(vkAllocateCommandBuffers(device_,&ad,&cmd),"QA command");
  VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;checked(vkBeginCommandBuffer(cmd,&begin),"QA begin");
  barrier(cmd,VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT,VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT|VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT,VK_PIPELINE_STAGE_2_COPY_BIT,VK_ACCESS_2_TRANSFER_READ_BIT);
  VkBufferCopy copy{0,0,bytes};vkCmdCopyBuffer(cmd,source,rb.handle,1,&copy);
  barrier(cmd,VK_PIPELINE_STAGE_2_COPY_BIT,VK_ACCESS_2_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_2_HOST_BIT,VK_ACCESS_2_HOST_READ_BIT);
  checked(vkEndCommandBuffer(cmd),"QA end");
  VkFenceCreateInfo fd{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};checked(vkCreateFence(device_,&fd,nullptr,&fence),"QA fence");
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;checked(vkQueueSubmit(queue_,1,&submit,fence),"QA submit");submitted=true;
  checked(vkWaitForFences(device_,1,&fence,VK_TRUE,10'000'000'000ull),"QA wait");submitted=false;
  void* data=nullptr;checked(vkMapMemory(device_,rb.memory,0,bytes,0,&data),"QA map");std::memcpy(out,data,size_t(bytes));vkUnmapMemory(device_,rb.memory);cleanup();
 }catch(...){if(submitted)(void)vkDeviceWaitIdle(device_);cleanup();throw;}
}

}

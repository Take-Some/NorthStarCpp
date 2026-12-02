// Indexed rigid geometry uses device-local storage and a per-instance matrix stream.
#include "renderer_private.hpp"
#include "renderer_material_submission.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <stdexcept>
#include <tuple>

namespace northstarcpp::render::vulkan {
namespace {
constexpr std::uint64_t geometry_budget=1024ull*1024*1024;
constexpr std::uint32_t max_instances=1'000'000;

void check_rigid(VkResult result,const char* operation) {
    if(result!=VK_SUCCESS)
        throw std::runtime_error(std::string(operation)+" VkResult="+std::to_string(result));
}

struct RigidMaterialKey {
    std::array<std::uint32_t,8> constants{};
    std::array<std::tuple<std::uintptr_t,std::uint32_t,std::uint32_t,std::uint32_t>,5> textures{};
    bool operator<(const RigidMaterialKey& other) const {
        return std::tie(constants,textures)<std::tie(other.constants,other.textures);
    }
};
std::uint32_t float_bits(float value) noexcept {
    std::uint32_t bits;
    static_assert(sizeof(bits)==sizeof(value));
    std::memcpy(&bits,&value,sizeof(bits));
    return bits;
}
RigidMaterialKey material_key(const NorthStarMaterialBatch& material) {
    RigidMaterialKey key;
    for(std::size_t i=0;i<4;++i)
        key.constants[i]=float_bits(material.base_color[i]);
    key.constants[4]=float_bits(material.metallic);
    key.constants[5]=float_bits(material.roughness);
    key.constants[6]=material.unlit;
    key.constants[7]=material.reserved;
    for(std::size_t i=0;i<key.textures.size();++i) {
        const auto& image=material.textures[i];
        key.textures[i]={reinterpret_cast<std::uintptr_t>(image.rgba8),
            image.width,image.height,image.data_bytes};
    }
    return key;
}
} // namespace

RigidBuffer Renderer::create_rigid_buffer(VkDeviceSize bytes,VkBufferUsageFlags usage,
                                          VkMemoryPropertyFlags memory) {
    RigidBuffer result;
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size=bytes;
    info.usage=usage;
    info.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
    check_rigid(vkCreateBuffer(device_,&info,nullptr,&result.handle),"vkCreateBuffer(rigid)");
    try {
        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device_,result.handle,&requirements);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.allocationSize=requirements.size;
        allocation.memoryTypeIndex=find_memory_type(requirements.memoryTypeBits,memory);
        check_rigid(vkAllocateMemory(device_,&allocation,nullptr,&result.memory),
            "vkAllocateMemory(rigid)");
        check_rigid(vkBindBufferMemory(device_,result.handle,result.memory,0),
            "vkBindBufferMemory(rigid)");
    } catch(...) {
        destroy_rigid_buffer(result);
        throw;
    }
    return result;
}

void Renderer::destroy_rigid_buffer(RigidBuffer& buffer) noexcept {
    if(buffer.handle)vkDestroyBuffer(device_,buffer.handle,nullptr);
    if(buffer.memory)vkFreeMemory(device_,buffer.memory,nullptr);
    buffer={};
}

void Renderer::upload_rigid_mesh(const NorthStarRigidMesh& source) {
    if(!source.key || !source.vertices || !source.indices || !source.vertex_count ||
       !source.index_count || source.index_count%3 ||
       source.vertex_count>NORTHSTARCPP_RIGID_MAX_MESH_VERTICES ||
       source.index_count>NORTHSTARCPP_RIGID_MAX_MESH_INDICES)
        throw std::invalid_argument("Invalid Vulkan rigid mesh");
    if(rigid_meshes_.find(source.key)!=rigid_meshes_.end())return;
    for(std::uint32_t i=0;i<source.index_count;++i)
        if(source.indices[i]>=source.vertex_count)
            throw std::invalid_argument("Vulkan rigid mesh index out of bounds");

    RigidMeshGpu mesh;
    mesh.vertex_bytes=VkDeviceSize(source.vertex_count)*sizeof(NorthStarMaterialVertex);
    mesh.index_count=source.index_count;
    for(std::uint32_t i=0;i<source.vertex_count;++i) {
        const auto& v=source.vertices[i];
        if(!std::isfinite(v.x)||!std::isfinite(v.y)||!std::isfinite(v.z))
            throw std::invalid_argument("Nonfinite Vulkan rigid mesh position");
        mesh.origin_radius=std::max(mesh.origin_radius,std::hypot(v.x,v.y,v.z));
    }
    const auto index_bytes=VkDeviceSize(source.index_count)*sizeof(std::uint32_t);
    const auto bytes=mesh.vertex_bytes+index_bytes;
    if(bytes>geometry_budget-rigid_geometry_bytes_)
        throw std::length_error("Vulkan rigid mesh residency budget exceeded");

    try {
        mesh.geometry=create_rigid_buffer(bytes,VK_BUFFER_USAGE_TRANSFER_DST_BIT |
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        mesh.staging=create_rigid_buffer(bytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        void* mapped=nullptr;
        check_rigid(vkMapMemory(device_,mesh.staging.memory,0,bytes,0,&mapped),
            "vkMapMemory(rigid upload)");
        std::memcpy(mapped,source.vertices,mesh.vertex_bytes);
        std::memcpy(static_cast<std::byte*>(mapped)+mesh.vertex_bytes,source.indices,index_bytes);
        vkUnmapMemory(device_,mesh.staging.memory);
        rigid_uploads_pending_.push_back(source.key);
        try {
            rigid_meshes_.emplace(source.key,mesh);
        } catch(...) {
            rigid_uploads_pending_.pop_back();
            throw;
        }
        rigid_geometry_bytes_+=bytes;
        rigid_uploaded_bytes_+=bytes;
    } catch(...) {
        destroy_rigid_buffer(mesh.staging);
        destroy_rigid_buffer(mesh.geometry);
        throw;
    }
}

void Renderer::record_rigid_uploads(VkCommandBuffer cmd) {
    if(rigid_uploads_pending_.empty())return;
    for(const auto key:rigid_uploads_pending_) {
        const auto& mesh=rigid_meshes_.at(key);
        VkBufferCopy copy{0,0,mesh.vertex_bytes+VkDeviceSize(mesh.index_count)*sizeof(std::uint32_t)};
        vkCmdCopyBuffer(cmd,mesh.staging.handle,mesh.geometry.handle,1,&copy);
    }
    VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    barrier.srcStageMask=VK_PIPELINE_STAGE_2_COPY_BIT;
    barrier.srcAccessMask=VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.dstStageMask=VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT;
    barrier.dstAccessMask=VK_ACCESS_2_INDEX_READ_BIT | VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT;
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.memoryBarrierCount=1;
    dependency.pMemoryBarriers=&barrier;
    vkCmdPipelineBarrier2(cmd,&dependency);
}

void Renderer::collect_rigid_uploads() noexcept {
    for(const auto key:rigid_uploads_in_flight_) {
        const auto it=rigid_meshes_.find(key);
        if(it!=rigid_meshes_.end())destroy_rigid_buffer(it->second.staging);
    }
    rigid_uploads_in_flight_.clear();
}

void Renderer::release_rigid_meshes(const std::uint64_t* keys,std::uint32_t count) {
    if(count&&!keys)throw std::invalid_argument("Missing Vulkan rigid mesh keys");
    if(!count)return;
    std::vector<std::uint64_t> release(keys,keys+count);
    std::sort(release.begin(),release.end());
    for(const auto& draw:rigid_draws_)
        if(std::binary_search(release.begin(),release.end(),draw.mesh_key))
            throw std::invalid_argument("Cannot release an active Vulkan rigid mesh");
    check_rigid(vkWaitForFences(device_,1,&completed_,VK_TRUE,10'000'000'000ull),
        "vkWaitForFences(rigid release)");
    collect_rigid_uploads();
    rigid_uploads_pending_.erase(std::remove_if(rigid_uploads_pending_.begin(),
        rigid_uploads_pending_.end(),[&](auto key) {
            return std::binary_search(release.begin(),release.end(),key);
        }),rigid_uploads_pending_.end());
    for(const auto key:release) {
        auto found=rigid_meshes_.find(key);
        if(found==rigid_meshes_.end())continue;
        auto& mesh=found->second;
        rigid_geometry_bytes_-=mesh.vertex_bytes+VkDeviceSize(mesh.index_count)*sizeof(std::uint32_t);
        destroy_rigid_buffer(mesh.staging);
        destroy_rigid_buffer(mesh.geometry);
        rigid_meshes_.erase(found);
    }
}

void Renderer::clear_rigid_meshes() {
    check_rigid(vkWaitForFences(device_,1,&completed_,VK_TRUE,10'000'000'000ull),
        "vkWaitForFences(rigid clear)");
    destroy_rigid_meshes();
}

void Renderer::destroy_rigid_meshes() noexcept {
    for(auto& [key,mesh]:rigid_meshes_) {
        destroy_rigid_buffer(mesh.staging);
        destroy_rigid_buffer(mesh.geometry);
    }
    rigid_meshes_.clear();
    rigid_uploads_pending_.clear();
    rigid_uploads_in_flight_.clear();
    rigid_draws_.clear();
    rigid_transforms_.clear();
    foliage_motion_.clear();foliage_contact_.reset();foliage_frame_pending_=false;
    rigid_geometry_bytes_=rigid_drawn_indices_=0;
    destroy_rigid_buffer(rigid_transform_buffer_);
    rigid_transform_capacity_=0;
    if(!rigid_material_sources_.empty()) {
        rigid_material_sources_.clear();
        material_textures_dirty_=true;
    }
}

void Renderer::set_foliage_frame(const NorthStarFoliageFrame& frame,
    const NorthStarRigidFoliageMotion* items,std::uint32_t count) {
    if(count>max_instances || (count&&!items) || frame.contact_enabled>1u ||
       !std::isfinite(frame.simulation_seconds) || frame.simulation_seconds<0.f ||
       !std::isfinite(frame.delta_seconds) || frame.delta_seconds<0.f ||
       !std::all_of(std::begin(frame.foot),std::end(frame.foot),[](float x){return std::isfinite(x);}))
        throw std::invalid_argument("Invalid Vulkan foliage frame");
    for(std::uint32_t i=0;i<count;++i) {
        const auto& motion=items[i];
        const auto finite=[](float x){return std::isfinite(x);};
        if(!motion.mesh_key || motion.reserved ||
           !std::all_of(std::begin(motion.bend_anchor),std::end(motion.bend_anchor),finite) ||
           !std::all_of(std::begin(motion.gradient_height),std::end(motion.gradient_height),finite) ||
           !std::all_of(std::begin(motion.response),std::end(motion.response),finite) ||
           motion.gradient_height[3]<0.f || motion.response[0]<0.f ||
           motion.response[1]<0.f || motion.response[1]>1.f ||
           motion.response[2]<0.f || motion.response[2]>1.f ||
           motion.response[3]<0.f || motion.response[3]>1.f)
            throw std::invalid_argument("Invalid Vulkan foliage motion");
    }
    if(count)foliage_motion_.assign(items,items+count);else foliage_motion_.clear();
    foliage_contact_.update(frame);
    foliage_frame_pending_=true;
    static const bool trace=std::getenv("NORTHSTARCPP_QA_FOLIAGE")!=nullptr;
    if(trace) {
        static unsigned serial=0;
        if((serial++%10u)==0u) {
            unsigned wind=0,contact=0;float max_bend=0.f;
            for(const auto& item:foliage_motion_) {
                wind+=item.gradient_height[3]>0.f;contact+=item.response[1]>.5f;
                max_bend=std::max(max_bend,std::hypot(item.bend_anchor[0],item.bend_anchor[1],item.bend_anchor[2]));
            }
            std::fprintf(stderr,"[QA] [foliage.motion] pawn=%llu foot=%.5f,%.5f,%.5f wind=%u interactive=%u max_bend=%.6f trail=%.0f seconds=%.6f\n",
                static_cast<unsigned long long>(frame.pawn_entity_id),frame.foot[0],frame.foot[1],frame.foot[2],
                wind,contact,max_bend,foliage_contact_.uniform().frame[3],frame.simulation_seconds);
        }
    }
}

void Renderer::set_rigid_instances(const NorthStarRigidInstance* items,std::uint32_t count) {
    if(count>max_instances || (count&&!items))
        throw std::invalid_argument("Invalid Vulkan rigid instance count");
    if(foliage_frame_pending_ && foliage_motion_.size()!=count)
        throw std::invalid_argument("Vulkan foliage/rigid stream length mismatch");
    if(!count && rigid_draws_.empty()) {foliage_frame_pending_=false;return;}
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physical_,&properties);
    std::vector<MaterialSource> materials;
    std::map<RigidMaterialKey,std::uint32_t> material_ids;
    using DrawKey=std::tuple<std::uint64_t,std::uint32_t,std::uint32_t,std::uint32_t>;
    std::map<DrawKey,std::uint32_t> group_ids;
    std::vector<RigidDraw> draws;
    std::vector<std::uint32_t> instance_groups;
    instance_groups.reserve(count);
    bool textures_same=true;
    MaterialTextureComparisons texture_comparisons(next_material_texture_content_id_,
        material_texture_comparison_stats(MaterialTextureSubmission::rigid));
    std::uint64_t drawn_indices=0;

    for(std::uint32_t i=0;i<count;++i) {
        const auto& item=items[i];
        if(foliage_frame_pending_) {
            const auto& motion=foliage_motion_[i];
            if(motion.mesh_key!=item.mesh_key || motion.entity_id!=item.entity_id ||
               motion.first_index!=item.first_index)
                throw std::invalid_argument("Vulkan foliage/rigid identity mismatch");
        }
        const auto mesh=rigid_meshes_.find(item.mesh_key);
        if(mesh==rigid_meshes_.end() || !item.index_count || item.index_count%3 ||
           item.first_index%3 || item.first_index>mesh->second.index_count ||
           item.index_count>mesh->second.index_count-item.first_index)
            throw std::invalid_argument("Unknown Vulkan rigid mesh or section");
        if(!std::all_of(std::begin(item.world),std::end(item.world),
                       [](float value){return std::isfinite(value);}))
            throw std::invalid_argument("Nonfinite Vulkan rigid instance matrix");
        const auto& input=item.material;
        auto [material,added]=material_ids.try_emplace(material_key(input),
            static_cast<std::uint32_t>(materials.size()));
        if(added) {
            MaterialSource next;
            const auto* previous=material->second<rigid_material_sources_.size()?
                &rigid_material_sources_[material->second]:nullptr;
            std::copy_n(input.base_color,4,next.tint.begin());
            next.metallic=input.metallic;
            next.roughness=input.roughness;
            next.unlit=input.unlit;
            next.rigid_interactive_grass=false;
            if((input.reserved&0xffff0000u)==NORTHSTARCPP_RIGID_MATERIAL_TAG) {
                next.blend_mode=(input.reserved&NORTHSTARCPP_RIGID_MATERIAL_ALPHA_MASK)?1u:0u;
                next.alpha_cutoff=float((input.reserved>>NORTHSTARCPP_RIGID_MATERIAL_ALPHA_SHIFT)&255u)/255.f;
                next.rigid_foliage_wind=(input.reserved&NORTHSTARCPP_RIGID_MATERIAL_FOLIAGE_WIND)!=0;
                next.rigid_interactive_grass=(input.reserved&NORTHSTARCPP_RIGID_MATERIAL_INTERACTIVE_GRASS)!=0;
            } else {
                next.blend_mode=0;
                next.alpha_cutoff=.5f;
                next.rigid_foliage_wind=false;
            }
            if(!std::all_of(next.tint.begin(),next.tint.end(),
                            [](float value){return std::isfinite(value);}) ||
               !(next.metallic>=0.f && next.metallic<=1.f) ||
               !(next.roughness>=0.f && next.roughness<=1.f) || next.unlit>1)
                throw std::invalid_argument("Invalid Vulkan rigid PBR constants");
            for(unsigned slot=0;slot<next.textures.size();++slot) {
                const auto& image=input.textures[slot];
                if(image.rgba8?
                    (!image.width || !image.height ||
                     image.width>properties.limits.maxImageDimension2D ||
                     image.height>properties.limits.maxImageDimension2D ||
                     std::uint64_t(image.width)*image.height*4!=image.data_bytes):
                    (image.width || image.height || image.data_bytes))
                    throw std::invalid_argument("Malformed Vulkan rigid material texture");
                textures_same &= stage_material_texture(next,previous,slot,image,&texture_comparisons);
            }
            materials.push_back(std::move(next));
        }
        const DrawKey key{item.mesh_key,material->second,item.first_index,item.index_count};
        auto [group,first]=group_ids.try_emplace(key,static_cast<std::uint32_t>(draws.size()));
        if(first)
            draws.push_back({item.mesh_key,material->second,item.first_index,item.index_count});
        ++draws[group->second].instance_count;
        instance_groups.push_back(group->second);
        drawn_indices+=item.index_count;
    }

    std::vector<std::array<float,28>> transforms(count);
    std::vector<std::uint32_t> cursors;
    cursors.reserve(draws.size());
    std::uint32_t first=0;
    for(auto& draw:draws) {
        draw.first_instance=first;
        cursors.push_back(first);
        first+=draw.instance_count;
    }
    for(std::uint32_t i=0;i<count;++i) {
        auto& transform=transforms[cursors[instance_groups[i]]++];
        std::copy_n(items[i].world,16,transform.begin());
        if(foliage_frame_pending_) {
            const auto& motion=foliage_motion_[i];
            std::copy_n(motion.bend_anchor,4,transform.begin()+16);
            std::copy_n(motion.gradient_height,4,transform.begin()+20);
            std::copy_n(motion.response,4,transform.begin()+24);
            if(transform[25]>.5f) {
                // The Frobenius norm is conservative even for a sheared basis.
                float squared=0.f;
                for(unsigned row=0;row<3;++row)for(unsigned col=0;col<3;++col)
                    squared+=items[i].world[row*4+col]*items[i].world[row*4+col];
                const float inverse_height=std::hypot(motion.gradient_height[0],motion.gradient_height[1],motion.gradient_height[2]);
                const float extent=rigid_meshes_.at(items[i].mesh_key).origin_radius*std::sqrt(squared)+
                    (inverse_height>1.e-8f?1.f/inverse_height:0.f);
                if(!foliage_contact_.intersects_xz(items[i].world[12],items[i].world[14],extent))
                    transform[25]=0.f;
            }
        }
    }
    foliage_frame_pending_=false;
    if(materials.size()!=rigid_material_sources_.size() || !textures_same)
        material_textures_dirty_=true;
    for(std::size_t i=0;i<std::min(materials.size(),rigid_material_sources_.size());++i)
        adopt_retained_textures(materials[i],rigid_material_sources_[i]);
    rigid_material_sources_.swap(materials);
    texture_comparisons.commit();
    rigid_transforms_.swap(transforms);
    rigid_draws_.swap(draws);
    rigid_drawn_indices_=drawn_indices;
    if(const char* qa=std::getenv("NORTHSTARCPP_QA_RENDER_BREAKDOWN");
       qa && qa[0]=='1') {
        static std::uint32_t sample=0;
        if((sample++%120u)==0u) {
            std::uint32_t masked=0,foliage=0;
            for(std::uint32_t i=0;i<count;++i) {
                const auto tag=items[i].material.reserved;
                if((tag&0xffff0000u)==NORTHSTARCPP_RIGID_MATERIAL_TAG) {
                    masked+=(tag&NORTHSTARCPP_RIGID_MATERIAL_ALPHA_MASK)!=0;
                    foliage+=(tag&NORTHSTARCPP_RIGID_MATERIAL_FOLIAGE_WIND)!=0;
                }
            }
            std::fprintf(stderr,
                "[INFO] [render.rigid] instances=%u groups=%zu instanced=%u "
                "resident_meshes=%zu masked=%u foliage_wind=%u drawn_indices=%u\\n",
                count,rigid_draws_.size(),
                count>rigid_draws_.size()?count-static_cast<std::uint32_t>(rigid_draws_.size()):0u,
                rigid_meshes_.size(),masked,foliage,rigid_drawn_indices_);
        }
    }
}

void Renderer::upload_rigid_transforms() {
    if(rigid_transforms_.empty())return;
    const auto bytes=VkDeviceSize(rigid_transforms_.size())*sizeof(rigid_transforms_.front());
    if(bytes>rigid_transform_capacity_) {
        const auto capacity=std::max(bytes,rigid_transform_capacity_*2);
        auto next=create_rigid_buffer(capacity,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        destroy_rigid_buffer(rigid_transform_buffer_);
        rigid_transform_buffer_=next;
        rigid_transform_capacity_=capacity;
    }
    void* mapped=nullptr;
    check_rigid(vkMapMemory(device_,rigid_transform_buffer_.memory,0,bytes,0,&mapped),
        "vkMapMemory(rigid transforms)");
    std::memcpy(mapped,rigid_transforms_.data(),bytes);
    vkUnmapMemory(device_,rigid_transform_buffer_.memory);
}

void Renderer::draw_rigid_geometry(VkCommandBuffer cmd,const RigidDraw& draw) {
    const auto& mesh=rigid_meshes_.at(draw.mesh_key);
    const VkBuffer buffers[]{mesh.geometry.handle,rigid_transform_buffer_.handle};
    const VkDeviceSize offsets[]{0,0};
    vkCmdBindVertexBuffers(cmd,0,2,buffers,offsets);
    vkCmdBindIndexBuffer(cmd,mesh.geometry.handle,mesh.vertex_bytes,VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(cmd,draw.index_count,draw.instance_count,draw.first_index,0,draw.first_instance);
}

void Renderer::draw_rigid_materials(VkCommandBuffer cmd,bool deferred,
                                    const NorthStarRenderFrame& frame) {
    if(rigid_draws_.empty())return;
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
        deferred?rigid_gbuffer_pipeline_:rigid_material_pipeline_);
    const FrameProjection projection(frame,extent_.width,extent_.height);
    RigidMaterialPush push;
    std::copy(projection.eye.begin(),projection.eye.end(),push.eye);
    push.angles[0]=projection.cy;
    push.angles[1]=projection.sy;
    push.angles[2]=projection.cp;
    push.angles[3]=projection.sp;
    push.projection[0]=projection.factor/projection.aspect;
    push.projection[1]=projection.factor;
    push.projection[2]=projection.near_clip;
    push.projection[3]=projection.far_clip;

    const auto descriptor_start=material_sources_.size()+skinned_sources_.size();
    auto current_material=UINT32_MAX;
    for(const auto& draw:rigid_draws_) {
        if(draw.material_index!=current_material) {
            current_material=draw.material_index;
            const auto& material=rigid_material_sources_[current_material];
            std::copy(material.tint.begin(),material.tint.end(),push.tint);
            push.params[0]=material.metallic;
            push.params[1]=material.roughness;
            push.params[2]=material.unlit?1.f:0.f;
            unsigned slots=0;
            for(unsigned slot=0;slot<material.textures.size();++slot)
                if(!material.textures[slot].empty())slots|=1u<<slot;
            const auto cutoff=static_cast<std::uint32_t>(
                std::lround(std::clamp(material.alpha_cutoff,0.f,1.f)*255.f));
            const auto flags=slots |
                (material.blend_mode==1?1u<<5u:0u) |
                (cutoff<<6u) |
                (material.rigid_foliage_wind?1u<<17u:0u) |
                (material.rigid_interactive_grass?1u<<18u:0u);
            push.params[3]=static_cast<float>(flags);
            const auto set=material_sets_.at(descriptor_start+current_material);
            vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,
                material_pipeline_layout_,0,1,&set,0,nullptr);
            vkCmdPushConstants(cmd,material_pipeline_layout_,VK_SHADER_STAGE_VERTEX_BIT,
                0,sizeof(push),&push);
        }
        draw_rigid_geometry(cmd,draw);
    }
}

void Renderer::rigid_stats(NorthStarRigidInstanceStats& stats) const noexcept {
    stats={};
    stats.struct_size=sizeof(stats);
    stats.active_draws=static_cast<std::uint32_t>(rigid_draws_.size());
    stats.resident_meshes=static_cast<std::uint32_t>(rigid_meshes_.size());
    stats.resident_geometry_bytes=rigid_geometry_bytes_;
    stats.lifetime_geometry_uploaded_bytes=rigid_uploaded_bytes_;
    stats.last_transform_bytes=rigid_transforms_.size()*sizeof(std::array<float,16>);
    stats.last_material_constant_bytes=rigid_material_sources_.size()*sizeof(RigidMaterialPush);
    stats.last_drawn_indices=rigid_drawn_indices_;
}
} // namespace northstarcpp::render::vulkan

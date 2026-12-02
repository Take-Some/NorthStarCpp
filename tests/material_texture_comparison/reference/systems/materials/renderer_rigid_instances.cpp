// Frozen v1 reference excerpt for the differential CPU test; not production code.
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
                textures_same &= stage_material_texture(next,previous,slot,image);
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

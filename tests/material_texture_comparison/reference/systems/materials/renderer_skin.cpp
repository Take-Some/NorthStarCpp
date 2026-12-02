// Frozen v1 reference excerpt for the differential CPU test; not production code.
void Renderer::set_skinned_material_batches(
    const NorthStarSkinnedMaterialBatch* batches,std::uint32_t count)
{
    if(count>NORTHSTARCPP_RENDER_MATERIAL_MAX_BATCHES || (count&&!batches))
        throw std::invalid_argument("Vulkan GPU skin batch count/pointer invalid");
    std::vector<SkinSource> next;
    frame_memory::reserve(next,count);
    std::uint32_t total_vertices=0;
    std::uint64_t total_textures=0;
    VkDeviceSize palette_floats=0;
    bool textures_same=count==skinned_sources_.size();
    bool geometry_same=count==skinned_sources_.size();
    for(std::uint32_t i=0;i<count;++i) {
        const auto& input=batches[i];
        const auto& policy=input.material;
        const auto& material=policy.material;
        if(policy.graph_hlsl_bytes || policy.blend_mode!=0 ||
           !std::isfinite(policy.opacity) || policy.opacity!=1.f)
            throw std::invalid_argument(
                "Vulkan native GPU skin v1 requires opaque, default PBR");
        if(!input.vertices || !input.palette || !input.vertex_count ||
           input.vertex_count%3 || input.joint_count==0 ||
           input.joint_count>NORTHSTARCPP_SKIN_MAX_JOINTS ||
           input.vertex_count>max_skin_vertices-total_vertices)
            throw std::invalid_argument("Vulkan native GPU skin topology invalid");
        SkinSource source;
        auto const* previous=i<skinned_sources_.size()?&skinned_sources_[i]:nullptr;
        frame_memory::assign(source.palette,input.palette,
            input.palette+std::size_t(input.joint_count)*16u,
            &NorthStarFrameMemoryCounters::palette_copy_bytes);
        for(float f:source.palette)
            if(!std::isfinite(f)||std::abs(f)>1e6f)
                throw std::invalid_argument("Invalid GPU bone palette");
        if(!previous || previous->palette.size()!=source.palette.size() ||
           !matches_geometry(previous->vertices,input.vertices,input.vertex_count)) {
            geometry_same=false;
            for(std::uint32_t index=0;index<input.vertex_count;++index) {
                auto const& vertex=input.vertices[index];
                for(float value:{vertex.x,vertex.y,vertex.z,
                                 vertex.nx,vertex.ny,vertex.nz,vertex.u,vertex.v})
                    if(!std::isfinite(value)||std::abs(value)>1e6f)
                        throw std::invalid_argument("Invalid native skin vertex");
                float weights=0.f;
                for(unsigned influence=0;influence<8;++influence) {
                    auto w=vertex.weights[influence];
                    if(!std::isfinite(w)||w<0.f||w>1.f ||
                       (w>0.f&&vertex.joints[influence]>=input.joint_count))
                        throw std::invalid_argument("Invalid GPU bone influence");
                    weights+=w;
                }
                if(std::abs(weights-1.f)>.01f)
                    throw std::invalid_argument("GPU skin weights must sum to one");
            }
            frame_memory::assign(source.vertices,input.vertices,input.vertices+input.vertex_count,
                &NorthStarFrameMemoryCounters::geometry_copy_bytes);
        }
        auto& output=source.material;
        auto const* previous_material=previous?&previous->material:nullptr;
        output.roughness=material.roughness;
        output.metallic=material.metallic;
        output.unlit=material.unlit;output.shading_model=northstar_material_shading_model(material.reserved);
        if(!std::isfinite(output.roughness)||output.roughness<0.f||
           output.roughness>1.f||!std::isfinite(output.metallic)||
           output.metallic<0.f||output.metallic>1.f||output.unlit>1)
            throw std::invalid_argument("Invalid GPU skin PBR parameters");
        for(unsigned k=0;k<4;++k) {
            auto value=material.base_color[k];
            if(!std::isfinite(value)||value<0.f||value>1.f)
                throw std::invalid_argument("Invalid GPU skin material tint");
            output.tint[k]=value;
        }
        for(unsigned slot=0;slot<5;++slot) {
            auto const& image=material.textures[slot];
            if(!image.rgba8) {
                if(image.width||image.height||image.data_bytes)
                    throw std::invalid_argument("Malformed GPU skin texture slot");
                textures_same &= stage_material_texture(output,previous_material,slot,image);
                continue;
            }
            if(!image.width||!image.height||image.width>4096||
               image.height>4096||std::uint64_t(image.width)*image.height*4!=
               image.data_bytes)
                throw std::invalid_argument("Invalid GPU skin material texture");
            total_textures+=image.data_bytes;
            if(total_textures>256u*1024u*1024u)
                throw std::invalid_argument("GPU skin material texture budget exceeded");
            textures_same &= stage_material_texture(output,previous_material,slot,image);
        }
        total_vertices+=input.vertex_count;
        palette_floats+=source.palette.size();
        next.push_back(std::move(source));
    }
    for(std::size_t i=0;i<std::min(next.size(),skinned_sources_.size());++i) {
        adopt_retained_textures(next[i].material,skinned_sources_[i].material);
        if(next[i].vertices.empty())next[i].vertices.swap(skinned_sources_[i].vertices);
    }
    skinned_sources_=std::move(next);
    skin_vertex_count_=total_vertices;
    skin_palette_floats_=palette_floats;
    if(!textures_same)material_textures_dirty_=true;
    if(!geometry_same)skin_geometry_dirty_=true;
}

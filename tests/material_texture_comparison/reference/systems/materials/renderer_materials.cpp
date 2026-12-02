// Frozen v1 reference excerpt for the differential CPU test; not production code.
void Renderer::stage_material_batches(const NorthStarMaterialBatch* batches,
                                      std::uint32_t count,bool clear_graph) {
    if(count>NORTHSTARCPP_RENDER_MATERIAL_MAX_BATCHES || (count&&!batches))
        throw std::invalid_argument("Vulkan material batch count/pointer invalid");
    const auto source_count=std::size_t(count)+(sky_enabled_?1u:0u);
    if (sky_enabled_ && !sky_pending_ && material_sky_index_>=material_sources_.size())
        throw std::logic_error("Vulkan sky material residency lost");
    auto& next=material_submission_scratch_;
    frame_memory::reserve(next,source_count);
    next.resize(source_count);
    std::uint64_t total_vertices=0;
    // Scene sky is an additional stable unlit material batch, not an
    // authored material index and must not invalidate ordinary batches.
    bool textures_same=(source_count==material_sources_.size()) &&
                       !sky_pending_;
    bool vertex_inputs_changed=false;
    bool graph_cleared=false;
    std::uint64_t changed_geometry_mask=0;
    VkPhysicalDeviceProperties gpu_properties{};
    vkGetPhysicalDeviceProperties(physical_,&gpu_properties);
    for(std::uint32_t i=0;i<count;++i) {
        auto const& input=batches[i];
        if(!input.vertices||input.vertex_count==0||
           input.vertex_count%3||input.vertex_count>NORTHSTARCPP_RENDER_MATERIAL_MAX_VERTICES)
            throw std::invalid_argument("Vulkan material triangles are invalid");
        total_vertices+=input.vertex_count;
        if(total_vertices*sizeof(MaterialClipVertex)>max_material_vertex_bytes_)
            throw std::invalid_argument("Vulkan material vertex capacity exceeded");
        if(!std::isfinite(input.metallic)||!std::isfinite(input.roughness)||
           input.metallic<0||input.metallic>1||
           input.roughness<0||input.roughness>1||input.unlit>1)
            throw std::invalid_argument("Invalid Vulkan PBR material parameters");
        MaterialSource source;
        // This is the spare generation, never the active material source.
        // Failed validation may discard scratch capacity but cannot alter
        // the currently submitted geometry or texture ownership.
        source.vertices.swap(next[i].vertices);
        source.vertices.clear();
        auto const* previous=i<material_sources_.size() &&
            i!=material_sky_index_?&material_sources_[i]:nullptr;
        for(unsigned component=0;component<4;++component) {
            if(!std::isfinite(input.base_color[component]))
                throw std::invalid_argument("Invalid material base color");
            source.tint[component]=input.base_color[component];
        }
        source.roughness=input.roughness;
        source.metallic=input.metallic;
        source.unlit=input.unlit;source.shading_model=northstar_material_shading_model(input.reserved);
        for(std::uint32_t k=0;k<NORTHSTARCPP_RENDER_MATERIAL_TEXTURE_SLOTS;++k) {
            auto const& image=input.textures[k];
            if(!image.rgba8) {
                if(image.width||image.height||image.data_bytes)
                    throw std::invalid_argument("Incomplete Vulkan texture slot");
                textures_same &= stage_material_texture(source,previous,k,image);
                continue;
            }
            if(!image.width||!image.height||
               image.width>gpu_properties.limits.maxImageDimension2D||
               image.height>gpu_properties.limits.maxImageDimension2D||
               static_cast<std::uint64_t>(image.width)*image.height*4!=image.data_bytes)
                throw std::invalid_argument("Malformed Vulkan RGBA8 material texture");
            textures_same &= stage_material_texture(source,previous,k,image);
        }
        const bool geometry_changed=!previous ||
            !matches_geometry(previous->vertices,input.vertices,input.vertex_count);
        const bool constants_changed=previous &&
            (std::memcmp(source.tint.data(),previous->tint.data(),sizeof(source.tint))!=0 ||
             std::memcmp(&source.roughness,&previous->roughness,sizeof(float))!=0 ||
             std::memcmp(&source.metallic,&previous->metallic,sizeof(float))!=0 ||
             source.unlit!=previous->unlit || source.shading_model!=previous->shading_model);
        bool texture_mask_changed=false;
        if(previous) {
            for(std::size_t slot=0;slot<source.widths.size();++slot)
                texture_mask_changed |= bool(source.widths[slot])!=bool(previous->widths[slot]);
            graph_cleared |= clear_graph &&
                (!previous->variant_prefix.empty() || previous->blend_mode!=0);
        }
        const bool vertices_changed=geometry_changed || constants_changed || texture_mask_changed;
        source.vertex_revision=vertices_changed ? material_input_revision_+1 :
            previous->vertex_revision;
        vertex_inputs_changed |= vertices_changed;
        if(geometry_changed) {
            if(i<64)changed_geometry_mask|=std::uint64_t{1}<<i;
            {
            MaterialCpuTimer validate_timer(MaterialCpuPhase::geometry_validate);
            for(std::uint32_t k=0;k<input.vertex_count;++k) {
                auto const& vertex=input.vertices[k];
                if(!std::isfinite(vertex.x)||!std::isfinite(vertex.y)||
                   !std::isfinite(vertex.z)||!std::isfinite(vertex.nx)||
                   !std::isfinite(vertex.ny)||!std::isfinite(vertex.nz)||
                   !std::isfinite(vertex.u)||!std::isfinite(vertex.v))
                    throw std::invalid_argument("Vulkan material geometry contains NaN/Inf");
            }
            }
            MaterialCpuTimer assign_timer(MaterialCpuPhase::geometry_assign);
            frame_memory::assign(source.vertices,input.vertices,input.vertices+input.vertex_count,
                &NorthStarFrameMemoryCounters::geometry_copy_bytes);
        }
        next[i]=std::move(source);
    }
    for(std::size_t i=0;i<std::min(next.size(),material_sources_.size());++i) {
        if(i==material_sky_index_)continue;
        adopt_retained_textures(next[i],material_sources_[i]);
        if(next[i].vertices.empty())next[i].vertices.swap(material_sources_[i].vertices);
    }
    if(sky_enabled_) {
        if(sky_pending_) {
            next[count]=std::move(sky_pending_source_);
            sky_pending_=false;
            textures_same=false;
        } else {
            next[count]=std::move(material_sources_[material_sky_index_]);
        }
        material_sky_index_=count;
    } else {
        material_sky_index_=static_cast<std::size_t>(-1);
    }
    if(std::getenv("NORTHSTARCPP_TRACE_VULKAN_MATERIALS")) {
        static unsigned updates=0;
        if(updates++<3 || updates%45==0)
            std::fprintf(stderr,
                "[QA.VK.inputs] batches=%u textures_same=%u vertex_changed=%u"
                " graph_shader_revision=%llu old_count=%zu next_count=%zu changed_mask=%llx\n",
                count,unsigned(textures_same),unsigned(vertex_inputs_changed),
                static_cast<unsigned long long>(material_pipeline_revision_),
                material_sources_.size(),next.size(),
                static_cast<unsigned long long>(changed_geometry_mask));
    }
    material_sources_.swap(next); // Atomic update after all validation.
    // Retain spare geometry only, with a CPU cache budget independent of
    // the accepted geometry limit. Large scenes still render in full.
    std::size_t remaining_scratch_bytes=64u*1024u*1024u;
    for(auto& spare:next) {
        const auto capacity=spare.vertices.capacity();
        if(capacity>remaining_scratch_bytes/sizeof(NorthStarMaterialVertex))
            std::vector<NorthStarMaterialVertex>{}.swap(spare.vertices);
        else {
            remaining_scratch_bytes-=capacity*sizeof(NorthStarMaterialVertex);
            spare.vertices.clear();
        }
        for(auto& texture:spare.textures)std::vector<std::uint8_t>{}.swap(texture);
    }
    if(!textures_same)material_textures_dirty_=true;
    if(!textures_same || vertex_inputs_changed || graph_cleared)++material_input_revision_;
}

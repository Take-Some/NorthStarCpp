    // Terrain geometry and Jolt physics use the same streamed height samples.
    // Continuous four-layer PBR material blending via a canonical GPU mask.
    if(terrain_chunks && !terrain_chunks->empty()) {
        current_pick_entity=0;
        // A Landscape is visible and editable without requiring a YMAT.
        // Empty material reference uses the existing untextured triangle
        // provider as a neutral editor/debug surface; it must never silently
        // suppress the geometry (or edits to its vertices).
        if(terrain_material.empty() && state->triangle_api) {
            bool exhausted=false;
            for(auto const& [key,chunk]:*terrain_chunks) {
                if(exhausted)break;
                auto const& m=chunk.render;
                auto const anchor=chunk.anchor;
                for(std::size_t index=0;index+2<m.indices.size();index+=3) {
                    if(mesh_vertices.size()+3>300000u) {
                        exhausted=true;
                        break;
                    }
                    for(std::size_t j=0;j<3;++j) {
                        std::uint32_t const id=m.indices[index+j];
                        if(id>=m.vertices.size())
                            throw std::runtime_error(
                                "Untextured Landscape index exceeds vertex count");
                        auto const& vertex=m.vertices[id];
                        // YMAT-less editor preview: a constant tint made
                        // all slopes look flat even when Sculpt raised them.
                        // Use the actual terrain vertex normal for a soft
                        // directional preview; native CSM remains responsible
                        // for geometric cast shadows in the GPU pipeline.
                        float const sunlight=std::clamp(
                            vertex.normal.x*.453f+
                            vertex.normal.y*.824f+
                            vertex.normal.z*.302f,0.f,1.f);
                        float const brightness=.28f+.72f*sunlight;
                        auto channel=[brightness](unsigned value) {
                            return std::uint32_t(std::clamp(
                                float(value)*brightness,0.f,255.f));
                        };
                        std::uint32_t const color=(channel(100u)<<16)|
                            (channel(138u)<<8)|channel(112u);
                        mesh_vertices.push_back({
                            float(anchor.x+vertex.position.x),
                            float(anchor.y+vertex.position.y),
                            float(anchor.z+vertex.position.z),
                            color});
                    }
                }
            }
            if(exhausted)
                northstarcpp::diagnostics::console::logf(
                    "[WARN] [terrain.render] Untextured debug terrain reached triangle budget; assign a YMAT for large worlds\n");
        }
        if(!terrain_material.empty()) {
            std::array<std::string,4> refs{};
            for(std::size_t i=0;i<refs.size();++i)
                refs[i]=terrain_material_layers[i].empty()?terrain_material:terrain_material_layers[i];
            const bool layered=std::any_of(refs.begin()+1,refs.end(),
                [&](std::string const& ref){return ref!=refs[0];});
            auto layout=viewport_detail::terrain_splat_layout(*terrain_chunks);
            std::string ref=refs[0];
            bool gpu_splat=layered&&layout.q&&state->material_api_v2&&state->project_assets;
            if(gpu_splat) {
                auto& cache=state->cached_materials;
                const auto* key=viewport_detail::terrain_splat_key;
                auto found=cache.find(key);
                if(found==cache.end()||state->terrain_splat_refs!=refs) {
                    MaterialLoadSession loader(*state->project_assets);
                    std::array<MaterialDefinition const*,4> layers{};
                    for(std::size_t i=0;i<refs.size();++i) {
                        auto at=cache.find(refs[i]);
                        if(at==cache.end())at=cache.emplace(refs[i],loader.load(refs[i])).first;
                        layers[i]=&at->second;
                    }
                    auto material=viewport_detail::make_terrain_splat(layers);
                    material.textures[3]=viewport_detail::terrain_splat_mask(*terrain_chunks,layout);
                    cache.insert_or_assign(key,std::move(material));
                    state->terrain_splat_refs=refs;
                    state->terrain_splat_signature=layout.hash;
                }else if(state->terrain_splat_signature!=layout.hash) {
                    found->second.textures[3]=viewport_detail::terrain_splat_mask(*terrain_chunks,layout);
                    state->terrain_splat_signature=layout.hash;
                }
                ref=key;
            }
            auto& dst=material_vertices(ref);
            for(auto const& [key,chunk]:*terrain_chunks) {
                auto const& m=chunk.render;
                auto const anchor=chunk.anchor;
                for(auto id:m.indices) {
                    if(id>=m.vertices.size())throw std::runtime_error("Streamed terrain index outside render mesh");
                    auto const& vertex=m.vertices[id];
                    const float u=gpu_splat?(vertex.u-layout.u)/layout.su:vertex.u;
                    const float v=gpu_splat?(vertex.v-layout.v)/layout.sv:vertex.v;
                    push_material(dst,{
                        float(anchor.x+vertex.position.x),float(anchor.y+vertex.position.y),
                        float(anchor.z+vertex.position.z)},
                        {vertex.normal.x,vertex.normal.y,vertex.normal.z},u,v);
                }
            }
        }
    }

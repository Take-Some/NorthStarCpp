    // Terrain geometry and Jolt physics use the same streamed height samples.
    // Authoring's four YMAT slots are preserved in rendering as stable,
    // weight-selected triangle material batches. This is an explicit
    // intermediate path until native per-pixel GPU splat interpolation lands.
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
            refs[i]=terrain_material_layers[i].empty()
                ?terrain_material:terrain_material_layers[i];
        const bool use_layers=std::any_of(refs.begin()+1,refs.end(),
            [&](std::string const& s){return s!=refs[0];});
        // Warm all batch records before taking pointers: frame scratch stores
        // them in a vector and may reallocate as new materials are inserted.
        for(auto const& ref:refs)material_vertices(ref);
        std::array<std::vector<NorthStarMaterialVertex>*,4> destinations{};
        for(std::size_t i=0;i<refs.size();++i)
            destinations[i]=&material_vertices(refs[i]);
        for(auto const& [key,chunk]:*terrain_chunks) {
            auto const& m=chunk.render;
            auto const anchor=chunk.anchor;
            const bool has_weights=use_layers &&
                chunk.surface_weights.size()==m.vertices.size();
            for(std::size_t index=0;index+2<m.indices.size();index+=3) {
                std::array<std::uint32_t,3> tri{
                    m.indices[index],m.indices[index+1],m.indices[index+2]};
                for(auto id:tri)if(id>=m.vertices.size())
                    throw std::runtime_error("Streamed terrain index outside render mesh");
                std::size_t layer=0;
                if(has_weights) {
                    std::array<float,4> w{};
                    for(auto id:tri)
                        for(std::size_t ch=0;ch<4;++ch)
                            w[ch]+=std::clamp(chunk.surface_weights[id][ch],0.f,1.f)/3.f;
                    // Spatially stable stochastic selection reduces abrupt
                    // borders while respecting painted layer coverage. True
                    // bilinear per-pixel GPU splat remains a separate feature.
                    auto const& a=m.vertices[tri[0]].position;
                    auto const& b=m.vertices[tri[1]].position;
                    auto const& c=m.vertices[tri[2]].position;
                    auto const ix=static_cast<std::int64_t>(
                        std::floor((anchor.x+(a.x+b.x+c.x)/3.)*8.));
                    auto const iz=static_cast<std::int64_t>(
                        std::floor((anchor.z+(a.z+b.z+c.z)/3.)*8.));
                    std::uint32_t h=static_cast<std::uint32_t>(ix)*0x9e3779b1u ^
                                    static_cast<std::uint32_t>(iz)*0x85ebca6bu ^
                                    0x4a3f13b9u;
                    h^=h>>16;h*=0x7feb352du;h^=h>>15;
                    h*=0x846ca68bu;h^=h>>16;
                    float draw=static_cast<float>(h)/4294967296.f;
                    for(std::size_t ch=0;ch<3;++ch) {
                        draw-=w[ch];
                        if(draw<=0.f) {layer=ch;break;}
                        layer=3;
                    }
                }
                auto& dst=*destinations[layer];
                for(auto id:tri) {
                    auto const& vertex=m.vertices[id];
                    push_material(dst,{
                            static_cast<float>(anchor.x+vertex.position.x),
                            static_cast<float>(anchor.y+vertex.position.y),
                            static_cast<float>(anchor.z+vertex.position.z)},
                        {vertex.normal.x,vertex.normal.y,vertex.normal.z},
                        vertex.u,vertex.v);
                }
            }
        }
        }
    }

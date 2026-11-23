// Included in Viewport::draw once streaming and SceneWorld are known.
// Optional D3D12-only prediction; no visible source mesh or layer is dropped.
const auto* predictive_static=std::getenv("NORTHSTARCPP_RIGID_STATIC_TEXTURES");
const bool predictive_gpu_enabled=streaming && state->layer_prewarm_api &&
    !std::getenv("NORTHSTARCPP_DISABLE_PREDICTIVE_GPU") &&
    state->native_model_preloader && predictive_static &&
    predictive_static[0]=='1';
if(predictive_gpu_enabled && state->predictive_models.size()<2u) {
    std::string reference;
    std::optional<NativeModelResource> decoded;
    if(state->native_model_preloader->take_ready_prefetched(
           reference,decoded) && decoded) {
        if(!decoded->unresolved_materials.empty())
            northstarcpp::diagnostics::console::logf(
                "[WARN] [engine.predictive] source %s: %zu unresolved"
                " original materials\n",reference.c_str(),
                decoded->unresolved_materials.size());
        // Move original RGBA8 storage into the same VFS-lifetime material
        // cache used by visible draws. No extra full-image byte clone.
        // Critically, the GPU worker's borrowed source pointer survives
        // moving the MeshAsset and switching between streamed sectors.
        for(auto& entry:decoded->materials) {
            auto [found,inserted]=state->cached_materials.try_emplace(
                entry.first,std::move(entry.second));
            if(inserted && !found->second.gpu_layers.empty())
                state->predictive_material_refs.push_back(found->first);
        }
        decoded->materials.clear();
        state->predictive_models.try_emplace(
            std::move(reference),std::move(*decoded));
    }
}
if(predictive_gpu_enabled) {
    auto& sources=state->predictive_upload_sources;
    sources.clear();
    for(auto const& key:state->predictive_material_refs) {
        auto material=state->cached_materials.find(key);
        if(material==state->cached_materials.end())continue;
        auto const& layers=material->second.gpu_layers;
        if(layers.empty())continue;
        for(unsigned slot=0;slot<NORTHSTARCPP_MATERIAL_LAYER_TEXTURE_SLOTS;
            ++slot) {
            auto const& image=layers.textures[slot];
            if(image.rgba8.empty())continue;
            sources.push_back({
                {image.rgba8.data(),image.width,image.height,
                 image.slices,
                 static_cast<std::uint64_t>(image.rgba8.size())},
                slot,0});
        }
    }
    static const std::uint64_t budget=[] {
        auto const* setting=std::getenv("NORTHSTARCPP_LAYER_PREWARM_BUDGET_MIB");
        const auto mb=setting?std::strtoull(setting,nullptr,10):2ull;
        return std::clamp<std::uint64_t>(mb,1u,32u)*1024ull*1024ull;
    }();
    NorthStarLayerPrewarmStats stats{};
    stats.struct_size=sizeof(stats);
    if(!state->layer_prewarm_api->submit(state->renderer,
           sources.empty()?nullptr:sources.data(),
           static_cast<std::uint32_t>(sources.size()),budget,&stats)) {
        // A predictive failure cannot replace or corrupt visible materials.
        state->layer_prewarm_api=nullptr;
        northstarcpp::diagnostics::console::logf(
            "[WARN] [engine.predictive] GPU prewarm provider rejected work;"
            " original visible material path remains enabled\n");
    } else {
        state->predictive_uploaded_staging_bytes+=stats.submitted_bytes;
        // Do not scan old, fully GPU-resident source stacks on every future
        // frame of a 21k-object city. The canonical GPU cache retains them;
        // normal on-demand rendering still handles later GPU eviction.
        if(stats.pending==0 && stats.ready==sources.size())
            state->predictive_material_refs.clear();
        if(std::getenv("NORTHSTARCPP_QA_PREDICTIVE_GPU")) {
            static std::uint64_t frames=0;
            if(++frames<=3 || frames%60u==0 || stats.submitted_bytes)
                std::fprintf(stderr,
                    "[QA] [engine.predictive_gpu] frame=%llu"
                    " models=%zu arrays=%zu ready=%u pending=%u"
                    " submitted_kib=%.2f budget_kib=%.2f\n",
                    static_cast<unsigned long long>(frames),
                    state->predictive_models.size(),sources.size(),
                    stats.ready,stats.pending,
                    double(stats.submitted_bytes)/1024.0,
                    double(stats.upload_budget_bytes)/1024.0);
        }
    }
}

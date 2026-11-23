#include "viewport_internal.hpp"

#include <optional>

namespace northstarcpp {

auto Viewport::State::prepare_scene_materials(bool& pick_complete) -> PreparedSceneMaterials
{
    // The host resolves material resources through VFS; GPU plugins only
    // see copied UV geometry, factors and bounded RGBA8 textures.
    auto& gpu_materials=frame_scratch.gpu_materials;
    auto& gpu_materials_v2=frame_scratch.gpu_materials_v2;
    auto& material_keys=frame_scratch.material_keys;
    auto const active_materials=frame_scratch.active_material_draws;
    gpu_materials.reserve(active_materials);
    gpu_materials_v2.reserve(active_materials);
    material_keys.reserve(active_materials);
    bool needs_material_v2=false;
    // Share one YTD decode cache across all newly loaded character materials.
    // Private streaming dictionaries contain hundreds of source mip chains.
    std::optional<MaterialLoadSession> material_loading_session;
    std::size_t material_vertex_total=0;
    for(std::size_t material_index=0;material_index<active_materials;++material_index) {
        auto const& entry=frame_scratch.material_draws[material_index];
        auto const& reference=entry.first;
        auto const& geometry=entry.second;
        if(geometry.empty())continue;
        if(invalid_materials.count(reference)) {
            pick_complete=false; // rejected material must not leave pick-only geometry
            continue;
        }
        if(!project_assets) {
            pick_complete=false;
            if(invalid_materials.insert(reference).second)
                northstarcpp::diagnostics::console::logf(
                    "[WARN] [engine.assets] Skipping material '%s': no VFS sources mounted\n",
                    reference.c_str());
            continue;
        }
        auto found=cached_materials.find(reference);
        if(found==cached_materials.end()) {
            try {
                if(!material_loading_session)
                    material_loading_session.emplace(*project_assets);
                auto value=material_loading_session->load(reference);
                found=cached_materials.emplace(reference,std::move(value)).first;
            } catch(std::exception const& error) {
                pick_complete=false;
                if(invalid_materials.insert(reference).second)
                    warn_asset("material",reference,error);
                continue; // No placeholder material: skip only this batch.
            }
        }
        material_vertex_total+=geometry.size();
        if(material_vertex_total>NORTHSTARCPP_RENDER_MATERIAL_MAX_VERTICES)
            throw std::runtime_error("Material geometry exceeds GPU batch budget");
        auto const& material=found->second;
        // A color-only ID pass cannot honor alpha-cutout textures or blended
        // fragments yet. Use exact geometry raycast for such scenes.
        if(material.blend_mode!=0 || material.opacity<0.999f)
            pick_complete=false;
        auto batch=viewport_detail::material_batch(material);
        batch.vertices=geometry.data();
        batch.vertex_count=static_cast<std::uint32_t>(geometry.size());
        gpu_materials.push_back(batch);
        ++asset_stats.material_batches;
        for(auto const& texture:material.textures)
            if(!texture.rgba8.empty()) {
                ++asset_stats.textured_material_batches;
                break;
            }
        NorthStarMaterialBatchV2 variant{};
        variant.material=batch;
        variant.graph_hlsl_defines=material.graph_shader_defines.empty()?nullptr:
            material.graph_shader_defines.c_str();
        variant.graph_hlsl_bytes=static_cast<std::uint32_t>(
            material.graph_shader_defines.size());
        variant.blend_mode=material.blend_mode;
        variant.alpha_cutoff=material.alpha_cutoff;
        variant.opacity=material.opacity;
        needs_material_v2|=(variant.graph_hlsl_bytes!=0 ||
            variant.blend_mode!=0 || variant.opacity!=1.f);
        gpu_materials_v2.push_back(variant);
        // The material name belongs to the host's current draw scratch and
        // is stable until submit returns. Avoid duplicating it per frame.
        material_keys.push_back(reference.c_str());
    }
    return {material_vertex_total, needs_material_v2};
}

} // namespace northstarcpp

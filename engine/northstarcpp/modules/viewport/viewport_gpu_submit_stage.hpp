#pragma once
#include "viewport_lighting_stage.hpp"
#include <northstarcpp/render_skinning_api.h>
#include <vector>
namespace northstarcpp {
// Non-owning frame views; State and draw stack retain ownership.
// Valid only during synchronous submission (including retry).
struct Viewport::FrameContext {
    std::vector<NorthStarRenderLight> const& lights;
    std::vector<std::uint32_t>& surface_ids;
    std::vector<NorthStarSkinnedMaterialBatch> const& skin_batches;
    NorthStarRenderFrame const& frame;
    bool collect_pick, pick_complete, requires_material_v2, gameplay_overlay;
};
} // namespace northstarcpp

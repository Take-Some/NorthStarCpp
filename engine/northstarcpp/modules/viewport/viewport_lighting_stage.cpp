#include "viewport_lighting_stage.hpp"
#include "../render/shared/lighting/render_light_components.hpp"
#include "../shared/console_diagnostics.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>

namespace northstarcpp::viewport_detail {
void filter_preview_lights(std::vector<NorthStarRenderLight>& lights,
    ViewportPreviewSettings const& settings) {
    // Render-preview switches never mutate the scene/light components.
    // Filtering here covers authored lights, sun/moon, weather lightning,
    // and sky ambient identically in D3D12, Vulkan and plugin providers.
    if(!settings.skylight ||
       !settings.directional_light) {
        auto const ambient=settings.skylight;
        auto const directional=settings.directional_light;
        lights.erase(std::remove_if(lights.begin(),lights.end(),
            [ambient,directional](NorthStarRenderLight const& light) {
                if(!ambient &&
                   light.direction_cone[3]==NORTHSTARCPP_LIGHT_SKY_TAG)
                    return true;
                return !directional &&
                   light.direction_cone[3]==NORTHSTARCPP_LIGHT_DIRECTIONAL_TAG;
            }),lights.end());
    }
}

void apply_legacy_d3d11_light_budget(std::vector<NorthStarRenderLight>& lights,
    Vector3 const& focus, bool legacy_d3d11) {
    // D3D11's legacy pixel shader still uses a 256-light constant buffer.
    // Keep *all* authored scene lights; select the strongest screen-local set
    // only for this legacy provider instead of rejecting/loading the scene.
    // D3D12 and Vulkan receive the complete dynamically sized list.
    if(legacy_d3d11 &&
       lights.size()>NORTHSTARCPP_RENDER_MAX_DYNAMIC_LIGHTS) {
        auto const source_count=lights.size();
        const auto score=[&focus](NorthStarRenderLight const& light) {
            if(light.direction_cone[3]<=-2.f)
                return std::numeric_limits<double>::infinity();
            auto const dx=double(light.position_range[0])-focus.x;
            auto const dy=double(light.position_range[1])-focus.y;
            auto const dz=double(light.position_range[2])-focus.z;
            auto const radius=double(light.position_range[3]);
            auto const d2=dx*dx+dy*dy+dz*dz;
            return double(light.color_intensity[3])*radius*radius/
                std::max(1.,d2);
        };
        std::stable_sort(lights.begin(),lights.end(),
            [&score](auto const& a,auto const& b) {
                return score(a)>score(b);
            });
        lights.resize(NORTHSTARCPP_RENDER_MAX_DYNAMIC_LIGHTS);
        static std::atomic_bool legacy_budget_warned{false};
        if(!legacy_budget_warned.exchange(true))
            northstarcpp::diagnostics::console::logf(
                "[WARN] [engine.render] D3D11 legacy lighting: %zu authored lights;"
                " submitted %u camera-weighted active lights."
                " Switch to D3D12/Vulkan for full dynamic-light coverage.\n",
                source_count,NORTHSTARCPP_RENDER_MAX_DYNAMIC_LIGHTS);
    }
}
} // namespace northstarcpp::viewport_detail

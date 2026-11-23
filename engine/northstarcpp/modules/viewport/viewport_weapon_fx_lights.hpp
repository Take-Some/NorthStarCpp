#pragma once
// Transient light admission for effects. Consumes provider-neutral
// WeaponFxVisual data; does not allocate scene entities or alter scene lights.
// One short-lived point light per active muzzle, respecting the shared budget.
#include <northstarcpp/fps_weapon_effects.hpp>
#include <northstarcpp/render_lights_api.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace northstarcpp::viewport_detail {
inline std::size_t append_weapon_flash_lights(
    std::vector<NorthStarRenderLight>& lights,
    std::vector<WeaponFxVisual> const& visuals,
    std::size_t max_flashes=4u) {
    // No global light admission cap. This effect limits only its own
    // transient flashes; providers own their GPU memory/residency budgets.
    const auto limit=std::min(max_flashes,std::size_t{4});
    std::size_t appended=0u;
    // Visuals are ordered newest first; suppress the second glint of each
    // muzzle instead of emitting duplicate point lights at the same socket.
    for(auto const& visual:visuals) {
        if(appended>=limit)break;
        if(visual.kind!=0 || !visual.position.valid() ||
           !std::isfinite(visual.opacity) || visual.opacity<=.03f)continue;
        bool duplicate=false;
        // Only compare the transient lights just submitted by this pass.
        for(std::size_t i=lights.size()-appended;i<lights.size();++i) {
            auto const& p=lights[i].position_range;
            const auto dx=p[0]-visual.position.x;
            const auto dy=p[1]-visual.position.y;
            const auto dz=p[2]-visual.position.z;
            if(dx*dx+dy*dy+dz*dz<.10f*.10f) {
                duplicate=true;break;
            }
        }
        if(duplicate)continue;
        const auto fade=std::clamp(visual.opacity,0.f,1.f);
        NorthStarRenderLight glow{};
        glow.position_range[0]=visual.position.x;
        glow.position_range[1]=visual.position.y;
        glow.position_range[2]=visual.position.z;
        glow.position_range[3]=1.50f+.65f*fade; // short reach, meters
        glow.color_intensity[0]=1.f;
        glow.color_intensity[1]=.59f;
        glow.color_intensity[2]=.24f;
        glow.color_intensity[3]=4.1f*fade*fade;
        glow.direction_cone[3]=NORTHSTARCPP_LIGHT_POINT_TAG;
        lights.push_back(glow);
        ++appended;
    }
    return appended;
}
} // namespace northstarcpp::viewport_detail

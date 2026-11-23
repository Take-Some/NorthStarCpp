#pragma once
#include "viewport.hpp"
#include "viewport_preview_settings.hpp"
#include <northstarcpp/render_lights_api.h>
#include <vector>

namespace northstarcpp::viewport_detail {
void filter_preview_lights(std::vector<NorthStarRenderLight>& lights,
    ViewportPreviewSettings const& settings);
void apply_legacy_d3d11_light_budget(std::vector<NorthStarRenderLight>& lights,
    Vector3 const& focus, bool legacy_d3d11);
} // namespace northstarcpp::viewport_detail

#include "../engine/northstarcpp/modules/viewport/viewport_lighting_stage.hpp"
#include "../engine/northstarcpp/modules/viewport/viewport_visibility_stage.hpp"
#include "../engine/northstarcpp/modules/render/shared/lighting/render_light_components.hpp"
#include <stdexcept>
#include <vector>
using namespace northstarcpp;
int main(){
 auto absent=viewport_detail::prepare_visibility_frame(nullptr,nullptr,-1,nullptr);
 if(absent.editor_culling || absent.pass)return 1;
 NorthStarRenderLight sky{},sun{},point{};
 sky.direction_cone[3]=NORTHSTARCPP_LIGHT_SKY_TAG;
 sun.direction_cone[3]=NORTHSTARCPP_LIGHT_DIRECTIONAL_TAG;
 point.position_range[3]=10.f;point.color_intensity[3]=1.f;
 std::vector<NorthStarRenderLight> lights{sky,sun,point};
 ViewportPreviewSettings preview{};
 preview.skylight=false;preview.directional_light=false;
 viewport_detail::filter_preview_lights(lights,preview);
 if(lights.size()!=1u)return 2;
 lights.resize(NORTHSTARCPP_RENDER_MAX_DYNAMIC_LIGHTS+20u,point);
 viewport_detail::apply_legacy_d3d11_light_budget(lights,Vector3{0.f,0.f,0.f},false);
 if(lights.size()!=NORTHSTARCPP_RENDER_MAX_DYNAMIC_LIGHTS+20u)return 3;
 viewport_detail::apply_legacy_d3d11_light_budget(lights,Vector3{0.f,0.f,0.f},true);
 if(lights.size()!=NORTHSTARCPP_RENDER_MAX_DYNAMIC_LIGHTS)return 4;
 return 0;
}

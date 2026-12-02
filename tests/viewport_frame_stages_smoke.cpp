#include "../engine/northstarcpp/modules/viewport/viewport_lighting_stage.hpp"
#include "../engine/northstarcpp/modules/viewport/viewport_visibility_stage.hpp"
#include "../engine/northstarcpp/modules/render/shared/lighting/render_light_components.hpp"
#include <northstarcpp/camera.hpp>
#include <cstdio>
#include <limits>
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

 // Exercise the production frame-stage caller, including its camera near plane.
 // Both authoring and runtime culling must reject real outliers while retaining
 // spheres that intersect the projection's near plane.
 CameraPose camera{};
 camera.near_plane=.4f;
 camera.fov_y_degrees=70.f;
 ViewportGizmo gizmo{};
 auto verify_camera=[&](char const* label,
                        viewport_detail::VisibilityFrameState frame,
                        bool expect_editor){
  if(frame.editor_culling!=expect_editor || !frame.pass){
   std::fprintf(stderr,"%s: editor=%d pass=%d\n",label,
       int(frame.editor_culling),int(bool(frame.pass)));
   return false;
  }
  const bool crossing=frame.pass->visible({0.f,0.f,.35f,.1f});
  const bool before_near=frame.pass->visible({0.f,0.f,.1f,.05f});
  const bool outside=frame.pass->visible({10000.f,0.f,10.f,1.f});
  const bool inside=frame.pass->visible({0.f,0.f,10.f,1.f});
  const auto counts=frame.pass->counters();
  if(!crossing || before_near || outside || !inside ||
     counts.tested!=4 || counts.accepted!=2 || counts.culled!=2 ||
     counts.invalid!=0){
   std::fprintf(stderr,
       "%s: crossing=%d before_near=%d outside=%d inside=%d "
       "tested=%u accepted=%u culled=%u invalid=%u\n",
       label,int(crossing),int(before_near),int(outside),int(inside),
       unsigned(counts.tested),unsigned(counts.accepted),
       unsigned(counts.culled),unsigned(counts.invalid));
   return false;
  }
  return true;
 };
 if(!verify_camera("editor visibility",
     viewport_detail::prepare_visibility_frame(&camera,&gizmo,-1,nullptr),
     true))return 5;
 if(!verify_camera("runtime visibility",
     viewport_detail::prepare_visibility_frame(&camera,nullptr,-2,nullptr),
     false))return 6;

 // Native D3D projection rolls its frustum; the yaw/pitch-only broad phase
 // must fail open for these poses without changing editor classification.
 for(float const roll:{1.57079632679f,-1.57079632679f,
                       std::numeric_limits<float>::infinity(),
                       std::numeric_limits<float>::quiet_NaN()}){
  camera.roll=roll;
  auto rolled_editor=viewport_detail::prepare_visibility_frame(
      &camera,&gizmo,-1,nullptr);
  auto rolled_runtime=viewport_detail::prepare_visibility_frame(
      &camera,nullptr,-2,nullptr);
  if(!rolled_editor.editor_culling || rolled_editor.pass ||
     rolled_runtime.editor_culling || rolled_runtime.pass){
   std::fprintf(stderr,
       "rolled camera fallback: roll=%g editor=%d editor_pass=%d "
       "runtime_editor=%d runtime_pass=%d\n",double(roll),
       int(rolled_editor.editor_culling),int(bool(rolled_editor.pass)),
       int(rolled_runtime.editor_culling),int(bool(rolled_runtime.pass)));
   return 12;
  }
 }
 camera.roll=0.f;

 // A smaller resolved camera near plane must also reach the stage unchanged.
 camera.near_plane=.02f;
 auto close=viewport_detail::prepare_visibility_frame(&camera,&gizmo,-1,nullptr);
 if(!close.pass)return 7;
 const bool close_visible=close.pass->visible({0.f,0.f,.03f,.005f});
 const auto close_counts=close.pass->counters();
 if(!close_visible || close_counts.tested!=1 || close_counts.accepted!=1 ||
    close_counts.culled!=0 || close_counts.invalid!=0){
  std::fprintf(stderr,
      "close camera visibility: visible=%d tested=%u accepted=%u "
      "culled=%u invalid=%u\n",int(close_visible),
      unsigned(close_counts.tested),unsigned(close_counts.accepted),
      unsigned(close_counts.culled),unsigned(close_counts.invalid));
  return 8;
 }
 gizmo.show_collisions=true;
 auto collision_debug=viewport_detail::prepare_visibility_frame(
     &camera,&gizmo,-1,nullptr);
 if(collision_debug.editor_culling || collision_debug.pass)return 9;
 gizmo.show_collisions=false;

 // Invalid camera data still fails open through the production caller.
 camera.near_plane=0.f;
 auto invalid=viewport_detail::prepare_visibility_frame(
     &camera,&gizmo,-1,nullptr);
 if(!invalid.pass)return 10;
 const bool invalid_visible=invalid.pass->visible({10000.f,0.f,10.f,1.f});
 const auto invalid_counts=invalid.pass->counters();
 if(!invalid_visible || invalid_counts.tested!=1 ||
    invalid_counts.accepted!=1 || invalid_counts.culled!=0 ||
    invalid_counts.invalid!=1){
  std::fprintf(stderr,
      "invalid camera visibility: visible=%d tested=%u accepted=%u "
      "culled=%u invalid=%u\n",int(invalid_visible),
      unsigned(invalid_counts.tested),unsigned(invalid_counts.accepted),
      unsigned(invalid_counts.culled),unsigned(invalid_counts.invalid));
  return 11;
 }
 return 0;
}

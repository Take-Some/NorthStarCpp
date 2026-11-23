#include "viewport_weapon_fx_lights.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace northstarcpp;
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main() {
  try {
    std::vector<NorthStarRenderLight> lights(1);
    lights.front().direction_cone[3]=NORTHSTARCPP_LIGHT_DIRECTIONAL_TAG;
    std::vector<WeaponFxVisual> visuals;
    WeaponFxVisual a{};
    a.kind=0;a.position={3.f,2.f,4.f};a.opacity=1.f;
    visuals.push_back(a);
    auto near=a;near.position.x+=.04f;near.opacity=.75f;
    visuals.push_back(near);
    WeaponFxVisual smoke=a;smoke.kind=2;smoke.position.x+=3.f;
    visuals.push_back(smoke);
    require(viewport_detail::append_weapon_flash_lights(lights,visuals)==1,
      "One muzzle created duplicate lights");
    require(lights.size()==2 &&
      lights.front().direction_cone[3]==NORTHSTARCPP_LIGHT_DIRECTIONAL_TAG,
      "Existing authored light was replaced");
    auto const& muzzle=lights.back();
    require(muzzle.direction_cone[3]==NORTHSTARCPP_LIGHT_POINT_TAG &&
      muzzle.position_range[0]==3.f &&
      muzzle.color_intensity[3]>0.f &&
      muzzle.position_range[3]>1.f, "Transient muzzle is not a point light");
    auto faded=a;faded.position.x=9.f;faded.opacity=.25f;
    const auto old=lights.back().color_intensity[3];
    require(viewport_detail::append_weapon_flash_lights(
      lights,std::vector<WeaponFxVisual>{faded})==1,
      "Faded flash was discarded");
    require(lights.back().color_intensity[3]<old,
      "Flash intensity does not decay");
    auto dead=a;dead.position.x=14.f;dead.opacity=0.f;
    require(viewport_detail::append_weapon_flash_lights(
      lights,std::vector<WeaponFxVisual>{dead})==0,
      "Expired flash still emits light");
    std::vector<NorthStarRenderLight> full(
      NORTHSTARCPP_RENDER_MAX_DYNAMIC_LIGHTS);
    require(viewport_detail::append_weapon_flash_lights(full,visuals)==1 &&
      full.size()==NORTHSTARCPP_RENDER_MAX_DYNAMIC_LIGHTS+1,
      "Transient flash must not be omitted because the scene has many lights");
    std::cout<<"PASS short-lived muzzle lights; sky preserved, dedup/decay, unlimited authoring\n";
    return 0;
  } catch(std::exception const& e) {
    std::cerr<<"FAIL weapon lights: "<<e.what()<<"\n";return 1;
  }
}

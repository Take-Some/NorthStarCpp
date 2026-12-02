// Pure CPU tests of the exact provider-private primary-light selector.
#include "engine/northstarcpp/modules/render/vulkan/deferred_light_selection.hpp"
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using namespace northstarcpp::render::vulkan;
struct Light {
    std::array<float,4> position_range{0.f,0.f,0.f,1.f};
    std::array<float,4> color_intensity{1.f,1.f,1.f,1.f};
    std::array<float,4> direction_cone{};
};
static_assert(sizeof(Light)==48);
constexpr std::array<float,4> up_sun{0.f,1.f,0.f,1.f};

void require(bool condition,const char* message) {
    if(!condition)throw std::runtime_error(message);
}
Light directional(float x,float y,float z,float intensity=1.f) {
    Light result;result.direction_cone={x,y,z,-2.f};
    result.color_intensity[3]=intensity;return result;
}
Light ambient(float intensity=1.f) {
    Light result;result.direction_cone={0.f,1.f,0.f,-3.f};
    result.color_intensity[3]=intensity;return result;
}
DeferredLightSelection select(std::vector<Light> const& lights,
                             std::array<float,4> sun=up_sun) {
    return select_deferred_lights(lights.data(),static_cast<std::uint32_t>(lights.size()),sun);
}

void empty_and_local_lights_keep_fallbacks() {
    auto empty=select({});
    require(empty.sun_index_plus_one==0&&!empty.has_sky_source,"Empty scene must retain both fallbacks");
    Light point;point.direction_cone={0.f,-1.f,0.f,-1.f};
    Light spot;spot.direction_cone={0.f,-1.f,0.f,.5f};
    auto local=select({point,spot,directional(1.f,0.f,0.f)});
    require(local.sun_index_plus_one==0&&!local.has_sky_source,
            "Local and unrelated directional lights must not consume the CSM sun fallback");
}

void sign_normalization_and_extra_sources() {
    require(select({directional(0.f,-1.f,0.f)}).sun_index_plus_one==1,
            "Light travel direction must be negated to match the surface-to-sun CSM vector");
    require(select({directional(0.f,1.f,0.f)}).sun_index_plus_one==0,
            "Opposite direction cannot use the sun's shadow maps");
    require(select({directional(0.f,-7.f,0.f)}).sun_index_plus_one==1,
            "Non-unit light direction must be normalized");
    std::vector<Light> lights{directional(-1.f,0.f,0.f),directional(0.f,-1.f,0.f),
                              ambient(),directional(0.f,-3.f,0.f),ambient(.2f)};
    auto result=select(lights);
    require(result.sun_index_plus_one==4&&result.has_sky_source,
            "Last equal sun match must own the primary slot; additional sources remain present");
    require(lights.size()==5&&lights[0].color_intensity[3]==1.f&&lights[4].color_intensity[3]==.2f,
            "Selection must preserve additional directional/sky light records");
    // A close but distinct direction is eligible only inside a tight angular
    // tolerance; an exact Sky vector wins over a nearby authored source.
    require(select({directional(0.f,-1.f,0.f),directional(-.00005f,-1.f,0.f)}).sun_index_plus_one==1,
            "Nearest direction must win before tie-breaking by source order");
    require(select({directional(-.001f,-1.f,0.f)}).sun_index_plus_one==0,
            "An unrelated light cannot borrow CSM just because it is generally overhead");
}

void zero_energy_and_night() {
    auto zero=select({directional(0.f,-1.f,0.f,0.f),ambient(0.f)});
    require(zero.sun_index_plus_one==1&&zero.has_sky_source,
            "Explicit black sun/sky must suppress their respective fallbacks");
    for(float disabled:{0.f,-1.f}) {
        auto night=select({directional(0.f,-1.f,0.f),ambient()}, {0.f,1.f,0.f,disabled});
        require(night.sun_index_plus_one==0&&night.has_sky_source,
                "Night or disabled Sky sun must leave existing directionals in the ordinary loop");
    }
}

void sky_motion_reset_and_invalid_vectors() {
    std::vector<Light> lights{directional(0.f,-1.f,0.f),directional(-1.f,0.f,0.f),ambient()};
    auto first=select(lights);
    auto moved=select(lights,{1.f,0.f,0.f,1.f});
    auto reset=select(lights,{.45f,.82f,.35f,1.f});
    require(first.sun_index_plus_one==1&&moved.sun_index_plus_one==2&&reset.sun_index_plus_one==0,
            "Sky-only direction/reset changes must produce metadata changes without editing source records");
    auto no_sky=lights;no_sky.pop_back();
    require(!select(no_sky).has_sky_source,"Removing the final SKY_TAG must restore ambient fallback");
    float const nan=std::numeric_limits<float>::quiet_NaN();
    float const inf=std::numeric_limits<float>::infinity();
    require(select({directional(0.f,0.f,0.f),directional(nan,0.f,0.f),directional(0.f,inf,0.f)}).sun_index_plus_one==0,
            "Invalid source directions must never become a primary sun");
    require(select(lights,{nan,1.f,0.f,1.f}).sun_index_plus_one==0,
            "Invalid reference direction must be rejected");
}
}

int main() {
    try {
        empty_and_local_lights_keep_fallbacks();sign_normalization_and_extra_sources();
        zero_energy_and_night();sky_motion_reset_and_invalid_vectors();
        std::cout << "PASS deferred sun: matching CSM direction/sign, extra sources, explicit black ownership, "
                     "fallbacks, night, Sky-only changes and invalid vectors\n";
        return 0;
    }catch(std::exception const& error) {
        std::cerr << "FAIL deferred sun: " << error.what() << '\n';return 1;
    }
}

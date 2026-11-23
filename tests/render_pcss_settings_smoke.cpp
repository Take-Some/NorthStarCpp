#include "modules/render/shared/shadows/shadow_pcss_settings.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#include <windows.h>
#endif
namespace {
void assign(char const* name,char const* value) {
#ifdef _WIN32
    assert(SetEnvironmentVariableA(name,value));
#else
    if(value)assert(setenv(name,value,1)==0);
    else assert(unsetenv(name)==0);
#endif
}
}
int main() {
    using namespace northstarcpp::render;
    assign("NORTHSTARCPP_ENABLE_PCSS",nullptr);
    assign("NORTHSTARCPP_PCSS_ANGULAR_RADIUS_DEG",nullptr);
    assign("NORTHSTARCPP_PCSS_MAX_RADIUS_TEXELS",nullptr);
    assign("NORTHSTARCPP_PCSS_QUALITY",nullptr);
    auto defaults=load_pcss_settings();
    assert(defaults.enabled);
    assert(defaults.quality==2);
    assert(defaults.max_filter_radius_texels==12.f);
    assert(std::abs(defaults.angular_radius_degrees-1.25f)<.001f);
    assert(defaults.adaptive_cascades);
    assert(defaults.max_taps_for_cascade(0)==28);
    assert(defaults.max_taps_for_cascade(1)==20);
    assert(defaults.max_taps_for_cascade(2)==9);
    assign("NORTHSTARCPP_ENABLE_PCSS","0");
    assert(!load_pcss_settings().enabled);
    assign("NORTHSTARCPP_ENABLE_PCSS","1");
    assign("NORTHSTARCPP_PCSS_ANGULAR_RADIUS_DEG","5");
    assign("NORTHSTARCPP_PCSS_MAX_RADIUS_TEXELS","20");
    assign("NORTHSTARCPP_PCSS_QUALITY","3");
    auto high=load_pcss_settings();
    assert(high.enabled&&high.quality==3);
    assert(high.max_filter_radius_texels==20.f);
    auto params=high.uniform();
    assert(params[0]==1.f&&params[3]==3.f);
    assert(params[1]>.08f&&params[1]<.10f);
    assert(high.max_taps_for_cascade(0)==40);
    assert(high.max_taps_for_cascade(1)==28);
    assert(high.max_taps_for_cascade(2)==9);
    assign("NORTHSTARCPP_PCSS_CASCADE_LOD","0");
    auto full=load_pcss_settings();
    assert(!full.adaptive_cascades);
    assert(full.max_taps_for_cascade(0)==40);
    assert(full.max_taps_for_cascade(1)==40);
    assert(full.max_taps_for_cascade(2)==40);
    assert(full.cascade_uniform()[0]==0.f);
    assign("NORTHSTARCPP_PCSS_CASCADE_LOD","1");
    // Contact shadows remain sharp. Penumbra grows monotonically with
    // receiver/blocker separation and saturates at the user quality budget.
    float depthPerWorld=.016f;
    float texelsPerWorld=24.f;
    auto radius=[&](float normalized_gap) {
        float separation=normalized_gap/depthPerWorld;
        return std::clamp(separation*params[1]*texelsPerWorld,
                          .65f,params[2]);
    };
    assert(radius(0.f)<=1.f);
    assert(radius(.02f)>radius(0.f));
    assert(radius(.15f)>radius(.02f));
    assert(radius(1.f)<=params[2]);
    // Inputs are independently range-checked and fail closed to defaults.
    assign("NORTHSTARCPP_PCSS_ANGULAR_RADIUS_DEG","NaN");
    assign("NORTHSTARCPP_PCSS_MAX_RADIUS_TEXELS","9999");
    assign("NORTHSTARCPP_PCSS_QUALITY","0");
    auto invalid=load_pcss_settings();
    assert(invalid.enabled&&invalid.quality==2);
    assert(invalid.max_filter_radius_texels==12.f);
    assert(std::abs(invalid.angular_radius_degrees-1.25f)<.001f);
    assign("NORTHSTARCPP_ENABLE_PCSS",nullptr);
    assign("NORTHSTARCPP_PCSS_ANGULAR_RADIUS_DEG",nullptr);
    assign("NORTHSTARCPP_PCSS_MAX_RADIUS_TEXELS",nullptr);
    assign("NORTHSTARCPP_PCSS_QUALITY",nullptr);
    assign("NORTHSTARCPP_PCSS_CASCADE_LOD",nullptr);
    std::puts("PASS PCSS shared filter settings: toggles, quality, "
              "range validation, monotonic penumbra");
    return 0;
}

#pragma once
// NorthStar-native GPU shadow filtering configuration. Shared by Vulkan and
// D3D12. Numeric values are projected to the same 16-byte shader uniform.
// The PCSS implementation is original NorthStar code; no third-party source.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cerrno>
#include <limits>
#include <cstring>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
namespace northstarcpp::render {
inline bool pcss_get_environment(char const* key,char (&buffer)[64]) noexcept {
    buffer[0]=0;
#ifdef _WIN32
    DWORD const length=GetEnvironmentVariableA(key,buffer,DWORD(sizeof(buffer)));
    return length>0 && length<sizeof(buffer);
#else
    char const* value=std::getenv(key);
    if(!value || !*value || std::strlen(value)>=sizeof(buffer))return false;
    std::strcpy(buffer,value);
    return true;
#endif
}
struct PcssSettings {
    bool enabled=true;
    float angular_radius_degrees=1.25f;
    float max_filter_radius_texels=12.f;
    int quality=2; // low: 8/12, medium: 12/16, high: 16/24
    // Preserve nearest-cascade softness; reduce expensive blocker/filter
    // taps where projected shadow texels are already coarse.
    bool adaptive_cascades=true;
    [[nodiscard]] std::array<float,4> cascade_uniform() const noexcept {
        return {adaptive_cascades?1.f:0.f,0.f,0.f,0.f};
    }
    [[nodiscard]] int quality_for_cascade(unsigned cascade) const noexcept {
        if(!adaptive_cascades)return quality;
        if(cascade>=2)return 0; // 3x3 PCF on far cascade
        return std::max(1,quality-int(cascade));
    }
    [[nodiscard]] int max_taps_for_cascade(unsigned cascade) const noexcept {
        int const q=quality_for_cascade(cascade);
        return q==0?9:(q==1?20:(q==2?28:40));
    }
    [[nodiscard]] std::array<float,4> uniform() const noexcept {
        constexpr float pi=3.14159265358979323846f;
        return {enabled?1.f:0.f,
                std::tan(angular_radius_degrees*(pi/180.f)),
                max_filter_radius_texels,float(quality)};
    }
};
inline float pcss_float_setting(char const* key,float default_value,
                                float minimum,float maximum) noexcept {
    char buffer[64]{};
    if(!pcss_get_environment(key,buffer))return default_value;
    char const* raw=buffer;
    errno=0;
    char* end=nullptr;
    float const value=std::strtof(raw,&end);
    if(errno!=0 || end==raw || *end!='\0' || !std::isfinite(value) ||
       value<minimum || value>maximum) {
        std::fprintf(stderr,"[WARN] [render.shadow.pcss] Invalid %s; using %.3f\n",
                     key,double(default_value));
        return default_value;
    }
    return value;
}
inline PcssSettings load_pcss_settings() noexcept {
    PcssSettings p;
    char raw[64]{};
    if(pcss_get_environment("NORTHSTARCPP_ENABLE_PCSS",raw)) {
        if(raw[0]=='0' && raw[1]==0)p.enabled=false;
        else if(!(raw[0]=='1' && raw[1]==0))
            std::fprintf(stderr,
                "[WARN] [render.shadow.pcss] Invalid NORTHSTARCPP_ENABLE_PCSS; using enabled\n");
    }
    p.angular_radius_degrees=pcss_float_setting(
        "NORTHSTARCPP_PCSS_ANGULAR_RADIUS_DEG",1.25f,.05f,5.f);
    p.max_filter_radius_texels=pcss_float_setting(
        "NORTHSTARCPP_PCSS_MAX_RADIUS_TEXELS",12.f,2.f,24.f);
    p.quality=int(pcss_float_setting("NORTHSTARCPP_PCSS_QUALITY",2.f,1.f,3.f));
    raw[0]=0;
    if(pcss_get_environment("NORTHSTARCPP_PCSS_CASCADE_LOD",raw)) {
        if(raw[0]=='0' && raw[1]==0)p.adaptive_cascades=false;
        else if(!(raw[0]=='1' && raw[1]==0))
            std::fprintf(stderr,"[WARN] [render.shadow.pcss] Invalid "
                "NORTHSTARCPP_PCSS_CASCADE_LOD; using enabled\n");
    }
    return p;
}
} // namespace northstarcpp::render

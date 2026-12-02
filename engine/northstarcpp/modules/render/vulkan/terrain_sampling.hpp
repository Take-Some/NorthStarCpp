#pragma once

// Vulkan-provider settings only; appended after the existing private water
// uniforms. The engine's public sky/material ABI is unchanged.
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdlib>

namespace northstarcpp::render::vulkan::terrain_sampling {

inline constexpr std::size_t water_tail_floats=28;
inline constexpr std::size_t repeat_floats=4;
inline constexpr std::size_t sky_private_tail_bytes=
    (water_tail_floats+repeat_floats)*sizeof(float);
inline constexpr std::array<float,repeat_floats> default_repeat_m{16.f,16.f,16.f,16.f};
inline constexpr float minimum_repeat_m=.125f,maximum_repeat_m=1024.f;

// All four values are committed together. A malformed override retains the
// caller's defaults and cannot introduce zero/NaN UVs or a mirrored chart.
inline bool parse_repeat_meters(const char* input,
                               std::array<float,repeat_floats>& result) noexcept {
    if(!input||!*input)return false;
    auto next=result;
    auto skip_space=[](const char*& value) {
        while(std::isspace(static_cast<unsigned char>(*value)))++value;
    };
    const char* cursor=input;
    for(std::size_t i=0;i<repeat_floats;++i) {
        skip_space(cursor);
        char* end=nullptr;
        float const value=std::strtof(cursor,&end);
        if(end==cursor||!std::isfinite(value)||value<minimum_repeat_m||value>maximum_repeat_m)
            return false;
        cursor=end;skip_space(cursor);
        if(i+1u<repeat_floats) {
            if(*cursor!=',')return false;
            ++cursor;
        }else if(*cursor!='\0')return false;
        next[i]=value;
    }
    result=next;
    return true;
}

} // namespace northstarcpp::render::vulkan::terrain_sampling

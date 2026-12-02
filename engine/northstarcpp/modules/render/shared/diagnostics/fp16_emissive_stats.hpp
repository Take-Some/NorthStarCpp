#pragma once
// QA-only linear FP16 G-buffer statistics. Read actual GPU bytes after fence.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
namespace northstarcpp::render::diagnostics {
inline float half_to_float(std::uint16_t h) noexcept {
    unsigned e=(h>>10)&31u,m=h&1023u;
    float v=e==31u?(m?NAN:INFINITY):
        (e?std::ldexp(float(1024u+m),int(e)-25):std::ldexp(float(m),-24));
    return h&0x8000u?-v:v;
}
inline void report_fp16_emissive(char const* provider,std::uint8_t const* data,
    std::uint32_t width,std::uint32_t height,std::size_t pitch) noexcept {
    if(!data || !width || !height || pitch<std::size_t(width)*8u)return;
    float peak=0.f;std::uint64_t over1=0,over4=0,invalid=0;
    std::uint32_t peak_x=0,peak_y=0;double total=0.;
    for(std::uint32_t y=0;y<height;++y)for(std::uint32_t x=0;x<width;++x){
        std::uint16_t pixel[4];std::memcpy(pixel,data+std::size_t(y)*pitch+x*8u,8);
        float r=half_to_float(pixel[0]),g=half_to_float(pixel[1]),b=half_to_float(pixel[2]);
        if(!std::isfinite(r)||!std::isfinite(g)||!std::isfinite(b)){++invalid;continue;}
        float v=std::max({r,g,b});total+=v;
        if(v>1.f)++over1;if(v>4.f)++over4;
        if(v>peak){peak=v;peak_x=x;peak_y=y;}
    }
    std::fprintf(stderr,"[INFO] [render.emissive.qa] provider=%s format=RGBA16F max=%.6f over1=%llu over4=%llu invalid=%llu mean=%.8f peak_xy=%u,%u size=%ux%u\n",
        provider,double(peak),(unsigned long long)over1,(unsigned long long)over4,
        (unsigned long long)invalid,total/(double(width)*height),peak_x,peak_y,width,height);
}
}

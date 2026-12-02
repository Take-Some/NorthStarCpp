#pragma once
// Measured KEMAR FIR rendering, 48 kHz. No allocation or I/O in mix().
#include "hrtf_kemar_data.hpp"
#include <array>
#include <algorithm>
#include <cmath>
namespace northstarcpp::native_audio::hrtf {
inline constexpr unsigned taps=kemar::taps;
struct Filter {std::array<float,taps> l{},r{};};
inline Filter select(float az,float el) {
    az=std::clamp(az,-180.f,180.f);
    el=std::clamp(el,-40.f,90.f);
    const bool mirror=az<0.f;
    az=std::abs(az);
    auto const& rows=kemar::rows;
    unsigned hi=0;
    while(hi+1<std::size(rows)&&rows[hi].elevation<el)++hi;
    unsigned lo=hi?hi-1:hi;
    auto const t=hi==lo?0.f:(el-rows[lo].elevation)/
                                   float(rows[hi].elevation-rows[lo].elevation);
    Filter out;
    auto blend=[&](kemar::Row row,float weight) {
        auto const* m=kemar::measurements+row.start;
        unsigned b=0;
        while(b+1<row.count&&m[b].azimuth<az)++b;
        const unsigned a=b?b-1:b;
        const float f=a==b?0.f:std::clamp((az-m[a].azimuth)/
                                            float(m[b].azimuth-m[a].azimuth),0.f,1.f);
        auto accumulate=[&](kemar::Measurement const& s,float w) {
            for(unsigned i=0;i<taps;++i){
                out.l[i]+=(mirror?s.right[i]:s.left[i])*w/32768.f;
                out.r[i]+=(mirror?s.left[i]:s.right[i])*w/32768.f;
            }
        };
        accumulate(m[a],weight*(1.f-f));accumulate(m[b],weight*f);
    };
    blend(rows[lo],1.f-t);blend(rows[hi],t);
    return out;
}
struct State {
    Filter old{},target{};
    std::array<float,taps*2> history{};
    unsigned cursor=0,tail=0;
    float az=0.f,el=0.f;
    bool ready=false,transition=false;
    void begin(float a,float e) {
        if(!ready){old=target=select(a,e);az=a;el=e;ready=true;transition=false;return;}
        old=target;transition=std::abs(a-az)>.25f||std::abs(e-el)>.25f;
        if(transition){target=select(a,e);az=a;el=e;}
    }
    std::array<float,2> process(float mono,float alpha) {
        cursor=cursor?cursor-1:taps-1;
        history[cursor]=history[cursor+taps]=mono;
        const float* h=history.data()+cursor;
        float l=0,r=0,ol=0,orr=0;
        for(unsigned i=0;i<taps;++i){l+=h[i]*target.l[i];r+=h[i]*target.r[i];}
        if(transition){
            for(unsigned i=0;i<taps;++i){ol+=h[i]*old.l[i];orr+=h[i]*old.r[i];}
            l=ol+(l-ol)*alpha;r=orr+(r-orr)*alpha;
        }
        return {l,r};
    }
};
}

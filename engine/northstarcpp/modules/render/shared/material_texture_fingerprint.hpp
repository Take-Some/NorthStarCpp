#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
namespace northstarcpp::render {
// Non-cryptographic 64-bit content fingerprint; full-byte coverage,
// dimensions and sampling color space are part of the key. No pointer
// identity or partial sampling. Intended for an in-memory texture cache.
inline std::uint64_t material_texture_fingerprint(const std::uint8_t* bytes,std::size_t count,
    std::uint32_t width,std::uint32_t height,std::uint32_t format) noexcept {
    constexpr std::uint64_t p1=11400714785074694791ull,p2=14029467366897019727ull,
        p3=1609587929392839161ull,p4=9650029242287828579ull,p5=2870177450012600261ull;
    auto rotate=[](std::uint64_t v,unsigned n){return (v<<n)|(v>>(64-n));};
    auto round=[&](std::uint64_t acc,std::uint64_t word){
        return rotate(acc+word*p2,31)*p1;
    };
    auto read=[](const std::uint8_t* p){std::uint64_t word;std::memcpy(&word,p,sizeof(word));return word;};
    const std::uint64_t seed=(std::uint64_t(width)<<32|height)^std::uint64_t(format)*p5;
    std::uint64_t h=seed+p5+count;
    std::size_t i=0;
    if(count>=32){
        std::uint64_t a=seed+p1+p2,b=seed+p2,c=seed,d=seed-p1;
        for(;count-i>=32;i+=32){
            a=round(a,read(bytes+i));b=round(b,read(bytes+i+8));
            c=round(c,read(bytes+i+16));d=round(d,read(bytes+i+24));
        }
        h=rotate(a,1)+rotate(b,7)+rotate(c,12)+rotate(d,18)+count;
        for(auto lane:{a,b,c,d})h=(h^round(0,lane))*p1+p4;
    }
    for(;count-i>=8;i+=8)h=rotate(h^round(0,read(bytes+i)),27)*p1+p4;
    for(;i<count;++i)h=rotate(h^std::uint64_t(bytes[i])*p5,11)*p1;
    h^=h>>33;h*=p2;h^=h>>29;h*=p3;h^=h>>32;
    return h;
}
}

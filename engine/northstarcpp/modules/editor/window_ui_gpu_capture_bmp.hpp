#pragma once
// Host-opt-in QA only: BMP of the final GPU frame (scene + engine.ui).
#include "viewport.hpp"
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
namespace northstarcpp::ui_gpu_capture_qa {
inline void write_bmp(std::filesystem::path const& path, Viewport::CapturedFrame const& f) {
    const auto w=f.width,h=f.height;
    if(w<64||h<64||w>3840||h>2160||f.rgba.size()!=std::size_t(w)*h*4)
        throw std::invalid_argument("Invalid GPU UI capture frame");
    if(path.empty()||path.extension()!=L".bmp"||
       !std::filesystem::is_directory(path.parent_path()))
        throw std::invalid_argument("GPU capture needs existing .bmp destination directory");
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    if(!out)throw std::runtime_error("Cannot open GPU UI capture BMP");
    auto u16=[&](std::uint16_t v){const char p[]{char(v),char(v>>8)};out.write(p,2);};
    auto u32=[&](std::uint32_t v){const char p[]{char(v),char(v>>8),char(v>>16),char(v>>24)};out.write(p,4);};
    const auto bytes=w*h*4u;
    u16(0x4d42);u32(bytes+54u);u16(0);u16(0);u32(54);
    u32(40);u32(w);u32(h);u16(1);u16(32);
    u32(0);u32(bytes);u32(2835);u32(2835);u32(0);u32(0);
    for(std::uint32_t y=h;y-- >0;) {
        const auto* row=f.rgba.data()+std::size_t(y)*w*4u;
        for(std::uint32_t x=0;x<w;++x) {
            const char bgra[]{char(row[4*x+2]),char(row[4*x+1]),char(row[4*x]),char(255)};
            out.write(bgra,4);
        }
    }
    out.flush();
    if(!out)throw std::runtime_error("Incomplete GPU UI capture BMP write");
}
} // namespace northstarcpp::ui_gpu_capture_qa

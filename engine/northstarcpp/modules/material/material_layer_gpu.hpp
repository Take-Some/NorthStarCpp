// Provider-independent GPU texture-array compiler: no PBR flattening.
// Each layer is a separate array slice; immutable maps are uploaded once,
// while tint, UV and mask-channel remain independently overridable per entity.
#pragma once
#include "material_layer_compositor.hpp"
#include <northstarcpp/render_material_layers_api.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace northstarcpp::material_layers {
inline void compile_gpu_arrays(MaterialDefinition& material) {
    MaterialLayerGpuStack output;
    if(material.layers.empty()) {
        material.gpu_layers={};
        return;
    }
    if(material.layers.size()>2048u)
        throw std::length_error("Multilayer texture array exceeds D3D12 slice limit");
    static constexpr std::array<std::array<std::uint8_t,4>,6> defaults{{
        {{255,255,255,255}}, // Base Color neutral
        {{128,128,255,255}}, // Tangent normal neutral
        {{255,255,255,255}}, // Roughness multiplier neutral
        {{255,255,255,255}}, // Metallic multiplier neutral
        {{0,0,0,255}},       // Emissive default
        {{255,255,255,255}}  // Unmasked layer
    }};
    std::array<std::uint32_t,6> widths{1,1,1,1,1,1};
    std::array<std::uint32_t,6> heights{1,1,1,1,1,1};
    output.params.reserve(material.layers.size());
    for(auto const& layer:material.layers) {
        const auto index=layer.mask_channel=="r"?0u:
            layer.mask_channel=="g"?1u:
            layer.mask_channel=="b"?2u:
            layer.mask_channel=="a"?3u:4u;
        const auto mode=layer.blend=="mix"?NORTHSTARCPP_MATERIAL_BLEND_MIX:
            layer.blend=="add"?NORTHSTARCPP_MATERIAL_BLEND_ADD:
            layer.blend=="multiply"?NORTHSTARCPP_MATERIAL_BLEND_MULTIPLY:3u;
        if(index>=4u || mode>=3u || !std::isfinite(layer.opacity) ||
           layer.opacity<0.f || layer.opacity>1.f ||
           !std::isfinite(layer.roughness)||layer.roughness<0.f ||
           layer.roughness>1.f||!std::isfinite(layer.metallic)||
           layer.metallic<0.f||layer.metallic>1.f)
            throw std::invalid_argument("Invalid GPU multilayer factors");
        for(float v:layer.base_color)
            if(!std::isfinite(v)||v<0.f||v>1.f)
                throw std::invalid_argument("Invalid GPU multilayer tint");
        for(float v:{layer.uv_scale_u,layer.uv_scale_v,
                     layer.uv_offset_u,layer.uv_offset_v})
            if(!std::isfinite(v)||std::abs(v)>4096.f)
                throw std::invalid_argument("Invalid GPU multilayer UV");
        if(layer.uv_scale_u==0.f||layer.uv_scale_v==0.f)
            throw std::invalid_argument("GPU layer scale cannot be zero");
        NorthStarMaterialLayerParams params{};
        std::copy(layer.base_color.begin(),layer.base_color.end(),params.base_color);
        params.factors[0]=layer.roughness;
        params.factors[1]=layer.metallic;
        params.factors[2]=layer.opacity;
        params.uv[0]=layer.uv_scale_u;params.uv[1]=layer.uv_scale_v;
        params.uv[2]=layer.uv_offset_u;params.uv[3]=layer.uv_offset_v;
        params.flags[0]=index;params.flags[1]=mode;
        // Imported opaque Layer00 acts as the underlying coat when its mask
        // has uncovered texels; overlays retain their original masks.
        params.flags[2]=output.params.empty() && material.blend_mode==0 &&
            layer.id=="layer_00" && layer.blend=="mix" &&
            !layer.mask_reference.empty() && layer.opacity>0.f ? 1u : 0u;
        output.params.push_back(params);
        for(unsigned slot=0;slot<6;++slot) {
            auto const& image=slot==5?layer.mask:layer.textures[slot];
            if(!image.rgba8.empty()&&!valid(image))
                throw std::invalid_argument("Malformed native GPU layer image");
            if(valid(image)) {
                widths[slot]=std::max(widths[slot],image.width);
                heights[slot]=std::max(heights[slot],image.height);
            }
        }
    }
    // Validate actual host addressability, not an arbitrary 256 MiB
    // per-material allocation limit. The six arrays are independent GPU
    // resources; their combined size is not one D3D12 resource.
    const auto limit=std::vector<std::uint8_t>{}.max_size();
    for(unsigned slot=0;slot<6;++slot) {
        const auto pixels=std::uint64_t(widths[slot])*heights[slot];
        const auto slices=std::uint64_t(material.layers.size());
        if(pixels==0 || slices>std::uint64_t(limit)/4u/pixels)
            throw std::length_error("Multilayer texture array exceeds host address space");
    }
    for(unsigned slot=0;slot<6;++slot) {
        auto& array=output.textures[slot];
        array.width=widths[slot];array.height=heights[slot];
        array.slices=static_cast<std::uint32_t>(material.layers.size());
        array.rgba8.resize(std::size_t(array.width)*array.height*
                           array.slices*4u);
        const auto slice_bytes=std::size_t(array.width)*array.height*4u;
        for(std::size_t n=0;n<material.layers.size();++n) {
            auto const& layer=material.layers[n];
            auto const& image=slot==5?layer.mask:layer.textures[slot];
            auto* dst=array.rgba8.data()+n*slice_bytes;
            if(!valid(image)) {
                for(std::size_t i=0;i<slice_bytes;i+=4)
                    std::copy(defaults[slot].begin(),defaults[slot].end(),dst+i);
            }else if(image.width==array.width && image.height==array.height) {
                std::copy(image.rgba8.begin(),image.rgba8.end(),dst);
            }else {
                // Each slice has a common GPU array extent. Resampling only
                // normalizes resolution, never composites distinct layers.
                for(std::uint32_t y=0;y<array.height;++y)
                    for(std::uint32_t x=0;x<array.width;++x) {
                        const auto uvx=(float(x)+.5f)/float(array.width);
                        const auto uvy=(float(y)+.5f)/float(array.height);
                        const auto texel=sample(image,uvx,uvy,false);
                        const auto at=(std::size_t(y)*array.width+x)*4;
                        for(unsigned c=0;c<4;++c)
                            dst[at+c]=byte(texel[c]);
                    }
            }
        }
    }
    material.gpu_layers=std::move(output);
}
} // namespace northstarcpp::material_layers

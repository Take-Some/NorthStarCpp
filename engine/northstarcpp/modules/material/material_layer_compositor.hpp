// Provider-neutral multilayer PBR composition.
// Layers and their masks are first-class assets, not guesses by filename.
// This initial backend compiles the layer stack into native GPU-sampled PBR
// textures once at load time. It does NOT pretend to reproduce REDengine's
// proprietary microblend or vertex-mapped MLMask shaders.
#pragma once
#include <northstarcpp/material.hpp>
#include <algorithm>
#include <atomic>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <thread>
#include <vector>

namespace northstarcpp::material_layers {
inline float clamp01(float x) noexcept {
    return std::clamp(x,0.f,1.f);
}
inline bool valid(MaterialImage const& image) {
    if(image.rgba8.empty())return false;
    return image.width && image.height && image.width<=4096 &&
        image.height<=4096 &&
        image.rgba8.size()==std::size_t(image.width)*image.height*4u;
}
inline float linear(std::uint8_t x) {
    // Decode sRGB once into a 256-entry lookup rather than calling pow()
    // for every texel of every layer of a multi-megapixel material.
    static const auto lut=[] {
        std::array<float,256> result{};
        for(unsigned i=0;i<256;++i) {
            const float v=float(i)/255.f;
            result[i]=v<=.04045f?v/12.92f:
                std::pow((v+.055f)/1.055f,2.4f);
        }
        return result;
    }();
    return lut[x];
}
inline std::uint8_t byte(float x) {
    return std::uint8_t(std::lround(clamp01(x)*255.f));
}
inline std::uint8_t color_byte(float x) {
    // Quantize at high precision; the final PBR texture is 8-bit per channel.
    // This avoids millions of expensive pow() calls for each layer stack.
    static const auto lut=[] {
        std::array<std::uint8_t,8193> result{};
        for(unsigned i=0;i<result.size();++i) {
            const float v=float(i)/8192.f;
            const float y=v<=.0031308f?12.92f*v:
                1.055f*std::pow(v,1.f/2.4f)-.055f;
            result[i]=byte(y);
        }
        return result;
    }();
    return lut[std::size_t(std::lround(clamp01(x)*8192.f))];
}
inline float fract(float v) {return v-std::floor(v);}
inline std::array<float,4> sample(MaterialImage const& image,float u,float v,
                                    bool srgb=false) {
    if(!valid(image))return {1.f,1.f,1.f,1.f};
    const float fx=fract(u)*image.width-.5f;
    const float fy=fract(v)*image.height-.5f;
    const int x0=static_cast<int>(std::floor(fx));
    const int y0=static_cast<int>(std::floor(fy));
    const float tx=fx-float(x0),ty=fy-float(y0);
    // Wrap the four texel coordinates only once instead of doing repeated
    // integer modulo inside each of sixteen channel/corner lookups.
    const auto wrap=[](int value,int extent) {
        const int mod=value%extent;
        return mod<0?mod+extent:mod;
    };
    const int width=static_cast<int>(image.width);
    const int height=static_cast<int>(image.height);
    const auto xleft=wrap(x0,width),xright=wrap(x0+1,width);
    const auto ytop=wrap(y0,height),ybottom=wrap(y0+1,height);
    auto const* a=image.rgba8.data()+
        (std::size_t(ytop)*image.width+xleft)*4;
    auto const* b=image.rgba8.data()+
        (std::size_t(ytop)*image.width+xright)*4;
    auto const* c=image.rgba8.data()+
        (std::size_t(ybottom)*image.width+xleft)*4;
    auto const* d=image.rgba8.data()+
        (std::size_t(ybottom)*image.width+xright)*4;
    std::array<float,4> r{};
    for(std::size_t channel=0;channel<4;++channel) {
        auto convert=[&](std::uint8_t texel) {
            return srgb&&channel<3?linear(texel):float(texel)/255.f;
        };
        const float top=convert(a[channel])*(1.f-tx)+
                        convert(b[channel])*tx;
        const float bottom=convert(c[channel])*(1.f-tx)+
                           convert(d[channel])*tx;
        r[channel]=top*(1.f-ty)+bottom*ty;
    }
    return r;
}
inline float blend(float a,float b,float mask,std::string const& mode) {
    if(mode=="add")return clamp01(a+b*mask);
    if(mode=="multiply")return clamp01(a*(1.f-mask+mask*b));
    return a*(1.f-mask)+b*mask;
}
inline void compile(MaterialDefinition& material) {
    if(material.layers.empty())return;
    std::uint32_t width=1,height=1;
    bool has_normal=false,has_emissive=false;
    for(auto const& l:material.layers) {
        if(l.blend!="mix"&&l.blend!="add"&&l.blend!="multiply")
            throw std::invalid_argument("Unsupported authored multilayer blend");
        if(l.mask_channel!="r"&&l.mask_channel!="g"&&
           l.mask_channel!="b"&&l.mask_channel!="a")
            throw std::invalid_argument("Unsupported authored mask channel");
        for(unsigned i=0;i<5;++i) {
            auto const& image=l.textures[i];
            if(!image.rgba8.empty()&&!valid(image))
                throw std::invalid_argument("Malformed layer PBR image");
            if(valid(image)) {
                width=std::max(width,image.width);
                height=std::max(height,image.height);
            }
            if(i==1&&valid(image))has_normal=true;
            if(i==4&&valid(image))has_emissive=true;
        }
        if(!l.mask.rgba8.empty()&&!valid(l.mask))
            throw std::invalid_argument("Malformed authored layer mask");
        if(valid(l.mask)) {
            width=std::max(width,l.mask.width);
            height=std::max(height,l.mask.height);
        }
    }
    // Respect actual source detail and fail on allocation pressure instead of
    // silently downscaling or dropping author-authored layers.
    auto const pixels=std::size_t(width)*height;
    if(pixels>std::size_t(4096)*4096)
        throw std::length_error("Layer stack exceeds supported texture dimensions");
    std::array<MaterialImage,5> result;
    for(unsigned i=0;i<5;++i) {
        if(i==1&&!has_normal)continue;
        if(i==4&&!has_emissive)continue;
        result[i].width=width;result[i].height=height;
        result[i].rgba8.resize(pixels*4);
    }
    auto const& layers=material.layers;
    // Each output scanline has no inter-row dependencies; parallel workers
    // share immutable layer textures and write to disjoint output ranges.
    // Leave CPU capacity for the renderer while background imports run.
    std::atomic<std::uint32_t> next_row{0};
    auto compose_rows=[&]() {
        for(;;) {
            const std::uint32_t y=next_row.fetch_add(1,
                std::memory_order_relaxed);
            if(y>=height)break;
            for(std::uint32_t x=0;x<width;++x) {
            // Output is a precomputed UV-space texture, not a world-space
            // procedural projection. Individual layers support tiling.
            const float u=(float(x)+.5f)/float(width);
            const float v=(float(y)+.5f)/float(height);
            std::array<float,3> albedo{1.f,1.f,1.f};
            std::array<float,3> normal{0.f,0.f,1.f};
            std::array<float,3> emission{0.f,0.f,0.f};
            float roughness=1.f,metallic=0.f,alpha=1.f;
            for(auto const& layer:layers) {
                float mask=layer.opacity;
                // The first opaque Layer00 is the base coat. Uncovered
                // imported mask texels should expose that source material,
                // not the white initialization color.
                const bool base_coat=&layer==layers.data() &&
                    material.blend_mode==0 && layer.id=="layer_00" &&
                    layer.blend=="mix" && !layer.mask_reference.empty() &&
                    layer.opacity>0.f;
                if(base_coat)mask=1.f;
                else if(valid(layer.mask)) {
                    const auto channels=sample(layer.mask,u,v);
                    const unsigned channel=layer.mask_channel=="g"?1u:
                        layer.mask_channel=="b"?2u:
                        layer.mask_channel=="a"?3u:0u;
                    mask*=channels[channel];
                }
                mask=clamp01(mask);
                // The bottom mix layer is the physical undercoat: holes in
                // upper-layer masks reveal its original color, not white.
                if(material.blend_mode==0 && &layer==&layers.front() &&
                   layer.blend=="mix")mask=1.f;
                if(mask<=0.f)continue;
                const float lu=u*layer.uv_scale_u+layer.uv_offset_u;
                const float lv=v*layer.uv_scale_v+layer.uv_offset_v;
                std::array<float,4> diffuse{1.f,1.f,1.f,1.f};
                if(valid(layer.textures[0]))
                    diffuse=sample(layer.textures[0],lu,lv,true);
                for(unsigned c=0;c<3;++c)
                    albedo[c]=blend(albedo[c],
                        diffuse[c]*layer.base_color[c],mask,layer.blend);
                alpha=blend(alpha,diffuse[3]*layer.base_color[3],
                            mask,layer.blend);
                float r=layer.roughness,m=layer.metallic;
                if(valid(layer.textures[2]))
                    r*=sample(layer.textures[2],lu,lv)[0];
                if(valid(layer.textures[3]))
                    m*=sample(layer.textures[3],lu,lv)[0];
                roughness=blend(roughness,r,mask,layer.blend);
                metallic=blend(metallic,m,mask,layer.blend);
                if(has_normal) {
                    std::array<float,3> bump{0.f,0.f,1.f};
                    if(valid(layer.textures[1])) {
                        const auto n=sample(layer.textures[1],lu,lv);
                        bump={2*n[0]-1,2*n[1]-1,2*n[2]-1};
                    }
                    for(unsigned c=0;c<3;++c)
                        normal[c]=blend(normal[c],bump[c],mask,layer.blend);
                }
                if(has_emissive && valid(layer.textures[4])) {
                    const auto e=sample(layer.textures[4],lu,lv,true);
                    for(unsigned c=0;c<3;++c)
                        emission[c]=blend(emission[c],e[c],mask,layer.blend);
                }
            }
            const auto index=(std::size_t(y)*width+x)*4;
            auto& al=result[0].rgba8;
            for(unsigned c=0;c<3;++c)al[index+c]=color_byte(albedo[c]);
            al[index+3]=byte(alpha);
            auto& ro=result[2].rgba8;
            for(unsigned c=0;c<3;++c)ro[index+c]=byte(roughness);
            ro[index+3]=255;
            auto& me=result[3].rgba8;
            for(unsigned c=0;c<3;++c)me[index+c]=byte(metallic);
            me[index+3]=255;
            if(has_normal) {
                auto& no=result[1].rgba8;
                const float len=std::sqrt(std::max(1.e-12f,
                    normal[0]*normal[0]+normal[1]*normal[1]+normal[2]*normal[2]));
                for(unsigned c=0;c<3;++c)
                    no[index+c]=byte(.5f+.5f*normal[c]/len);
                no[index+3]=255;
            }
            if(has_emissive) {
                auto& em=result[4].rgba8;
                for(unsigned c=0;c<3;++c)
                    em[index+c]=color_byte(emission[c]);
                em[index+3]=255;
            }
            }
        }
    };
    auto const hw=std::max(1u,std::thread::hardware_concurrency());
    auto const workers=std::min<std::uint32_t>(height,
        pixels>=65536?std::max(1u,hw/2u):1u);
    std::vector<std::thread> pool;
    if(workers>1) {
        pool.reserve(workers-1);
        for(std::uint32_t i=1;i<workers;++i)
            pool.emplace_back(compose_rows);
    }
    compose_rows();
    for(auto& thread:pool)thread.join();
    material.textures=std::move(result);
    // Keep the authored layer graph but release heavy decoded staging images.
    // Material instances can rehydrate from stable VFS references when their
    // layer overrides change, rather than inheriting gigabytes of PNG buffers.
    for(auto& layer:material.layers) {
        for(auto& image:layer.textures)image=MaterialImage{};
        layer.mask=MaterialImage{};
    }
    // The factors have already been baked into the multilayer texture stack.
    material.base_color={1.f,1.f,1.f,1.f};
    material.roughness=1.f;
    material.metallic=1.f;
}
} // namespace northstarcpp::material_layers

#pragma once

// Provider-private RGBA8 upload preparation. No Vulkan, platform or public ABI
// dependencies: alpha-tested materials keep mip-0 coverage as closely as each
// discrete mip permits, without turning an exactly zero alpha into geometry.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <vector>

namespace northstarcpp::render::alpha_coverage {

enum class Status { ready, invalid_data, overflow, size_limit, allocation_failure };

inline const char* status_name(Status value) noexcept {
    switch(value) {
    case Status::ready:return "ready";
    case Status::invalid_data:return "invalid_data";
    case Status::overflow:return "overflow";
    case Status::size_limit:return "size_limit";
    case Status::allocation_failure:return "allocation_failure";
    }
    return "invalid_data";
}

struct Level {
    std::uint32_t width=0,height=0;
    std::size_t offset=0;
    std::size_t raw_covered=0,covered=0;
    double alpha_scale=1.;
};

struct Chain {
    Status status=Status::invalid_data;
    std::vector<std::uint8_t> pixels;
    std::vector<Level> levels;
    double base_coverage=0.;
    double max_coverage_error=0.;
};

inline double srgb_to_linear(std::uint8_t value) noexcept {
    double const v=double(value)/255.;
    return v<=.04045?v/12.92:std::pow((v+.055)/1.055,2.4);
}

inline std::uint8_t unit_to_byte(double value) noexcept {
    return static_cast<std::uint8_t>(std::floor(std::clamp(value,0.,1.)*255.+.5));
}

inline std::uint8_t linear_to_srgb(double value) noexcept {
    value=std::clamp(value,0.,1.);
    return unit_to_byte(value<=.0031308?value*12.92:
                        1.055*std::pow(value,1./2.4)-.055);
}

inline std::uint8_t scaled_alpha(std::uint8_t value,double scale) noexcept {
    if(value==0)return 0;
    return static_cast<std::uint8_t>(std::floor(std::clamp(double(value)*scale,0.,255.)+.5));
}

// Match the shader's float byte/255 >= reference test, including references
// obtained by quantizing a material's alpha cutoff to an eight-bit field.
inline unsigned first_passing_byte(float reference) noexcept {
    for(unsigned a=1;a<=255;++a)
        if(float(a)/255.f>=reference)return a;
    return 256;
}

inline std::size_t coverage_count(const std::array<std::size_t,256>& histogram,
                                 unsigned threshold,double scale) noexcept {
    std::size_t result=0;
    for(unsigned a=1;a<=255;++a)
        if(scaled_alpha(static_cast<std::uint8_t>(a),scale)>=threshold)
            result+=histogram[a];
    return result;
}

inline double best_alpha_scale(const std::array<std::size_t,256>& histogram,
                               std::size_t count,unsigned threshold,
                               double target,std::size_t& covered) noexcept {
    double best=1.;
    covered=coverage_count(histogram,threshold,best);
    double error=std::abs(double(covered)/double(count)-target);
    auto consider=[&](double candidate) {
        if(!std::isfinite(candidate)||candidate<0.)return;
        auto const n=coverage_count(histogram,threshold,candidate);
        double const e=std::abs(double(n)/double(count)-target);
        // Prefer unchanged alpha when two quantized outcomes have equal error.
        if(e<error-1.e-14 ||
           (std::abs(e-error)<=1.e-14 && std::abs(candidate-1.)<std::abs(best-1.))) {
            error=e;best=candidate;covered=n;
        }
    };
    consider(0.);
    // Coverage changes only when one occupied alpha bin crosses the byte
    // threshold. Inspect both sides of every boundary instead of assuming
    // that binary search can attain an impossible fractional pixel count.
    for(unsigned a=1;a<=255;++a)if(histogram[a]) {
        double const boundary=(double(threshold)-.5)/double(a);
        consider(std::nextafter(boundary,0.));
        consider(std::nextafter(boundary,std::numeric_limits<double>::infinity()));
    }
    return best;
}

inline Chain build(const std::uint8_t* source,std::size_t bytes,
                   std::uint32_t width,std::uint32_t height,float reference,
                   bool srgb,std::size_t max_bytes=128u*1024u*1024u) noexcept {
    Chain result;
    if(!source || !width || !height || !std::isfinite(reference) ||
       reference<=0.f || reference>=1.f)return result;
    auto const size_max=std::numeric_limits<std::size_t>::max();
    if(std::size_t(width)>size_max/4u/std::size_t(height)) {
        result.status=Status::overflow;return result;
    }
    if(bytes!=std::size_t(width)*std::size_t(height)*4u)return result;
    try {
        std::size_t total=0;
        auto w=width,h=height;
        for(;;) {
            auto const count=std::size_t(w)*std::size_t(h)*4u;
            if(count>size_max-total) {result.status=Status::overflow;return result;}
            if(total>max_bytes || count>max_bytes-total) {
                result.status=Status::size_limit;return result;
            }
            result.levels.push_back({w,h,total,0,0,1.});
            total+=count;
            if(w==1&&h==1)break;
            w=std::max(1u,w/2u);h=std::max(1u,h/2u);
        }
        result.pixels.resize(total);
        std::memcpy(result.pixels.data(),source,bytes);
        std::array<double,256> decode{};
        for(unsigned i=0;i<256;++i)
            decode[i]=srgb?srgb_to_linear(static_cast<std::uint8_t>(i)):double(i)/255.;

        // Complete the raw pyramid before adjusting any alpha. Area weights
        // handle odd dimensions and 1xN textures without dropping edge texels.
        for(std::size_t level=1;level<result.levels.size();++level) {
            auto const& previous=result.levels[level-1];
            auto const& current=result.levels[level];
            auto const* src=result.pixels.data()+previous.offset;
            auto* dst=result.pixels.data()+current.offset;
            double const sx=double(previous.width)/current.width;
            double const sy=double(previous.height)/current.height;
            for(std::uint32_t y=0;y<current.height;++y) {
                double const y0=y*sy,y1=(y+1u)*sy;
                auto const iy0=static_cast<std::uint32_t>(std::floor(y0));
                auto const iy1=std::min(previous.height,static_cast<std::uint32_t>(std::ceil(y1)));
                for(std::uint32_t x=0;x<current.width;++x) {
                    double const x0=x*sx,x1=(x+1u)*sx;
                    auto const ix0=static_cast<std::uint32_t>(std::floor(x0));
                    auto const ix1=std::min(previous.width,static_cast<std::uint32_t>(std::ceil(x1)));
                    double sum[4]{},weight_sum=0.;
                    for(auto iy=iy0;iy<iy1;++iy)for(auto ix=ix0;ix<ix1;++ix) {
                        double const weight=(std::min(x1,double(ix)+1.)-std::max(x0,double(ix)))*
                            (std::min(y1,double(iy)+1.)-std::max(y0,double(iy)));
                        auto const offset=(std::size_t(iy)*previous.width+ix)*4u;
                        for(unsigned c=0;c<3;++c)sum[c]+=decode[src[offset+c]]*weight;
                        sum[3]+=double(src[offset+3])/255.*weight;
                        weight_sum+=weight;
                    }
                    auto const offset=(std::size_t(y)*current.width+x)*4u;
                    for(unsigned c=0;c<3;++c)
                        dst[offset+c]=srgb?linear_to_srgb(sum[c]/weight_sum):unit_to_byte(sum[c]/weight_sum);
                    dst[offset+3]=unit_to_byte(sum[3]/weight_sum);
                }
            }
        }

        unsigned const threshold=first_passing_byte(reference);
        for(std::size_t level=0;level<result.levels.size();++level) {
            auto& current=result.levels[level];
            auto* data=result.pixels.data()+current.offset;
            auto const count=std::size_t(current.width)*current.height;
            std::array<std::size_t,256> histogram{};
            for(std::size_t i=0;i<count;++i)++histogram[data[i*4u+3u]];
            current.raw_covered=coverage_count(histogram,threshold,1.);
            current.covered=current.raw_covered;
            if(level==0) {
                result.base_coverage=double(current.covered)/double(count);
                continue; // Source mip, including every RGB/alpha byte, is immutable.
            }
            current.alpha_scale=best_alpha_scale(histogram,count,threshold,
                                                 result.base_coverage,current.covered);
            for(std::size_t i=0;i<count;++i)
                data[i*4u+3u]=scaled_alpha(data[i*4u+3u],current.alpha_scale);
            result.max_coverage_error=std::max(result.max_coverage_error,
                std::abs(double(current.covered)/double(count)-result.base_coverage));
        }
        result.status=Status::ready;
    } catch(const std::bad_alloc&) {
        result=Chain{};result.status=Status::allocation_failure;
    } catch(const std::length_error&) {
        result=Chain{};result.status=Status::size_limit;
    } catch(...) {
        result=Chain{};result.status=Status::invalid_data;
    }
    return result;
}

} // namespace northstarcpp::render::alpha_coverage

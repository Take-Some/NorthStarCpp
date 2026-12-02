// Linux-only seams for executing the actual material submission/draw functions.
// This does not emulate Vulkan execution or claim native driver validation.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>
using VkPipeline=std::uint64_t;
using VkDescriptorSet=std::uint64_t;
using VkImageView=std::uint64_t;
using VkDeviceSize=std::uint64_t;
constexpr auto VK_NULL_HANDLE=std::uint64_t{0};
constexpr std::uint32_t NORTHSTARCPP_RENDER_MATERIAL_MAX_BATCHES=4096;
constexpr std::uint32_t NORTHSTARCPP_RENDER_MATERIAL_MAX_VERTICES=4'000'000;
constexpr std::uint32_t NORTHSTARCPP_RENDER_MATERIAL_TEXTURE_SLOTS=5;
struct NorthStarFrameMemoryCounters {
    std::uint64_t allocations=0,allocation_bytes=0,geometry_copy_bytes=0,texture_copy_bytes=0;
};
namespace diagnostics::frame_memory {
inline NorthStarFrameMemoryCounters measured;
inline bool fail_geometry_growth=false;
template<class T> void reserve(std::vector<T>& values,std::size_t count) {
    if(count>values.capacity()) {++measured.allocations;measured.allocation_bytes+=count*sizeof(T);}
    values.reserve(count);
}
template<class T,class It> void assign(std::vector<T>& values,It first,It last,
    std::uint64_t NorthStarFrameMemoryCounters::* field) {
    const auto count=static_cast<std::size_t>(last-first);
    if(count>values.capacity()) {
        if(fail_geometry_growth && field==&NorthStarFrameMemoryCounters::geometry_copy_bytes)
            throw std::bad_alloc();
        ++measured.allocations;measured.allocation_bytes+=count*sizeof(T);
    }
    measured.*field+=count*sizeof(T);
    values.assign(first,last);
}
}
namespace frame_memory=diagnostics::frame_memory;
struct NorthStarMaterialVertex {float x,y,z,nx,ny,nz,u,v;};
struct NorthStarMaterialTexture {
    const std::uint8_t* rgba8=nullptr;
    std::uint32_t width=0,height=0,data_bytes=0;
};
struct NorthStarMaterialBatch {
    const NorthStarMaterialVertex* vertices=nullptr;
    std::uint32_t vertex_count=0;
    float base_color[4]{1,1,1,1};
    float metallic=0,roughness=1;
    std::uint32_t unlit=0,reserved=0;
    NorthStarMaterialTexture textures[5]{};
};
inline std::uint32_t northstar_material_shading_model(std::uint32_t tag) {
    return tag>=0x4e530001u&&tag<=0x4e530006u?tag-0x4e530000u:0u;
}
struct VkPhysicalDeviceProperties {struct {std::uint32_t maxImageDimension2D=16384;} limits;};
inline void vkGetPhysicalDeviceProperties(int,VkPhysicalDeviceProperties* out) {*out={};}
struct NorthStarRenderFrame {
    float camera_x=0,camera_y=1,camera_z=0;
    float camera_near_clip=.1f,camera_far_clip=250,camera_fov_y_degrees=70;
    float camera_yaw=0,camera_pitch=0;
};
struct HiZClipPosition {float x,y,z,w;};
struct HiZFingerprint {template<class T> void append(const T&) {}};
struct TranslucentTriangle {
    float depth;
    std::uint32_t draw_id,first;
    TranslucentTriangle(float z,std::uint32_t d,std::uint32_t f):depth(z),draw_id(d),first(f) {}
};
inline std::uint64_t sort_calls=0;
inline void sort_translucent_triangles(std::vector<TranslucentTriangle>& values,
                                      std::vector<TranslucentTriangle>&) {
    ++sort_calls;
    std::stable_sort(values.begin(),values.end(),[](const auto& a,const auto& b){return a.depth>b.depth;});
}

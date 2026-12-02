#include "renderer_private.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace northstarcpp::render::vulkan {
namespace {
float component(std::uint32_t color,unsigned bits) {
    return static_cast<float>((color>>bits)&255u)/255.f;
}
} // namespace

void Renderer::set_triangles(const NorthStarRenderTriangleVertex* vertices,
                             std::uint32_t count) {
    if(count%3!=0 || count>max_vertex_bytes_/sizeof(ColoredVertex))
        throw std::invalid_argument("Vulkan triangle topology/capacity invalid");
    if(count && !vertices)throw std::invalid_argument("Null Vulkan triangle data");
    static_assert(sizeof(NorthStarRenderTriangleVertex)==16);
    if (scene_.size()==count && (!count ||
        std::memcmp(scene_.data(),vertices,count*sizeof(*vertices))==0))
        return;
    if(!count)scene_.clear();
    else scene_.assign(vertices,vertices+count); // Own host data after call.
    ++triangle_input_revision_;
}

void Renderer::prepare_primitive_draws(const NorthStarRenderFrame& frame,
                                       const FrameProjection& projection) {
    if(frame.count && !frame.cubes)
        throw std::invalid_argument("Vulkan frame cubes pointer is null");
    if(!world_surface_ids_.empty() &&
       world_surface_ids_.size()!=frame.count)
        throw std::invalid_argument("Vulkan cube surface IDs do not match frame count");
    if(std::any_of(world_surface_ids_.begin(),world_surface_ids_.end(),
        [](std::uint32_t id){return id>0;})) {
        if(!std::all_of(world_texture_resident_.begin(),
           world_texture_resident_.end(),[](bool resident){return resident;}))
            throw std::runtime_error(
                "Vulkan world surface was requested before all 9 BCn textures became resident");
    }
    frame_vertices_.clear();
    pick_cube_ranges_.assign(frame.count,{});
    frame_vertices_.reserve(scene_.size()+static_cast<std::size_t>(frame.count)*36);
    const auto project=[&](float x,float y,float z,std::uint32_t color,ColoredVertex& out) {
        // Preserve homogeneous clipping across the camera near plane.
        auto const clip=projection.project(x,y,z);
        out.clip[0]=clip.x;
        out.clip[1]=clip.y;
        out.clip[2]=clip.z;
        out.clip[3]=clip.w;
        out.color[0]=component(color,16);
        out.color[1]=component(color,8);
        out.color[2]=component(color,0);
        // Opaque vertex colors retain full alpha. Atmospheric extinction
        // is evaluated at each fragment using interpolated world XYZ.
        out.color[3]=1.f;
        out.world[0]=x;out.world[1]=y;out.world[2]=z;
        out.surface=0.f;
    };
    for(std::size_t i=0;i+2<scene_.size();i+=3) {
        ColoredVertex vertices[3];
        for(unsigned j=0;j<3;++j) {
            const auto& v=scene_[i+j];
            project(v.x,v.y,v.z,v.rgb,vertices[j]);
            const float scale=northstarcpp_triangle_radiance_scale(v.rgb);
            for(unsigned k=0;k<3;++k)vertices[j].color[k]*=scale;
        }
        frame_vertices_.insert(frame_vertices_.end(),vertices,vertices+3);
    }
    static constexpr float corners[8][3]{
        {-1,-1,-1},{1,-1,-1},{1,1,-1},{-1,1,-1},
        {-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1}};
    static constexpr unsigned triangles[36]{
        0,1,2,0,2,3, 4,6,5,4,7,6, 0,4,5,0,5,1,
        1,5,6,1,6,2, 2,6,7,2,7,3, 3,7,4,3,4,0};
    static constexpr float cube_face_shade[6]{
        .74f,1.f,.60f,.82f,.95f,.68f};
    for(std::uint32_t i=0;i<frame.count;++i) {
        const auto& cube=frame.cubes[i];
        if(!std::isfinite(cube.size)||cube.size<=0.f)continue;
        auto const cube_first=static_cast<std::uint32_t>(frame_vertices_.size());
        const bool native_surface=!world_surface_ids_.empty() && world_surface_ids_[i]!=0;
        for(unsigned k=0;k<36;k+=3) {
            ColoredVertex vertices[3];
            const auto& one=corners[triangles[k]];
            const auto& two=corners[triangles[k+1]];
            const auto& three=corners[triangles[k+2]];
            // Same D3D12 authoring convention: cube base at y=cube.y,
            // row-major rotation and six face luminance coefficients.
            const unsigned face=one[1]==two[1]&&one[1]==three[1]?
                (one[1]>0.f?1u:0u):
                one[2]==two[2]&&one[2]==three[2]?
                (one[2]>0.f?4u:2u):(one[0]>0.f?3u:5u);
            const auto color=frame.selected==static_cast<int>(i)?
                0xffd474u:cube.rgb;
            for(unsigned j=0;j<3;++j) {
                const auto& p=corners[triangles[k+j]];
                const float scale_factor=cube.size*.5f;
                const float a=p[0]*scale_factor,b=p[1]*scale_factor,c=p[2]*scale_factor;
                const float x=(native_surface ? cube.x+cube.rotation[0]*a+cube.rotation[3]*b+cube.rotation[6]*c : cube.x+cube.rotation[0]*a+cube.rotation[1]*b+cube.rotation[2]*c);
                const float y=(native_surface ? cube.y+cube.rotation[1]*a+cube.rotation[4]*b+cube.rotation[7]*c : cube.y+cube.size*.5f+cube.rotation[3]*a+cube.rotation[4]*b+cube.rotation[5]*c);
                const float z=(native_surface ? cube.z+cube.rotation[2]*a+cube.rotation[5]*b+cube.rotation[8]*c : cube.z+cube.rotation[6]*a+cube.rotation[7]*b+cube.rotation[8]*c);
                project(x,y,z,color,vertices[j]);
                if(!native_surface) for(int channel=0;channel<3;++channel)
                    vertices[j].color[channel]*=cube_face_shade[face];
                vertices[j].surface=world_surface_ids_.empty()?0.f:
                    static_cast<float>(world_surface_ids_[i]);
            }
            frame_vertices_.insert(frame_vertices_.end(),vertices,vertices+3);
        }
        pick_cube_ranges_[i]={cube_first,
            static_cast<std::uint32_t>(frame_vertices_.size())-cube_first};
    }
}

} // namespace northstarcpp::render::vulkan

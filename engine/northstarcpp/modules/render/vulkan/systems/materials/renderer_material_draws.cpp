#include "renderer_private.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace northstarcpp::render::vulkan {

void Renderer::prepare_material_draws(const FrameProjection& projection) {
    material_frame_vertices_.clear();
    material_draws_.clear();
    translucent_vertices_scratch_.clear();
    if(material_sources_.empty())return;
    const float near_clip=projection.near_clip;
    for(std::size_t index=0;index<material_sources_.size();++index) {
        auto const& batch=material_sources_[index];
        const bool sky=(index==material_sky_index_);
        MaterialDraw draw{};
        draw.source_index=static_cast<std::uint32_t>(index);
        draw.is_sky=sky;
        draw.textures=material_sets_.at(index);
        draw.blend_mode=batch.blend_mode;
        auto& vertices=draw.blend_mode>=2u ?
            translucent_vertices_scratch_ : material_frame_vertices_;
        draw.first=static_cast<std::uint32_t>(vertices.size());
        // Render-provider-owned PSO override is looked up by explicit material ID.
        if(index<material_references_.size()) {
            auto it=hot_materials_.find(material_references_[index]);
            if(it!=hot_materials_.end() && it->second.installed_forward &&
               it->second.blend_mode==batch.blend_mode) {
                draw.pipeline=it->second.installed_forward;
                if(deferred_enabled_ && batch.blend_mode<2)
                    draw.gbuffer_pipeline=it->second.installed_gbuffer;
            }
        }
        if(!draw.pipeline)draw.pipeline=material_graph_pipeline(
            (sky && gpu_sky_uniforms_.flags[0]>.5f)?
                std::string("#define NS_GPU_SKY 1\n"):
                batch.variant_prefix,batch.blend_mode);
        if(deferred_enabled_ && batch.blend_mode<2)
            if(!draw.gbuffer_pipeline)draw.gbuffer_pipeline=material_graph_pipeline(
                (sky && gpu_sky_uniforms_.flags[0]>.5f)?
                    std::string("#define NS_GPU_SKY 1\n"):
                    batch.variant_prefix,batch.blend_mode,true);
        // GPU sky is a fullscreen background surface, not a physical mesh.
        // Dropping triangles whose vertices cross the near plane caused holes
        // that appeared/disappeared as the camera rotated. Six screen-space
        // vertices provide complete coverage at far depth, independently of
        // authored skydome size, winding or proximity to the camera.
        if(sky && gpu_sky_uniforms_.flags[0]>.5f) {
            constexpr std::array<std::array<float,2>,6> corners{{
                {{-1.f,-1.f}},{{-1.f,1.f}},{{1.f,-1.f}},
                {{1.f,-1.f}},{{-1.f,1.f}},{{1.f,1.f}}
            }};
            for(auto const& xy:corners) {
                MaterialClipVertex out{};
                out.clip[0]=xy[0];out.clip[1]=xy[1];
                out.clip[2]=.9999f;out.clip[3]=1.f;
                // Screen x/y -> camera-space ray -> world ray. Vulkan's
                // viewport has positive height and clip Y points down here.
                const float right=xy[0]*projection.aspect/projection.factor;
                const float vertical=-xy[1]/projection.factor;
                const float forward=projection.cp-vertical*projection.sp;
                const float up=vertical*projection.cp+projection.sp;
                out.world[0]=right*projection.cy+forward*projection.sy;
                out.world[1]=up;
                out.world[2]=-right*projection.sy+forward*projection.cy;
                out.uv[0]=xy[0]*.5f+.5f;
                out.uv[1]=xy[1]*.5f+.5f;
                // Sky-only interpolation channel: camera world origin.
                // The fragment shader uses it to keep 3D cloud patterns
                // stationary when the player traverses the scene.
                std::copy(projection.eye.begin(),projection.eye.end(),out.normal);
                std::memcpy(out.tint,batch.tint.data(),sizeof(out.tint));
                out.params[2]=1.f;
                vertices.push_back(out);
            }
            draw.count=6;
            material_draws_.push_back(draw);
            continue;
        }
        unsigned slots=0;
        for(unsigned slot=0;slot<NORTHSTARCPP_RENDER_MATERIAL_TEXTURE_SLOTS;++slot)
            if(!batch.textures[slot].empty())slots|=1u<<slot;
        if(!sky) {
            // Immutable-count, contiguous transform; avoid per-triangle inserts.
            auto const first=vertices.size(),count=batch.vertices.size();
            auto const max=max_material_vertex_bytes_/sizeof(MaterialClipVertex);
            if(first>max || count>max-first)throw std::runtime_error("Vulkan material vertex overflow");
            vertices.resize(first+count);
            for(std::size_t k=0;k<count;++k) {
                auto const& v=batch.vertices[k];
                auto& out=vertices[first+k];
                auto const c=projection.project(v.x,v.y,v.z,false);
                out.clip[0]=c.x;out.clip[1]=c.y;out.clip[2]=c.z;out.clip[3]=c.w;
                out.uv[0]=v.u;out.uv[1]=v.v;
                out.normal[0]=v.nx;out.normal[1]=v.ny;out.normal[2]=v.nz;
                std::memcpy(out.tint,batch.tint.data(),sizeof(out.tint));
                out.params[0]=batch.metallic;out.params[1]=batch.roughness;
                out.params[2]=batch.unlit?1.f:0.f;
                out.params[3]=static_cast<float>(slots);
                out.world[0]=v.x;out.world[1]=v.y;out.world[2]=v.z;
            }
            draw.count=static_cast<std::uint32_t>(count);
            if(draw.count)material_draws_.push_back(draw);
            continue;
        }
        for(std::size_t i=0;i+2<batch.vertices.size();i+=3) {
            MaterialClipVertex tri[3]{};
            // Non-sky triangles require primitive, not per-vertex, clipping.
            for(unsigned j=0;j<3;++j) {
                auto const& v=batch.vertices[i+j];
                auto const clip=projection.project(v.x,v.y,v.z,sky);
                auto& out=tri[j];
                out.clip[0]=clip.x;
                out.clip[1]=clip.y;
                out.clip[2]=clip.z;
                out.clip[3]=clip.w;
                out.uv[0]=v.u;out.uv[1]=v.v;
                out.normal[0]=v.nx;out.normal[1]=v.ny;out.normal[2]=v.nz;
                std::memcpy(out.tint,batch.tint.data(),sizeof(out.tint));
                out.params[0]=batch.metallic;out.params[1]=batch.roughness;
                out.params[2]=batch.unlit?1.f:0.f;
                out.params[3]=static_cast<float>(slots);
                out.world[0]=v.x;out.world[1]=v.y;out.world[2]=v.z;
            }
            if(sky) {
                // Source YDD UVs and geometry must remain intact. Clip the
                // view-space polygon against Vulkan's positive near plane,
                // interpolating its attributes before perspective division.
                // The far depth is constant, so sky never occludes geometry.
                auto interpolate=[](MaterialClipVertex const& a,
                                    MaterialClipVertex const& b,float t) {
                    MaterialClipVertex out{};
                    for(int k=0;k<4;++k) {
                        out.clip[k]=a.clip[k]+(b.clip[k]-a.clip[k])*t;
                        out.tint[k]=a.tint[k]+(b.tint[k]-a.tint[k])*t;
                        out.params[k]=a.params[k]+(b.params[k]-a.params[k])*t;
                    }
                    for(int k=0;k<2;++k)
                        out.uv[k]=a.uv[k]+(b.uv[k]-a.uv[k])*t;
                    for(int k=0;k<3;++k) {
                        out.normal[k]=a.normal[k]+
                            (b.normal[k]-a.normal[k])*t;
                        out.world[k]=a.world[k]+(b.world[k]-a.world[k])*t;
                    }
                    return out;
                };
                std::array<MaterialClipVertex,5> clipped{};
                unsigned count=0;
                constexpr unsigned triangle_vertices=3;
                for(unsigned j=0;j<triangle_vertices;++j) {
                    auto const& a=tri[(j+triangle_vertices-1)%triangle_vertices];
                    auto const& b=tri[j];
                    bool a_inside=a.clip[3]>near_clip*1.001f;
                    bool b_inside=b.clip[3]>near_clip*1.001f;
                    if(a_inside!=b_inside) {
                        float t=(near_clip*1.001f-a.clip[3])/
                            (b.clip[3]-a.clip[3]);
                        clipped[count++]=interpolate(a,b,std::clamp(t,0.f,1.f));
                    }
                    if(b_inside)clipped[count++]=b;
                }
                for(unsigned j=1;j+1<count;++j) {
                    vertices.push_back(clipped[0]);
                    vertices.push_back(clipped[j]);
                    vertices.push_back(clipped[j+1]);
                }
            } else
                vertices.insert(vertices.end(),
                                                 tri,tri+3);
        }
        draw.count=static_cast<std::uint32_t>(vertices.size())-
                   draw.first;
        if(draw.count)material_draws_.push_back(draw);
    }
    if (!translucent_vertices_scratch_.empty())
        append_translucent_material_draws();
}

void Renderer::append_translucent_material_draws()
{
    auto const& blended_vertices = translucent_vertices_scratch_;
    auto const max_vertices = max_material_vertex_bytes_ / sizeof(MaterialClipVertex);
    if (material_frame_vertices_.size() > max_vertices ||
        blended_vertices.size() > max_vertices - material_frame_vertices_.size())
        throw std::runtime_error("Vulkan transformed material buffer overflow");

    auto& triangles = translucent_triangles_scratch_;
    triangles.clear();
    auto& ordered_draws = translucent_draws_scratch_;
    ordered_draws.clear();
    for (std::uint32_t draw_id = 0; draw_id < material_draws_.size(); ++draw_id) {
        auto const& draw = material_draws_[draw_id];
        if (draw.blend_mode != 2u) {
            ordered_draws.push_back(draw);
            continue;
        }

        // clip.w already contains view-space distance.
        auto const last = draw.first + draw.count;
        for (auto first = draw.first; first + 2u < last; first += 3u) {
            auto const depth = (blended_vertices[first].clip[3] +
                blended_vertices[first + 1u].clip[3] +
                blended_vertices[first + 2u].clip[3]) / 3.f;
            triangles.emplace_back(depth, draw_id, first);
        }
    }
    sort_translucent_triangles(triangles, translucent_sort_scratch_);

    // Preserve contiguous runs of matching PSO/descriptor bindings while
    // appending the sorted alpha tail to the already prepared opaque prefix.
    auto const required = material_frame_vertices_.size() + blended_vertices.size();
    auto const capacity = material_frame_vertices_.capacity();
    if (required > capacity)
        material_frame_vertices_.reserve(std::max(required,
            std::min<std::size_t>(max_vertices, capacity + capacity / 2)));
    for (auto const& triangle : triangles) {
        auto const& source = material_draws_[triangle.draw_id];
        if (ordered_draws.empty() || ordered_draws.back().blend_mode != 2u ||
            ordered_draws.back().pipeline != source.pipeline ||
            ordered_draws.back().textures != source.textures) {
            auto next = source;
            next.first = static_cast<std::uint32_t>(material_frame_vertices_.size());
            next.count = 0;
            ordered_draws.push_back(next);
        }
        auto const first = blended_vertices.begin() + triangle.first;
        material_frame_vertices_.insert(material_frame_vertices_.end(), first, first + 3);
        ordered_draws.back().count += 3u;
    }
    material_draws_.swap(ordered_draws);
}

} // namespace northstarcpp::render::vulkan

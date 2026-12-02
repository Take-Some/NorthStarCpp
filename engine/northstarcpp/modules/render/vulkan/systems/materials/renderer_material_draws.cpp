#include "renderer_private.hpp"
#include "renderer_material_cpu_profile.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <type_traits>
#include <stdexcept>

namespace northstarcpp::render::vulkan {
namespace {

std::array<float,4> vertex_parameters(const MaterialSource& batch) {
    unsigned slots=0;
    for(std::size_t slot=0;slot<batch.textures.size();++slot)
        if(!batch.textures[slot].empty())slots|=1u<<slot;
    const auto cutoff=static_cast<std::uint32_t>(
        std::lround(std::clamp(batch.alpha_cutoff,0.f,1.f)*255.f));
    const auto flags=slots |
        (batch.blend_mode==1?1u<<5u:0u) |
        (cutoff<<6u) |
        (batch.shading_model<<14u);
    return {batch.metallic,batch.roughness,batch.unlit?1.f:0.f,float(flags)};
}

MaterialClipVertex project_vertex(const FrameProjection& projection,
                                 const NorthStarMaterialVertex& vertex,
                                 const std::array<float,4>& tint,
                                 const std::array<float,4>& params,
                                 bool sky) noexcept {
    const auto clip=projection.project(vertex.x,vertex.y,vertex.z,sky);
    return {{clip.x,clip.y,clip.z,clip.w},
            {vertex.u,vertex.v},{vertex.nx,vertex.ny,vertex.nz},
            {tint[0],tint[1],tint[2],tint[3]},
            {params[0],params[1],params[2],params[3]},
            {vertex.x,vertex.y,vertex.z}};
}

void append_gpu_sky(std::vector<MaterialClipVertex>& vertices,
                    const FrameProjection& projection, const MaterialSource& batch) {
    constexpr std::array<std::array<float,2>,6> corners{{
        {{-1.f,-1.f}},{{-1.f,1.f}},{{1.f,-1.f}},
        {{1.f,-1.f}},{{-1.f,1.f}},{{1.f,1.f}}
    }};
    for(const auto& xy:corners) {
        MaterialClipVertex out{};
        out.clip[0]=xy[0];out.clip[1]=xy[1];
        out.clip[2]=.9999f;out.clip[3]=1.f;
        // Vulkan's positive viewport height makes clip Y point down.
        const float right=xy[0]*projection.aspect/projection.factor;
        const float vertical=-xy[1]/projection.factor;
        const float forward=projection.cp-vertical*projection.sp;
        out.world[0]=right*projection.cy+forward*projection.sy;
        out.world[1]=vertical*projection.cp+projection.sp;
        out.world[2]=-right*projection.sy+forward*projection.cy;
        out.uv[0]=xy[0]*.5f+.5f;
        out.uv[1]=xy[1]*.5f+.5f;
        // Supply the camera origin for stationary world-space cloud patterns.
        std::copy(projection.eye.begin(),projection.eye.end(),out.normal);
        std::copy(batch.tint.begin(),batch.tint.end(),out.tint);
        out.params[2]=1.f;
        vertices.push_back(out);
    }
}

template<std::size_t N>
void interpolate(float (&out)[N], const float (&a)[N], const float (&b)[N], float t) {
    for(std::size_t i=0;i<N;++i)out[i]=a[i]+(b[i]-a[i])*t;
}

MaterialClipVertex interpolate_vertex(const MaterialClipVertex& a,
                                      const MaterialClipVertex& b,float t) {
    MaterialClipVertex out;
    interpolate(out.clip,a.clip,b.clip,t);
    interpolate(out.uv,a.uv,b.uv,t);
    interpolate(out.normal,a.normal,b.normal,t);
    interpolate(out.tint,a.tint,b.tint,t);
    interpolate(out.params,a.params,b.params,t);
    interpolate(out.world,a.world,b.world,t);
    return out;
}

void append_sky_dome(std::vector<MaterialClipVertex>& vertices,
                     const FrameProjection& projection, const MaterialSource& batch) {
    // Clip camera-relative triangles before perspective division while
    // retaining the authored UVs and keeping the sky at background depth.
    const auto params=vertex_parameters(batch);
    const float clip_near=projection.near_clip*1.001f;
    for(std::size_t i=0;i+2<batch.vertices.size();i+=3) {
        std::array<MaterialClipVertex,3> triangle;
        for(std::size_t j=0;j<triangle.size();++j)
            triangle[j]=project_vertex(projection,batch.vertices[i+j],batch.tint,params,true);

        std::array<MaterialClipVertex,4> clipped;
        unsigned count=0;
        const auto* a=&triangle.back();
        for(const auto& b:triangle) {
            const bool a_inside=a->clip[3]>clip_near;
            const bool b_inside=b.clip[3]>clip_near;
            if(a_inside!=b_inside) {
                const float t=(clip_near-a->clip[3])/(b.clip[3]-a->clip[3]);
                clipped[count++]=interpolate_vertex(*a,b,std::clamp(t,0.f,1.f));
            }
            if(b_inside)clipped[count++]=b;
            a=&b;
        }
        for(unsigned j=1;j+1<count;++j) {
            vertices.push_back(clipped[0]);
            vertices.push_back(clipped[j]);
            vertices.push_back(clipped[j+1]);
        }
    }
}

} // namespace

void Renderer::mark_material_vertices_dirty(std::size_t first,std::size_t end) {
    if(first==end)return;
    if(!material_upload_ranges_.empty() && material_upload_ranges_.back().end==first)
        material_upload_ranges_.back().end=end;
    else
        material_upload_ranges_.push_back({first,end});
}

void Renderer::prepare_material_draws(const FrameProjection& projection,bool reuse_vertices) {
    const bool previous_alpha_valid=translucent_cache_valid_;
    translucent_cache_valid_=false; // An interrupted preparation cannot reuse partial output.
    material_draws_.clear();
    material_upload_ranges_.clear();
    translucent_vertices_scratch_.clear();
    translucent_source_keys_scratch_.clear();
    if(!reuse_vertices)material_frame_vertices_.clear();
    projected_material_ranges_.resize(material_sources_.size());

    const auto max_vertices=max_material_vertex_bytes_/sizeof(MaterialClipVertex);
    // Resolve every alpha input before overwriting any of the preceding frame's
    // sorted tail. Opaque pose changes do not participate in this cache key.
    for(std::size_t index=0;index<material_sources_.size();++index) {
        const auto& batch=material_sources_[index];
        const bool sky=index==material_sky_index_;
        const bool gpu_sky=sky && gpu_sky_uniforms_.flags[0]>.5f;
        MaterialDraw draw{};
        draw.source_index=static_cast<std::uint32_t>(index);
        draw.is_sky=sky;
        draw.textures=material_sets_.at(index);
        draw.blend_mode=batch.blend_mode;
        const bool water_temporal=batch.shading_model==6u && batch.blend_mode>=2u &&
            water_history_views_[0]!=VK_NULL_HANDLE;

        // The dedicated water MRT signature must use its matching variant.
        if(!water_temporal && index<material_references_.size()) {
            const auto hot=hot_materials_.find(material_references_[index]);
            if(hot!=hot_materials_.end() && hot->second.installed_forward &&
               hot->second.blend_mode==batch.blend_mode) {
                draw.pipeline=hot->second.installed_forward;
                draw.gbuffer_pipeline=hot->second.installed_gbuffer;
            }
        }
        static const std::string gpu_sky_variant="#define NS_GPU_SKY 1\n";
        auto variant=gpu_sky ? gpu_sky_variant : batch.variant_prefix;
        if(water_temporal)variant="#define NS_WATER_TEMPORAL 1\n"+variant;
        if(!draw.pipeline)
            draw.pipeline=material_graph_pipeline(variant,batch.blend_mode);
        if(deferred_enabled_ && batch.blend_mode<2 && !draw.gbuffer_pipeline)
            draw.gbuffer_pipeline=material_graph_pipeline(variant,batch.blend_mode,true);
        material_draws_.push_back(draw);
        if(batch.blend_mode==2u) {
            translucent_source_keys_scratch_.push_back({draw.source_index,
                batch.vertex_revision,batch.vertices.size(),draw.pipeline,draw.gbuffer_pipeline,
                draw.textures,batch.tint,vertex_parameters(batch),draw.is_sky});
        }
    }
    const bool retain_alpha=previous_alpha_valid && reuse_vertices &&
        translucent_cache_pipeline_revision_==material_pipeline_revision_ &&
        translucent_source_keys_scratch_==translucent_cache_sources_ &&
        translucent_cache_first_<=material_frame_vertices_.size() &&
        translucent_cache_count_<=material_frame_vertices_.size()-translucent_cache_first_;
    bool alpha_displaced=false;
    auto prepare_direct_write=[&](std::size_t first,std::size_t end) {
        if(retain_alpha && !alpha_displaced && first<translucent_cache_first_+translucent_cache_count_ &&
           end>translucent_cache_first_) {
            // Prefix growth can overlap the old tail. Save it before the first
            // overlapping write; unchanged prefix sizes require no extra copy.
            const auto begin=material_frame_vertices_.begin()+translucent_cache_first_;
            translucent_vertices_scratch_.assign(begin,begin+translucent_cache_count_);
            alpha_displaced=true;
        }
        if(material_frame_vertices_.size()<end)material_frame_vertices_.resize(end);
    };

    std::size_t direct_end=0,draw_count=0;
    for(std::size_t index=0;index<material_sources_.size();++index) {
        const auto& batch=material_sources_[index];
        auto& cached=projected_material_ranges_[index];
        auto draw=material_draws_[index];
        const bool sorted_alpha=batch.blend_mode==2u;
        if(retain_alpha && sorted_alpha) {cached={};continue;}
        auto& vertices=sorted_alpha ? translucent_vertices_scratch_ : material_frame_vertices_;
        const std::size_t first=sorted_alpha ? vertices.size() : direct_end;
        draw.first=static_cast<std::uint32_t>(first);
        std::size_t end=first;
        if(draw.is_sky) {
            // Never truncate the retained alpha tail to append the sky.
            material_sky_vertices_scratch_.clear();
            if(gpu_sky_uniforms_.flags[0]>.5f)
                append_gpu_sky(material_sky_vertices_scratch_,projection,batch);
            else append_sky_dome(material_sky_vertices_scratch_,projection,batch);
            if(first>max_vertices || material_sky_vertices_scratch_.size()>max_vertices-first)
                throw std::runtime_error("Vulkan material sky vertex overflow");
            end=first+material_sky_vertices_scratch_.size();
            if(sorted_alpha) {if(vertices.size()<end)vertices.resize(end);}
            else prepare_direct_write(first,end);
            std::copy(material_sky_vertices_scratch_.begin(),material_sky_vertices_scratch_.end(),
                      vertices.begin()+first);
            cached={};
        } else {
            const auto count=batch.vertices.size();
            if(first>max_vertices || count>max_vertices-first)
                throw std::runtime_error("Vulkan material vertex overflow");
            end=first+count;
            const bool retained=reuse_vertices && !sorted_alpha &&
                cached.revision==batch.vertex_revision &&
                cached.first==first && cached.count==count;
            if(!retained) {
                if(sorted_alpha) {if(vertices.size()<end)vertices.resize(end);}
                else prepare_direct_write(first,end);
                const auto params=vertex_parameters(batch);
                MaterialCpuTimer project_timer(sorted_alpha?MaterialCpuPhase::alpha_project:
                    MaterialCpuPhase::opaque_project,0,count);
                std::transform(batch.vertices.begin(),batch.vertices.end(),vertices.begin()+first,
                    [&](const auto& vertex) {
                        return project_vertex(projection,vertex,batch.tint,params,false);
                    });
            }
            cached=sorted_alpha ? ProjectedMaterialRange{} :
                ProjectedMaterialRange{batch.vertex_revision,first,count};
            if(!sorted_alpha && !retained)mark_material_vertices_dirty(first,end);
        }
        if(!sorted_alpha) {
            direct_end=end;
            if(draw.is_sky)mark_material_vertices_dirty(first,end);
        }
        draw.count=static_cast<std::uint32_t>(end-first);
        if(draw.count)material_draws_[draw_count++]=draw;
    }
    material_draws_.resize(draw_count);

    if(retain_alpha) {
        auto& profile=material_cpu_profile();
        if(profile.enabled)profile.alpha_reused_vertices+=translucent_cache_count_;
        if(direct_end>max_vertices || translucent_cache_count_>max_vertices-direct_end)
            throw std::runtime_error("Vulkan retained alpha vertex overflow");
        const auto required=direct_end+translucent_cache_count_;
        if(material_frame_vertices_.size()<required)material_frame_vertices_.resize(required);
        if(alpha_displaced) {
            std::copy(translucent_vertices_scratch_.begin(),translucent_vertices_scratch_.end(),
                      material_frame_vertices_.begin()+direct_end);
        } else if(direct_end!=translucent_cache_first_) {
            static_assert(std::is_trivially_copyable_v<MaterialClipVertex>);
            std::memmove(material_frame_vertices_.data()+direct_end,
                material_frame_vertices_.data()+translucent_cache_first_,
                translucent_cache_count_*sizeof(MaterialClipVertex));
        }
        material_frame_vertices_.resize(required);
        for(auto& draw:translucent_cached_draws_) {
            draw.first=static_cast<std::uint32_t>(direct_end+(draw.first-translucent_cache_first_));
            material_draws_.push_back(draw);
        }
        if(alpha_displaced || direct_end!=translucent_cache_first_)
            mark_material_vertices_dirty(direct_end,required);
        translucent_cache_first_=direct_end;
        translucent_cache_valid_=true;
        return;
    }

    material_frame_vertices_.resize(direct_end);
    if(!translucent_vertices_scratch_.empty()) {
        append_translucent_material_draws(); // Preserve the exact generic alpha ordering.
        mark_material_vertices_dirty(direct_end,material_frame_vertices_.size());
    }
    translucent_cache_sources_.swap(translucent_source_keys_scratch_);
    translucent_cached_draws_.clear();
    for(const auto& draw:material_draws_)
        if(draw.blend_mode==2u)translucent_cached_draws_.push_back(draw);
    translucent_cache_first_=direct_end;
    translucent_cache_count_=material_frame_vertices_.size()-direct_end;
    translucent_cache_pipeline_revision_=material_pipeline_revision_;
    translucent_cache_valid_=translucent_cache_count_>0;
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
    {
        MaterialCpuTimer sort_timer(MaterialCpuPhase::alpha_sort);
        sort_translucent_triangles(triangles, translucent_sort_scratch_);
    }

    // Preserve contiguous runs of matching PSO/descriptor bindings while
    // appending the sorted alpha tail to the already prepared opaque prefix.
    auto const required = material_frame_vertices_.size() + blended_vertices.size();
    auto const capacity = material_frame_vertices_.capacity();
    if (required > capacity)
        material_frame_vertices_.reserve(std::max(required,
            std::min<std::size_t>(max_vertices, capacity + capacity / 2)));
    MaterialCpuTimer reorder_timer(MaterialCpuPhase::alpha_reorder);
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

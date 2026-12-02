// Provider-neutral validation and immutable compute input packing.
// No backend objects or borrowed source pointers survive registration.
#pragma once
#include <northstarcpp/render_deformation_api.h>
#include <array>
#include <vector>
#include <unordered_set>
#include <cmath>
#include <stdexcept>
#include <cstdint>
namespace northstarcpp::render::deformation {
struct Input {float p[4],n[4];uint32_t j[8];float w[8];};
struct Settings {uint32_t start,count,vertices,groups;float offset,stretch;uint32_t pad[2];};
static_assert(sizeof(Input)==96&&sizeof(Settings)==32);
struct Prepared {std::vector<Input> input;std::vector<std::array<float,2>> uv;};
inline void range(NorthStarDeformRange r,uint32_t size){
    if(r.start>size||r.count>size-r.start)throw std::invalid_argument("Invalid resident range");
}
inline Prepared prepare_skin(NorthStarResidentSkinMesh const& m){
    if(!m.mesh_key||!m.vertices||!m.indices||!m.sections||!m.vertex_count||
       m.vertex_count>4194240||!m.joint_count||m.joint_count>4096||
       !m.index_count||m.index_count%3||!m.section_count)
        throw std::invalid_argument("Invalid resident skin mesh");
    Prepared p;p.input.resize(m.vertex_count);p.uv.resize(m.vertex_count);
    for(uint32_t i=0;i<m.vertex_count;++i){
        auto const& v=m.vertices[i];auto& q=p.input[i];q={};
        q.p[0]=v.x;q.p[1]=v.y;q.p[2]=v.z;q.p[3]=1;
        q.n[0]=v.nx;q.n[1]=v.ny;q.n[2]=v.nz;p.uv[i]={v.u,v.v};
        for(float f:{v.x,v.y,v.z,v.nx,v.ny,v.nz,v.u,v.v})
            if(!std::isfinite(f))throw std::invalid_argument("Nonfinite resident skin vertex");
        float sum=0;for(unsigned k=0;k<8;++k){
            q.j[k]=v.joints[k];q.w[k]=v.weights[k];
            if(!std::isfinite(q.w[k])||q.w[k]<0||(q.w[k]>0&&q.j[k]>=m.joint_count))
                throw std::invalid_argument("Resident skin weights");
            sum+=q.w[k];
        }
        if(std::abs(sum-1.f)>.01f)throw std::invalid_argument("Resident skin weight total");
    }
    for(uint32_t i=0;i<m.index_count;++i)if(m.indices[i]>=m.vertex_count)
        throw std::invalid_argument("Resident skin index");
    auto unit=[](float f){return std::isfinite(f)&&f>=0&&f<=1;};
    for(uint32_t i=0;i<m.section_count;++i){
        auto const& s=m.sections[i];range({s.first_index,s.index_count},m.index_count);
        const bool wetness=s.material.blend_mode==2&&
            northstar_material_shading_model(s.material.material.reserved)==5u;
        if(!s.index_count||s.index_count%3||(s.material.blend_mode>1&&!wetness)||
           s.material.graph_hlsl_bytes||s.material.opacity!=1.f||!unit(s.material.alpha_cutoff))
            throw std::invalid_argument("Resident skin material policy");
        for(float f:s.material.material.base_color)if(!unit(f))throw std::invalid_argument("Resident skin tint");
        if(!unit(s.material.material.roughness)||!unit(s.material.material.metallic))
            throw std::invalid_argument("Resident skin PBR");
    }
    return p;
}
inline NorthStarDeformMesh skin_mesh_view(NorthStarResidentSkinMesh const& s,std::vector<NorthStarDeformSection>& sections){
    sections.reserve(s.section_count);
    for(uint32_t i=0;i<s.section_count;++i)sections.push_back({s.sections[i].first_index,s.sections[i].index_count,s.sections[i].material.material});
    NorthStarDeformMesh m{};m.mesh_key=s.mesh_key;m.vertices=s.vertices;m.vertex_count=s.vertex_count;m.joint_count=s.joint_count;
    m.indices=s.indices;m.index_count=s.index_count;m.sections=sections.data();m.section_count=s.section_count;return m;
}
inline Prepared prepare(NorthStarDeformMesh const& m){
    if(!m.mesh_key||!m.vertices||!m.indices||!m.sections||!m.groups||!m.members||!m.edges||!m.colors||!m.vertex_group||!m.adjacency||!m.faces||!m.triangles||
       !m.vertex_count||m.vertex_count>4194240||!m.joint_count||m.joint_count>4096||!m.index_count||m.index_count%3||!m.section_count||!m.group_count||!m.color_count||!m.edge_count)
        throw std::invalid_argument("Invalid resident mesh");
    Prepared p;p.input.resize(m.vertex_count);p.uv.resize(m.vertex_count);
    for(uint32_t i=0;i<m.vertex_count;++i){
        auto const& v=m.vertices[i];auto& q=p.input[i];q={};q.p[0]=v.x;q.p[1]=v.y;q.p[2]=v.z;q.p[3]=1;q.n[0]=v.nx;q.n[1]=v.ny;q.n[2]=v.nz;p.uv[i]={v.u,v.v};
        for(float f:{v.x,v.y,v.z,v.nx,v.ny,v.nz,v.u,v.v})if(!std::isfinite(f))throw std::invalid_argument("Nonfinite resident vertex");
        float sum=0;for(unsigned k=0;k<8;++k){q.j[k]=v.joints[k];q.w[k]=v.weights[k];if(!std::isfinite(q.w[k])||q.w[k]<0||(q.w[k]>0&&q.j[k]>=m.joint_count))throw std::invalid_argument("Resident weights");sum+=q.w[k];}
        if(std::abs(sum-1.f)>.01f)throw std::invalid_argument("Resident weight total");
        auto g=m.vertex_group[i];if(g!=UINT32_MAX&&g>=m.group_count)throw std::invalid_argument("Resident vertex group");
        range(m.adjacency[i],m.face_count);
    }
    for(uint32_t i=0;i<m.index_count;++i)if(m.indices[i]>=m.vertex_count)throw std::invalid_argument("Resident index");
    for(uint32_t i=0;i<m.group_count;++i){range(m.groups[i],m.member_count);if(!m.groups[i].count)throw std::invalid_argument("Empty group");}
    for(uint32_t i=0;i<m.member_count;++i)if(m.members[i]>=m.vertex_count)throw std::invalid_argument("Resident member");
    for(uint32_t i=0;i<m.face_count;++i)if(m.faces[i]>=m.triangle_count)throw std::invalid_argument("Resident face");
    for(uint32_t i=0;i<m.triangle_count;++i){auto t=m.triangles[i];if(t.a>=m.vertex_count||t.b>=m.vertex_count||t.c>=m.vertex_count)throw std::invalid_argument("Resident triangle");}
    uint32_t cursor=0;
    for(uint32_t i=0;i<m.color_count;++i){
        auto c=m.colors[i];range(c,m.edge_count);if(c.start!=cursor||!c.count)throw std::invalid_argument("Resident color partition");cursor+=c.count;
        std::unordered_set<uint32_t> used;
        for(uint32_t k=c.start;k<cursor;++k){auto e=m.edges[k];if(e.a>=m.group_count||e.b>=m.group_count||!std::isfinite(e.rest)||e.rest<=0||!used.insert(e.a).second||!used.insert(e.b).second)throw std::invalid_argument("Conflicting resident edges");}
    }
    if(cursor!=m.edge_count)throw std::invalid_argument("Incomplete resident color partition");
    for(uint32_t i=0;i<m.section_count;++i){
        auto const& s=m.sections[i];range({s.first_index,s.index_count},m.index_count);
        if(!s.index_count||s.index_count%3)throw std::invalid_argument("Resident section");
        auto unit=[](float f){return std::isfinite(f)&&f>=0&&f<=1;};
        for(float f:s.material.base_color)if(!unit(f))throw std::invalid_argument("Resident material");
        if(!unit(s.material.roughness)||!unit(s.material.metallic))throw std::invalid_argument("Resident PBR");
    }
    return p;
}
inline void validate_pose(NorthStarDeformPose const& p,uint32_t joints){
    if(!p.palette||p.joint_count!=joints||!p.entity_id)throw std::invalid_argument("Invalid resident pose");
    for(uint32_t k=0;k<p.joint_count*16;++k)if(!std::isfinite(p.palette[k]))throw std::invalid_argument("Invalid resident palette");
    for(float f:p.world)if(!std::isfinite(f))throw std::invalid_argument("Invalid resident transform");
}
inline uint64_t source_bytes(NorthStarDeformMesh const& m){
    return uint64_t(m.vertex_count)*(96+8+4+8)+uint64_t(m.index_count)*4+uint64_t(m.group_count)*8+uint64_t(m.member_count)*4+uint64_t(m.edge_count)*16+uint64_t(m.color_count)*8+uint64_t(m.face_count)*4+uint64_t(m.triangle_count)*16;
}
}

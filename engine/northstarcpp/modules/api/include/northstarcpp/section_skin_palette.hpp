#pragma once
#include <northstarcpp/native_model.hpp>
#include <northstarcpp/render_skinning_api.h>
#include <cmath>
#include <optional>
#include <stdexcept>
namespace northstarcpp::deformation {
struct CompactSkinSection {
    std::vector<std::uint32_t> global_joints;
    std::vector<NorthStarSkinMaterialVertex> vertices;
};
using CompactSkinSections=std::vector<CompactSkinSection>;
// Provider v1 keeps a per-draw cap, not a total skeleton cap. Never truncate.
inline std::optional<CompactSkinSections> compact_skin_sections(
    MeshAsset const& mesh,std::vector<SkinWeights> const& weights,
    std::size_t joint_count,std::vector<std::uint8_t> const* mask=nullptr)
{
    if(joint_count==0 || joint_count>4096 || weights.size()!=mesh.vertices.size() ||
       (mask && mask->size()!=mesh.vertices.size()) || mesh.sections.empty())
        throw std::invalid_argument("Invalid section palette input");
    CompactSkinSections out;out.reserve(mesh.sections.size());
    for(auto const& sec:mesh.sections) {
        if(sec.first_index>mesh.indices.size() ||
           sec.index_count>mesh.indices.size()-sec.first_index || sec.index_count%3)
            throw std::invalid_argument("Invalid section index range");
        CompactSkinSection part;
        std::vector<int> remap(joint_count,-1);
        part.vertices.reserve(sec.index_count);
        for(std::size_t k=sec.first_index;k<sec.first_index+sec.index_count;k+=3) {
            auto a=mesh.indices[k],b=mesh.indices[k+1],c=mesh.indices[k+2];
            if(a>=weights.size()||b>=weights.size()||c>=weights.size())
                throw std::invalid_argument("Invalid skin triangle");
            if(mask&&(!(*mask)[a]||!(*mask)[b]||!(*mask)[c]))continue;
            for(auto i:{a,b,c}){
                auto const& v=mesh.vertices[i];auto const& skin=weights[i];
                NorthStarSkinMaterialVertex out_v{};
                out_v.x=v.position.x;out_v.y=v.position.y;out_v.z=v.position.z;
                out_v.nx=v.normal.x;out_v.ny=v.normal.y;out_v.nz=v.normal.z;
                out_v.u=v.u;out_v.v=v.v;
                float total=0.f;
                for(unsigned j=0;j<8;++j){
                    float w=skin.weights[j];auto id=skin.joints[j];
                    if(!std::isfinite(w)||w<0.f)throw std::invalid_argument("Invalid skin weight");
                    if(w==0.f)continue;
                    if(id>=joint_count)throw std::invalid_argument("Invalid skin joint");
                    if(remap[id]<0){
                        if(part.global_joints.size()>=NORTHSTARCPP_SKIN_MAX_JOINTS)
                            return std::nullopt;
                        remap[id]=static_cast<int>(part.global_joints.size());
                        part.global_joints.push_back(id);
                    }
                    out_v.joints[j]=static_cast<std::uint16_t>(remap[id]);out_v.weights[j]=w;total+=w;
                }
                if(std::abs(total-1.f)>.01f)throw std::invalid_argument("Invalid total skin weight");
                part.vertices.push_back(out_v);
            }
        }
        out.push_back(std::move(part));
    }
    return out;
}
inline void gather_section_palette(std::vector<math::float4x4>& output,
    std::vector<math::float4x4> const& full,CompactSkinSection const& part)
{
    output.resize(part.global_joints.size());
    for(std::size_t i=0;i<output.size();++i){
        auto id=part.global_joints[i];
        if(id>=full.size())throw std::invalid_argument("Invalid section palette source");
        output[i]=full[id];
    }
}
}

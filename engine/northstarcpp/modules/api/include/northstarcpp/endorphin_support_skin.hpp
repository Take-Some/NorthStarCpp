#pragma once
#include <northstarcpp/endorphin_rig_profile.hpp>
#include <northstarcpp/mesh_asset.hpp>
#include <northstarcpp/character.hpp>
#include <map>
#include <tuple>
namespace northstarcpp::endorphin {
struct SupportSkinFitReport {std::size_t sections=0,vertices=0,changed=0;};
inline float skin_smooth(float lo,float hi,float x){
    const float t=std::clamp((x-lo)/(hi-lo),0.f,1.f);
    return t*t*(3.f-2.f*t);
}
// Explicit, cached corrective skin weighting for fitted garments. Bind
// geometry and authored support chains determine where blending is valid.
// No runtime bone names, mesh position writes, or source YDD modifications.
inline std::optional<SupportSkinFitReport> fit_support_skin(
    Skeleton const& skeleton,RigProfile const& profile,MeshAsset const& mesh,
    math::float4x4 const& mesh_to_skeleton,std::vector<SkinWeights>& weights,bool distal_v2=true){
    if(!valid_profile(skeleton,profile)||weights.size()!=mesh.vertices.size())return std::nullopt;
    SupportSkinFitReport report;
    if(profile.skin_fit_sections.empty())return report;
    SkeletonPose bind(skeleton);
    struct Chain {
        std::array<uint32_t,3> joints{};
        uint32_t pelvis=0;
        math::float3 hip,axis,ankle,toe_axis{0,0,0};
        uint32_t toe=no_segment;
        float toe_length=0;
        float knee=0,foot=0;
    };
    std::vector<Chain> chains;
    for(auto l:profile.support_limbs){
        Chain c;
        c.joints={profile.bodies[l.proximal].joint,profile.bodies[l.intermediate].joint,
            profile.bodies[l.terminal].joint};
        if(profile.bodies[l.proximal].parent==no_segment)return std::nullopt;
        c.pelvis=profile.bodies[profile.bodies[l.proximal].parent].joint;
        auto at=[&](unsigned i){return bind.joints_world()[c.joints[i]].transform_position({0,0,0});};
        c.hip=at(0);auto h=at(2)-c.hip;const float d=h.magnitude();
        if(!std::isfinite(d)||d<.15f||d>3.f)return std::nullopt;
        c.axis=h*(1.f/d);c.knee=(at(1)-c.hip).dot_product(c.axis);c.foot=d;c.ankle=at(2);
        for(uint32_t j=0;j<skeleton.joints.size();++j)
            if(skeleton.joints[j].parent==int(c.joints[2])&&
               (skeleton.joints[j].name.find("Toe")!=std::string::npos||skeleton.joints[j].name.find("toe")!=std::string::npos)){
                auto delta=bind.joints_world()[j].transform_position({0,0,0})-c.ankle;
                float l=delta.magnitude();
                if(l>.025f&&l<.35f){c.toe=j;c.toe_axis=delta*(1.f/l);c.toe_length=l;break;}
            }
        if(c.knee<.08f||c.foot-c.knee<.08f)return std::nullopt;
        chains.push_back(c);
    }
    std::vector<uint8_t> selected(weights.size(),0);
    for(auto const& section:mesh.sections){
        bool wanted=std::find(profile.skin_fit_sections.begin(),profile.skin_fit_sections.end(),
            section.name)!=profile.skin_fit_sections.end();
        if(wanted)++report.sections;
        if(section.first_index>mesh.indices.size()||
           section.index_count>mesh.indices.size()-section.first_index)return std::nullopt;
        for(std::size_t j=section.first_index;j<section.first_index+section.index_count;++j){
            auto v=mesh.indices[j];if(v>=weights.size())return std::nullopt;
            const bool boot=section.name.rfind("shoes_boots_",0)==0||section.name.rfind("boots_",0)==0;
            selected[v]|=wanted?(distal_v2&&boot?4:1):2;
        }
    }
    if(report.sections!=profile.skin_fit_sections.size())return std::nullopt;
    auto output=weights;
    if(chains.empty()||chains.size()>2)return std::nullopt;
    if(chains.size()==2&&chains[0].pelvis!=chains[1].pelvis)return std::nullopt;
    // A continuous partition of unity around the two support chains.
    // Unlike argmax of imported weights, it has no discontinuity at the crotch.
    math::float3 across{1,0,0},mid=chains[0].hip;
    float half_width=.05f;
    if(chains.size()==2){
        auto d=chains[1].hip-chains[0].hip;
        half_width=std::clamp(d.magnitude()*.32f,.025f,.12f);
        across=math::normalize_safe(d,{1,0,0});
        mid=(chains[0].hip+chains[1].hip)*.5f;
    }
    for(std::size_t i=0;i<weights.size();++i)if(selected[i]==1||selected[i]==4){
        ++report.vertices;
        auto const& vertex=mesh.vertices[i].position;
        auto point=mesh_to_skeleton.transform_position({vertex.x,vertex.y,vertex.z});
        if(!point.valid())return std::nullopt;
        float width=half_width;
        if(selected[i]==4&&chains.size()==2){
            float depth=.5f*((point-chains[0].hip).dot_product(chains[0].axis)+(point-chains[1].hip).dot_product(chains[1].axis));
            float knee=.5f*(chains[0].knee+chains[1].knee);
            // Blend across the pelvis only. Below the knee, opposite leg
            // weights create severe cross-leg pulls during gait.
            width=half_width*(1.f-skin_smooth(.28f*knee,.92f*knee,depth))+.003f;
        }
        const float side=chains.size()==2?skin_smooth(-width,width,
            (point-mid).dot_product(across)):0.f;
        std::array<std::pair<uint16_t,float>,8> merged{};unsigned count=0;
        auto add=[&](uint16_t joint,float w){
            if(w<=1.e-7f)return;
            for(unsigned n=0;n<count;++n)if(merged[n].first==joint){merged[n].second+=w;return;}
            merged[count++]={joint,w};
        };
        for(unsigned k=0;k<chains.size();++k){
            auto const& c=chains[k];const float axial=(point-c.hip).dot_product(c.axis);
            const float share=k==0?1.f-side:side;
            const float hip=skin_smooth(-.18f*c.knee,.36f*c.knee,axial);
            const float kw=.37f*c.knee,aw=.19f*(c.foot-c.knee);
            const float knee=skin_smooth(c.knee-kw,c.knee+kw,axial);
            const float foot=skin_smooth(c.foot-aw,c.foot+aw,axial);
            if(selected[i]==4){
                // Boots must never be weighted to the pelvis. Smoothly
                // attach the shaft to calf/ankle and toe-cap to toe joint.
                float ankle=skin_smooth(c.foot-aw,c.foot+aw,axial);
                float toe=0.f;
                if(c.toe!=no_segment)
                    toe=skin_smooth(c.toe_length*.60f,c.toe_length*1.20f,
                        (point-c.ankle).dot_product(c.toe_axis));
                add(uint16_t(c.joints[1]),share*(1.f-ankle));
                add(uint16_t(c.joints[2]),share*ankle*(1.f-toe));
                if(c.toe!=no_segment)add(uint16_t(c.toe),share*ankle*toe);
                continue;
            }
            add(uint16_t(c.pelvis),share*(1.f-hip));
            add(uint16_t(c.joints[0]),share*hip*(1.f-knee));
            add(uint16_t(c.joints[1]),share*hip*knee*(1.f-foot));
            add(uint16_t(c.joints[2]),share*hip*knee*foot);
        }
        SkinWeights next{};float total=0;
        for(unsigned k=0;k<count;++k){
            next.joints[k]=merged[k].first;next.weights[k]=merged[k].second;total+=merged[k].second;
        }
        if(!std::isfinite(total)||total<=0.f)return std::nullopt;
        for(auto& w:next.weights)w/=total;
        output[i]=next;++report.changed;
    }
    // Weld only the weight field, not geometry or UVs. Coincident vertices
    // of the fitted garment must follow the same physical deformation.
    std::map<std::tuple<long long,long long,long long,uint8_t>,std::size_t> seam;
    for(std::size_t i=0;i<weights.size();++i)if(selected[i]==1||selected[i]==4){
        auto const p=mesh.vertices[i].position;
        auto key=std::make_tuple(std::llround(p.x*100000.f),
            std::llround(p.y*100000.f),std::llround(p.z*100000.f),selected[i]);
        auto [it,inserted]=seam.emplace(key,i);
        if(!inserted)output[i]=output[it->second];
    }
    weights.swap(output);return report;
}
}

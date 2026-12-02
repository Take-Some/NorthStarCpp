#pragma once
#include <northstarcpp/endorphin_rig_profile.hpp>
namespace northstarcpp::endorphin {
struct SegmentFit {math::float3 center{0,0,0},axis{0,1,0},plane{1,0,0};float half_length=.05f;};
inline std::vector<SegmentFit> fit_segments(Skeleton const& s,
        std::vector<BodyBinding> const& bodies) {
    if(!valid_bindings(s,bodies)||s.inverse_bind.size()!=s.joints.size())return {};
    SkeletonPose bind(s);
    auto const& g=bind.joints_world();
    auto pos=[&](unsigned i){return g[i].transform_position({0,0,0});};
    std::vector<SegmentFit> out;
    for(std::size_t i=0;i<bodies.size();++i){
        auto const& b=bodies[i];auto origin=pos(b.joint);
        math::float3 span{0,0,0};float best=0;
        for(std::size_t j=i+1;j<bodies.size();++j)if(bodies[j].parent==i){
            auto v=pos(bodies[j].joint)-origin;float length=v.magnitude();
            if(length>best){best=length;span=v;}
        }
        if(best<.015f&&i){
            span=origin-pos(bodies[b.parent].joint);best=span.magnitude();
            if(best>.015f)span=span*(std::min(best*.30f,b.half_length+b.radius)/best);
        }
        math::float4x4 inv;if(!inv.try_invert(g[b.joint]))return {};
        auto local=inv.transform_direction(span);float length=local.magnitude();
        SegmentFit f;f.half_length=b.half_length;
        if(std::isfinite(length)&&length>.015f){
            f.axis=local*(1.f/length);f.center=local*.5f;
            f.half_length=std::clamp(length*.5f-b.radius,.005f,.9f);
        }
        // A bend plane is defined by the incoming/outgoing span when
        // non-collinear. Straight joints use a deterministic local basis.
        math::float3 ref{1,0,0};
        if(i)ref=inv.transform_direction(origin-pos(bodies[b.parent].joint));
        auto projected=ref-f.axis*ref.dot_product(f.axis);
        if(projected.magnitude()<.005f){
            ref=std::abs(f.axis.x)<.8f?math::float3{1,0,0}:math::float3{0,0,1};
            projected=ref-f.axis*ref.dot_product(f.axis);
        }
        f.plane=math::normalize_safe(projected,{1,0,0});
        if(!f.center.valid()||!f.axis.valid()||!f.plane.valid())return {};
        out.push_back(f);
    }
    return out;
}
// Skeleton-only fallback, not anatomical classification or mesh fitting.
inline std::optional<RigProfile> infer_rig_profile(Skeleton const& s,float mass=65.f) {
    if(s.joints.size()<2||s.joints.size()>4096||s.inverse_bind.size()!=s.joints.size()||
       !std::isfinite(mass)||mass<4||mass>200)return std::nullopt;
    for(std::size_t i=0;i<s.joints.size();++i)
        if(i==0?s.joints[i].parent!=-1:(s.joints[i].parent<0||std::size_t(s.joints[i].parent)>=i))return std::nullopt;
    SkeletonPose pose(s);auto const& g=pose.joints_world();
    auto pos=[&](std::size_t i){return g[i].transform_position({0,0,0});};
    std::vector<float> lengths(s.joints.size());
    std::vector<std::size_t> candidates;
    for(std::size_t i=1;i<lengths.size();++i){
        float l=(pos(i)-pos(s.joints[i].parent)).magnitude();
        if(!std::isfinite(l)||l>3.f)return std::nullopt;
        lengths[i]=l;if(l>=.075f)candidates.push_back(i);
    }
    std::stable_sort(candidates.begin(),candidates.end(),[&](auto a,auto b){return lengths[a]>lengths[b];});
    if(candidates.size()>NORTHSTARCPP_RAGDOLL_MAX_PARTS-1)candidates.resize(NORTHSTARCPP_RAGDOLL_MAX_PARTS-1);
    candidates.push_back(0);std::sort(candidates.begin(),candidates.end());
    if(candidates.size()<2)return std::nullopt;
    RigProfile p;p.joint_count=static_cast<uint32_t>(s.joints.size());p.topology=topology_signature(s);p.fit_geometry=true;
    std::vector<uint32_t> selected(s.joints.size(),no_segment);
    std::vector<float> weights;float total=0;
    for(auto index:candidates){
        BodyBinding b;b.joint=uint32_t(index);
        if(index){
            auto parent=uint32_t(s.joints[index].parent);
            while(selected[parent]==no_segment)parent=uint32_t(s.joints[parent].parent);
            b.parent=selected[parent];
        }
        float span=lengths[index];
        for(std::size_t j=index+1;j<lengths.size();++j)if(s.joints[j].parent==int(index))span=std::max(span,lengths[j]);
        b.radius=std::clamp(span*.18f,.035f,.18f);b.half_length=std::clamp(span*.5f-b.radius,.005f,.6f);
        float w=b.radius*b.radius*(2*b.half_length+4*b.radius/3);weights.push_back(w);total+=w;
        selected[index]=uint32_t(p.bodies.size());p.bodies.push_back(b);
    }
    float reserve=.1f*float(p.bodies.size());
    if(total<=0||mass<=reserve)return std::nullopt;
    for(std::size_t i=0;i<p.bodies.size();++i)p.bodies[i].mass=.1f+(mass-reserve)*weights[i]/total;
    if(!valid_profile(s,p))return std::nullopt;return p;
}
}

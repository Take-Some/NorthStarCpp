#pragma once
#include <northstarcpp/endorphin_rig_fit.hpp>
#include <northstarcpp/mesh_asset.hpp>
#include <northstarcpp/character.hpp>
namespace northstarcpp::endorphin {
struct MeshFitResult {
    std::vector<SegmentFit> segments;
    std::vector<float> radii;
    std::vector<unsigned> samples;
};
// Fit declared support chains in metric bind space. A vertex belongs to
// the nearest selected ancestor of its skin influences, not a bone name.
inline std::optional<MeshFitResult> fit_support_mesh(
    Skeleton const& skeleton,RigProfile const& profile,MeshAsset const& mesh,
    std::vector<SkinWeights> const& weights,math::float4x4 const& mesh_to_skeleton){
    if(mesh.vertices.size()!=weights.size()||mesh.vertices.size()>2000000||
       !valid_profile(skeleton,profile))return std::nullopt;
    MeshFitResult out;out.segments=fit_segments(skeleton,profile.bodies);
    if(out.segments.size()!=profile.bodies.size())return std::nullopt;
    const auto n=out.segments.size();
    out.samples.resize(n);out.radii.reserve(n);
    std::vector<int> owner(skeleton.joints.size(),-1);
    for(std::size_t i=0;i<n;++i){owner[profile.bodies[i].joint]=int(i);out.radii.push_back(profile.bodies[i].radius);}
    for(std::size_t i=0;i<owner.size();++i)
        if(owner[i]<0&&skeleton.joints[i].parent>=0)owner[i]=owner[skeleton.joints[i].parent];
    std::vector<bool> wanted(n,false),terminal(n,false);
    for(auto l:profile.support_limbs){
        wanted[l.proximal]=wanted[l.intermediate]=wanted[l.terminal]=true;
        terminal[l.terminal]=true;
    }
    std::vector<std::vector<math::float3>> points(n);
    for(std::size_t i=0;i<weights.size();++i){
        std::array<float,NORTHSTARCPP_RAGDOLL_MAX_PARTS> sum{};
        for(unsigned j=0;j<8;++j){
            const auto joint=weights[i].joints[j];const float w=weights[i].weights[j];
            if(joint<owner.size()&&owner[joint]>=0&&std::isfinite(w)&&w>0)sum[owner[joint]]+=w;
        }
        const auto found=std::max_element(sum.begin(),sum.begin()+n);
        const auto id=std::size_t(found-sum.begin());
        if(*found<.65f||!wanted[id])continue;
        const auto& v=mesh.vertices[i].position;
        auto p=skeleton.inverse_bind[profile.bodies[id].joint].transform_position(
            mesh_to_skeleton.transform_position({v.x,v.y,v.z}));
        if(p.valid()&&p.magnitude()<1.f)points[id].push_back(p);
    }
    auto quantile=[](std::vector<float>& v,float f){
        std::size_t i=std::size_t(f*float(v.size()-1));
        std::nth_element(v.begin(),v.begin()+i,v.end());return v[i];
    };
    for(std::size_t i=0;i<n;++i)if(wanted[i]&&points[i].size()>=24){
        auto& fit=out.segments[i];auto const& pts=points[i];
        math::float3 mean{0,0,0};
        for(auto p:pts)mean+=p;mean=mean*(1.f/float(pts.size()));
        auto axis=fit.axis;
        if(terminal[i]){
            // Principal longitudinal direction, initialized by declared rig
            // forward to avoid a vertical shin continuation on a foot.
            axis=math::normalize_safe(skeleton.inverse_bind[profile.bodies[i].joint].
                transform_direction(profile.forward),fit.axis);
            for(unsigned iteration=0;iteration<12;++iteration){
                math::float3 v{0,0,0};
                for(auto p:pts){auto q=p-mean;v+=q*q.dot_product(axis);}
                if(v.magnitude()<1.e-8f)break;
                axis=math::normalize_safe(v,axis);
            }
        }
        std::vector<float> axial,radial;axial.reserve(pts.size());radial.reserve(pts.size());
        const auto center=terminal[i]?mean:fit.center;
        for(auto p:pts){
            auto d=p-center;float t=d.dot_product(axis);
            axial.push_back(t);radial.push_back((d-axis*t).magnitude());
        }
        const auto lo=quantile(axial,.04f),hi=quantile(axial,.96f);
        const float radius=std::clamp(quantile(radial,.80f),
            std::max(.035f,out.radii[i]*.70f),out.radii[i]*1.40f);
        if(!std::isfinite(radius)||hi-lo<.02f||hi-lo>.8f)continue;
        out.radii[i]=radius;
        if(terminal[i]){
            fit.axis=axis;fit.center=mean+axis*((lo+hi)*.5f);
            fit.half_length=std::clamp((hi-lo)*.5f-radius,.005f,.25f);
            auto plane=fit.plane-axis*fit.plane.dot_product(axis);
            if(plane.magnitude()<.005f){
                auto ref=std::abs(axis.x)<.8f?math::float3{1,0,0}:math::float3{0,0,1};
                plane=ref-axis*ref.dot_product(axis);
            }
            fit.plane=math::normalize_safe(plane,{1,0,0});
        }
        out.samples[i]=static_cast<unsigned>(pts.size());
    }
    return out;
}
// Load-aware torque budget from actual mass and measured chain lever arm.
// Explicit cap remains in Jolt; no root force or unbounded motor.
inline void calibrate_support_muscles(RigProfile& p,std::vector<SegmentFit> const& fit){
    if(p.muscles.size()!=p.bodies.size()||fit.size()!=p.bodies.size())return;
    float mass=0;for(auto const& b:p.bodies)mass+=b.mass;
    for(auto limb:p.support_limbs){
        const float upper=2*(fit[limb.proximal].half_length+p.bodies[limb.proximal].radius);
        const float lower=2*(fit[limb.intermediate].half_length+p.bodies[limb.intermediate].radius);
        const float lever=std::clamp(.5f*std::max(upper,lower),.08f,.30f);
        const float cap=std::clamp(mass*9.81f*lever*1.35f,30.f,300.f);
        for(auto i:{limb.proximal,limb.intermediate,limb.terminal}){
            auto& m=p.muscles[i];
            const float factor=i==limb.terminal?.55f:1.f;
            m.torque_nm=std::max(m.torque_nm,cap*factor);
            m.frequency_hz=std::max(m.frequency_hz,7.f);
            m.damping_ratio=std::max(m.damping_ratio,1.f);
        }
    }
}
}

#pragma once
#include <northstarcpp/physics_ragdoll_plugin.h>
#include <algorithm>
#include <cmath>
#include <vector>
#include <optional>
namespace northstarcpp::endorphin {
struct PointXZ {float x=0,z=0;};
inline float cross(PointXZ a,PointXZ b,PointXZ c){
    return (b.x-a.x)*(c.z-a.z)-(b.z-a.z)*(c.x-a.x);
}
inline float segment_distance(PointXZ p,PointXZ a,PointXZ b){
    float x=b.x-a.x,z=b.z-a.z;
    float d=x*x+z*z;
    float t=d>1.e-8f?std::clamp(((p.x-a.x)*x+(p.z-a.z)*z)/d,0.f,1.f):0.f;
    return std::hypot(p.x-a.x-t*x,p.z-a.z-t*z);
}
struct BalanceState {
    float mass=0,com[3]{},velocity[3]{},support_velocity[3]{};
    PointXZ capture{};
    float margin=0,muscle_scale=1;
    float normal_load_n=0,center_of_pressure[3]{};
    std::vector<float> part_load_n;
    bool measured_contacts=false;
    unsigned supports=0;
    uint32_t correction_part=UINT32_MAX;
    float correction_axis[3]{},correction_angle=0;
    bool grounded=false,stable=false;
};
inline std::optional<BalanceState> evaluate_balance(
    std::vector<NorthStarRagdollMassState> const& samples,float gravity=9.81f,
    std::vector<NorthStarRagdollContact> const* contacts=nullptr) {
    if(samples.empty()||!std::isfinite(gravity)||gravity<=0.f)return std::nullopt;
    BalanceState state;std::vector<PointXZ> points;
    float floor=0;
    state.measured_contacts=contacts!=nullptr;
    state.part_load_n.resize(samples.size(),0.f);
    for(auto const& s:samples){
        if(!std::isfinite(s.mass)||s.mass<=0)return std::nullopt;
        state.mass+=s.mass;
        for(unsigned i=0;i<3;++i){
            if(!std::isfinite(s.center[i])||!std::isfinite(s.velocity[i]))return std::nullopt;
            state.com[i]+=s.center[i]*s.mass;state.velocity[i]+=s.velocity[i]*s.mass;
            if(!contacts&&s.supported){
                if(!std::isfinite(s.support[i])||!std::isfinite(s.support_velocity[i]))return std::nullopt;
                state.support_velocity[i]+=s.support_velocity[i];
            }
        }
        if(!contacts&&s.supported){
            points.push_back({s.support[0],s.support[2]});floor+=s.support[1];
        }
    }
    if(contacts){
        for(auto const& c:*contacts){
            if(c.part>=samples.size()||!std::isfinite(c.normal_impulse_ns)||
               !std::isfinite(c.step_seconds)||c.step_seconds<=0.f||
               c.normal_impulse_ns<0.f)return std::nullopt;
            for(unsigned d=0;d<3;++d)
                if(!std::isfinite(c.point[d])||!std::isfinite(c.normal[d])||
                   !std::isfinite(c.support_velocity[d]))return std::nullopt;
            if(c.normal[1]<.58f)continue;
            const float force=c.normal_impulse_ns*c.normal[1]/c.step_seconds;
            if(!std::isfinite(force)||force<=.01f)continue;
            points.push_back({c.point[0],c.point[2]});
            state.normal_load_n+=force;state.part_load_n[c.part]+=force;
            floor+=c.point[1]*force;
            for(unsigned d=0;d<3;++d){
                state.center_of_pressure[d]+=c.point[d]*force;
                state.support_velocity[d]+=c.support_velocity[d]*force;
            }
        }
        if(state.normal_load_n>0){
            if(!std::isfinite(state.normal_load_n))return std::nullopt;
            for(unsigned d=0;d<3;++d)state.center_of_pressure[d]/=state.normal_load_n;
        }
    }
    if(!std::isfinite(state.mass))return std::nullopt;
    for(unsigned i=0;i<3;++i){
        state.com[i]/=state.mass;state.velocity[i]/=state.mass;
        if(!points.empty())state.support_velocity[i]/=
            contacts?state.normal_load_n:float(points.size());
        if(!std::isfinite(state.com[i])||!std::isfinite(state.velocity[i]))return std::nullopt;
    }
    state.supports=static_cast<unsigned>(points.size());
    state.grounded=!points.empty();
    if(points.empty()){
        state.capture={state.com[0],state.com[2]};
        state.muscle_scale=.35f;return state;
    }
    floor/=contacts?state.normal_load_n:float(points.size());
    const float time=std::sqrt(std::clamp(state.com[1]-floor,.08f,3.f)/gravity);
    state.capture={state.com[0]+(state.velocity[0]-state.support_velocity[0])*time,
                   state.com[2]+(state.velocity[2]-state.support_velocity[2])*time};
    std::sort(points.begin(),points.end(),[](auto a,auto b){return a.x<b.x||(a.x==b.x&&a.z<b.z);});
    points.erase(std::unique(points.begin(),points.end(),[](auto a,auto b){return a.x==b.x&&a.z==b.z;}),points.end());
    std::vector<PointXZ> hull;
    for(auto p:points){
        while(hull.size()>=2&&cross(hull[hull.size()-2],hull.back(),p)<=0)hull.pop_back();
        hull.push_back(p);
    }
    auto lower=hull.size();
    if(points.size()>1){
        for(auto i=points.size()-1;i-->0;){
            auto p=points[i];
            while(hull.size()>lower&&cross(hull[hull.size()-2],hull.back(),p)<=0)hull.pop_back();
            hull.push_back(p);
        }
        hull.pop_back();
    }
    float distance=1.e9f;bool inside=hull.size()>=3;
    PointXZ nearest=state.capture;
    for(std::size_t i=0;i<hull.size();++i){
        auto a=hull[i],b=hull[(i+1)%hull.size()];
        const float dx=b.x-a.x,dz=b.z-a.z,denom=dx*dx+dz*dz;
        const float t=denom>1.e-8f?std::clamp(((state.capture.x-a.x)*dx+
            (state.capture.z-a.z)*dz)/denom,0.f,1.f):0.f;
        PointXZ closest{a.x+t*dx,a.z+t*dz};
        const float d=std::hypot(state.capture.x-closest.x,state.capture.z-closest.z);
        if(d<distance){distance=d;nearest=closest;}
        if(cross(a,b,state.capture)<0)inside=false;
    }
    // Solver points define the actual hull. Retain only 1 cm tolerance
    // for numerical noise; legacy synthetic input keeps its proxy radius.
    const float padding=contacts?.01f:.05f;
    state.margin=(inside?distance:-distance)+padding;
    state.stable=state.margin>=0.f;
    // Preserve resistance near support, yield progressively when a step
    // would be required. Does not invent an external balancing force.
    state.muscle_scale=std::clamp(1.f+state.margin*2.f,.25f,1.f);
    if(!state.stable&&distance>padding){
        // Desired torso lean toward the closest support boundary.
        // The grounded child receives the opposite relative rotation,
        // producing a bounded joint motor reaction on its parent.
        const float dx=nearest.x-state.capture.x,dz=nearest.z-state.capture.z;
        state.correction_axis[0]=-dz/distance;
        state.correction_axis[2]=dx/distance;
        state.correction_angle=std::min(.12f,(distance-padding)*.35f);
        float best=1.e9f;
        for(uint32_t i=1;i<samples.size();++i)if(contacts?
            state.part_load_n[i]>.01f:samples[i].supported){
            const auto& p=samples[i].support;
            const float d=std::hypot(p[0]-nearest.x,p[2]-nearest.z);
            if(d<best){best=d;state.correction_part=i;}
        }
        if(state.correction_part==UINT32_MAX)state.correction_angle=0;
    }
    return state;
}
// Load-bearing branches retain their torque budget; swing branches yield.
// Accumulate actual support force up the indexed physical hierarchy.
inline std::vector<float> coordinate_muscles(BalanceState const& state,
    std::vector<uint32_t> const& parents) {
    std::vector<float> gains(parents.size(),1.f);
    if(!state.measured_contacts||state.part_load_n.size()!=parents.size()||
       state.normal_load_n<=.01f)return gains;
    auto loads=state.part_load_n;
    for(std::size_t i=parents.size();i-->1;){
        if(parents[i]>=i)return gains;
        loads[parents[i]]+=loads[i];
    }
    for(std::size_t i=1;i<loads.size();++i){
        const float share=std::clamp(loads[i]/state.normal_load_n,0.f,1.f);
        gains[i]=.55f+.45f*std::sqrt(share);
    }
    return gains;
}
}

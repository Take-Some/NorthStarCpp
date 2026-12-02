#pragma once
// Physical profiles refer to topology indices, never to bone names.
#include <northstarcpp/skeleton.hpp>
#include <northstarcpp/physics_ragdoll_plugin.h>
#include <array>
#include <algorithm>
#include <sstream>
#include <locale>
#include <stdexcept>
#include <cmath>
namespace northstarcpp::endorphin {
inline constexpr std::uint32_t no_segment=UINT32_MAX;
struct BodyBinding {
    std::uint32_t joint=no_segment,parent=no_segment;
    float radius=.085f,half_length=.12f,mass=3.f;
};
struct RigProfile {
    std::uint32_t joint_count=0;
    std::uint64_t topology=0;
    std::vector<BodyBinding> bodies;
    std::uint32_t support=no_segment,orientation=no_segment,camera=no_segment;
    math::float3 forward{0,0,1},right{1,0,0};
    std::array<std::string,4> recovery{};
    // Optional v1 records. No active behavior unless explicitly authored.
    bool fit_geometry=false;
    float active_seconds=0.f;
    std::vector<NorthStarRagdollMuscle> muscles;
    // Optional three-segment locomotion chains, entirely data driven.
    struct SupportLimb {
        uint32_t proximal,intermediate,terminal;
        // Runtime-calibrated direction in parent (pelvis) coordinates.
        math::float3 knee_pole_local{0,0,0};
    };
    std::vector<SupportLimb> support_limbs;
    struct HingeLimb {uint32_t proximal,intermediate,terminal;float direction,max_flex;};
    std::vector<HingeLimb> hinge_limbs;
    // Explicit fitted garment sections; never change source skin assets.
    std::vector<std::string> skin_fit_sections;
};
inline std::uint64_t topology_signature(Skeleton const& skeleton) {
    std::uint64_t h=14695981039346656037ull;
    auto feed=[&](std::uint32_t value){
        for(unsigned i=0;i<4;++i){h^=(value>>(8*i))&255u;h*=1099511628211ull;}
    };
    feed(static_cast<std::uint32_t>(skeleton.joints.size()));
    for(auto const& joint:skeleton.joints)feed(static_cast<std::uint32_t>(joint.parent));
    return h;
}
inline bool valid_bindings(Skeleton const& s,std::vector<BodyBinding> const& b) {
    if(b.size()<2||b.size()>NORTHSTARCPP_RAGDOLL_MAX_PARTS)return false;
    std::vector<bool> seen(s.joints.size(),false);
    for(std::size_t i=0;i<b.size();++i) {
        auto const& x=b[i];
        if(x.joint>=s.joints.size()||seen[x.joint]||
           (i==0?x.parent!=no_segment:x.parent>=i)||
           !std::isfinite(x.radius)||x.radius<.035f||x.radius>.5f||
           !std::isfinite(x.half_length)||x.half_length<.005f||x.half_length>.9f||
           !std::isfinite(x.mass)||x.mass<.1f||x.mass>80.f)return false;
        if(i) {
            auto j=x.joint; bool found=false;
            for(std::size_t depth=0;depth<s.joints.size();++depth) {
                if(j==b[x.parent].joint){found=true;break;}
                if(j>=s.joints.size())break;
                auto parent=s.joints[j].parent;
                if(parent<0||static_cast<std::uint32_t>(parent)>=j)break;
                j=static_cast<std::uint32_t>(parent);
            }
            if(!found)return false;
        }
        seen[x.joint]=true;
    }
    return true;
}
inline bool valid_profile(Skeleton const& s,RigProfile const& p) {
    if(p.joint_count!=s.joints.size()||p.topology!=topology_signature(s)||
       !valid_bindings(s,p.bodies))return false;
    if(!std::isfinite(p.active_seconds)||p.active_seconds<0.f||p.active_seconds>10.f||
       (!p.muscles.empty()&&p.muscles.size()!=p.bodies.size())||
       (p.active_seconds>0.f&&p.muscles.empty()))return false;
    for(auto const& m:p.muscles) {
        for(float v:{m.frequency_hz,m.damping_ratio,m.torque_nm,m.swing_normal_rad,
                     m.swing_plane_rad,m.twist_min_rad,m.twist_max_rad})
            if(!std::isfinite(v))return false;
        if(m.frequency_hz<.1f||m.frequency_hz>20.f||m.damping_ratio<.05f||
           m.damping_ratio>3.f||m.torque_nm<0.f||m.torque_nm>1000.f||
           m.swing_normal_rad<0.f||m.swing_normal_rad>3.14f||
           m.swing_plane_rad<0.f||m.swing_plane_rad>3.14f||
           m.twist_min_rad< -3.14f||m.twist_min_rad>0.f||
           m.twist_max_rad<0.f||m.twist_max_rad>3.14f)return false;
    }
    std::vector<bool> limb_terminals(p.bodies.size(),false);
    for(auto const& l:p.support_limbs){
        if(l.proximal>=p.bodies.size()||l.intermediate>=p.bodies.size()||
           l.terminal>=p.bodies.size()||limb_terminals[l.terminal]||
           p.bodies[l.intermediate].parent!=l.proximal||
           p.bodies[l.terminal].parent!=l.intermediate)return false;
        limb_terminals[l.terminal]=true;
    }
    std::vector<bool> hinge_used(p.bodies.size(),false);
    for(auto h:p.hinge_limbs){
        if(h.proximal>=p.bodies.size()||h.intermediate>=p.bodies.size()||h.terminal>=p.bodies.size()||
           hinge_used[h.intermediate]||p.bodies[h.intermediate].parent!=h.proximal||
           p.bodies[h.terminal].parent!=h.intermediate||std::abs(h.direction)!=1.f||
           !std::isfinite(h.max_flex)||h.max_flex<.5f||h.max_flex>2.8f||
           p.muscles.size()!=p.bodies.size()||!p.fit_geometry)return false;
        hinge_used[h.intermediate]=true;
    }
    if(p.skin_fit_sections.size()>32||
       (!p.skin_fit_sections.empty()&&p.support_limbs.empty()))return false;
    for(auto const& name:p.skin_fit_sections)
        if(name.empty()||name.size()>128||
           std::count(p.skin_fit_sections.begin(),p.skin_fit_sections.end(),name)!=1)return false;
    for(auto role:{p.support,p.orientation,p.camera})
        if(role!=no_segment&&role>=p.bodies.size())return false;
    if((p.support==no_segment)!=(p.orientation==no_segment))return false;
    if(!p.forward.valid()||!p.right.valid()||
       std::abs(p.forward.magnitude()-1.f)>.005f||
       std::abs(p.right.magnitude()-1.f)>.005f||
       std::abs(p.forward.dot_product(p.right))>.005f)return false;
    for(auto const& ref:p.recovery)
        if(!ref.empty()&&(p.support==no_segment||ref.size()>512||
           ref.find("..")!=std::string::npos||ref.front()=='/'||
           ref.find(':')!=std::string::npos||ref.find('@')==std::string::npos))
            return false;
    return true;
}
inline RigProfile parse_profile(std::string const& text,Skeleton const& s) {
    if(text.size()>65536)throw std::runtime_error("Endorphin profile too large");
    std::istringstream in(text);in.imbue(std::locale::classic());
    std::string token;unsigned version=0;
    if(!(in>>token>>version)||token!="NorthStarEndorphin"||version!=1)
        throw std::runtime_error("Invalid Endorphin profile header");
    RigProfile p;bool topology=false,roles=false,basis=false,active=false;
    while(in>>token) {
        if(token=="topology"&&!topology) {
            topology=true;in>>p.joint_count>>p.topology;
        }else if(token=="body") {
            BodyBinding x;in>>x.joint>>x.parent>>x.radius>>x.half_length>>x.mass;
            if(p.bodies.size()>=NORTHSTARCPP_RAGDOLL_MAX_PARTS)
                throw std::runtime_error("Endorphin body budget exceeded");
            p.bodies.push_back(x);
        }else if(token=="roles"&&!roles) {
            roles=true;in>>p.support>>p.orientation>>p.camera;
        }else if(token=="basis"&&!basis) {
            basis=true;in>>p.forward.x>>p.forward.y>>p.forward.z>>
                p.right.x>>p.right.y>>p.right.z;
        }else if(token=="fit"&&!p.fit_geometry) {
            unsigned value=0;in>>value;if(value!=1)throw std::runtime_error("Invalid fit flag");p.fit_geometry=true;
        }else if(token=="active"&&!active) {
            active=true;in>>p.active_seconds;
        }else if(token=="muscle") {
            unsigned index=no_segment;NorthStarRagdollMuscle m{};
            in>>index>>m.frequency_hz>>m.damping_ratio>>m.torque_nm>>
                m.swing_normal_rad>>m.swing_plane_rad>>m.twist_min_rad>>m.twist_max_rad;
            if(index!=p.muscles.size()||index>=NORTHSTARCPP_RAGDOLL_MAX_PARTS)
                throw std::runtime_error("Muscle records must be in segment order");
            p.muscles.push_back(m);
        }else if(token=="support_limb") {
            RigProfile::SupportLimb limb{};
            in>>limb.proximal>>limb.intermediate>>limb.terminal;
            if(p.support_limbs.size()>=NORTHSTARCPP_RAGDOLL_MAX_PARTS)
                throw std::runtime_error("Too many support limbs");
            p.support_limbs.push_back(limb);
        }else if(token=="hinge_limb") {
            RigProfile::HingeLimb h{};
            in>>h.proximal>>h.intermediate>>h.terminal>>h.direction>>h.max_flex;
            if(p.hinge_limbs.size()>=NORTHSTARCPP_RAGDOLL_MAX_PARTS)
                throw std::runtime_error("Too many hinge limbs");
            p.hinge_limbs.push_back(h);
        }else if(token=="skin_fit") {
            std::string section;in>>section;
            if(p.skin_fit_sections.size()>=32)throw std::runtime_error("Too many skin-fit sections");
            p.skin_fit_sections.push_back(std::move(section));
        }else if(token=="recovery") {
            unsigned role=4;std::string ref;in>>role>>ref;
            if(role>=p.recovery.size()||!p.recovery[role].empty())
                throw std::runtime_error("Invalid recovery role");
            p.recovery[role]=ref;
        }else throw std::runtime_error("Unknown or duplicate Endorphin profile field");
        if(!in)throw std::runtime_error("Truncated Endorphin profile");
    }
    if(!topology||!valid_profile(s,p))
        throw std::runtime_error("Endorphin profile does not match skeleton topology");
    return p;
}
}

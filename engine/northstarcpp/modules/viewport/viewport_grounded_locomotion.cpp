#include <northstarcpp/grounded_locomotion.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace northstarcpp {
namespace {
using math::float3;
float3 translation(math::float4x4 const& m) {
    return {m.elements[3][0],m.elements[3][1],m.elements[3][2]};
}
bool valid(float x) {return std::isfinite(x);}
bool sane(float3 v) {
    return valid(v.x)&&valid(v.y)&&valid(v.z);
}
float3 unit(float3 v,float3 fallback={0,1,0}) {
    auto const magnitude=v.magnitude();
    return magnitude>.0001f?v/magnitude:fallback;
}
float alpha(float dt,float period) {
    return period<=0.f?1.f:1.f-std::exp(-dt/period);
}
}
GroundedLocomotionController::GroundedLocomotionController(Skeleton const& rig,
    std::vector<GroundedFootDefinition> feet,GroundedBodyDefinition body)
    : rig_(&rig),body_(std::move(body)) {
    if(feet.empty()||feet.size()>4 || !valid(body_.max_pelvis_drop)||
       !valid(body_.max_torso_tilt) ||body_.max_pelvis_drop<0.f||
       body_.max_pelvis_drop>.25f||body_.max_torso_tilt<0.f||
       body_.max_torso_tilt>.2f)
        throw std::invalid_argument("Invalid Grounded Locomotion body or foot count");
    pelvis_=body_.pelvis.empty()?rig.joints.size():
        rig.joint_index(body_.pelvis);
    torso_=body_.torso.empty()?rig.joints.size():
        rig.joint_index(body_.torso);
    if((!body_.pelvis.empty()&&pelvis_>=rig.joints.size())||
       (!body_.torso.empty()&&torso_>=rig.joints.size()))
        throw std::invalid_argument("Unknown grounded pelvis or torso bone");
    for(auto& definition:feet) {
        auto const ankle=rig.joint_index(definition.ankle);
        if(definition.chain.empty() ||ankle>=rig.joints.size() ||
           !sane(definition.heel_offset)||!sane(definition.toe_offset)||
           !valid(definition.clearance)||!valid(definition.max_raise)||
           !valid(definition.max_drop) ||definition.clearance<0.f||
           definition.clearance>.10f||definition.max_raise<0.f||
           definition.max_raise>.5f||definition.max_drop<0.f||
           definition.max_drop>.5f)
            throw std::invalid_argument("Invalid Grounded Locomotion foot definition");
        for(auto const& previous:feet_)
            if(previous.def.chain==definition.chain)
                throw std::invalid_argument("Duplicate Grounded Locomotion chain");
        Foot foot;
        foot.toe=rig.joints.size();
        if(!definition.toe_bone.empty()) {
            auto const toe=rig.joint_index(definition.toe_bone);
            bool descendant=false;
            auto node=toe;
            for(int depth=0;depth<6 &&node<rig.joints.size();++depth) {
                if(node==ankle){descendant=true;break;}
                auto const parent=rig.joints[node].parent;
                if(parent<0)break;
                node=static_cast<std::size_t>(parent);
            }
            if(!descendant ||toe==ankle)
                throw std::invalid_argument("Toe bone must descend from ankle");
            foot.toe=toe;
        }
        foot.def=std::move(definition);
        foot.ankle=ankle;
        feet_.push_back(std::move(foot));
    }
    reports_.reserve(feet_.size());
}
void GroundedLocomotionController::reset() noexcept {
    pelvis_offset_=torso_tilt_=0.f;
    stride_x_=stride_z_=0.f;
    stride_scale_=1.f;
    for(auto& foot:feet_) {
        foot.heel_ticket=foot.toe_ticket=0;
        foot.contacts={};
        foot.has_last=foot.planted=foot.has_contact=false;
        foot.previous_plant_known=false;
        foot.locked_platform=UINT32_MAX;
        foot.toe_pitch=0.f;
        foot.phase_explicit=foot.phase_planted=false;
        foot.awaiting_lift=false;
        foot.time_without_contact=foot.plant_age=foot.contact_age=0.f;
    }
    reports_.clear();
}
bool GroundedLocomotionController::provide_contact(
    std::string_view chain,GroundedFootContact contact) {
    for(auto& foot:feet_) {
        if(foot.def.chain!=chain)continue;
        foot.contacts=std::move(contact);
        foot.has_contact=true;
        foot.time_without_contact=0.f;
        return true;
    }
    return false;
}
bool GroundedLocomotionController::set_foot_phase(
    std::string_view chain,bool planting) noexcept {
    for(auto& foot:feet_) {
        if(foot.def.chain!=chain)continue;
        foot.phase_explicit=true;
        foot.phase_planted=planting;
        if(!planting) {
            foot.awaiting_lift=false;
            foot.planted=false;
            foot.locked_platform=UINT32_MAX;
        }
        return true;
    }
    return false;
}
void GroundedLocomotionController::set_stride_warp(
    float local_x,float local_z,float scale) noexcept {
    const float magnitude=std::hypot(local_x,local_z);
    if(!valid(magnitude)||magnitude<.001f||!valid(scale)) {
        stride_x_=stride_z_=0.f;stride_scale_=1.f;return;
    }
    stride_x_=local_x/magnitude;
    stride_z_=local_z/magnitude;
    stride_scale_=std::clamp(scale,.75f,1.25f);
}
void GroundedLocomotionController::clear_foot_phases() noexcept {
    for(auto& foot:feet_) {
        foot.phase_explicit=false;
        foot.phase_planted=false;
        foot.awaiting_lift=false;
    }
}
void GroundedLocomotionController::measure_anchor_slip(
    SkeletonPose const& pose,math::float4x4 const& rig_to_world) {
    if(pose.joints_world().size()!=rig_->joints.size() ||
       reports_.size()!=feet_.size())return;
    for(std::size_t i=0;i<feet_.size();++i) {
        auto& report=reports_[i];
        if(!report.planted ||!feet_[i].planted) {
            report.anchor_slip_meters=0.f;
            report.heel_slip_meters=0.f;
            report.toe_slip_meters=0.f;
            continue;
        }
        const auto& foot=feet_[i];
        auto const& ankle_joint=pose.joints_world()[foot.ankle];
        auto const ankle_world=rig_to_world.transform_position(
            translation(ankle_joint));
        auto const heel_world=rig_to_world.transform_position(
            ankle_joint.transform_position(foot.def.heel_offset));
        auto const toe_world=rig_to_world.transform_position(
            ankle_joint.transform_position(foot.def.toe_offset));
        // Both samples use EXACTLY the same sole offsets as Jolt probes.
        // Anchors are already relocated into moving-platform world space.
        report.anchor_slip_meters=
            (ankle_world-foot.locked_world).magnitude();
        report.heel_slip_meters=
            (heel_world-foot.locked_heel_world).magnitude();
        report.toe_slip_meters=
            (toe_world-foot.locked_toe_world).magnitude();
    }
}
void GroundedLocomotionController::finish_toes(SkeletonPose& pose,
    math::float4x4 const* rig_to_world) {
    if(pose.joints_world().size()!=rig_->joints.size())return;
    math::float4x4 world_to_rig;
    const bool can_lock_orientation=rig_to_world &&
        world_to_rig.try_invert(*rig_to_world);
    for(auto const& foot:feet_) {
        // A planted sole must keep its WORLD orientation across a
        // body turn. Two-bone IK controls ankle position; the second
        // orientation stage locks heel + toe rotation without moving Pawn.
        if(can_lock_orientation &&foot.planted &&foot.phase_explicit &&
           foot.phase_planted) {
            auto const desired=foot.locked_ankle_world_matrix*world_to_rig;
            pose.orient_wrist(*rig_,foot.def.ankle.c_str(),desired,1.4f);
        }
        if(foot.toe<rig_->joints.size() &&
           std::abs(foot.toe_pitch)>.0001f &&
           (!foot.planted ||!foot.phase_explicit))
            pose.adjust_local_joint(*rig_,foot.def.toe_bone,
                {0,0,0},{1,0,0},foot.toe_pitch);
    }
}

void GroundedLocomotionController::update(PhysicsScene const* physics,
    std::size_t ignored_body,SkeletonPose& pose,ProceduralIkController& ik,
    math::float4x4 const& rig_to_world,float dt,std::uint32_t channel) {
    reports_.clear();
    if(!valid(dt)||dt<0.f||dt>.25f ||channel>=16 ||
       pose.joints_world().size()!=rig_->joints.size())return;
    math::float4x4 world_to_rig;
    if(!world_to_rig.try_invert(rig_to_world))return;
    float wanted_pelvis=0.f;
    float3 aggregate_normal{0,0,0};
    unsigned normals=0;
    struct Desired {
        bool supported=false,planted=false;
        float3 target_world{},normal_world{0,1,0};
        float correction=0.f;
    };
    std::array<Desired,4> desired{};
    // Consume results submitted in an earlier animation frame; no physics
    // provider query is executed on this render/evaluation thread.
    for(std::size_t i=0;i<feet_.size();++i) {
        auto& foot=feet_[i];
        auto const& joint=pose.joints_world()[foot.ankle];
        auto const ankle=rig_to_world.transform_position(translation(joint));
        auto const heel=rig_to_world.transform_position(
            joint.transform_position(foot.def.heel_offset));
        auto const toe=rig_to_world.transform_position(
            joint.transform_position(foot.def.toe_offset));
        if(physics) {
            if(foot.heel_ticket) {
                auto result=physics->consume_ground_probe(foot.heel_ticket);
                if(result) {
                    foot.contacts.heel=*result;
                    foot.heel_ticket=0;
                    foot.has_contact=true;
                }
            }
            if(foot.toe_ticket) {
                auto result=physics->consume_ground_probe(foot.toe_ticket);
                if(result) {
                    foot.contacts.toe=*result;
                    foot.toe_ticket=0;
                    foot.has_contact=true;
                }
            }
            if(!foot.heel_ticket)
                foot.heel_ticket=physics->enqueue_ground_probe(
                    heel+float3{0,.22f,0},heel-float3{0,.48f,0},
                    channel,ignored_body);
            if(!foot.toe_ticket)
                foot.toe_ticket=physics->enqueue_ground_probe(
                    toe+float3{0,.22f,0},toe-float3{0,.48f,0},
                    channel,ignored_body);
        }
        bool invalidated=foot.has_last &&
            (ankle-foot.last_world).magnitude()>2.f;
        if(foot.planted &&foot.locked_platform!=UINT32_MAX) {
            auto const body=physics?
                physics->body_transform(foot.locked_platform):std::nullopt;
            if(!body)invalidated=true;
            else {
                auto const relocated=body->transform_position(
                    foot.locked_platform_local);
                if((relocated-foot.locked_world).magnitude()>1.f)
                    invalidated=true;
                else {
                    foot.locked_world=relocated;
                    foot.locked_heel_world=body->transform_position(
                        foot.locked_heel_platform_local);
                    foot.locked_toe_world=body->transform_position(
                        foot.locked_toe_platform_local);
                    foot.locked_ankle_world_matrix=
                        foot.locked_ankle_platform_local_matrix*(*body);
                }
            }
        }
        if(invalidated) {
            foot.planted=false;
            foot.locked_platform=UINT32_MAX;
            foot.contacts={};
            foot.previous_plant_known=false;
            foot.phase_explicit=false;
            foot.awaiting_lift=false;
            foot.toe_pitch=0.f;
        }
        foot.contact_age=foot.has_contact?0.f:foot.contact_age+dt;
        foot.has_contact=false;
        if(foot.contact_age>.35f) {
            foot.contacts={};
            foot.planted=false;
            foot.locked_platform=UINT32_MAX;
        }
        auto const h=foot.contacts.heel &&foot.contacts.heel->hit;
        auto const t=foot.contacts.toe &&foot.contacts.toe->hit;
        auto const supported=h||t;
        if(!supported)foot.toe_pitch=0.f;
        foot.time_without_contact=supported?0.f:
            foot.time_without_contact+dt;
        if(!supported &&foot.time_without_contact>.15f)
            foot.planted=false;
        auto& output=desired[i];
        output.supported=supported;
        auto& report=reports_.emplace_back();
        report.chain=foot.def.chain;
        report.heel_hit=h;
        report.toe_hit=t;
        report.authored_stance=foot.phase_explicit&&foot.phase_planted;
        report.heel_gap_meters=h?
            std::abs(heel.y-foot.contacts.heel->point.y):0.f;
        report.toe_gap_meters=t?
            std::abs(toe.y-foot.contacts.toe->point.y):0.f;
        if(supported) {
            auto const heel_delta=h?
                foot.contacts.heel->point.y-heel.y+
                    foot.def.clearance:-100.f;
            auto const toe_delta=t?
                foot.contacts.toe->point.y-toe.y+
                    foot.def.clearance:-100.f;
            output.correction=std::clamp(std::max(heel_delta,toe_delta),
                -foot.def.max_drop,foot.def.max_raise);
            foot.toe_pitch=(h&&t&&foot.toe<rig_->joints.size())?
                std::clamp((toe_delta-heel_delta)*1.2f,-.16f,.16f):0.f;
            output.target_world=ankle+float3{0,output.correction,0};
            // Stride warping is applied ONLY to a supported swinging foot.
            // Contact-locked heels/toes never inherit this correction: the
            // moving base and Jolt capsule remain physics-authoritative.
            if(foot.phase_explicit && !foot.phase_planted && !foot.planted &&
               std::abs(stride_scale_-1.f)>.001f) {
                const float offset=std::clamp(
                    (stride_scale_-1.f)*.18f,-.05f,.065f);
                const auto local=float3{stride_x_*offset,0.f,stride_z_*offset};
                output.target_world+=rig_to_world.transform_direction(local);
            }
            output.normal_world=unit(
                (h?float3(foot.contacts.heel->normal):float3{0,0,0})+
                (t?float3(foot.contacts.toe->normal):float3{0,0,0}));
            aggregate_normal+=output.normal_world;
            ++normals;
            auto const speed=foot.has_last&&dt>.0001f?
                (ankle-foot.last_world).magnitude()/dt:0.f;
            if(foot.planted) {
                foot.plant_age+=dt;
                auto const separation=(ankle-foot.locked_world).magnitude();
                // This applies to ground AND to a moving support body.
                // Platform velocity is not foot slip, but exceeding leg
                // reach relative to the relocated support anchor is.
                const bool unreachable=separation>.35f;
                if(unreachable) {
                    report.unreachable_release=true;
                    if(foot.phase_explicit &&foot.phase_planted)
                        foot.awaiting_lift=true;
                }
                if((foot.phase_explicit&&!foot.phase_planted) ||
                   unreachable ||
                   (!foot.phase_explicit &&foot.locked_platform==UINT32_MAX&&
                    speed>1.1f) ||
                   std::abs(output.correction)>.28f)
                    foot.planted=false;
            } else if(foot.has_last &&!foot.awaiting_lift &&
                (foot.phase_explicit?foot.phase_planted:
                 (speed<.32f&&std::abs(output.correction)<.14f))) {
                foot.planted=true;
                foot.plant_age=0.f;
                foot.locked_world=output.target_world;
                foot.locked_ankle_world_matrix=
                    pose.joints_world()[foot.ankle]*rig_to_world;
                foot.locked_heel_world=heel+
                    float3{0,output.correction,0};
                foot.locked_toe_world=toe+
                    float3{0,output.correction,0};
                foot.locked_platform=UINT32_MAX;
                // Report a real newly locked sole, after physical probes.
                // Ignore initial standing pose and repeated contact jitter.
                auto const point=h&&t?(float3(foot.contacts.heel->point)+
                    float3(foot.contacts.toe->point))*.5f:
                    h?float3(foot.contacts.heel->point):float3(foot.contacts.toe->point);
                const auto direction=unit(toe-heel);
                const auto displacement=point-foot.previous_plant;
                if(physics&&foot.previous_plant_known&&
                   std::hypot(displacement.x,displacement.z)>.12f &&
                   std::abs(output.correction)<.20f &&foot.contact_age<.15f) {
                    const bool left=foot.def.chain.find("left")!=std::string::npos ||
                        foot.def.chain.find("Left")!=std::string::npos ||
                        foot.def.chain.find("_l")!=std::string::npos;
                    physics->enqueue_foot_plant({ignored_body,
                        {point.x,point.y,point.z},
                        {output.normal_world.x,output.normal_world.y,output.normal_world.z},
                        {direction.x,direction.y,direction.z},left});
                }
                foot.previous_plant=point;
                foot.previous_plant_known=true;
                auto const platform=h?foot.contacts.heel->object_index:
                    foot.contacts.toe->object_index;
                if(physics&&platform!=UINT32_MAX) {
                    auto const body=physics->body_transform(platform);
                    math::float4x4 inverse;
                    if(body && inverse.try_invert(*body)) {
                        foot.locked_ankle_platform_local_matrix=
                            foot.locked_ankle_world_matrix*inverse;
                        foot.locked_platform_local=inverse.transform_position(
                            foot.locked_world);
                        foot.locked_heel_platform_local=inverse.transform_position(
                            foot.locked_heel_world);
                        foot.locked_toe_platform_local=inverse.transform_position(
                            foot.locked_toe_world);
                        foot.locked_platform=platform;
                    }
                }
            }
            if(foot.planted) {
                output.target_world=foot.locked_world;
                output.planted=true;
            }
            wanted_pelvis=std::min(wanted_pelvis,
                std::min(output.correction,0.f));
            report.target_adjustment=output.correction;
            report.planted=foot.planted;
            report.anchor_world=foot.planted?foot.locked_world:output.target_world;
            report.support_body=foot.planted?foot.locked_platform:UINT32_MAX;
            report.pre_ik_anchor_error_meters=foot.planted?
                (ankle-foot.locked_world).magnitude():0.f;
            // Overwritten with the actual corrected ankle position after IK.
            report.anchor_slip_meters=report.pre_ik_anchor_error_meters;
        }
        foot.last_world=ankle;
        foot.has_last=true;
    }
    wanted_pelvis=std::clamp(wanted_pelvis,
        -body_.max_pelvis_drop,0.f);
    pelvis_offset_+=(wanted_pelvis-pelvis_offset_)*alpha(dt,.09f);
    // Move the pelvis just once, ahead of each leg solver.
    if(pelvis_<rig_->joints.size() &&std::abs(pelvis_offset_)>.0001f) {
        auto offset=world_to_rig.transform_direction(
            float3{0,pelvis_offset_,0});
        auto const parent=rig_->joints[pelvis_].parent;
        if(parent>=0) {
            math::float4x4 inv;
            if(inv.try_invert(pose.joints_world()[std::size_t(parent)]))
                offset=inv.transform_direction(offset);
        }
        pose.adjust_local_joint(*rig_,rig_->joints[pelvis_].name,
            offset,{0,1,0},0.f);
    }
    // A small torso slope lean may be authored separately from head aim.
    if(torso_<rig_->joints.size()) {
        auto normal=normals?unit(aggregate_normal):float3{0,1,0};
        normal=unit(world_to_rig.transform_direction(normal));
        auto const axis=math::cross_product(float3{0,1,0},normal);
        auto const slope=std::atan2(axis.magnitude(),
            std::clamp(normal.y,-1.f,1.f));
        auto const target=std::min(slope*.25f,body_.max_torso_tilt);
        torso_tilt_+=(target-torso_tilt_)*alpha(dt,.12f);
        if(axis.magnitude()>.0001f&&torso_tilt_>.0001f)
            pose.adjust_local_joint(*rig_,rig_->joints[torso_].name,
                {0,0,0},unit(axis),torso_tilt_);
    }
    for(std::size_t i=0;i<feet_.size();++i) {
        auto const& foot=feet_[i];
        auto const& goal=desired[i];
        if(!goal.supported)continue;
        auto const ankle_world=rig_to_world.transform_position(
            translation(pose.joints_world()[foot.ankle]));
        IkTargetRequest request;
        request.position=world_to_rig.transform_position(goal.target_world);
        // Preserve the animated bend direction, not a hardcoded knee pole.
        auto const knee=rig_->joints[foot.ankle].parent;
        if(knee<0)continue;
        auto const pole=translation(
            pose.joints_world()[static_cast<std::size_t>(knee)]);
        request.pole=pole;
        request.weight=goal.planted?1.f:.75f;
        request.priority=goal.planted?35:20;
        request.align_effector=true;
        request.max_tilt_radians=.35f;
        request.up_normal=unit(world_to_rig.transform_direction(
            goal.normal_world));
        (void)ankle_world;
        ik.submit(foot.def.chain,request);
    }
}
}

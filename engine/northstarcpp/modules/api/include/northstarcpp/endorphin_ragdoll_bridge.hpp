#pragma once
// Endorphin: Jolt ragdoll <-> NorthStar animated SkeletonPose.
// No render-thread body writes. The caller creates and destroys a ragdoll
// only at safe simulation barriers, and samples poses after fixed physics ticks.
#include <northstarcpp/physics.hpp>
#include <northstarcpp/skeleton.hpp>
#include <northstarcpp/endorphin_rig_profile.hpp>
#include <northstarcpp/endorphin_rig_fit.hpp>
#include <northstarcpp/endorphin_mesh_fit.hpp>
#include <northstarcpp/endorphin_support_skin.hpp>
#include <northstarcpp/endorphin_balance.hpp>
#include <northstarcpp/endorphin_step_execution.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>
namespace northstarcpp::endorphin {
class RagdollPoseBridge {
public:
    bool start(PhysicsScene const& physics,std::uint64_t actor,
        Skeleton const& skeleton,SkeletonPose const& initial,
        math::float4x4 const& rig_to_world,
        std::vector<BodyBinding> const& definitions,bool fit=false,MeshFitResult const* calibrated=nullptr,RigProfile* profile=nullptr) {
        if(actor==0 ||active_ ||definitions.size()<2 ||
           definitions.size()>NORTHSTARCPP_RAGDOLL_MAX_PARTS ||
           initial.joints_world().size()!=skeleton.joints.size() ||
           !physics.supports_ragdoll() ||!valid_bindings(skeleton,definitions))
            return false;
        SkeletonPose rigid_entry=initial;
        {
            auto locals=initial.local_transforms();
            const auto root=definitions.front().joint;
            if(root>=locals.size())return false;
            auto anchor=initial.joints_world()[root].transform_position({0,0,0});
            for(std::size_t i=0;i<locals.size();++i){
                locals[i].position=skeleton.joints[i].bind.position;
                locals[i].scale=skeleton.joints[i].bind.scale;
            }
            rigid_entry.set_local_transforms(skeleton,locals,
                std::vector<std::uint8_t>(locals.size(),1),true);
            auto shift=anchor-rigid_entry.joints_world()[root].transform_position({0,0,0});
            if(!shift.valid())return false;
            for(std::size_t j=0;j<locals.size();++j)
                if(skeleton.joints[j].parent<0)locals[j].position+=shift;
            rigid_entry.set_local_transforms(skeleton,locals,
                std::vector<std::uint8_t>(locals.size(),1),true);
        }
        auto const& entry_pose=rigid_entry;
        std::vector<std::size_t> indices;
        std::vector<NorthStarRagdollPart> bodies;
        indices.reserve(definitions.size());
        bodies.reserve(definitions.size());
        for(std::size_t i=0;i<definitions.size();++i) {
            auto const& entry=definitions[i];
            auto const joint=entry.joint;
            if(joint>=skeleton.joints.size() ||
               std::find(indices.begin(),indices.end(),joint)!=indices.end() ||
               !std::isfinite(entry.radius) ||!std::isfinite(entry.mass) ||
               !std::isfinite(entry.half_length) ||
               entry.radius<.035f ||entry.mass<.1f ||
               (i==0 ? entry.parent!=UINT32_MAX :
                         entry.parent>=i))
                return false;
            if(i) {
                auto const ancestor=indices[entry.parent];
                auto current=joint;
                bool connected=false;
                for(std::size_t depth=0;depth<skeleton.joints.size();++depth) {
                    if(current==ancestor){connected=true;break;}
                    auto const parent=skeleton.joints[current].parent;
                    if(parent<0)break;
                    current=std::size_t(parent);
                }
                if(!connected)return false;
            }
            indices.push_back(joint);
            auto world=entry_pose.joints_world()[joint]*rig_to_world;
            for(int row=0;row<3;++row) {
                float length=0;
                for(int col=0;col<3;++col)
                    length+=world.elements[row][col]*world.elements[row][col];
                length=std::sqrt(length);
                if(!std::isfinite(length) ||length<1.e-5f)return false;
                for(int col=0;col<3;++col)
                    world.elements[row][col]/=length;
            }
            math::quaternion orientation;
            if(!orthonormal_rotation(world,orientation))return false;
            orientation.conjugate(); // engine row matrix -> Jolt active rotation
            NorthStarRagdollPart item{};
            item.parent_index=entry.parent;
            item.position[0]=world.elements[3][0];
            item.position[1]=world.elements[3][1];
            item.position[2]=world.elements[3][2];
            item.rotation[0]=orientation.x;
            item.rotation[1]=orientation.y;
            item.rotation[2]=orientation.z;
            item.rotation[3]=orientation.w;
            item.radius=entry.radius;
            item.half_length=entry.half_length;
            item.mass=entry.mass;
            bodies.push_back(item);
        }
        if(fit){
            auto anatomy=fit_segments(skeleton,definitions);
            auto fitted=calibrated?calibrated->segments:anatomy;
            if(anatomy.size()!=bodies.size())return false;
            if(fitted.size()!=bodies.size()||!physics.supports_ragdoll_geometry())return false;
            std::vector<NorthStarRagdollGeometry> geometry(bodies.size());
            for(std::size_t i=0;i<bodies.size();++i){
                auto& p=bodies[i];auto const& f=fitted[i];auto& g=geometry[i];
                auto world=entry_pose.joints_world()[definitions[i].joint]*rig_to_world;
                // Capsule dimensions and offsets are expressed in metres.
                const float scale=world.transform_direction({1,0,0}).magnitude();
                if(!std::isfinite(scale)||scale<.1f||scale>4.f)return false;
                if(calibrated&&calibrated->radii.size()==bodies.size())p.radius=calibrated->radii[i];
                p.radius=std::clamp(p.radius*scale,.035f,.5f);
                p.half_length=std::clamp(f.half_length*scale,.005f,.9f);
                auto center=f.center*scale;
                auto axis=f.axis;
                // Shape PCA must not rotate the joint constraint frame.
                auto twist=math::normalize_safe(world.transform_direction(anatomy[i].axis),{0,1,0});
                auto reference=math::normalize_safe(world.transform_direction(anatomy[i].plane),{1,0,0});
                auto plane=math::normalize_safe(reference-twist*reference.dot_product(twist),{0,0,1});
                g={{center.x,center.y,center.z},{axis.x,axis.y,axis.z},
                   {twist.x,twist.y,twist.z},{plane.x,plane.y,plane.z}};
            }
            if(profile){
                SkeletonPose bind(skeleton);
                for(auto& l:profile->support_limbs){
                    auto h=std::find_if(profile->hinge_limbs.begin(),profile->hinge_limbs.end(),
                        [&](auto const& v){return v.intermediate==l.intermediate;});
                    if(h==profile->hinge_limbs.end())continue;
                    auto pos=[&](uint32_t i){auto const& p=bodies[i];return math::float3{p.position[0],p.position[1],p.position[2]};};
                    auto parent=definitions[l.proximal].parent;
                    if(parent>=l.proximal)return false;
                    auto pelvis=entry_pose.joints_world()[definitions[parent].joint]*rig_to_world;
                    math::float4x4 inv,pelvis_bind_inv;
                    if(!inv.try_invert(pelvis)||!pelvis_bind_inv.try_invert(bind.joints_world()[definitions[parent].joint]))return false;
                    auto forward=math::normalize_safe(pelvis.transform_direction(
                        pelvis_bind_inv.transform_direction(profile->forward)),{0,0,1});
                    l.knee_pole_local=math::normalize_safe(inv.transform_direction(forward*(-h->direction)),{0,0,1});
                    // Hip longitudinal axis follows the thigh. Ankle twist
                    // follows the shin, NOT the foot capsule's PCA axis.
                    auto thigh=math::normalize_safe(pos(l.intermediate)-pos(l.proximal),{0,-1,0});
                    auto shin=math::normalize_safe(pos(l.terminal)-pos(l.intermediate),thigh);
                    auto frame=[&](uint32_t i,math::float3 axis){
                        auto side=forward-axis*forward.dot_product(axis);
                        if(side.magnitude()<.01f){
                            auto ref=std::abs(axis.x)<.8f?math::float3{1,0,0}:math::float3{0,0,1};
                            side=ref-axis*ref.dot_product(axis);
                        }
                        side=math::normalize_safe(side,{0,0,1});
                        auto& g=geometry[i];
                        g.twist[0]=axis.x;g.twist[1]=axis.y;g.twist[2]=axis.z;
                        g.plane[0]=side.x;g.plane[1]=side.y;g.plane[2]=side.z;
                    };
                    frame(l.proximal,thigh);frame(l.terminal,shin);
                    auto& hip=profile->muscles[l.proximal];
                    hip.swing_normal_rad=std::min(hip.swing_normal_rad,.55f);
                    hip.swing_plane_rad=std::min(hip.swing_plane_rad,.95f);
                    hip.twist_min_rad=std::max(hip.twist_min_rad,-.25f);
                    hip.twist_max_rad=std::min(hip.twist_max_rad,.25f);
                    auto& ankle=profile->muscles[l.terminal];
                    ankle.swing_normal_rad=std::min(ankle.swing_normal_rad,.25f);
                    ankle.swing_plane_rad=std::min(ankle.swing_plane_rad,.55f);
                    ankle.twist_min_rad=std::max(ankle.twist_min_rad,-.12f);
                    ankle.twist_max_rad=std::min(ankle.twist_max_rad,.12f);
                }
                for(auto h:profile->hinge_limbs){
                    auto position=[&](uint32_t i){
                        auto const& p=bodies[i];return math::float3{p.position[0],p.position[1],p.position[2]};
                    };
                    auto a=math::normalize_safe(position(h.intermediate)-position(h.proximal),{0,1,0});
                    auto b=math::normalize_safe(position(h.terminal)-position(h.intermediate),a);
                    auto joint=definitions[h.proximal].joint;
                    math::float4x4 inv;
                    if(!inv.try_invert(bind.joints_world()[joint]))return false;
                    auto reference=(entry_pose.joints_world()[joint]*rig_to_world).
                        transform_direction(inv.transform_direction(profile->forward*h.direction));
                    auto fallback=math::normalize_safe(math::cross_product(a,reference),{1,0,0});
                    auto bend=math::cross_product(a,b);
                    // Only use the measured bend axis when it agrees with
                    // the anatomical plane. Near straight or lateral poses
                    // otherwise give an unstable, sideways knee hinge.
                    auto axis=fallback;
                    if(bend.magnitude()>.035f){
                        auto measured=math::normalize_safe(bend,fallback);
                        if(measured.dot_product(fallback)<0)measured=measured*(-1.f);
                        if(measured.dot_product(fallback)>.94f)axis=measured;
                    }
                    float flex=std::atan2(math::cross_product(a,b).dot_product(axis),
                        std::clamp(a.dot_product(b),-1.f,1.f));
                    flex=std::clamp(flex,0.f,h.max_flex);
                    auto& g=geometry[h.intermediate];
                    auto plane=math::normalize_safe(a-axis*a.dot_product(axis),{0,1,0});
                    g.twist[0]=axis.x;g.twist[1]=axis.y;g.twist[2]=axis.z;
                    g.plane[0]=plane.x;g.plane[1]=plane.y;g.plane[2]=plane.z;
                    auto& m=profile->muscles[h.intermediate];
                    m.swing_normal_rad=.035f;m.swing_plane_rad=.035f;
                    m.twist_min_rad=-flex;
                    m.twist_max_rad=h.max_flex-flex;
                }
            }
            if(!physics.create_ragdoll_geometry(actor,bodies,geometry))return false;
        }else if(!physics.create_ragdoll(actor,bodies))return false;
        actor_=actor;
        joints_=std::move(indices);
        parents_.clear();
        for(auto const& body:definitions)parents_.push_back(body.parent);
        entry_locals_=entry_pose.local_transforms();
        bind_locals_.clear();bind_lengths_.clear();
        SkeletonPose rest(skeleton);
        for(std::size_t i=0;i<skeleton.joints.size();++i){
            bind_locals_.push_back(skeleton.joints[i].bind);
            auto parent=skeleton.joints[i].parent;
            bind_lengths_.push_back(parent<0?0.f:
                (rest.joints_world()[i].transform_position({0,0,0})-
                 rest.joints_world()[std::size_t(parent)].transform_position({0,0,0})).magnitude());
        }
        // Native ABI creates bodies in the bone frame and returns their
        // origin, not COM. Cache and independently validate the rotation
        // offset; reject providers that violate this currently rigid ABI.
        auto observed=physics.ragdoll_pose(actor,joints_.size());
        body_to_bone_.resize(joints_.size());
        bool valid=observed&&observed->size()==joints_.size();
        if(valid)for(std::size_t i=0;i<joints_.size();++i){
            auto const& o=(*observed)[i];
            auto const& b=bodies[i];
            auto actual=step_rot(o);actual.conjugate();
            math::quaternion expected(math::float4{
                b.rotation[0],b.rotation[1],b.rotation[2],b.rotation[3]});
            expected.conjugate();
            math::float4x4 inv;
            auto actual_matrix=math::create_matrix(actual,{0,0,0});
            const float position_error=std::hypot(o.position[0]-b.position[0],
                o.position[1]-b.position[1],o.position[2]-b.position[2]);
            if(!actual.valid()||!std::isfinite(position_error)||position_error>.002f||
                !inv.try_invert(actual_matrix)||
                !orthonormal_rotation(math::create_matrix(expected,{0,0,0})*inv,body_to_bone_[i])||
                std::abs(body_to_bone_[i].w)<.99999f){valid=false;break;}
        }
        if(!valid){
            (void)physics.destroy_ragdoll(actor);
            actor_=0;joints_.clear();parents_.clear();entry_locals_.clear();
            bind_locals_.clear();bind_lengths_.clear();body_to_bone_.clear();
            return false;
        }
        topology_=topology_signature(skeleton);
        audit_={};
        active_=true;
        return true;
    }
    #include "endorphin_recovery_rig_pose.inc"
    bool drive_animation(PhysicsScene const& physics,SkeletonPose const& pose,
        math::float4x4 const& rig_to_world,float strength,
        BalanceState const* balance=nullptr,StepExecution const* step=nullptr) const {
        if(!active_||!std::isfinite(strength)||strength<0.f||strength>1.f||
           parents_.size()!=joints_.size())return false;
        std::vector<math::quaternion> orientations;
        orientations.reserve(joints_.size());
        for(auto joint:joints_){
            if(joint>=pose.joints_world().size())return false;
            // Same world quaternion convention as the creation ABI.
            auto world=pose.joints_world()[joint]*rig_to_world;
            for(int row=0;row<3;++row){
                float length=0.f;
                for(int col=0;col<3;++col)length+=world.elements[row][col]*world.elements[row][col];
                length=std::sqrt(length);
                if(!std::isfinite(length)||length<1.e-5f)return false;
                for(int col=0;col<3;++col)world.elements[row][col]/=length;
            }
            auto q=math::quaternion(world).normalize();q.conjugate();
            if(!q.valid())return false;
            orientations.push_back(q);
        }
        const auto coordination=balance?coordinate_muscles(*balance,parents_):
            std::vector<float>(joints_.size(),1.f);
        std::vector<NorthStarRagdollMotorTarget> targets(joints_.size());
        for(std::size_t i=0;i<joints_.size();++i) {
            auto& target=targets[i];
            target.rotation[3]=1.f;
            if(i==0)continue;
            if(parents_[i]>=i)return false;
            auto inv=orientations[parents_[i]];
            inv.conjugate();
            auto q=(inv*orientations[i]).normalize();
            if(balance&&i==balance->correction_part&&balance->correction_angle>0.f){
                // World-space correction -> parent-body frame. Apply only
                // to the target; Jolt still owns all physical transforms.
                const math::quaternion axis(math::float4{balance->correction_axis[0],
                    balance->correction_axis[1],balance->correction_axis[2],0.f});
                auto local=inv*axis*orientations[parents_[i]];
                auto adjustment=math::quaternion(math::normalize_safe(
                    math::float3{local.x,local.y,local.z},math::float3{1,0,0}),balance->correction_angle);
                q=(adjustment*q).normalize();
            }
            if(!q.valid())return false;
            target.rotation[0]=q.x;target.rotation[1]=q.y;
            target.rotation[2]=q.z;target.rotation[3]=q.w;
            target.strength=strength*coordination[i];
        }
        if(step&&step->running()){
            auto physical=physics.ragdoll_pose(actor_,joints_.size());
            if(!physical||!step->motor_targets(*physical,parents_,targets))return false;
        }
        return physics.drive_ragdoll_muscles(actor_,targets);
    }
    std::size_t part_count() const noexcept {return joints_.size();}
    bool active() const noexcept {return active_;}
    std::uint64_t actor() const noexcept {return actor_;}
    struct PoseAudit {float position_error=0,angle_error=0,bone_length_error=0,world_length_error=0,scale_error=0;unsigned mapped=0;};
    PoseAudit const& pose_audit()const noexcept{return audit_;}
    static bool orthonormal_rotation(math::float4x4 matrix,math::quaternion& out){
        math::float3 rows[3];
        for(unsigned i=0;i<3;++i){
            rows[i]={matrix.elements[i][0],matrix.elements[i][1],matrix.elements[i][2]};
            float length=rows[i].magnitude();
            if(!std::isfinite(length)||length<1.e-6f)return false;
            rows[i]=rows[i]*(1.f/length);
        }
        if(std::abs(rows[0].dot_product(rows[1]))>.01f||
           std::abs(rows[0].dot_product(rows[2]))>.01f||
           std::abs(rows[1].dot_product(rows[2]))>.01f||
           math::cross_product(rows[0],rows[1]).dot_product(rows[2])<.99f)return false;
        for(unsigned i=0;i<3;++i){
            matrix.elements[i][0]=rows[i].x;matrix.elements[i][1]=rows[i].y;matrix.elements[i][2]=rows[i].z;
        }
        out=math::quaternion(matrix).normalize();return out.valid();
    }
    bool sample(PhysicsScene const& physics,Skeleton const& skeleton,
        SkeletonPose& pose,math::float4x4 const& rig_to_world,
        float blend=1.f) const {
        audit_={};
        if(!active_ ||!std::isfinite(blend) ||blend<0.f ||blend>1.f ||
           pose.joints_world().size()!=skeleton.joints.size()||
           topology_signature(skeleton)!=topology_)
            return false;
        auto result=physics.ragdoll_pose(actor_,joints_.size());
        if(!result ||result->size()!=joints_.size())return false;
        math::float4x4 inverse;
        if(!inverse.try_invert(rig_to_world))return false;
        if(bind_locals_.size()!=skeleton.joints.size()||
           body_to_bone_.size()!=joints_.size())return false;
        std::vector<JointTransform> locals=pose.local_transforms();
        for(std::size_t j=0;j<locals.size();++j){
            locals[j].position=bind_locals_[j].position;
            locals[j].scale=bind_locals_[j].scale;
            if(std::find(joints_.begin(),joints_.end(),j)==joints_.end())
                locals[j].rotation=entry_locals_[j].rotation;
        }
        auto root=joints_.front();
        auto previous_anchor=pose.joints_world()[root].transform_position({0,0,0});
        if(!previous_anchor.valid())return false;
        SkeletonPose entry(skeleton);
        entry.set_local_transforms(skeleton,locals,std::vector<std::uint8_t>(locals.size(),1),true);
        auto const& root_body=result->front();
        auto target=inverse.transform_position({root_body.position[0],root_body.position[1],root_body.position[2]});
        auto blended_anchor=previous_anchor+(target-previous_anchor)*blend;
        auto correction=blended_anchor-entry.joints_world()[root].transform_position({0,0,0});
        if(!correction.valid())return false;
        // Apply one rigid translation to every top-level root (parallel
        // helper trees included), never to an anatomical child edge.
        for(std::size_t j=0;j<locals.size();++j)
            if(skeleton.joints[j].parent<0)locals[j].position+=correction;
        std::vector<math::float4x4> globals=pose.joints_world();
        std::vector<std::uint8_t> mask(locals.size(),0);
        std::vector<std::size_t> body_for_joint(locals.size(),std::size_t(-1));
        for(std::size_t i=0;i<joints_.size();++i)body_for_joint[joints_[i]]=i;
        for(std::size_t joint=0;joint<locals.size();++joint) {
            const auto parent=skeleton.joints[joint].parent;
            if(parent>=0 && std::size_t(parent)>=joint)return false;
            auto& local=locals[joint];
            const auto i=body_for_joint[joint];
            if(i==std::size_t(-1)){
                auto composed=math::create_scale(local.scale)*
                    math::create_matrix(local.rotation,local.position);
                globals[joint]=parent<0?composed:composed*globals[std::size_t(parent)];
                continue;
            }
            auto const& body=(*result)[i];
            auto orientation=math::quaternion(math::float4{
                body.rotation[0],body.rotation[1],
                body.rotation[2],body.rotation[3]}).normalize();
            if(!orientation.valid() ||
               !std::isfinite(body.position[0])||
               !std::isfinite(body.position[1])||
               !std::isfinite(body.position[2]))return false;
            orientation.conjugate(); // native active quaternion -> engine row matrix
            auto desired_world=math::create_matrix(body_to_bone_[i],{0,0,0})*
                math::create_matrix(orientation,{0,0,0});
            auto desired_global=desired_world*inverse;
            math::float4x4 target_local=desired_global;
            if(parent>=0) {
                math::float4x4 parent_inverse;
                if(!parent_inverse.try_invert(globals[std::size_t(parent)]))
                    return false;
                target_local=desired_global*parent_inverse;
            }
            math::quaternion target_rotation;
            if(!orthonormal_rotation(target_local,target_rotation))return false;
            // Rotation only. No physical child position enters local TRS.
            local.rotation=math::slerp(local.rotation,target_rotation,blend);
            mask[joint]=1;
            // Update subsequent child bones in parent-first rig order.
            auto composed=math::create_scale(local.scale)*math::create_matrix(local.rotation,local.position);
            globals[joint]=parent<0?composed:
                composed*globals[std::size_t(parent)];
        }
        // Protect physical joints and their ancestors from late helper
        // copies that would otherwise invalidate a solved world transform.
        for(auto joint:joints_){
            auto parent=skeleton.joints[joint].parent;
            while(parent>=0){mask[std::size_t(parent)]=1;parent=skeleton.joints[std::size_t(parent)].parent;}
        }
        for(auto const& pair:skeleton.mirrored_helpers)
            if(pair.first<locals.size()&&pair.second<locals.size()&&!mask[pair.first]&&mask[pair.second])
                locals[pair.first].rotation=locals[pair.second].rotation;
        auto candidate=pose;
        candidate.set_local_transforms(skeleton,locals,
            std::vector<std::uint8_t>(locals.size(),1),true);
        PoseAudit next{};
        if(blend==1.f){
            for(std::size_t i=0;i<joints_.size();++i){
                const auto m=candidate.joints_world()[joints_[i]]*rig_to_world;
                const auto& body=(*result)[i];
                math::quaternion actual;
                if(!orthonormal_rotation(m,actual))return false;
                auto expected=step_rot(body);expected.conjugate();
                expected=math::quaternion(math::create_matrix(body_to_bone_[i],{0,0,0})*math::create_matrix(expected,{0,0,0})).normalize();
                float dot=std::abs(actual.x*expected.x+actual.y*expected.y+
                    actual.z*expected.z+actual.w*expected.w);
                float angle=2.f*std::acos(std::clamp(dot,0.f,1.f));
                float error=std::hypot(m.elements[3][0]-body.position[0],
                    m.elements[3][1]-body.position[1],m.elements[3][2]-body.position[2]);
                next.position_error=std::max(next.position_error,error);
                next.angle_error=std::max(next.angle_error,angle);++next.mapped;
            }
        }
        if(!audit_geometry(skeleton,candidate,rig_to_world,next)){audit_=next;return false;}
        audit_=next;
        // Child positional residual is diagnostic, not a deformation input.
        if(blend==1.f&&next.angle_error>.015f)return false;
        pose=std::move(candidate);
        return true;
    }
    // Recovery uses exactly the same bind geometry contract as dynamic skinning.
    bool enforce_bind_geometry(Skeleton const& skeleton,SkeletonPose& pose,
        math::float4x4 const& rig_to_world) const {
        if(!active_||bind_locals_.size()!=skeleton.joints.size()||
            pose.local_transforms().size()!=bind_locals_.size()||
            topology_signature(skeleton)!=topology_)return false;
        const auto root=joints_.front();
        auto anchor=pose.joints_world()[root].transform_position({0,0,0});
        auto locals=pose.local_transforms();
        for(std::size_t j=0;j<locals.size();++j){
            locals[j].position=bind_locals_[j].position;
            locals[j].scale=bind_locals_[j].scale;
        }
        auto candidate=pose;
        std::vector<std::uint8_t> mask(locals.size(),1);
        candidate.set_local_transforms(skeleton,locals,mask,true);
        auto correction=anchor-candidate.joints_world()[root].transform_position({0,0,0});
        if(!correction.valid())return false;
        for(std::size_t j=0;j<locals.size();++j)
            if(skeleton.joints[j].parent<0)locals[j].position+=correction;
        candidate.set_local_transforms(skeleton,locals,mask,true);
        PoseAudit next{};
        if(!audit_geometry(skeleton,candidate,rig_to_world,next)){audit_=next;return false;}
        audit_=next;pose=std::move(candidate);return true;
    }
    bool stop(PhysicsScene const& physics) {
        if(!active_)return false;
        if(!physics.destroy_ragdoll(actor_))return false;
        active_=false;
        actor_=0;
        joints_.clear();parents_.clear();entry_locals_.clear();bind_locals_.clear();bind_lengths_.clear();body_to_bone_.clear();
        return true;
    }
private:
    mutable PoseAudit audit_{};
    std::vector<JointTransform> entry_locals_;
    std::vector<JointTransform> bind_locals_;
    std::vector<float> bind_lengths_;
    std::vector<math::quaternion> body_to_bone_;
    bool audit_geometry(Skeleton const& skeleton,SkeletonPose const& candidate,
        math::float4x4 const& rig_to_world,PoseAudit& next) const {
        // The physics contract supports rigid transforms with uniform world
        // scale. Nonuniform scale/shear cannot preserve Euclidean bone lengths.
        const float scale=rig_to_world.transform_direction({1,0,0}).magnitude();
        math::quaternion rotation;
        if(!std::isfinite(scale)||scale<=1.e-6f||
           !orthonormal_rotation(rig_to_world,rotation)||
           std::abs(rig_to_world.transform_direction({0,1,0}).magnitude()-scale)>1.e-4f*scale||
           std::abs(rig_to_world.transform_direction({0,0,1}).magnitude()-scale)>1.e-4f*scale)return false;
        auto const& local=candidate.local_transforms();
        auto const& posed=candidate.joints_world();
        for(std::size_t j=0;j<local.size();++j){
            const auto parent=skeleton.joints[j].parent;
            float sc=(local[j].scale-bind_locals_[j].scale).magnitude();
            if(!std::isfinite(sc)||!local[j].position.valid()||!local[j].rotation.valid())return false;
            next.scale_error=std::max(next.scale_error,sc);
            if(parent<0)continue;
            float e=(local[j].position-bind_locals_[j].position).magnitude();
            auto delta=posed[j].transform_position({0,0,0})-
                       posed[std::size_t(parent)].transform_position({0,0,0});
            float world_error=std::abs(rig_to_world.transform_direction(delta).magnitude()-bind_lengths_[j]*scale);
            if(!std::isfinite(e)||!std::isfinite(world_error))return false;
            next.bone_length_error=std::max(next.bone_length_error,e);
            next.world_length_error=std::max(next.world_length_error,world_error);
        }
        return next.bone_length_error<=.0001f&&next.world_length_error<=.001f&&next.scale_error<=.0001f;
    }
    std::uint64_t topology_=0;
    std::uint64_t actor_=0;
    bool active_=false;
    std::vector<std::size_t> joints_;
    std::vector<std::uint32_t> parents_;
};
} // namespace northstarcpp::endorphin

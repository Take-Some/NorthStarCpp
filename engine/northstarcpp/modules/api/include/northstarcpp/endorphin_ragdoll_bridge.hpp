#pragma once
// Endorphin: Jolt ragdoll <-> NorthStar animated SkeletonPose.
// No render-thread body writes. The caller creates and destroys a ragdoll
// only at safe simulation barriers, and samples poses after fixed physics ticks.
#include <northstarcpp/physics.hpp>
#include <northstarcpp/skeleton.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>
namespace northstarcpp::endorphin {
struct BodyBinding {
    std::string joint;
    // Ordinal of previous body, UINT32_MAX for the single root body.
    std::uint32_t parent=UINT32_MAX;
    float radius=.085f,half_length=.12f,mass=3.f;
};
class RagdollPoseBridge {
public:
    bool start(PhysicsScene const& physics,std::uint64_t actor,
        Skeleton const& skeleton,SkeletonPose const& initial,
        math::float4x4 const& rig_to_world,
        std::vector<BodyBinding> const& definitions) {
        if(actor==0 ||active_ ||definitions.size()<2 ||
           definitions.size()>NORTHSTARCPP_RAGDOLL_MAX_PARTS ||
           initial.joints_world().size()!=skeleton.joints.size() ||
           !physics.supports_ragdoll())
            return false;
        std::vector<std::size_t> indices;
        std::vector<NorthStarRagdollPart> bodies;
        indices.reserve(definitions.size());
        bodies.reserve(definitions.size());
        for(std::size_t i=0;i<definitions.size();++i) {
            auto const& entry=definitions[i];
            auto const joint=skeleton.joint_index(entry.joint);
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
            auto world=initial.joints_world()[joint]*rig_to_world;
            for(int row=0;row<3;++row) {
                float length=0;
                for(int col=0;col<3;++col)
                    length+=world.elements[row][col]*world.elements[row][col];
                length=std::sqrt(length);
                if(!std::isfinite(length) ||length<1.e-5f)return false;
                for(int col=0;col<3;++col)
                    world.elements[row][col]/=length;
            }
            auto const orientation=math::quaternion(world).normalize();
            if(!orientation.valid())return false;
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
        if(!physics.create_ragdoll(actor,bodies))return false;
        actor_=actor;
        joints_=std::move(indices);
        active_=true;
        return true;
    }
    #include "endorphin_recovery_rig_pose.inc"
    bool active() const noexcept {return active_;}
    std::uint64_t actor() const noexcept {return actor_;}
    bool sample(PhysicsScene const& physics,Skeleton const& skeleton,
        SkeletonPose& pose,math::float4x4 const& rig_to_world,
        float blend=1.f) const {
        if(!active_ ||!std::isfinite(blend) ||blend<0.f ||blend>1.f ||
           pose.joints_world().size()!=skeleton.joints.size())
            return false;
        auto result=physics.ragdoll_pose(actor_,joints_.size());
        if(!result ||result->size()!=joints_.size())return false;
        math::float4x4 inverse;
        if(!inverse.try_invert(rig_to_world))return false;
        std::vector<JointTransform> locals=pose.local_transforms();
        std::vector<math::float4x4> globals=pose.joints_world();
        std::vector<std::uint8_t> mask(locals.size(),0);
        for(std::size_t i=0;i<joints_.size();++i) {
            auto const joint=joints_[i];
            auto const& body=(*result)[i];
            auto orientation=math::quaternion(math::float4{
                body.rotation[0],body.rotation[1],
                body.rotation[2],body.rotation[3]}).normalize();
            if(!orientation.valid() ||
               !std::isfinite(body.position[0])||
               !std::isfinite(body.position[1])||
               !std::isfinite(body.position[2]))return false;
            auto desired_world=math::create_matrix(orientation,
                {body.position[0],body.position[1],body.position[2]});
            auto desired_global=desired_world*inverse;
            auto const parent=skeleton.joints[joint].parent;
            math::float4x4 target_local=desired_global;
            if(parent>=0) {
                math::float4x4 parent_inverse;
                if(!parent_inverse.try_invert(globals[std::size_t(parent)]))
                    return false;
                target_local=desired_global*parent_inverse;
            }
            auto& local=locals[joint];
            auto const target_rotation=math::quaternion(target_local).normalize();
            if(!target_rotation.valid())return false;
            auto const target_position=math::float3{
                target_local.elements[3][0],
                target_local.elements[3][1],
                target_local.elements[3][2]};
            local.position=local.position+(target_position-local.position)*blend;
            local.rotation=math::slerp(local.rotation,target_rotation,blend);
            mask[joint]=1;
            // Update subsequent child bones in parent-first rig order.
            auto composed=math::create_matrix(local.rotation,local.position);
            globals[joint]=parent<0?composed:
                composed*globals[std::size_t(parent)];
        }
        pose.set_local_transforms(skeleton,locals,mask);
        return true;
    }
    bool stop(PhysicsScene const& physics) {
        if(!active_)return false;
        if(!physics.destroy_ragdoll(actor_))return false;
        active_=false;
        actor_=0;
        joints_.clear();
        return true;
    }
private:
    std::uint64_t actor_=0;
    bool active_=false;
    std::vector<std::size_t> joints_;
};
} // namespace northstarcpp::endorphin

#include "viewport_skeletal_animation.hpp"
#include <northstarcpp/posture_ik.hpp>
#include <cstdio>
#include <sstream>
#include <utility>

namespace northstarcpp::viewport_detail {
namespace {
// Infer the neutral gaze from the real eye/head bind geometry. Imported RED4
// skeletons use local -Z for the face while other rigs use +Z. A universal
// mesh-space +Z assumption makes *both* pitch and yaw steer backwards.
math::float3 anatomical_look_forward(Skeleton const& rig,
                                    math::float3 fallback) {
    auto head=rig.humanoid.head;
    if(head>=rig.joints.size())head=rig.joint_index("Head");
    if(head>=rig.joints.size())head=rig.joint_index("headb");
    if(head>=rig.joints.size())head=rig.joint_index("head");
    if(head>=rig.joints.size())return fallback;
    std::pair<std::string_view,std::string_view> const eyes[]={
        {"LeftEye","RightEye"},{"l_eyeball","r_eyeball"},
        {"left_eye","right_eye"},{"eye_l","eye_r"}};
    for(auto const& [left_name,right_name]:eyes) {
        auto const left=rig.joint_index(left_name);
        auto const right=rig.joint_index(right_name);
        if(left>=rig.joints.size() || right>=rig.joints.size())continue;
        SkeletonPose neutral(rig);
        auto const& worlds=neutral.joints_world();
        auto const pos=[](math::float4x4 const& transform) {
            return transform.transform_position({0.f,0.f,0.f});
        };
        auto const from=pos(worlds[head]);
        auto const to=(pos(worlds[left])+pos(worlds[right]))*.5f;
        // A horizontal neutral basis ensures pitch=0 corresponds to looking
        // straight ahead, not up toward the vertically higher eye sockets.
        auto const direction=math::float3{to.x-from.x,0.f,to.z-from.z};
        if(direction.valid() && direction.magnitude()>.015f)
            return direction/direction.magnitude();
    }
    return fallback;
}
} // namespace
void apply_distributed_lookat(SkeletalSceneFrame const& frame,
    std::uint64_t entity,Skeleton const& rig,SkeletonPose& pose,
    math::float4x4 const& rig_to_world,float dt,
    std::unique_ptr<DistributedLookAt>& controller,
    std::vector<std::string>& cache,math::float3 mesh_forward_in_rig) {
    auto it=frame.look_joints.find(entity);
    auto const direction=frame.look_directions.find(entity);
    auto const& definitions=it==frame.look_joints.end()?
        std::vector<std::string_view>{}:it->second;
    const bool cached_default=cache.size()==1 && cache.front().empty();
    const bool use_default=definitions.empty() &&
        (cached_default || direction!=frame.look_directions.end());
    bool changed=use_default!=cached_default ||
        (!use_default && definitions.size()!=cache.size());
    if(!changed && !use_default)
        for(std::size_t i=0;i<cache.size();++i)
            if(cache[i]!=definitions[i]){changed=true;break;}
    if(changed) {
        controller.reset();
        cache.clear();
        std::vector<LookAtJoint> nodes;
        nodes.reserve(definitions.size());
        bool valid=true;
        if(use_default) {
            // Use the neutral model-forward direction in each joint's bind basis.
            // Record the inferred rig even when the model has no head or neck.
            cache.emplace_back();
            auto add=[&](std::size_t index,float influence,float radians) {
                if(index>=rig.joints.size() || index>=rig.inverse_bind.size())return;
                auto const local=rig.inverse_bind[index].transform_direction(mesh_forward_in_rig);
                if(local.valid() && local.magnitude()>.0001f)
                    nodes.push_back({rig.joints[index].name,influence,radians,
                        local/local.magnitude()});
            };
            mesh_forward_in_rig=anatomical_look_forward(rig,mesh_forward_in_rig);
            auto const neck=rig.humanoid.neck<rig.joints.size()
                ? rig.humanoid.neck : rig.joint_index("neck");
            auto head=rig.humanoid.head;
            if(head>=rig.joints.size())head=rig.joint_index("heada");
            if(head>=rig.joints.size())head=rig.joint_index("head");
            if(neck!=head)add(neck,.32f,.27f);
            add(head,1.f,.72f);
        }
        for(auto const input:definitions) {
            cache.emplace_back(input);
            std::istringstream parser{std::string(input)};
            std::string extra;
            LookAtJoint node;
            if(!(parser>>node.bone>>node.influence>>node.max_radians>>
                 node.forward.x>>node.forward.y>>node.forward.z) ||
               (parser>>extra)) {
                valid=false;break;
            }
            nodes.push_back(std::move(node));
        }
        if(valid&&!nodes.empty()) {
            try {
                controller=std::make_unique<DistributedLookAt>(
                    rig,std::move(nodes));
            } catch(std::exception const&) {
                valid=false;
            }
        }
        if(!valid)
            std::fprintf(stderr,
                "[WARN] [engine.ik] invalid look-at rig entity %llu\n",
                static_cast<unsigned long long>(entity));
    }
    if(!controller)return;
    auto target=frame.look_targets.find(entity);
    const bool directional=direction!=frame.look_directions.end();
    if(directional || target!=frame.look_targets.end()) {
        std::istringstream parser{std::string(directional?direction->second:target->second)};
        std::string extra;
        math::float3 world;
        float weight;
        if((parser>>world.x>>world.y>>world.z>>weight) &&
            !(parser>>extra) &&(directional?controller->set_direction(world,weight):
                                           controller->set_target(world,weight))) {
            // Evaluate exactly once below, including fade-in.
        }
        else controller->disable();
    } else controller->disable();
    // Keep the controller running while its influence fades back to the
    // underlying clip; never retain a stale joint rotation after target loss.
    controller->apply(pose,rig_to_world,dt);
}
}

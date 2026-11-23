#pragma once
#include <northstarcpp/animation_graph.hpp>

#include "viewport_character_self_collision.hpp"
#include "viewport_weapon_grip_profiles.hpp"
#include <northstarcpp/camera.hpp>
#include <northstarcpp/scene.hpp>
#include <northstarcpp/skeleton.hpp>
#include <array>
#include <algorithm>
#include <cmath>
#include <optional>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace northstarcpp { class ProceduralIkController; class GroundedLocomotionController; class PhysicsScene; class DistributedLookAt; }
namespace northstarcpp::viewport_detail {

// Weapon-action YCDs may omit the bind offsets on shoulder/elbow/wrist/spine
// tracks (and even contain a large transient displacement on "spined").
// Applying those positions as ordinary skeletal locals collapses bone lengths,
// detaches the chest and pulls the hands into the torso. Retarget their LOCAL
// rotations onto the complete locomotion pose; retain its anatomical offsets,
// scale, pelvis and legs. This is a mesh/skeleton pose operation, never root
// motion or a separate upper-body world transform.
// Caller-owned scratch storage is reused on every frame.
inline bool compose_upper_body_reload(
    Skeleton const& rig,
    std::vector<JointTransform> const& locomotion,
    std::vector<JointTransform> const& action,
    std::vector<JointTransform>& result,
    std::vector<std::uint8_t>& keyed,
    SkeletalClip const& action_clip,
    SkeletalClip const* locomotion_clip=nullptr,
    float weight=1.f) {
    auto spine=rig.joint_index("spineb");
    if(spine>=rig.joints.size())spine=rig.joint_index("spine");
    if(spine>=rig.joints.size())spine=rig.joint_index("spine_01");
    if(spine>=rig.joints.size())spine=rig.joint_index("Spine");
    if(spine>=rig.joints.size())spine=rig.joint_index("Spine1");
    if(spine>=rig.joints.size() ||
       locomotion.size()!=rig.joints.size() ||
       action.size()!=rig.joints.size() ||
       !std::isfinite(weight))return false;
    weight=std::clamp(weight,0.f,1.f);
    result=locomotion;
    keyed.assign(rig.joints.size(),0u);
    // Only truly keyed joints may override the locomotion pose. In
    // particular, marking every secondary helper as keyed suppresses the
    // canonical YMT helper constraints and corrupts skinned geometry.
    if(locomotion_clip)
        for(auto id:locomotion_clip->joints) {
            if(id>=rig.joints.size())return false;
            keyed[id]=1u;
        }
    for(auto id:action_clip.joints) {
        if(id>=rig.joints.size())return false;
        bool upper=false;
        for(int parent=static_cast<int>(id),guard=0;
            parent>=0 && guard<static_cast<int>(rig.joints.size());++guard) {
            if(static_cast<std::size_t>(parent)==spine) {upper=true;break;}
            parent=rig.joints[static_cast<std::size_t>(parent)].parent;
        }
        if(!upper)continue;
        // Keep every bone's authored locomotion offset and scale. The
        // reload supplies joint rotations only, including arm/finger action.
        // A corrupted imported action has ~155 degrees of initial rotation
        // on spined: without an anatomical limit it folds the head and chest
        // into the pelvis even after fixing all local translations.
        auto const name=std::string_view(rig.joints[id].name);
        auto const axial=((name.rfind("spine",0)==0 ||
                           name.rfind("Spine",0)==0) &&
                          name.find("prop")==std::string_view::npos) ||
                         name.rfind("neck",0)==0 || name.rfind("Neck",0)==0 ||
                         name.rfind("head",0)==0 || name.rfind("Head",0)==0;
        float influence=weight;
        if(axial) {
            auto const& a=locomotion[id].rotation;
            auto const& b=action[id].rotation;
            float const cosine=std::clamp(std::abs(
                a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w),0.f,1.f);
            float const radians=2.f*std::acos(cosine);
            constexpr float max_axial_rotation=.5235987756f; // 30 degrees
            if(radians>max_axial_rotation)
                influence*=max_axial_rotation/radians;
        }
        result[id].rotation=math::slerp(
            locomotion[id].rotation,action[id].rotation,influence);
        keyed[id]=1u;
    }
    return true;
}

struct BoneAttachment {
    std::uint64_t parent=0;
    std::string bone;
    Vector3 offset{},rotation{};
    bool camera_forward=false;
};

struct GripView {
    float yaw,pitch;
    bool first_person;
    // Exact active camera eye. Null for the legacy/test-only anatomical
    // coordinate mode, which does not have an active FPS camera.
    std::optional<Vector3> eye;
    // Project-authored firearm location relative to the eye: metres.
    float anchor_forward=.52f, anchor_drop=.24f, anchor_right=.12f;
    // Immutable rig-owned source pose, imported once from WeaponLab XML.
    WeaponFingerProfile const* finger_profile=nullptr;
    bool aim_down_sights=false;
    // Original source YCD already keys each finger; never add a synthetic curl.
    bool preserve_source_fingers=false;
    // Render-only recoil. Never applied to hitscan or physical muzzle origin
    // until the next real published socket frame exists.
    float recoil_back=0.f, recoil_arm=0.f;
};

// Project the nearest point of the original weapon's local bounds onto the
// same view axis used by the render camera. The attachment includes scale.
inline float weapon_near_depth(CameraPose const& camera,
                              math::float4x4 const& attachment,
                              Vector3 minimum,Vector3 maximum) noexcept {
    const float cp=std::cos(camera.pitch);
    const Vector3 forward{std::sin(camera.yaw)*cp,std::sin(camera.pitch),
                          std::cos(camera.yaw)*cp};
    auto const depth_along=[&](Vector3 axis) {
        return CharacterSelfCollision::dot(attachment.transform_direction(axis),forward);
    };
    const Vector3 closest{
        depth_along({1.f,0.f,0.f})<0.f?maximum.x:minimum.x,
        depth_along({0.f,1.f,0.f})<0.f?maximum.y:minimum.y,
        depth_along({0.f,0.f,1.f})<0.f?maximum.z:minimum.z};
    return CharacterSelfCollision::dot(
        attachment.transform_position(closest)-camera.position,forward);
}

// Minimum distance of the rear sight that fits the original bounds in
// the smaller screen axis. The circular fit remains safe at any camera roll.
inline float ads_weapon_fit_depth(CameraPose const& camera,float aspect,
                                  math::float4x4 const& attachment,Vector3 sight,
                                  Vector3 minimum,Vector3 maximum) noexcept {
    const float cp=std::cos(camera.pitch);
    const Vector3 forward{std::sin(camera.yaw)*cp,std::sin(camera.pitch),
                          std::cos(camera.yaw)*cp};
    constexpr float half_degrees_to_radians=.008726646259971648f;
    const float scale=.94f*std::tan(std::clamp(camera.fov_y_degrees,5.f,170.f)*
        half_degrees_to_radians)*std::clamp(aspect,.1f,1.f);
    float required=.11f;
    for(unsigned corner=0;corner<8;++corner) {
        const Vector3 point{corner&1u?maximum.x:minimum.x,
                            corner&2u?maximum.y:minimum.y,
                            corner&4u?maximum.z:minimum.z};
        const auto offset=attachment.transform_direction(point-sight);
        const float depth=CharacterSelfCollision::dot(offset,forward);
        const float radial=(offset-forward*depth).magnitude();
        required=std::max(required,std::max(camera.near_plane+.01f,radial/scale)-depth);
    }
    return required;
}

// Align both arms and the weapon to an absolute sight point. The world-space
// socket may be far off-axis after a turn, capsule correction or a pose change.
inline Vector3 ads_viewmodel_reframe(CameraPose const& camera,Vector3 rear_sight,
                                    std::optional<float> weapon_depth={},
                                    std::optional<float> sight_distance={},
                                    float fit_depth=.11f) noexcept {
    if(!rear_sight.valid() || !camera.position.valid() ||
       !std::isfinite(camera.yaw) || !std::isfinite(camera.pitch))
        return {0.f,0.f,0.f};
    const float cp=std::cos(camera.pitch);
    const Vector3 forward{std::sin(camera.yaw)*cp,std::sin(camera.pitch),
                          std::cos(camera.yaw)*cp};
    const auto from_eye=rear_sight-camera.position;
    const float depth=CharacterSelfCollision::dot(from_eye,forward);
    if(!std::isfinite(depth))return {0.f,0.f,0.f};
    float target=std::max(fit_depth,sight_distance.value_or(depth));
    if(weapon_depth && std::isfinite(*weapon_depth))
        target=std::max(target,depth-*weapon_depth+camera.near_plane+.01f);
    const auto correction=forward*target-from_eye;
    return correction.valid()?correction:Vector3{0.f,0.f,0.f};
}

struct GripSolveTarget {
    Vector3 wrist_position{};
    math::quaternion wrist_rotation{};
    Vector3 elbow_pole{};
};

struct GripResult {
    Vector3 target,actual;
    bool solved;
};

struct PoseInput {
    Skeleton const& skeleton;
    SkeletalClip const& clip;
    float seconds;
    math::float4x4 const& mesh_world;
    math::float4x4 const& mesh_to_skeleton;
    std::optional<GripView> grip;
};

using GripResults = std::array<std::optional<GripResult>,2>;

// Presence of two wrist tracks is insufficient to establish that a
// character action actually moves either arm. The legacy "p-reload" YCD
// keys 62 joints but only animates "spined": using it as full-body animation
// folded Abby's chest and raised her arm straight over her head.
inline bool authored_reload_controls_hands(
    SkeletalClip const& clip,Skeleton const& skeleton) noexcept {
    if(clip.name.find("reload")==std::string::npos &&
       clip.name.find("Reload")==std::string::npos)return false;
    if(clip.frames<2 || clip.joints.empty() ||
       clip.samples.size()!=std::size_t(clip.frames)*clip.joints.size())
        return false;
    auto const moves=[&](char const* shoulder,char const* elbow,
                         char const* wrist) {
        for(auto name:{shoulder,elbow,wrist}) {
            auto const joint=skeleton.joint_index(name);
            auto const track=std::find(
                clip.joints.begin(),clip.joints.end(),joint);
            if(track==clip.joints.end())continue;
            auto const slot=std::size_t(track-clip.joints.begin());
            auto const& first=clip.samples[slot];
            for(auto frame:{std::size_t(clip.frames/3),
                            std::size_t(2*clip.frames/3),
                            std::size_t(clip.frames-1)}) {
                auto const& value=clip.samples[frame*clip.joints.size()+slot];
                auto const& a=first.rotation;
                auto const& b=value.rotation;
                float const q=std::clamp(std::abs(
                    a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w),0.f,1.f);
                if(2.f*std::acos(q)>.025f ||
                   (value.position-first.position).magnitude()>.025f)
                    return true;
            }
        }
        return false;
    };
    return moves("l_shoulder","l_elbow","l_wrist") &&
           moves("r_shoulder","r_elbow","r_wrist");
}


// Fallback action for weapon dictionaries which supply timing but no moving
// character arm tracks. Solved on the original YMT rig, not on weapon YCD
// locals. Both wrists follow smooth chest-relative trajectories and bend via
// the normal skeleton IK service; pelvis, feet and chest never move.
inline bool apply_pistol_reload_pose(Skeleton const& rig,SkeletonPose& pose,
                                     float seconds,float duration) {
    using math::float3;
    if(!std::isfinite(seconds) || !std::isfinite(duration) ||
       duration<=0.f || seconds<0.f)return false;
    auto const joint=[&](char const* name){return rig.joint_index(name);};
    auto const chest=joint("spined"),neck=joint("neck");
    auto const ls=joint("l_shoulder"),rs=joint("r_shoulder");
    auto const le=joint("l_elbow"),re=joint("r_elbow");
    auto const lw=joint("l_wrist"),rw=joint("r_wrist");
    for(auto id:{chest,neck,ls,rs,le,re,lw,rw})
        if(id>=rig.joints.size())return false;
    auto const world=[&](std::size_t id)->float3 {
        return pose.joints_world()[id].transform_position({0.f,0.f,0.f});
    };
    const auto origin=world(chest);
    auto lateral=world(ls)-world(rs);
    auto up=world(neck)-origin;
    if(lateral.magnitude()<.1f || up.magnitude()<.06f)return false;
    lateral=lateral.normalize();
    up=(up-lateral*math::dot_product(up,lateral)).normalize();
    auto forward=math::cross_product(lateral,up);
    if(forward.magnitude()<.1f)return false;
    forward=forward.normalize();
    // Distances are proportional to the character's shoulder spacing.
    const float width=(world(ls)-world(rs)).magnitude();
    auto const ease=[](float a,float b,float t) {
        float const x=std::clamp((t-a)/(b-a),0.f,1.f);
        return x*x*(3.f-2.f*x);
    };
    const float t=std::clamp(seconds/duration,0.f,1.f);
    // First lift the pistol near the sternum. Supporting hand approaches
    // the magazine, descends to retrieve it, then returns for insertion.
    const float right_mix=ease(.03f,.23f,t)*(1.f-ease(.79f,.99f,t));
    const float left_mix=ease(.10f,.29f,t)*(1.f-ease(.76f,.98f,t));
    if(right_mix<=0.f && left_mix<=0.f)return false;
    float const draw=ease(.35f,.46f,t)*(1.f-ease(.56f,.68f,t));
    auto right_target=origin+forward*(.75f*width)
                     -lateral*(.30f*width)-up*(.19f*width);
    auto left_target=origin+forward*(.81f*width)
                    +lateral*(.09f*width)-up*(.34f*width);
    left_target+=lateral*(.18f*width*draw)-up*(.48f*width*draw);
    const auto right_wrist=world(rw),left_wrist=world(lw);
    right_target=right_wrist+(right_target-right_wrist)*right_mix;
    left_target=left_wrist+(left_target-left_wrist)*left_mix;
    // The anatomical elbow poles remain outside the torso: no crossing
    // forearms or vertical hyperextension from imported weapon rotation.
    const auto rpole=world(re)-lateral*(.38f*width)+forward*(.20f*width);
    const auto lpole=world(le)+lateral*(.38f*width)+forward*(.20f*width);
    bool moved=false;
    if(right_mix>.001f)
        moved=pose.pose_two_bone(rig,"r_shoulder","r_elbow","r_wrist",
                                right_target,rpole,1.85f,1.90f)||moved;
    if(left_mix>.001f)
        moved=pose.pose_two_bone(rig,"l_shoulder","l_elbow","l_wrist",
                                left_target,lpole,1.85f,1.90f)||moved;
    return moved;
}

// Inputs may be prepared on the host and evaluated against a privately owned
// pose. The evaluator never reads the ECS, touches VFS, or publishes sockets.
GripResults evaluate_pose(PoseInput const& input, SkeletonPose& output);
// Graph evaluator provides its own pre-sampled SkeletonPose; preserve weapon IK
// and all socket/grip behavior without replaying a legacy clip.
GripResults evaluate_prepared_pose(PoseInput const& input, SkeletonPose& output);

class SkeletalSceneFrame {
public:
    // Component strings are borrowed for the current immutable scene frame.
    void prepare(Scene const& scene);
    bool wants_hand_grip(std::uint64_t id) const;
    SceneObject const* scene_object(Scene const& scene,std::uint64_t id) const {
        auto const it=indices_.find(id);
        if(it==indices_.end() || it->second>=scene.objects.size())return nullptr;
        auto const& object=scene.objects[it->second];
        return object.node.id==id?&object:nullptr;
    }
    // Distance/streaming visibility of a socket-attached entity is evaluated
    // at its parent, NEVER at its stale initial spawn transform.
    std::optional<Vector3> attachment_anchor(Scene const& scene,
                                               std::uint64_t child) const;
    void publish_sockets(std::uint64_t id, Skeleton const& skeleton,
                         SkeletonPose const& evaluated,
                         math::float4x4 const& mesh_to_skeleton,
                         math::float4x4 const& mesh_world);
    std::optional<math::float4x4> attachment_transform(
        BoneAttachment const& attachment, CameraPose const* camera) const;

    // Opt-in native fallback for NPCs without a converted YCD; no global bind-pose fallback.
    std::unordered_set<std::uint64_t> procedural_humanoids;
    std::unordered_map<std::uint64_t,std::string_view> animations;
    // Opt-in XML Animation Graph. Legacy engine.model.animation stays valid.
    std::unordered_map<std::uint64_t,std::string_view> graphs;
    std::unordered_map<std::uint64_t,
        std::vector<std::pair<std::string,float>>> graph_parameters;
    // Opt-in, rig-authored IK data; the scene frame borrows component payloads.
    std::unordered_map<std::uint64_t,std::vector<std::string_view>> ik_chains;
    std::unordered_map<std::uint64_t,std::vector<std::string_view>> ik_targets;
    std::unordered_map<std::uint64_t,std::vector<std::string_view>> ik_contacts;
    std::unordered_map<std::uint64_t,std::vector<std::string_view>> ground_feet;
    std::unordered_map<std::uint64_t,std::string_view> ground_bodies;
    std::unordered_map<std::uint64_t,std::vector<std::string_view>> look_joints;
    std::unordered_map<std::uint64_t,std::string_view> look_targets;
    std::unordered_map<std::uint64_t,std::string_view> look_directions;
    std::unordered_map<std::uint64_t,std::string_view> vehicle_seat_poses;
    std::unordered_map<std::uint64_t,std::vector<std::string_view>> vehicle_reaches;
    std::unordered_map<std::uint64_t,std::string_view> root_motion_policies;
    std::unordered_map<std::uint64_t,BoneAttachment> attachments;
    std::vector<std::size_t> order;
    bool has_cycles=false;

private:
    std::unordered_map<std::uint64_t,std::vector<std::string>> requests_;
    using SocketSet=std::unordered_map<std::uint64_t,
        std::unordered_map<std::string,math::float4x4>>;
    SocketSet sockets_;
    // A single frame of retained sockets covers a transient animation/IK
    // failure without reintroducing an old gun after a detach or scene reset.
    SocketSet previous_sockets_;
    // Last valid animated sockets survive temporary YCD/IK failures while
    // a live attachment remains equipped. Pruned when the parent detaches.
    SocketSet last_valid_sockets_;
    std::unordered_map<std::uint64_t,std::size_t> indices_;
    std::unordered_map<std::uint64_t,CharacterSelfCollision> self_collisions_;
    // One parent per child. Store sibling chains in contiguous scratch.
    struct Links {
        std::size_t first,last,next;
        bool pending;
    };
    std::vector<Links> links_;
};

// Evaluate authored per-entity IK after sampling the animation and before
// weapon-specific grip IK and skinning. No physics or VFS calls are made.
void apply_procedural_ik(SkeletalSceneFrame const& frame,std::uint64_t entity,
    Skeleton const& rig,SkeletonPose& pose,
    std::unique_ptr<ProceduralIkController>& controller,
    std::vector<std::string>& definition_cache,float delta_seconds,
    PhysicsScene const* physics=nullptr,
    math::float4x4 const* rig_to_world=nullptr,
    std::unique_ptr<GroundedLocomotionController>* grounded=nullptr,
    std::vector<std::string>* foot_cache=nullptr,
    std::string* body_cache=nullptr,
    std::size_t ignored_body=static_cast<std::size_t>(-1),
    SkeletalClip const* foot_clip=nullptr,
    float foot_seconds=0.f,float foot_previous_seconds=0.f,
    bool foot_clip_started=false,
    AnimationGraphInstance const* foot_graph=nullptr);
// Optional rig-driven look-at, independent of the limb IK solver.
void apply_distributed_lookat(SkeletalSceneFrame const&,
    std::uint64_t entity,Skeleton const&,SkeletonPose&,
    math::float4x4 const& rig_to_world,float dt,
    std::unique_ptr<DistributedLookAt>& controller,
    std::vector<std::string>& config_cache,math::float3 mesh_forward_in_rig={0,0,1});

} // namespace northstarcpp::viewport_detail

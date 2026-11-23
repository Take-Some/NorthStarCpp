#pragma once

#include <northstarcpp/character.hpp>
#include <northstarcpp/skeleton.hpp>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace northstarcpp::viewport_detail {

// One shared, immutable FPS geometry mask for the legacy Character provider
// and the scene's CPU/GPU native YDD paths. Keep the WHOLE arm from clavicle
// through upper arm, elbow, wrist and fingers. The former elbow-only mask
// deliberately deleted the upper arms and exposed a hard cut at each elbow.
//
// The cut boundary now lies at the shoulder/chest seam, behind the first-
// person camera, rather than halfway down a moving forearm. Torso/head are
// not included: they would obscure the sights when the camera is inside the
// character. Use imported skin weights rather than joint names alone to
// preserve seam vertices influenced by both clavicle and upper arm.
inline std::vector<std::uint8_t> first_person_arm_visibility(
    Skeleton const& rig,std::vector<SkinWeights> const& weights) {
    std::vector<std::uint8_t> arm_joint(rig.joints.size(),0u);
    // CanonicalHumanoidSkeleton carries author-independent shoulder aliases:
    // NorthStar imported rigs use LeftShoulder/RightShoulder, while older
    // character rigs use l_clavicle/r_clavicle. The previous legacy-only
    // lookup yielded an empty first-person arm mask for native female NPCs.
    const auto humanoid=rig.humanoid.valid?rig.humanoid:
        detect_canonical_humanoid_skeleton(rig);
    const auto left_clavicle=humanoid.valid?humanoid.l_clavicle:
        rig.joint_index("l_clavicle");
    const auto right_clavicle=humanoid.valid?humanoid.r_clavicle:
        rig.joint_index("r_clavicle");
    const bool clavicles_available=left_clavicle<rig.joints.size() &&
                                   right_clavicle<rig.joints.size();
    const auto left=clavicles_available?left_clavicle:
        (humanoid.valid?humanoid.l_upperarm:rig.joint_index("l_shoulder"));
    const auto right=clavicles_available?right_clavicle:
        (humanoid.valid?humanoid.r_upperarm:rig.joint_index("r_shoulder"));
    if(left>=rig.joints.size() || right>=rig.joints.size())
        return std::vector<std::uint8_t>(weights.size(),0u);
    // Abby's imported skin has a SECOND, independent root_helper hierarchy.
    // Its l/r_twist_N_offset joints drive most sleeve vertices and are not
    // descendants of the primary clavicles. Mask both hierarchies or the
    // upper arms still disappear even with shoulder vertices selected.
    const auto left_helper=rig.joint_index(clavicles_available?
        "l_clavicle_helper":"l_shoulder_helper");
    const auto right_helper=rig.joint_index(clavicles_available?
        "r_clavicle_helper":"r_shoulder_helper");
    // No heap-allocated ancestry tables: this is built only once per YMT.
    for(std::size_t i=0;i<rig.joints.size();++i) {
        auto parent=static_cast<int>(i);
        for(std::size_t depth=0;parent>=0 && depth<rig.joints.size();++depth) {
            const auto id=static_cast<std::size_t>(parent);
            if(id==left || id==right || id==left_helper || id==right_helper) {
                arm_joint[i]=1u;
                break;
            }
            parent=rig.joints[id].parent;
        }
    }
    // Imported Abby includes constrained twist/mirror helpers. If their
    // driver is on the arm, their weighted vertices must remain visible too.
    for(std::size_t pass=0;pass<rig.joints.size();++pass) {
        bool changed=false;
        for(auto const& [helper,driver]:rig.mirrored_helpers)
            if(helper<arm_joint.size() && driver<arm_joint.size() &&
               arm_joint[driver] && !arm_joint[helper]) {
                arm_joint[helper]=1u;
                changed=true;
            }
        for(auto const& rule:rig.secondary_palette_constraints)
            if(rule.bone<arm_joint.size() &&
               rule.source_a<arm_joint.size() &&
               rule.source_b<arm_joint.size() &&
               arm_joint[rule.source_a] && arm_joint[rule.source_b] &&
               !arm_joint[rule.bone]) {
                arm_joint[rule.bone]=1u;
                changed=true;
            }
        if(!changed)break;
    }
    std::vector<std::uint8_t> mask(weights.size(),0u);
    for(std::size_t i=0;i<weights.size();++i) {
        float arm_weight=0.f;
        for(unsigned influence=0;influence<8;++influence) {
            auto const joint=weights[i].joints[influence];
            if(joint<arm_joint.size() && arm_joint[joint])
                arm_weight+=weights[i].weights[influence];
        }
        // Mixed clavicle/chest vertices bridge shoulder garment seams.
        // Avoid the old .975 threshold that removed essentially every
        // transition triangle while preserving the torso exclusion.
        mask[i]=arm_weight>=.35f?1u:0u;
    }
    return mask;
}

} // namespace northstarcpp::viewport_detail

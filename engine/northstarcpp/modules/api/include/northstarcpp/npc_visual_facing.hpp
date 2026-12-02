// NPC facing is presentation state; the Pawn's physics orientation stays put.
#pragma once

#include <northstarcpp/scene.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>

namespace northstarcpp::gameplay {

inline void apply_npc_visual_yaw(Scene const& source,Scene& visual,
    std::uint64_t pawn,std::uint64_t mesh,float yaw) {
    if(!pawn || !std::isfinite(yaw))return;
    const auto find=[&](std::uint64_t id) {
        return std::find_if(source.objects.begin(),source.objects.end(),
            [=](SceneObject const& object){return object.node.id==id;});
    };
    const auto body=find(pawn);
    if(body==source.objects.end())return;
    constexpr float two_pi=6.2831853071795864769f;
    const float heading=std::remainder(yaw,two_pi);
    auto append=[&](std::uint64_t id,float angle) {
        std::string payload(sizeof(float),'\0');
        std::memcpy(payload.data(),&angle,sizeof(angle));
        visual.components.push_back({id,"engine.model.visual_yaw",1,std::move(payload)});
    };
    append(pawn,heading); // Dynamic primitive/mesh directly on the Pawn.
    if(!mesh || mesh==pawn)return;
    const auto authored=find(mesh);
    const auto target=std::find_if(visual.objects.begin(),visual.objects.end(),
        [=](SceneObject const& object){return object.node.id==mesh;});
    if(authored==source.objects.end() || target==visual.objects.end() ||
       !std::isfinite(authored->node.rotation.y) ||
       !std::isfinite(body->node.rotation.y))return;
    constexpr double degrees=57.2957795130823208768;
    // Scene child rotations are authored in world space. Preserve the model's
    // yaw correction relative to its Pawn; equal spawn headings add no offset.
    // Read that basis from the source, never from an already prepared frame.
    const float mesh_degrees=static_cast<float>(std::remainder(
        double(heading)*degrees+double(authored->node.rotation.y)-
        double(body->node.rotation.y),360.0));
    if(target->mass==0.f) {
        // Static SkeletalMesh children use authored Euler transforms in the
        // renderer, so a visual_yaw component alone would be ignored.
        target->node.rotation.y=mesh_degrees;
    } else {
        append(mesh,static_cast<float>(double(mesh_degrees)/degrees));
    }
}

} // namespace northstarcpp::gameplay

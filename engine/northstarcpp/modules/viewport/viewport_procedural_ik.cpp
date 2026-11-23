#include "viewport_skeletal_animation.hpp"
#include "viewport_foot_contact_timeline.hpp"
#include <northstarcpp/animation_graph.hpp>
#include <northstarcpp/procedural_ik.hpp>
#include <northstarcpp/grounded_locomotion.hpp>
#include <northstarcpp/posture_ik.hpp>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <utility>

namespace northstarcpp::viewport_detail {
namespace {
template<class T> std::vector<std::string_view> const* values_for(
    std::unordered_map<std::uint64_t,std::vector<T>> const& data,
    std::uint64_t id) {
    auto it=data.find(id);
    return it==data.end()?nullptr:&it->second;
}
bool same_definitions(std::vector<std::string> const& cached,
    std::vector<std::string_view> const* input) {
    if(!input)return cached.empty();
    if(input->size()!=cached.size())return false;
    for(std::size_t i=0;i<cached.size();++i)
        if(cached[i]!=(*input)[i])return false;
    return true;
}
bool parse_chain(std::string_view source,IkChainDefinition& result) {
    std::istringstream stream{std::string(source)};
    std::string rest;
    if(!(stream>>result.name>>result.root>>result.hinge>>
         result.effector) || stream>>rest)return false;
    return true;
}
bool parse_goal(std::string_view source,std::string& chain,
    IkTargetRequest& goal) {
    std::istringstream stream{std::string(source)};
    std::string extra;
    if(!(stream>>chain>>
         goal.position.x>>goal.position.y>>goal.position.z>>
         goal.pole.x>>goal.pole.y>>goal.pole.z>>
         goal.weight>>goal.priority) || stream>>extra)return false;
    return true;
}
bool parse_ground(std::string_view source,std::string& chain,
    IkGroundContact& contact,IkTargetRequest& goal) {
    std::istringstream stream{std::string(source)};
    std::string extra;
    contact.hit=true;
    if(!(stream>>chain>>
         contact.point.x>>contact.point.y>>contact.point.z>>
         contact.normal.x>>contact.normal.y>>contact.normal.z>>
         contact.foot_clearance>>contact.max_raise>>contact.max_drop>>
         goal.weight>>goal.priority) || stream>>extra)return false;
    return true;
}
}
void apply_procedural_ik(SkeletalSceneFrame const& frame,std::uint64_t entity,
    Skeleton const& rig,SkeletonPose& pose,
    std::unique_ptr<ProceduralIkController>& controller,
    std::vector<std::string>& cache,float delta_seconds,
    PhysicsScene const* physics,math::float4x4 const* rig_to_world,
    std::unique_ptr<GroundedLocomotionController>* grounded,
    std::vector<std::string>* foot_cache,std::string* body_cache,
    std::size_t ignored_body,
    SkeletalClip const* foot_clip,float foot_seconds,
    float foot_previous_seconds,bool foot_clip_started,
    AnimationGraphInstance const* foot_graph) {
    auto const definitions=values_for(frame.ik_chains,entity);
    if(!same_definitions(cache,definitions)) {
        cache.clear();
        controller.reset();
        if(definitions && !definitions->empty()) {
            auto candidate=std::make_unique<ProceduralIkController>(rig);
            for(auto const& source:*definitions) {
                cache.emplace_back(source);
                IkChainDefinition definition;
                if(!parse_chain(source,definition) ||
                   !candidate->register_chain(std::move(definition))) {
                    std::fprintf(stderr,
                        "[WARN] [engine.ik] entity=%llu invalid IK chain definition\n",
                        static_cast<unsigned long long>(entity));
                }
            }
            if(candidate->chain_count())controller=std::move(candidate);
        }
    }
    // Imported humanoids with a foot-contact sidecar can opt into a
    // native two-leg solver even without scene-authored IK components.
    // Exact skeletal joints must be present; no guessed chains or fallback
    // rotations are applied to incompatible rigs. Authored IK always wins.
    if(!controller && foot_clip && !foot_clip->foot_phases.empty() &&
       (!definitions || definitions->empty()) && grounded && !*grounded) {
        struct Leg {const char* chain,*hip,*knee,*ankle,*toe;};
        constexpr Leg legs[]={
            {"left","l_upper_leg","l_knee","l_ankle","l_toe"},
            {"right","r_upper_leg","r_knee","r_ankle","r_toe"}};
        bool valid=true;
        for(auto const& leg:legs)
            for(auto const* name:{leg.hip,leg.knee,leg.ankle,leg.toe})
                if(rig.joint_index(name)>=rig.joints.size())valid=false;
        if(valid) {
            auto candidate=std::make_unique<ProceduralIkController>(rig);
            std::vector<GroundedFootDefinition> feet;
            for(auto const& leg:legs) {
                IkChainDefinition chain;
                chain.name=leg.chain;
                chain.root=leg.hip;
                chain.hinge=leg.knee;
                chain.effector=leg.ankle;
                // Fast native foot lock on authored plant, not a 100ms fade.
                chain.blend_in_seconds=.012f;
                chain.blend_out_seconds=.055f;
                if(!candidate->register_chain(std::move(chain))) {
                    valid=false;
                    break;
                }
                GroundedFootDefinition foot;
                foot.chain=leg.chain;
                foot.ankle=leg.ankle;
                foot.toe_bone=leg.toe;
                feet.push_back(std::move(foot));
            }
            if(valid &&rig.joint_index("pelvis")<rig.joints.size()) {
                try {
                    *grounded=std::make_unique<GroundedLocomotionController>(
                        rig,std::move(feet),GroundedBodyDefinition{"pelvis",""});
                    controller=std::move(candidate);
                    std::fprintf(stderr,
                        "[INFO] [engine.endorphin] entity=%llu auto-grounded"
                        " feet=left,right contacts=YCD\n",
                        static_cast<unsigned long long>(entity));
                } catch(std::exception const&) {
                    // Invalid skinning/bone topology never crashes the scene.
                }
            }
        }
    }
    if(!controller) {
        if(grounded)grounded->reset();
        if(foot_cache)foot_cache->clear();
        if(body_cache)body_cache->clear();
        return;
    }
    if(auto goals=values_for(frame.ik_targets,entity))
        for(auto const& payload:*goals) {
            std::string name;
            IkTargetRequest request;
            if(parse_goal(payload,name,request))
                controller->submit(name,request);
        }
    if(auto contacts=values_for(frame.ik_contacts,entity))
        for(auto const& payload:*contacts) {
            std::string name;
            IkTargetRequest request;
            IkGroundContact contact;
            if(parse_ground(payload,name,contact,request))
                controller->submit_ground(name,contact,request,pose);
        }
    // Recreate only when the rig-authored foot or body configuration changes.
    // Repeated frames retain foot anchors and outstanding probe tickets.
    if(grounded && foot_cache && body_cache && rig_to_world) {
        auto defs=values_for(frame.ground_feet,entity);
        auto body=frame.ground_bodies.find(entity);
        auto const body_text=body==frame.ground_bodies.end()?
            std::string_view{}:body->second;
        if(!same_definitions(*foot_cache,defs) ||*body_cache!=body_text ||
           (!*grounded &&defs &&!defs->empty())) {
            grounded->reset();
            foot_cache->clear();
            *body_cache=std::string(body_text);
            if(defs && !defs->empty()) {
                std::vector<GroundedFootDefinition> parsed;
                parsed.reserve(defs->size());
                bool all_valid=true;
                for(auto const text:*defs) {
                    foot_cache->emplace_back(text);
                    GroundedFootDefinition f;
                    std::istringstream in{std::string(text)};
                    std::string remainder;
                    if(!(in>>f.chain>>f.ankle>>
                        f.heel_offset.x>>f.heel_offset.y>>f.heel_offset.z>>
                        f.toe_offset.x>>f.toe_offset.y>>f.toe_offset.z)) {
                        all_valid=false;
                        break;
                    }
                    if(in>>f.toe_bone) {
                        if(in>>remainder) {all_valid=false;break;}
                    }
                    parsed.push_back(std::move(f));
                }
                GroundedBodyDefinition rig_body;
                if(!body_text.empty()) {
                    std::istringstream in{std::string(body_text)};
                    std::string remainder;
                    if(!(in>>rig_body.pelvis>>rig_body.torso) ||
                       (in>>remainder))all_valid=false;
                    if(rig_body.pelvis=="-")rig_body.pelvis.clear();
                    if(rig_body.torso=="-")rig_body.torso.clear();
                }
                if(all_valid &&controller) {
                    try {
                        *grounded=std::make_unique<GroundedLocomotionController>(
                            rig,std::move(parsed),std::move(rig_body));
                    } catch(std::exception const&) {
                        all_valid=false;
                    }
                }
                if(!all_valid)
                    std::fprintf(stderr,
                        "[WARN] [engine.ik] invalid grounded foot/body for entity %llu\n",
                        static_cast<unsigned long long>(entity));
            }
        }
        if(*grounded &&controller) {
            // Foot phases are committed AFTER the controller has been
            // constructed, BEFORE the probe/IK step. This applies equally
            // to authoring graphs and direct V8 Scene.playAnimation clips.
            if(foot_clip) {
                if(foot_clip_started)(*grounded)->clear_foot_phases();
                dispatch_foot_contact_timeline(*foot_clip,
                    foot_previous_seconds,foot_seconds,foot_clip_started,
                    [&](std::string_view chain,bool planted) {
                        (*grounded)->set_foot_phase(chain,planted);
                    });
            }
            if(foot_graph)
                for(auto const& event:foot_graph->events()) {
                    std::string_view name=event.name;
                    if(name.rfind("ik.foot.plant:",0)==0)
                        (*grounded)->set_foot_phase(name.substr(14),true);
                    else if(name.rfind("ik.foot.lift:",0)==0)
                        (*grounded)->set_foot_phase(name.substr(13),false);
                }
            // Graph motion drives stride length; physical foot locks take
            // precedence over the warped swing target. Plain YCD playback
            // continues to use its original contacts without stride edits.
            const auto warp=foot_graph?foot_graph->stride_warp():
                std::array<float,3>{0.f,0.f,1.f};
            (*grounded)->set_stride_warp(warp[0],warp[1],warp[2]);
            (*grounded)->update(physics,ignored_body,pose,*controller,
                *rig_to_world,delta_seconds);
        }
    }
    // The live VehicleService::seat() snapshot is supplied by gameplay
    // as an entity-owned component. Reject mismatched occupants so a nearby
    // vehicle cannot pull hands away from an unrelated character.
    if(rig_to_world) {
        auto seat_it=frame.vehicle_seat_poses.find(entity);
        auto reaches=values_for(frame.vehicle_reaches,entity);
        if(seat_it!=frame.vehicle_seat_poses.end() &&reaches) {
            NorthStarVehicleSeatState seat{};
            seat.size=sizeof(seat);
            std::string extra;
            std::istringstream in{std::string(seat_it->second)};
            if((in>>seat.world_position[0]>>seat.world_position[1]>>
                seat.world_position[2]>>seat.world_yaw>>seat.occupant) &&
               !(in>>extra) &&seat.occupant==entity) {
                math::float4x4 world_to_rig;
                if(world_to_rig.try_invert(*rig_to_world)) {
                    std::vector<VehicleSeatReach> goals;
                    goals.reserve(reaches->size());
                    for(auto const& text:*reaches) {
                        VehicleSeatReach request;
                        std::istringstream source{std::string(text)};
                        if((source>>request.chain>>request.knee_or_elbow>>
                            request.seat_local_target.x>>
                            request.seat_local_target.y>>
                            request.seat_local_target.z>>
                            request.weight>>request.priority) &&
                           !(source>>extra))
                            goals.push_back(std::move(request));
                    }
                    VehicleSeatIk::submit(rig,pose,*controller,
                        world_to_rig,seat,goals);
                }
            }
        }
    }
    // Total active constraints are bounded by 16 chains and 8 solves/frame;
    // optional requests fade out when the caller stops submitting them.
    controller->evaluate(pose,delta_seconds,8);
    if(grounded && *grounded) {
        (*grounded)->finish_toes(pose,rig_to_world);
        if(rig_to_world) {
            (*grounded)->measure_anchor_slip(pose,*rig_to_world);
            static const bool foot_qa=[] {
                auto const* value=std::getenv("NORTHSTARCPP_ENDORPHIN_FOOT_QA");
                return value &&value[0]=='1';
            }();
            if(foot_qa)for(auto const& report:(*grounded)->reports()) {
                // Print EVERY evaluated foot, including swing and misses.
                // This prevents good planted-only residuals from masking
                // poor duty-cycle/coverage or missing real ground support.
                std::fprintf(stderr,
                    "[QA] [engine.endorphin.sole] entity=%llu"
                    " chain=%.*s stance=%u planted=%u"
                    " heel_hit=%u toe_hit=%u"
                    " heel_slip=%.6f toe_slip=%.6f"
                    " heel_gap=%.6f toe_gap=%.6f\n",
                    static_cast<unsigned long long>(entity),
                    static_cast<int>(report.chain.size()),report.chain.data(),
                    static_cast<unsigned>(report.authored_stance),
                    static_cast<unsigned>(report.planted),
                    static_cast<unsigned>(report.heel_hit),
                    static_cast<unsigned>(report.toe_hit),
                    report.heel_slip_meters,report.toe_slip_meters,
                    report.heel_gap_meters,report.toe_gap_meters);
                if(report.unreachable_release)
                    std::fprintf(stderr,
                        "[QA] [engine.endorphin.release] entity=%llu"
                        " chain=%.*s reason=unreachable\n",
                        static_cast<unsigned long long>(entity),
                        static_cast<int>(report.chain.size()),
                        report.chain.data());
                if(report.planted)
                    std::fprintf(stderr,
                        "[QA] [engine.endorphin.foot] entity=%llu"
                        " chain=%.*s pre=%.6f post=%.6f"
                        " platform=%u\n",
                        static_cast<unsigned long long>(entity),
                        static_cast<int>(report.chain.size()),
                        report.chain.data(),
                        report.pre_ik_anchor_error_meters,
                        report.anchor_slip_meters,report.support_body);
            }
        }
    }
}
} // namespace northstarcpp::viewport_detail

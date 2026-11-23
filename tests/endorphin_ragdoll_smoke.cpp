// Endorphin Jolt constrained-body smoke, independent of graphics and V8.
#include <northstarcpp/physics.hpp>
#include <northstarcpp/endorphin_recovery.hpp>
#include <northstarcpp/endorphin_impact_policy.hpp>
#include <northstarcpp/endorphin_ragdoll_bridge.hpp>
#include <northstarcpp/player_blueprint.hpp>
#include <northstarcpp/player_controller.hpp>
#include <northstarcpp/core/world_rebase.hpp>
#include "../engine/northstarcpp/modules/viewport/viewport_native_clip_phase.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace northstarcpp;
static void require(bool value,char const* reason) {
    if(!value)throw std::runtime_error(reason);
}
static NorthStarRagdollPart part(std::uint32_t parent,float y,float mass) {
    NorthStarRagdollPart p{};
    p.parent_index=parent;
    p.position[0]=0.f;p.position[1]=y;p.position[2]=0.f;
    p.rotation[0]=p.rotation[1]=p.rotation[2]=0.f;
    p.rotation[3]=1.f;
    p.radius=.085f;p.half_length=.12f;p.mass=mass;
    return p;
}
int main() {
    try {
        // The next loop must start on the closest matching planted-leg
        // pose, not always on frame zero. Real test data uses ABI types.
        Skeleton phase_rig;
        for(auto name:{"pelvis","l_upper_leg","r_upper_leg",
                        "l_knee","r_knee","l_ankle","r_ankle"})
            phase_rig.joints.push_back({name,-1,{}});
        SkeletalClip gait;
        gait.name="test_loop";
        gait.loop=true;
        gait.frames=5;
        gait.sample_rate=30.f;
        for(std::uint32_t i=0;i<phase_rig.joints.size();++i)
            gait.joints.push_back(i);
        gait.samples.resize(std::size_t(gait.frames)*gait.joints.size());
        for(std::uint32_t frame=0;frame<gait.frames;++frame)
            for(std::size_t i=0;i<gait.joints.size();++i)
                gait.samples[frame*gait.joints.size()+i].position={
                    float(frame)*.18f,float(i)*.03f,0.f};
        std::vector<JointTransform> planted;
        for(std::size_t i=0;i<gait.joints.size();++i)
            planted.push_back(gait.samples[3*gait.joints.size()+i]);
        auto const start=viewport_detail::matched_locomotion_start(
            phase_rig,gait,planted,.69f);
        require(std::abs(start-3.f/30.f)<.0001f,
            "Locomotion switched to a non-matching foot phase");
        gait.loop=false;
        require(viewport_detail::matched_locomotion_start(
                phase_rig,gait,planted,.69f)==0.f,
            "Nonlooping action must start at authored frame zero");
        NorthStarPhysicsImpactEvent impact{};
        impact.first_index=3;
        impact.second_index=UINT32_MAX;
        impact.estimated_energy_j=320.f;
        impact.estimated_normal_impulse_ns=34.f;
        impact.normal_approach_speed_mps=6.8f;
        require(endorphin::severe_player_impact(impact,3),
            "Violent Player collision must trigger Endorphin");
        require(!endorphin::severe_player_impact(impact,2),
            "Other actor collision cannot ragdoll our Player");
        impact.estimated_energy_j=60.f;
        require(!endorphin::severe_player_impact(impact,3),
            "Normal walking contact must not cause a ragdoll");
        impact.estimated_energy_j=320.f;
        impact.normal_approach_speed_mps=1.f;
        require(!endorphin::severe_player_impact(impact,3),
            "Slow contacts cannot cause violent-impact ragdolls");
        endorphin::RecoveryController recovery;
        require(!recovery.begin_getup(true,true),
            "Unfallen character cannot begin a get-up clip");
        require(recovery.begin_ragdoll(),
            "Animated character rejected physical ragdoll entry");
        endorphin::RecoveryObservation observation{};
        observation.ground_contact=true;
        observation.pelvis_height_m=.25f;
        observation.forward_y=-.85f;
        observation.linear_speed_mps=1.2f;
        for(int n=0;n<4;++n)recovery.update(observation,.1f);
        require(recovery.phase()==endorphin::Phase::Ragdoll,
            "Unsettled ragdoll incorrectly attempted recovery");
        observation.linear_speed_mps=.03f;
        observation.angular_speed_radps=.02f;
        for(int n=0;n<8;++n)recovery.update(observation,.1f);
        require(recovery.phase()==endorphin::Phase::AwaitingGetUp &&
                recovery.getup_pose()==endorphin::GetUpPose::Front,
            "Grounded face-down ragdoll did not select get-up direction");
        require(!recovery.begin_getup(false,true) &&
                !recovery.begin_getup(true,false),
            "Missing clip/clearance authorized an invalid get-up");
        require(recovery.begin_getup(true,true),
            "Validated get-up transition rejected");
        require(!recovery.finish_getup(false,true),
            "Get-up finished without Jolt Pawn reattachment");
        require(recovery.finish_getup(true,true) &&
                recovery.phase()==endorphin::Phase::Animated,
            "Physics-to-animation reattachment handshake failed");
        Scene scene;scene.version=3;scene.name="Endorphin Ragdoll QA";
        PhysicsScene world(scene);
        require(world.provider_name()=="Jolt","Jolt provider is required");
        require(world.supports_ragdoll(),
            "Jolt does not expose Endorphin ragdoll extension");
        std::vector<NorthStarRagdollPart> rig{
            part(UINT32_MAX,2.0f,10.f),
            part(0,2.40f,6.f),
            part(1,2.80f,3.f)};
        require(world.create_ragdoll(90210,rig),"Cannot create ragdoll");
        bool duplicate_rejected=false;
        try{world.create_ragdoll(90210,rig);}
        catch(std::exception const&){duplicate_rejected=true;}
        require(duplicate_rejected,"Duplicate ragdoll actor id accepted");
        auto initial=world.ragdoll_pose(90210,rig.size());
        require(initial &&initial->size()==3,
            "Physics body readback was absent");
        auto const initial_y=(*initial)[0].position[1];
        for(int n=0;n<120;++n)world.step(1.f/120.f);
        auto after=world.ragdoll_pose(90210,rig.size());
        require(after &&(*after)[0].position[1]<initial_y-.4f,
            "Ragdoll did not physically fall under Jolt gravity");
        for(int i=1;i<3;++i) {
            auto const* a=(*after)[i-1].position;
            auto const* b=(*after)[i].position;
            const float distance=std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]);
            require(std::isfinite(distance)&&distance<1.2f,
                "Ragdoll joint chain became disconnected");
        }
        require(world.ragdoll_impulse(90210,{12.f,0.f,0.f}),
            "Ragdoll did not accept physics impulse");
        auto const before_x=(*after)[0].position[0];
        for(int n=0;n<60;++n)world.step(1.f/120.f);
        auto moved=world.ragdoll_pose(90210,rig.size());
        require(moved &&(*moved)[0].position[0]>before_x+.02f,
            "Ragdoll impulse did not advance a physics body");
        require(world.destroy_ragdoll(90210),"Ragdoll teardown failed");
        bool dead_rejected=false;
        try{(void)world.ragdoll_pose(90210,rig.size());}
        catch(std::exception const&){dead_rejected=true;}
        require(dead_rejected,"Destroyed ragdoll was still readable");
        require(world.create_ragdoll(90210,rig),
            "Actor ragdoll could not be recreated after teardown");
        require(world.destroy_ragdoll(90210),"Second teardown failed");
        auto limb=[](std::uint32_t parent,float x,float y,float z,
                     float mass,float half,float radius) {
            auto result=part(parent,y,mass);
            result.position[0]=x;result.position[2]=z;
            result.half_length=half;result.radius=radius;
            return result;
        };
        std::vector<NorthStarRagdollPart> human{
            limb(UINT32_MAX,0,2.0f,0,11.f,.15f,.18f),
            limb(0,0,2.31f,0,9.f,.14f,.16f),
            limb(1,0,2.61f,0,10.f,.15f,.19f),
            limb(2,0,2.93f,0,4.f,.09f,.11f),
            limb(2,-.38f,2.60f,0,2.f,.13f,.075f),
            limb(4,-.60f,2.41f,0,1.3f,.12f,.06f),
            limb(2,.38f,2.60f,0,2.f,.13f,.075f),
            limb(6,.60f,2.41f,0,1.3f,.12f,.06f),
            limb(0,-.18f,1.66f,0,6.f,.19f,.11f),
            limb(8,-.18f,1.27f,0,3.f,.17f,.085f),
            limb(9,-.18f,.95f,.10f,1.f,.09f,.08f),
            limb(0,.18f,1.66f,0,6.f,.19f,.11f),
            limb(11,.18f,1.27f,0,3.f,.17f,.085f),
            limb(12,.18f,.95f,.10f,1.f,.09f,.08f)
        };
        require(world.create_ragdoll(90211,human),
            "14-body humanoid ragdoll could not be created");
        for(int n=0;n<90;++n)world.step(1.f/120.f);
        auto humanoid=world.ragdoll_pose(90211,human.size());
        require(humanoid &&humanoid->size()==human.size(),
            "14-body humanoid pose readback failed");
        for(auto const& body:*humanoid)
            for(float v:body.position)
                require(std::isfinite(v),"Humanoid ragdoll diverged");
        require(world.destroy_ragdoll(90211),
            "14-body humanoid teardown failed");
        // Physical-to-skeleton handshake: sample actual Jolt body matrices
        // into a skinned animation pose without moving an authored Pawn.
        Skeleton test_rig;
        auto add_joint=[&](char const* name,int parent,math::float3 pos) {
            SkeletonJoint joint;
            joint.name=name;
            joint.parent=parent;
            joint.bind.position=pos;
            joint.bind.rotation.identity();
            test_rig.joints.push_back(joint);
            math::float4x4 identity;identity.identity();
            test_rig.inverse_bind.push_back(identity);
        };
        add_joint("pelvis",-1,{0,2.0f,0});
        add_joint("spine",0,{0,.40f,0});
        add_joint("head",1,{0,.40f,0});
        SkeletonPose skinned(test_rig);
        math::float4x4 basis;basis.identity();
        endorphin::RagdollPoseBridge bridge;
        require(bridge.start(world,90212,test_rig,skinned,basis,
            {{"pelvis",UINT32_MAX,.085f,.12f,10.f},
             {"spine",0,.085f,.12f,6.f},
             {"head",1,.085f,.12f,3.f}}),
            "Physics-to-skeleton ragdoll construction failed");
        auto const first_head=skinned.joints_world()[2].elements[3][1];
        for(int n=0;n<90;++n)world.step(1.f/120.f);
        require(bridge.sample(world,test_rig,skinned,basis,1.f),
            "Could not sample dynamic Jolt bodies into SkeletonPose");
        auto const physical_head=skinned.joints_world()[2].elements[3][1];
        require(std::isfinite(physical_head) && physical_head<first_head-.30f,
            "Skinned skeleton did not follow its physical ragdoll");
        require(bridge.stop(world),
            "Physical-to-skeleton bridge teardown failed");
        // Real possessed Pawn: one owner at a time, with full-box
        // collision clearance and native Jolt support gating recovery.
        Scene level;level.version=3;level.name="Endorphin Pawn Ownership";
        auto ids=player_blueprint::create(level,"Player",
            {0.f,0.f,0.f},"models/player.ydd");
        SceneObject obstacle;
        obstacle.name="RecoveryObstacle";
        obstacle.node.id=35001;
        obstacle.position={3.f,0.f,0.f};
        obstacle.size=2.f;
        obstacle.mass=0.f;
        level.objects.push_back(obstacle);
        PhysicsScene pawn_world(level);
        require(pawn_world.controlled_entity()==ids.pawn,
            "Endorphin QA Pawn was not possessed");
        require(pawn_world.supports_ragdoll_motor(),
            "Jolt motor handoff extension missing");
        require(pawn_world.request_ragdoll(ids.pawn),
            "Cannot request physical control handoff");
        auto const pawn_index=
            pawn_world.controlled_index().value();
        require(pawn_world.create_ragdoll(ids.pawn,rig),
            "Cannot create actor ragdoll for possessed Pawn");
        require(pawn_world.suspend_ragdoll_motor(ids.pawn,pawn_index),
            "Native Jolt did not suspend the original Pawn motor");
        require(pawn_world.ragdoll_motor_suspended(ids.pawn),
            "Suspension is not visible to gameplay");
        auto const frozen=pawn_world.scene().objects[pawn_index].position;
        for(int n=0;n<90;++n)pawn_world.step(1.f/120.f,1.f,0.f);
        auto const after_motion=pawn_world.scene().objects[pawn_index].position;
        require(std::abs(after_motion.x-frozen.x)<.03f &&
                std::abs(after_motion.z-frozen.z)<.03f,
            "Suspended Pawn was driven by movement input");
        require(pawn_world.plan_ragdoll_getup(
                    ids.pawn,pawn_index,{0.f,.45f,0.f}).has_value(),
            "Jolt planner did not find a clear ground contact");
        require(!pawn_world.plan_ragdoll_getup(
                    ids.pawn,pawn_index,{3.f,.45f,0.f}).has_value(),
            "Jolt planner approved an obstructed get-up");
        require(pawn_world.set_ragdoll_recovery(ids.pawn,true),
            "Native Jolt recovery did not freeze ragdoll bodies");
        require(pawn_world.request_ragdoll_getup(ids.pawn),
            "Get-up request rejected on active physical ragdoll");
        require(!pawn_world.restore_ragdoll_motor(ids.pawn,pawn_index,
                    {3.f,0.f,0.f}) &&
                pawn_world.ragdoll_motor_suspended(ids.pawn),
            "Occupied get-up volume incorrectly restored the Pawn");
        require(pawn_world.restore_ragdoll_motor(ids.pawn,pawn_index,
                    {0.f,0.f,0.f}),
            "Clear grounded get-up volume could not restore Pawn");
        require(!pawn_world.ragdoll_motor_suspended(ids.pawn),
            "Pawn motor still suspended after safe recovery");
        require(pawn_world.destroy_ragdoll(ids.pawn),
            "Recovered ragdoll bodies were not released");
        // Ragdoll + suspended Pawn participate in the SAME World Origin
        // transaction, with rollback of every physical limb.
        require(pawn_world.request_ragdoll(ids.pawn),
            "Cannot enter ragdoll for World Origin test");
        require(pawn_world.create_ragdoll(ids.pawn,rig),
            "Cannot recreate ragdoll for World Origin");
        require(pawn_world.suspend_ragdoll_motor(ids.pawn,pawn_index),
            "Cannot suspend Pawn for ragdoll World Origin");
        require(pawn_world.set_ragdoll_recovery(ids.pawn,true),
            "Cannot freeze Jolt ragdoll for World Origin transaction");
        auto const previous_parts=pawn_world.ragdoll_pose(ids.pawn,rig.size()).value();
        math::WorldOrigin ragdoll_origin({0.,0.,0.});
        math::WorldRebaseCoordinator rebasing(ragdoll_origin);
        auto const committed=rebasing.commit_at_barrier(
            {64.,0.,-32.},0,{pawn_world.make_world_rebase_participant()});
        require(committed.status==math::RebaseStatus::committed,
            "Ragdoll World Origin transaction rejected");
        auto const translated=pawn_world.ragdoll_pose(ids.pawn,rig.size()).value();
        for(std::size_t i=0;i<translated.size();++i)
            require(std::abs(translated[i].position[0]-
                         (previous_parts[i].position[0]-64.f))<.002f &&
                    std::abs(translated[i].position[2]-
                         (previous_parts[i].position[2]+32.f))<.002f,
                "Physical ragdoll limb failed to shift with World Origin");
        const auto rejected=rebasing.commit_at_barrier(
            {128.,0.,-32.},1,{
                pawn_world.make_world_rebase_participant(),
                {"Render",[](auto const&){return true;},
                 [](auto const&){return false;},[](auto const&){}}
            });
        require(rejected.status==math::RebaseStatus::apply_rejected &&
                ragdoll_origin.snapshot().revision==1,
            "Failed ragdoll transaction committed a wrong origin");
        auto const rolled_back=pawn_world.ragdoll_pose(ids.pawn,rig.size()).value();
        for(std::size_t i=0;i<rolled_back.size();++i)
            require(std::abs(rolled_back[i].position[0]-
                         translated[i].position[0])<.002f &&
                    std::abs(rolled_back[i].position[2]-
                         translated[i].position[2])<.002f,
                "Ragdoll limb failed physics rollback");
        require(pawn_world.ragdoll_motor_suspended(ids.pawn),
            "World Origin transaction lost Pawn ragdoll ownership");
        // In local coordinates after the shift the ground and Pawn moved.
        require(pawn_world.restore_ragdoll_motor(ids.pawn,pawn_index,
                   {-64.f,0.f,32.f}),"Cannot recover after World Origin Rebase");
        require(pawn_world.destroy_ragdoll(ids.pawn),
            "Ragdoll cleanup after World Origin failed");
        // Severe native contact estimates automatically request Endorphin
        // exactly once. No script needs to force a high-impact knockdown.
        Scene falling;falling.version=3;falling.name="Endorphin Impact";
        auto const drop_ids=player_blueprint::create(
            falling,"Player",{0.f,0.f,0.f},"models/player.ydd");
        SceneObject steel;
        steel.node.id=35002;
        steel.name="Heavy Drop";
        steel.position={0.f,7.f,0.f};
        steel.size=.95f;
        steel.mass=65.f;
        steel.node.collision=true;
        falling.objects.push_back(steel);
        PhysicsScene drop_world(falling);
        require(drop_world.controlled_entity()==drop_ids.pawn,
            "Auto-ragdoll test has no possessed Pawn");
        bool violently_hit=false;
        bool received_telemetry=false;
        for(int i=0;i<420;++i) {
            drop_world.step(1.f/120.f);
            auto const impacts=drop_world.poll_estimated_impacts(128);
            for(auto const& impact:impacts)
                received_telemetry |= impact.estimated_energy_j>0.f;
            if(drop_world.ragdoll_requested(drop_ids.pawn)) {
                violently_hit=true;
                break;
            }
        }
        require(received_telemetry,
            "Jolt impact estimates vanished from gameplay telemetry");
        require(violently_hit,
            "High-energy Jolt collision did not request automatic ragdoll");
        std::cout<<"PASS Endorphin ragdoll: 3 + 14 constrained Jolt bodies, gravity, "
                   "impulse, recovery planner, origin rebase, rollback, ownership"<<std::endl;
        return 0;
    } catch(std::exception const& e) {
        std::cerr<<"FAIL Endorphin ragdoll: "<<e.what()<<std::endl;
        return 1;
    }
}

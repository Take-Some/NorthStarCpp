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
#include <functional>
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
static void leg_axis_qa(){
    Scene scene;scene.version=3;scene.name="Anatomical leg axis";
    PhysicsScene world(scene);
    Skeleton rig;
    for(int i=0;i<4;++i){
        SkeletonJoint j;j.name="anonymous_"+std::to_string(i);j.parent=i-1;
        j.bind.position={i==1?.18f:0.f,i==0?10.f:(i==1?0.f:-.35f),0};
        j.bind.rotation.identity();rig.joints.push_back(j);
        math::float4x4 inv;inv.identity();rig.inverse_bind.push_back(inv);
    }
    SkeletonPose pose(rig);
    endorphin::RigProfile profile;
    profile.joint_count=4;profile.topology=endorphin::topology_signature(rig);
    profile.forward={0,0,-1};profile.right={-1,0,0};
    profile.bodies={{0,UINT32_MAX,.055f,.08f,5.f},{1,0,.05f,.10f,3.f},
                    {2,1,.045f,.10f,2.f},{3,2,.04f,.05f,1.f}};
    profile.fit_geometry=true;profile.active_seconds=.8f;
    profile.muscles.resize(4,{8.f,1.f,70.f,.95f,.95f,-.65f,.65f});
    profile.support_limbs.push_back({1,2,3});
    profile.hinge_limbs.push_back({1,2,3,-1,2.4f});
    require(endorphin::valid_profile(rig,profile),"Invalid leg profile");
    math::float4x4 basis;basis.identity();
    endorphin::RagdollPoseBridge bridge;
    constexpr uint64_t actor=90411;
    require(bridge.start(world,actor,rig,pose,basis,profile.bodies,true,nullptr,&profile),"Leg creation failed");
    require(profile.support_limbs[0].knee_pole_local.z<-.99f,"Reversed knee pole");
    require(world.configure_ragdoll_muscles(actor,profile.muscles),"Leg muscles rejected");
    std::vector<NorthStarRagdollMotorTarget> targets(4,{{0,0,0,1},1});
    targets[0].strength=0;
    auto set=[&](unsigned i,math::float3 axis,float angle){
        auto q=math::quaternion(axis,angle);
        targets[i]={{q.x,q.y,q.z,q.w},1};
    };
    auto rotate=[](math::quaternion q,math::float3 v){
        q.conjugate();return math::create_rotation(q).transform_direction(v);
    };
    auto measure=[&](){
        auto p=world.ragdoll_pose(actor,4).value();
        auto a=math::normalize_safe(endorphin::step_pos(p[2])-endorphin::step_pos(p[1]),{0,-1,0});
        auto b=math::normalize_safe(endorphin::step_pos(p[3])-endorphin::step_pos(p[2]),a);
        auto axis=rotate(endorphin::step_rot(p[1]),{-1,0,0});
        float flex=std::atan2(math::cross_product(a,b).dot_product(axis),a.dot_product(b));
        auto twist=[&](unsigned i){
            auto q=endorphin::step_rot(p[i-1]);q.conjugate();q=(q*endorphin::step_rot(p[i])).normalize();
            return std::abs(2.f*std::atan2(q.y,std::abs(q.w)));
        };
        return std::array<float,3>{flex,twist(1),twist(3)};
    };
    // Demand impossible reverse knee bend and axial rotations. Actual
    // rigid-body motion, not clamped target values, determines acceptance.
    set(1,{0,1,0},1.3f);set(2,{1,0,0},1.2f);set(3,{0,1,0},1.3f);
    for(int i=0;i<36;++i){require(world.drive_ragdoll_muscles(actor,targets),"Leg motors rejected");world.step(1.f/120.f);}
    auto reverse=measure();
    std::cout<<"LEG reverse="<<reverse[0]<<" hip_twist="<<reverse[1]<<" ankle_twist="<<reverse[2]<<"\n";
    require(reverse[0]>-.12f&&reverse[0]<.20f&&reverse[1]<.35f&&reverse[2]<.22f,"Anatomical reverse or axial twist exceeded");
    set(1,{0,1,0},0);set(2,{-1,0,0},1.1f);set(3,{0,1,0},0);
    for(int i=0;i<48;++i){require(world.drive_ragdoll_muscles(actor,targets),"Flex motor rejected");world.step(1.f/120.f);}
    auto forward=measure();
    auto audit=world.ragdoll_joint_audit(actor).value();
    float anchor=0,limit=0;
    for(auto a:audit){anchor=std::max(anchor,a.anchor_error_m);limit=std::max(limit,a.angular_limit_error_rad);}
    std::cout<<"LEG flex="<<forward[0]<<" anchor_m="<<anchor<<" limit_rad="<<limit<<"\n";
    require(forward[0]>.35f&&forward[0]<2.5f&&anchor<.03f&&limit<.10f,"Forward flex or physical integrity failed");
    set(2,{1,0,0},1.2f);
    for(int i=0;i<72;++i){require(world.drive_ragdoll_muscles(actor,targets),"Extension motor rejected");world.step(1.f/120.f);}
    auto extended=measure();
    std::cout<<"LEG extended="<<extended[0]<<"\n";
    require(extended[0]>-.12f&&extended[0]<.20f,"Extension command flexed knee instead");
    require(world.disable_ragdoll_muscles(actor),"Passive limit test could not disable motors");
    float min_flex=10.f,max_flex=-10.f,max_hip=0,max_ankle=0;
    for(int i=0;i<120;++i){
        world.step(1.f/120.f);auto v=measure();
        min_flex=std::min(min_flex,v[0]);max_flex=std::max(max_flex,v[0]);
        max_hip=std::max(max_hip,v[1]);max_ankle=std::max(max_ankle,v[2]);
    }
    std::cout<<"LEG passive flex=["<<min_flex<<","<<max_flex<<"] hip="<<max_hip<<" ankle="<<max_ankle<<"\n";
    require(min_flex>-.15f&&max_flex<2.55f&&max_hip<.4f&&max_ankle<.26f,
        "Passive leg anatomy exceeded");
    require(bridge.stop(world),"Leg cleanup failed");
}
struct StepMeasurement {
    unsigned ticks=0;float lift=0,travel=0,impulse=0,stability=0,root_drop=0,final_error=0;
};
static int physical_step_qa(bool disturbance=false,unsigned batch=0,StepMeasurement* measurement=nullptr) {
    Scene scene;scene.version=3;scene.name="Physical step test";
    PhysicsScene world(scene);
    constexpr uint64_t actor=90401;
    std::vector<NorthStarRagdollPart> rig;
    std::vector<NorthStarRagdollGeometry> geometry;
    std::vector<uint32_t> parents;
    auto add=[&](uint32_t parent,float x,float y,float z,float mass,float r,float h,
        math::float3 axis,math::float3 offset){
        auto p=part(parent,y,mass);p.position[0]=x;p.position[2]=z;p.radius=r;p.half_length=h;
        rig.push_back(p);parents.push_back(parent);
        geometry.push_back({{offset.x,offset.y,offset.z},{axis.x,axis.y,axis.z},{0,1,0},{1,0,0}});
    };
    // Deliberately compact physical test rig with a broad heavy stance foot.
    // No kinematic body, external root support, teleport or synthetic contacts.
    add(UINT32_MAX,0,.64f,0,3,.08f,.10f,{1,0,0},{0,0,0});
    add(0,-.15f,.64f,0,1,.045f,.10f,{0,1,0},{0,-.13f,.035f});
    add(1,-.15f,.35f,.08f,1,.045f,.09f,{0,1,0},{0,-.13f,-.04f});
    add(2,-.15f,.08f,0,12,.08f,.13f,{1,0,0},{0,0,0});
    add(0,.15f,.64f,0,1,.045f,.10f,{0,1,0},{0,-.13f,.035f});
    add(4,.15f,.35f,.08f,1,.045f,.09f,{0,1,0},{0,-.13f,-.04f});
    add(5,.15f,.08f,0,.8f,.065f,.07f,{0,0,1},{0,-.015f,0});
    require(world.create_ragdoll_geometry(actor,rig,geometry),"Step fixture creation failed");
    std::vector<NorthStarRagdollMuscle> muscles(rig.size(),{8.f,1.f,150.f,1.5f,1.5f,-1.2f,1.2f});
    require(world.configure_ragdoll_muscles(actor,muscles),"Step muscle configuration failed");
    std::vector<NorthStarRagdollMotorTarget> base(rig.size(),{{0,0,0,1},1});
    base[0].strength=0;
    std::vector<endorphin::RigProfile::SupportLimb> limbs{{1,2,3},{4,5,6}};
    constexpr float dt=1.f/120.f;
    for(int n=0;n<18;++n){require(world.drive_ragdoll_muscles(actor,base),"Warmup command rejected");world.step(dt);}
    auto get_balance=[&](){
        auto mass=world.observe_ragdoll_mass(actor).value();
        auto contacts=world.ragdoll_contacts(actor).value();
        return endorphin::evaluate_balance(mass,9.81f,&contacts).value();
    };
    auto b=get_balance();auto pose=world.ragdoll_pose(actor,rig.size()).value();
    const auto start=endorphin::step_pos(pose[6]);
    std::cout<<"INITIAL load="<<b.normal_load_n<<" left="<<b.part_load_n[3]
        <<" right="<<b.part_load_n[6]<<" margin="<<b.margin
        <<" foot=("<<start.x<<","<<start.y<<","<<start.z<<")\n";
    require(b.grounded&&b.part_load_n[3]>b.part_load_n[6],"Fixture has no measured stance load");
    auto site=world.ragdoll_step_site(actor,6,{start.x,0,start.z+.10f});
    require(site.has_value(),"Clear landing site rejected");
    require(!world.ragdoll_step_site(actor,6,{start.x,2,start.z+.1f}),"Airborne landing site accepted");
    endorphin::StepExecution step;
    // Explicit candidate isolates physical execution from prediction, which
    // is separately exercised on the real 17-body character in Player.
    endorphin::StepPlan plan{limbs[1],{start.x,0,start.z+.10f},.8f,.10f};
    require(step.begin(plan,*site,pose,b,limbs),"Step begin rejected");
    require(world.set_ragdoll_step_servo(actor,true),"Step stiffness servo rejected");
    float max_travel=0,max_lift=0,min_stance=1.e9f;unsigned ticks=0;
    float initial_root=pose[0].position[1],min_root=initial_root;
    bool disturbed=false;unsigned unsupported_ticks=0;
    std::cout<<"tick,phase,foot_x,foot_y,foot_z,stance_n,swing_n,margin,impulse_ns\n";
    auto command=[&](unsigned n){

        auto targets=base;
        require(step.motor_targets(pose,parents,targets),"Motor IK rejected");
        if(n%10==0){
            auto tq=step.target();std::cout<<"TRACK n="<<n<<" goal="<<tq.x<<","<<tq.y<<","<<tq.z;
            for(int i:{1,2,3,4,5,6}){auto q=endorphin::step_rot(pose[parents[i]]);q.conjugate();q=q*endorphin::step_rot(pose[i]);auto const& t=targets[i].rotation;
              std::cout<<" part="<<i<<" actual="<<q.x<<","<<q.y<<","<<q.z<<","<<q.w<<" target="<<t[0]<<","<<t[1]<<","<<t[2]<<","<<t[3];}
            auto root=endorphin::step_pos(pose[0]);
            std::cout<<" root="<<root.x<<","<<root.y<<","<<root.z<<" COM="<<b.com[0]<<","<<b.com[1]<<","<<b.com[2]
                <<" rootrot="<<pose[0].rotation[0]<<","<<pose[0].rotation[1]<<","<<pose[0].rotation[2]<<","<<pose[0].rotation[3]<<" shift="<<step.body_shift.x<<","<<step.body_shift.z<<"\n";
        }
        if(disturbance&&!disturbed&&step.phase==endorphin::StepPhase::Swing){
            require(world.ragdoll_impulse(actor,{0,80,0}),"External disturbance rejected");
            disturbed=true;
        }
        auto pre=world.ragdoll_pose(actor,rig.size()).value();
        require(world.drive_ragdoll_muscles(actor,targets),"Motor submission failed");
        auto post=world.ragdoll_pose(actor,rig.size()).value();
        for(std::size_t i=0;i<pre.size();++i)
            require(endorphin::step_pos(pre[i]).similar(endorphin::step_pos(post[i]),1.e-6f),
                "Motor submission teleported a physical segment");
    };
    auto observe=[&](unsigned n){
        ++ticks;
        pose=world.ragdoll_pose(actor,rig.size()).value();b=get_balance();
        auto c=world.ragdoll_contacts(actor).value();step.update(dt,b,pose,c,limbs);
        auto foot=endorphin::step_pos(pose[6]);
        max_lift=std::max(max_lift,foot.y-start.y);
        max_travel=std::max(max_travel,std::hypot(foot.x-start.x,foot.z-start.z));
        min_stance=std::min(min_stance,b.part_load_n[3]);
        min_root=std::min(min_root,pose[0].position[1]);
        if(disturbed&&!b.grounded)++unsupported_ticks;
        for(auto const& p:pose)
            require(endorphin::step_pos(p).valid()&&endorphin::step_rot(p).valid(),
                "Non-finite physical pose");
        std::cout<<n<<","<<unsigned(step.phase)<<","<<foot.x<<","<<foot.y<<","<<foot.z
            <<","<<b.part_load_n[3]<<","<<b.part_load_n[6]<<","<<b.margin<<","<<step.landing_impulse<<"\n";
    };
    if(!batch){
        for(unsigned n=0;n<160&&step.running();++n){
            command(n);world.step(dt);observe(n);
        }
    }else{
        require(world.supports_fixed_callback(),"Native fixed callback missing");
        unsigned issued=0;
        bool callback_failed=false;
        std::function<void(float)> on_tick=[&](float actual_dt){
            if(callback_failed)return;
            try{
                require(std::abs(actual_dt-dt)<1.e-7f,"Unexpected fixed timestep");
                if(issued>ticks&&step.running())observe(ticks);
                if(!step.running()||issued>=160)return;
                command(issued++);
            }catch(...){callback_failed=true;}
        };
        require(world.set_fixed_callback([](void* ctx,float dt){
            (*static_cast<std::function<void(float)>*>(ctx))(dt);
        },&on_tick),"Fixed callback install failed");
        for(unsigned n=0;n<160&&step.running()&&!callback_failed&&issued<160;++n){
            world.step(dt*float(batch));
            if(issued>ticks&&step.running())observe(ticks);
        }
        require(world.set_fixed_callback(nullptr,nullptr),"Fixed callback detach failed");
        require(!callback_failed,"Fixed callback validation failed");
        require(issued==ticks,"Fixed callback count disagrees with observations");
        std::cout<<"CADENCE batch="<<batch<<" fixed_commands="<<issued<<"\n";
    }
    if(measurement)*measurement={ticks,max_lift,max_travel,step.landing_impulse,step.stable_time,
        initial_root-min_root,(endorphin::step_pos(pose[6])-step.goal).magnitude()};
    std::cout<<"PHYSICAL_STEP phase="<<unsigned(step.phase)<<" ticks="<<ticks
        <<" lift_m="<<max_lift<<" travel_m="<<max_travel<<" released="<<step.released
        <<" landing_impulse_ns="<<step.landing_impulse<<" stable_s="<<step.stable_time
        <<" minimum_stance_n="<<min_stance<<" root_drop_m="<<initial_root-min_root
        <<" final_error_m="<<(endorphin::step_pos(pose[6])-step.goal).magnitude()
        <<" unsupported_ticks="<<unsupported_ticks<<"\n";
    require(world.set_ragdoll_step_servo(actor,false),"Servo reset failed");
    require(world.destroy_ragdoll(actor),"Fixture cleanup failed");
    if(disturbance){
        require(disturbed&&unsupported_ticks>=8&&step.phase==endorphin::StepPhase::Aborted&&
            step.landing_impulse==0,"Loss of support must physically abort the step");
        return 0;
    }
    require(initial_root-min_root<.10f,"Body collapsed during physical step");
    require((endorphin::step_pos(pose[6])-step.goal).magnitude()<.075f,"Terminal missed validated target");
    require(max_lift>.025f&&max_travel>.04f,"Physical foot lift/travel not achieved");
    require(step.phase==endorphin::StepPhase::Complete,"Full physical step did not stabilize");
    return 0;
}
int main(int argc,char** argv) {
    try {
        if(argc>1&&std::string(argv[1])=="--leg-axis"){leg_axis_qa();return 0;}
        if(argc>1&&std::string(argv[1])=="--fixed-cadence"){
            StepMeasurement a,b,c;
            physical_step_qa(false,1,&a);physical_step_qa(false,2,&b);physical_step_qa(false,4,&c);
            for(auto m:{b,c}){
                require(m.ticks==a.ticks,"Frame batching changed physical step duration");
                require(std::abs(m.lift-a.lift)<.001f&&std::abs(m.travel-a.travel)<.001f&&
                    std::abs(m.impulse-a.impulse)<.02f&&std::abs(m.stability-a.stability)<1.e-5f&&
                    std::abs(m.root_drop-a.root_drop)<.001f&&std::abs(m.final_error-a.final_error)<.001f,
                    "Frame batching changed physical acceptance metrics");
            }
            std::cout<<"PASS cadence 120/60/30 Hz, fixed ticks="<<a.ticks<<"\n";
            return 0;
        }
        if(argc>1&&std::string(argv[1])=="--physical-step")return physical_step_qa();
        if(argc>1&&std::string(argv[1])=="--physical-step-disturbance")return physical_step_qa(true);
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
        // A new collision while waiting must invalidate stale clearance.
        observation.linear_speed_mps=.8f;
        recovery.update(observation,.1f);
        require(recovery.phase()==endorphin::Phase::Ragdoll &&
                recovery.quiet_seconds()==0.f,
            "Disturbed body retained stale get-up readiness");
        observation.linear_speed_mps=.03f;
        for(int n=0;n<8;++n)recovery.update(observation,.1f);
        require(recovery.phase()==endorphin::Phase::AwaitingGetUp,
            "Settled body did not reacquire recovery readiness");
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
        require(world.supports_ragdoll_geometry(),"Missing geometry API");
        {
            auto p0=part(UINT32_MAX,10.f,8.f),p1=part(0,10.4f,2.f);
            NorthStarRagdollGeometry g0{{.2f,0,0},{1,0,0},{0,1,0},{1,0,0}};
            NorthStarRagdollGeometry g1{{0,.1f,0},{0,1,0},{0,1,0},{1,0,0}};
            require(world.create_ragdoll_geometry(90302,{p0,p1},{g0,g1}),"Fitted rig rejected");
            auto observed=world.observe_ragdoll_mass(90302).value();
            auto pose=world.ragdoll_pose(90302,2).value();
            require(std::abs(observed[0].center[0]-.2f)<.001f&&
                    std::abs(pose[0].position[0])<.001f,"COM offset moved the skeletal origin");
            auto balance=endorphin::evaluate_balance(observed).value();
            require(std::abs(balance.mass-10.f)<.001f&&std::abs(balance.com[0]-.16f)<.001f&&
                    !balance.grounded,"Fitted rig COM or airborne state incorrect");
            require(world.destroy_ragdoll(90302),"Fitted rig cleanup failed");
            std::vector<NorthStarRagdollMassState> support(4);
            for(unsigned i=0;i<4;++i){
                auto& v=support[i];v.mass=2.5f;v.center[1]=1.f;v.supported=1;
                v.support[0]=(i&1)?.3f:-.3f;v.support[2]=(i&2)?.2f:-.2f;
            }
            auto stable=endorphin::evaluate_balance(support).value();
            require(stable.stable&&stable.margin>.19f,"Stable polygon rejected");
            for(auto& v:support)v.velocity[0]=2.f;
            auto falling=endorphin::evaluate_balance(support).value();
            require(!falling.stable&&falling.capture.x>.6f&&falling.muscle_scale<1.f&&
                falling.correction_part!=UINT32_MAX&&falling.correction_axis[2]<-.99f&&
                falling.correction_angle>0.f&&falling.correction_angle<=.12f,
                "Capture-point instability ignored");
            for(auto& v:support)v.support_velocity[0]=2.f;
            require(endorphin::evaluate_balance(support)->stable,"Moving support produced fake instability");
            std::cout<<"PASS fitted COM x="<<balance.com[0]<<" mass="<<balance.mass
                <<" stable margin="<<stable.margin<<" moving capture="<<falling.capture.x<<"\n";
        }
        {
            constexpr uint64_t actor=90303;
            auto a=part(UINT32_MAX,.215f,8.f),b=part(0,.215f,2.f);
            a.position[0]=-.3f;b.position[0]=.3f;
            require(world.create_ragdoll(actor,{a,b}),"Contact rig creation failed");
            require(world.ragdoll_contacts(actor)->empty(),"Contact reported before solving");
            double force=0,heavy=0,light=0;unsigned sampled=0;
            for(unsigned n=0;n<48;++n){
                world.step(1.f/120.f);
                auto contacts=world.ragdoll_contacts(actor).value();
                if(n<12)continue;
                double total=0,first=0,second=0;
                for(auto const& c:contacts){
                    require(c.part<2&&c.normal_impulse_ns>0&&c.step_seconds>0,
                            "Invalid solved contact sample");
                    if(c.normal[1]<.58f)continue;
                    require(std::abs(c.point[1])<.03f,"Solver point outside floor");
                    double load=c.normal_impulse_ns*c.normal[1]/c.step_seconds;
                    total+=load;(c.part==0?first:second)+=load;
                }
                if(total>0){force+=total;heavy+=first;light+=second;++sampled;}
            }
            require(sampled>=20,"No persistent solved support");
            force/=sampled;heavy/=sampled;light/=sampled;
            require(std::abs(force-98.1)<8.0,"Measured normal force does not match weight");
            require(heavy>light&&light>0,"Measured load did not distinguish segments");
            auto observed=world.observe_ragdoll_mass(actor).value();
            require(observed[0].supported||observed[1].supported,"Real support not delivered");
            const auto contacts=world.ragdoll_contacts(actor).value();
            auto measured=endorphin::evaluate_balance(observed,9.81f,&contacts).value();
            require(measured.measured_contacts&&measured.grounded&&
                    measured.normal_load_n>80&&measured.normal_load_n<120&&
                    std::abs(measured.center_of_pressure[0]+.18f)<.04f,
                    "Solver force-weighted pressure center incorrect");
            std::cout<<"PASS center of pressure x="<<measured.center_of_pressure[0]
                <<" N="<<measured.normal_load_n<<"\n";
            std::cout<<"PASS solved contacts samples="<<sampled<<" total N="<<force
                <<" heavy N="<<heavy<<" light N="<<light<<"\n";
            require(world.destroy_ragdoll(actor),"Contact cleanup failed");
            require(!world.ragdoll_contacts(actor),"Destroyed actor retained contacts");
        }
        {
            // A generic branching physical hierarchy, no names required.
            endorphin::BalanceState balance;
            balance.mass=10;balance.measured_contacts=true;balance.grounded=true;
            balance.stable=false;balance.margin=-.20f;balance.capture={.46f,0};
            balance.normal_load_n=98.1f;balance.part_load_n={0,0,0,78.48f,0,0,19.62f};
            std::vector<uint32_t> parents{UINT32_MAX,0,1,2,0,4,5};
            auto gains=endorphin::coordinate_muscles(balance,parents);
            require(gains[1]>gains[4]&&gains[1]==gains[2]&&gains[2]==gains[3],
                    "Weight transfer not propagated through supporting chain");
            std::vector<NorthStarRagdollPartPose> poses(7);
            auto place=[&](int i,float x,float y,float z){
                poses[i].position[0]=x;poses[i].position[1]=y;poses[i].position[2]=z;
            };
            place(1,-.2f,.60f,0);place(2,-.2f,.32f,.18f);place(3,-.2f,.05f,0);
            place(4,.2f,.60f,0);place(5,.2f,.32f,.18f);place(6,.2f,.05f,0);
            std::vector<endorphin::RigProfile::SupportLimb> limbs{{1,2,3},{4,5,6}};
            auto step=endorphin::plan_compensating_step(balance,poses,limbs);
            require(step&&step->limb.terminal==6&&step->support_load_share>.79f&&
                    step->target[0]>.24f,"Step planner did not select unloaded limb");
            balance.part_load_n={0,0,0,0,0,0,0};
            require(!endorphin::plan_compensating_step(balance,poses,limbs),
                    "Unsupported step was authorized");
            std::cout<<"PASS chain coordination loaded="<<gains[1]<<" swing="<<gains[4]
                <<" step candidate x="<<step->target[0]<<" travel="<<step->travel<<"\n";
        }
        require(world.supports_active_ragdoll(),"Missing active ragdoll API");
        {
            constexpr std::uint64_t actor=90301;
            std::vector<NorthStarRagdollPart> active_rig{
                part(UINT32_MAX,20.f,5.f),part(0,20.4f,5.f)};
            require(world.create_ragdoll(actor,active_rig),"Active rig creation failed");
            const NorthStarRagdollMuscle muscle{5.f,1.f,40.f,1.f,1.f,-.6f,.6f};
            std::vector<NorthStarRagdollMuscle> muscles(2,muscle);
            require(world.configure_ragdoll_muscles(actor,muscles),"Muscle setup rejected");
            auto invalid=muscles;invalid[1].torque_nm=-1.f;
            require(!world.configure_ragdoll_muscles(actor,invalid),"Negative torque accepted");
            std::vector<NorthStarRagdollMotorTarget> targets{
                {{0,0,0,1},0},{{0,0,std::sin(.25f),std::cos(.25f)},1}};
            auto angle=[](auto const& poses){
                auto const* a=poses[0].rotation;auto const* b=poses[1].rotation;
                return 2.f*std::acos(std::clamp(std::abs(a[0]*b[0]+a[1]*b[1]+a[2]*b[2]+a[3]*b[3]),0.f,1.f));
            };
            auto initial=world.ragdoll_pose(actor,2).value();
            require(world.drive_ragdoll_muscles(actor,targets),"Motor target rejected");
            auto immediate=world.ragdoll_pose(actor,2).value();
            require(angle(immediate)<.001f&&immediate[0].position[1]==initial[0].position[1],
                "Motor submission teleported a physical body");
            for(int n=0;n<24;++n){require(world.drive_ragdoll_muscles(actor,targets),"Refresh rejected");world.step(1.f/60.f);}
            auto powered=world.ragdoll_pose(actor,2).value();
            float tracking=angle(powered);
            require(std::abs(tracking-.5f)<.10f,"Solver motor did not reach target");
            require(powered[0].position[1]<initial[0].position[1]-.4f,
                "Motor canceled free-fall gravity");
            auto const& hit=powered[1].position;
            require(world.ragdoll_impulse_at(actor,1,{6,0,0},{hit[0],hit[1]+.12f,hit[2]}),
                "External impulse rejected for active ragdoll");
            for(int n=0;n<3;++n){require(world.drive_ragdoll_muscles(actor,targets),"Refresh rejected");world.step(1.f/60.f);}
            float deflected=angle(world.ragdoll_pose(actor,2).value());
            require(std::abs(deflected-tracking)>.025f,"Active muscle ignored external impact");
            for(int n=0;n<24;++n){require(world.drive_ragdoll_muscles(actor,targets),"Refresh rejected");world.step(1.f/60.f);}
            float recovered=angle(world.ragdoll_pose(actor,2).value());
            require(std::abs(recovered-.5f)<.12f,"Motor failed to recover after impulse");
            require(world.disable_ragdoll_muscles(actor),"Muscle release failed");
            auto before=world.ragdoll_pose(actor,2).value();
            targets[1].strength=0;targets[1].rotation[2]=0;targets[1].rotation[3]=1;
            require(world.drive_ragdoll_muscles(actor,targets),"Zero strength rejected");
            for(int n=0;n<4;++n)world.step(1.f/60.f);
            auto relaxed=world.ragdoll_pose(actor,2).value();
            require(std::abs(angle(relaxed))>.15f,"Disabled motor still tracks target");
            std::cout<<"PASS active muscles target=0.5 actual="<<tracking
                <<" deflected="<<deflected<<" recovered="<<recovered
                <<" gravity drop="<<initial[0].position[1]-powered[0].position[1]<<" m\n";
            require(world.destroy_ragdoll(actor),"Active rig cleanup failed");
        }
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
        auto kicked=world.ragdoll_pose(90210,rig.size()).value();
        double momentum=0.;
        for(std::size_t i=0;i<rig.size();++i){
            const auto dv=kicked[i].velocity[0]-(*after)[i].velocity[0];
            momentum+=rig[i].mass*dv;
            require(std::abs(dv-12.f/19.f)<.002f,
                "Whole-body impulse induced artificial joint stress");
        }
        require(std::abs(momentum-12.)<.02,
            "Whole-body impulse multiplied momentum by body count");
        const auto& hit=kicked[2].position;
        require(world.ragdoll_impulse_at(90210,2,{0,0,3.f},
            {hit[0],hit[1]+.03f,hit[2]}),"Local segment impulse unavailable");
        auto struck=world.ragdoll_pose(90210,rig.size()).value();
        for(std::size_t i=0;i<rig.size();++i)
            require(std::abs(struck[i].velocity[2]-kicked[i].velocity[2]-
                (i==2?1.f:0.f))<.002f,"Localized impulse affected wrong body");
        bool bad_part=false;
        try{world.ragdoll_impulse_at(90210,9,{1,0,0},{0,0,0});}
        catch(std::exception const&){bad_part=true;}
        require(bad_part,"Invalid part index accepted");
        std::cout<<"PASS total momentum N*s="<<momentum
                 <<" local segment delta-v=1 m/s"<<std::endl;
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
        add_joint("helper",1,{0,.18f,0});
        add_joint("head",2,{0,.22f,0});
        endorphin::RigProfile profile;
        profile.joint_count=static_cast<std::uint32_t>(test_rig.joints.size());
        profile.topology=endorphin::topology_signature(test_rig);
        profile.bodies={{0,UINT32_MAX,.085f,.12f,10.f},
                        {1,0,.085f,.12f,6.f},{3,1,.085f,.12f,3.f}};
        profile.support=0;profile.orientation=1;profile.camera=2;
        require(endorphin::valid_profile(test_rig,profile),"Indexed profile rejected");
        for(std::size_t i=0;i<test_rig.joints.size();++i)
            test_rig.joints[i].name="arbitrary_"+std::to_string(i);
        require(endorphin::valid_profile(test_rig,profile),"Renaming bones changed physics profile");
        auto altered=test_rig;altered.joints[3].parent=0;
        require(!endorphin::valid_profile(altered,profile),"Incompatible topology accepted");
        auto invalid=profile;invalid.bodies[2].joint=1;
        require(!endorphin::valid_profile(test_rig,invalid),"Duplicate joint accepted");
        auto parsed=endorphin::parse_profile("NorthStarEndorphin 1\ntopology "+
            std::to_string(profile.joint_count)+" "+std::to_string(profile.topology)+
            "\nroles 0 1 2\nbody 0 4294967295 .085 .12 10\nbody 1 0 .085 .12 6\nbody 3 1 .085 .12 3\n",test_rig);
        require(parsed.bodies.size()==3&&parsed.camera==2,"Profile parser lost roles");
        auto inferred=endorphin::infer_rig_profile(test_rig,19.f);
        require(inferred.has_value(),"Unnamed hierarchy inference failed");
        auto fitted=endorphin::fit_segments(test_rig,inferred->bodies);
        require(fitted.size()==inferred->bodies.size(),"Auto geometry rejected");
        float mass=0;for(auto const& b:inferred->bodies)mass+=b.mass;
        require(std::abs(mass-19.f)<.001f,"Automatic mass budget changed");
        SkeletonPose skinned(test_rig);
        math::float4x4 basis;basis.identity();
        endorphin::RagdollPoseBridge bridge;
        require(bridge.start(world,90212,test_rig,skinned,basis,
            {{0,UINT32_MAX,.085f,.12f,10.f},
             {1,0,.085f,.12f,6.f},
             {3,1,.085f,.12f,3.f}}),
            "Physics-to-skeleton ragdoll construction failed");
        require(world.ragdoll_part_count(90212)==3,"Dynamic count incorrect");
        require(world.set_ragdoll_camera_part(90212,2),"Camera role rejected");
        require(world.ragdoll_camera_position(90212).has_value(),"Camera role unreadable");
        require(!world.set_ragdoll_camera_part(90212,9),"Invalid camera accepted");
        bool wrong_count=false;
        try{world.ragdoll_pose(90212,16);}catch(std::exception const&){wrong_count=true;}
        require(wrong_count,"Incorrect ragdoll count accepted");
        auto const first_head=skinned.joints_world()[3].elements[3][1];
        for(int n=0;n<90;++n)world.step(1.f/120.f);
        require(bridge.sample(world,test_rig,skinned,basis,1.f),
            "Could not sample dynamic Jolt bodies into SkeletonPose");
        auto const physical_head=skinned.joints_world()[3].elements[3][1];
        require(std::isfinite(physical_head) && physical_head<first_head-.30f,
            "Skinned skeleton did not follow its physical ragdoll");
        auto actual=world.ragdoll_pose(90212,3).value();
        auto const& skinned_head=skinned.joints_world()[3];
        require(std::hypot(skinned_head.elements[3][0]-actual[2].position[0],
                           skinned_head.elements[3][1]-actual[2].position[1],
                           skinned_head.elements[3][2]-actual[2].position[2])<.002f,
                "Intermediate helper left physical skinning out of sync");
        auto audit=bridge.pose_audit();
        require(audit.mapped==3&&audit.position_error<.003f&&audit.angle_error<.015f,
            "Physics-to-skeleton rotation/position mismatch");
        // Explicit physical key must win even when an imported mirror helper
        // tries to overwrite it. Use a rotated, non-identity world basis.
        auto mirrored=test_rig;mirrored.mirrored_helpers.push_back({3,1});
        SkeletonPose mirrored_pose(mirrored);
        auto rotated=math::create_rotation_y(.67f);
        rotated.elements[3][0]=2.f;
        endorphin::RagdollPoseBridge mirror_bridge;
        require(mirror_bridge.start(world,90213,mirrored,mirrored_pose,rotated,profile.bodies,true),
            "Rotated mirror fixture rejected");
        // Check initial pose continuity independently of the physics->render
        // audit: a conjugation error can be self-consistent but still wrong.
        auto entry=mirrored_pose.joints_world();
        require(mirror_bridge.sample(world,mirrored,mirrored_pose,rotated,1.f),
            "Initial rotated physics pose rejected");
        for(auto const& b:profile.bodies){
            auto before=entry[b.joint]*rotated;
            auto after=mirrored_pose.joints_world()[b.joint]*rotated;
            for(unsigned row=0;row<4;++row)
                for(unsigned col=0;col<3;++col)
                    require(std::abs(before.elements[row][col]-after.elements[row][col])<.002f,
                        "Initial orientation discontinuity in ragdoll handoff");
        }
        auto fits=endorphin::fit_segments(mirrored,profile.bodies);
        auto observed=world.observe_ragdoll_mass(90213).value();
        for(std::size_t i=0;i<fits.size();++i){
            auto expected=(entry[profile.bodies[i].joint]*rotated).transform_position(fits[i].center);
            require((expected-math::float3{observed[i].center[0],observed[i].center[1],
                observed[i].center[2]}).magnitude()<.002f,
                "Native shape COM does not align with rotated bone");
        }
        for(int n=0;n<40;++n){
            world.step(1.f/120.f);
            require(mirror_bridge.sample(world,mirrored,mirrored_pose,rotated,1.f),
                "Mirrored helper overwrote physics authority");
        }
        auto mirror_audit=mirror_bridge.pose_audit();
        require(mirror_audit.mapped==3&&mirror_audit.position_error<.003f&&mirror_audit.angle_error<.015f,
            "Rotated mapped pose error");
        std::cout<<"PASS skeleton audit mapped="<<mirror_audit.mapped<<" position_m="
            <<mirror_audit.position_error<<" angle_rad="<<mirror_audit.angle_error<<"\n";
        require(mirror_bridge.stop(world),"Mirror fixture cleanup failed");
        auto long_rig=test_rig;
        long_rig.joints.insert(long_rig.joints.begin(),SkeletonJoint{"virtual_root",-1,{}});
        long_rig.inverse_bind.insert(long_rig.inverse_bind.begin(),basis);
        for(std::size_t j=1;j<long_rig.joints.size();++j)++long_rig.joints[j].parent;
        SkeletonPose stretched(long_rig);
        auto dirty=stretched.local_transforms();
        dirty[2].position=dirty[2].position*1.8f;
        dirty[3].position=dirty[3].position*1.5f;
        dirty[2].scale={1.4f,1.4f,1.4f};
        stretched.set_local_transforms(long_rig,dirty,std::vector<std::uint8_t>(dirty.size(),1),true);
        auto root_before=stretched.joints_world()[1].transform_position({0,0,0});
        auto bindings=profile.bodies;
        for(auto& b:bindings)++b.joint;
        endorphin::RagdollPoseBridge rigid_bridge;
        require(rigid_bridge.start(world,90214,long_rig,stretched,basis,bindings,true),
            "Rigid entry normalization rejected");
        auto bodies=world.ragdoll_pose(90214,bindings.size()).value();
        require((endorphin::step_pos(bodies[0])-root_before).magnitude()<.002f,
            "Canonicalizing input teleported physical root");
        for(unsigned frame=0;frame<60;++frame){
            world.step(1.f/120.f);
            require(rigid_bridge.sample(world,long_rig,stretched,basis,1.f),"Rigid physical sample rejected");
            auto a=rigid_bridge.pose_audit();
            require(a.mapped==3&&a.bone_length_error<.0001f&&a.world_length_error<.001f&&a.scale_error<.0001f,
                "Bind geometry changed under simulation");
        }
        auto rigid_audit=rigid_bridge.pose_audit();
        std::cout<<"PASS bind integrity local_m="<<rigid_audit.bone_length_error
            <<" world_m="<<rigid_audit.world_length_error<<" scale="<<rigid_audit.scale_error<<"\n";
        require(rigid_bridge.stop(world),"Rigid fixture cleanup failed");
        // Legacy shape mode must not bypass the geometry contract. Also
        // cover partial blends, recovery normalization, and a helper branch.
        auto legacy=long_rig;
        legacy.secondary_palette_constraints.push_back({3,1,2,.5f});
        SkeletonPose legacy_pose(legacy);
        legacy_pose.set_local_transforms(legacy,dirty,
            std::vector<std::uint8_t>(dirty.size(),1),true);
        endorphin::RagdollPoseBridge legacy_bridge;
        require(legacy_bridge.start(world,90215,legacy,legacy_pose,basis,bindings,false),
            "Legacy rigid entry rejected");
        for(unsigned frame=0;frame<120;++frame){
            world.step(1.f/120.f);
            const float alpha=frame%3==0?0.f:frame%3==1?.35f:1.f;
            auto previous=legacy_pose.joints_world()[bindings.front().joint].transform_position({0,0,0});
            require(legacy_bridge.sample(world,legacy,legacy_pose,basis,alpha),
                "Legacy/partial blend rigid sample rejected");
            if(alpha==0.f)
                require((legacy_pose.joints_world()[bindings.front().joint].transform_position({0,0,0})-
                    previous).magnitude()<.0001f,"Zero blend moved physical root");
            auto a=legacy_bridge.pose_audit();
            require(a.bone_length_error<.0001f&&a.world_length_error<.001f&&a.scale_error<.0001f,
                "Legacy/partial blend changed bind geometry");
            auto expected=legacy.inverse_bind[3]*legacy_pose.joints_world()[3];
            auto actual=legacy_pose.palette()[3];
            for(unsigned r=0;r<4;++r)for(unsigned c=0;c<4;++c)
                require(std::abs(actual.elements[r][c]-expected.elements[r][c])<.0001f,
                    "Secondary palette bypassed physical hierarchy");
        }
        legacy_pose.set_local_transforms(legacy,dirty,std::vector<std::uint8_t>(dirty.size(),1),true);
        require(legacy_bridge.enforce_bind_geometry(legacy,legacy_pose,basis),
            "Recovery bind geometry rejected");
        auto recovery_audit=legacy_bridge.pose_audit();
        require(recovery_audit.bone_length_error<.0001f&&recovery_audit.world_length_error<.001f&&
                recovery_audit.scale_error<.0001f,"Recovery changed bind geometry");
        auto changed=legacy;changed.joints[3].parent=1;
        require(!legacy_bridge.sample(world,changed,legacy_pose,basis,1.f),
            "Same-count mismatched topology accepted");
        auto anisotropic=basis;anisotropic.elements[0][0]=1.2f;
        auto previous=legacy_pose.joints_world();
        require(!legacy_bridge.sample(world,legacy,legacy_pose,anisotropic,1.f),
            "Nonuniform physical scale was accepted");
        require(legacy_pose.joints_world()[1].elements[3][1]==previous[1].elements[3][1],
            "Rejected sample modified the published pose");
        require(legacy_bridge.stop(world),"Legacy fixture cleanup failed");
        std::cout<<"PASS strict bind legacy/partial/recovery 120 ticks\n";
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
        for(int i=0;i<30;++i)pawn_world.step(1.f/60.f,-.8f,0.f);
        auto const move_before=pawn_world.scene().objects[pawn_index].position;
        pawn_world.step(1.f/60.f,-.8f,0.f);
        auto const move_after=pawn_world.scene().objects[pawn_index].position;
        const float inherited_x=(move_after.x-move_before.x)*60.f;
        require(std::abs(inherited_x)>.1f,"Momentum QA Pawn did not move");
        require(pawn_world.create_ragdoll(ids.pawn,rig),
            "Cannot create actor ragdoll for possessed Pawn");
        require(pawn_world.suspend_ragdoll_motor(ids.pawn,pawn_index),
            "Native Jolt did not suspend the original Pawn motor");
        require(pawn_world.ragdoll_motor_suspended(ids.pawn),
            "Suspension is not visible to gameplay");
        auto transferred=pawn_world.ragdoll_pose(ids.pawn,rig.size()).value();
        for(auto const& segment:transferred)
            require(std::abs(segment.velocity[0]-inherited_x)<.30f,
                "Ragdoll lost Pawn travel velocity during handoff");
        std::cout<<"PASS Pawn inherited vx="<<inherited_x<<" m/s"<<std::endl;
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
        // Probe an intentionally buried kinematic pose, then prove the
        // submit transaction rejects it without mutating native body origins.
        auto recovery_before=pawn_world.ragdoll_pose(ids.pawn,rig.size()).value();
        auto buried=recovery_before;
        for(auto& b:buried){b.position[0]=3.f;b.position[1]=.1f;b.position[2]=0.f;}
        auto rejected_pose=pawn_world.probe_ragdoll_recovery(ids.pawn,buried);
        require(rejected_pose.has_value()&&rejected_pose->depth_m>.006f,
            "Recovery shape query missed occupied volume");
        require(!pawn_world.submit_ragdoll_recovery_pose(ids.pawn,buried),
            "Intersecting recovery pose was submitted");
        auto recovery_after=pawn_world.ragdoll_pose(ids.pawn,rig.size()).value();
        for(std::size_t i=0;i<recovery_before.size();++i)
            require((endorphin::step_pos(recovery_before[i])-endorphin::step_pos(recovery_after[i])).magnitude()<1.e-6f,
                "Rejected recovery submission changed a physical body");
        std::cout<<"PASS recovery overlap rejection depth_m="<<rejected_pose->depth_m<<"\n";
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

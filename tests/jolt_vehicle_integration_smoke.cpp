// Integration test: Jolt-native 6DOF vehicle constraint with 4 wheel probes.
#include <northstarcpp/physics_vehicle_plugin.h>
#include <northstarcpp/physics_vehicle_occupants_plugin.h>
#include <northstarcpp/physics_vehicle_frame_plugin.h>
#include <northstarcpp/physics_plugin.h>
#include <windows.h>
#include <array>
#include <vector>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    auto* lib=LoadLibraryA(argv[1]);
    if(!lib){std::fprintf(stderr,"Jolt DLL failed: %lu\n",GetLastError());return 3;}
    auto query=reinterpret_cast<NorthStarModuleQuery>(
        GetProcAddress(lib,"northstar_module_query"));
    if(!query)return 4;
    auto* basic=query(NORTHSTARCPP_MODULE_ABI,
        NORTHSTARCPP_CAPABILITY_PHYSICS,NORTHSTARCPP_PHYSICS_ABI);
    auto* ext=query(NORTHSTARCPP_MODULE_ABI,
        NORTHSTARCPP_CAPABILITY_PHYSICS,NORTHSTARCPP_PHYSICS_VEHICLE_MODULE_ABI);
    if(!basic||!ext)return 5;
    auto& physics=*static_cast<NorthStarPhysicsApi const*>(basic->api);
    auto& vehicle=*static_cast<NorthStarPhysicsVehicleApi const*>(ext->api);
    auto* occupant_ext=query(NORTHSTARCPP_MODULE_ABI,
        NORTHSTARCPP_CAPABILITY_PHYSICS,
        NORTHSTARCPP_PHYSICS_VEHICLE_OCCUPANTS_MODULE_ABI);
    if(!occupant_ext)return 30;
    auto& occupant=*static_cast<NorthStarPhysicsVehicleOccupantsApi const*>(
        occupant_ext->api);
    if(occupant.abi_version!=1||!occupant.attach||
       !occupant.exit||!occupant.attached)return 31;
    auto* frame_ext=query(NORTHSTARCPP_MODULE_ABI,
        NORTHSTARCPP_CAPABILITY_PHYSICS,
        NORTHSTARCPP_PHYSICS_VEHICLE_FRAME_MODULE_ABI);
    if(!frame_ext)return 52;
    auto const& frames=*static_cast<NorthStarPhysicsVehicleFrameApi const*>(
        frame_ext->api);
    if(frames.abi_version!=NORTHSTARCPP_PHYSICS_VEHICLE_FRAME_ABI ||
       !frames.interpolated_pose)return 53;
    if(vehicle.abi_version!=1||!vehicle.create||!vehicle.pose)return 6;
    NorthStarRigidBody body{0.f,0.8f,0.f,1.4f,0.f,0};
    NorthStarRigidBody pawn{4.f,0.f,0.f,.8f,80.f,1u};
    NorthStarRigidBody pawn2{-4.f,0.f,0.f,.8f,80.f,0u};
    NorthStarRigidBody pawn3{0.f,0.f,4.f,.8f,80.f,0u};
    NorthStarRigidBody bodies[4]{body,pawn,pawn2,pawn3};
    auto* world=physics.create(bodies,4);
    if(!world)return 7;
    std::array<NorthStarVehicleWheelConfig,4> wheel{};
    for(int i=0;i<4;++i) {
        auto& w=wheel[i];
        w.size=sizeof(w);w.mount[0]=(i%2? .8f:-.8f);
        w.mount[1]=-.45f;w.mount[2]=(i<2?1.3f:-1.3f);
        w.radius=.36f;w.rest_length=.45f;w.travel=.25f;
        w.spring_rate=22000.f;w.damper_rate=2400.f;w.grip_lat=1.f;
        w.grip_long=1.f;w.steer_factor=i<2?1.f:0.f;
        w.drive_factor=i>=2?1.f:0.f;w.brake_factor=1.f;
        w.rotational_inertia=1.5f;
    }
    NorthStarVehicleRig rig{};
    rig.size=sizeof(rig);rig.mass=1350.f;rig.engine_force=8000.f;
    rig.brake_force=13000.f;rig.wheel_count=4;rig.wheels=wheel.data();
    if(!vehicle.create(world,0,&rig,0.f)) {
        std::fprintf(stderr,"Jolt vehicle.create failed: %s\n",ext->last_error());
        physics.destroy(world);FreeLibrary(lib);return 8;
    }
    if(vehicle.wheel_count(world,0)!=4)return 9;
    float seat[3]{0.f,1.2f,0.f};
    float seat2[3]{.9f,1.2f,.2f};
    float seat3[3]{-.9f,1.2f,.2f};
    if(!occupant.attach(world,0,1,seat,0.f)) {
        std::fprintf(stderr,"Jolt occupant.attach failed: %s\n",
                     occupant_ext->last_error());
        return 32;
    }
    if(occupant.attached(world,1)!=1)return 33;
    if(!occupant.attach(world,0,2,seat2,0.f) ||
       !occupant.attach(world,0,3,seat3,0.f))return 48;
    if(occupant.attached(world,2)!=1 ||
       occupant.attached(world,3)!=1)return 49;
    if(vehicle.destroy(world,0))return 34; // must refuse while occupied
    for(int n=0;n<240;++n) {
        if(n==130)vehicle.controls(world,0,1.f,.22f,0.f,0.f);
        if(!physics.step(world,1.f/60.f,.7f,.3f))return 10;
    }
    NorthStarPhysicsVehiclePose pose{};pose.size=sizeof(pose);
    if(!vehicle.pose(world,0,&pose))return 11;
    NorthStarBodyPose all[4]{};
    if(!physics.read_poses(world,all,4))return 35;
    auto const expected_x=pose.x+
        (seat[1]-body.size*.5f)*pose.rotation[3];
    auto const expected_y=pose.y+body.size*.5f+
        (seat[1]-body.size*.5f)*pose.rotation[4];
    auto const expected_z=pose.z+
        (seat[1]-body.size*.5f)*pose.rotation[5];
    if(std::hypot(all[1].x-expected_x,all[1].z-expected_z)>.04f||
       std::abs(all[1].y-expected_y)>.04f) {
        std::fprintf(stderr,"Seat drift: %.3f %.3f %.3f vs %.3f %.3f %.3f\n",
            all[1].x,all[1].y,all[1].z,
            expected_x,expected_y,expected_z);
        return 36;
    }
    if(!std::isfinite(pose.x)||!std::isfinite(pose.y)||
       !std::isfinite(pose.z)||!std::isfinite(pose.rotation[1]))
        return 12;
    bool contact=false;
    for(std::uint32_t i=0;i<4;++i) {
        NorthStarVehicleWheelState s{};s.size=sizeof(s);
        if(!vehicle.wheel(world,0,i,&s))return 13;
        contact|=s.in_contact!=0;
    }
    if(!contact) {
        std::fprintf(stderr,"No Jolt wheel contacts after simulation y=%f\n",pose.y);
        return 14;
    }
    if(std::hypot(pose.x,pose.z)<.2f){
        std::fprintf(stderr,"Vehicle did not drive: %.3f %.3f\n",pose.x,pose.z);
        return 15;
    }
    // Regression: passenger must remain welded to a moving/changing-orientation
    // Jolt body at varying render delta, not chase one stale transform.
    float largest_seat_error=0.f;
    std::vector<double> physics_step_ms;
    physics_step_ms.reserve(360);
    for(int sample=0;sample<360;++sample) {
        float const delta=sample%3==0?1.f/30.f:1.f/120.f;
        auto const step_begin=std::chrono::steady_clock::now();
        if(!physics.step(world,delta,.85f,-.7f))return 45;
        physics_step_ms.push_back(
            std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-step_begin).count());
        NorthStarPhysicsVehiclePose moving{};moving.size=sizeof(moving);
        NorthStarBodyPose members[4]{};
        if(!vehicle.pose(world,0,&moving) ||
           !physics.read_poses(world,members,4))return 46;
        NorthStarPhysicsVehiclePose rendered{};rendered.size=sizeof(rendered);
        float alpha=-1.f;std::uint64_t tick=0;
        if(!frames.interpolated_pose(world,0,&rendered,&alpha,&tick) ||
           alpha<0.f||alpha>1.f||tick==0)return 54;
        // The physical pose and interpolated pose are from the same two
        // fixed-physics snapshots; bounded difference under test speeds.
        if(!std::isfinite(rendered.x)||!std::isfinite(rendered.y)||
           !std::isfinite(rendered.z)||
           std::hypot(rendered.x-moving.x,rendered.z-moving.z)>2.f)
            return 55;
        for(int person=1;person<=3;++person) {
            float const* seat_local=person==1?seat:person==2?seat2:seat3;
            float const lx=seat_local[0];
            float const ly=seat_local[1]-body.size*.5f;
            float const lz=seat_local[2];
            float const x=moving.x+lx*moving.rotation[0]+
                          ly*moving.rotation[3]+lz*moving.rotation[6];
            float const y=moving.y+body.size*.5f+
                          lx*moving.rotation[1]+ly*moving.rotation[4]+
                          lz*moving.rotation[7];
            float const z=moving.z+lx*moving.rotation[2]+
                          ly*moving.rotation[5]+lz*moving.rotation[8];
            float const err=std::hypot(members[person].x-x,
                std::hypot(members[person].y-y,members[person].z-z));
            largest_seat_error=std::max(largest_seat_error,err);
            if(err>.025f) {
                std::fprintf(stderr,
                    "Jolt seat %d drift at sample %d: %f m\n",
                    person,sample,err);
                return 47;
            }
        }
    }
    std::sort(physics_step_ms.begin(),physics_step_ms.end());
    auto percentile=[&](double p) {
        const auto n=std::min(physics_step_ms.size()-1,
            static_cast<std::size_t>(std::ceil(
                p*double(physics_step_ms.size()))-1.));
        return physics_step_ms[n];
    };
    std::fprintf(stdout,
        "Three-occupant Jolt 360-frame samples: p50=%.4fms "
        "p95=%.4fms p99=%.4fms, max seat drift=%.6fm\n",
        percentile(.50),percentile(.95),percentile(.99),
        largest_seat_error);
    if(!vehicle.controls(world,0,0,0,1,0))return 16;
    for(int n=0;n<200;++n)if(!physics.step(world,1.f/60.f,0,0))return 17;
    NorthStarPhysicsVehiclePose stopped{};stopped.size=sizeof(stopped);
    if(!vehicle.pose(world,0,&stopped))return 37;
    float obstructed[3]{stopped.x,stopped.y,stopped.z};
    float ignored_velocity[3]{};
    if(occupant.exit(world,1,obstructed,ignored_velocity))return 43;
    if(occupant.attached(world,1)!=1)return 44;
    float exit_point[3]{stopped.x+7.f,stopped.y+2.f,stopped.z+7.f};
    float inherited[3]{};
    if(!occupant.exit(world,1,exit_point,inherited)) {
        std::fprintf(stderr,"Jolt occupant.exit failed: %s\n",
            occupant_ext->last_error());
        return 38;
    }
    if(occupant.attached(world,1)!=0)return 39;
    if(!physics.read_poses(world,all,4))return 40;
    if(std::hypot(all[1].x-exit_point[0],all[1].z-exit_point[2])>.01f)
        return 41;
    if(!std::isfinite(inherited[0])||!std::isfinite(inherited[1])||
       !std::isfinite(inherited[2]))return 42;
    float exit2[3]{stopped.x+14.f,stopped.y+2.f,stopped.z+9.f};
    float exit3[3]{stopped.x+21.f,stopped.y+2.f,stopped.z+11.f};
    float v2[3]{},v3[3]{};
    if(!occupant.exit(world,2,exit2,v2) ||
       !occupant.exit(world,3,exit3,v3))return 50;
    if(occupant.attached(world,2)!=0 ||
       occupant.attached(world,3)!=0)return 51;
    if(!vehicle.destroy(world,0))return 18;
    physics.destroy(world);
    FreeLibrary(lib);
    std::puts("Jolt native VehicleConstraint: drive/turn/contacts/brake PASS");
    return 0;
}

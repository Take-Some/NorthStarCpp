#include "../engine/northstarcpp/modules/physics/jolt/jolt_direction_change.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

using northstarcpp::jolt_character::StopBeforeTurn;

static void ensure(bool ok,char const* why) {
    if(!ok)throw std::runtime_error(why);
}
struct BrakeStats {float displacement=0.f;int braking_steps=0,hold_ticks=0;};
static BrakeStats require_physical_stop(StopBeforeTurn& motor,
    float initial_x,float initial_z,float target_x,float target_z,
    float min_distance,float max_distance) {
    constexpr float dt=1.f/120.f;
    motor.reset();
    const float first_speed=std::hypot(initial_x,initial_z);
    const float ux=initial_x/first_speed,uz=initial_z/first_speed;
    float x=initial_x,z=initial_z;
    BrakeStats stats;
    bool zero_reached=false,allowed_new_motion=false;
    for(int i=0;i<120;++i) {
        auto const result=motor.update(x,z,target_x,target_z,dt,true);
        if(result.braking) {
            const float along=result.velocity_x*ux+result.velocity_z*uz;
            ensure(along>=-1.e-5f,
                   "Moved in the new direction before a physical stop");
            ensure(along<=first_speed+1.e-4f,
                   "Braking inexplicably increased the old velocity");
            ensure(std::hypot(result.velocity_x,result.velocity_z)<=
                   std::hypot(x,z)+1.e-5f,
                   "Motor accelerated during a braking physics step");
            stats.displacement+=along*dt;
            if(result.stopped) {
                ensure(!zero_reached,"Physical stop triggered repeatedly");
                zero_reached=true;
                ensure(result.velocity_x==0.f && result.velocity_z==0.f,
                       "Stop did not produce zero physical velocity");
            }
            if(zero_reached) {
                ensure(result.velocity_x==0.f &&
                       result.velocity_z==0.f,
                       "Support-relative speed reappeared during foot plant");
                ++stats.hold_ticks;
            } else {
                ensure(along>0.f,"Braking erased momentum instantly");
                ++stats.braking_steps;
            }
            x=result.velocity_x;z=result.velocity_z;
        } else {
            ensure(zero_reached && x==0.f && z==0.f,
                   "New direction was admitted before coming to rest");
            allowed_new_motion=true;
            break;
        }
    }
    ensure(allowed_new_motion,"Player never exited braking state");
    ensure(stats.braking_steps>=4 && stats.braking_steps<=40,
           "Braking time is outside grounded locomotion range");
    ensure(stats.hold_ticks>=5 && stats.hold_ticks<=9,
           "Physical foot planting phase is too short or too long");
    ensure(stats.displacement>=min_distance &&
           stats.displacement<=max_distance,
           "Stopping distance is unrealistic");
    return stats;
}
int main() {
    try {
        constexpr float dt=1.f/120.f;
        StopBeforeTurn motor;
        auto sprint=require_physical_stop(motor,4.44f,0.f,
                                          -4.44f,0.f,.55f,.95f);
        auto walking=require_physical_stop(motor,2.95f,0.f,
                                           -2.95f,0.f,.28f,.55f);
        auto right_angle=require_physical_stop(motor,0.f,3.f,
                                               3.f,0.f,.28f,.60f);
        // Braking remains physically gradual even at low speed.
        motor.reset();
        auto const low=motor.update(.32f,0.f,-2.f,0.f,dt,true);
        ensure(low.braking && !low.stopped &&
               low.velocity_x>0.f && low.velocity_x<.32f,
               "Slow reverse snapped to zero instantly");
        // Small analog steering corrections must remain continuous.
        motor.reset();
        auto const small=motor.update(3.f,.1f,2.7f,.65f,dt,true);
        ensure(!small.braking && !small.stopped,
               "Small analog steer erroneously applied full stop");
        // If the player re-presses the old direction before stopping,
        // cancel braking instead of unnecessarily planting both feet.
        motor.reset();
        auto first=motor.update(3.f,0.f,-3.f,0.f,dt,true);
        auto cancel=motor.update(first.velocity_x,first.velocity_z,
                                 3.f,0.f,dt,true);
        ensure(first.braking && !cancel.braking,
               "Cancelled reversal kept braking");
        // From rest, allow the physical motor's acceleration stage.
        motor.reset();
        auto from_rest=motor.update(0.f,0.f,3.f,0.f,dt,true);
        ensure(!from_rest.braking,"Starting from rest was blocked");
        // Airborne physics retains launch momentum.
        auto airborne=motor.update(4.f,0.f,-4.f,0.f,dt,false);
        ensure(!airborne.braking && airborne.velocity_x==4.f,
               "Airborne momentum was cancelled");
        // Support motion stays intact; only the 3 m/s walking component
        // of a 5 m/s moving city is decelerated before reversing.
        motor.reset();
        auto carrier=motor.update(3.f,0.f,-3.f,0.f,dt,true);
        ensure(carrier.braking && carrier.velocity_x>0.f &&
               carrier.velocity_x<3.f && 5.f+carrier.velocity_x>5.f,
               "Platform-relative momentum is wrong");
        // Releasing movement uses finite physical deceleration.
        motor.reset();float x=2.f;float idle_distance=0.f;
        for(int i=0;i<60;++i) {
            auto r=motor.update(x,0.f,0.f,0.f,dt,true);
            ensure(r.velocity_x>=0.f && r.velocity_x<=x+1.e-5f,
                   "Input-release braking changed direction");
            x=r.velocity_x;
            idle_distance+=x*dt;
        }
        ensure(x==0.f && idle_distance>.03f && idle_distance<.3f,
               "Input release has incorrect grounded inertia");
        // Project-authored root translation (without a turn) still works.
        motor.reset();
        auto root=motor.update(2.f,0.f,0.f,0.f,dt,true,true);
        ensure(!root.braking,"Authored root motion was suppressed");
        std::cout<<"PASS: Jolt gradual stop-before-turn "
                 <<"sprint_distance="<<sprint.displacement
                 <<" run_distance="<<walking.displacement
                 <<" strafe_distance="<<right_angle.displacement
                 <<" idle_distance="<<idle_distance
                 <<" (m), grounded 120 Hz, carrier & airborne preserved\n";
    } catch(std::exception const& e) {
        std::cerr<<"FAIL Jolt direction motor: "<<e.what()<<'\n';
        return 1;
    }
}

#pragma once
// Fixed-step, physics-authoritative character braking in the reference frame
// of the contacted support. No mesh translation, impulses or teleports.
// Travel direction is changed only after the old relative velocity reaches
// zero; airborne momentum and world-space carrier motion are not modified.
#include <algorithm>
#include <cmath>

namespace northstarcpp::jolt_character {
struct DirectionChangeResult {
    float velocity_x=0.f,velocity_z=0.f;
    bool braking=false,stopped=false;
};

class StopBeforeTurn {
public:
    void reset() noexcept {
        braking_=false;
        brake_seconds_=0.f;
        entry_speed_=0.f;
        plant_seconds_=0.f;
    }
    bool braking() const noexcept {return braking_ || plant_seconds_>0.f;}

    DirectionChangeResult update(float vx,float vz,float requested_x,
                                 float requested_z,float dt,bool grounded,
                                 bool root_motion=false) noexcept {
        if(!grounded) {
            reset();
            return {vx,vz,false,false};
        }
        const float seconds=std::max(0.f,dt);
        const float speed=std::hypot(vx,vz);
        const float desired=std::hypot(requested_x,requested_z);

        if(plant_seconds_>0.f) {
            plant_seconds_=std::max(0.f,plant_seconds_-seconds);
            return {0.f,0.f,true,false};
        }

        // A large change in travel direction needs an explicit physical
        // stopping phase. Tiny corrective strafes should steer continuously.
        // Ignore insignificant velocities to avoid motor jitter on slopes.
        const bool sharp_turn=desired>.12f && speed>.25f &&
            vx*requested_x+vz*requested_z<.42f*speed*desired;
        if(!braking_ && sharp_turn) {
            braking_=true;
            brake_seconds_=0.f;
            entry_speed_=speed;
        }

        if(braking_) {
            // The player may cancel a turn before planting the next foot.
            // Do not force a stop after the requested heading is restored.
            const bool resumed=desired>.12f && speed>.12f &&
                vx*requested_x+vz*requested_z>.90f*speed*desired;
            if(resumed) {
                braking_=false;
                brake_seconds_=entry_speed_=0.f;
            } else {
                brake_seconds_+=seconds;
                // Bounded traction with a short force-rise interval: the
                // character takes a real last step while decelerating.
                // Deceleration is in m/s^2, not a frame-dependent blend.
                // Faster runs plant more strongly but still travel farther.
                const float peak=std::clamp(9.f+1.5f*entry_speed_,
                                            10.f,16.f);
                const float ramp=std::clamp(brake_seconds_/.10f,0.f,1.f);
                const float deceleration=5.5f+(peak-5.5f)*
                    (ramp*ramp*(3.f-2.f*ramp));
                const float delta_speed=deceleration*seconds;
                if(speed<=delta_speed+.025f) {
                    braking_=false;
                    // A short, real plant at zero relative speed: no
                    // long clip-agnostic frozen-pose hold.
                    plant_seconds_=std::clamp(.025f+.009f*entry_speed_,
                                               .025f,.065f);
                    brake_seconds_=entry_speed_=0.f;
                    return {0.f,0.f,true,true};
                }
                const float factor=(speed-delta_speed)/speed;
                return {vx*factor,vz*factor,true,false};
            }
        }
        if(desired>.12f || root_motion)
            return {vx,vz,false,false};

        // Neutral input is NOT a brake-to-zero impulse. Rolling to idle
        // uses a finite ground-traction deceleration and preserves inertia.
        const float deceleration=std::clamp(9.f+1.1f*speed,9.f,15.f);
        const float delta_speed=deceleration*seconds;
        if(speed<=delta_speed+.025f)
            return {0.f,0.f,true,false};
        const float factor=(speed-delta_speed)/speed;
        return {vx*factor,vz*factor,true,false};
    }

private:
    bool braking_=false;
    float brake_seconds_=0.f;
    float entry_speed_=0.f;
    float plant_seconds_=0.f;
};
} // namespace northstarcpp::jolt_character

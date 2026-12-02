#pragma once
// Endorphin recovery policy. A policy does not teleport physics bodies:
// PhysicsScene/Jolt owns ragdoll and the animation system owns get-up clips.
// The caller must acknowledge both playback start and physics->Pawn handoff.
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace northstarcpp::endorphin {
enum class Phase : std::uint8_t {
    Animated, Ragdoll, Settling, AwaitingGetUp, PlayingGetUp
};
enum class GetUpPose : std::uint8_t { Front, Back, Left, Right };
struct RecoveryObservation {
    bool ground_contact=false;
    float linear_speed_mps=0.f, angular_speed_radps=0.f;
    float pelvis_height_m=1.f, spine_height_m=1.f;
    // Torso forward/right unit vectors in WORLD coordinates, after Jolt
    // physics pose is evaluated. In standing neutral, forward points +Z.
    float forward_y=0.f,right_y=0.f;
};
class RecoveryController {
public:
    bool begin_ragdoll() noexcept {
        if(phase_!=Phase::Animated)return false;
        phase_=Phase::Ragdoll;
        quiet_seconds_=0.f;
        return true;
    }
    Phase phase() const noexcept {return phase_;}
    GetUpPose getup_pose() const noexcept {return pose_;}
    float quiet_seconds() const noexcept {return quiet_seconds_;}
    void update(RecoveryObservation const& observation,float dt) noexcept {
        if(phase_!=Phase::Ragdoll &&phase_!=Phase::Settling &&
           phase_!=Phase::AwaitingGetUp)return;
        if(!std::isfinite(dt)||dt<=0.f||dt>.25f)return;
        if(!observation.ground_contact||
           !std::isfinite(observation.linear_speed_mps) ||
           !std::isfinite(observation.angular_speed_radps) ||
           !std::isfinite(observation.pelvis_height_m) ||
           !std::isfinite(observation.forward_y) ||
           !std::isfinite(observation.right_y) ||
           observation.linear_speed_mps>.28f ||
           observation.angular_speed_radps>.45f ||
           observation.pelvis_height_m>.72f) {
            phase_=Phase::Ragdoll;
            quiet_seconds_=0.f;
            return;
        }
        if(phase_==Phase::AwaitingGetUp)return;
        phase_=Phase::Settling;
        quiet_seconds_+=dt;
        if(quiet_seconds_<.65f)return;
        if(std::abs(observation.forward_y)>.46f)
            pose_=observation.forward_y<0.f?
                GetUpPose::Front:GetUpPose::Back;
        else
            pose_=observation.right_y<0.f?
                GetUpPose::Left:GetUpPose::Right;
        phase_=Phase::AwaitingGetUp;
    }
    // Never get up if the rig lacks the matching authored clip, or if the
    // provider has not validated collision clearance and Pawn handoff.
    bool begin_getup(bool clip_ready,bool clearance_ready) noexcept {
        if(phase_!=Phase::AwaitingGetUp||!clip_ready||!clearance_ready)
            return false;
        phase_=Phase::PlayingGetUp;
        return true;
    }
    // Called by animation completion after Jolt reattaches the physical
    // Pawn. Without an explicit acknowledgement stay in get-up state.
    bool finish_getup(bool motor_attached,bool clip_finished) noexcept {
        if(phase_!=Phase::PlayingGetUp ||
           !motor_attached ||!clip_finished)return false;
        phase_=Phase::Animated;
        quiet_seconds_=0.f;
        return true;
    }
    void interrupt_getup() noexcept {
        if(phase_==Phase::PlayingGetUp||
           phase_==Phase::AwaitingGetUp||phase_==Phase::Settling) {
            phase_=Phase::Ragdoll;
            quiet_seconds_=0.f;
        }
    }
private:
    Phase phase_=Phase::Animated;
    GetUpPose pose_=GetUpPose::Back;
    float quiet_seconds_=0.f;
};
} // namespace northstarcpp::endorphin

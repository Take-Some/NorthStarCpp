#pragma once
// Bounded deterministic work scheduler for non-safety-critical vehicle
// navigation decisions. Physics and emergency obstacle braking still run
// at their normal tick rate, independent of this scheduler.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <unordered_map>
namespace northstarcpp::vehicle_traffic {
enum class AiTier:std::uint8_t {full=0,medium=1,remote=2,dormant=3};
struct AiMetrics {
    std::uint64_t executed=0,skipped=0;
    std::size_t tracked=0;
};
class VehicleAiScheduler {
    struct Slot {
        float accumulated=0.f;
        float interval=0.f;
        bool initialized=false;
    };
    std::unordered_map<std::uint32_t,Slot> slots_;
    std::uint64_t executed_=0,skipped_=0;
public:
    [[nodiscard]] static AiTier tier(float distance,bool important) noexcept {
        if(important||!std::isfinite(distance)||distance<100.f)return AiTier::full;
        if(distance<350.f)return AiTier::medium;
        if(distance<1000.f)return AiTier::remote;
        return AiTier::dormant;
    }
    [[nodiscard]] static float interval(AiTier t)noexcept {
        switch(t){
            case AiTier::full:return 0.f;       // every rendering tick
            case AiTier::medium:return 1.f/15.f;
            case AiTier::remote:return .25f;
            case AiTier::dormant:return 1.f;
        }
        return 0.f;
    }
    bool due(std::uint32_t id,float dt,float distance,bool important=false) {
        if(!std::isfinite(dt)||dt<0.f||dt>1.f)
            throw std::invalid_argument("Invalid vehicle AI time step");
        auto const step=interval(tier(distance,important));
        if(step==0.f){++executed_;return true;}
        if(slots_.size()>=16384u&&!slots_.count(id))
            throw std::length_error("Vehicle AI scheduler capacity exceeded");
        auto& slot=slots_[id];
        if(!slot.initialized) {
            slot.initialized=true;
            // Start work deterministically distributed across tick frames.
            slot.accumulated=step*float((id*2654435761u)%101u)/100.f;
            slot.interval=step;
            ++executed_;
            return true;
        }
        if(slot.interval!=step){
            slot.interval=step;
            slot.accumulated=std::min(slot.accumulated,step);
        }
        slot.accumulated+=dt;
        if(slot.accumulated+1.e-6f<step){++skipped_;return false;}
        slot.accumulated=std::fmod(slot.accumulated,step);
        ++executed_;
        return true;
    }
    void erase(std::uint32_t id)noexcept{slots_.erase(id);}
    void clear()noexcept{slots_.clear();executed_=skipped_=0;}
    [[nodiscard]] AiMetrics metrics()const noexcept{
        return {executed_,skipped_,slots_.size()};
    }
};
} // namespace northstarcpp::vehicle_traffic

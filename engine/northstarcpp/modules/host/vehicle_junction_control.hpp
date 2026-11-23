#pragma once
// Deterministic traffic signals / permission for directed road edges.
// Does NOT move rigid bodies or choose the driver's route.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <unordered_map>
namespace northstarcpp::vehicle_traffic {
enum class SignalColor:std::uint8_t {red=0,yellow=1,green=2};
struct SignalTiming {
    float green_s=18.f,yellow_s=3.f,red_s=16.f,offset_s=0.f;
};
struct SignalState {
    SignalTiming timing{};
    std::optional<SignalColor> manual{};
    double seconds=0.;
};
class JunctionController {
public:
    void configure(std::uint32_t id,SignalTiming timing) {
        auto finite=[](float x){return std::isfinite(x);};
        if(!id || (!signals_.count(id)&&signals_.size()>=4096u)||
           !finite(timing.green_s)||!finite(timing.yellow_s)||
           !finite(timing.red_s)||!finite(timing.offset_s)||
           timing.green_s<1.f||timing.green_s>300.f||
           timing.yellow_s<1.f||timing.yellow_s>30.f||
           timing.red_s<1.f||timing.red_s>300.f||
           std::abs(timing.offset_s)>1.e5f)
            throw std::invalid_argument("Invalid traffic signal timing");
        // Updating duration does not wipe manual override or elapsed time.
        signals_[id].timing=timing;
    }
    void set_manual(std::uint32_t id,std::optional<SignalColor> color) {
        auto item=signals_.find(id);
        if(item==signals_.end())throw std::out_of_range("Unknown signal");
        item->second.manual=color;
    }
    void tick(float seconds) {
        if(!std::isfinite(seconds)||seconds<0.f||seconds>.25f)
            throw std::invalid_argument("Invalid traffic light delta");
        for(auto& [id,entry]:signals_) {
            auto const& t=entry.timing;
            auto const period=double(t.green_s)+t.yellow_s+t.red_s;
            entry.seconds=std::fmod(entry.seconds+seconds,period);
        }
    }
    [[nodiscard]] SignalColor state(std::uint32_t id)const {
        if(id==0u)return SignalColor::green; // unregulated edge
        auto item=signals_.find(id);
        if(item==signals_.end())return SignalColor::red; // fail closed
        auto const& s=item->second;
        if(s.manual)return *s.manual;
        auto const& t=s.timing;
        auto const period=double(t.green_s)+t.yellow_s+t.red_s;
        auto phase=std::fmod(s.seconds+double(t.offset_s),period);
        if(phase<0.)phase+=period;
        if(phase<t.green_s)return SignalColor::green;
        if(phase<t.green_s+t.yellow_s)return SignalColor::yellow;
        return SignalColor::red;
    }
    [[nodiscard]] bool may_enter(std::uint32_t id,
                                  float approach_speed_mps,
                                  float remaining_distance_m,
                                  float brake_mps2)const noexcept {
        if(id==0)return true;
        if(!std::isfinite(approach_speed_mps)||
           !std::isfinite(remaining_distance_m)||
           !std::isfinite(brake_mps2)||remaining_distance_m<0.f||
           brake_mps2<=0.f)return false;
        auto const color=state(id);
        if(color==SignalColor::green)return true;
        if(color==SignalColor::red)return false;
        // Yellow dilemma zone: do not demand an unsafe emergency stop.
        auto const v=std::max(0.f,approach_speed_mps);
        return remaining_distance_m < v*v/(2.f*std::max(.5f,brake_mps2));
    }
    [[nodiscard]] bool contains(std::uint32_t id)const noexcept {
        return signals_.find(id)!=signals_.end();
    }
    [[nodiscard]] std::size_t count()const noexcept {return signals_.size();}
    void clear() noexcept {signals_.clear();}
private:
    std::unordered_map<std::uint32_t,SignalState> signals_;
};
} // namespace northstarcpp::vehicle_traffic

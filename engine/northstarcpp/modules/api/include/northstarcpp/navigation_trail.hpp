// Bounded leader history for column formations. Distances are in world units;
// yaw is in radians with +Z forward, matching navigation_formation.hpp.
#pragma once

#include <northstarcpp/scene.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace northstarcpp::navigation {

class FormationTrail final {
public:
    static constexpr std::size_t max_samples=128;
    static constexpr float max_history_distance=80.f;
    static constexpr float sample_spacing=.2f;
    static constexpr float teleport_distance=20.f;

    void reset() noexcept {
        first_=count_=0;
        leader_=0;
        current_={0.f,0.f,0.f};
        yaw_=history_distance_=0.f;
    }

    // The current position remains exact between committed samples. Commit
    // the previous position at a turn, so a sub-spacing corner is not cut.
    // Invalid observations leave the last usable trail intact.
    void sample(std::uint64_t leader,Vector3 position,float yaw) noexcept {
        if(!leader || !finite(position) || !std::isfinite(yaw))return;
        if(!count_ || leader!=leader_ ||
           length(difference(position,current_))>teleport_distance) {
            reset();
            leader_=leader;
            current_=position;
            yaw_=yaw;
            push(position);
            return;
        }

        const auto arriving=difference(current_,point(count_-1));
        const auto leaving=difference(position,current_);
        if(length(arriving)>.001f && length(leaving)>.001f &&
           !same_direction(arriving,leaving))
            append(current_);
        current_=position;
        yaw_=yaw;
        if(length(difference(current_,point(count_-1)))>=sample_spacing)
            append(current_);
        trim();
    }

    // Follow the recorded polyline before extending its oldest horizontal
    // heading when the group has only recently formed. Limit queries to the
    // retained distance budget as well as bounding the history itself.
    Vector3 destination(float distance) const noexcept {
        if(!count_ || !std::isfinite(distance) || distance<=0.f)return current_;
        float remaining=std::min(distance,max_history_distance);
        auto from=current_;
        for(std::size_t i=count_;i>0;--i) {
            const auto to=point(i-1);
            const float segment=length(difference(to,from));
            if(segment>.00001f) {
                if(remaining<=segment)return interpolate(from,to,remaining/segment);
                remaining-=segment;
            }
            from=to;
        }

        const auto ahead=count_>1?point(1):current_;
        const auto direction=difference(ahead,from);
        const float horizontal=std::hypot(direction.x,direction.z);
        const float x=horizontal>.00001f?direction.x/horizontal:std::sin(yaw_);
        const float z=horizontal>.00001f?direction.z/horizontal:std::cos(yaw_);
        return {from.x-x*remaining,from.y,from.z-z*remaining};
    }

    std::uint64_t leader() const noexcept {return leader_;}
    float history_distance() const noexcept {return history_distance_;}
    std::size_t sample_count() const noexcept {
        return count_+(count_ && length(difference(current_,point(count_-1)))>.00001f?1:0);
    }

private:
    static constexpr std::size_t capacity=max_samples-1;
    static bool finite(Vector3 value) noexcept {
        return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
    }
    static Vector3 difference(Vector3 a,Vector3 b) noexcept {
        return {a.x-b.x,a.y-b.y,a.z-b.z};
    }
    static float length(Vector3 value) noexcept {
        return std::hypot(value.x,value.y,value.z);
    }
    static Vector3 interpolate(Vector3 a,Vector3 b,float portion) noexcept {
        return {a.x+(b.x-a.x)*portion,a.y+(b.y-a.y)*portion,a.z+(b.z-a.z)*portion};
    }
    static bool same_direction(Vector3 a,Vector3 b) noexcept {
        const float a_length=length(a),b_length=length(b);
        if(a_length<=.00001f || b_length<=.00001f)return true;
        const float dot=(a.x/a_length)*(b.x/b_length)+
                        (a.y/a_length)*(b.y/b_length)+
                        (a.z/a_length)*(b.z/b_length);
        return dot>=.9999f;
    }
    Vector3& point(std::size_t index) noexcept {return points_[(first_+index)%capacity];}
    Vector3 const& point(std::size_t index) const noexcept {
        return points_[(first_+index)%capacity];
    }
    void pop_front() noexcept {
        first_=(first_+1)%capacity;
        --count_;
    }
    void push(Vector3 position) noexcept {
        if(count_==capacity)pop_front();
        point(count_++)=position;
    }
    void append(Vector3 position) noexcept {
        if(length(difference(position,point(count_-1)))<=.00001f)return;
        // Long straight runs need only their endpoints. This preserves a
        // useful history length without using all slots on dense samples.
        if(count_>1 && same_direction(difference(point(count_-1),point(count_-2)),
                                     difference(position,point(count_-1))))
            --count_;
        push(position);
    }
    void trim() noexcept {
        history_distance_=length(difference(current_,point(count_-1)));
        for(std::size_t i=1;i<count_;++i)
            history_distance_+=length(difference(point(i),point(i-1)));
        while(count_>1 && history_distance_>max_history_distance) {
            const float segment=length(difference(point(1),point(0)));
            const float excess=history_distance_-max_history_distance;
            if(segment<=excess || segment<=.00001f) {
                pop_front();
                history_distance_=std::max(0.f,history_distance_-segment);
            } else {
                point(0)=interpolate(point(0),point(1),excess/segment);
                history_distance_=max_history_distance;
            }
        }
    }

    std::array<Vector3,capacity> points_{};
    std::size_t first_=0,count_=0;
    std::uint64_t leader_=0;
    Vector3 current_{0.f,0.f,0.f};
    float yaw_=0.f,history_distance_=0.f;
};

} // namespace northstarcpp::navigation

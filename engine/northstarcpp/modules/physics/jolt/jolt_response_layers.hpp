// Thread-safe Jolt collision-profile registry supporting 16 channels.
// ObjectLayer is a compact profile ID, not a packed 16x2-bit response mask.
#pragma once
#include <northstarcpp/physics_plugin.h>
#include <northstarcpp/physics_ragdoll_plugin.h>
#include <atomic>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/EstimateCollisionResponse.h>
#include <northstarcpp/physics_contact_impacts_plugin.h>
#include <Jolt/Physics/Collision/Shape/SubShapeIDPair.h>
#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Ragdoll/Ragdoll.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>
#include <optional>
#include <deque>
#include <mutex>
#include <shared_mutex>
#include <stdexcept>
#include <unordered_map>
#include <vector>
namespace northstarcpp::jolt_collision {
namespace j=JPH;
inline constexpr std::uint16_t dynamic_bit=0x8000u;
inline constexpr std::uint16_t index_mask=0x7fffu;
inline constexpr j::ObjectLayer static_default=0;
inline constexpr j::ObjectLayer dynamic_default=dynamic_bit|1u;
inline bool dynamic(j::ObjectLayer layer) {
    return (layer&dynamic_bit)!=0;
}
struct Profile {
    std::uint8_t type=0;
    std::array<std::uint8_t,16> responses{};
    Profile(){responses.fill(2);}
    bool operator==(Profile const& b) const {
        return type==b.type&&responses==b.responses;
    }
};
class Registry {
    mutable std::shared_mutex lock_;
    std::vector<Profile> profiles_;
public:
    Registry() {
        Profile world,physics;
        physics.type=1;
        profiles_.push_back(world);
        profiles_.push_back(physics);
    }
    Profile get(j::ObjectLayer layer) const {
        std::shared_lock lock(lock_);
        auto idx=std::uint32_t(layer)&index_mask;
        return idx<profiles_.size()?profiles_[idx]:profiles_[0];
    }
    j::ObjectLayer assign(bool is_dynamic,std::uint32_t channel,
                          const std::uint8_t* responses,std::uint32_t count) {
        if(channel>=16||count!=16||!responses)
            throw std::invalid_argument("Invalid 16-channel collision profile");
        Profile next;
        next.type=static_cast<std::uint8_t>(channel);
        for(int i=0;i<16;++i) {
            if(responses[i]>2)
                throw std::invalid_argument("Invalid channel response");
            next.responses[i]=responses[i];
        }
        std::unique_lock lock(lock_);
        for(std::uint32_t i=0;i<profiles_.size();++i)
            if(profiles_[i]==next)
                return static_cast<j::ObjectLayer>(
                    i|(is_dynamic?dynamic_bit:0u));
        if(profiles_.size()>=index_mask)
            throw std::runtime_error("Too many unique physics collision profiles");
        auto idx=static_cast<std::uint32_t>(profiles_.size());
        profiles_.push_back(next);
        return static_cast<j::ObjectLayer>(
            idx|(is_dynamic?dynamic_bit:0u));
    }
    j::ObjectLayer with_type(j::ObjectLayer layer,std::uint32_t type) {
        auto profile=get(layer);
        return assign(dynamic(layer),type,profile.responses.data(),16);
    }
    bool pair_allowed(j::ObjectLayer a,j::ObjectLayer b) const {
        if(!dynamic(a)&&!dynamic(b))return false;
        auto pa=get(a),pb=get(b);
        return pa.responses[pb.type]!=0&&pb.responses[pa.type]!=0;
    }
    bool pair_overlap(j::ObjectLayer a,j::ObjectLayer b) const {
        auto pa=get(a),pb=get(b);
        return pa.responses[pb.type]==1||pb.responses[pa.type]==1;
    }
    bool query_allowed(j::ObjectLayer target,std::uint32_t channel,
                       std::uint32_t mask) const {
        if(channel>=16)return false;
        auto profile=get(target);
        return (mask & (1u<<profile.responses[channel]))!=0;
    }
};
class QueryLayerFilter final:public j::ObjectLayerFilter {
    Registry const& registry_;
    std::uint32_t channel_,mask_;
public:
    QueryLayerFilter(Registry const& r,std::uint32_t channel,std::uint32_t mask)
        :registry_(r),channel_(channel),mask_(mask){}
    bool ShouldCollide(j::ObjectLayer l) const override {
        return registry_.query_allowed(l,channel_,mask_);
    }
};
// Thread-safe Begin/End event collection grouped by body pair.
class Events final:public j::ContactListener {
    struct Active {
        NorthStarPhysicsContactEvent event{};
        std::uint32_t contacts=0;
    };
    static std::uint64_t key(j::BodyID a,j::BodyID b) {
        auto x=a.GetIndexAndSequenceNumber(),y=b.GetIndexAndSequenceNumber();
        if(x>y)std::swap(x,y);
        return (std::uint64_t(x)<<32)|y;
    }
    static std::uint32_t scene_index(std::uint64_t user) {
        return user?static_cast<std::uint32_t>(user-1u):UINT32_MAX;
    }
    Registry const& registry_;
    std::mutex mutex_;
    struct TrackedPart {uint64_t actor;uint32_t part;};
    struct Solved {uint64_t actor;NorthStarRagdollContact contact;};
    mutable std::mutex solved_mutex_;
    std::atomic<bool> track_solved_{false};
    std::unordered_map<uint32_t,TrackedPart> tracked_;
    std::vector<Solved> solved_;
    bool solved_overflow_=false;
    float solved_dt_=1.f/120.f;
    static void xyz(float* dst,auto const& v) {
        dst[0]=float(v.GetX());dst[1]=float(v.GetY());dst[2]=float(v.GetZ());
    }
    std::unordered_map<std::uint64_t,Active> active_;
    std::deque<NorthStarPhysicsContactEvent> queue_;
    std::deque<NorthStarPhysicsImpactEvent> impact_queue_;
    void emit(NorthStarPhysicsContactEvent event) {
        if(queue_.size()>=4096)queue_.pop_front();
        queue_.push_back(event);
    }
    void sensor(j::Body const& a,j::Body const& b,j::ContactSettings& settings) {
        settings.mIsSensor=settings.mIsSensor||registry_.pair_overlap(a.GetObjectLayer(),b.GetObjectLayer());
    }
public:
    explicit Events(Registry const& registry):registry_(registry){solved_.reserve(8192);}
    // Registration and frame reset run only at the simulation barrier.
    void track_ragdoll(uint64_t actor,j::Ragdoll const& rag) {
        std::lock_guard lock(solved_mutex_);
        for(uint32_t i=0;i<rag.GetBodyCount();++i)
            tracked_.emplace(rag.GetBodyID(i).GetIndexAndSequenceNumber(),TrackedPart{actor,i});
        track_solved_.store(!tracked_.empty(),std::memory_order_release);
    }
    void untrack_ragdoll(uint64_t actor) {
        std::lock_guard lock(solved_mutex_);
        for(auto i=tracked_.begin();i!=tracked_.end();)
            if(i->second.actor==actor)i=tracked_.erase(i);else ++i;
        solved_.erase(std::remove_if(solved_.begin(),solved_.end(),
            [&](auto const& s){return s.actor==actor;}),solved_.end());
        track_solved_.store(!tracked_.empty(),std::memory_order_release);
    }
    void begin_solved_tick(float dt) {
        std::lock_guard lock(solved_mutex_);
        solved_.clear();solved_overflow_=false;solved_dt_=dt;
    }
    static void solved_contact(j::ContactListener* listener,j::Body const& a,j::Body const& b,
            j::RVec3Arg pa,j::RVec3Arg pb,j::Vec3Arg normal,float impulse,float friction) noexcept {
        // The provider installs only its own Events listeners in its Jolt worlds.
        auto& self=*static_cast<Events*>(listener);
        if(!self.track_solved_.load(std::memory_order_acquire))return;
        if(!std::isfinite(impulse)||impulse<=0.f||!std::isfinite(friction))return;
        std::lock_guard lock(self.solved_mutex_);
        auto ia=self.tracked_.find(a.GetID().GetIndexAndSequenceNumber());
        auto ib=self.tracked_.find(b.GetID().GetIndexAndSequenceNumber());
        if(ia!=self.tracked_.end()&&ib!=self.tracked_.end()&&ia->second.actor==ib->second.actor)return;
        auto emit=[&](auto it,j::Body const& support,j::RVec3Arg point,j::Vec3Arg n){
            if(it==self.tracked_.end()||support.IsSensor())return;
            if(self.solved_.size()>=8192){self.solved_overflow_=true;return;}
            NorthStarRagdollContact c{};
            c.part=it->second.part;c.support_body=support.GetID().GetIndexAndSequenceNumber();
            xyz(c.point,point);xyz(c.normal,n);xyz(c.support_velocity,support.GetPointVelocity(point));
            c.normal_impulse_ns=impulse;c.friction=friction;c.step_seconds=self.solved_dt_;
            for(unsigned i=0;i<3;++i)
                if(!std::isfinite(c.point[i])||!std::isfinite(c.normal[i])||
                   !std::isfinite(c.support_velocity[i]))return;
            self.solved_.push_back({it->second.actor,c});
        };
        emit(ia,b,pb,-normal);emit(ib,a,pa,normal);
    }
    bool read_solved(uint64_t actor,NorthStarRagdollContact* out,uint32_t capacity,uint32_t& written) const {
        std::lock_guard lock(solved_mutex_);written=0;
        if(solved_overflow_)return false;
        for(auto const& sample:solved_)if(sample.actor==actor){
            if(written==capacity){written=0;return false;}
            out[written++]=sample.contact;
        }
        // Stable ordering independent of island job scheduling.
        std::sort(out,out+written,[](auto const& a,auto const& b){
            if(a.part!=b.part)return a.part<b.part;
            if(a.support_body!=b.support_body)return a.support_body<b.support_body;
            for(unsigned i=0;i<3;++i)if(a.point[i]!=b.point[i])return a.point[i]<b.point[i];
            return a.normal_impulse_ns<b.normal_impulse_ns;
        });return true;
    }
    void OnContactAdded(j::Body const& a,j::Body const& b,
                        j::ContactManifold const& manifold,j::ContactSettings& settings) override {
        sensor(a,b,settings);
        // Jolt calls OnContactAdded BEFORE the actual contact solver. Jolt's
        // explicit estimator yields approximate, not measured solver impulses.
        std::optional<NorthStarPhysicsImpactEvent> impact;
        if(!settings.mIsSensor && a.GetUserData() && b.GetUserData() &&
           !manifold.mRelativeContactPointsOn1.empty()) {
            auto const point=manifold.GetWorldSpaceContactPointOn1(0);
            float const approach=std::abs(
                (a.GetPointVelocity(point)-b.GetPointVelocity(point))
                    .Dot(manifold.mWorldSpaceNormal));
            if(std::isfinite(approach) && approach>=2.f) {
                j::CollisionEstimationResult result;
                j::EstimateCollisionResponse(a,b,manifold,result,settings,1.f,4);
                float normal_impulse=0.f;
                for(auto const value:result.mContactImpulse)
                    if(std::isfinite(value) && value>0.f)
                        normal_impulse+=value;
                float const energy=.5f*normal_impulse*approach;
                if(std::isfinite(energy) && energy>=100.f &&
                   std::isfinite(normal_impulse) && normal_impulse<=1.e9f &&
                   std::isfinite(point.GetX())&&std::isfinite(point.GetY())&&
                   std::isfinite(point.GetZ())) {
                    NorthStarPhysicsImpactEvent event{};
                    event.first_index=scene_index(a.GetUserData());
                    event.second_index=scene_index(b.GetUserData());
                    event.point[0]=static_cast<float>(point.GetX());
                    event.point[1]=static_cast<float>(point.GetY());
                    event.point[2]=static_cast<float>(point.GetZ());
                    event.estimated_normal_impulse_ns=normal_impulse;
                    event.normal_approach_speed_mps=approach;
                    event.estimated_energy_j=energy;
                    impact=event;
                }
            }
        }
        auto const k=key(a.GetID(),b.GetID());
        std::lock_guard lock(mutex_);
        if(impact) {
            if(impact_queue_.size()>=1024)impact_queue_.pop_front();
            impact_queue_.push_back(*impact);
        }
        auto& item=active_[k];
        if(item.contacts++==0) {
            item.event={scene_index(a.GetUserData()),scene_index(b.GetUserData()),
                        0u,settings.mIsSensor?1u:2u};
            emit(item.event);
        }
    }
    void OnContactPersisted(j::Body const& a,j::Body const& b,
                            j::ContactManifold const&,j::ContactSettings& settings) override {
        sensor(a,b,settings);
    }
    void OnContactRemoved(j::SubShapeIDPair const& pair) override {
        std::lock_guard lock(mutex_);
        auto const k=key(pair.GetBody1ID(),pair.GetBody2ID());
        auto it=active_.find(k);
        if(it==active_.end())return;
        if(it->second.contacts>1){--it->second.contacts;return;}
        auto event=it->second.event;
        event.phase=1;
        emit(event);
        active_.erase(it);
    }
    std::uint32_t drain_impacts(NorthStarPhysicsImpactEvent* out,
                                std::uint32_t capacity) {
        if((!out&&capacity)||capacity>1024u)
            throw std::invalid_argument("Invalid impact telemetry buffer");
        std::lock_guard lock(mutex_);
        auto const n=std::min<std::size_t>(capacity,impact_queue_.size());
        for(std::size_t i=0;i<n;++i) {
            out[i]=impact_queue_.front();
            impact_queue_.pop_front();
        }
        return static_cast<std::uint32_t>(n);
    }
    std::uint32_t drain(NorthStarPhysicsContactEvent* out,std::uint32_t capacity) {
        if(!out&&capacity)throw std::invalid_argument("Null event destination");
        std::lock_guard lock(mutex_);
        auto const n=std::min<std::size_t>(capacity,queue_.size());
        for(std::size_t i=0;i<n;++i) {
            out[i]=queue_.front();
            queue_.pop_front();
        }
        return static_cast<std::uint32_t>(n);
    }
};
} // namespace northstarcpp::jolt_collision

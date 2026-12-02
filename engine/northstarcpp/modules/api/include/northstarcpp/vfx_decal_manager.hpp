#pragma once
// Stable, bounded, persistent world decals, independent of graphics providers.
// A decal is bound to a Scene V3 stable entity ID (not a transient ECS index).
// Owner pose resolution is optional; missing/destroyed anchors invalidate
// their decals rather than leaving floating marks in the world.
#include <northstarcpp/scene.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <vector>

namespace northstarcpp::vfx {
struct DecalAnchorPose {
    Vector3 position{};
    // unit quaternion, XYZW
    std::array<float,4> rotation{{0.f,0.f,0.f,1.f}};
};
struct PersistentDecal {
    std::uint64_t id=0,entity_id=0;
    Vector3 position{},normal{0,1,0};
    // Local to entity transform when entity_id is set.
    Vector3 local_position{},local_normal{0,1,0};
    float width=.09f,height=.09f,depth=.10f;
    float age=0.f,lifetime=180.f;
    std::uint32_t material_id=0,seed=0;
    Vector3 forward{};
    bool footprint=false,left=false;
    float opacity() const noexcept {
        if(lifetime<=0.f || age>=lifetime)return 0.f;
        constexpr float fade_seconds=8.f;
        return std::clamp((lifetime-age)/fade_seconds,0.f,1.f);
    }
};
class DecalManager {
public:
    using AnchorResolver=std::function<std::optional<DecalAnchorPose>(
        std::uint64_t)>;
    struct Stats {
        std::uint64_t admitted=0,evicted=0,expired=0,orphaned=0;
    };
    void set_budget(std::size_t count) {
        if(count<1 || count>4096)
            throw std::invalid_argument("Decal budget must be 1..4096");
        max_decals_=count;
        while(decals_.size()>max_decals_) {
            decals_.erase(decals_.begin());++stats_.evicted;
        }
    }
    std::size_t budget() const noexcept{return max_decals_;}
    Stats stats() const noexcept{return stats_;}
    std::vector<PersistentDecal> const& decals() const noexcept{return decals_;}
    bool erase(std::uint64_t id) noexcept {
        auto const it=std::find_if(decals_.begin(),decals_.end(),
            [id](auto const& d){return d.id==id;});
        if(it==decals_.end())return false;
        decals_.erase(it);
        return true;
    }
    void clear() noexcept{decals_.clear();stats_={};}
    std::uint64_t add(Vector3 position,Vector3 normal,
        float width=.09f,float height=.09f,float lifetime=180.f,
        std::uint32_t material_id=0,
        std::uint64_t entity_id=0,
        std::optional<DecalAnchorPose> anchor=std::nullopt) {
        auto const finite=[](Vector3 p) {
            return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);
        };
        if(!finite(position)||!finite(normal)||dot(normal,normal)<.25f||
           !std::isfinite(width)||width<.01f||width>3.f||
           !std::isfinite(height)||height<.01f||height>3.f||
           !std::isfinite(lifetime)||lifetime<.05f||lifetime>86400.f||
           (entity_id && (!anchor || !valid(*anchor))) ||
           (!entity_id && anchor))
            throw std::invalid_argument("Invalid persistent decal descriptor");
        PersistentDecal d{};
        d.id=++next_id_;
        if(!next_id_)throw std::overflow_error("Decal handle sequence exhausted");
        d.entity_id=entity_id;
        d.position=position;
        d.normal=normalize(normal);
        d.width=width;d.height=height;d.lifetime=lifetime;
        d.material_id=material_id;
        d.seed=std::uint32_t(d.id*2654435761ull);
        if(anchor) {
            const auto delta=sub(position,anchor->position);
            d.local_position=rotate(inverse(anchor->rotation),delta);
            d.local_normal=rotate(inverse(anchor->rotation),d.normal);
        }
        if(decals_.size()>=max_decals_) {
            decals_.erase(decals_.begin());++stats_.evicted;
        }
        decals_.push_back(d);
        ++stats_.admitted;
        return d.id;
    }
    std::uint64_t add_footprint(Vector3 p,Vector3 n,Vector3 forward,
        bool left,float lifetime=180.f) {
        auto id=add(p,n,.13f,.31f,lifetime,9u);
        auto& mark=decals_.back();
        mark.footprint=true;mark.left=left;mark.forward=normalize(forward);
        return id;
    }
    // Integration calls this once per simulation frame, before the render
    // reads decals(). World marks persist even when their muzzle burst ends.
    void advance(float dt,AnchorResolver const& resolver={}) {
        if(!std::isfinite(dt)||dt<0.f||dt>.25f)
            throw std::invalid_argument("Decal delta must be 0..0.25 seconds");
        for(auto& d:decals_) {
            d.age+=dt;
            if(!d.entity_id)continue;
            auto const pose=resolver?resolver(d.entity_id):std::nullopt;
            if(!pose || !valid(*pose)) {
                d.age=d.lifetime;
                ++stats_.orphaned;
                continue;
            }
            d.position=add_vec(pose->position,rotate(pose->rotation,d.local_position));
            d.normal=normalize(rotate(pose->rotation,d.local_normal));
        }
        auto const before=decals_.size();
        decals_.erase(std::remove_if(decals_.begin(),decals_.end(),
            [](auto const& d){return d.age>=d.lifetime;}),decals_.end());
        stats_.expired+=before-decals_.size();
    }
private:
    std::size_t max_decals_=512;
    std::uint64_t next_id_=0;
    Stats stats_{};
    std::vector<PersistentDecal> decals_;
    static float dot(Vector3 a,Vector3 b) noexcept {
        return a.x*b.x+a.y*b.y+a.z*b.z;
    }
    static Vector3 sub(Vector3 a,Vector3 b) noexcept {
        return {a.x-b.x,a.y-b.y,a.z-b.z};
    }
    static Vector3 add_vec(Vector3 a,Vector3 b) noexcept {
        return {a.x+b.x,a.y+b.y,a.z+b.z};
    }
    static Vector3 normalize(Vector3 p) noexcept {
        auto const n=std::sqrt(dot(p,p));
        return n>1.e-6f?Vector3{p.x/n,p.y/n,p.z/n}:Vector3{0,1,0};
    }
    static bool valid(DecalAnchorPose const& p) noexcept {
        auto const& q=p.rotation;
        return std::isfinite(p.position.x)&&std::isfinite(p.position.y)&&
          std::isfinite(p.position.z) &&
          std::all_of(q.begin(),q.end(),[](float x){return std::isfinite(x);}) &&
          std::abs(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3]-1.f)<.02f;
    }
    static std::array<float,4> inverse(std::array<float,4> const& q) {
        return {{-q[0],-q[1],-q[2],q[3]}};
    }
    static Vector3 rotate(std::array<float,4> const& q,Vector3 v) noexcept {
        const Vector3 u{q[0],q[1],q[2]};
        const Vector3 t{2.f*(u.y*v.z-u.z*v.y),
            2.f*(u.z*v.x-u.x*v.z),
            2.f*(u.x*v.y-u.y*v.x)};
        const Vector3 c{u.y*t.z-u.z*t.y,u.z*t.x-u.x*t.z,u.x*t.y-u.y*t.x};
        return {v.x+q[3]*t.x+c.x,v.y+q[3]*t.y+c.y,v.z+q[3]*t.z+c.z};
    }
};
} // namespace northstarcpp::vfx

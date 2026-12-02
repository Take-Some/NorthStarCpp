#pragma once
#include <northstarcpp/render_foliage_api.h>
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace northstarcpp::render::weather {
struct FoliageContactUniform {
    std::array<float,4> frame{}; // simulation time, radius, recovery, sample count
    std::array<std::array<float,4>,16> trail{}; // feet xyz, age seconds; newest first
};
static_assert(sizeof(FoliageContactUniform)==272);

// One local pawn, fixed storage, no renderable actors or per-blade CPU work.
class FoliageContactTrail {
public:
    void reset() noexcept { uniform_={}; pawn_=0; count_=0; elapsed_=0.f; anchor_={}; }
    void update(NorthStarFoliageFrame const& input) noexcept {
        if(!input.contact_enabled || !input.pawn_entity_id) {
            reset();uniform_.frame={input.simulation_seconds,radius,recovery,0.f};return;
        }
        const float dt=std::clamp(input.delta_seconds,0.f,.25f);
        const auto distance=[](auto const& a,auto const& b) {
            return std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]);
        };
        const std::array<float,4> foot{input.foot[0],input.foot[1],input.foot[2],0.f};
        if(pawn_!=input.pawn_entity_id || !count_ || input.delta_seconds>.5f ||
           distance(foot,uniform_.trail[0])>3.f) {
            reset();pawn_=input.pawn_entity_id;count_=1;anchor_=foot;
            uniform_.trail[0]=foot;
        } else {
            for(unsigned i=0;i<count_;++i)uniform_.trail[i][3]+=dt;
            while(count_>1 && uniform_.trail[count_-1][3]>=recovery)--count_;
            elapsed_+=dt;
            const float moved=distance(foot,anchor_);
            // Keep enough time coverage even when sprinting: capsules join
            // samples, so extra samples for distance would evict live history.
            constexpr float interval=recovery/(16.f-2.f);
            if(dt>0.f && elapsed_>=interval && moved>=.03f) {
                count_=std::min<unsigned>(count_+1,uniform_.trail.size());
                for(unsigned i=count_-1;i>0;--i)uniform_.trail[i]=uniform_.trail[i-1];
                anchor_=foot;elapsed_=0.f;
            }
            uniform_.trail[0]=foot;
        }
        uniform_.frame={input.simulation_seconds,radius,recovery,static_cast<float>(count_)};
    }
    FoliageContactUniform const& uniform() const noexcept {return uniform_;}
    bool intersects_xz(float x,float z,float extent) const noexcept {
        if(!count_)return false;
        float xmin=uniform_.trail[0][0],xmax=xmin;
        float zmin=uniform_.trail[0][2],zmax=zmin;
        for(unsigned i=1;i<count_;++i) {
            xmin=std::min(xmin,uniform_.trail[i][0]);xmax=std::max(xmax,uniform_.trail[i][0]);
            zmin=std::min(zmin,uniform_.trail[i][2]);zmax=std::max(zmax,uniform_.trail[i][2]);
        }
        const float reach=radius+std::max(extent,0.f);
        return x>=xmin-reach && x<=xmax+reach && z>=zmin-reach && z<=zmax+reach;
    }
    static constexpr float radius=.72f;
    static constexpr float recovery=2.4f;
private:
    FoliageContactUniform uniform_{};
    std::array<float,4> anchor_{};
    std::uint64_t pawn_=0;
    unsigned count_=0;
    float elapsed_=0.f;
};
} // namespace northstarcpp::render::weather

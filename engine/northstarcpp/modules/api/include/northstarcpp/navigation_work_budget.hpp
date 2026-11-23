#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace northstarcpp::navigation {

class NavigationWorkBudget {
public:
    static constexpr std::size_t cells_per_tick=72;
    static constexpr std::size_t cells_per_pawn=24;

    struct Job {
        std::uint64_t pawn;
        std::size_t object_index;
        bool ready;
    };

    void begin_tick() {jobs_.clear();}
    void add(Job job) {jobs_.push_back(job);}
    void reset() {
        begin_tick();
        last_raster_=last_route_=0;
    }

    // Keep independent cursors: ready routes must still get a turn while
    // other Pawns are rasterizing. Jobs contain only this tick's scene indices.
    template<class Raster,class Route>
    void run(Raster raster,Route route) {
        std::sort(jobs_.begin(),jobs_.end(),[](Job const& a,Job const& b) {
            return a.pawn<b.pawn;
        });
        auto remaining=cells_per_tick;
        visit_after(last_raster_,[&](Job& job) {
            if(!job.ready) {
                const auto slice=std::min(remaining,cells_per_pawn);
                remaining-=slice;
                last_raster_=job.pawn;
                job.ready=raster(job,slice);
            }
            return remaining!=0;
        });
        visit_after(last_route_,[&](Job const& job) {
            if(!job.ready)return true;
            last_route_=job.pawn;
            route(job);
            return false;
        });
    }

private:
    template<class Visit>
    void visit_after(std::uint64_t last,Visit visit) {
        const auto first=std::upper_bound(jobs_.begin(),jobs_.end(),last,
            [](std::uint64_t pawn,Job const& job){return pawn<job.pawn;});
        for(auto it=first;it!=jobs_.end();++it)if(!visit(*it))return;
        for(auto it=jobs_.begin();it!=first;++it)if(!visit(*it))return;
    }

    std::vector<Job> jobs_;
    std::uint64_t last_raster_=0,last_route_=0;
};

} // namespace northstarcpp::navigation

// NorthStarCpp — bounded asynchronous atmosphere / ambient sampling.
// Requests capture an immutable world-state copy before entering the worker.
#pragma once
#include "sky_environment.hpp"
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <utility>

namespace northstarcpp {
struct SkyAmbientSample {
    std::uint64_t ticket=0;
    std::uint64_t source_revision=0;
    SkyWorldPoint location{};
    double daylight=0;
    double sun_intensity=0;
    double moon_intensity=0;
    double cloud_coverage=0;
    double fog_density=0;
    double haze=0;
    std::uint32_t active_volumes=0;
    int top_priority=0;
};

class SkyAmbientQueries final {
public:
    SkyAmbientQueries():worker_([this]{run();}){}
    SkyAmbientQueries(SkyAmbientQueries const&)=delete;
    SkyAmbientQueries& operator=(SkyAmbientQueries const&)=delete;
    ~SkyAmbientQueries() noexcept {
        {
            std::lock_guard lock(mutex_);
            stopping_=true;
            queued_.clear();
        }
        condition_.notify_one();
        if(worker_.joinable())worker_.join();
    }
    // The caller must own the world-state read on the simulation thread.
    // Returns nullopt when the worker is saturated; never blocks a render.
    std::optional<std::uint64_t> request(
            SkyEnvironment const& source,SkyWorldPoint location) {
        if(!std::isfinite(location.x)||!std::isfinite(location.y)||
           !std::isfinite(location.z))
            throw std::invalid_argument("Ambient query position is invalid");
        std::lock_guard lock(mutex_);
        if(stopping_||queued_.size()>=64||completed_.size()>=128)
            return std::nullopt;
        const auto ticket=next_ticket_++;
        queued_.push_back(Task{ticket,source,location});
        condition_.notify_one();
        return ticket;
    }
    // Consumes completed result. Pending, stale and unknown IDs return nullopt.
    std::optional<SkyAmbientSample> take(std::uint64_t ticket) {
        std::lock_guard lock(mutex_);
        auto item=completed_.find(ticket);
        if(item==completed_.end())return std::nullopt;
        auto result=std::move(item->second);
        completed_.erase(item);
        return result;
    }
    std::size_t pending() const noexcept {
        std::lock_guard lock(mutex_);
        return queued_.size();
    }
    std::size_t completed() const noexcept {
        std::lock_guard lock(mutex_);
        return completed_.size();
    }
private:
    struct Task {
        std::uint64_t ticket;
        SkyEnvironment snapshot;
        SkyWorldPoint point;
    };
    void run() noexcept {
        try {
        while(true) {
            std::optional<Task> task;
            {
                std::unique_lock lock(mutex_);
                condition_.wait(lock,[this] {
                    return stopping_||!queued_.empty();
                });
                if(stopping_)return;
                task.emplace(std::move(queued_.front()));
                queued_.pop_front();
            }
            task->snapshot.set_observer(task->point);
            auto const s=task->snapshot.snapshot();
            SkyAmbientSample result{task->ticket,s.revision,task->point,
                s.daylight,s.settings.sun_intensity,s.settings.moon_intensity,
                s.settings.cloud_coverage,s.settings.fog_density,
                s.settings.haze,s.active_volume_count,s.top_volume_priority};
            {
                std::lock_guard lock(mutex_);
                if(!stopping_ && completed_.size()<128)
                    completed_.emplace(task->ticket,std::move(result));
            }
        }
        } catch(std::exception const& error) {
            {std::lock_guard lock(mutex_);stopping_=true;queued_.clear();}
            std::fprintf(stderr,"[WARN] [engine.sky] Ambient worker stopped: %s\n",
                         error.what());
        } catch(...) {
            {std::lock_guard lock(mutex_);stopping_=true;queued_.clear();}
            std::fputs("[WARN] [engine.sky] Ambient worker stopped unexpectedly\n",stderr);
        }
    }
    mutable std::mutex mutex_;
    std::condition_variable condition_;
    std::deque<Task> queued_;
    std::unordered_map<std::uint64_t,SkyAmbientSample> completed_;
    std::thread worker_;
    std::uint64_t next_ticket_=1;
    bool stopping_=false;
};
} // namespace northstarcpp

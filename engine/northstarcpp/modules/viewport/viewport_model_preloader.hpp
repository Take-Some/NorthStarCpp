#pragma once
#include "../shared/console_diagnostics.hpp"
// NorthStarCpp — bounded, two-worker, full-fidelity native model preload.
// Never blocks the rendering thread waiting for a YDR/YDD/YMAT/YTD decode.
#include <northstarcpp/native_model.hpp>
#include <algorithm>
#include <condition_variable>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <deque>
#include <exception>
#include <filesystem>
#include <string_view>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include <utility>

namespace northstarcpp::viewport_detail {

// Preloading must have at least the same path restrictions as the synchronous
// viewport loader. Do not send unvalidated user-authored paths to a worker.
inline bool safe_native_preload_reference(
    std::string_view ref,std::filesystem::path const& root) {
    namespace fs=std::filesystem;
    auto const at=ref.find('@');
    auto const asset=ref.substr(0,at);
    if(asset.empty() || asset.size()>256 || asset.front()=='/' ||
       asset.find("..")!=std::string_view::npos ||
       asset.find(':')!=std::string_view::npos ||
       asset.find('\\')!=std::string_view::npos ||
       asset.find("//")!=std::string_view::npos ||
       asset.find('\0')!=std::string_view::npos ||
       (asset.substr(asset.size()>4?asset.size()-4:0)!=".ydr" &&
        asset.substr(asset.size()>4?asset.size()-4:0)!=".ydd"))
        return false;
    if(root.empty())return true; // encrypted NSP provider resolves virtually
    try {
        auto relative=fs::u8path(std::string(asset));
        if(relative.is_absolute())return false;
        auto cursor=root;
        if(!fs::exists(cursor/relative))cursor/="assets";
        for(auto const& part:relative) {
            if(part=="." || part==".." || part.is_absolute())return false;
            cursor/=part;
            if(fs::is_symlink(cursor))return false;
        }
    } catch(...) {return false;}
    return true;
}

class NativeModelPreloader final {
public:
    using Decoder=std::function<NativeModelResource(std::string const&)>;
    enum class Status { missing, pending, ready, failed };
    explicit NativeModelPreloader(Decoder decoder):decode_(std::move(decoder)) {}
    NativeModelPreloader(NativeModelPreloader const&)=delete;
    NativeModelPreloader& operator=(NativeModelPreloader const&)=delete;
    ~NativeModelPreloader() { shutdown(); }

    // Idempotent, nonblocking; prioritized uploads are decoded first, but a
    // currently running decode is never forcefully interrupted.
    bool enqueue(std::string name,bool high_priority=false,
                 bool startup_warm_pin=false) {
        std::lock_guard<std::mutex> guard(mutex_);
        if(stopping_)return false;
        if(auto found=jobs_.find(name);found!=jobs_.end()) {
            // Visible work always wins a previously scheduled speculative
            // slot, even if its expensive decode is already in flight.
            if(high_priority)found->second.background=false;
            if(startup_warm_pin)found->second.startup_warm_pin=true;
            found->second.last_demand=std::chrono::steady_clock::now();
            // A source queued for background decoding can become visible.
            // Promote without duplicating the job or interrupting a running
            // decode. Stable FIFO ordering prevents starvation.
            if(high_priority) {
                auto it=std::find(pending_.begin(),pending_.end(),name);
                if(it!=pending_.end()) {
                    urgent_.push_back(std::move(*it));
                    pending_.erase(it);
                    changed_.notify_one();
                }
            }
            return true;
        }
        // Worker results can each pin very large multilayer texture arrays.
        // 48 is a queue/decoded-bundle count, NOT a mesh or draw limit.
        const auto* qa_legacy=std::getenv("NORTHSTARCPP_QA_LEGACY_NATIVE_QUEUE");
        const auto limit=qa_legacy && qa_legacy[0]=='1'?
            std::size_t{128}:max_outstanding_jobs;
        if(jobs_.size()>=limit)return false;
        // Speculative bundles may each contain hundreds of MiB of RED4
        // textures. Bound the number of decoded-but-not-yet-visible objects.
        // Foreground work is never restricted by this smaller prefetch cap.
        if(!high_priority) {
            std::size_t speculative=0;
            for(auto const& item:jobs_)
                if(item.second.background)++speculative;
            if(speculative>=max_background_jobs)return false;
        }
        auto [it,inserted]=jobs_.try_emplace(name);
        if(inserted) {
            it->second.background=!high_priority;
            it->second.startup_warm_pin=startup_warm_pin;
            it->second.born=std::chrono::steady_clock::now();
            it->second.last_demand=it->second.born;
        }
        if(!inserted)return true;
        try {
            if(high_priority)urgent_.push_back(std::move(name));
            else pending_.push_back(std::move(name));
            if(workers_.empty()) {
                workers_.reserve(worker_count);
                for(std::size_t i=0;i<worker_count;++i)
                    workers_.emplace_back([this] {run();});
            }
        } catch(...) {
            jobs_.erase(it);
            throw;
        }
        changed_.notify_one();
        return true;
    }

    // Never calls wait/get. Successful output moves the original full mesh
    // and decoded material data from the worker into the scene's normal cache.
    Status take(std::string const& name,std::optional<NativeModelResource>& output,
                std::exception_ptr& failure) {
        std::lock_guard<std::mutex> guard(mutex_);
        auto it=jobs_.find(name);
        if(it==jobs_.end())return Status::missing;
        // The viewport polls a pending visible mesh on every frame. Its
        // deadline advances while it remains genuinely demanded.
        it->second.last_demand=std::chrono::steady_clock::now();
        if(it->second.status==Status::pending)return Status::pending;
        auto const status=it->second.status;
        if(status==Status::ready)output=std::move(it->second.result);
        else failure=it->second.error;
        jobs_.erase(it);
        return status;
    }

    // Transfer only an already-complete, explicitly predicted/startup
    // bundle. Caller owns its source bytes for subsequent GPU prewarming;
    // this method never waits on a decoder or takes visible-only jobs.
    bool take_ready_prefetched(std::string& name,
                              std::optional<NativeModelResource>& output) {
        std::lock_guard<std::mutex> guard(mutex_);
        for(auto it=jobs_.begin();it!=jobs_.end();++it) {
            if(it->second.status!=Status::ready ||
               (!it->second.background &&
                !it->second.startup_warm_pin))continue;
            name=it->first;
            output=std::move(it->second.result);
            jobs_.erase(it);
            return true;
        }
        return false;
    }
    void shutdown() noexcept {
        {
            std::lock_guard<std::mutex> guard(mutex_);
            stopping_=true;
            pending_.clear();
            urgent_.clear();
        }
        changed_.notify_all();
        for(auto& worker:workers_)if(worker.joinable())worker.join();
        workers_.clear();
        std::lock_guard<std::mutex> guard(mutex_);
        jobs_.clear();
    }
    // A speculative asset never becomes a permanent CPU residency pin.
    // Keep worker-owned in-flight decodes, but reclaim unused, completed
    // bundles when the camera never enters the predicted sector.
    std::size_t prune_expired_background(
        std::chrono::steady_clock::duration ttl=std::chrono::seconds(8)) {
        std::lock_guard<std::mutex> guard(mutex_);
        const auto now=std::chrono::steady_clock::now();
        std::size_t discarded=0;
        for(auto it=jobs_.begin();it!=jobs_.end();) {
            if(it->second.background &&
               it->second.status!=Status::pending &&
               now-it->second.born>=ttl) {
                it=jobs_.erase(it);
                ++discarded;
            } else ++it;
        }
        return discarded;
    }
    // Cancel stale queued or completed work after a camera turn. Running
    // jobs cannot be interrupted, but their late result is safely ignored.
    // Crucially, a formerly visible job never monopolizes all 48 queue slots.
    std::size_t prune_stale_requests(
        std::chrono::steady_clock::duration foreground_ttl=
            std::chrono::seconds(2),
        std::chrono::steady_clock::duration background_ttl=
            std::chrono::seconds(8)) {
        std::lock_guard<std::mutex> guard(mutex_);
        const auto* qa_legacy=std::getenv("NORTHSTARCPP_QA_LEGACY_NATIVE_QUEUE");
        if(qa_legacy && qa_legacy[0]=='1')return 0;
        const auto now=std::chrono::steady_clock::now();
        std::size_t removed=0;
        for(auto it=jobs_.begin();it!=jobs_.end();) {
            // Scene-owned startup preload manifest pins anticipated floor
            // and terrain longer than rapidly changing visible requests.
            // Even warm pins expire to avoid permanently blocking future
            // visible scenes with unused multi-hundred-MiB bundles.
            const auto ttl=it->second.startup_warm_pin?
                std::chrono::seconds(20):
                (it->second.background?background_ttl:foreground_ttl);
            if(now-it->second.last_demand<ttl) {++it;continue;}
            const auto& key=it->first;
            pending_.erase(std::remove(pending_.begin(),pending_.end(),key),
                           pending_.end());
            urgent_.erase(std::remove(urgent_.begin(),urgent_.end(),key),
                          urgent_.end());
            it=jobs_.erase(it);
            ++removed;
        }
        return removed;
    }
    bool contains(std::string const& name) const {
        std::lock_guard<std::mutex> guard(mutex_);
        return jobs_.find(name)!=jobs_.end();
    }
    std::size_t foreground_queue_depth() const {
        std::lock_guard<std::mutex> guard(mutex_);
        return urgent_.size();
    }
    std::size_t background_outstanding() const {
        std::lock_guard<std::mutex> guard(mutex_);
        std::size_t total=0;
        for(auto const& entry:jobs_)
            if(entry.second.background)++total;
        return total;
    }
    static constexpr std::size_t max_background_jobs=4;
    static constexpr std::size_t max_outstanding_jobs=48;
    std::size_t outstanding() const {
        std::lock_guard<std::mutex> guard(mutex_);
        return jobs_.size();
    }
private:
    struct Job {
        Status status=Status::pending;
        bool background=false;
        bool startup_warm_pin=false;
        std::chrono::steady_clock::time_point born{};
        std::chrono::steady_clock::time_point last_demand{};
        std::optional<NativeModelResource> result;
        std::exception_ptr error;
    };
    void run() noexcept {
        for(;;) {
            std::string name;
            {
                std::unique_lock<std::mutex> guard(mutex_);
                changed_.wait(guard,[this]{
                    return stopping_ || !urgent_.empty() || !pending_.empty();
                });
                if(stopping_)return;
                // Preserve input order inside the priority class: otherwise
                // newly visible meshes constantly jump ahead of the ground
                // and already scheduled world geometry.
                if(!urgent_.empty() &&
                   (pending_.empty() || urgent_streak_<8)) {
                    name=std::move(urgent_.front());
                    urgent_.pop_front();
                    ++urgent_streak_;
                } else {
                    name=std::move(pending_.front());
                    pending_.pop_front();
                    urgent_streak_=0;
                }
                // A queued request may have expired during a camera jump.
                // Do not spend several seconds decoding an abandoned YTD.
                if(jobs_.find(name)==jobs_.end())continue;
            }
            std::optional<NativeModelResource> decoded;
            std::exception_ptr failure;
            auto const started=std::chrono::steady_clock::now();
            try {decoded.emplace(decode_(name));}
            catch(...) {failure=std::current_exception();}
            auto const elapsed=std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-started).count();
            if(elapsed>100.0)
                northstarcpp::diagnostics::console::logf(
                    "[PERF] [engine.assets] native_async_preload=%s ms=%.2f"
                    " status=%s\n",name.c_str(),elapsed,
                    failure?"failed":"ready");
            std::lock_guard<std::mutex> guard(mutex_);
            if(stopping_)return;
            auto it=jobs_.find(name);
            if(it==jobs_.end())continue;
            it->second.result=std::move(decoded);
            it->second.error=failure;
            it->second.status=failure?Status::failed:Status::ready;
        }
    }
    Decoder decode_;
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<std::string> pending_;
    std::deque<std::string> urgent_;
    unsigned urgent_streak_=0;
    std::unordered_map<std::string,Job> jobs_;
    static constexpr std::size_t worker_count=2; // bounded CPU/IO contention
    std::vector<std::thread> workers_;
    bool stopping_=false;
};
} // namespace northstarcpp::viewport_detail

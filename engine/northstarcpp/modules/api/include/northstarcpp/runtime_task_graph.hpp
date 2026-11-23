// NorthStarCpp — dependency-aware, budgeted frame jobs built on TaskScheduler.
// Does NOT own threads or call ECS/Jolt/GPU APIs. Providers retain mutation
// authority. tick() is non-blocking and called by the runtime coordinator.
// Job callbacks MUST be worker-safe; fixed-tick barriers remain host-owned.
#pragma once
#include <northstarcpp/task_scheduler.hpp>
#include <northstarcpp/core/runtime_frame_epoch.hpp>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <exception>
#include <future>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace northstarcpp::task_scheduler {

enum class GraphPhase : std::uint8_t {
    io=0,decode=1,simulation_preparation=2,render_preparation=3
};
enum class ResourceAccess : std::uint8_t {read,write};
struct ResourceUse {
    std::string key;
    ResourceAccess access=ResourceAccess::read;
};
enum class JobState : std::uint8_t {queued,running,complete,cancelled,failed};
struct JobGraphStats {
    std::size_t queued=0,running=0,complete=0,cancelled=0,failed=0;
    std::uint64_t worker_nanoseconds=0;
    std::size_t dispatched=0;
};
class RuntimeTaskGraph final {
public:
    using JobId=std::size_t;
    explicit RuntimeTaskGraph(TaskScheduler& scheduler,std::size_t max_in_flight=8)
        : scheduler_(scheduler),max_in_flight_(max_in_flight) {
        if(!max_in_flight||max_in_flight>1024)
            throw std::invalid_argument("Invalid runtime task in-flight budget");
    }
    // Shutdown is intentionally synchronizing: worker callbacks must not
    // outlive their captured resource owners. Do not destroy on RenderThread.
    ~RuntimeTaskGraph() {
        cancel();
        for(auto& job:nodes_)
            if(job.state==JobState::running && job.future.valid())
                job.future.wait();
    }
    RuntimeTaskGraph(RuntimeTaskGraph const&)=delete;
    RuntimeTaskGraph& operator=(RuntimeTaskGraph const&)=delete;

    // Every explicit dependency must refer to an earlier job. Read/write
    // hazards on the same logical resource automatically create ordering edges.
    // This is a graph *plan*, not a second scheduler.
    JobId add(std::string name,GraphPhase phase,Priority priority,
              std::vector<JobId> deps,std::vector<ResourceUse> resources,
              std::function<void()> work) {
        if(started_ || name.empty() || !work || nodes_.size()>=65536)
            throw std::invalid_argument("Cannot add invalid or running graph job");
        for(auto const& node:nodes_)
            if(node.name==name)throw std::invalid_argument("Duplicate graph job name");
        for(auto const id:deps)
            if(id>=nodes_.size() || nodes_[id].phase>phase)
                throw std::invalid_argument("Invalid task dependency or phase inversion");
        std::unordered_set<std::string> names;
        for(auto const& resource:resources)
            if(resource.key.empty() || !names.insert(resource.key).second)
                throw std::invalid_argument("Invalid or duplicate resource key");
        for(JobId i=0;i<nodes_.size();++i) {
            auto const& previous=nodes_[i];
            bool conflict=false;
            for(auto const& left:resources)
                for(auto const& right:previous.resources)
                    if(left.key==right.key &&
                       (left.access==ResourceAccess::write ||
                        right.access==ResourceAccess::write))
                        conflict=true;
            if(conflict) {
                if(previous.phase>phase)
                    throw std::invalid_argument("Resource hazard reverses graph phases");
                deps.push_back(i);
            }
        }
        std::sort(deps.begin(),deps.end());
        deps.erase(std::unique(deps.begin(),deps.end()),deps.end());
        JobId id=nodes_.size();
        nodes_.push_back(Node{std::move(name),phase,priority,std::move(deps),
                              std::move(resources),std::move(work)});
        return id;
    }
    // Frame-scoped graphs reject results from a stale origin/scene/VFS epoch.
    // Call once before first tick. A matching epoch must accompany every tick.
    void bind_epoch(core::RuntimeFrameEpoch expected,
                    core::EpochRequirement requirement) {
        if(started_)throw std::logic_error("Cannot change running graph epoch");
        expected_epoch_=expected;
        epoch_requirement_=requirement;
    }
    void cancel() noexcept {cancelled_->store(true,std::memory_order_relaxed);}
    // Call only on graph owner thread. Runs at most max_in_flight jobs.
    // A subsequent phase is dispatched only after all earlier phase jobs
    // have completed. Never waits on futures or touches provider state.
    JobGraphStats tick(GraphPhase permitted,
                       std::optional<core::RuntimeFrameEpoch> current_epoch={}) {
        started_=true;
        if(expected_epoch_ && (!current_epoch ||
           !core::compatible_epoch(*expected_epoch_,*current_epoch,
                                   epoch_requirement_)))
            cancel();
        for(auto& job:nodes_) {
            if(job.state!=JobState::running ||
               job.future.wait_for(std::chrono::seconds(0))!=std::future_status::ready)
                continue;
            try {
                worker_nanoseconds_+=job.future.get();
                job.state=cancelled_->load(std::memory_order_relaxed)?
                    JobState::cancelled:JobState::complete;
            } catch(Cancelled const&) {
                job.state=JobState::cancelled;
            } catch(std::exception const& error) {
                record_failure(job,error.what());
            } catch(...) {
                record_failure(job,"unknown exception");
            }
        }
        if(cancelled_->load(std::memory_order_relaxed)) {
            for(auto& job:nodes_)
                if(job.state==JobState::queued)job.state=JobState::cancelled;
            return stats();
        }
        // Find earliest unfinished phase, regardless of insertion order.
        auto phase=static_cast<int>(GraphPhase::render_preparation)+1;
        for(auto const& job:nodes_)
            if(job.state==JobState::queued || job.state==JobState::running)
                phase=std::min(phase,static_cast<int>(job.phase));
        if(phase>static_cast<int>(permitted))return stats();
        auto running=std::size_t{0};
        for(auto const& job:nodes_)if(job.state==JobState::running)++running;
        for(auto& job:nodes_) {
            if(running>=max_in_flight_)break;
            if(job.state!=JobState::queued || static_cast<int>(job.phase)!=phase)
                continue;
            bool ready=true;
            for(auto const dep:job.deps)
                if(nodes_[dep].state!=JobState::complete){ready=false;break;}
            if(!ready)continue;
            auto work=job.work;
            auto task=[work=std::move(work)]() -> std::uint64_t {
                const auto start=std::chrono::steady_clock::now();
                work();
                const auto end=std::chrono::steady_clock::now();
                return static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(end-start).count());
            };
            try {
                job.future=scheduler_.submit(job.priority,cancelled_,std::move(task));
                job.state=JobState::running;
                ++running;
                ++dispatched_;
            } catch(std::runtime_error const& error) {
                if(std::string(error.what())=="Task scheduler queue full") {
                    // Backpressure: retry next tick instead of waiting on worker.
                    break;
                }
                job.state=JobState::failed;
                if(error_.empty())error_=job.name+": "+error.what();
                cancel();
                break;
            }
        }
        return stats();
    }
    JobGraphStats stats() const noexcept {
        JobGraphStats result{};
        result.worker_nanoseconds=worker_nanoseconds_;
        result.dispatched=dispatched_;
        for(auto const& node:nodes_)switch(node.state) {
            case JobState::queued:++result.queued;break;
            case JobState::running:++result.running;break;
            case JobState::complete:++result.complete;break;
            case JobState::cancelled:++result.cancelled;break;
            case JobState::failed:++result.failed;break;
        }
        return result;
    }
    bool finished() const noexcept {
        auto s=stats();
        return s.queued==0 && s.running==0;
    }
    bool failed() const noexcept {return stats().failed!=0;}
    std::string const& last_error() const noexcept {return error_;}
    JobState state(JobId id) const {return nodes_.at(id).state;}
private:
    struct Node {
        std::string name;
        GraphPhase phase;
        Priority priority;
        std::vector<JobId> deps;
        std::vector<ResourceUse> resources;
        std::function<void()> work;
        JobState state=JobState::queued;
        std::future<std::uint64_t> future;
    };
    void record_failure(Node& job,char const* message) {
        if(cancelled_->load(std::memory_order_relaxed)) {
            job.state=JobState::cancelled;
            return;
        }
        job.state=JobState::failed;
        if(error_.empty())error_=job.name+": "+message;
        cancel();
    }

    TaskScheduler& scheduler_;
    std::size_t max_in_flight_;
    std::shared_ptr<std::atomic<bool>> cancelled_=
        std::make_shared<std::atomic<bool>>(false);
    std::vector<Node> nodes_;
    std::uint64_t worker_nanoseconds_=0;
    std::size_t dispatched_=0;
    bool started_=false;
    std::string error_;
    std::optional<core::RuntimeFrameEpoch> expected_epoch_;
    core::EpochRequirement epoch_requirement_=core::EpochRequirement::full;
};
} // namespace northstarcpp::task_scheduler

#pragma once
// NorthStarCpp: independent, deterministic prefetch admission policy.
// Existing AssetStreaming worker/priority queue remains the only I/O scheduler.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
namespace northstarcpp::streaming {
struct BudgetConfig {
    std::uint32_t max_prefetch_starts=8;
    std::uint32_t critical_reserve=2;
    std::uint32_t queue_soft_limit=48;
    std::uint64_t resident_soft_bytes=256ull*1024*1024;
    std::uint32_t cell_decode_starts=4;
    std::uint32_t cell_decode_pressure_starts=2;
    std::uint32_t hlod_preload_starts=8;
    float target_frame_ms=33.333f;
};
struct BudgetInput {
    float frame_ms=0.f;
    std::uint32_t pending_requests=0;
    std::uint64_t resident_bytes=0;
};
struct BudgetDecision {
    std::uint32_t starts=0;
    std::uint32_t critical_reserve=0;
    bool pressured=false;
    std::uint32_t cell_decode_starts=4;
    std::uint32_t hlod_preload_starts=8;
};
class StreamBudgeter final {
public:
    explicit StreamBudgeter(BudgetConfig settings={}):settings_(settings) {
        if(!settings_.max_prefetch_starts ||
           settings_.max_prefetch_starts>1024 ||
           settings_.critical_reserve>settings_.max_prefetch_starts ||
           !settings_.queue_soft_limit ||
           !settings_.resident_soft_bytes ||
           !settings_.cell_decode_starts ||
           settings_.cell_decode_starts>16 ||
           !settings_.cell_decode_pressure_starts ||
           settings_.cell_decode_pressure_starts>settings_.cell_decode_starts ||
           !settings_.hlod_preload_starts || settings_.hlod_preload_starts>64 ||
           !std::isfinite(settings_.target_frame_ms) ||
           settings_.target_frame_ms<=0.f)
            throw std::invalid_argument("Invalid stream budget");
    }
    // No allocations or sleeps; never cancels essential physics residency.
    BudgetDecision begin(BudgetInput const& metrics) noexcept {
        const bool slow=std::isfinite(metrics.frame_ms) &&
             metrics.frame_ms>settings_.target_frame_ms*1.20f;
        const bool backlog=metrics.pending_requests>=settings_.queue_soft_limit;
        const bool memory=metrics.resident_bytes>=settings_.resident_soft_bytes;
        const bool pressure=slow||backlog||memory;
        const bool limited=pressure || cooldown_!=0;
        const auto minimum_starts=std::max(1u,settings_.critical_reserve);
        // Keep one admission slot even when the configured reserve is zero.
        std::uint32_t max_starts=pressure?
            std::max(minimum_starts,settings_.max_prefetch_starts/4):
            settings_.max_prefetch_starts;
        if(pressure) {
            // Prevent oscillating the queue budget around a single bad frame.
            cooldown_=std::max<std::uint32_t>(cooldown_,4);
        } else if(cooldown_) {
            --cooldown_;
            max_starts=std::max(minimum_starts,settings_.max_prefetch_starts/2);
        }
        const auto chunk_starts=limited?
            settings_.cell_decode_pressure_starts:settings_.cell_decode_starts;
        const auto hlod_starts=limited?
            std::max(1u,settings_.hlod_preload_starts/4u):
            settings_.hlod_preload_starts;
        return {max_starts,settings_.critical_reserve,
                limited,chunk_starts,hlod_starts};
    }
    void reset() noexcept {cooldown_=0;}
private:
    BudgetConfig settings_;
    std::uint32_t cooldown_=0;
};
} // namespace northstarcpp::streaming

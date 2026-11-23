// NorthStarCpp
// Author: Kayla Verner
#include "asset_streaming.hpp"

#include <algorithm>
#include <stdexcept>
#include <limits>

namespace northstarcpp::detail {

AssetStreaming::AssetStreaming(std::size_t concurrency)
    : worker_count(concurrency)
{
    if (concurrency < 1 || concurrency > 8)
        throw std::invalid_argument("Asset streaming worker count must be 1..8");
}
AssetStreaming::~AssetStreaming() { stop(); }

void AssetStreaming::stop()
{
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (stopping)
            return;
        stopping = true;
        cancel_pending(std::make_exception_ptr(std::runtime_error("Asset manager closed")));
    }
    changed.notify_all();
    for (auto& thread : threads)
        if (thread.joinable())
            thread.join();
    threads.clear();
}

std::size_t AssetStreaming::tier(AssetPriority priority)
{
    switch (priority) {
    case AssetPriority::background: return 0;
    case AssetPriority::normal: return 1;
    case AssetPriority::critical: return 2;
    }
    throw std::invalid_argument("Invalid asset priority");
}

std::shared_ptr<AssetStreaming::Record> AssetStreaming::request(int kind, std::string path,
    AssetPriority priority, std::function<StreamValue()> load)
{
    const auto queue = tier(priority);
    std::lock_guard<std::mutex> lock(mutex);
    if (stopping)
        throw std::runtime_error("Asset manager closed");
    auto key = Key(kind, std::move(path));
    auto const found = records.find(key);
    if (found != records.end()) {
        auto record = found->second;
        ++telemetry.deduplicated;
        if (record->resident)
            ++telemetry.cache_hits;
        if (record->queued && priority > record->priority) {
            auto item = pending[tier(record->priority)].extract(record->order);
            pending[queue].insert(std::move(item));
            record->priority = priority;
            ++telemetry.promoted;
        }
        if (record->resident)
            lru.splice(lru.end(), lru, record->lru);
        trim();
        return record;
    }

    trim();
    const auto limit = pending_limit +
        (priority == AssetPriority::critical ? critical_reserve : 0);
    if (queued >= limit) {
        reclaim_abandoned();
        if (queued >= limit) {
            ++telemetry.rejected;
            return {};
        }
    }
    if (threads.empty()) {
        threads.reserve(worker_count);
        for (std::size_t i=0;i<worker_count;++i)
            threads.emplace_back(&AssetStreaming::worker, this);
    }

    auto record = std::make_shared<Record>();
    record->load = std::move(load);
    record->generation = generation;
    record->priority = priority;
    record->order = ++sequence;
    record->queued_after = dispatches;
    record->enqueued_at = std::chrono::steady_clock::now();
    auto const inserted = records.emplace(std::move(key), record);
    try {
        pending[queue].emplace(record->order, inserted.first);
    } catch (...) {
        records.erase(inserted.first);
        throw;
    }
    ++queued;
    ++telemetry.submitted;
    changed.notify_one();
    return record;
}

std::pair<AssetStreaming::Pending*, bool> AssetStreaming::next_queue()
{
    // Inspect only each tier's head. Give aged work a periodic slot while
    // preserving capacity for critical jobs during a large foreground burst.
    Pending* highest = nullptr;
    Pending* aged = nullptr;
    const bool can_age = dispatches - last_aged_dispatch >= aging_interval;
    for (auto& queue : pending) {
        if (queue.empty())
            continue;
        highest = &queue;
        const auto& record = queue.begin()->second->second;
        if (can_age && dispatches - record->queued_after >= aging_dispatches &&
            (!aged || record->order < aged->begin()->first))
            aged = &queue;
    }
    return {aged ? aged : highest, aged && aged != highest};
}

void AssetStreaming::reclaim_abandoned()
{
    for (auto& queue : pending)
        for (auto it = queue.begin(); it != queue.end();) {
            if (it->second->second.use_count() == 1) {
                records.erase(it->second);
                it = queue.erase(it);
                --queued;
                ++telemetry.abandoned;
            } else {
                ++it;
            }
        }
}

void AssetStreaming::cancel_pending(std::exception_ptr error)
{
    for (auto& queue : pending) {
        for (auto const& [order, item] : queue) {
            item->second->queued = false;
            item->second->load = {};
            item->second->completion.set_exception(error);
            records.erase(item);
            ++telemetry.abandoned;
        }
        queue.clear();
    }
    queued = 0;
}

void AssetStreaming::invalidate()
{
    std::lock_guard<std::mutex> lock(mutex);
    auto next = std::make_shared<std::atomic_bool>(true);
    generation->store(false, std::memory_order_relaxed);
    generation = std::move(next);
    cancel_pending(std::make_exception_ptr(std::runtime_error("Asset mounts changed before loading")));
    lru.clear();
    records.clear();
    resident_bytes = 0;
}

void AssetStreaming::set_budget(std::size_t bytes)
{
    std::lock_guard<std::mutex> lock(mutex);
    budget = bytes;
    trim();
}

AssetStreamingStats AssetStreaming::stats()
{
    std::lock_guard<std::mutex> lock(mutex);
    trim();
    auto result = telemetry;
    result.queued = queued;
    result.loading = loading;
    result.resident = lru.size();
    result.resident_bytes = resident_bytes;
    auto const now = std::chrono::steady_clock::now();
    for (auto const& queue : pending) {
        if (!queue.empty()) {
            auto const age = std::chrono::duration_cast<std::chrono::milliseconds>(
                now - queue.begin()->second->second->enqueued_at).count();
            result.oldest_pending_ms=std::max(result.oldest_pending_ms,
                static_cast<std::uint64_t>(std::max<std::int64_t>(0,age)));
        }
    }
    return result;
}

void AssetStreaming::trim()
{
    // Pinned records stay linked so the next trim can reclaim them after the
    // last handle is released. Hits move entries to the back in constant time.
    for (auto candidate = lru.begin(); candidate != lru.end() &&
         (resident_bytes > budget || lru.size() > pending_limit);) {
        auto item = *candidate;
        if (item->second.use_count() != 1) {
            ++candidate;
            continue;
        }
        resident_bytes -= item->second->bytes;
        ++telemetry.evicted;
        candidate = lru.erase(candidate);
        records.erase(item);
    }
}

void AssetStreaming::worker()
{
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(mutex);
            changed.wait(lock, [&] { return stopping || queued != 0; });
            if (stopping)
                return;
        }

        // Pin the VFS mount table while resolving all dependencies of this request.
        std::shared_lock<std::shared_mutex> mounted(mounts);
        std::shared_ptr<Record> record;
        Records::iterator item;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (stopping || queued == 0)
                continue;
            const auto [queue, aging_slot] = next_queue();
            item = queue->begin()->second;
            queue->erase(queue->begin());
            --queued;
            if (item->second.use_count() == 1) {
                records.erase(item); // All callers released the queued request.
                continue;
            }
            record = item->second;
            record->queued = false;
            ++dispatches;
            if (aging_slot)
                last_aged_dispatch = dispatches;
            ++loading;
            telemetry.peak_loading=std::max(telemetry.peak_loading,loading);
        }

        StreamValue value{};
        std::exception_ptr failure;
        try {
            value = record->load();
        } catch (...) {
            failure = std::current_exception();
        }

        std::lock_guard<std::mutex> lock(mutex);
        --loading;
        record->load = {};
        if (record->generation != generation) {
            // invalidate() may have cleared this iterator and requeued the key.
            record->completion.set_exception(std::make_exception_ptr(
                std::runtime_error("Asset mounts changed while loading")));
            continue;
        }
        if (!failure) {
            try {
                if (value.bytes > std::numeric_limits<std::size_t>::max() - resident_bytes)
                    throw std::overflow_error("Asset cache byte count overflow");
                record->lru = lru.insert(lru.end(), item);
            } catch (...) {
                failure = std::current_exception();
            }
        }
        if (failure) {
            ++telemetry.failed;
            record->completion.set_exception(failure);
            records.erase(item); // A later request may retry.
        } else {
            record->bytes = value.bytes;
            record->resident = true;
            ++telemetry.completed;
            resident_bytes += value.bytes;
            record->completion.set_value(std::move(value.data));
        }
        record.reset();
        trim();
    }
}

} // namespace northstarcpp::detail

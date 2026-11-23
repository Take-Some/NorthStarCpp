// NorthStarCpp
// Author: Kayla Verner
#pragma once

#include <northstarcpp/asset_streaming.hpp>

#include <condition_variable>
#include <chrono>
#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <thread>
#include <vector>


namespace northstarcpp::detail {

struct StreamValue {
    std::shared_ptr<void const> data;
    std::size_t bytes;
};

class AssetStreaming {
public:
    struct Record;
private:
    using Key = std::pair<int, std::string>;
    using Records = std::map<Key, std::shared_ptr<Record>>;
    using Pending = std::map<std::uint64_t, Records::iterator>;
    using Lru = std::list<Records::iterator>;

public:
    struct Record {
        std::promise<std::shared_ptr<void const>> completion;
        std::shared_future<std::shared_ptr<void const>> result = completion.get_future().share();
        std::function<StreamValue()> load;
        std::shared_ptr<std::atomic_bool const> generation;
        AssetPriority priority;
        std::uint64_t order = 0;
        std::uint64_t queued_after = 0;
        std::size_t bytes = 0;
        bool queued = true;
        bool resident = false;
        std::chrono::steady_clock::time_point enqueued_at{};
        Lru::iterator lru;
    };

    explicit AssetStreaming(std::size_t worker_count = 1);
    ~AssetStreaming();
    void stop();
    std::shared_ptr<Record> request(int kind, std::string path, AssetPriority priority,
                                    std::function<StreamValue()> load);
    void invalidate();
    void set_budget(std::size_t bytes);
    AssetStreamingStats stats();
    std::shared_mutex mounts;

private:
    static constexpr std::size_t pending_limit = 1024;
    static constexpr std::size_t critical_reserve = 32;
    static constexpr std::uint64_t aging_dispatches = 16;
    static constexpr std::uint64_t aging_interval = 8;
    static std::size_t tier(AssetPriority priority);

    void worker();
    std::pair<Pending*, bool> next_queue();
    void reclaim_abandoned();
    void cancel_pending(std::exception_ptr error);
    void trim();

    mutable std::mutex mutex;
    std::condition_variable changed;
    Records records;
    std::array<Pending, 3> pending;
    Lru lru;
    std::vector<std::thread> threads;
    std::size_t worker_count = 1;
    AssetStreamingStats telemetry{};
    std::shared_ptr<std::atomic_bool> generation = std::make_shared<std::atomic_bool>(true);
    std::uint64_t sequence = 0, dispatches = 0, last_aged_dispatch = 0;
    std::size_t queued = 0;
    std::size_t loading = 0;
    std::size_t resident_bytes = 0;
    std::size_t budget = 64u * 1024u * 1024u;
    bool stopping = false;
};

} // namespace northstarcpp::detail

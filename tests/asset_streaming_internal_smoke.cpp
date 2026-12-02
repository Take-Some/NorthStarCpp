// Regression coverage for the internal asynchronous asset cache.
// Runs without renderer, VFS provider, GPU or project dependencies.
#include "../engine/northstarcpp/modules/host/asset_streaming.hpp"

#include "../engine/northstarcpp/modules/host/asset_streaming_sizes.hpp"
#include "../engine/northstarcpp/modules/host/stream_budgeter.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
using northstarcpp::AssetPriority;
using northstarcpp::detail::AssetStreaming;
using northstarcpp::detail::StreamValue;
using namespace std::chrono_literals;

void require(bool value, char const* message)
{
    if (!value)
        throw std::runtime_error(message);
}

std::shared_ptr<AssetStreaming::Record> request(
    AssetStreaming& streaming, std::string name, AssetPriority priority,
    std::atomic<int>& calls)
{
    return streaming.request(1, name, priority, [&calls, name] {
        ++calls;
        return StreamValue{std::make_shared<std::string const>(name), 32};
    });
}

void wait(std::shared_ptr<AssetStreaming::Record> const& record)
{
    require(record && record->result.wait_for(5s) == std::future_status::ready,
        "Asset request did not finish");
    require(static_cast<bool>(record->result.get()), "Asset request returned null");
}

void test_lru_and_cache()
{
    northstarcpp::Scene scene;
    auto empty_size=northstarcpp::detail::memory_size(scene);
    scene.components.resize(1);
    scene.components.front().payload.resize(65536);
    require(northstarcpp::detail::memory_size(scene)>=empty_size+65536,
            "Streaming cache did not account for decoded scene payload");
    northstarcpp::streaming::BudgetConfig config;
    config.max_prefetch_starts=1;
    config.critical_reserve=0;
    northstarcpp::streaming::StreamBudgeter budget(config);
    require(budget.begin({100.f,0,0}).starts==1,"Pressure starved the only prefetch slot");
    for(int frame=0;frame<4;++frame) {
        auto recovery=budget.begin({});
        require(recovery.pressured && recovery.starts==1 &&
                recovery.cell_decode_starts==config.cell_decode_pressure_starts,
                "Streaming recovery budgets disagree");
    }
    require(!budget.begin({}).pressured,"Streaming recovery did not end");

    AssetStreaming streaming;
    std::atomic<int> calls{0};
    for (auto const* name : {"A", "B", "C", "D"}) {
        auto item = request(streaming, name, AssetPriority::normal, calls);
        wait(item);
    }
    require(streaming.stats().resident == 4, "Expected four cached assets");
    // A is the oldest of four 32-byte entries.
    streaming.set_budget(96);
    require(streaming.stats().resident == 3, "Failed to evict the oldest cache entry");
    require(streaming.stats().resident_bytes == 96, "Cache byte accounting incorrect");

    streaming.set_budget(1024);
    {
        auto b = request(streaming, "B", AssetPriority::normal, calls);
        wait(b);
        require(calls == 4, "Cache hit re-ran loader");
    }
    {
        auto a = request(streaming, "A", AssetPriority::normal, calls);
        wait(a);
        require(calls == 5, "Evicted resource was not reloaded");
    }
    auto previous = request(streaming, "D", AssetPriority::normal, calls);
    wait(previous);
    streaming.invalidate();
    require(!previous->generation->load(), "Mount invalidation did not mark prior request stale");
    require(streaming.stats().resident == 0, "Mount invalidation retained stale cache");
    auto current = request(streaming, "D", AssetPriority::normal, calls);
    wait(current);
    require(calls == 6, "New mount generation reused stale asset");
}

void test_priority_and_dedup()
{
    AssetStreaming streaming;
    std::promise<void> entered, resume;
    auto gate = resume.get_future().share();
    std::mutex order_mutex;
    std::vector<std::string> order;
    auto job = [&](std::string name, bool block) {
        return streaming.request(2, name, AssetPriority::background,
            [&, name, block] {
                if (block) {
                    entered.set_value();
                    if (gate.wait_for(5s) != std::future_status::ready)
                        throw std::runtime_error("Worker gate timed out");
                }
                std::lock_guard<std::mutex> lock(order_mutex);
                order.push_back(name);
                return StreamValue{std::make_shared<std::string const>(name), 8};
            });
    };
    auto first = job("first", true);
    require(entered.get_future().wait_for(5s) == std::future_status::ready,
        "First job did not enter worker");
    auto low = job("low", false);
    auto promoted = job("promoted", false);
    auto duplicate = streaming.request(2, "promoted", AssetPriority::critical,
        []() -> StreamValue { throw std::runtime_error("Duplicate loader executed"); });
    require(promoted == duplicate, "Identical pending loads were not deduplicated");
    resume.set_value();
    wait(first);
    wait(low);
    wait(promoted);
    require(order == std::vector<std::string>({"first", "promoted", "low"}),
        "Critical request was not scheduled before background request");
}

void test_pinning_and_failed_retry()
{
    AssetStreaming streaming;
    streaming.set_budget(0);
    std::atomic<int> calls{0};
    auto pinned = request(streaming, "pinned", AssetPriority::normal, calls);
    wait(pinned);
    require(streaming.stats().resident == 1,
        "Active handle was prematurely evicted under cache pressure");
    pinned.reset();
    require(streaming.stats().resident == 0,
        "Released handle stayed resident after a trim");

    std::atomic<int> attempts{0};
    auto failing = streaming.request(3, "recoverable", AssetPriority::normal, [&] {
        ++attempts;
        throw std::runtime_error("decode error");
        return StreamValue{};
    });
    require(failing->result.wait_for(5s) == std::future_status::ready,
        "Failed load did not finish");
    bool failed = false;
    try {
        (void)failing->result.get();
    } catch (std::runtime_error const& e) {
        failed = std::string(e.what()) == "decode error";
    }
    require(failed, "Loader error was not propagated");
    (void)streaming.stats(); // Wait for worker to remove the failed cache record.
    auto recovered = streaming.request(3, "recoverable", AssetPriority::critical,
        [&] {
            ++attempts;
            return StreamValue{std::make_shared<std::string const>("retry"), 8};
        });
    wait(recovered);
    require(attempts == 2, "Failed cache entry prevented a successful retry");
}

void test_shutdown_cancels_pending()
{
    AssetStreaming streaming;
    std::promise<void> entered, resume;
    auto gate = resume.get_future().share();
    auto running = streaming.request(4, "running", AssetPriority::normal, [&] {
        entered.set_value();
        if (gate.wait_for(5s) != std::future_status::ready)
            throw std::runtime_error("Worker gate timed out");
        return StreamValue{std::make_shared<std::string const>("running"), 8};
    });
    require(entered.get_future().wait_for(5s) == std::future_status::ready,
        "Shutdown fixture did not start");
    auto queued = streaming.request(4, "queued", AssetPriority::normal, [] {
        return StreamValue{std::make_shared<std::string const>("queued"), 8};
    });
    std::thread closer([&] { streaming.stop(); });
    auto const queue_status = queued->result.wait_for(3s);
    resume.set_value(); // Always unblock worker before joining the shutdown thread.
    closer.join();
    require(queue_status == std::future_status::ready,
        "Shutdown did not cancel the queued request");
    bool cancelled = false;
    try {
        (void)queued->result.get();
    } catch (std::runtime_error const& e) {
        cancelled = std::string(e.what()) == "Asset manager closed";
    }
    require(cancelled, "Queued request did not receive shutdown error");
    wait(running);
}

void test_pressure_and_aging()
{
    AssetStreaming streaming;
    std::promise<void> entered, resume;
    auto gate = resume.get_future().share();
    auto running = streaming.request(4, "running", AssetPriority::normal, [&] {
        entered.set_value();
        if (gate.wait_for(5s) != std::future_status::ready)
            throw std::runtime_error("Worker gate timed out");
        return StreamValue{std::make_shared<int const>(1), sizeof(int)};
    });
    require(entered.get_future().wait_for(5s) == std::future_status::ready,
        "Pressure fixture did not enter worker");

    std::vector<int> order;
    auto queue = [&](int id, AssetPriority priority) {
        return streaming.request(4, std::to_string(id), priority, [&, id] {
            order.push_back(id);
            return StreamValue{std::make_shared<int const>(id), sizeof(int)};
        });
    };
    std::vector<std::shared_ptr<AssetStreaming::Record>> background;
    for (int i=0; i<1024; ++i)
        background.push_back(queue(i, AssetPriority::background));
    require(background.back() && !queue(2048, AssetPriority::normal),
        "Queue exceeded its normal admission limit");
    background.back().reset();
    auto replacement = queue(2048, AssetPriority::normal);
    require(bool(replacement), "Queue did not reclaim an abandoned pending request");

    std::vector<std::shared_ptr<AssetStreaming::Record>> critical;
    for (int i=0; i<32; ++i)
        critical.push_back(queue(4096+i, AssetPriority::critical));
    require(critical.back() && !queue(8192, AssetPriority::critical),
        "Critical reserve did not provide bounded admission");
    resume.set_value();
    wait(running);
    for (auto const& item : background)
        if (item) wait(item);
    for (auto const& item : critical)
        wait(item);
    wait(replacement);
    require(order.front()==4096 && order.at(16)==0 && order.at(17)==4112 &&
            order.size()==1056,
        "Dispatch fairness or FIFO order under sustained demand failed");
}

void test_inflight_invalidation()
{
    AssetStreaming streaming;
    std::promise<void> entered, resume;
    auto gate = resume.get_future().share();
    auto old = streaming.request(4, "asset", AssetPriority::normal, [&] {
        entered.set_value();
        if (gate.wait_for(5s) != std::future_status::ready)
            throw std::runtime_error("Worker gate timed out");
        return StreamValue{std::make_shared<int const>(1), sizeof(int)};
    });
    require(entered.get_future().wait_for(5s) == std::future_status::ready,
        "Invalidation fixture did not enter worker");
    streaming.invalidate();
    auto refreshed = streaming.request(4, "asset", AssetPriority::critical, [] {
        return StreamValue{std::make_shared<int const>(2), sizeof(int)};
    });
    resume.set_value();
    wait(refreshed);
    require(old != refreshed && !old->generation->load() &&
        *static_cast<int const*>(refreshed->result.get().get()) == 2 &&
        streaming.stats().resident == 1,
        "Stale completion overwrote a new-generation cache record");
    try {
        (void)old->result.get();
    } catch (std::runtime_error const& error) {
        require(std::string(error.what()) == "Asset mounts changed while loading",
            "Stale in-flight request reported the wrong failure");
        return;
    }
    throw std::runtime_error("Stale in-flight request published its result");
}

void test_parallel_decode_and_telemetry()
{
    AssetStreaming streaming(3);
    std::atomic<int> active{0}, started{0}, peak{0};
    std::promise<void> release;
    auto const gate=release.get_future().share();
    std::vector<std::shared_ptr<AssetStreaming::Record>> jobs;
    for(int i=0;i<3;++i) {
        auto record=streaming.request(6,std::to_string(i),
            AssetPriority::normal,[&,i] {
                auto const count=++active;
                ++started;
                int current=peak.load();
                while(current<count && !peak.compare_exchange_weak(current,count)) {}
                if(gate.wait_for(3s)!=std::future_status::ready)
                    throw std::runtime_error("Parallel decode gate timed out");
                --active;
                return StreamValue{std::make_shared<int const>(i),sizeof(int)};
            });
        require(bool(record),"Multilane scheduler refused a valid request");
        jobs.push_back(std::move(record));
    }
    // This fixture cannot progress on a single worker; prove real concurrent
    // dispatch and never call result.get() while jobs are pending.
    auto const deadline=std::chrono::steady_clock::now()+2s;
    while(started<3 && std::chrono::steady_clock::now()<deadline)
        std::this_thread::sleep_for(1ms);
    auto const ran_concurrently=started.load()==3 && peak.load()==3;
    release.set_value();
    for(auto const& job:jobs)wait(job);
    require(ran_concurrently,"Async decode workers executed serially");
    const auto before=streaming.stats();
    require(before.submitted==3 && before.completed==3 &&
            before.peak_loading==3 && before.queued==0 &&
            before.loading==0,"Missing streaming profiler counters");
    auto same=streaming.request(6,"0",AssetPriority::critical,[]()->StreamValue {
        throw std::runtime_error("Repeated streaming load should be cached");
    });
    wait(same);
    const auto after=streaming.stats();
    require(after.cache_hits==1 && after.deduplicated==1,
            "Cache hit and request deduplication counters incorrect");
    bool rejected=false;
    try {AssetStreaming invalid(0);}
    catch(std::invalid_argument const&) {rejected=true;}
    require(rejected,"Zero worker budget should be rejected");
}

void test_bulk_eviction()
{
    AssetStreaming streaming;
    streaming.set_budget(1024u * 64u);
    std::atomic<int> calls{0};
    constexpr int total = 1024;
    for (int i = 0; i < total; ++i) {
        auto item = request(streaming, "asset_" + std::to_string(i), AssetPriority::normal, calls);
        wait(item);
    }
    auto stats = streaming.stats();
    require(stats.resident == total && stats.resident_bytes == total * 32,
        "Bulk cache residency counters incorrect");
    auto const begin = std::chrono::steady_clock::now();
    streaming.set_budget(0);
    auto const elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - begin).count();
    stats = streaming.stats();
    require(stats.resident == 0 && stats.resident_bytes == 0,
        "Bulk LRU trim did not free all unpinned assets");
    std::cout << "evicted=" << total << " trim_us=" << elapsed << '\n';
}
}

int main()
{
    try {
        test_lru_and_cache();
        test_priority_and_dedup();
        test_pinning_and_failed_retry();
        test_shutdown_cancels_pending();
        test_pressure_and_aging();
        test_inflight_invalidation();
        test_bulk_eviction();
        test_parallel_decode_and_telemetry();
        std::cout << "asset streaming regressions: PASS\n";
        return 0;
    } catch (std::exception const& error) {
        std::cerr << "asset streaming regressions: FAIL: " << error.what() << '\n';
        return 1;
    }
}

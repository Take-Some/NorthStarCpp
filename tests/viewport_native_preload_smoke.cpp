#include "../engine/northstarcpp/modules/viewport/viewport_model_preloader.hpp"
#include <northstarcpp/native_material_cache.hpp>
#include <future>
#include <vector>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <thread>
#include <optional>
#include <exception>
using northstarcpp::viewport_detail::NativeModelPreloader;
using northstarcpp::viewport_detail::safe_native_preload_reference;
int main() {
    using namespace std::chrono_literals;
    if(!safe_native_preload_reference("models/mahir_mt28.ydr",{}) ||
       !safe_native_preload_reference("models/mahir_mt28.ydd@mesh",{}) ||
       safe_native_preload_reference("../secrets.ydr",{}) ||
       safe_native_preload_reference("C:/bad.ydr",{}) ||
       safe_native_preload_reference("models/a.bin",{}))return 2;
    std::atomic<int> decoded{0};
    std::atomic<bool> gate{false};
    NativeModelPreloader loader([&](std::string const& key) {
        while(!gate.load())std::this_thread::sleep_for(1ms);
        decoded.fetch_add(1);
        if(key=="broken.ydr")throw std::runtime_error("invalid source");
        northstarcpp::NativeModelResource result;
        result.mesh.indices={0,1,2};
        result.mesh.sections.push_back({"original","",0,3,false});
        return result;
    });
    auto started=std::chrono::steady_clock::now();
    if(!loader.enqueue("model.ydr",true) ||
       !loader.enqueue("model.ydr",true) ||
       !loader.enqueue("broken.ydr"))return 3;
    auto elapsed=std::chrono::duration<double,std::milli>(
        std::chrono::steady_clock::now()-started).count();
    if(elapsed>100.)return 4; // no waiting on the slow decode
    std::optional<northstarcpp::NativeModelResource> model;
    std::exception_ptr failure;
    if(loader.take("model.ydr",model,failure)!=NativeModelPreloader::Status::pending)
        return 5;
    gate=true;
    bool loaded=false,failed=false;
    for(int i=0;i<400;++i) {
        auto status=loader.take("model.ydr",model,failure);
        if(status==NativeModelPreloader::Status::ready) {
            loaded=model && model->mesh.indices.size()==3;
            break;
        }
        std::this_thread::sleep_for(1ms);
    }
    if(!loaded)return 6; // second queued decode may already have completed
    for(int i=0;i<400;++i) {
        auto status=loader.take("broken.ydr",model,failure);
        if(status==NativeModelPreloader::Status::failed) {
            try {std::rethrow_exception(failure);}
            catch(std::runtime_error const&) {failed=true;}
            break;
        }
        std::this_thread::sleep_for(1ms);
    }
    if(!failed || decoded!=2)return 7;
    loader.shutdown();
    // Two independent large scene models must decode concurrently without
    // blocking render submission, but no more than two decoders may run.
    std::atomic<int> active{0},started_count{0},peak{0};
    std::atomic<bool> release{false};
    NativeModelPreloader parallel([&](std::string const&) {
        const int now=++active;
        ++started_count;
        int old=peak.load();
        while(old<now && !peak.compare_exchange_weak(old,now)) {}
        while(!release.load())std::this_thread::sleep_for(1ms);
        --active;
        return northstarcpp::NativeModelResource{};
    });
    if(!parallel.enqueue("model-a.ydr") ||
       !parallel.enqueue("model-b.ydr"))return 8;
    auto const deadline=std::chrono::steady_clock::now()+750ms;
    while(started_count<2 && std::chrono::steady_clock::now()<deadline)
        std::this_thread::sleep_for(1ms);
    const bool overlapped=started_count==2 && peak==2;
    release=true;
    std::optional<northstarcpp::NativeModelResource> a,b;
    std::exception_ptr a_error,b_error;
    for(int i=0;i<400 && (!a || !b);++i) {
        if(!a) (void)parallel.take("model-a.ydr",a,a_error);
        if(!b) (void)parallel.take("model-b.ydr",b,b_error);
        std::this_thread::sleep_for(1ms);
    }
    parallel.shutdown();
    if(!overlapped || !a || !b)return 9;
    // Prediction never occupies all foreground queue slots. Promoting an
    // already predicted model frees a speculative slot immediately.
    std::atomic<bool> speculation_gate{false};
    NativeModelPreloader speculative([&](std::string const&) {
        while(!speculation_gate.load())std::this_thread::sleep_for(1ms);
        return northstarcpp::NativeModelResource{};
    });
    for(int i=0;i<4;++i)
        if(!speculative.enqueue("future"+std::to_string(i)+".ydr",false))
            return 10;
    if(speculative.background_outstanding()!=4 ||
       speculative.enqueue("future4.ydr",false) ||
       !speculative.contains("future0.ydr"))
        return 11;
    if(!speculative.enqueue("future0.ydr",true) ||
       speculative.background_outstanding()!=3 ||
       !speculative.enqueue("future4.ydr",false) ||
       speculative.background_outstanding()!=4)
        return 12;
    // Foreground requests are still admitted while prediction is full.
    if(!speculative.enqueue("visible.ydr",true))
        return 13;
    speculation_gate=true;
    for(int trial=0;trial<300;++trial) {
        if(speculative.prune_expired_background(std::chrono::seconds(0))>=4)
            break;
        std::this_thread::sleep_for(1ms);
    }
    // A background model decoded but not yet visible must not be pinned
    // indefinitely. Explicit 0s TTL evicts only completed background jobs.
    if(speculative.background_outstanding()!=0)return 14;
    std::optional<northstarcpp::NativeModelResource> visible;
    std::exception_ptr visible_error;
    for(int trial=0;trial<300 && !visible;++trial) {
        (void)speculative.take("visible.ydr",visible,visible_error);
        std::this_thread::sleep_for(1ms);
    }
    speculative.shutdown();
    if(!visible)return 15;
    // Work for a previously visible cell must be cancellable even before
    // its decoder starts. It cannot occupy an urgent queue slot forever.
    NativeModelPreloader abandon([](std::string const&){
        return northstarcpp::NativeModelResource{};
    });
    if(!abandon.enqueue("exiting-sector.ydr",true) ||
       !abandon.contains("exiting-sector.ydr"))
        return 16;
    if(abandon.prune_stale_requests(std::chrono::seconds(0),
                                   std::chrono::seconds(0))!=1 ||
       abandon.contains("exiting-sector.ydr"))
        return 17;
    abandon.shutdown();
    // Scene preload manifests are explicit authoring hints: their floor/
    // terrain candidates must survive short camera jumps unlike transient
    // visibility requests, but not become unbounded persistent pins.
    NativeModelPreloader warm([](std::string const&){
        return northstarcpp::NativeModelResource{};
    });
    if(!warm.enqueue("terrain_critical.ydr",true,true) ||
       warm.prune_stale_requests(std::chrono::seconds(0),
                                 std::chrono::seconds(0))!=0 ||
       !warm.contains("terrain_critical.ydr"))
        return 18;
    warm.shutdown();
    // Cross-worker singleflight: identical original YMAT dependency
    // must decode once even while concurrent model workers request it.
    northstarcpp::NativeMaterialCache material_cache;
    std::atomic<int> material_decodes{0};
    std::atomic<bool> go{false};
    std::vector<std::future<bool>> readers;
    for(int i=0;i<8;++i)
        readers.emplace_back(std::async(std::launch::async,[&] {
            while(!go.load())std::this_thread::yield();
            auto loaded=material_cache.load("same.ymat@source",[&] {
                ++material_decodes;
                std::this_thread::sleep_for(35ms);
                northstarcpp::MaterialDefinition definition;
                definition.gpu_layers.textures[0].rgba8.assign(4096,91);
                return definition;
            });
            return loaded.gpu_layers.textures[0].rgba8.size()==4096 &&
                loaded.gpu_layers.textures[0].rgba8[23]==91;
        }));
    go=true;
    for(auto& ready:readers)if(!ready.get())return 19;
    auto const cache_stats=material_cache.stats();
    if(material_decodes!=1 || cache_stats.misses!=1 ||
       cache_stats.hits!=7 || cache_stats.shared_waits==0)return 20;
    bool rejected=false;
    try {
        (void)material_cache.load("invalid.ymat",[&]() ->northstarcpp::MaterialDefinition {
            throw std::runtime_error("Original material dependency invalid");
        });
    } catch(std::runtime_error const&) {rejected=true;}
    if(!rejected)return 21;
    auto recovered=material_cache.load("invalid.ymat",[] {
        northstarcpp::MaterialDefinition definition;
        definition.gpu_layers.textures[0].rgba8={6,5,4,3};
        return definition;
    });
    if(recovered.gpu_layers.textures[0].rgba8.size()!=4)return 22;
    std::puts("Native model preload and cross-worker YMAT singleflight, full source image bytes: PASS");
}

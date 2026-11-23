#include "window_scene_streaming.hpp"
#include "../shared/console_diagnostics.hpp"
#include "../shared/frame_profiler.hpp"
#include <northstarcpp/asset_roots.hpp>
#include <northstarcpp/physics.hpp>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <string_view>

namespace northstarcpp::window_detail {
namespace fs=std::filesystem;
namespace {
constexpr std::size_t max_pending_prefetch=64;

fs::path normalized(fs::path const& path)
{
    return path.empty()?fs::path{}:fs::absolute(path).lexically_normal();
}

template<class Byte>
bool is_chunked_scene(Byte const* signature)
{
    return signature[0]=='N' && signature[1]=='E' && signature[2]=='F' &&
        signature[3]=='8' && signature[10]==2 && signature[12]==2;
}

template<class Byte>
bool is_world_sector_manifest(Byte const* signature)
{
    return signature[0]=='N' && signature[1]=='S' &&
           signature[2]=='W' && signature[3]=='M' &&
           static_cast<unsigned char>(signature[4])==1 &&
           static_cast<unsigned char>(signature[6])==32;
}

void warn_prefetch(std::string_view path,std::exception const& error)
{
    northstarcpp::diagnostics::console::logf("[WARN] [engine.assets] Skipping streaming asset '%.*s': %s\n",
        static_cast<int>(path.size()),path.data(),error.what());
}
}

bool same_asset_directory(fs::path const& a,fs::path const& b)
{
    if(a.empty() || b.empty())return false;
    std::error_code error;
    const bool same=fs::equivalent(a,b,error);
    return !error && same;
}

void WindowSceneStreaming::clear_asset_requests()
{
    frame_publication_.invalidate();
    reset_cell_resources();
    requests_.clear();
    failed_.clear();
    completed_.clear();
    assets_.reset();
    asset_sources_={};
}

void WindowSceneStreaming::rebuild(Scene snapshot,SceneStreamingPaths const& paths,
                                   bool read_saved_chunks)
{
    frame_publication_.invalidate();
    reset_cell_resources();
    residency_.reset();
    previous_valid_=false;
    lookahead_.reset();
    budgeter_.reset();
    requests_.clear();
    completed_.clear();
    failed_.clear();
    prefetch_started_=prefetch_deferred_=0;
    prefetch_plan_.restart(snapshot.objects.size());
    native_model_only_prefetch_=std::all_of(snapshot.objects.begin(),
        snapshot.objects.end(),[](SceneObject const& object) {
            auto const& asset=object.node.asset;
            if(asset.empty())return true;
            auto const at=asset.find('@');
            auto const length=at==std::string::npos?asset.size():at;
            return length>=4 &&
                (asset.compare(length-4,4,".ydr")==0 ||
                 asset.compare(length-4,4,".ydd")==0);
        });
    if(snapshot.version!=3) {
        navigation_.reset();
        world_.reset();
        clear_asset_requests();
        return;
    }

    world_=std::make_unique<SceneWorld>(std::move(snapshot));
    navigation_=std::make_unique<SceneNavigationCells>(world_->source());
    mount_assets(paths);
    if(read_saved_chunks && !paths.scene.empty()) {
        try {
            if(!paths.archive.empty() && assets_) {
                const auto path=paths.scene.generic_u8string();
                const auto signature=assets_->read_range(path,0,16);
                if(signature.size()==16 &&
                   (is_chunked_scene(signature.data()) ||
                    is_world_sector_manifest(signature.data())))
                    residency_=std::make_unique<SceneCellAsyncResidency>(*assets_,path);
            } else if(fs::is_regular_file(paths.scene)) {
                std::ifstream source(paths.scene,std::ios::binary);
                std::array<char,16> signature{};
                source.read(signature.data(),signature.size());
                if(source.gcount()==16 &&
                   (is_chunked_scene(signature.data()) ||
                    is_world_sector_manifest(signature.data())))
                    residency_=std::make_unique<SceneCellAsyncResidency>(paths.scene);
            }
        } catch(std::exception const& error) {
            OutputDebugStringA(error.what());
        }
    }
    if(residency_) {
        world_->enable_payload_gate(true);
        for(auto const& cell : world_->source().cells)
            if(!residency_->has_chunk(cell.name))
                world_->set_cell_payload_ready(cell.name,true);
    }
}

void WindowSceneStreaming::mount_assets(SceneStreamingPaths const& paths)
{
    if(paths.scene.empty()) {
        clear_asset_requests();
        return;
    }
    const std::array identity{normalized(paths.scene),normalized(paths.archive),
        normalized(paths.archive_data),normalized(paths.shared_assets)};
    if(assets_ && asset_sources_==identity)return;
    const auto& source=identity.front();
    clear_asset_requests();
    auto store=std::make_unique<AssetManager>();
    bool mounted=false;
    if(!paths.archive.empty()) {
        store->mount_runtime_archives();
        auto const shared=paths.shared_assets.empty()?
            asset_paths::locate_shared_root(source,asset_paths::executable_dir()):
            paths.shared_assets;
        if(!shared.empty())store->mount_shared_assets(shared);
        store->mount_archive("",paths.archive,
            paths.archive_data.empty()?paths.archive:paths.archive_data);
        mounted=true;
    } else {
        store->mount_project_assets(source.parent_path(),paths.shared_assets);
        mounted=true;
    }
    if(mounted) {
        store->set_streaming_budget(256ull*1024*1024);
        asset_sources_=identity;
        assets_=std::move(store);
    }
}

void WindowSceneStreaming::prefetch_assets()
{
    prefetch_started_=prefetch_deferred_=0;
    if(!assets_ || !world_)return;
    // If every authored visual source is already served by the native
    // model decoder, skip the otherwise per-frame 20k-object VFS scan.
    // Explicit scene rebuild re-evaluates this optimization for other scenes.
    if(native_model_only_prefetch_)return;

    // Harvest already-finished I/O without blocking the frame. A completed
    // prefetch is a warm-cache hint, NOT a GPU residency pin or readiness flag:
    // keeping every decoded payload pinned caused unbounded CPU memory in dense
    // scenes and prevented AssetStreaming's LRU budget from reclaiming it.
    for(auto it=requests_.begin();it!=requests_.end();) {
        const auto ready=[](auto const& request) {return request.ready();};
        if(!std::visit(ready,it->second.request)) {
            ++it;
            continue;
        }
        try {
            std::visit([](auto const& request) {(void)request.get();},
                       it->second.request);
            completed_.insert(it->first);
        } catch(std::exception const& error) {
            failed_.insert(it->first);
            warn_prefetch(it->first,error);
        }
        it=requests_.erase(it); // Release CPU data pin after completion.
    }

    auto const& source=world_->source().objects;
    // Reuse generation-stamped stable path keys across frames. Dense maps
    // must not allocate a new hash set for every frame.
    prefetch_plan_.begin_frame();
    auto& plan=prefetch_plan_;
    const auto path_at=[&](std::size_t index)->std::string_view {
        return source[index].node.asset;
    };
    const auto known=[&](std::string_view path) {
        // Native YDR/YDD resources already have a project-local full-bundle
        // decoder in Viewport::NativeModelPreloader. A second independent
        // AssetManager prefetch would read and decompress their bytes again,
        // then contend with the actual model worker for I/O and CPU time.
        // This manager only prefetches other VFS assets (scripts, terrain,
        // textures, etc). Native worker readiness is handled separately.
        const auto selector=path.find('@');
        const auto asset=path.substr(0,selector);
        if(asset.size()>=4 &&
           (asset.compare(asset.size()-4,4,".ydd")==0 ||
            asset.compare(asset.size()-4,4,".ydr")==0))
            return true;
        return requests_.find(path)!=requests_.end() ||
               completed_.find(path)!=completed_.end() ||
               failed_.find(path)!=failed_.end();
    };
    // Visible objects first; resident-but-occluded objects are prefetched
    // second. Skipping already queued/completed assets BEFORE filling the
    // 32-entry candidate window prevents permanent first-32 starvation.
    plan.append(world_->visible_indices(),true,path_at,known);
    plan.append(world_->resident_indices(),false,path_at,known);

    for(auto it=requests_.begin();it!=requests_.end();) {
        if(!plan.demanded(it->first) ||
           std::visit([](auto const& request){return request.stale();},
                      it->second.request))
            it=requests_.erase(it);
        else ++it;
    }
    for(auto it=completed_.begin();it!=completed_.end();) {
        if(!plan.demanded(*it))it=completed_.erase(it);
        else ++it;
    }
    for(auto it=failed_.begin();it!=failed_.end();) {
        if(!plan.demanded(*it))it=failed_.erase(it);
        else ++it;
    }

    const auto issue=[&](std::string_view path,AssetPriority priority) {
        std::string const source_path(path);
        return path.find('@')==std::string_view::npos?
            Prefetch(assets_->request_bytes(source_path,priority)):
            Prefetch(assets_->request_drawable_resources(source_path,priority));
    };
    // Promote up to eight already-running visible requests if the camera
    // moved: critical work must not sit behind background preloads.
    std::size_t critical_seen=0;
    std::set<std::string_view> promoted;
    for(auto index:world_->visible_indices()) {
        auto const path=path_at(index);
        if(path.empty() || !promoted.insert(path).second)continue;
        if(++critical_seen>8)break;
        auto previous=requests_.find(path);
        if(previous==requests_.end() ||
           previous->second.priority>=AssetPriority::critical)continue;
        try {
            auto upgraded=issue(path,AssetPriority::critical);
            if(std::visit([](auto const& request){return bool(request);},upgraded)) {
                previous->second.request=std::move(upgraded);
                previous->second.priority=AssetPriority::critical;
            }
        }catch(std::exception const& error) {
            failed_.emplace(path);
            warn_prefetch(path,error);
            requests_.erase(previous);
        }
    }

    // Hard local bound prevents an otherwise healthy 120/240 FPS game loop
    // from overwhelming the three background I/O workers with thousands of
    // outstanding requests; StreamBudgeter still enforces frame/queue/CPU
    // pressure. The next frame scans the remaining demands fairly.
    const auto headroom=requests_.size()<max_pending_prefetch?
        max_pending_prefetch-requests_.size():0;
    const auto allowance=std::min<std::size_t>(
        {frame_budget_.starts,headroom,plan.size()});
    for(std::size_t i=0;i<allowance;++i) {
        const auto& candidate=plan[i];
        const auto priority=candidate.visible?
            (i<8?AssetPriority::critical:AssetPriority::normal):
            AssetPriority::background;
        try {
            auto request=issue(candidate.path,priority);
            if(!std::visit([](auto const& handle){return bool(handle);},request))
                break; // Asset queue full; retry next frame.
            requests_.insert_or_assign(std::string(candidate.path),
                AssetRequestEntry{std::move(request),priority});
            ++prefetch_started_;
        }catch(std::exception const& error) {
            failed_.emplace(candidate.path);
            warn_prefetch(candidate.path,error);
        }
    }
    prefetch_deferred_=plan.deferred()+plan.size()-prefetch_started_;
}

void WindowSceneStreaming::update(Scene const& authored,Vector3 position,
    std::string const& room,float seconds,PhysicsScene* physics)
{
    frame_publication_.invalidate();
    if(!world_)return;
    const bool qa_streaming=std::getenv("NORTHSTARCPP_QA_STREAMING_BREAKDOWN")!=nullptr;
    using StreamClock=std::chrono::steady_clock;
    auto const t0=qa_streaming?StreamClock::now():StreamClock::time_point{};
    // Origin and VFS generations are fixed throughout scene publication.
    const auto before=world_->frame_epoch(
        physics?physics->completed_fixed_ticks():0,
        assets_?assets_->mount_generation():0);
    Vector3 velocity{0.f,0.f,0.f};
    const auto& settings=world_->source().streaming;
    if(previous_valid_ && seconds>=0.0001f && std::isfinite(seconds)) {
        const Vector3 delta{position.x-previous_.x,position.y-previous_.y,
                            position.z-previous_.z};
        const auto distance=std::hypot(delta.x,delta.y,delta.z);
        // A discontinuous camera jump should not prefetch beyond its landing.
        if(distance<=std::max(32.f,settings.unload_radius)) {
            const auto inverse=1.f/seconds;
            velocity.x=std::clamp(delta.x*inverse,-5000.f,5000.f);
            velocity.y=std::clamp(delta.y*inverse,-5000.f,5000.f);
            velocity.z=std::clamp(delta.z*inverse,-5000.f,5000.f);
        }
    }
    lookahead_=Vector3{position.x+velocity.x*settings.lookahead_seconds,
                       position.y+velocity.y*settings.lookahead_seconds,
                       position.z+velocity.z*settings.lookahead_seconds};
    const auto asset_stats=assets_?assets_->streaming_stats():AssetStreamingStats{};
    frame_budget_=budgeter_.begin({
        frame_interval_ms_,
        static_cast<std::uint32_t>(std::min<std::size_t>(
            asset_stats.queued,UINT32_MAX)),
        static_cast<std::uint64_t>(asset_stats.resident_bytes)});
    world_->update(position,velocity,room,&authored,[&](SceneWorld& selected) {
        if(!residency_)return;
        residency_->apply(selected,frame_budget_.cell_decode_starts);
        for(auto const& cell : residency_->changes())
            if(!cell.empty())
                selected.set_cell_payload_ready(cell,residency_->loaded(cell));
    });
    auto const t1=qa_streaming?StreamClock::now():t0;
    bool navigation_synchronized=false;
    if(navigation_) {
        navigation_->sync(*world_);
        navigation_synchronized=true;
    }
    auto const t2=qa_streaming?StreamClock::now():t1;
    bool physics_synchronized=false;
    if(physics) {
        (void)physics->sync_scene_residency(*world_,position);
        physics_synchronized=true;
    }
    auto const t3=qa_streaming?StreamClock::now():t2;
    prefetch_assets();
    auto const t4=qa_streaming?StreamClock::now():t3;
    reconcile_cell_resources(physics_synchronized);
    auto const t5=qa_streaming?StreamClock::now():t4;
    if(qa_streaming) {
        static unsigned frame=0;
        if(++frame<=3u || frame%30u==0) {
            const auto ms=[](auto a,auto b) {
                return std::chrono::duration<double,std::milli>(b-a).count();
            };
            std::fprintf(stderr,
                "[QA] [streaming.breakdown] frame=%u world=%.3f"
                " nav=%.3f physics_sync=%.3f prefetch=%.3f"
                " residency=%.3f total=%.3f\n",
                frame,ms(t0,t1),ms(t1,t2),ms(t2,t3),
                ms(t3,t4),ms(t4,t5),ms(t0,t5));
        }
    }
    const auto after=world_->frame_epoch(
        physics?physics->completed_fixed_ticks():0,
        assets_?assets_->mount_generation():0);
    (void)frame_publication_.publish(before,after,
        navigation_!=nullptr,navigation_synchronized,
        physics!=nullptr,physics_synchronized);
    auto const s=stats();
    diagnostics::FrameQosSnapshot snapshot{};
    snapshot.streaming_requests=static_cast<std::uint32_t>(
        std::min<std::size_t>(s.requests,UINT32_MAX));
    snapshot.streaming_ready=static_cast<std::uint32_t>(
        std::min<std::size_t>(s.resolved,UINT32_MAX));
    snapshot.streaming_pending_chunks=static_cast<std::uint32_t>(
        std::min<std::size_t>(s.pending_chunks,UINT32_MAX));
    snapshot.streaming_resident_cells=static_cast<std::uint32_t>(
        std::min<std::size_t>(s.decoded_chunks,UINT32_MAX));
    snapshot.streaming_prefetch_started=static_cast<std::uint32_t>(
        std::min<std::size_t>(s.prefetch_started,UINT32_MAX));
    snapshot.streaming_prefetch_deferred=static_cast<std::uint32_t>(
        std::min<std::size_t>(s.prefetch_deferred,UINT32_MAX));
    snapshot.streaming_chunk_decode_started=static_cast<std::uint32_t>(
        std::min<std::size_t>(s.chunk_decode_started,UINT32_MAX));
    snapshot.streaming_chunk_decode_deferred=static_cast<std::uint32_t>(
        std::min<std::size_t>(s.chunk_decode_deferred,UINT32_MAX));
    snapshot.streaming_pending_bytes=s.pending_chunk_bytes;
    snapshot.streaming_resident_bytes=s.resident_asset_bytes;
    diagnostics::FrameProfileScope::record_streaming_current(snapshot);
    previous_=position;
    previous_valid_=true;
}

void WindowSceneStreaming::reset_cell_resources() noexcept
{
    for(auto const& entry:cell_resources_) {
        // Cell handles do not claim GPU ownership. Fence-aware GPU texture/
        // mesh records remain managed by GpuAssetResidencyManager.
        (void)resource_registry_.retire(entry.second,0);
        (void)resource_registry_.collect(entry.second,0);
    }
    cell_resources_.clear();
    cell_asset_generation_=0;
    cell_physics_synchronized_last_=false;
}

void WindowSceneStreaming::reconcile_cell_resources(bool physics_synchronized)
{
    if(!world_)return;
    const auto generation=assets_?assets_->mount_generation():0;
    bool all=physics_synchronized!=cell_physics_synchronized_last_;
    if(cell_resources_.empty() || generation!=cell_asset_generation_) {
        reset_cell_resources();
        cell_asset_generation_=generation;
        std::uint64_t id=1;
        for(auto const& cell:world_->source().cells)
            cell_resources_.emplace(cell.name,
                resource_registry_.create(core::ResourceKind::scene_cell,id++));
        all=true;
    }
    cell_physics_synchronized_last_=physics_synchronized;
    const auto refresh=[&](std::string const& name) {
        auto found=cell_resources_.find(name);
        if(found==cell_resources_.end())return;
        const bool requested=world_->cell_loaded(name);
        const bool cpu=requested &&
            (!residency_ || !residency_->has_chunk(name) ||
             residency_->loaded(name));
        (void)resource_registry_.mark_ready(
            found->second,core::ResourceDomain::cpu,cpu);
        // This reflects successful sync_scene_residency for the current
        // frame, not a proof of arbitrary authored per-asset collider setup.
        (void)resource_registry_.mark_ready(
            found->second,core::ResourceDomain::physics,cpu&&physics_synchronized);
        // GPU readiness is deliberately NOT synthesized from loaded chunks.
        // Only the fence-aware GPU manager may report the actual GPU state.
    };
    if(all) {
        for(auto const& cell:world_->source().cells)refresh(cell.name);
    } else {
        for(auto const& change:world_->cell_transitions())refresh(change.name);
        if(residency_)
            for(auto const& name:residency_->changes())refresh(name);
    }
}

WindowStreamingStats WindowSceneStreaming::stats() const
{
    WindowStreamingStats result;
    if(residency_) {
        result.pending_chunks=residency_->pending_cell_count();
        result.decoded_chunks=residency_->resident_cell_count();
        result.failed_chunks=residency_->failed_cell_count();
        result.pending_chunk_bytes=residency_->pending_bytes();
        result.chunk_decode_started=residency_->last_issued();
        result.chunk_decode_deferred=residency_->last_deferred();
    }
    result.requests=requests_.size()+completed_.size();
    result.resolved=completed_.size();
    result.failed=failed_.size();
    result.navigation_cells=navigation_?navigation_->resident_count():0;
    result.prefetch_started=prefetch_started_;
    result.prefetch_deferred=prefetch_deferred_;
    if(assets_)result.resident_asset_bytes=assets_->streaming_stats().resident_bytes;
    if(world_) {
        result.visible_objects=world_->visible_indices().size();
        result.resident_objects=world_->resident_indices().size();
    }
    return result;
}

} // namespace northstarcpp::window_detail

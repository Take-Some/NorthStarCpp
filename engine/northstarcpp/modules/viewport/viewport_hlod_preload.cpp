#include "viewport_internal.hpp"
#include <string_view>
#include <unordered_set>
#include <exception>
#include <cstdlib>
namespace northstarcpp {
Viewport::HlodPreloadReport Viewport::preload_hlod_sources(
    Scene const& scene, SceneWorld const* scene_world, bool streaming) {
    // Native HLOD source meshes are decoded on the existing worker and
    // materialized here only after decoding completes. Never synchronously
    // decode a cold YDD/YDR while rendering a distant sector.
    std::size_t hlod_preload_budget=state->hlod_preload_starts;
    HlodPreloadReport report{};
    // Scan one eighth of the actual HLOD clusters each frame, rather
    // than building 21k string hash lookups in a single 2ms CPU burst.
    // Original source meshes are never discarded or substituted. A
    // camera/cell transition resets the cursor, but never forces a full
    // unbudgeted speculative scan on the render thread.
    const auto* qa_hlod_full_scan=std::getenv(
        "NORTHSTARCPP_QA_HLOD_PRELOAD_EVERY_FRAME");
    const bool legacy_hlod_scan=qa_hlod_full_scan &&
        qa_hlod_full_scan[0]=='1';
    auto const* hlod_sources=streaming?
        &scene_world->hlod_proxies():nullptr;
    std::size_t hlod_scan_start=0,hlod_scan_count=0;
    if(hlod_sources && state->native_model_preloader && !hlod_sources->empty()) {
        if(state->hlod_preload_last_world!=scene_world) {
            state->hlod_preload_last_world=scene_world;
            state->hlod_preload_proxy_cursor=0;
        }
        const auto count=hlod_sources->size();
        const auto quota=legacy_hlod_scan?count:
            std::max<std::size_t>(1,(count+7u)/8u);
        hlod_scan_start=state->hlod_preload_proxy_cursor%count;
        hlod_scan_count=quota;
        if(!legacy_hlod_scan)
            state->hlod_preload_proxy_cursor=(hlod_scan_start+quota)%count;
    }
    if(hlod_scan_count) {
        // A mesh may participate in hundreds of HLOD clusters. Poll/decode
        // each unique source at most once this frame; retry deferred work
        // next frame without reducing original geometry.
        std::unordered_set<std::string_view> visited;
        visited.reserve(std::min<std::size_t>(
            hlod_scan_count*4u,scene.objects.size()));
        for(std::size_t slice=0;slice<hlod_scan_count;++slice) {
            auto const& proxy=(*hlod_sources)[
                (hlod_scan_start+slice)%hlod_sources->size()];
            for(auto const i:proxy.members) {
                if(i>=scene.objects.size())continue;
                auto const& ref=scene.objects[i].node.asset;
                if(ref.empty() || !visited.emplace(ref).second)continue;
                if(state->cached_meshes.count(ref) ||
                   state->hlod_unbakeable_assets.count(ref))continue;
                auto const path=std::string_view(ref).substr(0,ref.find('@'));
                bool const native=path.size()>4 &&
                    (path.compare(path.size()-4,4,".ydr")==0 ||
                     path.compare(path.size()-4,4,".ydd")==0);
                if(!native)continue;
                try {
                    std::optional<NativeModelResource> decoded;
                    std::exception_ptr failure;
                    auto const result=state->native_model_preloader->take(
                        ref,decoded,failure);
                    if(result==viewport_detail::NativeModelPreloader::Status::missing) {
                        if(hlod_preload_budget &&
                           state->native_model_preloader->enqueue(ref,true)) {
                            --hlod_preload_budget;
                            ++report.started;
                        } else if(!hlod_preload_budget) {
                            ++report.deferred;
                        }
                    } else if(result==viewport_detail::NativeModelPreloader::Status::ready &&
                              decoded) {
                        if(decoded->has_skin()) {
                            state->hlod_unbakeable_assets.insert(ref);
                            continue; // preserve original skinned semantics
                        }
                        for(auto& entry:decoded->materials)
                            state->cached_materials.try_emplace(
                                entry.first,std::move(entry.second));
                        state->cached_meshes.try_emplace(
                            ref,std::move(decoded->mesh));
                    } else if(result==viewport_detail::NativeModelPreloader::Status::failed) {
                        if(failure)std::rethrow_exception(failure);
                        throw std::runtime_error("Native HLOD decode failed");
                    }
                }catch(std::exception const& e) {
                    if(state->hlod_unbakeable_assets.insert(ref).second)
                        state->warn_asset("HLOD source",ref,e);
                }
            }
        }
    }
    return report;
}
} // namespace northstarcpp

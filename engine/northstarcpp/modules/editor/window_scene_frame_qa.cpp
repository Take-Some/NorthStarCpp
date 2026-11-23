#include "window_app_internal.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>

namespace northstarcpp::window_app_internal {
void App::run_check_scene_frames() {
    if(asset_zones)asset_zones->wait();
    if(!preview || !graphics)
        throw std::runtime_error("Cannot initialize scene preview");
    std::size_t frames=1;
    if(auto const* text=std::getenv("NORTHSTARCPP_QA_SCENE_FRAMES")) {
        std::string const request(text);
        if(request.empty() || request.size()>3 ||
           !std::all_of(request.begin(),request.end(),
               [](unsigned char c) {return c>='0' && c<='9';}))
            throw std::invalid_argument("NORTHSTARCPP_QA_SCENE_FRAMES expects 1..600");
        frames=std::stoul(request);
        if(frames<1 || frames>600)
            throw std::out_of_range("NORTHSTARCPP_QA_SCENE_FRAMES expects 1..600");
    }
    const std::size_t warmup=frames>=120?frames/2:frames>=10?frames/4:0;
    std::vector<double> cpu_ms;
    cpu_ms.reserve(frames-warmup);
    auto const draw_current=[&] {
        if(fps) {
            Scene visual=preview->scene();
            fps->tint(visual);
            graphics->draw(visual,-2,true,preview.get(),fps.get(),false,
                fps_camera?&fps_pose:nullptr,scene_streaming.world(),
                true,false,nullptr,nullptr,
                procedural_terrain_render_chunks(),terrain_material,
                terrain_authoring_asset?terrain_authoring_asset->materials()
                    :std::array<std::string,4>{});
        } else {
            graphics->draw(preview->scene(),-2,true,preview.get(),nullptr,false,
                fps_camera?&fps_pose:nullptr,scene_streaming.world(),
                true,false,nullptr,nullptr,
                procedural_terrain_render_chunks(),terrain_material,
                terrain_authoring_asset?terrain_authoring_asset->materials()
                    :std::array<std::string,4>{});
        }
    };
    for(std::size_t i=0;i<frames;++i) {
        update_procedural_terrain(1.f/60.f);
        auto const before=std::chrono::steady_clock::now();
        draw_current();
        auto const after=std::chrono::steady_clock::now();
        if(i>=warmup)
            cpu_ms.push_back(std::chrono::duration<double,std::milli>(
                after-before).count());
        // Only QA mode paces frames to let asynchronous assets settle.
        // Sleep is outside CPU submission timing; gameplay is not advanced.
        if(frames>1 && i+1<frames)Sleep(16);
    }
    if(frames==1)return;
    std::sort(cpu_ms.begin(),cpu_ms.end());
    auto const percentile=[&](double fraction) {
        double const at=fraction*double(cpu_ms.size()-1u);
        auto const lower=static_cast<std::size_t>(at);
        auto const upper=std::min(lower+1u,cpu_ms.size()-1u);
        return cpu_ms[lower]+(at-double(lower))*
            (cpu_ms[upper]-cpu_ms[lower]);
    };
    double total=0;
    for(auto const sample:cpu_ms)total+=sample;
    auto const slow_count=std::max<std::size_t>(1u,
        (cpu_ms.size()+99u)/100u);
    double slow_total=0;
    for(std::size_t i=cpu_ms.size()-slow_count;i<cpu_ms.size();++i)
        slow_total+=cpu_ms[i];
    auto const gpu=graphics->gpu_frame_timing(); // single, opt-in sync readback
    std::fprintf(stderr,
        "[QA] [scene.frame_distribution] frames=%zu warmup=%zu samples=%zu "
        "cpu_avg_ms=%.4f cpu_p50_ms=%.4f cpu_p95_ms=%.4f cpu_p99_ms=%.4f "
        "cpu_1pct_low_fps=%.3f gpu_valid=%u gpu_last_ms=%.4f\n",
        frames,warmup,cpu_ms.size(),total/double(cpu_ms.size()),
        percentile(.50),percentile(.95),percentile(.99),
        slow_total>0?1000.*double(slow_count)/slow_total:0.,
        unsigned(gpu && gpu->valid),gpu && gpu->valid?gpu->total_gpu_ms:0.);
}
} // namespace northstarcpp::window_app_internal

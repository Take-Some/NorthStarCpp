// NorthStarCpp — FrameQoS / StreamBudgeter / conservative VisibilityPass.
#include "../engine/northstarcpp/modules/shared/frame_profiler.hpp"
#include "../engine/northstarcpp/modules/host/stream_budgeter.hpp"
#include "../engine/northstarcpp/modules/editor/window_scene_prefetch_plan.hpp"
#include <numeric>
#include <set>
#include <vector>
#include "../engine/northstarcpp/modules/render/shared/occlusion/visibility_pass.hpp"
#include "../engine/northstarcpp/modules/viewport/viewport_native_visibility.hpp"
#include <cassert>
#include <cstdio>
#include <cmath>
#include <stdexcept>
#include <string>
using namespace northstarcpp;
static void require(bool condition,char const* error) {
    if(!condition) throw std::runtime_error(error);
}
int main() {
    try {
        streaming::StreamBudgeter budget;
        auto nominal=budget.begin({16.f,0,0});
        require(nominal.starts==8&&!nominal.pressured &&
                nominal.cell_decode_starts==4 &&
                nominal.hlod_preload_starts==8,"Nominal admission wrong");
        auto slow=budget.begin({50.f,0,0});
        require(slow.pressured&&slow.starts==2&&slow.critical_reserve==2 &&
                slow.cell_decode_starts==2 &&
                slow.hlod_preload_starts==2,
                "Frame-time pressure did not reserve critical loads");
        auto backlog=budget.begin({16.f,64,0});
        require(backlog.pressured&&backlog.starts==2,"Queue pressure not applied");
        auto ram=budget.begin({16.f,0,300ull*1024*1024});
        require(ram.pressured&&ram.starts==2,"Resident memory pressure not applied");
        auto recovering=budget.begin({16.f,0,0});
        require(recovering.pressured&&recovering.starts==4,
                "Recovery hysteresis not applied");
        budget.reset();
        require(budget.begin({16.f,0,0}).starts==8,"Reset failed");

        // Dense scene regression: all 512 unique assets must eventually be
        // admitted even though the per-frame candidate window holds only 32.
        // The old first-32 filter would leave assets 32..511 starving forever.
        std::vector<std::string> assets;
        std::vector<std::size_t> indices(512);
        std::iota(indices.begin(),indices.end(),std::size_t{0});
        for(unsigned i=0;i<512;++i)
            assets.push_back("models/large_scene_"+std::to_string(i)+".ydd");
        std::set<std::string,std::less<>> already;
        std::size_t started_total=0;
        window_detail::ScenePrefetchPlan plan(indices.size());
        for(unsigned frame=0;frame<128 && already.size()<assets.size();++frame) {
            plan.begin_frame();
            plan.append(indices,true,[&](std::size_t index)->std::string_view {
                return assets[index];
            },[&](std::string_view path) {
                return already.find(path)!=already.end();
            });
            require(plan.size()<=window_detail::ScenePrefetchPlan::capacity,
                    "Prefetch candidate window exceeded hard bound");
            for(std::size_t i=0;i<std::min<std::size_t>(8,plan.size());++i) {
                require(already.emplace(plan[i].path).second,
                        "Prefetch submitted duplicate asset");
                ++started_total;
            }
        }
        require(started_total==assets.size() && already.size()==assets.size(),
                "Dense scene prefetch permanently starved late assets");
        plan.restart(0);
        require(!plan.demanded(assets.front()),
                "Scene switch leaked old path demand markers");
        std::vector<std::size_t> repeated{0,0,1,1,2,2};
        window_detail::ScenePrefetchPlan unique(6);
        unique.append(repeated,true,[&](std::size_t index)->std::string_view {
            return assets[index];
        },[](std::string_view){return false;});
        require(unique.size()==3,"Duplicate mesh references were not deduplicated");
        unique.append(indices,false,[&](std::size_t index)->std::string_view {
            return assets[index];
        },[](std::string_view){return false;});
        require(unique.size()==32 && unique.deferred()==480,
                "Resident prefetch duplicates occupied extra slots");
        // Imported large native meshes use their full transformed AABB to
        // avoid deleting triangles that straddle the near plane. Reject only
        // complete off-camera bounds, never per-vertex near-plane failures.
        MeshAsset native{};
        native.minimum={-12.f,-2.f,-12.f};
        native.maximum={12.f,2.f,12.f};
        NorthStarRenderCube native_world{};
        native_world.rotation[0]=1.f;
        native_world.rotation[4]=1.f;
        native_world.rotation[8]=1.f;
        auto sphere=viewport_detail::native_visibility_sphere(
            native,native_world,{0.f,0.f,12.f},1.f);
        require(sphere.radius>=17.f && sphere.z==12.f,
                "Native bounds did not enclose near-plane-straddling triangles");
        render::VisibilityView safety_camera{};
        safety_camera.near_clip=0.f;
        safety_camera.far_clip=1000.f;
        safety_camera.vertical_fov_radians=2.35f;
        render::VisibilityPass native_visibility(safety_camera);
        require(native_visibility.visible(sphere),
                "Native mesh crossing the camera near plane incorrectly culled");
        require(!native_visibility.visible(viewport_detail::native_visibility_sphere(
            native,native_world,{0.f,0.f,-200.f},1.f)),
                "Fully behind-camera native mesh was submitted");
        require(!native_visibility.visible(viewport_detail::native_visibility_sphere(
            native,native_world,{500.f,0.f,40.f},1.f)),
                "Far outside-frustum native mesh was submitted");
        // Reflection and nonuniform scale are accepted without tightening
        // the conservative world-space bounds.
        native_world.rotation[0]=-2.f;
        native_world.rotation[4]=.5f;
        auto scaled=viewport_detail::native_visibility_sphere(
            native,native_world,{0.f,0.f,15.f},1.f);
        require(scaled.radius>=24.f && native_visibility.visible(scaled),
                "Reflected/nonuniform mesh lost its visible near-plane region");
        render::VisibilityView camera{};
        camera.yaw=0.f;camera.pitch=0.f;
        camera.vertical_fov_radians=2.35f;
        camera.aspect=1.25f;
        camera.far_clip=1000.f;
        render::VisibilityPass visibility(camera);
        require(visibility.visible({0.f,0.f,20.f,2.f}),"Front cube culled");
        require(!visibility.visible({0.f,0.f,-100.f,1.f}),
                "Fully behind camera cube still submitted");
        require(visibility.visible({0.f,0.f,0.f,12.f}),
                "Camera-overlapping geometry culled");
        require(!visibility.visible({500.f,0.f,50.f,1.f}),
                "Distant side cube not culled");
        require(visibility.visible({NAN,0.f,5.f,1.f}),
                "Invalid bounds must never be culled");
        const auto counters=visibility.counters();
        require(counters.tested==5&&counters.culled==2&&counters.invalid==1,
                "Visibility counters inaccurate");

        diagnostics::FrameProfiler profiler(2);
        diagnostics::FrameSample sample{};
        sample.interval_ms=16.f;sample.wall_ms=13.f;
        sample.qos.streaming_requests=6;
        sample.qos.streaming_resident_cells=4;
        sample.qos.streaming_resident_bytes=1024;
        sample.qos.streaming_prefetch_started=4;
        sample.qos.streaming_prefetch_deferred=1;
        sample.qos.streaming_chunk_decode_started=2;
        sample.qos.streaming_chunk_decode_deferred=1;
        sample.qos.hlod_preload_started=3;
        sample.qos.hlod_preload_deferred=2;
        sample.qos.visibility_candidates=counters.tested;
        sample.qos.visibility_rejected=counters.culled;
        profiler.record(sample);
        sample.qos.streaming_requests=9;
        sample.qos.streaming_resident_cells=5;
        sample.qos.streaming_pending_bytes=2048;
        profiler.record(sample);
        auto* file=std::tmpfile();
        require(file!=nullptr,"Temporary profile unavailable");
        profiler.report(file);
        std::rewind(file);
        char buffer[8192]{};
        const auto n=std::fread(buffer,1,sizeof(buffer)-1,file);
        std::fclose(file);
        const std::string json(buffer,n);
        require(json.find("\"qos\":{")!=std::string::npos,"QoS missing in profile JSON");
        require(json.find("\"streaming_prefetch_started\":8")!=std::string::npos,
                "Streaming QoS aggregation wrong");
        require(json.find("\"streaming_chunk_decode_started\":4")!=std::string::npos,
                "Cell decode started aggregate wrong");
        require(json.find("\"streaming_chunk_decode_deferred\":2")!=std::string::npos,
                "Cell decode deferred aggregate wrong");
        require(json.find("\"hlod_preload_started\":6")!=std::string::npos,
                "HLOD admission aggregation wrong");
        require(json.find("\"hlod_preload_deferred\":4")!=std::string::npos,
                "HLOD deferred aggregation wrong");
        require(json.find("\"visibility_rejected\":4")!=std::string::npos,
                "Visibility counters lost in profiler");
        require(json.find("\"streaming_queue_peak\":9")!=std::string::npos,
                "Queue peak aggregation wrong");
        std::puts("PASS FrameQoS + StreamBudgeter + CPU VisibilityPass");
        return 0;
    } catch(std::exception const& error) {
        std::fprintf(stderr,"FAIL FrameQoS milestone: %s\n",error.what());
        return 1;
    }
}

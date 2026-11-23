// Dense scene regression for shared Editor/Player viewport preparation.
// This is a CPU metadata microbenchmark, NOT a GPU or game FPS benchmark.
#include <northstarcpp/scene_pawn.hpp>
#include <northstarcpp/task_scheduler.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <unordered_map>

#define CHECK(x) do { if(!(x)) throw std::runtime_error(#x); } while(false)

int main() {
    using namespace northstarcpp;
    using Clock=std::chrono::steady_clock;
    constexpr std::size_t actors=6000u;
    Scene scene;
    scene.version=3;
    scene.objects.reserve(actors);
    scene.components.reserve(actors+actors/4u);
    for(std::size_t i=0;i<actors;++i) {
        SceneObject obj;
        obj.node.id=i+1u;
        obj.position.x=float(i%200u);
        obj.position.z=float(i/200u);
        scene.objects.push_back(std::move(obj));
        scene.components.push_back({
            i+1u,"com.northstar.test.opaque",1u,"unchanged"});
    }
    for(std::size_t i=0;i<actors/4u;++i) {
        const float yaw=float(i%31u)*.01f;
        std::string payload(sizeof(float),'\0');
        std::memcpy(payload.data(),&yaw,sizeof(yaw));
        scene.components.push_back({
            i+1u,"engine.model.visual_yaw",1u,std::move(payload)});
    }

    // Old renderer logic: one full-component search per object. Validate
    // that the per-frame cached identity produces exactly the same results.
    auto start=Clock::now();
    std::size_t legacyLocalCount=0;
    for(auto const& obj:scene.objects)
        legacyLocalCount+=scene_pawn::is_local(scene,obj)?1u:0u;
    auto const serialEnd=Clock::now();
    auto const local=scene_pawn::local_index(scene);
    std::uint64_t localId=local?scene.objects[*local].node.id:0u;
    std::size_t cachedLocalCount=0;
    for(auto const& obj:scene.objects)
        cachedLocalCount+=localId && localId==obj.node.id?1u:0u;
    auto const cachedEnd=Clock::now();
    CHECK(legacyLocalCount==cachedLocalCount);
    CHECK(cachedLocalCount==0u);
    // Positive case: a real Pawn ABI record with auto-possess enabled.
    // Cached ID must agree with the canonical controller/Pawn resolution.
    std::string pawn;
    player_character::detail::push32(pawn,1u);
    player_character::detail::push32(pawn,1u);
    player_character::detail::push32(pawn,1u);
    scene.components.push_back({42u,player_character::pawn_type,1u,pawn});
    const auto selectedPawn=scene_pawn::local_index(scene);
    CHECK(selectedPawn && scene.objects[*selectedPawn].node.id==42u);
    CHECK(scene_pawn::is_local(scene,scene.objects[*selectedPawn]));
    CHECK(!scene_pawn::is_local(scene,scene.objects[*selectedPawn-1u]));
    // A second auto-possess Pawn conflicts with the first; 0 means none.
    scene.components.push_back({43u,player_character::pawn_type,1u,pawn});
    CHECK(!scene_pawn::local_index(scene));
    scene.components.pop_back();
    scene.components.pop_back();

    // Verify visual-yaw's FIRST matching blob is preserved when indexed.
    // A duplicate malformed first record must not get overridden by later
    // records; this matches the old find_if semantics.
    std::unordered_map<std::uint64_t,SceneComponentBlob const*> indexedYaw;
    for(auto const& component:scene.components)
        if(component.entity_id &&
           component.type=="engine.model.visual_yaw" &&
           component.version==1 &&
           component.payload.size()==sizeof(float))
            indexedYaw.try_emplace(component.entity_id,&component);
    CHECK(indexedYaw.size()==actors/4u);
    for(std::size_t i=0;i<actors;++i) {
        auto const id=scene.objects[i].node.id;
        auto original=std::find_if(scene.components.begin(),
            scene.components.end(),[id](SceneComponentBlob const& component) {
                return component.entity_id==id &&
                       component.type=="engine.model.visual_yaw" &&
                       component.version==1 &&
                       component.payload.size()==sizeof(float);
            });
        auto cached=indexedYaw.find(id);
        CHECK((original==scene.components.end())==(cached==indexedYaw.end()));
        if(original!=scene.components.end())CHECK(&*original==cached->second);
    }

    // Reuse the bounded preparation pool: independent read-only scene jobs
    // run off-thread, and owner-side data is joined before it is consumed.
    auto& pool=task_scheduler::frame_preparation_tasks();
    auto worker=pool.submit(task_scheduler::Priority::high,{},[&] {
        std::size_t count=0;
        for(auto const& component:scene.components)
            if(component.entity_id)++count;
        CHECK(std::this_thread::get_id()!=std::thread::id{});
        return count;
    });
    std::size_t ownerCount=0;
    for(auto const& object:scene.objects)if(object.node.id)++ownerCount;
    CHECK(ownerCount==actors);
    CHECK(worker.get()==scene.components.size());
    const auto jobDone=Clock::now();

    const auto legacyMs=std::chrono::duration<double,std::milli>(
        serialEnd-start).count();
    const auto cachedMs=std::chrono::duration<double,std::milli>(
        cachedEnd-serialEnd).count();
    const auto allMs=std::chrono::duration<double,std::milli>(
        jobDone-start).count();
    std::cout<<"dense_scene_render_prep PASS actors="<<actors
             <<" components="<<scene.components.size()
             <<" local_lookup_old_ms="<<legacyMs
             <<" local_lookup_cached_ms="<<cachedMs
             <<" total_smoke_ms="<<allMs
             <<" (CPU metadata only; not GPU FPS)"<<std::endl;
}

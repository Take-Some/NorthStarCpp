// NorthStarCpp — CPU-only fixed-tick origin and task graph contract smoke.
#include <northstarcpp/core/world_rebase.hpp>
#include <northstarcpp/core/resource_lifecycle.hpp>
#include <northstarcpp/core/frame_publication.hpp>
#include <northstarcpp/runtime_task_graph.hpp>
#include <northstarcpp/scene_world.hpp>
#include <northstarcpp/world_math_bridge.hpp>
#include <type_traits>
#include <utility>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <future>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using northstarcpp::math::WorldPosition;
using namespace northstarcpp::math;
using namespace northstarcpp::task_scheduler;
static_assert(std::is_same_v<
    decltype(std::declval<northstarcpp::SceneWorld const&>().frame_epoch(0,0)),
    northstarcpp::core::RuntimeFrameEpoch>,
    "SceneWorld must expose canonical runtime epoch, not a private copy");
namespace {
void require(bool good,char const* what) {
    if(!good)throw std::runtime_error(what);
}
bool close(double a,double b) {return std::abs(a-b)<1.e-7;}
void check_resource_lifecycle() {
    using namespace northstarcpp::core;
    ResourceLifecycleRegistry registry;
    auto h=registry.create(ResourceKind::scene_cell,42);
    require(registry.owns(h)&&!registry.ready(h,true,false,false),
        "CPU decode may not be assumed resident on creation");
    require(registry.acquire(h),"Resource owner must acquire handle");
    require(registry.mark_ready(h,ResourceDomain::cpu) &&
            registry.mark_ready(h,ResourceDomain::physics) &&
            registry.ready(h,true,true,false) &&
            !registry.ready(h,true,true,true),
            "CPU/Physics readiness cannot imply GPU readiness");
    require(registry.mark_ready(h,ResourceDomain::gpu) &&
            registry.ready(h,true,true,true),
            "All resource domains must agree before full activation");
    require(registry.retire(h,123) &&
            !registry.ready(h,true,true,true) &&
            !registry.mark_ready(h,ResourceDomain::gpu),
            "Retirement rejects stale async completion");
    require(!registry.collect(h,200),"Active owner forbids eviction");
    require(registry.release(h),"Owner release must succeed");
    require(!registry.collect(h,122) && registry.owns(h),
        "Cannot reclaim GPU resource before actual completed fence");
    require(registry.collect(h,123) && !registry.owns(h),
        "Retired resource collected only after completed GPU fence");
    auto newer=registry.create(ResourceKind::scene_cell,42);
    require(newer.generation!=h.generation &&
            !registry.mark_ready(h,ResourceDomain::cpu) &&
            registry.mark_ready(newer,ResourceDomain::cpu),
            "Recycled resource IDs cannot accept old completion");
    bool refused_duplicate=false;
    try{(void)registry.create(ResourceKind::scene_cell,42);}
    catch(std::logic_error const&){refused_duplicate=true;}
    require(refused_duplicate,"Duplicate active ID must not overwrite owners");
}
void check_world_dto() {
    using namespace northstarcpp::world::math_bridge;
    WorldOriginSnapshot frame{{10000000000.0,-7000000000.0,3000000000.0},5};
    northstarcpp::world::Vec3d const absolute{10000000003.0,-6999999998.0,3000000005.0};
    const auto relative=to_local(absolute,frame);
    require(relative && relative->x==3.f && relative->y==2.f &&
            relative->z==5.f,"Core/world legacy DTO projection mismatch");
    const auto recovered=to_absolute(*relative,frame);
    require(recovered && close(recovered->x,absolute.x) &&
            close(recovered->y,absolute.y) &&
            close(recovered->z,absolute.z),"Core/world DTO f64 roundtrip");
    const auto invalid=to_local({1.e300,0.,0.},frame);
    require(!invalid,"Out-of-range world DTO conversion rejected");
}
void check_frame_publication() {
    using namespace northstarcpp::core;
    FramePublicationGate gate;
    RuntimeFrameEpoch before{};
    before.origin={{9000000000.,0.,-8000000000.},18};
    before.scene_generation=10;
    before.asset_generation=6;
    before.fixed_tick=400;
    auto after=before;
    after.scene_generation=11; // SceneWorld selection advances during streaming.
    require(gate.publish(before,after,true,true,true,true) &&
            gate.may_render(after) &&
            gate.snapshot()->navigation_synchronized &&
            gate.snapshot()->physics_synchronized,
            "Committed scene, navigation and physics must share an epoch");
    const auto serial=gate.snapshot()->serial;
    auto changed=after;
    changed.origin.revision++;
    require(!gate.may_render(changed),
            "Renderer must not consume a mixed World Origin epoch");
    changed=after;
    ++changed.asset_generation;
    require(!gate.may_render(changed),
            "Renderer must not use old VFS mount generation");
    changed=after;
    ++changed.scene_generation;
    require(!gate.may_render(changed),
            "Renderer must not use old streaming scene generation");
    changed=after;
    ++changed.fixed_tick;
    require(!gate.may_render(changed),
            "Renderer must not use stale simulation tick");
    require(!gate.publish(before,after,true,false,true,true) &&
            gate.status()==FramePublicationStatus::required_service_missing &&
            !gate.may_render(after),
            "Navigation readiness is required before frame publication");
    require(!gate.publish(before,after,true,true,true,false) &&
            gate.status()==FramePublicationStatus::required_service_missing,
            "Physics collision readiness is required before frame publication");
    require(gate.publish(before,after,true,true,true,true) &&
            gate.snapshot()->serial>serial,
            "A new successful frame must have a new publication serial");
    changed=before;
    changed.origin.position.x+=1024.;
    require(!gate.publish(before,changed,true,true,true,true) &&
            gate.status()==FramePublicationStatus::origin_changed,
            "A rebase during streaming must never be silently published");
    changed=after;
    changed.asset_generation++;
    require(!gate.publish(before,changed,true,true,true,true) &&
            gate.status()==FramePublicationStatus::assets_changed,
            "A VFS remount during streaming must cancel publication");
    changed=after;
    changed.scene_generation=before.scene_generation-1;
    require(!gate.publish(before,changed,true,true,true,true) &&
            gate.status()==FramePublicationStatus::stale,
            "Scene generation may not rewind during the same publication");
    gate.invalidate();
    require(!gate.may_render(after) &&
            gate.status()==FramePublicationStatus::empty,
            "Rebuild/destroy must invalidate publication");
}
void check_rebase() {
    WorldOrigin authority({10000000000.,0.,-8000000000.});
    WorldRebaseCoordinator coordination(authority);
    WorldPosition actor{7.,2.,3.};
    WorldPosition vehicle{16.,0.,-4.};
    auto participant=[](std::string name,WorldPosition& local,bool reject=false) {
        return RebaseParticipant{
            std::move(name),
            [](RebasePlan const& p) {
                return finite(p.local_shift) && p.before.revision==0;
            },
            [&local,reject](RebasePlan const& p) {
                local.x+=p.local_shift.x;
                local.y+=p.local_shift.y;
                local.z+=p.local_shift.z;
                return !reject;
            },
            [&local](RebasePlan const& p) {
                local.x-=p.local_shift.x;
                local.y-=p.local_shift.y;
                local.z-=p.local_shift.z;
            }
        };
    };
    auto members=std::vector<RebaseParticipant>{
        participant("ECS",actor),participant("Jolt",vehicle)
    };
    auto before=authority.snapshot();
    auto const next=WorldPosition{before.position.x+128.,0.,before.position.z-64.};
    auto committed=coordination.commit_at_barrier(next,0,members);
    require(committed.status==RebaseStatus::committed &&
            committed.snapshot.revision==1,"Rebase commit revision");
    require(close(actor.x,-121.) && close(actor.z,67.) &&
            close(vehicle.x,-112.) && close(vehicle.z,60.),
            "All participants received identical local shift");
    require(close(next.x+actor.x,before.position.x+7.) &&
            close(next.z+actor.z,before.position.z+3.),
            "World-space actor coordinate must be invariant");
    require(coordination.commit_at_barrier({1.,0.,0.},0,members).status==
            RebaseStatus::stale_revision,"Stale frame rejected");
    require(coordination.commit_at_barrier({1.,0.,0.},1,{}).status==
            RebaseStatus::no_participants,"No silent origin-only publish");

    // Failed participant (which may already have mutated state) must be
    // rolled back as well as preceding participants.
    WorldOrigin rollback_origin;
    WorldRebaseCoordinator rollback(rollback_origin);
    WorldPosition ecs{3.,1.,4.},physics{8.,1.,2.};
    auto should_undo=std::vector<RebaseParticipant>{
        participant("ECS",ecs),participant("Physics",physics,true)
    };
    const auto refused=rollback.commit_at_barrier({64.,0.,0.},0,should_undo);
    require(refused.status==RebaseStatus::apply_rejected &&
            rollback_origin.snapshot().revision==0 &&
            close(ecs.x,3.) && close(physics.x,8.),
            "Atomic rollback on rejected physics apply");
    // Production rebase may never commit with partial subsystem coverage.
    WorldOrigin incomplete_origin;
    WorldRebaseCoordinator complete_only(incomplete_origin,
        {"ECS","Physics","Camera","Animation","WorldPartition",
         "Navigation","Render"});
    WorldPosition unchanged{3.,1.,4.};
    auto only_ecs=std::vector<RebaseParticipant>{
        participant("ECS",unchanged)
    };
    const auto blocked=complete_only.commit_at_barrier(
        {256.,0.,0.},0,only_ecs);
    require(blocked.status==RebaseStatus::missing_required_participant &&
            blocked.participant=="Physics" &&
            incomplete_origin.snapshot().revision==0 &&
            close(unchanged.x,3.),
            "A partial runtime rebase must not publish or mutate scene");
    // Reentrant calls and direct publication must not invalidate a live
    // transaction while a participant is applying or rolling back.
    bool nested_refused=false;
    bool bypass_refused=false;
    should_undo[0].apply=[&](RebasePlan const& p) {
        WorldRebaseCoordinator nested(rollback_origin);
        nested_refused=nested.commit_at_barrier(
            {32.,0.,0.},p.before.revision,{}).status==RebaseStatus::transaction_in_progress;
        bypass_refused=!rollback_origin.publish_rebased({32.,0.,0.},p.before.revision);
        ecs.x+=p.local_shift.x;
        return true;
    };
    auto refused_nested=rollback.commit_at_barrier({64.,0.,0.},0,should_undo);
    require(nested_refused && bypass_refused &&
            refused_nested.status==RebaseStatus::apply_rejected &&
            rollback_origin.snapshot().revision==0 && close(ecs.x,3.),
            "A nested writer must not publish inside a transaction");
    auto bad=should_undo;
    bad[1].name="ECS";
    require(rollback.commit_at_barrier({64.,0.,0.},0,bad).status==
            RebaseStatus::prepare_rejected,
            "Duplicate participant identity rejected");
}
void drive(RuntimeTaskGraph& graph,GraphPhase permitted) {
    using namespace std::chrono_literals;
    for(int i=0;i<3000 && !graph.finished();++i) {
        graph.tick(permitted);
        std::this_thread::sleep_for(1ms);
    }
    graph.tick(permitted);
}
void check_graph() {
    TaskScheduler pool(2,32);
    std::mutex log_lock;
    std::vector<std::string> log;
    auto record=[&](char const* event) {
        std::lock_guard<std::mutex> hold(log_lock);
        log.emplace_back(event);
    };
    RuntimeTaskGraph g(pool,2);
    g.add("read",GraphPhase::io,Priority::high,{},{{"asset.a",ResourceAccess::write}},
          [&] {record("read");});
    g.add("decode",GraphPhase::decode,Priority::normal,{},{
              {"asset.a",ResourceAccess::read},{"decoded.a",ResourceAccess::write}},
          [&] {record("decode");});
    auto second=g.add("decode-serialize",GraphPhase::decode,Priority::normal,{},{
              {"decoded.a",ResourceAccess::write}},
          [&] {record("second");});
    g.add("render-preparation",GraphPhase::render_preparation,
          Priority::high,{second},{{"decoded.a",ResourceAccess::read}},
          [&] {record("render");});

    for(int i=0;i<200 && g.stats().complete<1;++i) {
        g.tick(GraphPhase::io);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(g.stats().complete==1 && g.stats().queued==3,
            "IO barrier must exclude decode and rendering");
    for(int i=0;i<200 && g.stats().complete<3;++i) {
        g.tick(GraphPhase::decode);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(g.stats().complete==3 && g.stats().queued==1,
            "Decode resource write hazards serialize jobs");
    drive(g,GraphPhase::render_preparation);
    auto const metrics=g.stats();
    require(g.finished() && !g.failed() && metrics.complete==4 &&
            metrics.dispatched==4,
            "Budgeted dependency graph must finish");
    require(log.size()==4 && log[0]=="read" && log[1]=="decode" &&
            log[2]=="second" && log[3]=="render",
            "Resource hazards and phase barriers ordered correctly");
    require(metrics.worker_nanoseconds>0,"Worker execution telemetry collected");

    // A stale spatial origin must invalidate queued worker jobs before
    // any staged result is allowed to reach ECS or renderer ownership.
    RuntimeTaskGraph stale(pool);
    northstarcpp::core::RuntimeFrameEpoch issued{};
    issued.origin={{10000000000.,0.,0.},5};
    issued.scene_generation=12;
    issued.asset_generation=7;
    issued.fixed_tick=1024;
    stale.bind_epoch(issued,northstarcpp::core::EpochRequirement::spatial);
    std::atomic<int> stale_executed{0};
    stale.add("stale-nav",GraphPhase::io,Priority::high,{},{
              {"nav.sector",ResourceAccess::write}},[&] {++stale_executed;});
    auto newest=issued;
    newest.origin.revision=6;
    stale.tick(GraphPhase::io,newest);
    require(stale.finished() && stale.stats().cancelled==1 &&
            stale_executed==0,"Stale spatial origin must cancel queued job");
    // Asset upload work depends on VFS generation, not simulation tick.
    newest=issued;
    newest.fixed_tick+=4;
    require(northstarcpp::core::compatible_epoch(
            issued,newest,northstarcpp::core::EpochRequirement::assets),
            "Asset generation must remain valid across simulation ticks");
    newest.asset_generation+=1;
    require(!northstarcpp::core::compatible_epoch(
            issued,newest,northstarcpp::core::EpochRequirement::assets),
            "VFS unmount/remount invalidates staged asset generation");

    RuntimeTaskGraph in_flight(pool);
    in_flight.bind_epoch(issued,northstarcpp::core::EpochRequirement::assets);
    std::promise<void> entered_worker;
    auto entered_signal=entered_worker.get_future();
    std::promise<void> release_worker;
    auto release_signal=release_worker.get_future();
    const auto job=in_flight.add("running read",GraphPhase::io,Priority::high,{},{},
        [&] {entered_worker.set_value(); release_signal.wait();});
    in_flight.tick(GraphPhase::io,issued);
    const bool did_start=entered_signal.wait_for(std::chrono::seconds(2))==
        std::future_status::ready;
    in_flight.tick(GraphPhase::io,newest);
    release_worker.set_value();
    for(int i=0;i<500 && !in_flight.finished();++i) {
        in_flight.tick(GraphPhase::io,newest);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(did_start && in_flight.finished() &&
            in_flight.state(job)==JobState::cancelled && !in_flight.failed(),
            "Work finishing after VFS invalidation must not be publishable");

    RuntimeTaskGraph cancelled(pool);
    std::atomic<int> entered{0};
    cancelled.add("never",GraphPhase::io,Priority::background,{},{
                  {"scene",ResourceAccess::read}},[&] {++entered;});
    cancelled.cancel();
    cancelled.tick(GraphPhase::render_preparation);
    require(cancelled.finished() && cancelled.stats().cancelled==1 &&
            entered==0,"Pre-dispatch cancellation honored");

    RuntimeTaskGraph failed(pool);
    failed.add("bad",GraphPhase::io,Priority::high,{},{
               {"asset",ResourceAccess::write}},
               [] {throw std::runtime_error("decode error");});
    failed.add("dependent",GraphPhase::decode,Priority::normal,{},{
               {"asset",ResourceAccess::read}},[&] {++entered;});
    drive(failed,GraphPhase::render_preparation);
    require(failed.finished() && failed.failed() &&
            failed.stats().cancelled==1 && entered==0 &&
            failed.last_error().find("decode error")!=std::string::npos,
            "Failure cancels dependent tasks without running them");
}
}
int main() {
    try {
        check_resource_lifecycle();
        check_world_dto();
        check_rebase();
        check_frame_publication();
        check_graph();
        std::cout<<"PASS: frame publication + transactional origin rollback + dependency graph\n";
        return 0;
    } catch(std::exception const& e) {
        std::cerr<<"FAIL runtime coordination: "<<e.what()<<'\n';
        return 1;
    }
}

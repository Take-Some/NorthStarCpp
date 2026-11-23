#include <northstarcpp/core/ecs_rebase_participant.hpp>
#include <northstarcpp/scene.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace northstarcpp;
int main() {
 try {
    Scene scene;
    scene.version=3;
    SceneObject item{};
    item.node.id=17;
    item.name="rebase-actor";
    item.position={7.f,2.f,3.f};
    item.size=1.f;
    scene.objects.push_back(item);
    EcsWorld ecs;
    ecs.load(scene);
    if(ecs.size()!=1)throw std::runtime_error("ECS load failed");
    auto entity=ecs.at(0);
    math::WorldOrigin origin({10000000000.,0.,-8000000000.});
    math::WorldRebaseCoordinator coordinator(origin);
    auto p=core::make_ecs_rebase_participant(ecs);
    auto old=ecs.object(entity).position;
    auto result=coordinator.commit_at_barrier({10000000128.,0.,-8000000064.},0,{p});
    auto shifted=ecs.object(entity).position;
    if(result.status!=math::RebaseStatus::committed ||
       result.snapshot.revision!=1 ||
       std::abs(shifted.x+121.f)>1.e-5f ||
       std::abs(shifted.z-67.f)>1.e-5f ||
       !ecs.alive(entity))
        throw std::runtime_error("ECS participant did not shift a real provider entity");
    // Inject an apply failure after real Flecs mutation and verify rollback.
    auto fresh=core::make_ecs_rebase_participant(ecs);
    auto reject=math::RebaseParticipant{
       "Physics",[](auto const&){return true;},
       [](auto const&){return false;},
       [](auto const&){}
    };
    result=coordinator.commit_at_barrier({10000000256.,0.,-8000000064.},1,{fresh,reject});
    auto recovered=ecs.object(entity).position;
    if(result.status!=math::RebaseStatus::apply_rejected ||
       origin.snapshot().revision!=1 ||
       std::abs(recovered.x-shifted.x)>1.e-5f ||
       std::abs(recovered.z-shifted.z)>1.e-5f)
        throw std::runtime_error("Failed Physics apply did not restore Flecs transform");
    // A stale snapshot must not mutate native ECS.
    auto stale=core::make_ecs_rebase_participant(ecs);
    ecs.update(entity,item);
    result=coordinator.commit_at_barrier({10000000384.,0.,-8000000064.},1,{stale});
    if(result.status!=math::RebaseStatus::prepare_rejected ||
       origin.snapshot().revision!=1 ||
       ecs.object(entity).position.x!=old.x)
        throw std::runtime_error("ECS mutation after capture was accepted");
    std::cout<<"PASS ECS native rebase apply, rollback and stale validation\n";
    return 0;
 }catch(std::exception const& e) {
    std::cerr<<"FAIL ECS rebase: "<<e.what()<<'\n';return 1;
 }
}

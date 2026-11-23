// Real Jolt + Flecs world-origin transaction (no GPU required).
#include "qa_scene_fixture.hpp"
#include <northstarcpp/physics.hpp>
#include <northstarcpp/ecs.hpp>
#include <northstarcpp/core/ecs_rebase_participant.hpp>
#include <northstarcpp/core/world_rebase.hpp>
#include <cmath>
#include <cstdlib>
#include <string>
#include <iostream>
#include <stdexcept>

using namespace northstarcpp;
namespace {
void require(bool ok,char const* why) {
    if(!ok)throw std::runtime_error(why);
}
bool near(double a,double b,double tolerance=.002) {
    return std::abs(a-b)<tolerance;
}
void tick(PhysicsScene& physics,int count=1) {
    for(int i=0;i<count;++i)physics.step(1.f/120.f);
}
}
int main() {
    try {
        char const* expected_env=std::getenv("NORTHSTARCPP_EXPECT_PHYSICS");
        auto expected=expected_env?std::string(expected_env):std::string("Jolt");
        Scene scene=qa::make({
            {"Static floor",{0.f,0.f,0.f},4.f,0x334455,false,0.f},
            {"Moving cargo",{4.f,6.f,1.f},1.f,0xcccccc,false,5.f},
            // Bullet deliberately has no optional Character/Pawn extension.
            // It still must rebase real dynamic bodies in the same way.
            {"Simulated passenger",{1.f,5.f,0.f},1.f,0xffffff,
                expected=="Jolt",2.f}
        });
        PhysicsScene physics(scene);
        require(physics.provider_name()==expected &&
                physics.supports_world_rebase(),
                "Selected Physics provider must expose reversible World Rebase");
        require(physics.completed_fixed_ticks()==0,
                "New simulation clock must start at zero");
        tick(physics,24);
        // World geometry is stored in provider-local mesh/terrain shapes.
        // Rebasing must translate their registered body transforms as well.
        physics.add_static_mesh({
            {20.f,2.f,-2.f},{20.f,2.f,2.f},
            {24.f,2.f,2.f},{24.f,2.f,-2.f}},
            {0u,1u,2u,0u,2u,3u});
        auto const original_mesh=physics.sweep_sphere(
            {22.f,4.f,0.f},{22.f,-1.f,0.f},.15f);
        require(original_mesh && original_mesh->fraction<.55f,
            "Original GPU-independent static triangle collider is missing");
        const bool has_terrain=physics.supports_streamed_terrain();
        if(has_terrain) {
            physics.upsert_terrain_chunk(1,0,{
                {30.f,3.f,-2.f},{30.f,3.f,2.f},
                {34.f,3.f,2.f},{34.f,3.f,-2.f}},
                {0u,1u,2u,0u,2u,3u});
            physics.commit_streamed_terrain();
            auto hit=physics.sweep_sphere(
                {32.f,5.f,0.f},{32.f,0.f,0.f},.15f);
            require(hit && hit->fraction<.55f,
                "Jolt streamed-terrain collision is not resident");
        }
        auto captured=physics.scene();
        auto const original_cargo=captured.objects[1].position;
        const auto original_pawn=captured.objects[2].position;
        math::WorldOrigin origin({10000000000.,0.,-8000000000.});
        EcsWorld external;
        external.load(captured);
        auto ecs=core::make_ecs_rebase_participant(external);
        math::WorldRebaseCoordinator coordinator(origin);

        auto rebase=physics.make_world_rebase_participant();
        auto const committed=coordinator.commit_at_barrier(
            {10000000128.,0.,-8000000064.},0,{ecs,rebase});
        require(committed.status==math::RebaseStatus::committed &&
                committed.snapshot.revision==1 &&
                physics.completed_fixed_ticks()==24,
                "Native physics/ECS rebase must publish one origin revision, not tick");
        const auto moved_mesh=physics.sweep_sphere(
            {-106.f,4.f,64.f},{-106.f,-1.f,64.f},.15f);
        require(moved_mesh && moved_mesh->fraction<.55f,
            "Static triangle mesh failed to follow physical rebase");
        const auto old_mesh_location=physics.sweep_sphere(
            {22.f,4.f,0.f},{22.f,-1.f,0.f},.15f);
        require(!old_mesh_location || old_mesh_location->fraction>.55f,
            "Old static mesh spatial location still collides");
        if(has_terrain) {
            const auto terrain_hit=physics.sweep_sphere(
                {-96.f,5.f,64.f},{-96.f,0.f,64.f},.15f);
            require(terrain_hit && terrain_hit->fraction<.55f,
                "Streamed terrain collider did not move with World Origin");
        }
        auto const moved_cargo=physics.scene().objects[1].position;
        auto const moved_pawn=physics.scene().objects[2].position;
        require(near(moved_cargo.x,original_cargo.x-128.) &&
                near(moved_cargo.z,original_cargo.z+64.) &&
                near(moved_pawn.x,original_pawn.x-128.) &&
                near(moved_pawn.z,original_pawn.z+64.),
                "Jolt rigidbody and Pawn must translate together");
        const auto pos=physics.body_transform(1);
        require(pos &&
                near(pos->elements[3][0],moved_cargo.x) &&
                near(pos->elements[3][2],moved_cargo.z),
                "Provider native transforms differ from PhysicsScene poses");
        auto external_pos=external.object(external.at(1)).position;
        require(near(external_pos.x,moved_cargo.x),
                "External Flecs coordinate epoch mismatch");

        // Exact snapshot rollback of both native body positions and host ECS
        // when a downstream participant cannot publish its render epoch.
        auto original=physics.scene().objects[1].position;
        auto phys2=physics.make_world_rebase_participant();
        auto reject=math::RebaseParticipant{
            "Render",[](auto const&){return true;},
            [](auto const&){return false;},
            [](auto const&){}};
        auto const failed=coordinator.commit_at_barrier(
            {10000000256.,0.,-8000000064.},1,{phys2,reject});
        auto unchanged=physics.scene().objects[1].position;
        require(failed.status==math::RebaseStatus::apply_rejected &&
                origin.snapshot().revision==1 &&
                near(unchanged.x,original.x)&&near(unchanged.z,original.z),
                "Physics rollback must restore exact pre-transaction coordinates");

        // A capture from the previous fixed tick cannot rebase a newer world.
        auto stale=physics.make_world_rebase_participant();
        tick(physics);
        auto const denied=coordinator.commit_at_barrier(
            {10000000384.,0.,-8000000064.},1,{stale});
        require(denied.status==math::RebaseStatus::prepare_rejected &&
                origin.snapshot().revision==1 &&
                physics.completed_fixed_ticks()==25,
                "Stale physical frame must reject origin publication");
        require(near(physics.scene().objects[1].position.x,original.x),
                "Stale rebase must not move the physics body");

        std::cout<<"PASS: native Physics + Flecs world-origin rebase, exact rollback, stale tick\n";
        return 0;
    } catch(std::exception const& err) {
        std::cerr<<"FAIL: "<<err.what()<<"\n";
        return 1;
    }
}

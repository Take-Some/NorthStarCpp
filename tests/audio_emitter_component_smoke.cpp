#include <northstarcpp/audio_emitter_component.hpp>
#include <northstarcpp/foliage_canopy_evidence.hpp>
#include <northstarcpp/vehicle_audio_emitter.hpp>
#include <iostream>
#include <optional>
using namespace northstarcpp;
using namespace northstarcpp::acoustics;
int main(){
    if(from_physics_material(physics_surface::wood)!=Surface::Wood ||
       from_physics_material(physics_surface::metal)!=Surface::Metal ||
       from_physics_material(999)!=Surface::Unknown)return 99;
    AudioEmitterRegistry registry;
    AudioEmitterComponent tree{};
    tree.entity=42;tree.cause=AudioCause::FoliageMotion;
    tree.evidence=Evidence::CanopyMeshMaterial;
    tree.surface=Surface::Foliage;tree.source_resident=true;
    tree.looping=true;tree.excitation=.5f;
    if(!registry.upsert(tree)||registry.size()!=1)return 1;
    auto invalid=tree;invalid.entity=0;
    if(registry.upsert(invalid))return 2;
    invalid=tree;invalid.evidence=Evidence::None;
    if(registry.upsert(invalid))return 3;
    invalid=tree;invalid.source_resident=false;
    if(registry.upsert(invalid))return 4;
    AudioEmitterComponent rain{};
    rain.cause=AudioCause::RainSurfaceImpact;
    rain.evidence=Evidence::RainCollision;rain.surface=Surface::Stone;
    rain.event=100;rain.excitation=.2f;rain.source_resident=true;
    if(!registry.upsert(rain))return 5;
    rain.event=0;
    if(registry.upsert(rain))return 6;
    AudioEmitterComponent foot{};
    foot.cause=AudioCause::FootGroundContact;
    foot.evidence=Evidence::FootPhysicsContact;foot.surface=Surface::Concrete;
    foot.entity=12;foot.event=101;foot.excitation=.2f;foot.source_resident=true;
    if(!registry.upsert(foot))return 7;
    auto vehicle=tree;
    vehicle.entity=99;vehicle.cause=AudioCause::VehiclePowertrain;
    vehicle.evidence=Evidence::RunningPowertrain;vehicle.surface=Surface::Unknown;
    if(!registry.upsert(vehicle))return 8;
    auto obstructed=propagate({0,1,0},{10,1,0},[](auto,auto)
        ->std::optional<AcousticHit>{return AcousticHit{Surface::Concrete,3.f};});
    if(obstructed.obstacles!=1||obstructed.gain>=.5f||
       obstructed.high_frequency>=obstructed.gain||
       obstructed.early_reflection<=0.f)return 9;
    auto clear=propagate({0,1,0},{10,1,0},[](auto,auto)
        ->std::optional<AcousticHit>{return std::nullopt;});
    if(clear.obstacles||clear.gain!=1.f)return 10;
    registry.end_frame({42,12},{101});
    if(registry.size()!=2)return 11;
    registry.erase_entity(42);
    if(registry.size()!=1)return 12;
    shared_assets::Drawable drawable;
    shared_assets::MeshPart part;
    part.name="leaves";part.material="materials/foliage/tree.ymat@leaf";
    part.vertices.resize(3);part.indices={0,1,2};
    drawable.meshes.push_back(part);
    MaterialDefinition m; m.blend_mode=1;
    auto yes=[&](std::string const&)->std::optional<MaterialDefinition>{return m;};
    auto no=[&](std::string const&)->std::optional<MaterialDefinition>{return std::nullopt;};
    if(!contains_canopy_geometry(std::vector{drawable},yes))return 13;
    if(contains_canopy_geometry(std::vector{drawable},no))return 14;
    drawable.meshes[0].name="bark";
    drawable.meshes[0].material="materials/bark.ymat";
    if(contains_canopy_geometry(std::vector{drawable},yes))return 15;
    drawable.meshes[0]=part;
    drawable.meshes[0].indices={0,0,0};
    if(contains_canopy_geometry(std::vector{drawable},yes))return 16;
    NorthStarVehicleState running{};
    running.size=sizeof(running);
    running.entity_index=17;
    running.speed=30.f; // Speed alone is never proof of a running motor.
    running.position[0]=12.f;
    NorthStarVehiclePowertrainState motor{};
    motor.size=sizeof(motor);
    motor.engine_rpm=0.f;
    if(powertrain_audio_emitter(17,running,motor))return 17;
    motor.engine_rpm=850.f;
    auto engine=powertrain_audio_emitter(17,running,motor);
    if(!engine||!valid(*engine)||engine->cause!=AudioCause::VehiclePowertrain||
       engine->world_position.x!=12.f)return 18;
    if(powertrain_audio_emitter(0,running,motor))return 19;
    motor.engine_rpm=0.f;
    if(powertrain_audio_emitter(17,running,motor))return 20;
    std::cout<<"Causal emitters, acoustic propagation and leaf proof: PASS\n";
}

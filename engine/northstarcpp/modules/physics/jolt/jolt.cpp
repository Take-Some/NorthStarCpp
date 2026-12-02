// NorthStarCpp
// Author: Kayla Verner
// Updated: 2026
// Alternative physics provider: Jolt Physics by Jorrit Rouwe (MIT).
// Jolt upstream copyrights and license are retained in sdk/vendor/sources/JoltPhysics.

#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Body/MotionProperties.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Collision/Shape/PlaneShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Vehicle/WheeledVehicleController.h>
#include <Jolt/Physics/Ragdoll/Ragdoll.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>

#include <northstarcpp/physics_plugin.h>
#include <northstarcpp/physics_clock_plugin.h>
#include <northstarcpp/physics_support_motion_plugin.h>
#include <northstarcpp/physics_ragdoll_plugin.h>
#include <northstarcpp/physics_ragdoll_motor_plugin.h>
#include <northstarcpp/physics_rebase_plugin.h>
#include <northstarcpp/physics_terrain_streaming_api.h>
#include <northstarcpp/physics_surface.hpp>
#include <northstarcpp/physics_vehicle_plugin.h>
#include <northstarcpp/physics_vehicle_frame_plugin.h>
#include <northstarcpp/physics_vehicle_occupants_plugin.h>
#include "module_provider.hpp"
#include "jolt_mesh.hpp"
#include "jolt_math_bridge.hpp"
#include "jolt_response_layers.hpp"
#include "jolt_direction_change.hpp"
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <limits>
#include <memory>
#include <utility>
#include <optional>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <stdexcept>
#include <thread>
#include <vector>

namespace JPH {
using NorthStarSolvedContactFn = void (*)(ContactListener*,const Body&,const Body&,
    RVec3Arg,RVec3Arg,Vec3Arg,float,float) noexcept;
extern NorthStarSolvedContactFn gNorthStarSolvedContact;
}
namespace {
using namespace northstarcpp::module_provider;
namespace j = JPH;

// Native fallback for player bodies with no authored CharacterMotor.
constexpr float player_speed = 2.95f;
constexpr float player_sprint_speed = 4.44f;
constexpr double fixed_step = 1.0 / 120.0;
constexpr double max_frame_time = 0.1;

namespace layers {
constexpr j::ObjectLayer static_body = northstarcpp::jolt_collision::static_default;
constexpr j::ObjectLayer dynamic_body = northstarcpp::jolt_collision::dynamic_default;
}
namespace broadphase {
const j::BroadPhaseLayer static_body(0);
const j::BroadPhaseLayer dynamic_body(1);
}

class BroadPhaseLayers final : public j::BroadPhaseLayerInterface {
public:
    j::uint GetNumBroadPhaseLayers() const override { return 2; }
    j::BroadPhaseLayer GetBroadPhaseLayer(j::ObjectLayer layer) const override
    {
        return northstarcpp::jolt_collision::dynamic(layer)?broadphase::dynamic_body:broadphase::static_body;
    }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(j::BroadPhaseLayer layer) const override
    {
        return layer == broadphase::static_body ? "static" : "dynamic";
    }
#endif
};

class LayerPairs final : public j::ObjectLayerPairFilter {
    northstarcpp::jolt_collision::Registry const& registry_;
public:
    explicit LayerPairs(northstarcpp::jolt_collision::Registry const& registry)
        :registry_(registry){}
    bool ShouldCollide(j::ObjectLayer a,j::ObjectLayer b) const override {
        return registry_.pair_allowed(a,b);
    }
};

class LayerVsBroadPhase final : public j::ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(j::ObjectLayer a, j::BroadPhaseLayer b) const override
    {
        return northstarcpp::jolt_collision::dynamic(a) || b == broadphase::dynamic_body;
    }
};

// Registered once for the lifetime of this loaded DLL. All world instances must
// be destroyed by the host before it unloads this module.
struct Library {
    Library()
    {
        j::RegisterDefaultAllocator();
        if (j::Factory::sInstance)
            throw std::runtime_error("Jolt factory is already registered");
        j::Factory::sInstance = new j::Factory();
        j::RegisterTypes();
        j::gNorthStarSolvedContact=&northstarcpp::jolt_collision::Events::solved_contact;
    }

    ~Library()
    {
        j::UnregisterTypes();
        delete j::Factory::sInstance;
        j::Factory::sInstance = nullptr;
    }
};
Library& library() { static Library instance; return instance; }

float sanitized_input(float n)
{
    return std::isfinite(n) ? std::clamp(n, -1.0f, 1.0f) : 0.f;
}

struct Body {
    j::BodyID id;
    float half = 0.f;
    bool is_static = false;
    bool resident = true;
    bool alive = true;
    bool collision_enabled = true;
    std::uint32_t object_type=0;
    std::uint32_t triangle_count=0;
    std::vector<std::uint32_t> triangle_materials;
    bool character_rotation_locked=false;
    // Unmoved static body poses can be served from immutable source data.
    bool cached_static_pose_valid=false;
    NorthStarBodyPose cached_static_pose{};
};

struct World {
    explicit World(NorthStarRigidBody const* objects, uint32_t count)
        : initialization(library()),
          layer_pairs(registry),contact_events(registry),
          jobs(j::cMaxPhysicsJobs, j::cMaxPhysicsBarriers,
               std::max(1u, std::min(8u, std::thread::hardware_concurrency()))),
          temporary_allocator(8 * 1024 * 1024)
    {
        if (count && !objects)
            throw std::runtime_error("Missing rigid bodies");
        // A bounded budget prevents an accidental allocation explosion.
        if (count > 100000)
            throw std::runtime_error("Too many physics objects for Jolt world");
        // Keep spare capacity for incremental script-spawned bodies.
        auto const max_bodies = std::max(2048u, count + 4096u);
        physics.Init(max_bodies, 0, std::max(8192u, 8u * max_bodies),
            std::max(4096u, 4u * max_bodies), broad_phase, layer_vs_broadphase, layer_pairs);
        physics.SetGravity(j::Vec3(0.f, -9.81f, 0.f));
        physics.SetContactListener(&contact_events);
        auto& iface = physics.GetBodyInterface();

        // Matches Bullet's implicit infinite ground (top of the plane is at y=0).
        j::RefConst<j::Shape> ground_shape = new j::PlaneShape(
            j::Plane(j::Vec3::sAxisY(), 0.f), nullptr, 100000.f);
        j::BodyCreationSettings floor(ground_shape, j::RVec3::sZero(),
            j::Quat::sIdentity(), j::EMotionType::Static, layers::static_body);
        ground = iface.CreateAndAddBody(floor, j::EActivation::DontActivate);
        if (ground.IsInvalid())
            throw std::runtime_error("Jolt ground body creation failed");

        initial_body_count = count;
        bodies.reserve(count);
        for (uint32_t n = 0; n < count; ++n) {
            auto const& input = objects[n];
            if (!std::isfinite(input.x) || !std::isfinite(input.y) ||
                !std::isfinite(input.z) || !std::isfinite(input.size) ||
                !std::isfinite(input.mass) || input.size <= 0.f || input.mass < 0.f)
                throw std::runtime_error("Invalid rigid body parameters");

            float const half = input.size * 0.5f;
            j::RefConst<j::Shape> shape = new j::BoxShape(j::Vec3(half, half, half));
            j::BodyCreationSettings setup(shape, northstarcpp::physics::jolt_math::to_jolt_position({input.x,input.y+half,input.z}),
                j::Quat::sIdentity(),
                input.mass > 0.f ? j::EMotionType::Dynamic : j::EMotionType::Static,
                input.mass > 0.f ? layers::dynamic_body : layers::static_body);
            setup.mFriction = input.initially_controlled ? 0.f : 0.85f;
            // Static scenery can become a moving kinematic carrier without
            // destroying its broadphase identity or collision metadata.
            setup.mAllowDynamicOrKinematic = input.mass == 0.f;
            setup.mUserData=std::uint64_t(n)+1;
            if (input.mass > 0.f) {
                setup.mMotionQuality = j::EMotionQuality::LinearCast;
                setup.mOverrideMassProperties = j::EOverrideMassProperties::CalculateInertia;
                setup.mMassPropertiesOverride.mMass = input.mass;
            }
            if (input.initially_controlled) {
                setup.mAllowedDOFs = j::EAllowedDOFs::TranslationX |
                    j::EAllowedDOFs::TranslationY | j::EAllowedDOFs::TranslationZ;
            }
            j::BodyID id = iface.CreateAndAddBody(setup, input.mass > 0.f ?
                j::EActivation::Activate : j::EActivation::DontActivate);
            if (id.IsInvalid())
                throw std::runtime_error("Jolt rigid body creation failed");
            bodies.push_back({id, half, input.mass == 0.f});
            if(input.mass==0.f) {
                auto& cached=bodies.back();
                cached.cached_static_pose_valid=true;
                cached.cached_static_pose={input.x,input.y,input.z,
                    {1.f,0.f,0.f,0.f,1.f,0.f,0.f,0.f,1.f}};
            }
            if (input.initially_controlled) {
                player = id;
                controlled_index = n;
            }
        }
        physics.OptimizeBroadPhase();
    }

    ~World()
    {
        for(auto& [actor,ragdoll]:ragdolls)
            ragdoll->RemoveFromPhysicsSystem();
        ragdolls.clear();
        for(auto& entry:vehicles) {
            if(entry.second.constraint) {
                physics.RemoveStepListener(entry.second.constraint);
                physics.RemoveConstraint(entry.second.constraint);
            }
        }
        vehicles.clear();
        auto& iface = physics.GetBodyInterface();
        for (auto const& b : bodies) {
            if (!b.alive) continue;
            if (b.resident)
                iface.RemoveBody(b.id);
            iface.DestroyBody(b.id);
        }
        for(auto const& entry : terrain_bodies) {
            iface.RemoveBody(entry.second);
            iface.DestroyBody(entry.second);
        }
        terrain_bodies.clear();
        for (auto const id : static_meshes) {
            iface.RemoveBody(id);
            iface.DestroyBody(id);
        }
        if (!ground.IsInvalid()) {
            if(!terrain_ground_suspended)iface.RemoveBody(ground);
            iface.DestroyBody(ground);
        }
    }

    // CharacterMotor ownership, not a collider shape or collision-channel
    // label, makes a body upright. Clearing angular velocity before Update
    // alone cannot prevent the contact solver from tipping it during Update.
    // Keep the current shape/mass and translation freedoms; never move the
    // body or reset its linear velocity as part of this preparation.
    void prepare_character_body(std::uint32_t index) {
        auto& entry=bodies[index];
        if(entry.character_rotation_locked)return;
        j::BodyLockWrite locked(physics.GetBodyLockInterface(),entry.id);
        if(!locked.Succeeded())
            throw std::runtime_error("Cannot lock Jolt CharacterMotor body");
        auto& body=locked.GetBody();
        if(!body.IsDynamic())return;
        auto* motion=body.GetMotionProperties();
        auto const translation=j::EAllowedDOFs::TranslationX |
            j::EAllowedDOFs::TranslationY | j::EAllowedDOFs::TranslationZ;
        auto const allowed=static_cast<j::EAllowedDOFs>(
            static_cast<unsigned>(motion->GetAllowedDOFs()) &
            static_cast<unsigned>(translation));
        if(static_cast<unsigned>(allowed)==0)
            throw std::runtime_error("Jolt CharacterMotor requires translation");
        if(motion->GetAllowedDOFs()!=allowed) {
            auto const inverse_mass=motion->GetInverseMass();
            if(!std::isfinite(inverse_mass) || inverse_mass<=0.f)
                throw std::runtime_error("Invalid Jolt CharacterMotor body mass");
            auto properties=body.GetShape()->GetMassProperties();
            properties.ScaleToMass(1.f/inverse_mass);
            motion->SetMassProperties(allowed,properties);
        }
        motion->SetAngularVelocity(j::Vec3::sZero());
        entry.character_rotation_locked=true;
    }

    void possess_body(std::uint32_t index) {
        if(endorphin_suspended)
            throw std::invalid_argument("Cannot switch Pawn during ragdoll");
        if(index!=UINT32_MAX &&
           (index>=bodies.size() || !bodies[index].alive ||
            !bodies[index].resident || bodies[index].is_static ||
            vehicles.count(index)))
            throw std::invalid_argument("Invalid Jolt Pawn possession target");
        if(index!=UINT32_MAX)prepare_character_body(index);
        auto& iface=physics.GetBodyInterface();
        if(!player.IsInvalid()) {
            auto const velocity=iface.GetLinearVelocity(player);
            iface.SetLinearVelocity(player,j::Vec3(0.f,velocity.GetY(),0.f));
            iface.SetGravityFactor(player,1.f);
        }
        player=index==UINT32_MAX?j::BodyID():bodies[index].id;
        controlled_index=index;
        sprinting=false;
        root_motion_x=root_motion_z=root_motion_duration=0.f;
        root_motion_motor_active=false;
        direction_change.reset();
        if(!player.IsInvalid()) {
            auto const cfg=motors.find(index);
            iface.SetGravityFactor(player,cfg==motors.end()?1.f:
                                   cfg->second.gravity_scale);
            iface.SetAngularVelocity(player,j::Vec3::sZero());
        }
    }
    void configure_motor(std::uint32_t index,
                         NorthStarPhysicsCharacterMotor const& cfg) {
        if(index>=bodies.size() || !bodies[index].alive ||
           bodies[index].is_static ||
           !std::isfinite(cfg.walk_speed) || cfg.walk_speed<=0.f ||
           cfg.walk_speed>200.f || !std::isfinite(cfg.run_speed) ||
           cfg.run_speed<cfg.walk_speed || cfg.run_speed>200.f ||
           !std::isfinite(cfg.jump_speed) || cfg.jump_speed<0.f ||
           cfg.jump_speed>100.f || !std::isfinite(cfg.acceleration) ||
           cfg.acceleration<0.f || cfg.acceleration>10000.f ||
           !std::isfinite(cfg.air_control) || cfg.air_control<0.f ||
           cfg.air_control>1.f || !std::isfinite(cfg.gravity_scale) ||
           cfg.gravity_scale<0.f || cfg.gravity_scale>20.f)
            throw std::invalid_argument("Invalid Jolt CharacterMotor parameters");
        prepare_character_body(index);
        motors[index]=cfg;
        if(index!=controlled_index || !endorphin_suspended)
            physics.GetBodyInterface().SetGravityFactor(bodies[index].id,cfg.gravity_scale);
    }
    struct AiIntent {float x=0.f,z=0.f,speed=0.f;};
    void set_ai_intent(std::uint32_t index,float x,float z,float speed) {
        if(index>=bodies.size() || !bodies[index].alive ||
           !bodies[index].resident || bodies[index].is_static ||
           index==controlled_index || vehicles.count(index) ||
           !std::isfinite(x)||!std::isfinite(z)||!std::isfinite(speed) ||
           speed<0.f||speed>12.f||std::hypot(x,z)>1.001f)
            throw std::invalid_argument("Invalid Jolt AI movement request");
        prepare_character_body(index);
        ai_motor_intents[index]={x,z,speed};
        physics.GetBodyInterface().ActivateBody(bodies[index].id);
    }
    void clear_ai_intent(std::uint32_t index) {
        if(index>=bodies.size() || !bodies[index].alive)
            throw std::invalid_argument("Invalid Jolt AI stop target");
        ai_motor_intents.erase(index);
        if(bodies[index].resident && !bodies[index].is_static) {
            auto& iface=physics.GetBodyInterface();
            auto const previous=iface.GetLinearVelocity(bodies[index].id);
            iface.SetLinearVelocity(bodies[index].id,j::Vec3(0.f,previous.GetY(),0.f));
        }
    }
    void set_sprinting(bool enabled) noexcept {sprinting=enabled;}
    // A displacement request becomes desired motor velocity, not a SetPosition
    // teleport. Collision clipping is performed by PhysicsSystem::Update.
    void queue_root_motion(std::uint32_t index,
        float dx,float dy,float dz,float duration) {
        if(endorphin_suspended ||index!=controlled_index ||player.IsInvalid()||
           !std::isfinite(dx)||!std::isfinite(dy)||!std::isfinite(dz)||
           !std::isfinite(duration)||duration<=0.f||duration>.25f||
           std::abs(dy)>.00001f || // No unswept vertical root movement.
           std::hypot(dx,dz)>duration*12.f||
           std::hypot(root_motion_x+dx,root_motion_z+dz)>.6f||
           root_motion_duration+duration>.25f)
            throw std::invalid_argument("Invalid physics-authoritative root motion");
        root_motion_x+=dx;
        root_motion_z+=dz;
        root_motion_duration+=duration;
    }

    // The velocity-controlled Pawn must not continuously drive itself into
    // immovable level geometry: contact Baumgarte alone has a persistent
    // penetration offset proportional to speed * dt.
    // This cast is ONLY an input-motor guard against static solid bodies.
    // Dynamic bodies and moving kinematic carriers keep Jolt impulses.
    j::Vec3 limit_static_motor_velocity(j::Vec3 commanded) {
        if(player.IsInvalid() || controlled_index>=bodies.size())
            return commanded;
        const float vx=commanded.GetX(),vz=commanded.GetZ();
        if(!std::isfinite(vx) || !std::isfinite(vz) ||
           std::hypot(vx,vz)<1.e-4f)return commanded;
        const auto& controlled=bodies[controlled_index];
        if(!controlled.alive || !controlled.resident || controlled.is_static)
            return commanded;
        auto& iface=physics.GetBodyInterface();
        // The box is centred at y + half. Use slightly shrunken spherical
        // clearance, avoiding a zero-fraction cast against the ground plane.
        const float radius=std::clamp(controlled.half-.015f,.015f,1.95f);
        j::SphereShape shape(radius);
        const auto center=iface.GetPosition(player);
        // Probe above the ground contact patch to avoid cancelling legitimate
        // horizontal movement due to a zero-distance floor hit.
        const j::RVec3 position(
            center.GetX(),center.GetY()+std::max(.1f,controlled.half*.30f),
            center.GetZ());
        const j::Vec3 displacement{
            vx*static_cast<float>(fixed_step),0.f,
            vz*static_cast<float>(fixed_step)};
        j::RShapeCast cast(&shape,j::Vec3::sReplicate(1.f),
            j::RMat44::sTranslation(position),displacement);
        j::ShapeCastSettings settings;
        settings.mBackFaceModeTriangles=j::EBackFaceMode::CollideWithBackFaces;
        settings.mBackFaceModeConvex=j::EBackFaceMode::CollideWithBackFaces;
        struct StaticBlocking final : j::ObjectLayerFilter {
            northstarcpp::jolt_collision::Registry const& registry;
            j::ObjectLayer player_layer;
            StaticBlocking(northstarcpp::jolt_collision::Registry const& r,
                           j::ObjectLayer p):registry(r),player_layer(p){}
            bool ShouldCollide(j::ObjectLayer other) const override {
                return !northstarcpp::jolt_collision::dynamic(other) &&
                    registry.pair_allowed(player_layer,other) &&
                    !registry.pair_overlap(player_layer,other);
            }
        } solid(registry,iface.GetObjectLayer(player));
        j::IgnoreSingleBodyFilter ignore(player);
        j::ClosestHitCollisionCollector<j::CastShapeCollector> collector;
        physics.GetNarrowPhaseQuery().CastShape(cast,settings,position,
            collector,{},solid,ignore);
        if(!collector.HadHit())return commanded;
        const float portion=std::clamp(collector.mHit.mFraction-.001f,0.f,1.f);
        // No position teleport: linear velocity is reduced before Jolt's
        // authoritative fixed-step integration.
        return {vx*portion,commanded.GetY(),vz*portion};
    }

    void step(float delta, float input_x, float input_z)
    {
        if (!std::isfinite(delta) || delta <= 0.f)
            return;
        // Physical ragdoll and seated actors have no Player motor state.
        // The next controlled movement must not inherit a pending turn.
        if(endorphin_suspended ||occupant_attached(controlled_index))
            direction_change.reset();

        float x = endorphin_suspended?0.f:sanitized_input(input_x);
        float z = endorphin_suspended?0.f:sanitized_input(input_z);
        auto const cfg=motors.find(controlled_index);
        float const desired_speed=(cfg==motors.end()?
            (sprinting?player_sprint_speed:player_speed):
            sprinting?cfg->second.run_speed:cfg->second.walk_speed) /
            std::max(1.f,std::hypot(x,z));
        auto const admitted=std::min(static_cast<double>(delta),max_frame_time);
        elapsed += admitted;
        moving_support_dt+=static_cast<float>(admitted);
        auto& iface = physics.GetBodyInterface();
        auto const steps=static_cast<int>(std::floor((elapsed+1.e-9)/fixed_step));
        float const physics_dt=float(steps*fixed_step);
        // The body has not moved yet: this is precisely the timestep during
        // which Jolt will integrate its Kinematic linear velocity.
        if(steps>0) {
            for(auto const index:kinematic_platforms) {
                if(index>=bodies.size()||!bodies[index].alive||
                   !bodies[index].resident)continue;
                auto const& body=bodies[index];
                auto const target=pending_platform_moves.find(index);
                if(target!=pending_platform_moves.end())
                    iface.MoveKinematic(body.id,target->second,
                        j::Quat::sIdentity(),physics_dt);
                else
                    iface.SetLinearAndAngularVelocity(body.id,
                        j::Vec3::sZero(),j::Vec3::sZero());
            }
        }
        // Jolt receives authored static moves before this fixed physics step.
        // Find the support directly under the possessed body; do not carry
        // airborne players or actors walking on world terrain.
        float support_vx=0.f,support_vz=0.f;
        bool on_kinematic_support=false;
        // A moving Jolt city is the Pawn's authoritative movement base,
        // never a separate target followed via camera smoothing.
        std::optional<std::uint32_t> current_city_base;
        // City passengers ride the dynamic mass-bearing Jolt compound deck,
        // not its independently rendered visual tiles. The character motor
        // must preserve the carrier's velocity rather than braking it to zero.
        if(steps>0 && !endorphin_suspended && !occupant_attached(controlled_index) &&
           !player.IsInvalid() && physics_dt>1.e-5f &&
           iface.GetLinearVelocity(player).GetY()<1.f) {
            auto const pos=iface.GetPosition(player);
            auto const half=(controlled_index<bodies.size())?
                bodies[controlled_index].half:.75f;
            const float feet=float(pos.GetY())-half;
            for(auto const& [index,vehicle]:vehicles) {
                if(vehicle.deck_half_width<=0.f||index>=bodies.size())continue;
                auto const center=iface.GetPosition(bodies[index].id);
                const float deck_y=float(center.GetY())-
                    bodies[index].half+vehicle.deck_top;
                if(std::abs(feet-deck_y)>.32f ||
                   std::abs(float(pos.GetX()-center.GetX()))>
                     vehicle.deck_half_width+half ||
                   std::abs(float(pos.GetZ()-center.GetZ()))>
                     vehicle.deck_half_length+half)continue;
                auto const v=iface.GetLinearVelocity(bodies[index].id);
                support_vx=v.GetX();support_vz=v.GetZ();
                on_kinematic_support=true;
                current_city_base=index;
                break;
            }
        }
        // A single missed Jolt contact cannot turn base velocity off for
        // one frame and double it on the next frame's reacquisition.
        // Retain only the SAME CityRoot while the Pawn remains on its deck.
        if(!endorphin_suspended && !occupant_attached(controlled_index) &&
           !on_kinematic_support && player_city_base &&
           player_city_grace_seconds>0.f && steps>0 &&
           !player.IsInvalid() &&
           iface.GetLinearVelocity(player).GetY()<1.f) {
            auto const ci=*player_city_base;
            auto const v=vehicles.find(ci);
            if(v!=vehicles.end() && ci<bodies.size() &&
               bodies[ci].alive && bodies[ci].resident &&
               v->second.deck_half_width>0.f) {
                auto const p=iface.GetPosition(player);
                auto const body=iface.GetPosition(bodies[ci].id);
                float const half=controlled_index<bodies.size()?
                    bodies[controlled_index].half:.75f;
                float const foot=float(p.GetY())-half;
                float const deck=float(body.GetY())-
                    bodies[ci].half+v->second.deck_top;
                if(std::abs(foot-deck)<.70f &&
                   std::abs(float(p.GetX()-body.GetX()))<
                     v->second.deck_half_width+half &&
                   std::abs(float(p.GetZ()-body.GetZ()))<
                     v->second.deck_half_length+half) {
                    auto const velocity=iface.GetLinearVelocity(bodies[ci].id);
                    support_vx=velocity.GetX();
                    support_vz=velocity.GetZ();
                    current_city_base=ci;
                    on_kinematic_support=true;
                }
            }
        }
        if(current_city_base) {
            player_city_base=current_city_base;
            player_city_grace_seconds=.15f;
        } else if(player_city_grace_seconds>0.f) {
            player_city_grace_seconds=std::max(
                0.f,player_city_grace_seconds-physics_dt);
            if(player_city_grace_seconds<=0.f)player_city_base.reset();
        }
        if(on_kinematic_support && !player.IsInvalid() &&
           std::hypot(support_vx,support_vz)>.001f)
            iface.ActivateBody(player);
        if(steps>0 && !endorphin_suspended && !occupant_attached(controlled_index) &&
           !on_kinematic_support && !player.IsInvalid() &&
           !kinematic_platforms.empty() &&
           physics_dt>1.e-5f &&
           iface.GetLinearVelocity(player).GetY()<1.f) {
            auto const p=iface.GetPosition(player);
            float const player_half=(controlled_index<bodies.size())
                ? bodies[controlled_index].half:.75f;
            float const foot=static_cast<float>(p.GetY())-player_half;
            float best=std::numeric_limits<float>::max();
            for(auto const index:kinematic_platforms) {
                if(index>=bodies.size())continue;
                auto const& body=bodies[index];
                if(!body.alive || !body.resident || !body.is_static ||
                   !body.collision_enabled)continue;
                auto const o=iface.GetPosition(body.id);
                float const top=static_cast<float>(o.GetY())+body.half;
                if(std::abs(foot-top)>.21f)continue;
                float const dx=static_cast<float>(p.GetX()-o.GetX());
                float const dz=static_cast<float>(p.GetZ()-o.GetZ());
                // Include swept motion to retain support at tile seams.
                auto const moved=moved_static_deltas.find(index);
                float const sx=moved==moved_static_deltas.end()?0.f:moved->second[0];
                float const sz=moved==moved_static_deltas.end()?0.f:moved->second[1];
                if(std::abs(dx)>body.half+player_half+std::abs(sx)+.04f ||
                   std::abs(dz)>body.half+player_half+std::abs(sz)+.04f)
                    continue;
                auto const score=dx*dx+dz*dz;
                if(score>=best)continue;
                best=score;
                on_kinematic_support=true;
                support_vx=sx/physics_dt;
                support_vz=sz/physics_dt;
            }
            // Guard against accidental transport from high-speed teleports.
            if(std::hypot(support_vx,support_vz)>45.f)
                support_vx=support_vz=0.f;
            if(on_kinematic_support &&
               std::hypot(support_vx,support_vz)>1.e-4f)
                iface.ActivateBody(player);
        }
        float remaining_root_seconds=root_motion_duration;
        float remaining_root_x=root_motion_x,remaining_root_z=root_motion_z;
        bool stepped=false;
        while (elapsed + 1.0e-9 >= fixed_step) {
            stepped=true;
            float root_vx=0.f,root_vz=0.f;
            if(remaining_root_seconds>1.e-7f) {
                // A single render frame may advance multiple fixed steps.
                // Consume each submitted animation displacement exactly
                // once, not once *per* physics substep.
                auto const consumed=std::min(remaining_root_seconds,
                    static_cast<float>(fixed_step));
                auto const fraction=consumed/remaining_root_seconds;
                auto const step_x=remaining_root_x*fraction;
                auto const step_z=remaining_root_z*fraction;
                root_vx=step_x/static_cast<float>(fixed_step);
                root_vz=step_z/static_cast<float>(fixed_step);
                remaining_root_x-=step_x;
                remaining_root_z-=step_z;
                remaining_root_seconds-=consumed;
            }
            if (!player.IsInvalid() &&!endorphin_suspended) {
                if (!occupant_attached(controlled_index) &&
                    (x != 0.f || z != 0.f || root_vx!=0.f || root_vz!=0.f))
                    iface.ActivateBody(player);
                if (!occupant_attached(controlled_index) &&
                    physics.GetBodyInterface().IsActive(player)) {
                    float vertical = iface.GetLinearVelocity(player).GetY();
                    auto velocity=iface.GetLinearVelocity(player);
                    // An airborne pawn must retain its launch/platform
                    // velocity when there is no steering input. Do not erase
                    // inertia the first frame after leaving a moving deck.
                    bool const airborne=std::abs(vertical)>.65f;
                    // The animation may still send old-direction root
                    // displacement after a reverse key press. Do not let
                    // that stale translation defeat grounded braking.
                    if(!airborne && std::hypot(x,z)>.12f &&
                       std::hypot(root_vx,root_vz)>.01f &&
                       (x*root_vx+z*root_vz)<
                           .42f*std::hypot(x,z)*std::hypot(root_vx,root_vz))
                        root_vx=root_vz=0.f;
                    // Root motion is a sampled displacement command, not an
                    // acceleration target. Braking the root-driven motor once
                    // after consumption prevents extra substeps from replaying
                    // a displacement via residual linear velocity.
                    bool const root_active=std::abs(root_vx)+std::abs(root_vz)>1.e-6f;
                    bool const root_stopping=!root_active && root_motion_motor_active &&
                        std::abs(x)+std::abs(z)<1.e-6f && !airborne;
                    float const accel=(root_active || root_stopping)?1.f:
                        cfg==motors.end()?
                        (airborne?(std::abs(x)+std::abs(z)>.001f?.07f:0.f):1.f):
                        std::clamp(cfg->second.acceleration*float(fixed_step)*
                            (std::abs(vertical)>.65f?cfg->second.air_control:1.f),
                            0.f,1.f);
                    // Grounded: subtract the previous carrier contribution
                    // before applying this step's support velocity. Airborne:
                    // retain actual world inertia, including takeoff speed.
                    auto const previous_vx=on_kinematic_support?last_support_vx:0.f;
                    auto const previous_vz=on_kinematic_support?last_support_vz:0.f;
                    auto const relative_x=velocity.GetX()-previous_vx;
                    auto const relative_z=velocity.GetZ()-previous_vz;
                    // Brake velocity RELATIVE to the carrier (moving
                    // trains/cities retain their correct world motion).
                    // The neutral-input traction path must not carry the
                    // last animation step's velocity past its duration.
                    auto const turn=direction_change.update(
                        relative_x,relative_z,x*desired_speed,z*desired_speed,
                        static_cast<float>(fixed_step),!airborne,
                        root_active || root_stopping);
                    if(turn.stopped &&
                       std::getenv("NORTHSTARCPP_QA_DIRECTION_STOP")) {
                        std::fprintf(stderr,
                            "[QA] [engine.player.direction] phase=stopped"
                            " tick=%llu request=(%.3f,%.3f)"
                            " relative=(%.4f,%.4f)"
                            " support=(%.3f,%.3f) plant=adaptive\n",
                            static_cast<unsigned long long>(completed_ticks),
                            x*desired_speed,z*desired_speed,
                            turn.velocity_x,turn.velocity_z,support_vx,support_vz);
                    }
                    float command_x=turn.braking?turn.velocity_x:
                        relative_x+(x*desired_speed+root_vx-relative_x)*accel;
                    float command_z=turn.braking?turn.velocity_z:
                        relative_z+(z*desired_speed+root_vz-relative_z)*accel;
                    // Bound ground acceleration, not just a blend factor:
                    // default accel=1 must not snap from rest to running
                    // velocity in a single 120 Hz physics tick.
                    if(!turn.braking && !root_active && !root_stopping && !airborne) {
                        float const acceleration_limit=cfg==motors.end()?
                            8.5f:std::clamp(cfg->second.acceleration*.75f,
                                              5.f,11.f);
                        float const max_delta=acceleration_limit*
                            static_cast<float>(fixed_step);
                        float const dx=command_x-relative_x;
                        float const dz=command_z-relative_z;
                        float const length=std::hypot(dx,dz);
                        if(length>max_delta && length>1.e-6f) {
                            float const scale=max_delta/length;
                            command_x=relative_x+dx*scale;
                            command_z=relative_z+dz*scale;
                        }
                    }
                    iface.SetLinearVelocity(player,limit_static_motor_velocity(j::Vec3(
                         support_vx+command_x,vertical,support_vz+command_z)));
                    root_motion_motor_active=root_active&&!turn.braking;
                }
            }
            // Every AI Pawn owns an independent velocity command. Jolt
            // integrates these dynamic bodies in the SAME collision step.
            // Collision constraints, gravity and contact forces remain active.
            for(auto const& [ai_index,intent]:ai_motor_intents) {
                if(ai_index>=bodies.size() || ai_index==controlled_index ||
                   occupant_attached(ai_index) ||
                   !bodies[ai_index].alive || !bodies[ai_index].resident ||
                   bodies[ai_index].is_static)continue;
                auto const id=bodies[ai_index].id;
                iface.ActivateBody(id);
                auto const velocity=iface.GetLinearVelocity(id);
                auto const cfg=motors.find(ai_index);
                const float acceleration=cfg==motors.end()?14.f:cfg->second.acceleration;
                const float alpha=std::clamp(
                    acceleration*float(fixed_step),0.f,1.f);
                iface.SetLinearVelocity(id,j::Vec3(
                    velocity.GetX()+(intent.x*intent.speed-velocity.GetX())*alpha,
                    velocity.GetY(),
                    velocity.GetZ()+(intent.z*intent.speed-velocity.GetZ())*alpha));
                iface.SetAngularVelocity(id,j::Vec3::sZero());
            }
            // An attached Pawn is expressed in the moving city's frame.
            // Record both transforms BEFORE the SAME physics substep:
            // after integration, correct only tiny solver slip in X/Z.
            // This removes one-frame chasing while preserving gravity and
            // physical player/deck collision in Y.
            bool const lock_local_frame=!endorphin_suspended &&!occupant_attached(controlled_index) &&
                current_city_base.has_value() &&
                !player.IsInvalid() &&
                std::abs(x)+std::abs(z)+std::abs(root_vx)+
                std::abs(root_vz)<.0001f &&
                std::abs(iface.GetLinearVelocity(player).GetY())<.65f;
            j::RVec3 city_before{},pawn_before{};
            if(lock_local_frame) {
                city_before=iface.GetPosition(
                    bodies[*current_city_base].id);
                pawn_before=iface.GetPosition(player);
            }
            // Apply project-native massive tracked city suspension and drive
            // forces at each fixed physics step, not once per render frame.
            advance_city_vehicles(static_cast<float>(fixed_step));
            prepare_vehicle_frame_samples();
            // Targets are frame commands, not an unlimited energy source.
            for(auto it=ragdoll_motor_ttl.begin();it!=ragdoll_motor_ttl.end();) {
                it->second-=static_cast<float>(fixed_step);
                if(it->second>0.f){++it;continue;}
                auto rag=ragdolls.find(it->first);
                if(rag!=ragdolls.end())
                    for(size_t n=0;n<rag->second->GetConstraintCount();++n){
                        auto* c=rag->second->GetConstraint(static_cast<int>(n));
                        if(c->GetSubType()!=j::EConstraintSubType::SwingTwist)continue;
                        auto* joint=static_cast<j::SwingTwistConstraint*>(c);
                        joint->SetSwingMotorState(j::EMotorState::Off);
                        joint->SetTwistMotorState(j::EMotorState::Off);
                    }
                it=ragdoll_motor_ttl.erase(it);
            }
            // Previous solved contacts are still valid here. Clear only
            // after the controller has consumed them.
            if(fixed_callback)fixed_callback(fixed_callback_context,float(fixed_step));
            contact_events.begin_solved_tick(static_cast<float>(fixed_step));
            auto error = physics.Update(static_cast<float>(fixed_step), 1,
                &temporary_allocator, &jobs);
            if(error==j::EPhysicsUpdateError::None && lock_local_frame) {
                auto const city_after=iface.GetPosition(
                    bodies[*current_city_base].id);
                auto const pawn_after=iface.GetPosition(player);
                double const target_x=pawn_before.GetX()+
                    city_after.GetX()-city_before.GetX();
                double const target_z=pawn_before.GetZ()+
                    city_after.GetZ()-city_before.GetZ();
                double const dx=target_x-pawn_after.GetX();
                double const dz=target_z-pawn_after.GetZ();
                double const error_sq=dx*dx+dz*dz;
                // Never reel a knocked-back or teleported person back onto
                // the deck. The supported player is stable to sub-centimetres.
                if(error_sq>1.e-8 && error_sq<.09) {
                    iface.SetPosition(player,j::RVec3(
                        target_x,pawn_after.GetY(),target_z),
                        j::EActivation::Activate);
                }
            }
            if(error==j::EPhysicsUpdateError::None) {
                sync_mounted_occupants();
                capture_vehicle_frame_samples();
            }
            if (error != j::EPhysicsUpdateError::None)
                throw std::runtime_error("Jolt Physics Update reported an error");
            elapsed -= fixed_step;
            ++completed_ticks;
        }
        if(stepped) {
            root_motion_x=root_motion_z=root_motion_duration=0.f;
            last_support_vx=on_kinematic_support?support_vx:0.f;
            last_support_vz=on_kinematic_support?support_vz:0.f;
            moved_static_deltas.clear();
            pending_platform_moves.clear();
            moving_support_dt=0.f;
        }
    }

    bool grounded() const
    {
        if (player.IsInvalid()) return false;
        auto const& iface = physics.GetBodyInterface();
        auto velocity = iface.GetLinearVelocity(player);
        if (std::abs(velocity.GetY()) > 0.65f) return false;
        auto p = iface.GetPosition(player);
        float half = 0.75f;
        for (auto const& body : bodies)
            if (body.id == player) { half = body.half; break; }
        float const bottom = static_cast<float>(p.GetY()) - half;
        if (std::abs(bottom) < 0.13f) return true;
        // Jolt's moving compound deck is a valid ground contact even
        // though its CityRoot mass makes it a DYNAMIC body. Without this,
        // boarding works but jumping from a moving city is impossible.
        for(auto const& [index,vehicle]:vehicles) {
            if(vehicle.deck_half_width<=0.f||index>=bodies.size())continue;
            auto const& city=bodies[index];
            if(!city.alive || !city.resident)continue;
            auto const center=iface.GetPosition(city.id);
            float const deck_y=static_cast<float>(center.GetY())-
                city.half+vehicle.deck_top;
            if(std::abs(bottom-deck_y)>.22f)continue;
            if(std::abs(static_cast<float>(p.GetX()-center.GetX()))>
                vehicle.deck_half_width+half ||
               std::abs(static_cast<float>(p.GetZ()-center.GetZ()))>
                vehicle.deck_half_length+half)continue;
            return true;
        }
        for (auto const& body : bodies) {
            if (!body.resident || body.id == player || !body.is_static) continue;
            if (std::abs(bottom -
                (static_cast<float>(iface.GetPosition(body.id).GetY()) + body.half)) > 0.13f)
                continue;
            auto o = iface.GetPosition(body.id);
            if (std::abs(static_cast<float>(p.GetX() - o.GetX())) < half + body.half - 0.05f &&
                std::abs(static_cast<float>(p.GetZ() - o.GetZ())) < half + body.half - 0.05f)
                return true;
        }
        return false;
    }

    void jump()
    {
        if (endorphin_suspended ||!grounded()) return;
        // Explicit jump detaches from the moving base; world-space takeoff
        // velocity is retained by the existing Jolt motor.
        player_city_base.reset();
        player_city_grace_seconds=0.f;
        auto& iface = physics.GetBodyInterface();
        auto v = iface.GetLinearVelocity(player);
        iface.ActivateBody(player);
        auto const cfg=motors.find(controlled_index);
        float const jump=cfg==motors.end()?5.35f:cfg->second.jump_speed;
        iface.SetLinearVelocity(player,j::Vec3(v.GetX(),jump,v.GetZ()));
    }

    void apply_impulse(uint32_t index, float x, float y, float z)
    {
        if(index>=bodies.size() || bodies[index].is_static ||
           bodies[index].id == player ||
           !std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z) ||
           std::hypot(x,y,z)>100.f)
            throw std::invalid_argument("Invalid Jolt dynamic-body impulse");
        physics.GetBodyInterface().AddImpulse(bodies[index].id,j::Vec3(x,y,z));
    }

    void move_static(uint32_t index, float x, float y, float z)
    {
        if (index >= bodies.size() || !bodies[index].alive ||
            !bodies[index].is_static ||
            !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
            throw std::runtime_error("Invalid Jolt static relocation");
        auto& iface = physics.GetBodyInterface();
        auto const& body = bodies[index];
        j::RVec3 const target(x, y+body.half, z);
        // The existing physics pose is authoritative until the next fixed step.
        auto const old=iface.GetPosition(body.id);
        float const dx=x-static_cast<float>(old.GetX());
        float const dy=y+body.half-static_cast<float>(old.GetY());
        float const dz=z-static_cast<float>(old.GetZ());
        float const horizontal=std::hypot(dx,dz);
        if(horizontal<1.e-6f && std::abs(dy)<1.e-6f) {
            pending_platform_moves.erase(index);
            moved_static_deltas.erase(index);
            return;
        }
        // Once relocated or turned into a kinematic carrier, always read its
        // authoritative pose from Jolt (including rotation) from now on.
        bodies[index].cached_static_pose_valid=false;
        const bool driven=body.resident && body.collision_enabled &&
            horizontal<=6.f && std::abs(dy)<.12f;
        if(driven) {
            if(!kinematic_platforms.count(index)) {
                // A true kinematic is simulated by Jolt with world velocity,
                // so *all* grounded dynamic items receive friction/impulses.
                iface.SetMotionType(body.id,j::EMotionType::Kinematic,
                    j::EActivation::Activate);
                // Preserve per-project Collision Channels and Response Matrix.
                // Only change the broadphase dynamic/kinematic bit.
                auto const old_layer=iface.GetObjectLayer(body.id);
                auto const profile=registry.get(old_layer);
                iface.SetObjectLayer(body.id,registry.assign(true,
                    profile.type,profile.responses.data(),16));
                iface.SetFriction(body.id,.95f);
                kinematic_platforms.insert(index);
            }
            pending_platform_moves.insert_or_assign(index,target);
            // Overwrite, don't accumulate: repeated authoring writes before
            // a physics step describe one final target, not stacked motion.
            moved_static_deltas[index]={dx,dz};
            return;
        }
        // True teleport (world streaming / editor reposition / noncolliding
        // visual) never transfers momentum to passengers.
        pending_platform_moves.erase(index);
        moved_static_deltas.erase(index);
        if(kinematic_platforms.count(index))
            iface.SetLinearAndAngularVelocity(body.id,
                j::Vec3::sZero(),j::Vec3::sZero());
        iface.SetPosition(body.id,target,j::EActivation::DontActivate);
    }

    // Initial rotation of a freely simulated pickup. Update the actual
    // Jolt body quaternion: the renderer reads this authoritative pose.
    void rotate_dynamic_body(uint32_t index,float x,float y,float z)
    {
        if(index>=bodies.size() || !bodies[index].alive ||
           bodies[index].is_static)
            throw std::invalid_argument("Dynamic Jolt body required for rotation");
        for(float angle:{x,y,z})
            if(!std::isfinite(angle) || std::abs(angle)>360000.f)
                throw std::invalid_argument("Invalid dynamic Jolt body rotation");
        constexpr float radians=0.01745329251994329577f;
        auto const q =
            j::Quat::sRotation(j::Vec3::sAxisZ(),z*radians) *
            j::Quat::sRotation(j::Vec3::sAxisY(),y*radians) *
            j::Quat::sRotation(j::Vec3::sAxisX(),x*radians);
        auto& iface=physics.GetBodyInterface();
        iface.SetRotation(bodies[index].id,q,j::EActivation::Activate);
        iface.SetAngularVelocity(bodies[index].id,j::Vec3::sZero());
    }

    uint32_t add_runtime_body(NorthStarRigidBody const& input)
    {
        if (bodies.size() >= 16384u || input.initially_controlled ||
            !std::isfinite(input.x) || !std::isfinite(input.y) ||
            !std::isfinite(input.z) || !std::isfinite(input.size) ||
            !std::isfinite(input.mass) || input.size <= 0.f ||
            input.size > 1000.f || input.mass < 0.f || input.mass > 1000000.f)
            throw std::invalid_argument("Invalid Jolt runtime body");
        auto const half = input.size * 0.5f;
        j::RefConst<j::Shape> shape = new j::BoxShape(j::Vec3(half, half, half));
        j::BodyCreationSettings setup(shape,
            j::RVec3(input.x, input.y + half, input.z), j::Quat::sIdentity(),
            input.mass > 0.f ? j::EMotionType::Dynamic : j::EMotionType::Static,
            input.mass > 0.f ? layers::dynamic_body : layers::static_body);
        setup.mFriction = 0.85f;
        setup.mAllowDynamicOrKinematic = input.mass == 0.f;
        setup.mUserData=std::uint64_t(bodies.size())+1;
        if (input.mass > 0.f) {
            setup.mMotionQuality = j::EMotionQuality::LinearCast;
            setup.mOverrideMassProperties = j::EOverrideMassProperties::CalculateInertia;
            setup.mMassPropertiesOverride.mMass = input.mass;
        }
        auto& iface = physics.GetBodyInterface();
        auto const id = iface.CreateAndAddBody(setup,
            input.mass > 0.f ? j::EActivation::Activate : j::EActivation::DontActivate);
        if (id.IsInvalid())
            throw std::runtime_error("Jolt runtime body allocation failed");
        try {
            bodies.push_back({id, half, input.mass == 0.f});
            if(input.mass==0.f) {
                auto& cached=bodies.back();
                cached.cached_static_pose_valid=true;
                cached.cached_static_pose={input.x,input.y,input.z,
                    {1.f,0.f,0.f,0.f,1.f,0.f,0.f,0.f,1.f}};
            }
        } catch (...) {
            iface.RemoveBody(id);
            iface.DestroyBody(id);
            throw;
        }
        return static_cast<uint32_t>(bodies.size() - 1);
    }

    void configure_body_material(uint32_t index,float friction,float restitution) {
        if(index>=bodies.size() || !bodies[index].alive ||
           bodies[index].is_static || !std::isfinite(friction) ||
           !std::isfinite(restitution) || friction<0.f || friction>1.f ||
           restitution<0.f || restitution>1.f)
            throw std::invalid_argument("Invalid Jolt body material");
        auto& iface=physics.GetBodyInterface();
        iface.SetFriction(bodies[index].id,friction);
        iface.SetRestitution(bodies[index].id,restitution);
        iface.ActivateBody(bodies[index].id);
    }

    void remove_runtime_body(uint32_t index)
    {
        if (index < initial_body_count || index >= bodies.size() ||
            !bodies[index].alive)
            throw std::invalid_argument("Stale or authored Jolt body index");
        if(mounted_occupants.count(index))
            throw std::runtime_error("Cannot destroy a seated Pawn");
        auto& entry = bodies[index];
        auto& iface = physics.GetBodyInterface();
        if (entry.resident) iface.RemoveBody(entry.id);
        iface.DestroyBody(entry.id);
        entry.id = j::BodyID();
        entry.resident = false;
        entry.alive = false;
    }

    void configure_collider(uint32_t index,NorthStarPhysicsCollider const& spec)
    {
        if(index>=bodies.size() || !bodies[index].alive ||
           spec.enabled>1u || spec.shape>2u)
            throw std::invalid_argument("Invalid Jolt collider target");
        for(float f:{spec.width,spec.height,spec.depth})
            if(!std::isfinite(f)||f<.01f||f>10000.f)
                throw std::invalid_argument("Invalid Jolt collider dimensions");
        for(float f:{spec.offset_x,spec.offset_y,spec.offset_z})
            if(!std::isfinite(f)||std::abs(f)>10000.f)
                throw std::invalid_argument("Invalid Jolt collider offset");
        if(spec.shape==2u && spec.height<spec.width)
            throw std::invalid_argument("Capsule total height is less than diameter");
        auto& body=bodies[index];
        auto& iface=physics.GetBodyInterface();
        if(body.resident) {
            iface.RemoveBody(body.id);
            body.resident=false;
        }
        j::RefConst<j::Shape> shape;
        if(spec.shape==1u || (spec.shape==2u && spec.height==spec.width))
            shape=new j::SphereShape(spec.width*.5f);
        else if(spec.shape==2u)
            shape=new j::CapsuleShape((spec.height-spec.width)*.5f,spec.width*.5f);
        else
            shape=new j::BoxShape(j::Vec3(spec.width*.5f,
                spec.height*.5f,spec.depth*.5f));
        // Body position still represents the original bottom-center anchor.
        auto const localY=(spec.shape==1u?spec.width:spec.height)*.5f-body.half+spec.offset_y;
        j::RefConst<j::Shape> translated=new j::RotatedTranslatedShape(
            j::Vec3(spec.offset_x,localY,spec.offset_z),j::Quat::sIdentity(),shape);
        iface.SetShape(body.id,translated,true,j::EActivation::DontActivate);
        body.collision_enabled=spec.enabled!=0;
        if(body.collision_enabled) {
            iface.AddBody(body.id,body.is_static?j::EActivation::DontActivate:
                                                 j::EActivation::Activate);
            body.resident=true;
        }
    }

    void configure_mesh(uint32_t index,uint32_t mode,uint32_t splits,
                        const float* vertices,uint32_t vertex_count,
                        const uint32_t* indices,uint32_t index_count) {
        if(index>=bodies.size() || !bodies[index].alive ||
           (mode!=3 && mode!=4) ||
           (mode==3 && !bodies[index].is_static))
            throw std::invalid_argument(
                "Jolt exact mesh requires a static actor; use Auto Convex for dynamic");
        auto shape=northstarcpp::jolt_mesh::build(
            vertices,vertex_count,indices,index_count,mode,splits);
        auto& body=bodies[index];
        auto& iface=physics.GetBodyInterface();
        bool const was_resident=body.resident;
        if(was_resident) {
            iface.RemoveBody(body.id);
            body.resident=false;
        }
        iface.SetShape(body.id,shape,true,j::EActivation::DontActivate);
        body.triangle_count=mode==3 ? index_count/3 : 0;
        body.triangle_materials.clear();
        if(was_resident && body.collision_enabled) {
            iface.AddBody(body.id,body.is_static?j::EActivation::DontActivate:
                                                   j::EActivation::Activate);
            body.resident=true;
        }
    }
    void set_triangle_materials(uint32_t index,
                                uint32_t const* ids,uint32_t count) {
        if(index>=bodies.size() || !bodies[index].alive ||
           !bodies[index].is_static || !ids ||
           count==0 || count!=bodies[index].triangle_count)
            throw std::invalid_argument("Invalid Jolt triangle material table");
        for(uint32_t n=0;n<count;++n)
            if(ids[n]>8)throw std::invalid_argument("Unknown physical material ID");
        bodies[index].triangle_materials.assign(ids,ids+count);
    }

    void add_mesh_materials(float const* vertices,uint32_t vertex_count,
                            uint32_t const* indices,uint32_t index_count,
                            uint32_t const* materials,uint32_t count) {
        if(!materials || !count || count!=index_count/3)
            throw std::invalid_argument("Invalid static mesh material count");
        for(uint32_t n=0;n<count;++n)
            if(materials[n]>8)throw std::invalid_argument("Unknown physical material ID");
        add_mesh(vertices,vertex_count,indices,index_count);
        static_mesh_materials.back().assign(materials,materials+count);
    }

    void set_object_type(uint32_t index,uint32_t type) {
        if(index>=bodies.size()||!bodies[index].alive||type>=16)
            throw std::invalid_argument("Invalid Jolt object collision type");
        bodies[index].object_type=type;
        auto& iface=physics.GetBodyInterface();
        auto layer=iface.GetObjectLayer(bodies[index].id);
        iface.SetObjectLayer(bodies[index].id,
            registry.with_type(layer,type));
    }
    uint32_t object_type(uint32_t index) const {
        return index<bodies.size() && bodies[index].alive?
            bodies[index].object_type:UINT32_MAX;
    }

    void configure_hulls(uint32_t index,
                         const NorthStarPhysicsCookedHull* hulls,uint32_t count) {
        if(index>=bodies.size()||!bodies[index].alive)
            throw std::invalid_argument("Invalid cooked collider owner");
        auto shape=northstarcpp::jolt_mesh::build_hulls(hulls,count);
        auto& body=bodies[index];
        auto& iface=physics.GetBodyInterface();
        bool const resident=body.resident;
        if(resident) {
            iface.RemoveBody(body.id);
            body.resident=false;
        }
        iface.SetShape(body.id,shape,true,j::EActivation::DontActivate);
        if(resident&&body.collision_enabled) {
            iface.AddBody(body.id,body.is_static?j::EActivation::DontActivate:
                                                  j::EActivation::Activate);
            body.resident=true;
        }
    }
    void configure_responses(uint32_t index,uint32_t type,
                             const std::uint8_t* responses,std::uint32_t count) {
        if(index>=bodies.size()||!bodies[index].alive||
           !responses||(count!=6&&count!=16))
            throw std::invalid_argument("Invalid Jolt response configuration");
        std::array<std::uint8_t,16> all{};
        all.fill(2);
        std::copy(responses,responses+count,all.begin());
        auto const layer=registry.assign(
            !bodies[index].is_static,type,all.data(),16);
        physics.GetBodyInterface().SetObjectLayer(bodies[index].id,layer);
        bodies[index].object_type=type;
    }
    void query_responses(uint32_t index,std::uint32_t* type,
                         std::uint8_t* responses,std::uint32_t count) const {
        if(index>=bodies.size()||!bodies[index].alive||
           !type||!responses||(count!=6&&count!=16))
            throw std::invalid_argument("Invalid Jolt response query");
        auto const layer=physics.GetBodyInterface().GetObjectLayer(bodies[index].id);
        auto const profile=registry.get(layer);
        *type=profile.type;
        std::copy_n(profile.responses.begin(),count,responses);
    }
    std::uint32_t drain_contacts(NorthStarPhysicsContactEvent* events,
                                 std::uint32_t capacity) {
        return contact_events.drain(events,capacity);
    }

    void set_static_resident(uint32_t index, bool resident)
    {
        if (index>=bodies.size() || !bodies[index].alive ||
            !bodies[index].is_static ||
            bodies[index].id==player)
            throw std::invalid_argument("Only scene static bodies may change Jolt residency");
        auto& body=bodies[index];
        if (!body.collision_enabled) return;
        if (body.resident==resident) return;
        auto& iface=physics.GetBodyInterface();
        if (resident) iface.AddBody(body.id,j::EActivation::DontActivate);
        else iface.RemoveBody(body.id);
        body.resident=resident;
    }

    int static_resident(uint32_t index) const
    {
        if (index>=bodies.size() || !bodies[index].alive ||
            !bodies[index].is_static ||
            bodies[index].id==player) return -1;
        return bodies[index].resident ? 1 : 0;
    }

    // Continuous height collision tiles are replaceable; scene bodies retain
    // their original indices and legacy static meshes remain unaffected.
    static std::uint64_t terrain_key(std::int32_t x,std::int32_t z) noexcept {
        return (std::uint64_t(std::uint32_t(x))<<32)|std::uint32_t(z);
    }
    void upsert_terrain(std::int32_t cx,std::int32_t cz,
        float const* xyz,std::uint32_t vertices,
        std::uint32_t const* indices,std::uint32_t index_count,
        std::uint32_t const* ids=nullptr,std::uint32_t count=0) {
        if(!xyz||!indices||vertices<4||vertices>16384u||
           index_count<6||index_count>98304u||index_count%3||
           std::abs(std::int64_t(cx))>50000||
           std::abs(std::int64_t(cz))>50000)
            throw std::invalid_argument("Invalid streamed terrain chunk topology");
        if((ids && count!=index_count/3)||(!ids&&count))
            throw std::invalid_argument("Invalid terrain surface table");
        std::vector<std::uint32_t> table;
        if(ids) {
            table.assign(ids,ids+count);
            for(auto id:table)if(id>northstarcpp::physics_surface::maximum)
                throw std::invalid_argument("Invalid terrain surface ID");
        }
        auto const key=terrain_key(cx,cz);
        if(!terrain_bodies.count(key)&&terrain_bodies.size()>=256)
            throw std::length_error("Jolt terrain residency budget exceeded");
        for(std::uint32_t i=0;i<vertices*3;i++)
            if(!std::isfinite(xyz[i])||std::abs(xyz[i])>1e7f)
                throw std::invalid_argument("Invalid terrain mesh vertex");
        j::TriangleList faces;
        faces.reserve(index_count/3);
        for(std::uint32_t i=0;i<index_count;i+=3) {
            j::Vec3 p[3];
            for(std::uint32_t k=0;k<3;k++){
                auto const index=indices[i+k];
                if(index>=vertices)
                    throw std::invalid_argument("Terrain triangle index outside buffer");
                p[k]=j::Vec3(xyz[3*index],xyz[3*index+1],xyz[3*index+2]);
            }
            faces.emplace_back(p[0],p[1],p[2],0u,i/3);
        }
        j::MeshShapeSettings mesh(faces);
        mesh.mPerTriangleUserData=true;
        auto created=mesh.Create();
        if(created.HasError())throw std::runtime_error("Cannot cook Jolt terrain mesh");
        j::RefConst<j::Shape> shape=created.Get();
        j::BodyCreationSettings cfg(shape,j::RVec3::sZero(),
            j::Quat::sIdentity(),j::EMotionType::Static,layers::static_body);
        auto& iface=physics.GetBodyInterface();
        // Create first. An invalid new mesh must not destroy the old collider.
        auto fresh=iface.CreateAndAddBody(cfg,j::EActivation::DontActivate);
        if(fresh.IsInvalid())throw std::runtime_error("Jolt terrain body allocation failed");
        auto old=terrain_bodies.find(key);
        if(old!=terrain_bodies.end()){
            iface.RemoveBody(old->second);
            iface.DestroyBody(old->second);
            old->second=fresh;
        }else{
            terrain_bodies.emplace(key,fresh);
            if(!terrain_ground_suspended){
                iface.RemoveBody(ground);
                terrain_ground_suspended=true;
            }
        }
        terrain_surface_materials.insert_or_assign(key,std::move(table));
        terrain_broadphase_dirty=true;
    }
    void remove_terrain(std::int32_t cx,std::int32_t cz) {
        auto it=terrain_bodies.find(terrain_key(cx,cz));
        if(it==terrain_bodies.end())return;
        auto& iface=physics.GetBodyInterface();
        iface.RemoveBody(it->second);
        iface.DestroyBody(it->second);
        terrain_surface_materials.erase(it->first);
        terrain_bodies.erase(it);
        if(terrain_bodies.empty() && terrain_ground_suspended){
            iface.AddBody(ground,j::EActivation::DontActivate);
            terrain_ground_suspended=false;
        }
        terrain_broadphase_dirty=true;
    }


    void commit_terrain() {
        if(!terrain_broadphase_dirty)return;
        physics.OptimizeBroadPhase();
        terrain_broadphase_dirty=false;
    }
    void add_mesh(float const* vertices,uint32_t vertex_count,
                  uint32_t const* indices,uint32_t index_count)
    {
        if(!vertices||!indices||vertex_count<3||vertex_count>1000000u||
           index_count<3||index_count>3000000u||index_count%3||
           static_meshes.size()>=256)
            throw std::invalid_argument("Invalid Jolt static mesh topology");
        for(uint32_t i=0;i<vertex_count*3u;++i)
            if(!std::isfinite(vertices[i]))
                throw std::invalid_argument("Jolt static triangle has non-finite point");
        j::TriangleList triangles;
        triangles.reserve(index_count/3);
        for(uint32_t i=0;i<index_count;i+=3) {
            j::Vec3 points[3];
            for(int k=0;k<3;++k) {
                uint32_t const index=indices[i+k];
                if(index>=vertex_count)
                    throw std::invalid_argument("Jolt triangle mesh index outside buffer");
                points[k]=j::Vec3(vertices[3*index],
                                  vertices[3*index+1],vertices[3*index+2]);
            }
            triangles.emplace_back(points[0],points[1],points[2],0,i/3);
        }
        j::MeshShapeSettings mesh(triangles);
        mesh.mPerTriangleUserData=true;
        auto created=mesh.Create();
        if(created.HasError())
            throw std::runtime_error("Jolt cannot construct triangle mesh shape");
        j::RefConst<j::Shape> shape=created.Get();
        j::BodyCreationSettings cfg(shape,j::RVec3::sZero(),
            j::Quat::sIdentity(),j::EMotionType::Static,layers::static_body);
        auto& iface=physics.GetBodyInterface();
        j::BodyID id=iface.CreateAndAddBody(cfg,j::EActivation::DontActivate);
        if(id.IsInvalid())
            throw std::runtime_error("Jolt cannot register triangle mesh body");
        static_meshes.push_back(id);
        static_mesh_materials.emplace_back();
        physics.OptimizeBroadPhase();
    }

    NorthStarPhysicsCastHit sweep(float sx,float sy,float sz,
        float ex,float ey,float ez,float radius,uint32_t ignored,
        NorthStarPhysicsSurfaceHit* details=nullptr,
        std::uint32_t query_channel=UINT32_MAX,
        std::uint32_t response_mask=4u) const
    {
        for(float v:{sx,sy,sz,ex,ey,ez,radius})
            if(!std::isfinite(v))
                throw std::invalid_argument("Non-finite Jolt sphere cast");
        if(radius<=0.f||radius>2.f||
           (ignored!=UINT32_MAX && ignored>=bodies.size()))
            throw std::invalid_argument("Invalid Jolt camera sweep radius/index");
        j::SphereShape shape(radius);
        j::RVec3 const start(sx,sy,sz);
        j::Vec3 const delta(ex-sx,ey-sy,ez-sz);
        j::RShapeCast cast(&shape,j::Vec3::sReplicate(1.f),
            j::RMat44::sTranslation(start),delta);
        j::ShapeCastSettings settings;
        settings.mBackFaceModeTriangles=j::EBackFaceMode::CollideWithBackFaces;
        settings.mBackFaceModeConvex=j::EBackFaceMode::CollideWithBackFaces;
        j::ClosestHitCollisionCollector<j::CastShapeCollector> collector;
        j::BodyID const excluded=ignored==UINT32_MAX
            ? j::BodyID() : bodies[ignored].id;
        j::IgnoreSingleBodyFilter filter(excluded);
        if(query_channel!=UINT32_MAX) {
            if(query_channel>=16||(response_mask&~6u)!=0||!(response_mask&6u))
                throw std::invalid_argument("Invalid sphere cast collision channel");
            northstarcpp::jolt_collision::QueryLayerFilter layer(
                registry,query_channel,response_mask);
            physics.GetNarrowPhaseQuery().CastShape(cast,settings,start,
                collector,{},layer,filter);
        } else
            physics.GetNarrowPhaseQuery().CastShape(cast,settings,start,
                collector,{}, {}, filter);
        NorthStarPhysicsCastHit out{};
        if(details) {
            *details={};
            details->triangle_index=UINT32_MAX;
        }
        if(collector.HadHit()) {
            auto const& hit=collector.mHit;
            out.hit=1;
            out.fraction=hit.mFraction;
            out.object_index=UINT32_MAX;
            for(uint32_t n=0;n<bodies.size();++n)
                if(bodies[n].id==hit.mBodyID2) {
                    out.object_index=n;
                    break;
                }
            // mPenetrationAxis points from the swept shape to the collider.
            j::Vec3 const normal=-hit.mPenetrationAxis.NormalizedOr(j::Vec3::sAxisY());
            out.normal_x=normal.GetX();
            out.normal_y=normal.GetY();
            out.normal_z=normal.GetZ();
            if(details) {
                auto shape_ref=physics.GetBodyInterface().GetShape(hit.mBodyID2);
                if(shape_ref && shape_ref->GetSubType()==j::EShapeSubType::Mesh) {
                    auto const* mesh=static_cast<j::MeshShape const*>(shape_ref.GetPtr());
                    auto const triangle=mesh->GetTriangleUserData(hit.mSubShapeID2);
                    details->triangle_index=triangle;
                    std::vector<uint32_t> const* table=nullptr;
                    if(out.object_index<bodies.size())
                        table=&bodies[out.object_index].triangle_materials;
                    else {
                        for(std::size_t n=0;n<static_meshes.size();++n)
                            if(static_meshes[n]==hit.mBodyID2) {
                                table=&static_mesh_materials[n];
                                break;
                            }
                    }
                    if(!table)for(auto const& [key,id]:terrain_bodies)
                        if(id==hit.mBodyID2) {
                            auto const found=terrain_surface_materials.find(key);
                            if(found!=terrain_surface_materials.end())table=&found->second;
                            break;
                        }
                    if(table && triangle<table->size())
                        details->material_id=(*table)[triangle];
                }
            }
        }
        if(details)details->cast=out;
        return out;
    }

    NorthStarPhysicsCastHit raycast_channel(
        float sx,float sy,float sz,float ex,float ey,float ez,
        std::uint32_t channel,std::uint32_t response_mask,
        std::uint32_t ignored) const {
        for(float v:{sx,sy,sz,ex,ey,ez})
            if(!std::isfinite(v))throw std::invalid_argument("Invalid ray coordinates");
        if(channel>=16||(response_mask&~6u)!=0||!(response_mask&6u)||
           (ignored!=UINT32_MAX&&ignored>=bodies.size()))
            throw std::invalid_argument("Invalid raycast collision channel");
        j::RRayCast ray(j::RVec3(sx,sy,sz),j::Vec3(ex-sx,ey-sy,ez-sz));
        j::RayCastResult hit;
        j::BodyID const excluded=ignored==UINT32_MAX?
            j::BodyID():bodies[ignored].id;
        j::IgnoreSingleBodyFilter body_filter(excluded);
        northstarcpp::jolt_collision::QueryLayerFilter layer(registry,
            channel,response_mask);
        NorthStarPhysicsCastHit result{};
        if(!physics.GetNarrowPhaseQuery().CastRay(ray,hit,{},layer,body_filter))
            return result;
        result.hit=1;
        result.fraction=hit.mFraction;
        result.object_index=UINT32_MAX;
        for(std::uint32_t i=0;i<bodies.size();++i)
            if(bodies[i].alive&&bodies[i].id==hit.mBodyID) {
                result.object_index=i;
                break;
            }
        j::BodyLockRead locked(physics.GetBodyLockInterface(),hit.mBodyID);
        if(locked.Succeeded()) {
            auto const normal=locked.GetBody().GetWorldSpaceSurfaceNormal(
                hit.mSubShapeID2,ray.GetPointOnRay(hit.mFraction));
            result.normal_x=normal.GetX();
            result.normal_y=normal.GetY();
            result.normal_z=normal.GetZ();
        }
        return result;
    }

    void read(NorthStarBodyPose* output, uint32_t count) const
    {
        if (count != bodies.size() || (count && !output))
            throw std::runtime_error("Invalid Jolt pose output buffer");
        auto const& iface = physics.GetBodyInterface();
        for (uint32_t n = 0; n < count; ++n) {
            auto const& body = bodies[n];
            if (!body.alive) {
                output[n] = {};
                output[n].rotation[0] = output[n].rotation[4] = output[n].rotation[8] = 1.f;
                continue;
            }
            if(body.cached_static_pose_valid) {
                output[n]=body.cached_static_pose;
                continue;
            }
            j::RVec3 pos = iface.GetPosition(body.id);
            j::Quat rot = iface.GetRotation(body.id);
            j::Vec3 x = rot.RotateAxisX();
            j::Vec3 y = rot.RotateAxisY();
            j::Vec3 z = rot.RotateAxisZ();
            output[n] = {
                static_cast<float>(pos.GetX()), static_cast<float>(pos.GetY()) - body.half,
                static_cast<float>(pos.GetZ()),
                {x.GetX(), x.GetY(), x.GetZ(), y.GetX(), y.GetY(), y.GetZ(),
                 z.GetX(), z.GetY(), z.GetZ()}
            };
        }
    }

    #include "jolt_vehicle_methods.inc"
    #include "jolt_vehicle_occupants.inc"


    // Reversible provider-local snapshot. Geometry/terrain shapes are body-
    // local; shifting the body transform shifts all collision triangles.
    struct RebaseSnapshot final {
        World const* owner=nullptr;
        std::uint64_t fixed_tick=0;
        std::size_t body_count=0;
        // Ragdoll bodies are independent Jolt physics entities.
        std::vector<std::pair<std::uint64_t,std::vector<j::BodyID>>> ragdoll_ids;
        std::vector<std::pair<j::BodyID,j::RVec3>> positions;
        std::vector<std::pair<std::uint32_t,std::pair<j::RVec3,j::RVec3>>> vehicles;
        std::unordered_map<std::uint32_t,j::RVec3> pending_platform_moves;
    };
    std::unique_ptr<RebaseSnapshot> capture_rebase() const {
        auto result=std::make_unique<RebaseSnapshot>();
        result->owner=this;
        result->fixed_tick=completed_ticks;
        result->body_count=bodies.size();
        auto const& iface=physics.GetBodyInterface();
        const auto capture=[&](j::BodyID id) {
            if(!id.IsInvalid())
                result->positions.emplace_back(id,iface.GetPosition(id));
        };
        capture(ground);
        for(auto const& body:bodies)if(body.alive)capture(body.id);
        for(auto id:static_meshes)capture(id);
        for(auto const& [key,id]:terrain_bodies)capture(id);
        for(auto const& [actor,ragdoll]:ragdolls) {
            auto const ids=ragdoll->GetBodyIDs();
            result->ragdoll_ids.emplace_back(actor,
                std::vector<j::BodyID>(ids.begin(),ids.end()));
            for(auto const id:ids)capture(id);
        }
        std::sort(result->ragdoll_ids.begin(),result->ragdoll_ids.end(),
            [](auto const& a,auto const& b){return a.first<b.first;});
        for(auto const& [index,record]:vehicles)
            result->vehicles.push_back({index,{
                record.previous_position,record.current_position}});
        result->pending_platform_moves=pending_platform_moves;
        return result;
    }
    static bool same_position(j::RVec3 a,j::RVec3 b) {
        return a.GetX()==b.GetX() && a.GetY()==b.GetY() &&
               a.GetZ()==b.GetZ();
    }
    bool validate_rebase(RebaseSnapshot const& s,
                         double dx,double dy,double dz) const {
        if(s.owner!=this || s.fixed_tick!=completed_ticks ||
           s.body_count!=bodies.size() ||
           !std::isfinite(dx)||!std::isfinite(dy)||!std::isfinite(dz) ||
           std::max({std::abs(dx),std::abs(dy),std::abs(dz)})>1000000.)
            return false;
        std::size_t expected=ground.IsInvalid()?0:1;
        for(auto const& body:bodies)if(body.alive)++expected;
        expected+=static_meshes.size()+terrain_bodies.size();
        if(s.ragdoll_ids.size()!=ragdolls.size())return false;
        for(auto const& [actor,ids]:s.ragdoll_ids) {
            auto const it=ragdolls.find(actor);
            if(it==ragdolls.end())return false;
            auto const actual=it->second->GetBodyIDs();
            if(ids.size()!=actual.size() ||
               !std::equal(ids.begin(),ids.end(),actual.begin()))
                return false;
            expected+=ids.size();
        }
        if(s.positions.size()!=expected ||
           s.vehicles.size()!=vehicles.size() ||
           s.pending_platform_moves.size()!=pending_platform_moves.size())
            return false;
        auto const& iface=physics.GetBodyInterface();
        for(auto const& [id,p]:s.positions) {
            if(!same_position(iface.GetPosition(id),p))return false;
            for(double value:{
                double(p.GetX())+dx,double(p.GetY())+dy,double(p.GetZ())+dz})
                if(!std::isfinite(value)||std::abs(value)>10000000.)
                    return false;
        }
        for(auto const& [index,pose]:s.vehicles) {
            auto it=vehicles.find(index);
            if(it==vehicles.end() ||
               !same_position(it->second.previous_position,pose.first) ||
               !same_position(it->second.current_position,pose.second))
                return false;
        }
        for(auto const& [index,pos]:s.pending_platform_moves) {
            auto it=pending_platform_moves.find(index);
            if(it==pending_platform_moves.end() ||
               !same_position(it->second,pos))return false;
        }
        return true;
    }
    static j::RVec3 moved(j::RVec3 p,double dx,double dy,double dz) {
        return j::RVec3(p.GetX()+dx,p.GetY()+dy,p.GetZ()+dz);
    }
    bool apply_rebase(RebaseSnapshot const& snapshot,
                      double dx,double dy,double dz) {
        if(!validate_rebase(snapshot,dx,dy,dz))return false;
        auto& iface=physics.GetBodyInterface();
        for(auto const& [id,position]:snapshot.positions)
            iface.SetPosition(id,moved(position,dx,dy,dz),
                              j::EActivation::DontActivate);
        contact_events.begin_solved_tick(static_cast<float>(fixed_step));
        // Rebase is rare. Update cached static positions once per rebase,
        // using the same world-space translation as the Jolt physics bodies.
        for(auto& body:bodies)
            if(body.cached_static_pose_valid) {
                body.cached_static_pose.x=float(double(body.cached_static_pose.x)+dx);
                body.cached_static_pose.y=float(double(body.cached_static_pose.y)+dy);
                body.cached_static_pose.z=float(double(body.cached_static_pose.z)+dz);
            }
        for(auto const& [index,pose]:snapshot.vehicles) {
            auto& v=vehicles.at(index);
            v.previous_position=moved(pose.first,dx,dy,dz);
            v.current_position=moved(pose.second,dx,dy,dz);
        }
        for(auto const& [index,pos]:snapshot.pending_platform_moves)
            pending_platform_moves.at(index)=moved(pos,dx,dy,dz);
        physics.OptimizeBroadPhase();
        return true;
    }
    bool restore_rebase(RebaseSnapshot const& snapshot) {
        if(snapshot.owner!=this || snapshot.body_count!=bodies.size() ||
           snapshot.fixed_tick!=completed_ticks)return false;
        auto& iface=physics.GetBodyInterface();
        for(auto const& [id,position]:snapshot.positions)
            iface.SetPosition(id,position,j::EActivation::DontActivate);
        contact_events.begin_solved_tick(static_cast<float>(fixed_step));
        // Rollback is an exceptional operation: refresh immutable poses once
        // from Jolt rather than carrying a potentially rounded rebase delta.
        for(auto& body:bodies)
            if(body.alive && body.cached_static_pose_valid) {
                const auto position=iface.GetPosition(body.id);
                body.cached_static_pose.x=float(position.GetX());
                body.cached_static_pose.y=float(position.GetY())-body.half;
                body.cached_static_pose.z=float(position.GetZ());
            }
        for(auto const& [index,pose]:snapshot.vehicles) {
            auto it=vehicles.find(index);
            if(it==vehicles.end())return false;
            it->second.previous_position=pose.first;
            it->second.current_position=pose.second;
        }
        pending_platform_moves=snapshot.pending_platform_moves;
        physics.OptimizeBroadPhase();
        return true;
    }

    Library& initialization;
    BroadPhaseLayers broad_phase;
    LayerVsBroadPhase layer_vs_broadphase;
    northstarcpp::jolt_collision::Registry registry;
    LayerPairs layer_pairs;
    northstarcpp::jolt_collision::Events contact_events;
    j::PhysicsSystem physics;
    j::JobSystemThreadPool jobs;
    // Preserve the fast 8 MiB arena, but fall back to malloc for contact-rich scenes.
    // A fixed TempAllocatorImpl aborts the process on pool exhaustion.
    j::TempAllocatorImplWithMallocFallback temporary_allocator;
    j::BodyID ground;
    j::BodyID player;
    std::uint32_t controlled_index=UINT32_MAX;
    std::unordered_map<std::uint32_t,NorthStarPhysicsCharacterMotor> motors;
    bool sprinting=false;
    float root_motion_x=0.f,root_motion_z=0.f,root_motion_duration=0.f;
    bool root_motion_motor_active=false;
    northstarcpp::jolt_character::StopBeforeTurn direction_change;
    std::unordered_map<std::uint32_t,AiIntent> ai_motor_intents;
    std::vector<Body> bodies;
    // A true Kinematic platform drives all Jolt dynamic objects by contact.
    // Targets are applied once per real fixed physics step, never as teleports.
    std::unordered_map<std::uint32_t,j::RVec3> pending_platform_moves;
    std::unordered_set<std::uint32_t> kinematic_platforms;
    // Player controller independently accounts for support motion because its
    // friction is intentionally zero; it must retain inertia when airborne.
    std::unordered_map<std::uint32_t,std::array<float,2>> moved_static_deltas;
    float moving_support_dt=0.f;
    float last_support_vx=0.f, last_support_vz=0.f;
    std::optional<std::uint32_t> player_city_base;
    float player_city_grace_seconds=0.f;
    uint32_t initial_body_count = 0;
    std::vector<j::BodyID> static_meshes;
    std::map<std::uint64_t,j::BodyID> terrain_bodies;
    std::map<std::uint64_t,std::vector<std::uint32_t>> terrain_surface_materials;
    bool terrain_ground_suspended=false;
    bool terrain_broadphase_dirty=false;
    std::vector<std::vector<std::uint32_t>> static_mesh_materials;
    double elapsed = 0.0;
    std::uint64_t completed_ticks=0;
    NorthStarPhysicsFixedCallback fixed_callback=nullptr;
    void* fixed_callback_context=nullptr;
    std::unordered_map<std::uint64_t,j::Ref<j::Ragdoll>> ragdolls;
    std::unordered_map<std::uint64_t,std::vector<NorthStarRagdollMuscle>> ragdoll_muscles;
    std::unordered_map<std::uint64_t,float> ragdoll_motor_ttl;
    std::unordered_set<std::uint64_t> recovering_ragdolls;
    struct SuspendedPawn {uint64_t actor;uint32_t index;float gravity;};
    std::optional<SuspendedPawn> endorphin_suspended;
    j::CollisionGroup::GroupID next_ragdoll_group=1;
};

void* create(const NorthStarRigidBody* objects, uint32_t count)
{
    std::unique_ptr<World> w;
    if (!guarded([&] { w = std::make_unique<World>(objects, count); }))
        return nullptr;
    return w.release();
}
void destroy(void* world) { delete static_cast<World*>(world); }
int step(void* world, float seconds, float x, float z)
{
    return guarded([&] {
        if (!world) throw std::runtime_error("Null Jolt world");
        static_cast<World*>(world)->step(seconds, x, z);
    });
}
int read_poses(void* world, NorthStarBodyPose* poses, uint32_t count)
{
    return guarded([&] {
        if (!world) throw std::runtime_error("Null Jolt world");
        static_cast<World*>(world)->read(poses, count);
    });
}

int jump(void* world)
{
    return guarded([&] {
        if (!world) throw std::runtime_error("Null Jolt world");
        static_cast<World*>(world)->jump();
    });
}
int apply_impulse(void* world, uint32_t index, float x, float y, float z)
{
    return guarded([&] {
        if(!world) throw std::invalid_argument("Null Jolt impulse world");
        static_cast<World*>(world)->apply_impulse(index,x,y,z);
    });
}
int move_static(void* world, uint32_t index, float x, float y, float z)
{
    return guarded([&] {
        if (!world) throw std::runtime_error("Null Jolt world");
        static_cast<World*>(world)->move_static(index, x, y, z);
    });
}

int sweep_sphere(void* state,float sx,float sy,float sz,
    float ex,float ey,float ez,float radius,uint32_t ignored,NorthStarPhysicsCastHit* result)
{
    return guarded([&] {
        if(!state||!result) throw std::invalid_argument("Invalid Jolt sweep request");
        *result=static_cast<World const*>(state)->sweep(sx,sy,sz,ex,ey,ez,radius,ignored);
    });
}
int upsert_streamed_terrain(void* world,int32_t cx,int32_t cz,
    const float* xyz,uint32_t vertices,const uint32_t* indices,uint32_t count) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null terrain world");
        static_cast<World*>(world)->upsert_terrain(cx,cz,xyz,vertices,indices,count);
    });
}
int upsert_streamed_terrain_surface(void* world,int32_t cx,int32_t cz,
    const float* xyz,uint32_t vertices,const uint32_t* indices,uint32_t count,
    const uint32_t* ids,uint32_t materials) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null terrain world");
        static_cast<World*>(world)->upsert_terrain(cx,cz,xyz,vertices,indices,count,ids,materials);
    });
}
const NorthStarPhysicsTerrainSurfaceApi terrain_surface_api{
    NORTHSTARCPP_PHYSICS_TERRAIN_SURFACE_ABI,upsert_streamed_terrain_surface};
int remove_streamed_terrain(void* world,int32_t cx,int32_t cz) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null terrain world");
        static_cast<World*>(world)->remove_terrain(cx,cz);
    });
}
uint32_t streamed_terrain_resident_count(void* world) {
    return world?uint32_t(static_cast<World*>(world)->terrain_bodies.size()):0u;
}
int commit_streamed_terrain(void* world) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null terrain world");
        static_cast<World*>(world)->commit_terrain();
    });
}
const NorthStarPhysicsTerrainApi terrain_api{
    NORTHSTARCPP_PHYSICS_TERRAIN_ABI,upsert_streamed_terrain,
    remove_streamed_terrain,streamed_terrain_resident_count,commit_streamed_terrain
};

int add_static_mesh(void* state,const float* vertices,uint32_t count,
    const uint32_t* indices,uint32_t index_count)
{
    return guarded([&] {
        if(!state) throw std::invalid_argument("Invalid Jolt static mesh world");
        static_cast<World*>(state)->add_mesh(vertices,count,indices,index_count);
    });
}
int set_static_resident(void* world,uint32_t index,uint32_t resident)
{
    if (resident>1u) return 0;
    return guarded([&] {
        if (!world) throw std::invalid_argument("Null Jolt collision-residency world");
        static_cast<World*>(world)->set_static_resident(index,resident!=0);
    });
}
int is_static_resident(void* world,uint32_t index)
{
    return world ? static_cast<World const*>(world)->static_resident(index) : -1;
}
const NorthStarPhysicsResidencyApi residency_api{
    NORTHSTARCPP_PHYSICS_RESIDENCY_ABI,set_static_resident,is_static_resident};
int add_runtime_body(void* world, NorthStarRigidBody const* body, uint32_t* index)
{
    return guarded([&] {
        if (!world || !body || !index)
            throw std::invalid_argument("Invalid Jolt runtime create arguments");
        *index = static_cast<World*>(world)->add_runtime_body(*body);
    });
}
int remove_runtime_body(void* world, uint32_t index)
{
    return guarded([&] {
        if (!world) throw std::invalid_argument("Missing Jolt runtime world");
        static_cast<World*>(world)->remove_runtime_body(index);
    });
}
int configure_collider(void* world,uint32_t index,
                       NorthStarPhysicsCollider const* spec)
{
    return guarded([&] {
        if(!world || !spec)throw std::invalid_argument("Null Jolt collider request");
        static_cast<World*>(world)->configure_collider(index,*spec);
    });
}
const NorthStarPhysicsColliderApi collider_api{
    NORTHSTARCPP_PHYSICS_COLLIDER_ABI,configure_collider};
int configure_mesh(void* world,uint32_t index,uint32_t mode,uint32_t splits,
                   float const* vertices,uint32_t vertex_count,
                   uint32_t const* indices,uint32_t index_count) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null Jolt collision world");
        static_cast<World*>(world)->configure_mesh(
            index,mode,splits,vertices,vertex_count,indices,index_count);
    });
}
int set_object_type(void* world,uint32_t index,uint32_t type) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null Jolt collision world");
        static_cast<World*>(world)->set_object_type(index,type);
    });
}
uint32_t object_type(void* world,uint32_t index) {
    return world?static_cast<World*>(world)->object_type(index):UINT32_MAX;
}
const NorthStarPhysicsMeshApi mesh_api{
    NORTHSTARCPP_PHYSICS_MESH_ABI,configure_mesh,set_object_type,object_type};
// Optional per-triangle material queries; legacy Physics ABI 4 is unchanged.
int set_triangle_materials(void* world,uint32_t index,
                           uint32_t const* ids,uint32_t count) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null Jolt material world");
        static_cast<World*>(world)->set_triangle_materials(index,ids,count);
    });
}
int add_static_mesh_materials(void* world,float const* xyz,uint32_t verts,
                              uint32_t const* indices,uint32_t index_count,
                              uint32_t const* ids,uint32_t count) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null Jolt surface mesh world");
        static_cast<World*>(world)->add_mesh_materials(
            xyz,verts,indices,index_count,ids,count);
    });
}
int sweep_sphere_surface(void* world,float sx,float sy,float sz,
                         float ex,float ey,float ez,float radius,
                         uint32_t ignored,NorthStarPhysicsSurfaceHit* out) {
    return guarded([&] {
        if(!world || !out)throw std::invalid_argument("Null Jolt surface sweep");
        static_cast<World const*>(world)->sweep(
            sx,sy,sz,ex,ey,ez,radius,ignored,out);
    });
}
const NorthStarPhysicsSurfaceApi surface_api{
    NORTHSTARCPP_PHYSICS_SURFACE_ABI,
    set_triangle_materials,add_static_mesh_materials,sweep_sphere_surface};

int configure_cooked_hulls(void* world,uint32_t index,
    const NorthStarPhysicsCookedHull* hulls,uint32_t count) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null Jolt cooked collision world");
        static_cast<World*>(world)->configure_hulls(index,hulls,count);
    });
}
int configure_responses(void* world,uint32_t index,uint32_t type,
    const uint8_t responses[6]) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null Jolt response world");
        static_cast<World*>(world)->configure_responses(index,type,responses,6);
    });
}
int query_responses(void* world,uint32_t index,uint32_t* type,
    uint8_t responses[6]) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null Jolt response world");
        static_cast<World*>(world)->query_responses(index,type,responses,6);
    });
}
uint32_t drain_impact_events(void* world,
    NorthStarPhysicsImpactEvent* events,uint32_t capacity) {
    if(!world || capacity>1024u || (!events&&capacity))return 0;
    return static_cast<World*>(world)->contact_events.drain_impacts(events,capacity);
}
const NorthStarPhysicsImpactsApi impacts_api{
    NORTHSTARCPP_PHYSICS_IMPACTS_ABI,
    sizeof(NorthStarPhysicsImpactsApi),drain_impact_events};
uint32_t drain_contacts(void* world,NorthStarPhysicsContactEvent* events,
                        uint32_t capacity) {
    if(!world)return 0;
    return static_cast<World*>(world)->drain_contacts(events,capacity);
}
int configure_channels(void* world,std::uint32_t index,std::uint32_t type,
    const std::uint8_t* responses,std::uint32_t count) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null channels world");
        static_cast<World*>(world)->configure_responses(index,type,responses,count);
    });
}
int query_channels(void* world,std::uint32_t index,std::uint32_t* type,
    std::uint8_t* responses,std::uint32_t count) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null channels query");
        static_cast<World const*>(world)->query_responses(index,type,responses,count);
    });
}
int sweep_sphere_channel(void* world,float sx,float sy,float sz,
    float ex,float ey,float ez,float radius,std::uint32_t channel,
    std::uint32_t mask,std::uint32_t ignored,NorthStarPhysicsCastHit* hit) {
    return guarded([&] {
        if(!world||!hit)throw std::invalid_argument("Null channel sphere cast");
        *hit=static_cast<World const*>(world)->sweep(
            sx,sy,sz,ex,ey,ez,radius,ignored,nullptr,channel,mask);
    });
}
int raycast_channel(void* world,float sx,float sy,float sz,
    float ex,float ey,float ez,std::uint32_t channel,
    std::uint32_t mask,std::uint32_t ignored,NorthStarPhysicsCastHit* hit) {
    return guarded([&] {
        if(!world||!hit)throw std::invalid_argument("Null channel raycast");
        *hit=static_cast<World const*>(world)->raycast_channel(
            sx,sy,sz,ex,ey,ez,channel,mask,ignored);
    });
}
const NorthStarPhysicsChannelsApi channels_api{
    NORTHSTARCPP_PHYSICS_CHANNELS_ABI,configure_channels,query_channels,
    sweep_sphere_channel,raycast_channel};
const NorthStarPhysicsCookedHullsApi cooked_hulls_api{
    NORTHSTARCPP_PHYSICS_COOKED_HULLS_ABI,configure_cooked_hulls};
const NorthStarPhysicsResponseApi response_api{
    NORTHSTARCPP_PHYSICS_RESPONSE_ABI,
    configure_responses,query_responses,drain_contacts};
int configure_body_material(void* world,uint32_t index,float friction,float restitution) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null body material world");
        static_cast<World*>(world)->configure_body_material(
            index,friction,restitution);
    });
}
const NorthStarPhysicsBodyMaterialApi body_material_api{
    NORTHSTARCPP_PHYSICS_BODY_MATERIAL_ABI,configure_body_material};

const NorthStarPhysicsRuntimeApi runtime_api{
    NORTHSTARCPP_PHYSICS_RUNTIME_ABI, add_runtime_body, remove_runtime_body};
int rotate_dynamic_body(void* world,uint32_t index,float x,float y,float z) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Missing Jolt orientation world");
        static_cast<World*>(world)->rotate_dynamic_body(index,x,y,z);
    });
}
const NorthStarPhysicsBodyOrientationApi body_orientation_api{
    NORTHSTARCPP_PHYSICS_BODY_ORIENTATION_ABI,rotate_dynamic_body};

int create_vehicle(void* world,std::uint32_t index,
    NorthStarVehicleRig const* rig,float yaw) {
    return guarded([&]{
        if(!world||!rig)throw std::invalid_argument("Null vehicle setup");
        static_cast<World*>(world)->create_vehicle(index,*rig,yaw);
    });
}
int destroy_vehicle(void* world,std::uint32_t index) {
    return guarded([&]{
        if(!world)throw std::invalid_argument("Null vehicle world");
        static_cast<World*>(world)->destroy_vehicle(index);
    });
}
int set_vehicle_controls(void* world,std::uint32_t index,
    float throttle,float steer,float brake,float handbrake) {
    return guarded([&]{
        if(!world)throw std::invalid_argument("Null vehicle world");
        static_cast<World*>(world)->vehicle_controls(index,throttle,steer,brake,handbrake);
    });
}
int get_vehicle_pose(void* world,std::uint32_t index,NorthStarPhysicsVehiclePose* out) {
    return guarded([&]{
        if(!world||!out||out->size<sizeof(*out))
            throw std::invalid_argument("Missing vehicle pose buffer");
        static_cast<World const*>(world)->vehicle_pose(index,*out);
    });
}
int get_vehicle_wheel(void* world,std::uint32_t index,std::uint32_t ordinal,
    NorthStarVehicleWheelState* out) {
    return guarded([&]{
        if(!world||!out||out->size<sizeof(*out))
            throw std::invalid_argument("Missing vehicle wheel buffer");
        static_cast<World const*>(world)->vehicle_wheel(index,ordinal,*out);
    });
}
std::uint32_t get_vehicle_wheel_count(void* world,std::uint32_t index) {
    if(!world)return 0u;
    auto const& cars=static_cast<World const*>(world)->vehicles;
    auto at=cars.find(index);
    return at==cars.end()?0u:at->second.wheel_count;
}
int get_interpolated_vehicle_pose(void* world,std::uint32_t index,
    NorthStarPhysicsVehiclePose* out,float* alpha,std::uint64_t* tick) {
    return guarded([&] {
        if(!world||!out||!alpha||!tick||out->size<sizeof(*out))
            throw std::invalid_argument("Invalid Jolt vehicle frame request");
        static_cast<World const*>(world)->vehicle_interpolated_pose(
            index,*out,*alpha,*tick);
    });
}
NorthStarPhysicsVehicleFrameApi const vehicle_frame_api{
    NORTHSTARCPP_PHYSICS_VEHICLE_FRAME_ABI,
    sizeof(NorthStarPhysicsVehicleFrameApi),get_interpolated_vehicle_pose};
NorthStarPhysicsVehicleApi const vehicle_api{
    NORTHSTARCPP_PHYSICS_VEHICLE_ABI,sizeof(NorthStarPhysicsVehicleApi),
    create_vehicle,destroy_vehicle,set_vehicle_controls,get_vehicle_pose,
    get_vehicle_wheel,get_vehicle_wheel_count
};
#include "jolt_vehicle_occupants_api.inc"
int possess_character_body(void* world,std::uint32_t index) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null Jolt character world");
        static_cast<World*>(world)->possess_body(index);
    });
}
int configure_character_motor(void* world,std::uint32_t index,
    NorthStarPhysicsCharacterMotor const* settings) {
    return guarded([&] {
        if(!world || !settings)
            throw std::invalid_argument("Invalid Jolt character motor request");
        static_cast<World*>(world)->configure_motor(index,*settings);
    });
}
int set_character_sprint(void* world,std::uint32_t active) {
    return guarded([&] {
        if(!world || active>1u)
            throw std::invalid_argument("Invalid Jolt sprint state");
        static_cast<World*>(world)->set_sprinting(active!=0);
    });
}
int submit_root_motion(void* world,std::uint32_t index,
    float dx,float dy,float dz,float seconds) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null Root Motion world");
        static_cast<World*>(world)->queue_root_motion(index,dx,dy,dz,seconds);
    });
}
int set_ai_move_intent(void* world,std::uint32_t index,
                       float x,float z,float speed) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null AI motor world");
        static_cast<World*>(world)->set_ai_intent(index,x,z,speed);
    });
}
int clear_ai_move_intent(void* world,std::uint32_t index) {
    return guarded([&] {
        if(!world)throw std::invalid_argument("Null AI motor world");
        static_cast<World*>(world)->clear_ai_intent(index);
    });
}
const NorthStarPhysicsAiMotorApi ai_motor_api{
    NORTHSTARCPP_PHYSICS_AI_MOTOR_ABI,set_ai_move_intent,clear_ai_move_intent};
const NorthStarPhysicsRootMotionApi root_motion_api{
    NORTHSTARCPP_PHYSICS_ROOT_MOTION_ABI,submit_root_motion};
const NorthStarPhysicsCharacterApi character_api{
    NORTHSTARCPP_PHYSICS_CHARACTER_ABI,possess_character_body,
    set_character_sprint,configure_character_motor};
std::uint64_t completed_physics_ticks(void const* world) {
    return world?static_cast<World const*>(world)->completed_ticks:0;
}
double physics_fixed_seconds(void const*) {return fixed_step;}
int player_support_velocity(void const* world,float* vx,float* vz) {
    if(!vx || !vz)return 0;
    *vx=*vz=0.f;
    if(!world)return 0;
    auto const& state=*static_cast<World const*>(world);
    if(state.player.IsInvalid() ||
       std::hypot(state.last_support_vx,state.last_support_vz)<1.e-4f)return 0;
    *vx=state.last_support_vx;
    *vz=state.last_support_vz;
    return 1;
}
const NorthStarPhysicsSupportMotionApi support_motion_api{
    NORTHSTARCPP_PHYSICS_SUPPORT_MOTION_ABI,
    sizeof(NorthStarPhysicsSupportMotionApi),player_support_velocity};
const NorthStarPhysicsClockApi clock_api{
    NORTHSTARCPP_PHYSICS_CLOCK_ABI,sizeof(NorthStarPhysicsClockApi),
    completed_physics_ticks,physics_fixed_seconds};
void* capture_rebase(void const* world) {
    if(!world)return nullptr;
    try {
        return static_cast<World const*>(world)->capture_rebase().release();
    } catch(...) {return nullptr;}
}
int validate_rebase(void const* world,void const* saved,
                    double dx,double dy,double dz) {
    if(!world||!saved)return 0;
    try {
        return static_cast<World const*>(world)->validate_rebase(
            *static_cast<World::RebaseSnapshot const*>(saved),dx,dy,dz)?1:0;
    }catch(...) {return 0;}
}
int apply_rebase(void* world,void const* saved,
                 double dx,double dy,double dz) {
    if(!world||!saved)return 0;
    return guarded([&]{
        if(!static_cast<World*>(world)->apply_rebase(
            *static_cast<World::RebaseSnapshot const*>(saved),dx,dy,dz))
            throw std::runtime_error("Stale Jolt rebase snapshot");
    });
}
int restore_rebase(void* world,void const* saved) {
    if(!world||!saved)return 0;
    return guarded([&]{
        if(!static_cast<World*>(world)->restore_rebase(
            *static_cast<World::RebaseSnapshot const*>(saved)))
            throw std::runtime_error("Jolt rebase rollback failed");
    });
}
void release_rebase(void* saved) {
    delete static_cast<World::RebaseSnapshot*>(saved);
}
const NorthStarPhysicsRebaseApi rebase_api{
    NORTHSTARCPP_PHYSICS_REBASE_ABI,sizeof(NorthStarPhysicsRebaseApi),
    capture_rebase,validate_rebase,apply_rebase,restore_rebase,release_rebase};
#include "jolt_endorphin_ragdoll.inc"
#include "jolt_endorphin_motor.inc"
const NorthStarPhysicsApi api{create, destroy, step, read_poses, jump, move_static,
    sweep_sphere, add_static_mesh, apply_impulse};
const NorthStarModule module{sizeof(NorthStarModule), NORTHSTARCPP_MODULE_ABI,
    NORTHSTARCPP_CAPABILITY_PHYSICS, "Jolt", "5.6.0", NORTHSTARCPP_PHYSICS_ABI,
    sizeof(api), &api, last_error};
} // namespace

extern "C" const NorthStarModule* northstar_module_query(uint32_t host,
    char const* capability, uint32_t version)
{
    if(version==NORTHSTARCPP_PHYSICS_RAGDOLL_MOTOR_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_RAGDOLL_MOTOR_MODULE_ABI,
            sizeof(endorphin_motor_api),&endorphin_motor_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_RECOVERY_PROBE_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_RECOVERY_PROBE_MODULE_ABI,
            sizeof(recovery_probe_api),&recovery_probe_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_RAGDOLL_AUDIT_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_RAGDOLL_AUDIT_MODULE_ABI,
            sizeof(ragdoll_audit_api),&ragdoll_audit_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_FIXED_CALLBACK_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_FIXED_CALLBACK_MODULE_ABI,
            sizeof(fixed_callback_api),&fixed_callback_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_RAGDOLL_STEP_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_RAGDOLL_STEP_MODULE_ABI,
            sizeof(endorphin_step_api),&endorphin_step_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_RAGDOLL_CONTACT_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_RAGDOLL_CONTACT_MODULE_ABI,
            sizeof(endorphin_contact_api),&endorphin_contact_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_RAGDOLL_GEOMETRY_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_RAGDOLL_GEOMETRY_MODULE_ABI,
            sizeof(endorphin_geometry_api),&endorphin_geometry_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_ACTIVE_RAGDOLL_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_ACTIVE_RAGDOLL_MODULE_ABI,
            sizeof(endorphin_active_api),&endorphin_active_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_RAGDOLL_DYNAMICS_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_RAGDOLL_DYNAMICS_MODULE_ABI,
            sizeof(endorphin_dynamics_api),&endorphin_dynamics_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_RAGDOLL_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_RAGDOLL_MODULE_ABI,
            sizeof(endorphin_ragdoll_api),&endorphin_ragdoll_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_TERRAIN_SURFACE_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_TERRAIN_SURFACE_MODULE_ABI,
            sizeof(terrain_surface_api),&terrain_surface_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_TERRAIN_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_TERRAIN_MODULE_ABI,
            sizeof(terrain_api),&terrain_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_AI_MOTOR_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_AI_MOTOR_MODULE_ABI,
            sizeof(ai_motor_api),&ai_motor_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_ROOT_MOTION_MODULE_ABI) {
        static NorthStarModule const extension{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_ROOT_MOTION_MODULE_ABI,
            sizeof(root_motion_api),&root_motion_api,last_error};
        return northstarcpp::module_provider::match(
            extension,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_CHARACTER_MODULE_ABI) {
        static NorthStarModule const extension{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_CHARACTER_MODULE_ABI,
            sizeof(character_api),&character_api,last_error};
        return northstarcpp::module_provider::match(
            extension,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_VEHICLE_FRAME_MODULE_ABI) {
        static NorthStarModule const extension{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_VEHICLE_FRAME_MODULE_ABI,
            sizeof(vehicle_frame_api),&vehicle_frame_api,last_error};
        return northstarcpp::module_provider::match(extension,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_IMPACTS_MODULE_ABI) {
        static NorthStarModule const extension{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_IMPACTS_MODULE_ABI,
            sizeof(impacts_api),&impacts_api,last_error};
        return northstarcpp::module_provider::match(extension,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_VEHICLE_OCCUPANTS_MODULE_ABI) {
        static NorthStarModule const extension{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_VEHICLE_OCCUPANTS_MODULE_ABI,
            sizeof(vehicle_occupants_api),&vehicle_occupants_api,last_error};
        return northstarcpp::module_provider::match(extension,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_VEHICLE_MODULE_ABI) {
        static NorthStarModule const extension{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_VEHICLE_MODULE_ABI,
            sizeof(vehicle_api),&vehicle_api,last_error};
        return northstarcpp::module_provider::match(extension,host,capability,version);
    }
    if (version == NORTHSTARCPP_PHYSICS_SURFACE_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_SURFACE_MODULE_ABI,
            sizeof(surface_api),&surface_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if (version == NORTHSTARCPP_PHYSICS_CHANNELS_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_CHANNELS_MODULE_ABI,
            sizeof(channels_api),&channels_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if (version == NORTHSTARCPP_PHYSICS_COOKED_HULLS_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_PHYSICS,"Jolt","5.6.0",
            NORTHSTARCPP_PHYSICS_COOKED_HULLS_MODULE_ABI,
            sizeof(cooked_hulls_api),&cooked_hulls_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if (version == NORTHSTARCPP_PHYSICS_BODY_MATERIAL_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_BODY_MATERIAL_MODULE_ABI,
            sizeof(body_material_api),&body_material_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if (version == NORTHSTARCPP_PHYSICS_RESPONSE_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_PHYSICS,"Jolt","5.6.0",
            NORTHSTARCPP_PHYSICS_RESPONSE_MODULE_ABI,
            sizeof(response_api),&response_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if (version == NORTHSTARCPP_PHYSICS_MESH_MODULE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_PHYSICS,"Jolt","5.6.0",
            NORTHSTARCPP_PHYSICS_MESH_MODULE_ABI,sizeof(mesh_api),&mesh_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if (version == NORTHSTARCPP_PHYSICS_COLLIDER_MODULE_ABI) {
        static NorthStarModule const extension{sizeof(NorthStarModule), NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_PHYSICS, "Jolt", "5.6.0",
            NORTHSTARCPP_PHYSICS_COLLIDER_MODULE_ABI, sizeof(collider_api),
            &collider_api, last_error};
        return northstarcpp::module_provider::match(extension, host, capability, version);
    }
    if (version == NORTHSTARCPP_PHYSICS_BODY_ORIENTATION_MODULE_ABI) {
        static NorthStarModule const extension{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_BODY_ORIENTATION_MODULE_ABI,
            sizeof(body_orientation_api),&body_orientation_api,last_error};
        return northstarcpp::module_provider::match(extension,host,capability,version);
    }
    if (version == NORTHSTARCPP_PHYSICS_RUNTIME_MODULE_ABI) {
        static NorthStarModule const extension{sizeof(NorthStarModule), NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_PHYSICS, "Jolt", "5.6.0",
            NORTHSTARCPP_PHYSICS_RUNTIME_MODULE_ABI, sizeof(runtime_api), &runtime_api, last_error};
        return northstarcpp::module_provider::match(extension, host, capability, version);
    }
    if(version==NORTHSTARCPP_PHYSICS_REBASE_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_PHYSICS,"Jolt","5.6.0",
            NORTHSTARCPP_PHYSICS_REBASE_ABI,sizeof(rebase_api),&rebase_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_SUPPORT_MOTION_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),
            NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_PHYSICS,
            "Jolt","5.6.0",NORTHSTARCPP_PHYSICS_SUPPORT_MOTION_ABI,
            sizeof(support_motion_api),&support_motion_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if(version==NORTHSTARCPP_PHYSICS_CLOCK_ABI) {
        static NorthStarModule const ext{sizeof(NorthStarModule),NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_PHYSICS,"Jolt","5.6.0",
            NORTHSTARCPP_PHYSICS_CLOCK_ABI,sizeof(clock_api),&clock_api,last_error};
        return northstarcpp::module_provider::match(ext,host,capability,version);
    }
    if (version == NORTHSTARCPP_PHYSICS_RESIDENCY_MODULE_ABI) {
        static NorthStarModule const extension{sizeof(NorthStarModule), NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_PHYSICS, "Jolt", "5.6.0",
            NORTHSTARCPP_PHYSICS_RESIDENCY_MODULE_ABI, sizeof(residency_api), &residency_api, last_error};
        return northstarcpp::module_provider::match(extension, host, capability, version);
    }
    return northstarcpp::module_provider::match(module, host, capability, version);
}

extern "C" NORTHSTARCPP_MODULE_EXPORT
NorthStarPhysicsTerrainApi const* northstar_physics_get_terrain_api(
    uint32_t version) {
    return version==NORTHSTARCPP_PHYSICS_TERRAIN_ABI?&terrain_api:nullptr;
}
extern "C" NORTHSTARCPP_MODULE_EXPORT
NorthStarPhysicsSurfaceApi const* northstar_physics_get_surface_api(
    uint32_t version)
{
    return version==NORTHSTARCPP_PHYSICS_SURFACE_ABI ? &surface_api : nullptr;
}

extern "C" NORTHSTARCPP_MODULE_EXPORT
NorthStarPhysicsResidencyApi const* northstar_physics_get_residency_api(
    uint32_t version)
{
    return version==NORTHSTARCPP_PHYSICS_RESIDENCY_ABI ? &residency_api : nullptr;
}

extern "C" NORTHSTARCPP_MODULE_EXPORT
NorthStarPhysicsColliderApi const* northstar_physics_get_collider_api(uint32_t version)
{
    return version==NORTHSTARCPP_PHYSICS_COLLIDER_ABI ? &collider_api : nullptr;
}

extern "C" NORTHSTARCPP_MODULE_EXPORT
NorthStarPhysicsRuntimeApi const* northstar_physics_get_runtime_api(uint32_t version)
{
    return version==NORTHSTARCPP_PHYSICS_RUNTIME_ABI ? &runtime_api : nullptr;
}

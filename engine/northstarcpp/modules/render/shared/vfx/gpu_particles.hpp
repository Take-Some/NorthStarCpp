#pragma once
// NorthStar GPU particles v1: provider-neutral storage/dispatch protocol.
// No D3D12/Vulkan handles cross this boundary. World VFX remains the owner
// of authored emitters; each render provider owns its GPU allocations.
// Shaders: sharedAssets/shaders/vfx/particle_simulate.{hlsl,comp}.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <type_traits>

namespace northstarcpp::render::particles {
inline constexpr std::uint32_t workgroup_size=64;
inline constexpr std::uint32_t max_particles=65536;
inline constexpr std::uint32_t max_emitters=128;
inline constexpr std::uint32_t max_emitted_per_frame=4096;

// std430 and HLSL StructuredBuffer layouts: all four lanes are 32-bit.
// position_age: xyz world position, w age (s).
// velocity_life: xyz velocity (m/s), w lifetime (s).
// visual: x size, y drag, z gravity magnitude, w turbulence.
// metadata: x effect kind, y seed, z emitter ID, w flags.
struct alignas(16) GpuParticle {
    std::array<float,4> position_age{};
    std::array<float,4> velocity_life{};
    std::array<float,4> visual{};
    std::array<std::uint32_t,4> metadata{};
};
struct alignas(16) GpuEmitter {
    std::array<float,4> position_rate{}; // xyz position, w particles/s
    std::array<float,4> velocity_spread{}; // xyz initial velocity, w spread
    std::array<float,4> lifetime_size{}; // x min-life, y max-life, z size, w turbulence
    // x kind, y stable random seed, z stable emitter ID, w planned spawn count
    std::array<std::uint32_t,4> metadata{};
};
struct alignas(16) GpuFrame {
    std::array<float,4> time_wind{}; // delta, total seconds, wind x, wind z
    std::array<float,4> camera_ground{}; // camera xyz, ground height
    // previous particle count, total capacity, number of emitters, flags
    std::array<std::uint32_t,4> counts_flags{};
    std::array<float,4> collision_soft{}; // depth bias, soft range, bounce, reserved
    // Host stores a row-major projection matrix. HLSL uses mul(row,M);
    // GLSL std140 interprets the same bytes as a transposed column-major M.
    std::array<float,16> view_projection{};
};
struct alignas(16) DrawInstancedIndirect {
    std::uint32_t vertex_count=6, instance_count=0;
    std::uint32_t first_vertex=0, first_instance=0;
};
struct GpuDispatchPlan {
    std::array<GpuEmitter,max_emitters> emitters{};
    std::uint32_t emitter_count=0, resident_count=0, spawn_count=0;
    std::uint32_t dropped=0;
    std::uint32_t simulate_groups=0, emit_groups_x=0, emit_groups_y=0;
    std::uint32_t finalize_groups=1;
    bool reset_counters=true;
};
static_assert(sizeof(GpuParticle)==64 && alignof(GpuParticle)==16);
static_assert(sizeof(GpuEmitter)==64 && alignof(GpuEmitter)==16);
static_assert(sizeof(GpuFrame)==128 && alignof(GpuFrame)==16);
static_assert(sizeof(DrawInstancedIndirect)==16);
static_assert(std::is_standard_layout_v<GpuParticle> &&
              std::is_trivially_copyable_v<GpuParticle>);

inline bool finite(float v) noexcept{return std::isfinite(v);}
inline bool valid(GpuEmitter const& e) noexcept {
    auto const& p=e.position_rate; auto const& v=e.velocity_spread;
    auto const& a=e.lifetime_size;
    for(float x:p)if(!finite(x))return false;
    for(float x:v)if(!finite(x))return false;
    for(float x:a)if(!finite(x))return false;
    return p[3]>=0.f && p[3]<=20000.f && v[3]>=0.f && v[3]<=100.f &&
           a[0]>=.01f && a[0]<=a[1] && a[1]<=60.f &&
           a[2]>=.001f && a[2]<=20.f && a[3]>=0.f && a[3]<=20.f &&
           e.metadata[0]>0u && e.metadata[0]<=255u &&
           e.metadata[2]!=0u;
}
inline std::uint32_t groups(std::uint32_t count) noexcept {
    return count/workgroup_size+(count%workgroup_size!=0u);
}
// The planner never allocates on the render thread. Emitter fractional
// progress is keyed by stable ID, independent of editor ordering.
class DispatchPlanner {
public:
    explicit DispatchPlanner(std::uint32_t capacity=max_particles) {
        if(capacity<64u||capacity>max_particles)
            throw std::invalid_argument("GPU particle capacity outside 64..65536");
        capacity_=capacity;
    }
    void reset() noexcept{slots_={};frame_=0;dropped_total_=0;}
    std::uint64_t dropped_total() const noexcept{return dropped_total_;}
    GpuDispatchPlan plan(float dt,std::uint32_t resident,
                         GpuEmitter const* source,std::uint32_t count) {
        if(!finite(dt)||dt<0.f||dt>.25f||
           count>max_emitters||(count && !source)||resident>capacity_)
            throw std::invalid_argument("GPU particle dispatch input invalid");
        GpuDispatchPlan result{};
        result.resident_count=resident;
        result.simulate_groups=groups(resident);
        ++frame_;
        std::uint32_t room=capacity_-resident;
        auto total_allowed=std::min(room,max_emitted_per_frame);
        for(std::uint32_t i=0;i<count;++i) {
            auto const& emitter=source[i];
            if(!valid(emitter))throw std::invalid_argument("GPU emitter malformed");
            for(std::uint32_t j=0;j<i;++j)
                if(source[j].metadata[2]==emitter.metadata[2])
                    throw std::invalid_argument("GPU duplicate emitter ID");
            Slot* state=nullptr;
            for(auto& slot:slots_)
                if(slot.id==emitter.metadata[2]){state=&slot;break;}
            if(!state) {
                for(auto& slot:slots_)
                    if(!slot.id){state=&slot;break;}
            }
            if(!state) {
                state=&*std::min_element(slots_.begin(),slots_.end(),
                    [](Slot const& a,Slot const& b){return a.frame<b.frame;});
                *state={};
            }
            if(state->id!=emitter.metadata[2]) {
                state->id=emitter.metadata[2];state->remainder=0.;
            }
            state->frame=frame_;
            const double requested=state->remainder+
                double(emitter.position_rate[3])*double(dt);
            const auto wanted=static_cast<std::uint32_t>(
                std::min(5001.,std::floor(requested)));
            // Rate remainder is never allowed to grow under overload.
            state->remainder=requested-std::floor(requested);
            const auto allowed=std::min(wanted,total_allowed);
            auto copy=emitter;copy.metadata[3]=allowed;
            result.emitters[result.emitter_count++]=copy;
            result.spawn_count+=allowed;total_allowed-=allowed;
            result.dropped+=wanted-allowed;
        }
        result.emit_groups_x=groups(std::min(max_emitted_per_frame,
            std::max<std::uint32_t>(1u,result.spawn_count)));
        result.emit_groups_y=count;
        dropped_total_+=result.dropped;
        return result;
    }
private:
    struct Slot{std::uint32_t id=0;std::uint64_t frame=0;double remainder=0;};
    std::array<Slot,max_emitters> slots_{};
    std::uint32_t capacity_=max_particles;
    std::uint64_t frame_=0,dropped_total_=0;
};
enum : std::uint32_t {
    collide_ground=1u,collide_depth=2u,paused=4u
};
// Required frame dependency chain (one UAV barrier between stages):
// ClearCounters (count=0, dead=0, rejected=0) ->
// Simulate(existing) -> Emit(new) -> FinalizeIndirect ->
// Vertex/instance shader reads compacted buffer, DrawIndirect(16-byte args).
// On frame completion, output becomes next frame's source via ping-pong.
// A provider MUST NOT claim this extension until dispatch/readback is wired.
} // namespace northstarcpp::render::particles

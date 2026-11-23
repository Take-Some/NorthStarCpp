// NorthStarCpp: cross-subsystem identity/readiness, not a second asset manager.
// AssetStore is CPU/VFS authority, renderer owns GPU fences, Physics owns bodies.
#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <utility>

namespace northstarcpp::core {
enum class ResourceKind : std::uint8_t { scene_cell, mesh, texture, physics_shape, animation };
enum class ResourceDomain : std::uint8_t { cpu, physics, gpu };
struct ResourceHandle final {
    ResourceKind kind=ResourceKind::scene_cell;
    std::uint64_t id=0;
    std::uint64_t generation=0;
    friend bool operator==(ResourceHandle a,ResourceHandle b) noexcept {
        return a.kind==b.kind&&a.id==b.id&&a.generation==b.generation;
    }
    friend bool operator<(ResourceHandle a,ResourceHandle b) noexcept {
        if(a.kind!=b.kind)return a.kind<b.kind;
        if(a.id!=b.id)return a.id<b.id;
        return a.generation<b.generation;
    }
    explicit operator bool() const noexcept{return id!=0 && generation!=0;}
};
struct ResourceReadiness final {
    bool cpu=false,physics=false,gpu=false;
    bool retiring=false;
    // The GPU handle must never be freed before its last in-flight use.
    std::uint64_t retire_after_fence=0;
    std::uint32_t owners=0;
};
class ResourceLifecycleRegistry final {
public:
    ResourceHandle create(ResourceKind kind,std::uint64_t id) {
        if(!id)throw std::invalid_argument("Resource ID cannot be zero");
        const auto key=std::make_pair(kind,id);
        auto& slot=slots_[key];
        if(slot.state)
            throw std::logic_error("Live resource ID already acquired");
        if(slot.generation==UINT64_MAX)
            throw std::overflow_error("Resource handle generation overflow");
        ++slot.generation;
        slot.state=ResourceReadiness{};
        return {kind,id,slot.generation};
    }
    bool owns(ResourceHandle h) const noexcept {
        if(!h)return false;
        auto it=slots_.find({h.kind,h.id});
        return it!=slots_.end()&&it->second.generation==h.generation&&
            it->second.state.has_value();
    }
    ResourceReadiness const* get(ResourceHandle h) const noexcept {
        auto it=slots_.find({h.kind,h.id});
        if(it==slots_.end() || it->second.generation!=h.generation ||
           !it->second.state)return nullptr;
        return &*it->second.state;
    }
    bool acquire(ResourceHandle h) {
        auto* s=mutable_state(h);
        if(!s||s->retiring||s->owners==UINT32_MAX)return false;
        ++s->owners;
        return true;
    }
    bool release(ResourceHandle h) {
        auto* s=mutable_state(h);
        if(!s||!s->owners)return false;
        --s->owners;
        return true;
    }
    bool mark_ready(ResourceHandle h,ResourceDomain domain,bool ready=true) {
        auto* s=mutable_state(h);
        if(!s||s->retiring)return false;
        switch(domain) {
        case ResourceDomain::cpu:s->cpu=ready;break;
        case ResourceDomain::physics:s->physics=ready;break;
        case ResourceDomain::gpu:s->gpu=ready;break;
        }
        return true;
    }
    bool ready(ResourceHandle h,bool cpu,bool physics,bool gpu) const noexcept {
        auto const* s=get(h);
        return s&&!s->retiring&&(!cpu||s->cpu)&&
            (!physics||s->physics)&&(!gpu||s->gpu);
    }
    // Observe the actual last submitted render fence without retiring the
    // resource: an evicting asset may be reacquired before destruction.
    bool note_gpu_use(ResourceHandle h,std::uint64_t submitted_render_fence) {
        auto* s=mutable_state(h);
        if(!s||s->retiring)return false;
        if(submitted_render_fence>s->retire_after_fence)
            s->retire_after_fence=submitted_render_fence;
        return true;
    }
    bool retire(ResourceHandle h,std::uint64_t fence) {
        auto* s=mutable_state(h);
        if(!s)return false;
        s->retiring=true;
        if(fence>s->retire_after_fence)s->retire_after_fence=fence;
        return true;
    }
    // Caller supplies the real provider completed fence. Never guess it
    // from frame number or submitted uploads.
    bool collect(ResourceHandle h,std::uint64_t completed_gpu_fence) {
        auto* s=mutable_state(h);
        if(!s||!s->retiring||s->owners||
           completed_gpu_fence<s->retire_after_fence)return false;
        slots_[{h.kind,h.id}].state.reset();
        return true;
    }
private:
    struct Slot {
        std::uint64_t generation=0;
        std::optional<ResourceReadiness> state;
    };
    ResourceReadiness* mutable_state(ResourceHandle h) noexcept {
        if(!h)return nullptr;
        auto it=slots_.find({h.kind,h.id});
        if(it==slots_.end()||it->second.generation!=h.generation||
           !it->second.state)return nullptr;
        return &*it->second.state;
    }
    std::map<std::pair<ResourceKind,std::uint64_t>,Slot> slots_;
};
} // namespace northstarcpp::core

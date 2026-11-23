// NorthStarCpp: AssetStore CPU streaming -> fence-safe GPU residency.
// Deliberately independent of Vulkan/D3D12 headers. Provider adapters own
// native allocations and copy-queue submissions; this code owns demand,
// lifetime, back-pressure, and GPU fence-safe retirement.
#include <northstarcpp/gpu_asset_residency.hpp>
#include "asset_streaming_sizes.hpp"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace northstarcpp::gpu_streaming {
namespace {
struct Hash {
    std::size_t operator()(Key const& key) const noexcept {
        auto h=std::hash<std::string>{}(key.path);
        return h^(std::size_t(key.kind)*std::size_t(0x9e3779b9u));
    }
};
using TextureRequest=AssetRequest<shared_assets::Texture>;
using MeshRequest=AssetRequest<shared_assets::DrawableResources>;
using ByteRequest=AssetRequest<Bytes>;
using Request=std::variant<std::monostate,TextureRequest,MeshRequest,ByteRequest>;

std::uint64_t decoded_size(Decoded const& source) {
    return std::visit([](auto const& value)->std::uint64_t {
        using T=std::decay_t<decltype(value)>;
        if constexpr(std::is_same_v<T,std::monostate>)
            return 0;
        else if constexpr(std::is_same_v<T,std::shared_ptr<Bytes const>>)
            return value?value->size():0;
        else
            return value?sizeof(*value)+northstarcpp::detail::memory_size(*value):0;
    },source);
}
bool valid_request(Request const& request) {
    return std::visit([](auto const& value) {
        using T=std::decay_t<decltype(value)>;
        if constexpr(std::is_same_v<T,std::monostate>)return false;
        else return bool(value);
    },request);
}
bool ready_request(Request const& request) {
    return std::visit([](auto const& value) {
        using T=std::decay_t<decltype(value)>;
        if constexpr(std::is_same_v<T,std::monostate>)return false;
        else return value.ready();
    },request);
}
Decoded consume(Request const& request) {
    return std::visit([](auto const& value)->Decoded {
        using T=std::decay_t<decltype(value)>;
        if constexpr(std::is_same_v<T,TextureRequest>)
            return value.try_get();
        else if constexpr(std::is_same_v<T,MeshRequest>)
            return value.try_get();
        else if constexpr(std::is_same_v<T,ByteRequest>)
            return value.try_get();
        else return {};
    },request);
}
std::shared_ptr<std::atomic_bool const> epoch(Request const& request) {
    return std::visit([](auto const& value)
        ->std::shared_ptr<std::atomic_bool const> {
        using T=std::decay_t<decltype(value)>;
        if constexpr(std::is_same_v<T,std::monostate>)return {};
        else return value.generation_token();
    },request);
}
void check_budget(Budget const& b) {
    if(!b.gpu_bytes || !b.decode_bytes || !b.upload_bytes_per_frame ||
       !b.uploads_per_frame || b.uploads_per_frame>1024)
        throw std::invalid_argument("Invalid GPU residency budget");
}
}

struct GpuAssetResidencyManager::Impl {
    struct Record {
        Key key;
        AssetPriority priority=AssetPriority::normal;
        Phase phase=Phase::queued;
        std::size_t owners=0;
        std::uint64_t order=0,decoded_bytes=0;
        Request request;
        Decoded decoded;
        std::shared_ptr<std::atomic_bool const> generation;
        UploadTicket ticket;
        std::uint64_t render_fence=0;
        std::string error;
    };
    AssetStore const& store;
    Adapter adapter;
    Budget budget;
    std::unordered_map<Key,Record,Hash> records;
    std::uint64_t sequence=0;
    std::uint64_t last_transfer=0,last_render=0;
    Stats lifetime;

    Impl(AssetStore const& src,Adapter hooks,Budget settings)
        :store(src),adapter(std::move(hooks)),budget(settings) {
        if(!adapter.estimate||!adapter.submit||!adapter.completed_transfer||
           !adapter.completed_render||!adapter.destroy)
            throw std::invalid_argument("GPU residency requires complete provider callbacks");
        check_budget(budget);
    }
    Request start(Key const& key,AssetPriority priority) const {
        switch(key.kind) {
        case Kind::texture: return store.request_texture(key.path,priority);
        case Kind::mesh: return store.request_drawable_resources(key.path,priority);
        case Kind::animation: return store.request_bytes(key.path,priority);
        }
        throw std::invalid_argument("Unknown GPU resource kind");
    }
    void discard_cpu(Record& r) noexcept {
        r.decoded={};
        r.request={};
        r.decoded_bytes=0;
    }
    std::uint64_t allocated() const noexcept {
        std::uint64_t total=0;
        for(auto const& it:records)
            total+=it.second.ticket.bytes;
        return total;
    }
    void begin_evict(Record& r) noexcept {
        if(r.ticket.handle)
            r.phase=Phase::evicting;
        else
            r.phase=Phase::evicted;
        discard_cpu(r);
    }
    void poll_fences() {
        const auto copy=adapter.completed_transfer();
        const auto draw=adapter.completed_render();
        if(copy<last_transfer||draw<last_render)
            throw std::runtime_error("GPU fence progress moved backward");
        last_transfer=copy;last_render=draw;
        for(auto it=records.begin();it!=records.end();) {
            auto& r=it->second;
            if(r.generation&&!r.generation->load(std::memory_order_relaxed) &&
               r.phase!=Phase::evicting && r.phase!=Phase::evicted) {
                ++lifetime.cancelled;
                begin_evict(r);
            }
            if(r.phase==Phase::uploading &&
               r.ticket.transfer_fence<=last_transfer)
                r.phase=r.owners?Phase::resident:Phase::evicting;
            if(r.phase==Phase::evicting &&
               r.ticket.transfer_fence<=last_transfer &&
               r.render_fence<=last_render) {
                // Destruction is the only operation that releases actual VRAM.
                // If it fails keep the record for a later safe retry.
                try {
                    adapter.destroy(r.key,r.ticket.handle);
                }catch(std::exception const& e) {
                    r.error=e.what();++it;continue;
                }
                ++lifetime.evicted;
                it=records.erase(it);
                continue;
            }
            if(r.phase==Phase::evicted) {
                it=records.erase(it);
                continue;
            }
            ++it;
        }
    }
    static bool higher(Record const* a,Record const* b) {
        if(a->priority!=b->priority)return a->priority>b->priority;
        return a->order<b->order;
    }
    void update_cpu() {
        // Submit only bounded pending work; no unbounded flood after teleport.
        std::vector<Record*> waiting;
        std::size_t loading=0;
        for(auto& it:records) {
            auto& r=it.second;
            if(r.phase==Phase::loading) {
                ++loading;
                if(!ready_request(r.request))continue;
                try {
                    if(r.generation&&!r.generation->load(std::memory_order_relaxed))
                        throw std::runtime_error("CPU asset mount invalidated");
                    r.decoded=consume(r.request); // ready() checked, never blocks
                    r.decoded_bytes=decoded_size(r.decoded);
                    if(!r.decoded_bytes)
                        throw std::runtime_error("Decoded GPU source is empty");
                    r.phase=Phase::decoded;
                }catch(std::exception const& e) {
                    r.error=e.what();r.phase=Phase::failed;
                    ++lifetime.cpu_failed;discard_cpu(r);
                }
                --loading;
            }
            if(r.phase==Phase::queued)
                waiting.push_back(&r);
        }
        std::sort(waiting.begin(),waiting.end(),higher);
        constexpr std::size_t max_loading=64;
        for(auto* r:waiting) {
            if(loading>=max_loading)break;
            try {
                auto requested=start(r->key,r->priority);
                if(!valid_request(requested))break; // retry when queue drains
                r->generation=epoch(requested);
                r->request=std::move(requested);
                r->phase=Phase::loading;
                ++loading;
            }catch(std::exception const& e) {
                r->error=e.what();r->phase=Phase::failed;
                ++lifetime.cpu_failed;
            }
        }
    }
    void upload_ready() {
        std::vector<Record*> decoded;
        std::uint64_t decoded_total=0;
        for(auto& it:records) {
            auto& r=it.second;
            if(r.phase==Phase::decoded) {
                decoded.push_back(&r);
                decoded_total+=r.decoded_bytes;
            }
        }
        std::sort(decoded.begin(),decoded.end(),higher);
        std::uint64_t submitted_bytes=0;
        std::size_t submitted_count=0;
        for(auto* r:decoded) {
            if(r->phase!=Phase::decoded)continue;
            if(!r->owners) {
                ++lifetime.cancelled;
                begin_evict(*r);
                continue;
            }
            if(r->generation&&!r->generation->load(std::memory_order_relaxed)) {
                ++lifetime.cancelled;begin_evict(*r);continue;
            }
            if(submitted_count>=budget.uploads_per_frame)break;
            if(decoded_total>budget.decode_bytes && submitted_count>0)
                break; // reduce CPU working set without unbounded GPU uploads
            try {
                auto const estimated=adapter.estimate(r->key,r->decoded);
                if(!estimated||estimated>budget.gpu_bytes)
                    throw std::runtime_error("GPU upload exceeds residency budget");
                if(submitted_count &&
                   estimated>budget.upload_bytes_per_frame-submitted_bytes)
                    continue;
                if(estimated>budget.gpu_bytes-std::min(budget.gpu_bytes,allocated()))
                    continue; // unpinned assets need fence-safe retirement first
                const auto ticket=adapter.submit(r->key,r->decoded);
                if(!ticket.handle || !ticket.bytes ||
                   ticket.transfer_fence<last_transfer)
                    throw std::runtime_error("GPU provider returned invalid upload ticket");
                r->ticket=ticket;
                r->phase=Phase::uploading;
                discard_cpu(*r); // contract: provider owns staging bytes
                ++submitted_count;
                submitted_bytes+=estimated;
                ++lifetime.submitted;
                lifetime.upload_bytes+=ticket.bytes;
                if(ticket.bytes>budget.gpu_bytes ||
                   allocated()>budget.gpu_bytes) {
                    r->error="GPU upload exceeded budget after allocation";
                    begin_evict(*r);
                    ++lifetime.gpu_failed;
                }
            }catch(std::exception const& e) {
                // Provider submit must be exception-atomic; it owns cleanup
                // if a native GPU allocation was made before throwing.
                r->error=e.what();r->phase=Phase::failed;
                ++lifetime.gpu_failed;discard_cpu(*r);
            }
        }
    }
};

GpuAssetResidencyManager::GpuAssetResidencyManager(
    AssetStore const& assets,Adapter callbacks,Budget budget)
    :impl_(std::make_unique<Impl>(assets,std::move(callbacks),budget)) {}
GpuAssetResidencyManager::~GpuAssetResidencyManager() {
    // Normally the render owner calls shutdown() after idling its device.
    // Safely reclaim completed allocations even if that explicit step was
    // omitted. Never issue a premature native GPU destruction when a fence
    // is still in flight; such an error needs visible diagnostics.
    try { shutdown(); }
    catch(std::exception const& error) {
        std::fprintf(stderr,
            "[WARN] [engine.assets.gpu] Residency owner destroyed with"
            " pending GPU work: %s\n",error.what());
    }
}

void GpuAssetResidencyManager::acquire(Key key,AssetPriority priority) {
    if(key.path.empty())throw std::invalid_argument("Empty GPU asset key");
    auto& m=*impl_;
    auto it=m.records.find(key);
    if(it!=m.records.end()) {
        auto& r=it->second;
        if(r.owners==std::numeric_limits<std::size_t>::max())
            throw std::overflow_error("GPU asset reference count overflow");
        ++r.owners;++m.lifetime.deduplicated;
        if(priority>r.priority) {
            // Promotion must not replace a valid pending handle with an
            // empty handle when the global streaming queue is saturated.
            if(r.phase==Phase::loading) {
                auto upgraded=m.start(key,priority);
                if(valid_request(upgraded)) {
                    r.generation=epoch(upgraded);
                    r.request=std::move(upgraded);
                }
            }
            r.priority=priority;
        }
        if(r.phase==Phase::evicting)
            r.phase=r.ticket.transfer_fence<=m.last_transfer?
                Phase::resident:Phase::uploading;
        if(r.phase==Phase::failed) {
            r.error.clear();r.phase=Phase::queued;
        }
        return;
    }
    Impl::Record r;
    r.key=std::move(key);
    r.priority=priority;
    r.owners=1;
    r.order=++m.sequence;
    m.records.emplace(r.key,std::move(r));
}
void GpuAssetResidencyManager::release(Key const& key) {
    auto& m=*impl_;
    auto it=m.records.find(key);
    if(it==m.records.end()||it->second.owners==0)
        throw std::invalid_argument("Releasing an unowned GPU asset");
    auto& r=it->second;
    if(--r.owners==0) {
        ++m.lifetime.cancelled;
        m.begin_evict(r);
    }
}
void GpuAssetResidencyManager::mark_used(Key const& key,std::uint64_t fence) {
    auto& m=*impl_;
    auto const it=m.records.find(key);
    if(it==m.records.end()||it->second.phase!=Phase::resident ||
       !it->second.owners || fence<m.last_render ||
       fence<it->second.render_fence)
        throw std::invalid_argument("Cannot use nonresident/stale GPU resource");
    it->second.render_fence=fence;
}
void GpuAssetResidencyManager::tick() {
    auto& m=*impl_;
    ++m.lifetime.frames;
    m.poll_fences();
    m.update_cpu();
    m.upload_ready();
}
void GpuAssetResidencyManager::set_budget(Budget b) {
    check_budget(b);impl_->budget=b;
}
Status GpuAssetResidencyManager::status(Key const& key) const {
    auto const it=impl_->records.find(key);
    if(it==impl_->records.end())return {};
    auto const& r=it->second;
    return {r.phase,r.phase==Phase::resident?r.ticket.handle:0,
            r.ticket.transfer_fence,r.render_fence,r.error,r.owners};
}
bool GpuAssetResidencyManager::reconcile_lifecycle(
    Key const& key,core::ResourceHandle h,
    core::ResourceLifecycleRegistry& registry) const {
    if(!registry.owns(h))return false;
    const auto expected=key.kind==Kind::mesh?core::ResourceKind::mesh:
        key.kind==Kind::texture?core::ResourceKind::texture:
        core::ResourceKind::animation;
    if(h.kind!=expected)return false;
    const auto source=status(key);
    const auto domain=core::ResourceDomain::gpu;
    if(source.phase==Phase::resident && source.handle && source.owners) {
        // ResidencyManager transitions to resident only after the real
        // transfer fence completes. It owns the actual GPU allocation.
        return registry.note_gpu_use(h,source.render_fence) &&
               registry.mark_ready(h,domain,true);
    }
    if(source.phase==Phase::evicting) {
        // Do not retire yet: a consumer may reacquire this key before its
        // allocation is freed. Fence tracking remains monotonic.
        return registry.note_gpu_use(h,source.render_fence) &&
               registry.mark_ready(h,domain,false);
    }
    if(source.phase==Phase::evicted) {
        // Missing record means the manager already retired transfer + render
        // fences, destroyed native GPU resource, and removed its ownership.
        if(!registry.retire(h,0))return false;
        (void)registry.collect(h,impl_->adapter.completed_render());
        return true;
    }
    // Queued, decoding, upload-in-flight or failed: a GPU handle is NOT
    // independently renderable.
    return registry.mark_ready(h,domain,false);
}
Stats GpuAssetResidencyManager::stats() const noexcept {
    auto result=impl_->lifetime;
    for(auto const& it:impl_->records) {
        auto const& r=it.second;
        switch(r.phase) {
        case Phase::queued:++result.queued;break;
        case Phase::loading:++result.loading;break;
        case Phase::decoded:++result.decoded;break;
        case Phase::uploading:++result.uploading;break;
        case Phase::resident:++result.resident;break;
        case Phase::evicting:++result.evicting;break;
        default:break;
        }
        result.gpu_bytes+=r.ticket.bytes;
        result.decoded_bytes+=r.decoded_bytes;
        if(r.phase==Phase::evicting)result.pending_release_bytes+=r.ticket.bytes;
    }
    return result;
}
void GpuAssetResidencyManager::shutdown() {
    auto& m=*impl_;
    const auto copy=m.adapter.completed_transfer();
    const auto draw=m.adapter.completed_render();
    if(copy<m.last_transfer||draw<m.last_render)
        throw std::runtime_error("GPU device timeline reset during shutdown");
    for(auto const& it:m.records) {
        auto const& r=it.second;
        if(r.ticket.handle &&
           (r.ticket.transfer_fence>copy||r.render_fence>draw))
            throw std::runtime_error("GPU not idle: cannot safely destroy assets");
    }
    for(auto& it:m.records)
        if(it.second.ticket.handle)
            m.adapter.destroy(it.first,it.second.ticket.handle);
    m.records.clear();
}
} // namespace northstarcpp::gpu_streaming

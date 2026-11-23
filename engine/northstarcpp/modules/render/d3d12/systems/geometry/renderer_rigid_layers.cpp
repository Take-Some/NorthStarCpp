// Native D3D12 multilayered rigid rendering. Each source layer remains an
// independent GPU texture-array slice. Colors, UVs, masks and PBR factors
// are evaluated per pixel and can differ between geometry instances.
#include "renderer_private.hpp"
#include "layer_upload_batch.hpp"
#include <northstarcpp/render_material_layers_api.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <stdexcept>
#include <vector>

namespace northstarcpp::render::d3d12::detail {
namespace {
static_assert(sizeof(NorthStarMaterialLayerParams)==64u);
std::uint64_t fingerprint(NorthStarMaterialLayerTextureArray const& a,
                          DXGI_FORMAT format) {
    std::uint64_t h=14695981039346656037ull;
    auto mix=[&](std::uint64_t n){h=(h^n)*1099511628211ull;};
    mix(a.width);mix(a.height);mix(a.slices);mix(unsigned(format));
    mix(a.data_bytes);
    // This is a hash-table lookup accelerator, NOT a content-identity
    // certificate. A matching key is ALWAYS verified by exact full memcmp.
    // Reading every byte of a 160 MiB native array cost ~16 ms CPU before
    // staging even started. Cover the first/last bytes and evenly sample
    // 128 words across the entire payload instead, independent of size.
    // A collision merely scans more candidate arrays; it cannot bind the
    // wrong texture. Small arrays still hash all their contents.
    if(auto const* legacy=std::getenv("NORTHSTARCPP_QA_FULL_LAYER_HASH");
       legacy && legacy[0]=='1') {
        for(std::uint64_t i=0;i<a.data_bytes;i+=sizeof(std::uint64_t)) {
            std::uint64_t word=0;
            std::memcpy(&word,a.rgba8+i,
                static_cast<std::size_t>(std::min<std::uint64_t>(
                    sizeof(std::uint64_t),a.data_bytes-i)));
            mix(word);
        }
        return h;
    }
    constexpr std::uint64_t samples=128;
    const auto count=std::min<std::uint64_t>(
        samples,(a.data_bytes+sizeof(std::uint64_t)-1)/
                sizeof(std::uint64_t));
    for(std::uint64_t sample=0;sample<count;++sample) {
        const auto offset=count==1?0:
            (a.data_bytes-std::min<std::uint64_t>(a.data_bytes,8u))*
             sample/(count-1);
        const auto bytes=std::min<std::uint64_t>(sizeof(std::uint64_t),
                                                a.data_bytes-offset);
        std::uint64_t word=0;
        std::memcpy(&word,a.rgba8+offset,static_cast<std::size_t>(bytes));
        mix(word);
    }
    return h;
}
void validate(NorthStarMaterialLayerTextureArray const& a) {
    if(!a.rgba8 || a.width<1 || a.height<1 ||
       a.width>D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
       a.height>D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
       a.slices<1 || a.slices>D3D12_REQ_TEXTURE2D_ARRAY_AXIS_DIMENSION ||
       std::uint64_t(a.width)*a.height*a.slices*4ull!=a.data_bytes)
        throw std::invalid_argument("Malformed native GPU layer texture array");
}
void validate(NorthStarMaterialLayerParams const& p) {
    for(float x:p.base_color)
        if(!std::isfinite(x)||x<0.f||x>1.f)
            throw std::invalid_argument("Invalid GPU layer color");
    for(unsigned i=0;i<3;++i)
        if(!std::isfinite(p.factors[i])||p.factors[i]<0.f||p.factors[i]>1.f)
            throw std::invalid_argument("Invalid GPU layer factor");
    for(float x:p.uv)
        if(!std::isfinite(x)||std::abs(x)>4096.f)
            throw std::invalid_argument("Invalid GPU layer UV");
    if(p.uv[0]==0.f || p.uv[1]==0.f ||
       p.flags[0]>=4 || p.flags[1]>NORTHSTARCPP_MATERIAL_BLEND_MULTIPLY)
        throw std::invalid_argument("Invalid GPU layer mask/blend");
}
bool compatible(LayeredRigidDraw const& a,LayeredRigidDraw const& b) {
    return a.mesh_key==b.mesh_key &&
        a.first_index==b.first_index && a.index_count==b.index_count &&
        a.layers.size()==b.layers.size() && a.arrays==b.arrays;
}
 } // namespace

std::uint64_t layered_texture_fingerprint(
    NorthStarMaterialLayerTextureArray const& src,DXGI_FORMAT format) {
    return fingerprint(src,format);
}

void RendererState::clear_layered_rigid() {
    layered_draws.clear();
    layered_groups.clear();
    layered_prewarm_jobs.clear();
    layered_prewarm_epoch=0;
    layered_prewarm_submitted_bytes=0;
    layered_array_cache.clear();
    layered_source_cache.clear();
    layered_srvs.Reset();
    layered_worlds_gpu.Reset();
    layered_params_gpu.Reset();
    layered_constants_gpu.Reset();
    layered_worlds_bytes=layered_params_bytes=layered_constants_bytes=nullptr;
    layered_world_capacity=layered_param_capacity=layered_group_capacity=0;
    layered_srv_capacity=0;
    layered_submission_epoch=0;
    layered_v2_assembling=false;
    // Called after clear_rigid_meshes() has flushed and waited for the queue.
    // All staging memory can now be released without racing the GPU.
    layered_upload_slots.clear();
    layered_idle_staging.clear();
    layered_idle_staging_bytes=0;
}

void RendererState::set_rigid_layer_instances(
    NorthStarRigidLayerInstance const* source,UINT count) {
    if(count && !source)
        throw std::invalid_argument("Null GPU layered rigid sources");
    // Only a completed GPU fence can return a staging heap to the bounded
    // idle pool. No queued copy can still reference these allocations.
    constexpr std::uint64_t idle_staging_budget=256ull*1024ull*1024ull;
    // Disabled by default: the 256 MiB idle pool reduced staging allocation
    // cost but increased driver allocation latency / 1% low on the QA GPU.
    // Keep the fence-safe experimental implementation for hardware A/B.
    const auto* pool_optin=std::getenv("NORTHSTARCPP_ENABLE_LAYER_STAGING_POOL");
    const bool reuse_staging=pool_optin && pool_optin[0]=='1' &&
        !std::getenv("NORTHSTARCPP_QA_DISABLE_LAYER_STAGING_REUSE");
    const auto reclaim_completed_uploads=[&]() {
        const auto completed=fence->GetCompletedValue();
        for(auto& slot:layered_upload_slots) {
            if(!slot.fence_ticket || completed<slot.fence_ticket)continue;
            if(reuse_staging) {
                for(auto& resource:slot.staging) {
                    const auto bytes=resource->GetDesc().Width;
                    if(bytes<=idle_staging_budget &&
                       layered_idle_staging_bytes<=idle_staging_budget-bytes) {
                        layered_idle_staging.push_back({
                            std::move(resource),bytes,layered_submission_epoch});
                        layered_idle_staging_bytes+=bytes;
                    }
                }
            }
            slot.staging.clear();
            slot.fence_ticket=0;
        }
        // Idle staging memory is a cache, never a permanent GPU residency
        // allocation. Reclaim stale upload heaps even on non-layered frames.
        if(layered_submission_epoch%128u==0) {
            for(auto it=layered_idle_staging.begin();
                it!=layered_idle_staging.end();) {
                if(layered_submission_epoch>it->last_submission+240u) {
                    layered_idle_staging_bytes-=it->bytes;
                    it=layered_idle_staging.erase(it);
                } else ++it;
            }
        }
    };
    reclaim_completed_uploads();
    // Always invalidate the previous v2 frame through the existing v1 API.
    // Plain materials still use the unchanged five-SRV pipeline.
    std::vector<NorthStarRigidInstance> plain;
    plain.reserve(count);
    for(UINT i=0;i<count;++i)
        if(!source[i].stack || !source[i].stack->layer_count)
            plain.push_back(source[i].rigid);
    // Keep the previous layered GPU state while updating V2's plain subset.
    layered_v2_assembling=true;
    try {
        set_rigid_instances(plain.empty()?nullptr:plain.data(),
            static_cast<UINT>(plain.size()));
    } catch(...) {
        layered_v2_assembling=false;
        throw;
    }
    layered_v2_assembling=false;
    ++layered_submission_epoch;
    // Evict cold residency when streaming changes the visible material set.
    // Only cache-owned arrays are eligible; wait on the GPU fence before
    // releasing resources that may have been used by the previous frame.
    const auto retire_cold_arrays=[&]() {
        constexpr std::uint64_t frames_before_eviction=120;
        for(auto it=layered_array_cache.begin();it!=layered_array_cache.end();) {
            auto const& array=it->second;
            if(array.use_count()==1 &&
               layered_submission_epoch>array->last_used_submission &&
               layered_submission_epoch-array->last_used_submission>
                    frames_before_eviction)
                it=layered_array_cache.erase(it);
            else ++it;
        }
        // Do not retain stale pointer identities across material reloads.
        for(auto it=layered_source_cache.begin();it!=layered_source_cache.end();) {
            if(it->second.expired())it=layered_source_cache.erase(it);
            else ++it;
        }
    };
    if(count==plain.size()) {
        layered_draws.clear();
        layered_groups.clear();
        // Do not force a GPU wait or reset command lists on frames without
        // any multilayered draws. Periodic retirement is sufficient.
        if(layered_submission_epoch%64u==0) {
            wait();
            retire_cold_arrays();
        }
        return;
    }
    // Validate the entire transaction BEFORE recording any GPU upload.
    // Otherwise one malformed late mask/override may leave an open command
    // list and break the next valid submission (WARP regression).
    std::uint64_t checked_params=0;
    for(UINT i=0;i<count;++i) {
        auto const& input=source[i];
        if(!input.stack || !input.stack->layer_count)continue;
        auto const& stack=*input.stack;
        const auto mesh=rigid_meshes.find(input.rigid.mesh_key);
        if(mesh==rigid_meshes.end() || !input.rigid.index_count ||
           input.rigid.index_count%3 ||
           input.rigid.first_index>mesh->second.index_count ||
           input.rigid.index_count>
               mesh->second.index_count-input.rigid.first_index)
            throw std::invalid_argument("Unknown native layered rigid mesh/range");
        if(stack.layer_count>2048 || !stack.params ||
           (input.overrides && input.override_count!=stack.layer_count) ||
           (!input.overrides && input.override_count!=0) ||
           checked_params+stack.layer_count>UINT32_MAX)
            throw std::invalid_argument("Malformed native layered material stack");
        checked_params+=stack.layer_count;
        for(float transform:input.rigid.world)
            if(!std::isfinite(transform)||std::abs(transform)>1.e7f)
                throw std::invalid_argument("Invalid native layered world matrix");
        const auto* params=input.overrides?input.overrides:stack.params;
        for(UINT j=0;j<stack.layer_count;++j)validate(params[j]);
        for(unsigned slot=0;slot<NORTHSTARCPP_MATERIAL_LAYER_TEXTURE_SLOTS;++slot) {
            if(stack.textures[slot].slices!=stack.layer_count)
                throw std::invalid_argument("Inconsistent GPU multilayer slices");
            validate(stack.textures[slot]);
        }
    }
    std::vector<LayeredRigidDraw> next;
    next.reserve(count-plain.size());
    struct Pending {
        std::uint64_t fingerprint_key=0;
        std::shared_ptr<LayeredGpuArray> gpu;
        ComPtr<ID3D12Resource> staging;
        std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> layouts;
        std::vector<UINT> row_counts;
        std::vector<UINT64> row_sizes;
    };
    std::vector<Pending> pending;
    // Reuse identical array bytes within this synchronous ABI call.
    std::unordered_map<const void*,
        std::array<std::shared_ptr<LayeredGpuArray>,6>> submission_arrays;
    std::uint64_t total_params=0;
    std::uint64_t transient_staging_bytes=0;
    std::uint64_t uploaded_rgba_bytes=0;
    std::uint64_t staging_reused_bytes=0;
    std::uint32_t submitted_copy_batches=0;
    // Signal after the last OLD frame, before issuing any new texture
    // copies. Mutable single-buffered instance matrices/descriptors must
    // await only this old-frame ticket, NOT the new texture-upload fences.
    // Both signals and copies are ordered on the same direct queue.
    const auto previous_frame_ticket=++fence_value;
    check(queue->Signal(fence.Get(),previous_frame_ticket),
        "Signal previous layered frame");
    // Only retired staging allocations and copy command allocators can be
    // recycled. This does not block the frame for normal GPU uploads.
    // All newly uploaded rigid mesh VB/IB copies must precede material
    // texture uploads and frame draws on the same DIRECT queue.
    flush_rigid_uploads();
    reclaim_completed_uploads();
    // Eviction is safe only when the previously submitted queue work has
    // finished. Never wait for an otherwise idle periodic cache sweep.
    if(layered_submission_epoch%64u==0 &&
       fence->GetCompletedValue()>=fence_value)
        retire_cold_arrays();

    constexpr std::size_t max_upload_slots=12;
    LayeredUploadSlot* upload_slot=nullptr;
    bool upload_commands_ready=false;
    struct AbortUnsubmittedLayerCopy {
        bool& recording;
        LayeredUploadSlot*& slot;
        ~AbortUnsubmittedLayerCopy() noexcept {
            // A non-D3D allocation error can occur mid-upload; close the
            // unsubmitted list before its allocator is selected again.
            // No staging bytes escape because the command was not queued.
            if(recording && slot && slot->commands)
                (void)slot->commands->Close();
        }
    } abort_on_error{upload_commands_ready,upload_slot};
    const auto begin_upload_commands=[&]() {
        if(upload_commands_ready)return;
        reclaim_completed_uploads();
        // Reuse a retired command allocator, or create another in-flight
        // slot. Only exceed the maximum after waiting for the oldest copy.
        std::size_t chosen=layered_upload_slots.size();
        for(std::size_t i=0;i<layered_upload_slots.size();++i)
            if(!layered_upload_slots[i].fence_ticket) {
                chosen=i;
                break;
            }
        if(chosen==layered_upload_slots.size()) {
            if(layered_upload_slots.size()<max_upload_slots) {
                layered_upload_slots.emplace_back();
            } else {
                auto oldest=std::min_element(layered_upload_slots.begin(),
                    layered_upload_slots.end(),[](auto const& x,auto const& y){
                        return x.fence_ticket<y.fence_ticket;
                    });
                wait_for_fence(oldest->fence_ticket);
                chosen=static_cast<std::size_t>(
                    oldest-layered_upload_slots.begin());
                oldest->staging.clear();
                oldest->fence_ticket=0;
            }
        }
        auto& slot=layered_upload_slots[chosen];
        if(!slot.allocator) {
            check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                  IID_PPV_ARGS(&slot.allocator)),
                  "Create async layer copy allocator");
            check(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,
                  slot.allocator.Get(),nullptr,IID_PPV_ARGS(&slot.commands)),
                  "Create async layer copy list");
        } else {
            check(slot.allocator->Reset(),
                  "Reset retired async layer copy allocator");
            check(slot.commands->Reset(slot.allocator.Get(),nullptr),
                  "Reset retired async layer copy list");
        }
        upload_slot=&slot;
        upload_commands_ready=true;
    };
    // Submit each bounded batch once. Retain all staging allocations until
    // the fence completes, but do not synchronously wait for that fence:
    // subsequent GPU draws use the same DIRECT queue and therefore observe
    // the texture transitions in order.
    const auto flush_upload_batch=[&](bool /*reopen*/) {
        if(!upload_commands_ready)return;
        check(upload_slot->commands->Close(),"Close async layer copy batch");
        if(!pending.empty()) {
            // Establish all CPU staging lifetime guarantees before the queue
            // can execute. An allocation exception after submission must not
            // destroy the upload buffers while CopyTextureRegion uses them.
            upload_slot->staging.reserve(
                upload_slot->staging.size()+pending.size());
            layered_array_cache.reserve(
                layered_array_cache.size()+pending.size());
            for(auto& uploaded:pending)
                upload_slot->staging.push_back(std::move(uploaded.staging));
            ID3D12CommandList* lists[]{upload_slot->commands.Get()};
            queue->ExecuteCommandLists(1,lists);
            const auto ticket=++fence_value;
            upload_slot->fence_ticket=ticket;
            check(queue->Signal(fence.Get(),ticket),
                "Signal async layer copy batch");
            ++submitted_copy_batches;
            // Controlled comparison of GPU fence completion inside the CPU
            // render call versus the new asynchronous same-queue path.
            if(auto* legacy=std::getenv("NORTHSTARCPP_QA_SYNC_LAYERED_UPLOAD");
               legacy && legacy[0]=='1') {
                wait_for_fence(ticket);
                upload_slot->staging.clear();
                upload_slot->fence_ticket=0;
            }
            for(auto& uploaded:pending) {
                // This ticket belongs to the actual GPU copies, not the
                // CPU-side cache insertion. Later readiness queries must
                // wait for it before publishing a sector as GPU-resident.
                uploaded.gpu->gpu_ready_fence=ticket;
                // Shader-visible cache entries may be referenced before
                // their copy completes because draw commands are queued on
                // the same DIRECT queue, strictly after these copies.
                layered_array_cache.emplace(uploaded.fingerprint_key,
                                            uploaded.gpu);
            }
            pending.clear();
        }
        transient_staging_bytes=0;
        upload_commands_ready=false;
        upload_slot=nullptr;
    };
    const auto array_texture=[&](NorthStarMaterialLayerTextureArray const& src,
                                 unsigned slot)->std::shared_ptr<LayeredGpuArray> {
        validate(src);
        const auto format=(slot==0 || slot==4)?
            DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:DXGI_FORMAT_R8G8B8A8_UNORM;
        auto& memo=submission_arrays[src.rgba8][slot];
        if(memo && memo->format==format && memo->width==src.width &&
           memo->height==src.height && memo->slices==src.slices) {
            memo->last_used_submission=layered_submission_epoch;
            return memo;
        }
        // Persistent weak pointer index: most static city materials submit
        // the same immutable byte spans every frame. Exact memcmp protects
        // hot reload, allocator pointer reuse, and in-place authoring edits.
        // In the common case this avoids hashing gigabytes of textures.
        auto by_pointer=layered_source_cache.find(src.rgba8);
        if(by_pointer!=layered_source_cache.end()) {
            auto resident=by_pointer->second.lock();
            if(resident && resident->format==format &&
               resident->width==src.width && resident->height==src.height &&
               resident->slices==src.slices &&
               resident->source_bytes==src.data_bytes &&
               ((std::getenv("NORTHSTARCPP_RIGID_STATIC_TEXTURES") &&
                 std::getenv("NORTHSTARCPP_RIGID_STATIC_TEXTURES")[0]=='1') ||
                std::memcmp(resident->bytes(),src.rgba8,
                           static_cast<std::size_t>(src.data_bytes))==0)) {
                memo=std::move(resident);
                memo->last_used_submission=layered_submission_epoch;
                return memo;
            }
            layered_source_cache.erase(by_pointer);
        }
        const bool qa_layer_cpu=std::getenv("NORTHSTARCPP_QA_LAYER_UPLOAD_CPU")!=nullptr;
        const auto time_hash=std::chrono::steady_clock::now();
        auto const key=fingerprint(src,format);
        for(auto const& in_flight:pending) {
            auto const& candidate=*in_flight.gpu;
            if(in_flight.fingerprint_key==key &&
               candidate.width==src.width && candidate.height==src.height &&
               candidate.slices==src.slices && candidate.format==format &&
               candidate.source_bytes==src.data_bytes &&
               std::memcmp(candidate.bytes(),src.rgba8,
                           static_cast<std::size_t>(src.data_bytes))==0) {
                memo=in_flight.gpu;
                layered_source_cache[src.rgba8]=memo;
                memo->last_used_submission=layered_submission_epoch;
                return memo;
            }
        }
        auto const range=layered_array_cache.equal_range(key);
        for(auto it=range.first;it!=range.second;++it) {
            auto const& candidate=*it->second;
            if(candidate.width==src.width && candidate.height==src.height &&
               candidate.slices==src.slices && candidate.format==format &&
               candidate.source_bytes==src.data_bytes &&
               std::memcmp(candidate.bytes(),src.rgba8,
                           static_cast<std::size_t>(src.data_bytes))==0) {
                memo=it->second;
                layered_source_cache[src.rgba8]=memo;
                memo->last_used_submission=layered_submission_epoch;
                return memo;
            }
        }
        const auto time_create=std::chrono::steady_clock::now();
        // The former 256 MiB accumulated allocation ceiling made legitimate
        // large scenes fail. GPU residency is bounded by real D3D12 allocation
        // capability, not by the number of visible material stacks.
        auto gpu=std::make_shared<LayeredGpuArray>();
        gpu->width=src.width;gpu->height=src.height;gpu->slices=src.slices;
        gpu->format=format;
        gpu->last_used_submission=layered_submission_epoch;
        gpu->source_bytes=src.data_bytes;
        // Immutable sources belong to the project VFS/material cache, which
        // stays alive until clear_rigid_meshes() waits for outstanding GPU
        // frames. Do not duplicate hundreds of MiB on this explicit path.
        // The Editor/default path still owns an exact content snapshot.
        const auto* imm=std::getenv("NORTHSTARCPP_RIGID_STATIC_TEXTURES");
        // Copying the immutable source is available for strict A/B without
        // changing batching, GPU render paths or material validation.
        if(imm && imm[0]=='1' &&
           !std::getenv("NORTHSTARCPP_QA_COPY_LAYER_SOURCE"))
            gpu->immutable_source=src.rgba8;
        else gpu->source.assign(src.rgba8,src.rgba8+src.data_bytes);
        const auto time_gpu_create=std::chrono::steady_clock::now();
        D3D12_RESOURCE_DESC image{};
        image.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        image.Width=src.width;image.Height=src.height;
        image.DepthOrArraySize=static_cast<UINT16>(src.slices);
        image.MipLevels=1;image.Format=format;
        image.SampleDesc.Count=1;
        image.Layout=D3D12_TEXTURE_LAYOUT_UNKNOWN;
        auto heap_gpu=heap(D3D12_HEAP_TYPE_DEFAULT);
        check(device->CreateCommittedResource(&heap_gpu,D3D12_HEAP_FLAG_NONE,
            &image,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,
            IID_PPV_ARGS(&gpu->texture)),"Create native GPU PBR texture array");
        const auto time_staging_create=std::chrono::steady_clock::now();
        // Only a cache miss records an actual GPU copy command list.
        begin_upload_commands();
        Pending upload{};
        upload.fingerprint_key=key;
        upload.gpu=gpu;
        upload.layouts.resize(src.slices);
        upload.row_counts.resize(src.slices);
        upload.row_sizes.resize(src.slices);
        UINT64 staging_bytes=0;
        device->GetCopyableFootprints(&image,0,src.slices,0,
            upload.layouts.data(),upload.row_counts.data(),
            upload.row_sizes.data(),&staging_bytes);
        // 64 MiB is a transient staging WINDOW, not a limit on how many
        // materials may exist in the scene. A single larger texture still
        // uploads on its own, then retires after the fence.
        if(layer_upload::must_flush(transient_staging_bytes,staging_bytes))
            flush_upload_batch(true);
        // A flushed batch owns its old command allocator until completion;
        // subsequent slices record in another retired/new in-flight slot.
        begin_upload_commands();
        if(staging_bytes>std::numeric_limits<std::uint64_t>::max()-
                transient_staging_bytes)
            throw std::overflow_error("Layer staging byte accounting overflow");
        transient_staging_bytes+=staging_bytes;
        // Fence-retired upload buffers can be reused across independent
        // streamed sectors. The best-fit limit avoids occupying a 160 MiB
        // staging allocation with a tiny 256 KiB mask.
        if(reuse_staging) {
            std::size_t best=layered_idle_staging.size();
            std::uint64_t best_size=UINT64_MAX;
            const auto max_fit=std::max<std::uint64_t>(
                4ull*1024ull*1024ull,
                staging_bytes>UINT64_MAX/2u?UINT64_MAX:staging_bytes*2u);
            for(std::size_t i=0;i<layered_idle_staging.size();++i) {
                const auto capacity=layered_idle_staging[i].bytes;
                if(capacity>=staging_bytes && capacity<=max_fit &&
                   capacity<best_size) {
                    best=i;best_size=capacity;
                }
            }
            if(best!=layered_idle_staging.size()) {
                upload.staging=std::move(layered_idle_staging[best].resource);
                layered_idle_staging_bytes-=layered_idle_staging[best].bytes;
                layered_idle_staging[best]=
                    std::move(layered_idle_staging.back());
                layered_idle_staging.pop_back();
                staging_reused_bytes+=staging_bytes;
            }
        }
        if(!upload.staging) {
            auto allocation=memory(staging_bytes);
            auto heap_upload=heap(D3D12_HEAP_TYPE_UPLOAD);
            check(device->CreateCommittedResource(&heap_upload,
                D3D12_HEAP_FLAG_NONE,&allocation,D3D12_RESOURCE_STATE_GENERIC_READ,
                nullptr,IID_PPV_ARGS(&upload.staging)),"Stage layer array upload");
        }
        std::uint8_t* mapped=nullptr;
        check(upload.staging->Map(0,nullptr,reinterpret_cast<void**>(&mapped)),
            "Map staged layer array");
        const auto time_copy=std::chrono::steady_clock::now();
        const auto slice_bytes=std::uint64_t(src.width)*src.height*4ull;
        for(UINT slice=0;slice<src.slices;++slice) {
            auto const& layout=upload.layouts[slice];
            const std::uint8_t* input=src.rgba8+slice*slice_bytes;
            for(UINT y=0;y<src.height;++y)
                std::memcpy(mapped+layout.Offset+
                            std::uint64_t(y)*layout.Footprint.RowPitch,
                            input+std::uint64_t(y)*src.width*4ull,
                            src.width*4ull);
            D3D12_TEXTURE_COPY_LOCATION destination{},staged{};
            destination.pResource=gpu->texture.Get();
            destination.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            destination.SubresourceIndex=slice;
            staged.pResource=upload.staging.Get();
            staged.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            staged.PlacedFootprint=layout;
            upload_slot->commands->CopyTextureRegion(&destination,0,0,0,&staged,nullptr);
        }
        upload.staging->Unmap(0,nullptr);
        const auto time_copy_done=std::chrono::steady_clock::now();
        if(qa_layer_cpu) {
            const auto ms=[](auto a,auto b) {
                return std::chrono::duration<double,std::milli>(b-a).count();
            };
            std::fprintf(stderr,
                "[QA] [render.layer_upload_cpu] mib=%.2f slices=%u"
                " hash_ms=%.3f clone_ms=%.3f gpu_resource_ms=%.3f"
                " staging_alloc_ms=%.3f staging_copy_ms=%.3f\n",
                double(src.data_bytes)/1048576.0,src.slices,
                ms(time_hash,time_create),ms(time_create,time_gpu_create),
                ms(time_gpu_create,time_staging_create),
                ms(time_staging_create,time_copy),ms(time_copy,time_copy_done));
        }
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource=gpu->texture.Get();
        barrier.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_DEST;
        barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        upload_slot->commands->ResourceBarrier(1,&barrier);
        pending.push_back(std::move(upload));
        uploaded_rgba_bytes+=src.data_bytes;
        memo=gpu;
        layered_source_cache[src.rgba8]=gpu;
        return gpu;
    };
    for(UINT i=0;i<count;++i) {
        auto const& input=source[i];
        if(!input.stack || !input.stack->layer_count)continue;
        auto const& stack=*input.stack;
        LayeredRigidDraw draw{};
        draw.mesh_key=input.rigid.mesh_key;draw.entity_id=input.rigid.entity_id;
        draw.first_index=input.rigid.first_index;
        draw.index_count=input.rigid.index_count;
        for(unsigned j=0;j<16;++j) {
            const float v=input.rigid.world[j];
            if(!std::isfinite(v)||std::abs(v)>1.e7f)
                throw std::invalid_argument("Invalid native layered world matrix");
            draw.world[j]=v;
        }
        const auto* params=input.overrides?input.overrides:stack.params;
        draw.layers.assign(params,params+stack.layer_count);
        for(auto const& layer:draw.layers)validate(layer);
        total_params+=stack.layer_count;
        for(unsigned slot=0;slot<NORTHSTARCPP_MATERIAL_LAYER_TEXTURE_SLOTS;++slot) {
            if(stack.textures[slot].slices!=stack.layer_count)
                throw std::invalid_argument("Inconsistent GPU multilayer slices");
            draw.arrays[slot]=array_texture(stack.textures[slot],slot);
        }
        next.push_back(std::move(draw));
    }
    // No command-list work when all layered texture arrays are resident.
    if(upload_commands_ready)flush_upload_batch(false);
    if(uploaded_rgba_bytes &&
       std::getenv("NORTHSTARCPP_TRACE_MULTILAYER_GPU")) {
        std::fprintf(stderr,
            "[INFO] [render.d3d12.multilayer] uploaded=%llu MiB"
            " copy_batches=%u resident_arrays=%zu visible_instances=%zu\n",
            static_cast<unsigned long long>(uploaded_rgba_bytes/(1024u*1024u)),
            submitted_copy_batches,layered_array_cache.size(),next.size());
    }
    if(staging_reused_bytes && std::getenv("NORTHSTARCPP_QA_LAYER_UPLOAD_CPU"))
        std::fprintf(stderr,
            "[QA] [render.layer_staging_reuse] reused_mib=%.2f idle_mib=%.2f"
            " slots=%zu\n",double(staging_reused_bytes)/1048576.0,
            double(layered_idle_staging_bytes)/1048576.0,
            layered_upload_slots.size());
    if(std::getenv("NORTHSTARCPP_QA_GPU_RESIDENCY")) {
        static unsigned qa_residency_frames=0;
        if(++qa_residency_frames<=3u || qa_residency_frames%120u==0u) {
            auto const completed=fence->GetCompletedValue();
            std::size_t ready=0,queued=0;
            std::uint64_t confirmed_bytes=0,pending_bytes=0;
            for(auto const& item:layered_array_cache) {
                auto const& array=*item.second;
                if(array.gpu_ready(completed)) {
                    ++ready;confirmed_bytes+=array.source_bytes;
                } else {
                    ++queued;pending_bytes+=array.source_bytes;
                }
            }
            std::fprintf(stderr,
                "[QA] [render.gpu_layer_residency] frame=%u"
                " completed=%zu pending=%zu completed_mib=%.2f"
                " pending_mib=%.2f completed_fence=%llu\n",
                qa_residency_frames,ready,queued,
                double(confirmed_bytes)/1048576.0,
                double(pending_bytes)/1048576.0,
                static_cast<unsigned long long>(completed));
        }
    }
    if(next.empty())return;
    // Layered-only scenes still need the shared camera CBV. The plain rigid
    // path provisions it only when its v1 instance count is nonzero.
    ensure_material_buffers(0,0);

    // Compatible draw grouping deliberately compares GPU array identity but
    // not per-instance tint/factors/UV: each instance fetches its own values.
    std::stable_sort(next.begin(),next.end(),
        [](LayeredRigidDraw const& a,LayeredRigidDraw const& b) {
            if(a.mesh_key!=b.mesh_key)return a.mesh_key<b.mesh_key;
            if(a.first_index!=b.first_index)return a.first_index<b.first_index;
            if(a.index_count!=b.index_count)return a.index_count<b.index_count;
            for(unsigned slot=0;slot<6;++slot) {
                if(a.arrays[slot]!=b.arrays[slot])
                    return std::less<LayeredGpuArray const*>{}(
                        a.arrays[slot].get(),b.arrays[slot].get());
            }
            return false;
        });
    // No GPU fence wait, descriptor rewrite, or CBV/SRV upload when the
    // visible layered draw set is identical to the previous GPU submission.
    // Every transform, material parameter and texture identity participates.
    const auto* disable_reuse=std::getenv(
        "NORTHSTARCPP_DISABLE_LAYERED_FRAME_REUSE");
    bool same_frame=(!disable_reuse || disable_reuse[0]!='1') &&
        !upload_commands_ready && layered_srvs && layered_worlds_gpu &&
        layered_params_gpu && layered_constants_gpu &&
        next.size()==layered_draws.size();
    if(same_frame) {
        for(std::size_t i=0;i<next.size();++i) {
            auto const& a=next[i];
            auto const& b=layered_draws[i];
            if(a.mesh_key!=b.mesh_key || a.entity_id!=b.entity_id ||
               a.first_index!=b.first_index || a.index_count!=b.index_count ||
               a.arrays!=b.arrays ||
               std::memcmp(a.world,b.world,sizeof(a.world))!=0 ||
               a.layers.size()!=b.layers.size() ||
               std::memcmp(a.layers.data(),b.layers.data(),
                           a.layers.size()*sizeof(NorthStarMaterialLayerParams))!=0) {
                same_frame=false;
                break;
            }
        }
    }
    if(std::getenv("NORTHSTARCPP_QA_LAYERED_REUSE")) {
        static thread_local std::uint64_t calls=0,hits=0;
        ++calls;
        if(same_frame)++hits;
        if(calls<=3 || calls%30u==0)
            std::fprintf(stderr,
                "[QA] [render.layered_reuse] call=%llu reused=%llu"
                " instances=%zu uploaded_mib=%.3f groups_previous=%zu\n",
                static_cast<unsigned long long>(calls),
                static_cast<unsigned long long>(hits),next.size(),
                double(uploaded_rgba_bytes)/1048576.0,layered_groups.size());
    }
    if(same_frame)return;
    // A genuinely changed layered instance submission uses mapped upload
    // resources that may still be referenced by the preceding GPU frame.
    // Do NOT wait for the NEW texture copies: they are queued before the
    // draws and will complete in GPU order without blocking the CPU.
    wait_for_fence(previous_frame_ticket);
    layered_groups.clear();
    std::uint64_t param_cursor=0;
    for(UINT i=0;i<next.size();++i) {
        if(layered_groups.empty() ||
           !compatible(next[i],next[layered_groups.back().representative]))
            layered_groups.push_back({i,0u,i,param_cursor});
        layered_groups.back().instance_count++;
        param_cursor+=next[i].layers.size();
    }
    const auto ensure_upload=[&](ComPtr<ID3D12Resource>& resource,
                                 std::uint8_t*& pointer,
                                 std::size_t& capacity,std::uint64_t bytes,
                                 char const* reason) {
        if(bytes<=capacity && resource)return;
        if(bytes>UINT32_MAX*4ull)
            throw std::length_error("Native GPU multilayer buffer exceeds hardware");
        const auto alloc=std::max<std::uint64_t>(256ull,bytes);
        auto desc=memory(alloc);
        auto upload_heap=heap(D3D12_HEAP_TYPE_UPLOAD);
        resource.Reset();pointer=nullptr;
        check(device->CreateCommittedResource(&upload_heap,
            D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr,IID_PPV_ARGS(&resource)),reason);
        check(resource->Map(0,nullptr,reinterpret_cast<void**>(&pointer)),
            "Map GPU multilayer instance buffer");
        capacity=static_cast<std::size_t>(alloc);
    };
    ensure_upload(layered_worlds_gpu,layered_worlds_bytes,
        layered_world_capacity,next.size()*64ull,"Allocate layered world matrices");
    ensure_upload(layered_params_gpu,layered_params_bytes,
        layered_param_capacity,param_cursor*64ull,"Allocate layered parameters");
    ensure_upload(layered_constants_gpu,layered_constants_bytes,
        layered_group_capacity,layered_groups.size()*256ull,
        "Allocate layered group material constants");
    std::uint64_t offset=0;
    for(auto const& draw:next) {
        const auto id=&draw-&next[0];
        std::memcpy(layered_worlds_bytes+id*64u,draw.world,sizeof(draw.world));
        const auto bytes=draw.layers.size()*sizeof(NorthStarMaterialLayerParams);
        std::memcpy(layered_params_bytes+offset*64u,draw.layers.data(),bytes);
        offset+=draw.layers.size();
    }
    const UINT needed=static_cast<UINT>(layered_groups.size()*6u);
    if(!layered_srvs || needed>layered_srv_capacity) {
        // Heap is recreated only when its descriptor count must grow.
        D3D12_DESCRIPTOR_HEAP_DESC desc{};
        desc.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        desc.NumDescriptors=needed;
        desc.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        layered_srvs.Reset();
        check(device->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&layered_srvs)),
            "Create native layer texture-array descriptor heap");
        layered_srv_capacity=needed;
    }
    auto first=layered_srvs->GetCPUDescriptorHandleForHeapStart();
    for(UINT i=0;i<layered_groups.size();++i) {
        auto const& group=layered_groups[i];
        auto const& draw=next[group.representative];
        MaterialParams params{};
        params.present[1]=static_cast<UINT>(draw.layers.size());
        std::memcpy(layered_constants_bytes+UINT64(i)*256ull,
                    &params,sizeof(params));
        auto handle=first;
        handle.ptr+=SIZE_T(i)*6u*material_descriptor_increment;
        for(unsigned slot=0;slot<6;++slot) {
            auto const& array=*draw.arrays[slot];
            D3D12_SHADER_RESOURCE_VIEW_DESC view{};
            view.Format=array.format;
            view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            view.Texture2DArray.MipLevels=1;
            view.Texture2DArray.ArraySize=array.slices;
            device->CreateShaderResourceView(array.texture.Get(),&view,handle);
            handle.ptr+=material_descriptor_increment;
        }
    }
    layered_draws.swap(next);
}

void RendererState::record_layered_rigid_opaque() {
    if(layered_draws.empty() || !layered_rigid_pipeline)return;
    ID3D12DescriptorHeap* heaps[]{layered_srvs.Get()};
    commands->SetDescriptorHeaps(1,heaps);
    commands->SetGraphicsRootSignature(layered_rigid_signature.Get());
    commands->SetPipelineState(layered_rigid_pipeline.Get());
    commands->SetGraphicsRootConstantBufferView(0,
        material_camera_gpu->GetGPUVirtualAddress());
    commands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    auto const table=layered_srvs->GetGPUDescriptorHandleForHeapStart();
    std::uint64_t drawn=0;
    for(UINT i=0;i<layered_groups.size();++i) {
        auto const& group=layered_groups[i];
        auto const& draw=layered_draws[group.representative];
        auto const& mesh=rigid_meshes.at(draw.mesh_key);
        commands->IASetVertexBuffers(0,1,&mesh.vertex_view);
        commands->IASetIndexBuffer(&mesh.index_view);
        commands->SetGraphicsRootConstantBufferView(1,
            layered_constants_gpu->GetGPUVirtualAddress()+UINT64(i)*256ull);
        commands->SetGraphicsRootShaderResourceView(3,
            layered_worlds_gpu->GetGPUVirtualAddress()+group.first_instance*64ull);
        auto handle=table;
        handle.ptr+=UINT64(i)*6ull*material_descriptor_increment;
        commands->SetGraphicsRootDescriptorTable(4,handle);
        commands->SetGraphicsRootShaderResourceView(5,
            layered_params_gpu->GetGPUVirtualAddress()+group.first_param*64ull);
        commands->DrawIndexedInstanced(draw.index_count,group.instance_count,
                                        draw.first_index,0,0);
        drawn+=std::uint64_t(draw.index_count)*group.instance_count;
    }
    rigid_last_indices+=drawn;
}
void RendererState::record_layered_rigid_shadow(UINT cascade) {
    if(layered_draws.empty() || !layered_rigid_shadow_pipeline)return;
    commands->SetGraphicsRootSignature(layered_rigid_signature.Get());
    commands->SetPipelineState(layered_rigid_shadow_pipeline.Get());
    commands->SetGraphicsRootConstantBufferView(0,
        sun_shadow_constants->GetGPUVirtualAddress()+UINT64(cascade)*256ull);
    commands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    for(auto const& group:layered_groups) {
        auto const& draw=layered_draws[group.representative];
        auto const& mesh=rigid_meshes.at(draw.mesh_key);
        commands->IASetVertexBuffers(0,1,&mesh.vertex_view);
        commands->IASetIndexBuffer(&mesh.index_view);
        commands->SetGraphicsRootShaderResourceView(3,
            layered_worlds_gpu->GetGPUVirtualAddress()+group.first_instance*64ull);
        commands->DrawIndexedInstanced(draw.index_count,group.instance_count,
                                        draw.first_index,0,0);
    }
}
} // namespace northstarcpp::render::d3d12::detail

// Predictive D3D12 native texture upload: row-bounded staging before visibility.
// This API does not submit draws and never substitutes any source material.
#include "renderer_private.hpp"
#include <northstarcpp/render_layer_prewarm_api.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>
#include <tuple>
#include <vector>

namespace northstarcpp::render::d3d12::detail {
namespace {
constexpr std::uint64_t placement=512u;
constexpr std::uint64_t pitch_alignment=256u;
constexpr std::uint64_t default_budget=2ull*1024ull*1024ull;
constexpr std::size_t max_prewarm_jobs=12;
constexpr std::uint64_t active_prewarm_bytes=384ull*1024ull*1024ull;

DXGI_FORMAT pixel_format(UINT slot) {
    return (slot==0u || slot==4u)?
        DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:DXGI_FORMAT_R8G8B8A8_UNORM;
}
void validate(NorthStarLayerPrewarmTexture const& entry) {
    auto const& src=entry.image;
    if(entry.slot>=NORTHSTARCPP_MATERIAL_LAYER_TEXTURE_SLOTS ||
       !src.rgba8 || !src.width || !src.height || !src.slices ||
       src.width>D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
       src.height>D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
       src.slices>D3D12_REQ_TEXTURE2D_ARRAY_AXIS_DIMENSION ||
       std::uint64_t(src.width)*src.height*src.slices*4u!=src.data_bytes)
        throw std::invalid_argument("Invalid predictive GPU multilayer source");
}
bool same_source(NorthStarLayerPrewarmTexture const& a,
                 NorthStarLayerPrewarmTexture const& b) {
    return a.slot==b.slot && a.image.rgba8==b.image.rgba8 &&
           a.image.width==b.image.width &&
           a.image.height==b.image.height &&
           a.image.slices==b.image.slices &&
           a.image.data_bytes==b.image.data_bytes;
}
constexpr std::uint64_t aligned(std::uint64_t n,std::uint64_t unit) {
    return (n+unit-1u)/unit*unit;
}
} // namespace

void RendererState::prewarm_layer_textures(
    NorthStarLayerPrewarmTexture const* sources,UINT count,
    std::uint64_t frame_budget,NorthStarLayerPrewarmStats& stats) {
    if(count && !sources)
        throw std::invalid_argument("Missing layer prewarm texture sources");
    if(stats.struct_size<sizeof(NorthStarLayerPrewarmStats))
        throw std::invalid_argument("Layer prewarm status ABI too small");
    if(!frame_budget)frame_budget=default_budget;
    if(frame_budget<64ull*1024u)
        throw std::invalid_argument("Texture upload budget must be >=64 KiB");
    // Stable immutable source spans are mandatory here. In editor/hot reload
    // mode normal v2 continues to own and validate each live material.
    auto const* immutable=std::getenv("NORTHSTARCPP_RIGID_STATIC_TEXTURES");
    if(!immutable || immutable[0]!='1')
        throw std::invalid_argument("Predictive upload needs pinned immutable sources");
    stats.ready=stats.pending=0;
    stats.submitted_bytes=0;
    stats.upload_budget_bytes=frame_budget;
    // Transactional preflight of every supplied texture.
    for(UINT n=0;n<count;++n)validate(sources[n]);
    ++layered_prewarm_epoch;
    const auto completed=fence->GetCompletedValue();
    // Publish a GPU texture only after the *last* row's transition fence
    // retires. CPU-side cache presence is not proof of GPU readiness.
    for(auto it=layered_prewarm_jobs.begin();
        it!=layered_prewarm_jobs.end();) {
        auto& job=*it;
        // When the visible renderer has already uploaded this exact original
        // array, speculative copies are redundant. Stop staging new rows.
        // Keep the partial GPU destination alive until the LAST copy fence
        // retires, then safely discard it without publishing a duplicate.
        auto existing=layered_source_cache.find(job.input.image.rgba8);
        if(existing!=layered_source_cache.end()) {
            auto direct=existing->second.lock();
            if(direct && direct.get()!=job.gpu.get() &&
               direct->format==pixel_format(job.input.slot) &&
               direct->width==job.input.image.width &&
               direct->height==job.input.image.height &&
               direct->slices==job.input.image.slices &&
               direct->source_bytes==job.input.image.data_bytes &&
               direct->gpu_ready(completed))
                job.cancelled=true;
        }
        if(job.cancelled && completed>=job.upload_fence) {
            it=layered_prewarm_jobs.erase(it);
        } else if(job.final_transition_submitted &&
           completed>=job.upload_fence) {
            auto const format=pixel_format(job.input.slot);
            const auto key=layered_texture_fingerprint(job.input.image,format);
            job.gpu->gpu_ready_fence=job.upload_fence;
            layered_array_cache.emplace(key,job.gpu);
            layered_source_cache[job.input.image.rgba8]=job.gpu;
            it=layered_prewarm_jobs.erase(it);
        } else if(layered_prewarm_epoch>job.last_seen_epoch+240 &&
                  completed>=job.upload_fence) {
            // Prediction abandoned after a camera reversal. In-flight
            // command lists and their staging are independently fence-owned.
            it=layered_prewarm_jobs.erase(it);
        } else ++it;
    }
    // Budget applies to *staging bytes actually copied*, not resident
    // texture totals. Inputs not admitted remain pending, not lost.
    for(UINT n=0;n<count;++n) {
        auto const& src=sources[n];
        validate(src);
        auto found=layered_source_cache.find(src.image.rgba8);
        if(found!=layered_source_cache.end()) {
            auto resident=found->second.lock();
            if(resident && resident->format==pixel_format(src.slot) &&
               resident->width==src.image.width &&
               resident->height==src.image.height &&
               resident->slices==src.image.slices &&
               resident->source_bytes==src.image.data_bytes &&
               resident->gpu_ready_fence) {
                // On-demand visible textures have already been queued on
                // the same DIRECT queue. Do not waste the predictive upload
                // byte budget copying their original image a second time
                // while that urgent fence is still pending.
                if(resident->gpu_ready(completed))++stats.ready;
                else ++stats.pending;
                resident->last_used_submission=layered_submission_epoch;
                continue;
            }
        }
        bool queued=false;
        for(auto& job:layered_prewarm_jobs) {
            if(same_source(job.input,src)) {
                job.last_seen_epoch=layered_prewarm_epoch;
                queued=true;
                break;
            }
        }
        if(!queued && layered_prewarm_jobs.size()<max_prewarm_jobs) {
            LayeredPrewarmJob job{};
            job.input=src;
            job.last_seen_epoch=layered_prewarm_epoch;
            layered_prewarm_jobs.push_back(std::move(job));
        }
        ++stats.pending;
    }

    // Never wait for an in-flight staging allocator on the render thread.
    // With all slots busy, defer this frame and retry on the next invocation.
    LayeredUploadSlot* slot=nullptr;
    for(auto& candidate:layered_upload_slots) {
        if(candidate.fence_ticket &&
           completed>=candidate.fence_ticket) {
            candidate.staging.clear();
            candidate.fence_ticket=0;
        }
        if(!candidate.fence_ticket && !slot)slot=&candidate;
    }
    if(!slot && layered_upload_slots.size()<12) {
        layered_upload_slots.emplace_back();
        slot=&layered_upload_slots.back();
    }
    if(!slot)return;
    bool recording=false;
    struct CloseUnsubmitted {
        LayeredUploadSlot*& slot;
        bool& open;
        ~CloseUnsubmitted() noexcept {
            if(open && slot && slot->commands)
                (void)slot->commands->Close();
        }
    } close_on_error{slot,recording};
    auto begin=[&] {
        if(recording)return;
        if(!slot->allocator) {
            check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                IID_PPV_ARGS(&slot->allocator)),
                "Create prewarm command allocator");
            check(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,
                slot->allocator.Get(),nullptr,IID_PPV_ARGS(&slot->commands)),
                "Create prewarm copy list");
        } else {
            check(slot->allocator->Reset(),"Reset retired prewarm allocator");
            check(slot->commands->Reset(slot->allocator.Get(),nullptr),
                  "Reset retired prewarm list");
        }
        recording=true;
    };
    // Abort safety: a staging allocation/Map error mid-frame must not
    // advance a job cursor when its recording was never submitted.
    struct JobRollback {
        std::vector<LayeredPrewarmJob>& jobs;
        std::vector<std::tuple<UINT,UINT,bool>> before;
        bool committed=false;
        explicit JobRollback(std::vector<LayeredPrewarmJob>& refs):jobs(refs) {
            before.reserve(jobs.size());
            for(auto const& job:jobs)
                before.emplace_back(job.next_slice,job.next_row,
                                    job.final_transition_submitted);
        }
        ~JobRollback() noexcept {
            if(committed)return;
            for(std::size_t i=0;i<before.size();++i) {
                jobs[i].next_slice=std::get<0>(before[i]);
                jobs[i].next_row=std::get<1>(before[i]);
                jobs[i].final_transition_submitted=std::get<2>(before[i]);
            }
        }
    } rollback{layered_prewarm_jobs};
    std::vector<ComPtr<ID3D12Resource>> staged;
    std::vector<std::size_t> touched;
    touched.reserve(layered_prewarm_jobs.size());
    std::uint64_t active=0;
    std::uint32_t created=0;
    for(auto const& job:layered_prewarm_jobs)
        if(job.gpu && !job.final_transition_submitted && !job.cancelled)
            active+=job.input.image.data_bytes;
    for(std::size_t i=0;i<layered_prewarm_jobs.size();++i) {
        auto& job=layered_prewarm_jobs[i];
        if(job.final_transition_submitted || job.cancelled)continue;
        const auto& src=job.input.image;
        if(!job.gpu) {
            if(created>=2 || (active && active+src.data_bytes>
               active_prewarm_bytes))continue;
            auto gpu=std::make_shared<LayeredGpuArray>();
            gpu->width=src.width;gpu->height=src.height;gpu->slices=src.slices;
            gpu->format=pixel_format(job.input.slot);
            gpu->source_bytes=src.data_bytes;
            gpu->immutable_source=src.rgba8;
            gpu->last_used_submission=layered_submission_epoch;
            D3D12_RESOURCE_DESC image{};
            image.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            image.Width=src.width;image.Height=src.height;
            image.DepthOrArraySize=static_cast<UINT16>(src.slices);
            image.MipLevels=1;image.Format=gpu->format;
            image.SampleDesc.Count=1;
            image.Layout=D3D12_TEXTURE_LAYOUT_UNKNOWN;
            auto heap_gpu=heap(D3D12_HEAP_TYPE_DEFAULT);
            check(device->CreateCommittedResource(&heap_gpu,
                D3D12_HEAP_FLAG_NONE,&image,D3D12_RESOURCE_STATE_COPY_DEST,
                nullptr,IID_PPV_ARGS(&gpu->texture)),
                "Create predictive GPU texture array");
            job.gpu=std::move(gpu);
            active+=src.data_bytes;
            ++created;
        }
        // The largest valid row is 64 KiB including D3D12 row alignment;
        // a minimum 64 KiB budget therefore always makes forward progress.
        const auto pitch=aligned(std::uint64_t(src.width)*4u,pitch_alignment);
        const auto available=frame_budget-stats.submitted_bytes;
        if(available<pitch)break;
        while(job.next_slice<src.slices) {
            auto const left=src.height-job.next_row;
            if(!left) {
                ++job.next_slice;
                job.next_row=0;
                continue;
            }
            const auto budget_left=frame_budget-stats.submitted_bytes;
            if(budget_left<pitch)break;
            auto rows=static_cast<UINT>(std::min<std::uint64_t>(
                left,budget_left/pitch));
            while(rows>0 && aligned(pitch*rows,placement)>budget_left)
                --rows;
            if(!rows)break;
            const auto bytes=aligned(pitch*rows,placement);
            auto staging_desc=memory(bytes);
            auto upload_heap=heap(D3D12_HEAP_TYPE_UPLOAD);
            ComPtr<ID3D12Resource> buffer;
            check(device->CreateCommittedResource(&upload_heap,
                D3D12_HEAP_FLAG_NONE,&staging_desc,
                D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,
                IID_PPV_ARGS(&buffer)),
                "Create bounded predictive staging");
            std::uint8_t* mapped=nullptr;
            check(buffer->Map(0,nullptr,
                reinterpret_cast<void**>(&mapped)),
                "Map predictive texture rows");
            const auto rowbytes=std::uint64_t(src.width)*4ull;
            const auto slice_bytes=rowbytes*src.height;
            const auto* pixels=src.rgba8+job.next_slice*slice_bytes+
                std::uint64_t(job.next_row)*rowbytes;
            for(UINT y=0;y<rows;++y)
                std::memcpy(mapped+std::uint64_t(y)*pitch,
                            pixels+std::uint64_t(y)*rowbytes,
                            static_cast<std::size_t>(rowbytes));
            buffer->Unmap(0,nullptr);
            begin();
            D3D12_TEXTURE_COPY_LOCATION dst{},from{};
            dst.pResource=job.gpu->texture.Get();
            dst.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.SubresourceIndex=job.next_slice;
            from.pResource=buffer.Get();
            from.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            from.PlacedFootprint.Offset=0;
            from.PlacedFootprint.Footprint.Format=job.gpu->format;
            from.PlacedFootprint.Footprint.Width=src.width;
            from.PlacedFootprint.Footprint.Height=rows;
            from.PlacedFootprint.Footprint.Depth=1;
            from.PlacedFootprint.Footprint.RowPitch=static_cast<UINT>(pitch);
            slot->commands->CopyTextureRegion(&dst,0,job.next_row,0,
                                              &from,nullptr);
            staged.push_back(std::move(buffer));
            stats.submitted_bytes+=bytes;
            job.next_row+=rows;
            if(touched.empty() || touched.back()!=i)touched.push_back(i);
            if(job.next_row==src.height) {
                ++job.next_slice;
                job.next_row=0;
            }
            if(stats.submitted_bytes>=frame_budget)break;
        }
        if(job.next_slice==src.slices && !job.final_transition_submitted) {
            begin();
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource=job.gpu->texture.Get();
            barrier.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_DEST;
            barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            slot->commands->ResourceBarrier(1,&barrier);
            job.final_transition_submitted=true;
            if(touched.empty() || touched.back()!=i)touched.push_back(i);
        }
        if(stats.submitted_bytes>=frame_budget)break;
    }
    if(!recording)return;
    // Staging lifetime must be owned by a fence-retired slot BEFORE the GPU
    // is allowed to read any buffer. No synchronous Queue::wait here.
    slot->staging.reserve(slot->staging.size()+staged.size());
    for(auto& buffer:staged)slot->staging.push_back(std::move(buffer));
    check(slot->commands->Close(),"Close predictive copy batch");
    ID3D12CommandList* lists[]{slot->commands.Get()};
    queue->ExecuteCommandLists(1,lists);
    const auto ticket=++fence_value;
    slot->fence_ticket=ticket;
    check(queue->Signal(fence.Get(),ticket),"Signal predictive texture upload");
    for(auto i:touched) {
        layered_prewarm_jobs[i].upload_fence=ticket;
        if(layered_prewarm_jobs[i].final_transition_submitted)
            layered_prewarm_jobs[i].gpu->gpu_ready_fence=ticket;
    }
    layered_prewarm_submitted_bytes+=stats.submitted_bytes;
    recording=false;
    rollback.committed=true;
}
} // namespace northstarcpp::render::d3d12::detail

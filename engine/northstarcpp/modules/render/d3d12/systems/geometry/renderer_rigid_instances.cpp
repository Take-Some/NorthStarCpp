// Immutable local-space indexed geometry and per-frame rigid instance matrices.
// D3D12 provider-specific implementation of optional render ABI v1.
#include "renderer_private.hpp"
#include "../shared/resources/frame_texture_memo.hpp"
#include "../../shared/frame_memory_counters.hpp"
#include <northstarcpp/render_rigid_instances_api.h>
#include <array>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <chrono>
#include <cstdio>
#include <limits>
#include <numeric>
#include <functional>
#include <stdexcept>

namespace northstarcpp::render::d3d12::detail {
namespace {
// Keep CPU SRV writes and GPU descriptor tables on exactly the same layout.
// The previous implementation wrote every instance at slot zero while
// DrawIndexedInstanced read five slots per instance.
constexpr UINT kRigidSrvSlots=NORTHSTARCPP_RENDER_MATERIAL_TEXTURE_SLOTS;
static_assert(kRigidSrvSlots==5u);
constexpr UINT rigid_srv_index(UINT instance,UINT slot=0) noexcept {
    return instance*kRigidSrvSlots+slot;
}
static_assert(rigid_srv_index(0,4)==4u &&
              rigid_srv_index(1)==5u &&
              rigid_srv_index(2,4)==14u);
struct RigidConstant {
    MaterialParams material;
    float world[16];
};
static_assert(sizeof(RigidConstant)<=256);
void validate_mesh(NorthStarRigidMesh const& mesh) {
    if(!mesh.key || !mesh.vertices || !mesh.indices ||
       !mesh.vertex_count || !mesh.index_count || mesh.index_count%3 ||
       mesh.vertex_count>NORTHSTARCPP_RIGID_MAX_MESH_VERTICES ||
       mesh.index_count>NORTHSTARCPP_RIGID_MAX_MESH_INDICES)
        throw std::invalid_argument("Invalid immutable rigid mesh");
    for(UINT i=0;i<mesh.vertex_count;++i) {
        auto const& v=mesh.vertices[i];
        for(float x:{v.x,v.y,v.z,v.nx,v.ny,v.nz,v.u,v.v})
            if(!std::isfinite(x)||std::abs(x)>1.e7f)
                throw std::invalid_argument("Invalid rigid vertex");
    }
    for(UINT i=0;i<mesh.index_count;++i)
        if(mesh.indices[i]>=mesh.vertex_count)
            throw std::invalid_argument("Rigid mesh index out of range");
}
}
// A dedicated command allocator/list avoids resetting the main render or
// material-upload list while dozens of immutable meshes enter residency.
void RendererState::begin_rigid_uploads() {
    if(rigid_upload_recording)return;
    // Reuse the COPY command allocator only after its previous submission
    // retired. This is once per bounded batch, NOT once per imported mesh.
    const auto wait_started=std::chrono::steady_clock::now();
    wait();
    if(std::getenv("NORTHSTARCPP_QA_RENDER_BREAKDOWN")) {
        static unsigned qa_upload_batches=0;
        if(++qa_upload_batches<=3 || qa_upload_batches%30==0) {
            auto const wait_ms=std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-wait_started).count();
            std::fprintf(stderr,
                "[QA] [render.rigid_upload] batch=%u gpu_wait_ms=%.3f\n",
                qa_upload_batches,wait_ms);
        }
    }
    rigid_upload_staging.clear();
    rigid_upload_retire_fence=0;
    if(!rigid_upload_allocator) {
        check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
            IID_PPV_ARGS(&rigid_upload_allocator)),
            "Create rigid streaming command allocator");
        check(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,
            rigid_upload_allocator.Get(),nullptr,
            IID_PPV_ARGS(&rigid_upload_commands)),
            "Create rigid streaming command list");
    } else {
        check(rigid_upload_allocator->Reset(),
            "Reset rigid streaming command allocator");
        check(rigid_upload_commands->Reset(rigid_upload_allocator.Get(),nullptr),
            "Reset rigid streaming command list");
    }
    rigid_upload_pending_bytes=0;
    rigid_upload_recording=true;
}
void RendererState::flush_rigid_uploads() {
    if(!rigid_upload_recording)return;
    check(rigid_upload_commands->Close(),"Close batched rigid copies");
    ID3D12CommandList* const lists[]{rigid_upload_commands.Get()};
    queue->ExecuteCommandLists(1,lists);
    auto const ticket=++fence_value;
    check(queue->Signal(fence.Get(),ticket),
        "Signal batched rigid mesh uploads");
    // No CPU fence wait here. The deferred/gbuffer pass is queued on the SAME
    // direct queue, guaranteeing the uploaded buffers are ready before draw.
    // COM staging allocations remain alive through the next wait().
    rigid_upload_recording=false;
    rigid_upload_pending_bytes=0;
    rigid_upload_retire_fence=ticket;
}
void RendererState::upload_rigid_mesh(NorthStarRigidMesh const& source) {
    if(auto found=rigid_meshes.find(source.key);found!=rigid_meshes.end()) {
        if(found->second.vertex_count!=source.vertex_count ||
           found->second.index_count!=source.index_count)
            throw std::invalid_argument("Rigid mesh key collision");
        return;
    }
    validate_mesh(source);
    const UINT64 vertex_bytes=UINT64(source.vertex_count)*sizeof(NorthStarMaterialVertex);
    const UINT64 index_bytes=UINT64(source.index_count)*sizeof(std::uint32_t);
    if(vertex_bytes>UINT_MAX || index_bytes>UINT_MAX ||
       rigid_mesh_bytes+vertex_bytes+index_bytes>1024ull*1024*1024)
        throw std::length_error("Rigid GPU mesh residency exceeds budget");
    // Full-quality immutable local-space VB/IB is uploaded only once per
    // asset. Default: bounded batch recording with one queue submission.
    // Legacy per-mesh fence path remains available for controlled A/B tests.
    const auto* disabled=std::getenv(
        "NORTHSTARCPP_DISABLE_BATCHED_RIGID_UPLOAD");
    const bool batch=!(disabled && disabled[0]=='1');
    constexpr UINT64 max_batch_bytes=64ull*1024ull*1024ull;
    if(batch) {
        if(rigid_upload_recording && rigid_upload_pending_bytes &&
           (rigid_upload_pending_bytes>=max_batch_bytes ||
            vertex_bytes+index_bytes>max_batch_bytes-rigid_upload_pending_bytes))
            flush_rigid_uploads();
        begin_rigid_uploads();
    } else wait();
    auto upload=heap(D3D12_HEAP_TYPE_UPLOAD);
    auto gpu=heap(D3D12_HEAP_TYPE_DEFAULT);
    auto vb_desc=memory(vertex_bytes);
    auto ib_desc=memory(index_bytes);
    RigidMeshGpu next{};
    ComPtr<ID3D12Resource> staging_v,staging_i;
    check(device->CreateCommittedResource(&gpu,D3D12_HEAP_FLAG_NONE,
        &vb_desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,
        IID_PPV_ARGS(&next.vertices)),"Create immutable D3D12 rigid vertices");
    check(device->CreateCommittedResource(&gpu,D3D12_HEAP_FLAG_NONE,
        &ib_desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,
        IID_PPV_ARGS(&next.indices)),"Create immutable D3D12 rigid indices");
    check(device->CreateCommittedResource(&upload,D3D12_HEAP_FLAG_NONE,
        &vb_desc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,
        IID_PPV_ARGS(&staging_v)),"Stage rigid vertices");
    check(device->CreateCommittedResource(&upload,D3D12_HEAP_FLAG_NONE,
        &ib_desc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,
        IID_PPV_ARGS(&staging_i)),"Stage rigid indices");
    void* mapped=nullptr;
    check(staging_v->Map(0,nullptr,&mapped),"Map rigid vertices");
    std::memcpy(mapped,source.vertices,static_cast<std::size_t>(vertex_bytes));
    staging_v->Unmap(0,nullptr);
    check(staging_i->Map(0,nullptr,&mapped),"Map rigid indices");
    std::memcpy(mapped,source.indices,static_cast<std::size_t>(index_bytes));
    staging_i->Unmap(0,nullptr);
    if(batch) {
        // COM keeps each staging allocation alive while its GPU copy is
        // queued. Retire only after the completed queue fence.
        rigid_upload_staging.reserve(rigid_upload_staging.size()+2u);
        rigid_upload_staging.push_back(staging_v);
        rigid_upload_staging.push_back(staging_i);
    } else {
        check(allocator->Reset(),"Reset rigid upload allocator");
        check(commands->Reset(allocator.Get(),nullptr),"Reset rigid upload list");
    }
    auto* upload_list=batch?rigid_upload_commands.Get():commands.Get();
    upload_list->CopyBufferRegion(next.vertices.Get(),0,staging_v.Get(),0,vertex_bytes);
    upload_list->CopyBufferRegion(next.indices.Get(),0,staging_i.Get(),0,index_bytes);
    D3D12_RESOURCE_BARRIER barriers[2]{};
    for(unsigned i=0;i<2;++i) {
        auto& barrier=barriers[i];
        barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource=i?next.indices.Get():next.vertices.Get();
        barrier.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_DEST;
        barrier.Transition.StateAfter=i?D3D12_RESOURCE_STATE_INDEX_BUFFER:
            D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
    }
    upload_list->ResourceBarrier(2,barriers);
    if(batch) {
        rigid_upload_pending_bytes+=vertex_bytes+index_bytes;
    } else {
        check(commands->Close(),"Close rigid mesh copy");
        ID3D12CommandList* lists[]{commands.Get()};
        queue->ExecuteCommandLists(1,lists);
        auto const ticket=++fence_value;
        check(queue->Signal(fence.Get(),ticket),"Signal rigid mesh copy");
        wait_for_fence(ticket);
    }
    next.vertex_view={next.vertices->GetGPUVirtualAddress(),
        static_cast<UINT>(vertex_bytes),sizeof(NorthStarMaterialVertex)};
    next.index_view={next.indices->GetGPUVirtualAddress(),
        static_cast<UINT>(index_bytes),DXGI_FORMAT_R32_UINT};
    next.vertex_count=source.vertex_count;
    next.index_count=source.index_count;
    next.bytes=vertex_bytes+index_bytes;
    rigid_meshes.emplace(source.key,std::move(next));
    rigid_mesh_bytes+=vertex_bytes+index_bytes;
    rigid_uploaded_bytes+=vertex_bytes+index_bytes;
    diagnostics::frame_memory::copied(
        &NorthStarFrameMemoryCounters::geometry_copy_bytes,
        vertex_bytes+index_bytes);
}
void RendererState::clear_rigid_meshes() {
    flush_rigid_uploads();
    wait();
    rigid_upload_staging.clear();
    rigid_upload_retire_fence=0;
    rigid_draws.clear();
    clear_layered_rigid();
    rigid_static_textures.clear(); // explicit project/renderer reset
    rigid_instanced_groups.clear();
    rigid_instance_worlds.Reset();
    rigid_instance_world_bytes=nullptr;
    rigid_instance_world_capacity=0;
    rigid_meshes.clear();
    rigid_mesh_bytes=0;
}
// ABI v2 optional per-mesh eviction. The queue fence is awaited exactly
// once for the entire batch so no D3D12 index/vertex buffer can be destroyed
// while referenced by a recorded command list or a queued GPU frame.
void RendererState::release_rigid_meshes(std::uint64_t const* keys,UINT count) {
    if(count&&!keys)
        throw std::invalid_argument("Invalid rigid GPU eviction batch");
    if(!count)return;
    for(UINT i=0;i<count;++i) {
        if(!keys[i])throw std::invalid_argument("Invalid rigid mesh key");
        for(auto const& draw:rigid_draws)
            if(draw.mesh_key==keys[i])
                throw std::invalid_argument("Cannot evict currently submitted rigid mesh");
        for(auto const& draw:layered_draws)
            if(draw.mesh_key==keys[i])
                throw std::invalid_argument("Cannot evict currently submitted layered mesh");
    }
    flush_rigid_uploads();
    wait(); // queue->Signal followed by verified fence completion
    rigid_upload_staging.clear();
    rigid_upload_retire_fence=0;
    for(UINT i=0;i<count;++i) {
        auto const it=rigid_meshes.find(keys[i]);
        if(it==rigid_meshes.end())continue;
        rigid_mesh_bytes-=it->second.bytes;
        rigid_meshes.erase(it); // COM release after GPU fence
    }
}
void RendererState::set_rigid_instances(NorthStarRigidInstance const* source,UINT count) {
    if(!layered_v2_assembling) {
        layered_draws.clear();
        layered_groups.clear(); // A direct v1 call invalidates the v2 frame.
    }
    const auto qa_start=std::chrono::steady_clock::now();
    const auto qa_ms=[](auto a,auto b) {
        return std::chrono::duration<double,std::milli>(b-a).count();
    };
    // Release one-shot upload heaps after their GPU fence, even if no new
    // assets arrive and an unchanged-frame fast path avoids CPU waits.
    if(rigid_upload_retire_fence && !rigid_upload_recording &&
       fence->GetCompletedValue()>=rigid_upload_retire_fence) {
        rigid_upload_staging.clear();
        rigid_upload_retire_fence=0;
    }
    if(count&&!source)
        throw std::invalid_argument("Invalid rigid instance count");
    if(count> D3D12_MAX_SHADER_VISIBLE_DESCRIPTOR_HEAP_SIZE_TIER_1/5u)
        throw std::length_error("Rigid instance descriptor heap exceeded");
    std::vector<RigidDrawGpu> draws;
    draws.reserve(count);
    std::vector<MaterialTextureUpload> pending;
    UploadPages::Batch uploads(upload_pages,device.Get(),fence->GetCompletedValue());
    northstarcpp::render::FrameTextureMemo<
        std::shared_ptr<MaterialGpuTexture>> textures;
    // Explicit opt-in: source RGBA8 bytes and their ownership are immutable
    // until clear_rigid_meshes(). Disable for live material editing.
    const auto* immutable_env=std::getenv("NORTHSTARCPP_RIGID_STATIC_TEXTURES");
    const bool immutable=immutable_env && immutable_env[0]=='1';
    for(UINT i=0;i<count;++i) {
        auto const& input=source[i];
        auto const mesh=rigid_meshes.find(input.mesh_key);
        if(mesh==rigid_meshes.end() || input.index_count==0 ||
           input.index_count%3 || input.first_index>mesh->second.index_count ||
           input.index_count>mesh->second.index_count-input.first_index)
            throw std::invalid_argument("Rigid instance refers to unknown mesh/range");
        RigidDrawGpu draw{};
        draw.mesh_key=input.mesh_key;draw.entity_id=input.entity_id;
        draw.first_index=input.first_index;draw.index_count=input.index_count;
        for(unsigned j=0;j<16;++j) {
            if(!std::isfinite(input.world[j])||std::abs(input.world[j])>1.e7f)
                throw std::invalid_argument("Invalid rigid world matrix");
            draw.world[j]=input.world[j];
        }
        auto const& mat=input.material;
        for(unsigned j=0;j<4;++j) {
            if(!std::isfinite(mat.base_color[j])||
               mat.base_color[j]<0.f||mat.base_color[j]>1.f)
                throw std::invalid_argument("Invalid rigid PBR color");
            draw.params.base_color[j]=mat.base_color[j];
        }
        if(!std::isfinite(mat.roughness)||mat.roughness<0.f||mat.roughness>1.f||
           !std::isfinite(mat.metallic)||mat.metallic<0.f||mat.metallic>1.f)
            throw std::invalid_argument("Invalid rigid PBR factors");
        draw.params.factors[0]=mat.roughness;
        draw.params.factors[1]=mat.metallic;
        draw.params.factors[2]=mat.unlit?1.f:0.f;draw.params.factors[3]=float(northstar_material_shading_model(mat.reserved));
        if((mat.reserved&0xffff0000u)==NORTHSTARCPP_RIGID_MATERIAL_TAG) {
            const auto cutoff=(mat.reserved>>NORTHSTARCPP_RIGID_MATERIAL_ALPHA_SHIFT)&255u;
            draw.params.present[1]=
                ((mat.reserved&NORTHSTARCPP_RIGID_MATERIAL_ALPHA_MASK)?1u:0u) |
                (cutoff<<1u);
        }
        for(unsigned slot=0;slot<5;++slot) {
            auto const& image=mat.textures[slot];
            if(!image.rgba8&&!image.width&&!image.height&&!image.data_bytes)
                continue;
            auto const srgb=slot==0||slot==4;
            draw.maps[slot]=textures.get(image,srgb?1u:0u,[&] {
                if(immutable) {
                    northstarcpp::render::FrameTextureKey key{
                        image.rgba8,image.width,image.height,image.data_bytes,
                        srgb?1u:0u};
                    if(auto it=rigid_static_textures.find(key);
                       it!=rigid_static_textures.end())
                        return it->second;
                    auto gpu=material_texture(image,srgb,pending,uploads);
                    rigid_static_textures.emplace(key,gpu);
                    return gpu;
                }
                return material_texture(image,srgb,pending,uploads);
            });
            draw.params.present[0]|=1u<<slot;
        }
        draws.push_back(std::move(draw));
    }
    const auto qa_textures_resolved=std::chrono::steady_clock::now();
    // Camera-only frames may reuse unchanged rigid GPU constants and
    // descriptors. Geometry stays in indexed GPU buffers; the camera
    // uniform is updated separately.
    const bool unchanged=[&] {
        if(!count || count!=rigid_draws.size() || !pending.empty() ||
           rigid_upload_recording || !rigid_constants || !rigid_srvs ||
           !material_camera_gpu)return false;
        for(UINT i=0;i<count;++i) {
            auto const& old=rigid_draws[i];
            auto const& next=draws[i];
            if(old.mesh_key!=next.mesh_key || old.entity_id!=next.entity_id ||
               old.first_index!=next.first_index ||
               old.index_count!=next.index_count ||
               std::memcmp(old.world,next.world,sizeof(next.world))!=0 ||
               std::memcmp(&old.params,&next.params,sizeof(next.params))!=0 ||
               old.maps!=next.maps)return false;
        }
        return true;
    }();
    const auto* disable_reuse=std::getenv(
        "NORTHSTARCPP_DISABLE_RIGID_INSTANCE_REUSE");
    if(unchanged && !(disable_reuse && disable_reuse[0]=='1'))
        return;
    // If geometry order, transforms, PBR factors and GPU textures are
    // completely unchanged, leave the single-buffered descriptors/constants
    // untouched and avoid an unnecessary CPU/GPU fence. The per-frame camera,
    // shadows and lights remain updated by their own rendering stages.
    const auto* disable_frame_reuse=std::getenv(
        "NORTHSTARCPP_DISABLE_RIGID_FRAME_REUSE");
    bool same_frame=!(disable_frame_reuse && disable_frame_reuse[0]=='1') &&
        !rigid_upload_recording && pending.empty() &&
        count==rigid_draws.size() && (!count || (rigid_constants && rigid_srvs));
    if(same_frame) {
        for(UINT i=0;i<count;++i) {
            auto const& a=draws[i];
            auto const& b=rigid_draws[i];
            if(a.mesh_key!=b.mesh_key || a.entity_id!=b.entity_id ||
               a.first_index!=b.first_index || a.index_count!=b.index_count ||
               std::memcmp(a.world,b.world,sizeof(a.world))!=0 ||
               std::memcmp(&a.params,&b.params,sizeof(MaterialParams))!=0) {
                same_frame=false;
                break;
            }
            for(unsigned slot=0;slot<5;++slot)
                if(a.maps[slot]!=b.maps[slot]) {
                    same_frame=false;
                    break;
                }
            if(!same_frame)break;
        }
    }
    if(same_frame)return;
    // The renderer owns a single GPU frame in flight. The constant upload
    // resource/descriptors cannot be rewritten until the prior frame retires.
    if(count)wait();
    const auto qa_after_wait=std::chrono::steady_clock::now();
    // All GPU geometry copies must be ordered BEFORE the same-queue GBuffer
    // draws. A single fence signal covers every mesh accepted this frame.
    flush_rigid_uploads();
    if(count) {
        // The indexed-only frame does not call the legacy materials path.
        // Nevertheless it uses the shared camera CBV for the PBR vertex
        // shader, so provision that buffer before record_gbuffer_pass().
        ensure_material_buffers(0,0);
    }
    // Reuse old per-instance constants and SRV entries only while the GPU
    // heap persists. Growing capacity recreates every descriptor.
    const bool heap_recreated=count>rigid_draw_capacity;
    const auto* disabled=std::getenv("NORTHSTARCPP_DISABLE_RIGID_SRV_REUSE");
    const bool reuse_previous=!heap_recreated &&
        !(disabled && disabled[0]=='1');
    if(count>rigid_draw_capacity) {
        rigid_draw_capacity=std::max<std::size_t>(64,count);
        auto const bytes=UINT64(rigid_draw_capacity)*256u;
        auto desc=memory(bytes);
        auto upload=heap(D3D12_HEAP_TYPE_UPLOAD);
        rigid_constants.Reset();
        rigid_constant_bytes=nullptr;
        check(device->CreateCommittedResource(&upload,D3D12_HEAP_FLAG_NONE,
            &desc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,
            IID_PPV_ARGS(&rigid_constants)),"Create rigid per-instance matrices");
        check(rigid_constants->Map(0,nullptr,
            reinterpret_cast<void**>(&rigid_constant_bytes)),
            "Map rigid per-instance matrices");
        D3D12_DESCRIPTOR_HEAP_DESC heap_desc{};
        heap_desc.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap_desc.NumDescriptors=static_cast<UINT>(rigid_draw_capacity*5u);
        heap_desc.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check(device->CreateDescriptorHeap(&heap_desc,
            IID_PPV_ARGS(&rigid_srvs)),"Create rigid instance SRVs");
    }
    if(!pending.empty()) {
        check(allocator->Reset(),"Reset rigid texture upload allocator");
        check(commands->Reset(allocator.Get(),nullptr),"Reset rigid texture upload list");
        for(auto const& image:pending) {
            D3D12_TEXTURE_COPY_LOCATION dest{},src{};
            dest.pResource=image.texture->texture.Get();
            dest.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            src.pResource=image.staging.resource;
            src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint.Offset=image.staging.offset;
            src.PlacedFootprint.Footprint.Format=image.texture->format;
            src.PlacedFootprint.Footprint.Width=image.width;
            src.PlacedFootprint.Footprint.Height=image.height;
            src.PlacedFootprint.Footprint.Depth=1;
            src.PlacedFootprint.Footprint.RowPitch=image.pitch;
            commands->CopyTextureRegion(&dest,0,0,0,&src,nullptr);
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource=image.texture->texture.Get();
            barrier.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_DEST;
            barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            commands->ResourceBarrier(1,&barrier);
        }
        check(commands->Close(),"Close rigid texture upload");
        ID3D12CommandList* lists[]{commands.Get()};
        queue->ExecuteCommandLists(1,lists);
        auto const ticket=++fence_value;
        uploads.retire(ticket);
        check(queue->Signal(fence.Get(),ticket),"Signal rigid texture upload");
        wait_for_fence(ticket);
        for(auto const& image:pending) {
            material_texture_cache.emplace(image.fingerprint,image.texture);
            material_cache_bytes+=image.texture->source.size();
        }
    }
    for(UINT i=0;i<count;++i) {
        auto const* old=reuse_previous && i<rigid_draws.size()?
            &rigid_draws[i]:nullptr;
        const bool unchanged_constants=old &&
            std::memcmp(&old->params,&draws[i].params,
                        sizeof(MaterialParams))==0 &&
            std::memcmp(old->world,draws[i].world,
                        sizeof(old->world))==0;
        if(!unchanged_constants) {
            auto* bytes=rigid_constant_bytes+UINT64(i)*256u;
            RigidConstant constant{};
            constant.material=draws[i].params;
            std::memcpy(constant.world,draws[i].world,sizeof(constant.world));
            std::memcpy(bytes,&constant,sizeof(constant));
        }
        // Every rigid instance owns five contiguous SRVs. Starting each
        // write at heap slot 0 overwrote the previous material and left
        // later instances with uninitialized descriptors (black surfaces).
        // The shader's GPU descriptor table already uses the matching i*5
        // offset in record_rigid_opaque().
        auto handle=rigid_srvs->GetCPUDescriptorHandleForHeapStart();
        handle.ptr+=SIZE_T(rigid_srv_index(i))*material_descriptor_increment;
        for(unsigned slot=0;slot<5;++slot) {
            // Stable texture identity means the existing per-instance SRV
            // remains valid; skip redundant descriptor creation.
            if(old && old->maps[slot]==draws[i].maps[slot]) {
                handle.ptr+=material_descriptor_increment;
                continue;
            }
            D3D12_SHADER_RESOURCE_VIEW_DESC view{};
            auto const& texture=draws[i].maps[slot];
            view.Format=texture?texture->format:DXGI_FORMAT_R8G8B8A8_UNORM;
            view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
            view.Texture2D.MipLevels=1;
            device->CreateShaderResourceView(texture?texture->texture.Get():nullptr,
                                              &view,handle);
            handle.ptr+=material_descriptor_increment;
        }
    }
    rigid_last_indices=0;
    for(auto const& d:draws)rigid_last_indices+=d.index_count;
    rigid_draws.swap(draws);
    // Sort only OPAQUE draws by original mesh section and exact PBR
    // identity. World transforms remain a per-instance GPU SRV; we do not
    // merge vertices, modify lighting, reduce triangles or drop actors.
    // This replaces thousands of DrawIndexedInstanced(...,1) calls with
    // one draw per shared immutable mesh section and material.
    const auto* enable_instancing=std::getenv("NORTHSTARCPP_ENABLE_RIGID_DRAW_INSTANCING");
    if(!enable_instancing || enable_instancing[0]!='1') {
        rigid_instanced_groups.clear();
        if(std::getenv("NORTHSTARCPP_QA_RENDER_BREAKDOWN")) {
            static unsigned frames=0;
            if(++frames<=3 || frames%30==0) {
                const auto qa_end=std::chrono::steady_clock::now();
                std::fprintf(stderr,
                    "[QA] [render.rigid_submission] frame=%u source_count=%u"
                    " resolve_textures_ms=%.3f fence_wait_ms=%.3f"
                    " commit_ms=%.3f total_ms=%.3f\n",
                    frames,count,qa_ms(qa_start,qa_textures_resolved),
                    qa_ms(qa_textures_resolved,qa_after_wait),
                    qa_ms(qa_after_wait,qa_end),qa_ms(qa_start,qa_end));
            }
        }
        rigid_instanced_groups.clear();
        return;
    }
    rigid_instanced_groups.clear();
    if(rigid_draws.empty())return;
    if(count>rigid_instance_world_capacity) {
        const auto next=std::max<std::size_t>(64,count);
        auto desc=memory(UINT64(next)*sizeof(float)*16u);
        auto upload=heap(D3D12_HEAP_TYPE_UPLOAD);
        rigid_instance_world_bytes=nullptr;
        rigid_instance_worlds.Reset();
        check(device->CreateCommittedResource(&upload,D3D12_HEAP_FLAG_NONE,
            &desc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,
            IID_PPV_ARGS(&rigid_instance_worlds)),
            "Create indexed GPU instance transform buffer");
        check(rigid_instance_worlds->Map(0,nullptr,
            reinterpret_cast<void**>(&rigid_instance_world_bytes)),
            "Map indexed GPU instance transform buffer");
        rigid_instance_world_capacity=next;
    }
    std::vector<UINT> ordered(count);
    std::iota(ordered.begin(),ordered.end(),0u);
    auto const less_draw=[&](UINT ia,UINT ib) {
        auto const& a=rigid_draws[ia];
        auto const& b=rigid_draws[ib];
        if(a.mesh_key!=b.mesh_key)return a.mesh_key<b.mesh_key;
        if(a.first_index!=b.first_index)return a.first_index<b.first_index;
        if(a.index_count!=b.index_count)return a.index_count<b.index_count;
        int const cmp=std::memcmp(&a.params,&b.params,sizeof(a.params));
        if(cmp)return cmp<0;
        for(unsigned slot=0;slot<5;++slot) {
            auto* pa=a.maps[slot].get();
            auto* pb=b.maps[slot].get();
            if(pa!=pb)return std::less<MaterialGpuTexture const*>{}(pa,pb);
        }
        return ia<ib; // preserve source order within identical groups
    };
    std::sort(ordered.begin(),ordered.end(),less_draw);
    auto const compatible=[&](UINT ia,UINT ib) {
        auto const& a=rigid_draws[ia];
        auto const& b=rigid_draws[ib];
        if(a.mesh_key!=b.mesh_key || a.first_index!=b.first_index ||
           a.index_count!=b.index_count ||
           std::memcmp(&a.params,&b.params,sizeof(a.params))!=0)
            return false;
        for(unsigned slot=0;slot<5;++slot)
            if(a.maps[slot]!=b.maps[slot])return false;
        return true;
    };
    for(UINT i=0;i<count;++i) {
        const auto index=ordered[i];
        if(rigid_instanced_groups.empty() ||
           !compatible(index,rigid_instanced_groups.back().representative)) {
            rigid_instanced_groups.push_back({i,0u,index});
        }
        ++rigid_instanced_groups.back().instance_count;
        std::memcpy(rigid_instance_world_bytes+
            UINT64(i)*sizeof(rigid_draws[index].world),
            rigid_draws[index].world,sizeof(rigid_draws[index].world));
    }
    if(std::getenv("NORTHSTARCPP_QA_RENDER_BREAKDOWN")) {
        static unsigned frames=0;
        if(++frames<=3 || frames%30==0) {
            const auto qa_end=std::chrono::steady_clock::now();
            std::fprintf(stderr,
                "[QA] [render.rigid_submission] frame=%u source_count=%u"
                " resolve_textures_ms=%.3f fence_wait_ms=%.3f"
                " commit_ms=%.3f total_ms=%.3f\n",
                frames,count,qa_ms(qa_start,qa_textures_resolved),
                qa_ms(qa_textures_resolved,qa_after_wait),
                qa_ms(qa_after_wait,qa_end),qa_ms(qa_start,qa_end));
            std::fprintf(stderr,"[QA] [render.instancing] sources=%u batches=%zu"
                " indexed_calls_saved=%zu world_bytes=%llu\n",
                count,rigid_instanced_groups.size(),
                rigid_draws.size()-rigid_instanced_groups.size(),
                static_cast<unsigned long long>(count*64ull));
        }
    }
}
void RendererState::record_rigid_opaque() {
    if(rigid_draws.empty())return;
    ID3D12DescriptorHeap* heaps[]{rigid_srvs.Get()};
    commands->SetDescriptorHeaps(1,heaps);
    commands->SetGraphicsRootSignature(material_signature.Get());
    commands->SetGraphicsRootConstantBufferView(0,
        material_camera_gpu->GetGPUVirtualAddress());
    commands->SetPipelineState(rigid_material_pipeline.Get());
    commands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    auto const base=rigid_srvs->GetGPUDescriptorHandleForHeapStart();
    if(!rigid_instanced_groups.empty() && rigid_instance_worlds &&
       rigid_instanced_material_pipeline && rigid_instanced_signature) {
        commands->SetGraphicsRootSignature(rigid_instanced_signature.Get());
        commands->SetPipelineState(rigid_instanced_material_pipeline.Get());
        commands->SetGraphicsRootConstantBufferView(0,
            material_camera_gpu->GetGPUVirtualAddress());
        for(auto const& group:rigid_instanced_groups) {
            auto const i=group.representative;
            auto const& draw=rigid_draws[i];
            auto const& mesh=rigid_meshes.at(draw.mesh_key);
            commands->IASetVertexBuffers(0,1,&mesh.vertex_view);
            commands->IASetIndexBuffer(&mesh.index_view);
            commands->SetGraphicsRootConstantBufferView(1,
                rigid_constants->GetGPUVirtualAddress()+UINT64(i)*256u);
            auto handle=base;
            handle.ptr+=UINT64(rigid_srv_index(i))*material_descriptor_increment;
            commands->SetGraphicsRootDescriptorTable(2,handle);
            // SV_InstanceID is local 0..instance_count-1 because the draw
            // uses StartInstanceLocation=0 and the root SRV is group-offset.
            commands->SetGraphicsRootShaderResourceView(3,
                rigid_instance_worlds->GetGPUVirtualAddress()+
                UINT64(group.first_instance)*64u);
            commands->DrawIndexedInstanced(draw.index_count,
                group.instance_count,draw.first_index,0,0);
        }
        return;
    }
    for(UINT i=0;i<rigid_draws.size();++i) {
        auto const& d=rigid_draws[i];
        auto const& mesh=rigid_meshes.at(d.mesh_key);
        commands->IASetVertexBuffers(0,1,&mesh.vertex_view);
        commands->IASetIndexBuffer(&mesh.index_view);
        commands->SetGraphicsRootConstantBufferView(1,
            rigid_constants->GetGPUVirtualAddress()+UINT64(i)*256u);
        auto handle=base;
        handle.ptr+=UINT64(rigid_srv_index(i))*material_descriptor_increment;
        commands->SetGraphicsRootDescriptorTable(2,handle);
        commands->DrawIndexedInstanced(d.index_count,1,d.first_index,0,0);
    }
}
void RendererState::record_rigid_shadow(UINT cascade) {
    if(rigid_draws.empty())return;
    commands->SetGraphicsRootSignature(material_signature.Get());
    commands->SetPipelineState(rigid_shadow_pipeline.Get());
    commands->SetGraphicsRootConstantBufferView(0,
        sun_shadow_constants->GetGPUVirtualAddress()+UINT64(cascade)*256u);
    commands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    if(!rigid_instanced_groups.empty() && rigid_instance_worlds &&
       rigid_instanced_shadow_pipeline && rigid_instanced_signature) {
        commands->SetGraphicsRootSignature(rigid_instanced_signature.Get());
        commands->SetPipelineState(rigid_instanced_shadow_pipeline.Get());
        commands->SetGraphicsRootConstantBufferView(0,
            sun_shadow_constants->GetGPUVirtualAddress()+UINT64(cascade)*256u);
        for(auto const& group:rigid_instanced_groups) {
            auto const& draw=rigid_draws[group.representative];
            auto const& mesh=rigid_meshes.at(draw.mesh_key);
            commands->IASetVertexBuffers(0,1,&mesh.vertex_view);
            commands->IASetIndexBuffer(&mesh.index_view);
            commands->SetGraphicsRootShaderResourceView(3,
                rigid_instance_worlds->GetGPUVirtualAddress()+
                UINT64(group.first_instance)*64u);
            commands->DrawIndexedInstanced(draw.index_count,
                group.instance_count,draw.first_index,0,0);
        }
        return;
    }
    for(UINT i=0;i<rigid_draws.size();++i) {
        auto const& d=rigid_draws[i];
        auto const& mesh=rigid_meshes.at(d.mesh_key);
        commands->IASetVertexBuffers(0,1,&mesh.vertex_view);
        commands->IASetIndexBuffer(&mesh.index_view);
        commands->SetGraphicsRootConstantBufferView(1,
            rigid_constants->GetGPUVirtualAddress()+UINT64(i)*256u);
        commands->DrawIndexedInstanced(d.index_count,1,d.first_index,0,0);
    }
}
void RendererState::read_rigid_stats(
    NorthStarRigidInstanceStats& stats) const noexcept {
    stats={};
    stats.struct_size=sizeof(stats);
    stats.active_draws=static_cast<std::uint32_t>(rigid_draws.size());
    stats.resident_meshes=static_cast<std::uint32_t>(rigid_meshes.size());
    stats.resident_geometry_bytes=rigid_mesh_bytes;
    stats.lifetime_geometry_uploaded_bytes=rigid_uploaded_bytes;
    stats.last_transform_bytes=rigid_draws.size()*16u*sizeof(float);
    stats.last_material_constant_bytes=rigid_draws.size()*256u;
    stats.last_drawn_indices=rigid_last_indices;
}
} // namespace northstarcpp::render::d3d12::detail

// D3D12 GPU Hi-Z conservative occlusion for stable opaque material batches.
// GPU compute writes D3D12_DRAW_ARGUMENTS and ExecuteIndirect consumes them.
// Sky, alpha masks, rigid instances, editor picking and all CSM casters stay
// on their existing tested paths. No CPU visibility readback in production.
#include "renderer_private.hpp"
#include <northstarcpp/core/render_matrix_bridge.hpp>
#include "../shared/generated/renderer_inline_shaders.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

namespace northstarcpp::render::d3d12::detail {
namespace {
void check_cull(HRESULT code,char const* operation) {
    if(FAILED(code))
        throw std::runtime_error(std::string(operation)+
                                 " HRESULT="+std::to_string(unsigned(code)));
}
bool env_enabled(char const* key) {
    char text[8]{};
    return GetEnvironmentVariableA(key,text,DWORD(sizeof(text)))==1 &&
           text[0]=='1';
}
void transition(ID3D12GraphicsCommandList* cmd,ID3D12Resource* resource,
                D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after) {
    if(before==after)return;
    D3D12_RESOURCE_BARRIER b{};
    b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource=resource;
    b.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore=before;b.Transition.StateAfter=after;
    cmd->ResourceBarrier(1,&b);
}
} // namespace

void RendererState::destroy_hiz_cull_resources() noexcept {
    if(hiz_cull_candidates&&hiz_cull_candidate_mapped)
        hiz_cull_candidates->Unmap(0,nullptr);
    hiz_cull_candidate_mapped=nullptr;
    hiz_cull_candidates.Reset();
    hiz_cull_indirect.Reset();
    hiz_cull_readback.Reset();
    hiz_cull_descriptors.Reset();
    hiz_cull_signature.Reset();
    hiz_cull_pipeline.Reset();
    hiz_cull_command_signature.Reset();
    hiz_cull_scratch.clear();
    hiz_uploaded_candidates.reset();
    hiz_cull_enabled=false;hiz_cull_ready=false;hiz_cull_active=false;
    hiz_cull_qa=false;hiz_cull_qa_pending=false;
    hiz_cull_draw_count=hiz_cull_qa_count=0;
    hiz_cull_capacity=0;
    hiz_cull_history_frames=0;hiz_cull_history_signature=0;
    hiz_cull_output_state=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
}
void RendererState::create_hiz_cull_resources() {
    destroy_hiz_cull_resources();
    if(!hiz_enabled ||
       !(env_enabled("NORTHSTARCPP_ENABLE_HIZ_CULL")||
         env_enabled("NORTHSTARCPP_ENABLE_D3D12_HIZ_CULL")))
        return;
    // Size native GPU storage according to scene demand rather than
    // a fixed draw-count ceiling. D3D12 indirect indices remain uint32.
    const auto demand=std::max<std::size_t>(64u,material_draws.size());
    constexpr auto max_addressable=
        std::size_t(UINT32_MAX)/sizeof(HiZCullCandidate);
    std::size_t count=64u;
    while(count<demand && count<=max_addressable/2u)
        count*=2u;
    if(count<demand||count>max_addressable)
        throw std::length_error("D3D12 HiZ GPU candidate addressability overflow");
    hiz_cull_capacity=static_cast<UINT>(count);
    hiz_cull_qa=env_enabled("NORTHSTARCPP_D3D12_HIZ_CULL_VERIFY");
    try {
        // The candidate/indirect buffers are allocated once and reused.
        auto const candidate_bytes=UINT64(hiz_cull_capacity)*
                                   sizeof(HiZCullCandidate);
        auto const indirect_bytes=UINT64(hiz_cull_capacity)*
                                  sizeof(D3D12_DRAW_ARGUMENTS);
        auto const upload=heap(D3D12_HEAP_TYPE_UPLOAD);
        auto const gpu=heap(D3D12_HEAP_TYPE_DEFAULT);
        auto desc=memory(candidate_bytes);
        check_cull(device->CreateCommittedResource(&upload,
            D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr,IID_PPV_ARGS(&hiz_cull_candidates)),
            "CreateCommittedResource(HiZ candidate upload)");
        check_cull(hiz_cull_candidates->Map(0,nullptr,
            &hiz_cull_candidate_mapped),"Map(HiZ candidate upload)");
        desc=memory(indirect_bytes);
        desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        check_cull(device->CreateCommittedResource(&gpu,
            D3D12_HEAP_FLAG_NONE,&desc,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
            nullptr,IID_PPV_ARGS(&hiz_cull_indirect)),
            "CreateCommittedResource(HiZ indirect output)");
        if(hiz_cull_qa) {
            auto const readback=heap(D3D12_HEAP_TYPE_READBACK);
            desc=memory(indirect_bytes);
            check_cull(device->CreateCommittedResource(&readback,
                D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,
                nullptr,IID_PPV_ARGS(&hiz_cull_readback)),
                "CreateCommittedResource(HiZ indirect QA)");
        }

        D3D12_DESCRIPTOR_HEAP_DESC heap_desc{};
        heap_desc.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heap_desc.NumDescriptors=3;
        heap_desc.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check_cull(device->CreateDescriptorHeap(&heap_desc,
            IID_PPV_ARGS(&hiz_cull_descriptors)),
            "CreateDescriptorHeap(HiZ cull)");
        auto cursor=hiz_cull_descriptors->GetCPUDescriptorHandleForHeapStart();
        auto const stride=device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_SHADER_RESOURCE_VIEW_DESC pyramid{};
        pyramid.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        pyramid.Format=DXGI_FORMAT_R32_FLOAT;
        pyramid.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        pyramid.Texture2D.MostDetailedMip=0;
        pyramid.Texture2D.MipLevels=UINT(hiz_mips.size());
        device->CreateShaderResourceView(hiz_pyramid.Get(),&pyramid,cursor);
        cursor.ptr+=stride;
        D3D12_SHADER_RESOURCE_VIEW_DESC candidates{};
        candidates.Shader4ComponentMapping=
            D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        candidates.Format=DXGI_FORMAT_UNKNOWN;
        candidates.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;
        candidates.Buffer.NumElements=hiz_cull_capacity;
        candidates.Buffer.StructureByteStride=sizeof(HiZCullCandidate);
        device->CreateShaderResourceView(hiz_cull_candidates.Get(),
                                        &candidates,cursor);
        cursor.ptr+=stride;
        D3D12_UNORDERED_ACCESS_VIEW_DESC output{};
        output.Format=DXGI_FORMAT_UNKNOWN;
        output.ViewDimension=D3D12_UAV_DIMENSION_BUFFER;
        output.Buffer.NumElements=hiz_cull_capacity;
        output.Buffer.StructureByteStride=sizeof(D3D12_DRAW_ARGUMENTS);
        device->CreateUnorderedAccessView(hiz_cull_indirect.Get(),nullptr,
                                          &output,cursor);

        D3D12_DESCRIPTOR_RANGE ranges[2]{};
        ranges[0].RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        ranges[0].NumDescriptors=2;ranges[0].BaseShaderRegister=0;
        ranges[1].RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
        ranges[1].NumDescriptors=1;ranges[1].BaseShaderRegister=0;
        D3D12_ROOT_PARAMETER params[3]{};
        for(UINT i=0;i<2;++i) {
            params[i].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            params[i].DescriptorTable.NumDescriptorRanges=1;
            params[i].DescriptorTable.pDescriptorRanges=&ranges[i];
            params[i].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
        }
        params[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[2].Constants.ShaderRegister=0;
        params[2].Constants.Num32BitValues=4;
        params[2].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
        D3D12_ROOT_SIGNATURE_DESC root{};
        root.NumParameters=3;root.pParameters=params;
        root.Flags=D3D12_ROOT_SIGNATURE_FLAG_NONE;
        ComPtr<ID3DBlob> compiled_root,errors;
        auto hr=D3D12SerializeRootSignature(&root,
            D3D_ROOT_SIGNATURE_VERSION_1,&compiled_root,&errors);
        if(FAILED(hr)&&errors)
            throw std::runtime_error(std::string("HiZ cull RootSig: ")+
                static_cast<char const*>(errors->GetBufferPointer()));
        check_cull(hr,"D3D12SerializeRootSignature(HiZ cull)");
        check_cull(device->CreateRootSignature(
            0,compiled_root->GetBufferPointer(),compiled_root->GetBufferSize(),
            IID_PPV_ARGS(&hiz_cull_signature)),
            "CreateRootSignature(HiZ cull)");
        auto const& source=northstarcpp::shaders::d3d12_hiz_cull_hlsl;
        ComPtr<ID3DBlob> compute,compile_errors;
        hr=D3DCompile(source,sizeof(source)-1,"hiz_cull.hlsl",nullptr,nullptr,
                      "main","cs_5_0",
                      D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,
                      0,&compute,&compile_errors);
        if(FAILED(hr)&&compile_errors)
            throw std::runtime_error(std::string("HiZ cull HLSL: ")+
                static_cast<char const*>(compile_errors->GetBufferPointer()));
        check_cull(hr,"D3DCompile(HiZ cull)");
        D3D12_COMPUTE_PIPELINE_STATE_DESC pso{};
        pso.pRootSignature=hiz_cull_signature.Get();
        pso.CS={compute->GetBufferPointer(),compute->GetBufferSize()};
        check_cull(device->CreateComputePipelineState(&pso,
            IID_PPV_ARGS(&hiz_cull_pipeline)),
            "CreateComputePipelineState(HiZ cull)");
        D3D12_INDIRECT_ARGUMENT_DESC indirect{};
        indirect.Type=D3D12_INDIRECT_ARGUMENT_TYPE_DRAW;
        D3D12_COMMAND_SIGNATURE_DESC signature_desc{};
        signature_desc.ByteStride=sizeof(D3D12_DRAW_ARGUMENTS);
        signature_desc.NumArgumentDescs=1;
        signature_desc.pArgumentDescs=&indirect;
        check_cull(device->CreateCommandSignature(
            &signature_desc,nullptr,
            IID_PPV_ARGS(&hiz_cull_command_signature)),
            "CreateCommandSignature(HiZ DrawInstanced)");
        hiz_cull_enabled=true;
        std::fprintf(stderr,"[INFO] [render.d3d12.hiz.cull] "
            "compute+ExecuteIndirect ready, capacity=%u, QA=%d\n",
            unsigned(hiz_cull_capacity),int(hiz_cull_qa));
    }catch(...) {
        destroy_hiz_cull_resources();
        throw;
    }
}
void RendererState::prepare_hiz_cull_candidates(
    northstarcpp::math::float4x4 const& matrix,
    std::vector<Vertex> const& primitives,bool deferred) {
    hiz_cull_active=false;hiz_cull_draw_count=0;
    if(!hiz_cull_enabled)return;
    if(material_draws.size()>hiz_cull_capacity) {
        // A single frame in flight; RendererState::draw() has waited for
        // its fence before this upload/reallocation.
        try {create_hiz_cull_resources();}
        catch(std::exception const& error) {
            std::fprintf(stderr,
                "[WARN] [render.d3d12.hiz.cull] growth failed; "
                "falling back to direct draws: %s\n",error.what());
            destroy_hiz_cull_resources();
            return;
        }
    }
    if(!deferred || material_draws.empty() ||
       !rigid_draws.empty() || !layered_draws.empty() || !pick_cubes.empty() ||
       std::any_of(material_draws.begin(),material_draws.end(),
                   [](MaterialDraw const& draw){return draw.blend_mode==1;})) {
        hiz_cull_history_frames=0;
        return;
    }
    HiZFingerprint fingerprint;
    auto const view_projection=northstarcpp::math::row_major_bytes(matrix);
    fingerprint.append(view_projection);
    fingerprint.append(material_geometry_revision);
    fingerprint.append_bytes(primitives.data(), primitives.size()*sizeof(Vertex));
    auto const count=UINT(material_draws.size());
    fingerprint.append(count);
    for (UINT i=0; i<count; ++i) {
        auto const& draw=material_draws[i];
        auto const* pipeline=hot_pipeline(i);
        if (!pipeline)
            pipeline=draw.variant_pipeline ? draw.variant_pipeline.Get() : material_pipeline.Get();
        fingerprint.append_draw(draw.first,draw.count,draw.blend_mode,pipeline);
    }
    auto const hash=fingerprint.value();
    if(hash!=hiz_cull_history_signature) {
        hiz_cull_history_signature=hash;
        hiz_cull_history_frames=0;
    }else if(hiz_ready) {
        hiz_cull_history_frames=std::min(hiz_cull_history_frames+1u,3u);
    }
    if(!hiz_ready||hiz_cull_history_frames<2u)
        return;

    const HiZCandidateKey key{hash,width,height};
    if (!hiz_uploaded_candidates || !(*hiz_uploaded_candidates == key)) {
        hiz_cull_scratch.clear();
        hiz_cull_scratch.reserve(material_draws.size());
        const float mx=2.f/float(width),my=2.f/float(height);
        auto const& m=view_projection;
        auto clip_at=[&](std::size_t index) {
            auto const& v=material_cpu_vertices[index];
            return HiZClipPosition{
                v.x*m[0]+v.y*m[4]+v.z*m[8]+m[12],
                -(v.x*m[1]+v.y*m[5]+v.z*m[9]+m[13]),
                v.x*m[2]+v.y*m[6]+v.z*m[10]+m[14],
                v.x*m[3]+v.y*m[7]+v.z*m[11]+m[15]};
        };
        for (auto const& draw:material_draws)
            hiz_cull_scratch.push_back(make_hiz_candidate(draw.first,draw.count,
                material_cpu_vertices.size(),draw.blend_mode==0,mx,my,clip_at));

        std::memcpy(hiz_cull_candidate_mapped,hiz_cull_scratch.data(),
                    hiz_cull_scratch.size()*sizeof(HiZCullCandidate));
        hiz_uploaded_candidates=key;
    }
    hiz_cull_draw_count=count;hiz_cull_active=true;
}
void RendererState::record_hiz_cull_pass() {
    if(!hiz_cull_active||!hiz_cull_draw_count)return;
    transition(commands.Get(),hiz_cull_indirect.Get(),
        hiz_cull_output_state,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    ID3D12DescriptorHeap* heaps[]{hiz_cull_descriptors.Get()};
    commands->SetDescriptorHeaps(1,heaps);
    commands->SetComputeRootSignature(hiz_cull_signature.Get());
    commands->SetPipelineState(hiz_cull_pipeline.Get());
    auto base=hiz_cull_descriptors->GetGPUDescriptorHandleForHeapStart();
    UINT const stride=device->GetDescriptorHandleIncrementSize(
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto uav=base;uav.ptr+=UINT64(2)*stride;
    commands->SetComputeRootDescriptorTable(0,base);
    commands->SetComputeRootDescriptorTable(1,uav);
    UINT const constants[4]{hiz_cull_draw_count,width,height,
                            UINT(hiz_mips.size())};
    commands->SetComputeRoot32BitConstants(2,4,constants,0);
    commands->Dispatch((hiz_cull_draw_count+63u)/64u,1u,1u);
    if(hiz_cull_qa) {
        transition(commands.Get(),hiz_cull_indirect.Get(),
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_COPY_SOURCE);
        commands->CopyBufferRegion(hiz_cull_readback.Get(),0,
            hiz_cull_indirect.Get(),0,
            UINT64(hiz_cull_draw_count)*sizeof(D3D12_DRAW_ARGUMENTS));
        transition(commands.Get(),hiz_cull_indirect.Get(),
            D3D12_RESOURCE_STATE_COPY_SOURCE,
            D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
        hiz_cull_qa_pending=true;
        hiz_cull_qa_count=hiz_cull_draw_count;
    }else{
        transition(commands.Get(),hiz_cull_indirect.Get(),
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
    }
    hiz_cull_output_state=D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
}
void RendererState::poll_hiz_cull_qa() {
    if(!hiz_cull_qa_pending||!hiz_cull_readback)return;
    D3D12_RANGE region{0,SIZE_T(hiz_cull_qa_count)*
                       sizeof(D3D12_DRAW_ARGUMENTS)};
    void* mapped=nullptr;
    check_cull(hiz_cull_readback->Map(0,&region,&mapped),
               "Map(HiZ GPU cull commands)");
    auto const* data=static_cast<D3D12_DRAW_ARGUMENTS const*>(mapped);
    UINT suppressed=0;
    for(UINT i=0;i<hiz_cull_qa_count;++i)
        if(data[i].VertexCountPerInstance && !data[i].InstanceCount)
            ++suppressed;
    D3D12_RANGE empty{0,0};
    hiz_cull_readback->Unmap(0,&empty);
    std::fprintf(stderr,"[INFO] [render.d3d12.hiz.cull] "
        "GPU readback candidates=%u suppressed=%u\n",
        unsigned(hiz_cull_qa_count),unsigned(suppressed));
    hiz_cull_qa_pending=false;
    hiz_cull_qa_count=0;
    char expected[16]{};
    if(GetEnvironmentVariableA("NORTHSTARCPP_D3D12_HIZ_EXPECT_CULLED",
            expected,DWORD(sizeof(expected)))>0) {
        UINT min_count=0;
        if(std::sscanf(expected,"%u",&min_count)==1 &&
           suppressed<min_count)
            throw std::runtime_error(
                "D3D12 HiZ GPU culling: expected "+
                std::to_string(min_count)+" hidden draws, got "+
                std::to_string(suppressed));
    }
}
} // namespace northstarcpp::render::d3d12::detail

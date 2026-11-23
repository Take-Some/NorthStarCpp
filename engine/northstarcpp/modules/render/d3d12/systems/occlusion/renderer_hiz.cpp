// Native Direct3D 12 Hierarchical-Z pyramid: GPU R32_FLOAT mip reduction.
// Conventional [0,1] depth reduces MAX for conservative occlusion.
// Matches the Vulkan compute Hi-Z path and shared HiZ mip topology.
#include "renderer_private.hpp"
#include "../shared/generated/renderer_inline_shaders.hpp"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace northstarcpp::render::d3d12::detail {
namespace {
void check_hiz(HRESULT result,char const* operation) {
    if(FAILED(result))
        throw std::runtime_error(std::string(operation)+
            " HRESULT="+std::to_string(static_cast<unsigned>(result)));
}
bool enabled(char const* key) noexcept {
    char value[8]{};
    return GetEnvironmentVariableA(key,value,DWORD(sizeof(value)))==1 &&
           value[0]=='1';
}
UINT next_pow2(UINT value) {
    UINT out=1;
    while(out<value)out*=2u;
    return out;
}
void transition_mip(ID3D12GraphicsCommandList* cmd,
                    ID3D12Resource* resource,UINT mip,
                    D3D12_RESOURCE_STATES before,
                    D3D12_RESOURCE_STATES after) {
    if(before==after)return;
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource=resource;
    barrier.Transition.Subresource=mip;
    barrier.Transition.StateBefore=before;
    barrier.Transition.StateAfter=after;
    cmd->ResourceBarrier(1,&barrier);
}
} // namespace

void RendererState::destroy_hiz_resources() noexcept {
    destroy_hiz_cull_resources();
    hiz_qa_pending=false;
    hiz_ready=false;hiz_enabled=false;hiz_qa=false;
    hiz_mips.clear();
    hiz_width=hiz_height=0;
    hiz_qa_buffer.Reset();
    hiz_pyramid.Reset();
    hiz_descriptors.Reset();
    hiz_signature.Reset();
    hiz_pipeline.Reset();
}
void RendererState::ensure_hiz_resources() {
    bool const requested=enabled("NORTHSTARCPP_ENABLE_HIZ")||
                         enabled("NORTHSTARCPP_ENABLE_D3D12_HIZ");
    if(!requested||!width||!height) {
        hiz_enabled=false;
        return;
    }
    if(hiz_pyramid&&hiz_width==width&&hiz_height==height) {
        hiz_enabled=true;
        return;
    }
    destroy_hiz_resources();
    hiz_width=width;hiz_height=height;
    hiz_mips=northstarcpp::render::hiz_mip_sizes(width,height);
    hiz_qa=enabled("NORTHSTARCPP_D3D12_HIZ_VERIFY");
    try {
        // Pad the storage extent so the maximum ceil-halving chain fits
        // the hardware's legal mipLevel count for NPOT viewports.
        UINT const mip_count=UINT(hiz_mips.size());
        D3D12_RESOURCE_DESC texture{};
        texture.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        texture.Width=next_pow2(hiz_mips.front().width);
        texture.Height=next_pow2(hiz_mips.front().height);
        texture.DepthOrArraySize=1;
        texture.MipLevels=static_cast<UINT16>(mip_count);
        texture.Format=DXGI_FORMAT_R32_FLOAT;
        texture.SampleDesc.Count=1;
        texture.Layout=D3D12_TEXTURE_LAYOUT_UNKNOWN;
        texture.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        auto const gpu=heap(D3D12_HEAP_TYPE_DEFAULT);
        check_hiz(device->CreateCommittedResource(
            &gpu,D3D12_HEAP_FLAG_NONE,&texture,
            D3D12_RESOURCE_STATE_COMMON,nullptr,
            IID_PPV_ARGS(&hiz_pyramid)),"CreateCommittedResource(HiZ D3D12)");
        D3D12_DESCRIPTOR_HEAP_DESC descriptors{};
        descriptors.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        descriptors.NumDescriptors=2u*mip_count;
        descriptors.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check_hiz(device->CreateDescriptorHeap(
            &descriptors,IID_PPV_ARGS(&hiz_descriptors)),
            "CreateDescriptorHeap(HiZ D3D12)");
        UINT const stride=device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_CPU_DESCRIPTOR_HANDLE first=
            hiz_descriptors->GetCPUDescriptorHandleForHeapStart();
        for(UINT index=0;index<mip_count;++index) {
            auto source=first;source.ptr+=UINT64(2u*index)*stride;
            D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srv.Format=DXGI_FORMAT_R32_FLOAT;
            srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
            srv.Texture2D.MostDetailedMip=index==0?0u:index-1u;
            srv.Texture2D.MipLevels=1;
            device->CreateShaderResourceView(
                index==0?depth.Get():hiz_pyramid.Get(),&srv,source);
            auto output=source;output.ptr+=stride;
            D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
            uav.Format=DXGI_FORMAT_R32_FLOAT;
            uav.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;
            uav.Texture2D.MipSlice=index;
            device->CreateUnorderedAccessView(
                hiz_pyramid.Get(),nullptr,&uav,output);
        }
        D3D12_DESCRIPTOR_RANGE ranges[2]{};
        ranges[0].RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        ranges[0].NumDescriptors=1;
        ranges[0].BaseShaderRegister=0;
        ranges[0].OffsetInDescriptorsFromTableStart=0;
        ranges[1].RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
        ranges[1].NumDescriptors=1;
        ranges[1].BaseShaderRegister=0;
        ranges[1].OffsetInDescriptorsFromTableStart=0;
        D3D12_ROOT_PARAMETER parameters[3]{};
        for(UINT index=0;index<2;++index) {
            parameters[index].ParameterType=
                D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            parameters[index].DescriptorTable.NumDescriptorRanges=1;
            parameters[index].DescriptorTable.pDescriptorRanges=&ranges[index];
            parameters[index].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
        }
        parameters[2].ParameterType=
            D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        parameters[2].Constants.ShaderRegister=0;
        parameters[2].Constants.Num32BitValues=6;
        parameters[2].ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;
        D3D12_ROOT_SIGNATURE_DESC root{};
        root.NumParameters=3;root.pParameters=parameters;
        root.Flags=D3D12_ROOT_SIGNATURE_FLAG_NONE;
        ComPtr<ID3DBlob> signature_blob,signature_error;
        auto hr=D3D12SerializeRootSignature(
            &root,D3D_ROOT_SIGNATURE_VERSION_1,
            &signature_blob,&signature_error);
        if(FAILED(hr) && signature_error)
            throw std::runtime_error(
                std::string("HiZ root signature: ")+
                static_cast<char const*>(signature_error->GetBufferPointer()));
        check_hiz(hr,"D3D12SerializeRootSignature(HiZ)");
        check_hiz(device->CreateRootSignature(
            0,signature_blob->GetBufferPointer(),
            signature_blob->GetBufferSize(),IID_PPV_ARGS(&hiz_signature)),
            "CreateRootSignature(HiZ)");
        ComPtr<ID3DBlob> compute,compile_errors;
        auto const& source=northstarcpp::shaders::d3d12_hiz_reduce_hlsl;
        hr=D3DCompile(source,sizeof(source)-1,"HiZ_reduce.hlsl",
            nullptr,nullptr,"main","cs_5_0",
            D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,
            0,&compute,&compile_errors);
        if(FAILED(hr) && compile_errors)
            throw std::runtime_error(
                std::string("HiZ CS compilation: ")+
                static_cast<char const*>(compile_errors->GetBufferPointer()));
        check_hiz(hr,"D3DCompile(HiZ CS)");
        D3D12_COMPUTE_PIPELINE_STATE_DESC pso{};
        pso.pRootSignature=hiz_signature.Get();
        pso.CS={compute->GetBufferPointer(),compute->GetBufferSize()};
        check_hiz(device->CreateComputePipelineState(
            &pso,IID_PPV_ARGS(&hiz_pipeline)),
            "CreateComputePipelineState(HiZ)");
        if(hiz_qa) {
            auto output=memory(256u);
            auto const host=heap(D3D12_HEAP_TYPE_READBACK);
            check_hiz(device->CreateCommittedResource(
                &host,D3D12_HEAP_FLAG_NONE,&output,
                D3D12_RESOURCE_STATE_COPY_DEST,nullptr,
                IID_PPV_ARGS(&hiz_qa_buffer)),
                "CreateCommittedResource(HiZ QA readback)");
        }
        hiz_enabled=true;
        // Optional indirect visibility must not fail the renderer bootstrap:
        // depth pyramid and direct draws remain valid under GPU memory pressure.
        try {create_hiz_cull_resources();}
        catch(std::exception const& error) {
            std::fprintf(stderr,
                "[WARN] [render.d3d12.hiz.cull] disabled: %s\n",
                error.what());
            destroy_hiz_cull_resources();
        }
        std::fprintf(stderr,
            "[INFO] [render.d3d12.hiz] GPU max-depth pyramid=%ux%u "
            "mips=%u readback=%d\n",
            unsigned(width),unsigned(height),unsigned(mip_count),
            int(hiz_qa));
    } catch(...) {
        destroy_hiz_resources();
        throw;
    }
}
void RendererState::record_hiz_pass(FramePassContext& context) {
    if(!hiz_enabled||!hiz_pyramid)return;
    // Render Graph has finished opaque GBuffer writes. Depth must be
    // both compute-readable (NPSR) and later pixel-shader-readable (PSR).
    auto& states=context.states;
    states.transition(commands.Get(),depth.Get(),
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE|
        D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    ID3D12DescriptorHeap* heaps[]{hiz_descriptors.Get()};
    commands->SetDescriptorHeaps(1,heaps);
    commands->SetComputeRootSignature(hiz_signature.Get());
    commands->SetPipelineState(hiz_pipeline.Get());
    auto heap_base=hiz_descriptors->GetGPUDescriptorHandleForHeapStart();
    UINT const stride=device->GetDescriptorHandleIncrementSize(
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto const level_count=UINT(hiz_mips.size());
    for(UINT index=0;index<level_count;++index) {
        // Individually tracked subresources: the previous mip remains
        // SRV while the current mip is UAV. Never globally bind a texture
        // as SRV and UAV in conflicting states.
        transition_mip(commands.Get(),hiz_pyramid.Get(),index,
            hiz_ready?D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE:
                      D3D12_RESOURCE_STATE_COMMON,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        auto srv=heap_base;srv.ptr+=UINT64(2u*index)*stride;
        auto uav=srv;uav.ptr+=stride;
        commands->SetComputeRootDescriptorTable(0,srv);
        commands->SetComputeRootDescriptorTable(1,uav);
        auto const source=index==0?
            northstarcpp::render::HiZMip{width,height}:hiz_mips[index-1];
        auto const dest=hiz_mips[index];
        UINT constants[6]{source.width,source.height,
                           dest.width,dest.height,0u,0u};
        commands->SetComputeRoot32BitConstants(2,6,constants,0);
        commands->Dispatch((dest.width+7u)/8u,(dest.height+7u)/8u,1);
        transition_mip(commands.Get(),hiz_pyramid.Get(),index,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }
    if(hiz_qa) {
        // QA-only one-pixel GPU readback from the level-zero receiver.
        transition_mip(commands.Get(),hiz_pyramid.Get(),0,
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
            D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION source{};
        source.pResource=hiz_pyramid.Get();
        source.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        source.SubresourceIndex=0;
        D3D12_TEXTURE_COPY_LOCATION target{};
        target.pResource=hiz_qa_buffer.Get();
        target.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        target.PlacedFootprint.Footprint.Format=DXGI_FORMAT_R32_FLOAT;
        target.PlacedFootprint.Footprint.Width=1;
        target.PlacedFootprint.Footprint.Height=1;
        target.PlacedFootprint.Footprint.Depth=1;
        target.PlacedFootprint.Footprint.RowPitch=256;
        D3D12_BOX centre{};
        centre.left=hiz_mips.front().width/2;
        centre.top=hiz_mips.front().height/2;
        centre.right=centre.left+1;
        centre.bottom=centre.top+1;
        centre.front=0;centre.back=1;
        commands->CopyTextureRegion(&target,0,0,0,&source,&centre);
        transition_mip(commands.Get(),hiz_pyramid.Get(),0,
            D3D12_RESOURCE_STATE_COPY_SOURCE,
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        hiz_qa_pending=true;
    }
    states.transition(commands.Get(),depth.Get(),
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    hiz_ready=true;
}
void RendererState::poll_hiz_qa() {
    if(!hiz_qa||!hiz_qa_pending||!hiz_qa_buffer)return;
    // The renderer's single frame-in-flight fence is already completed.
    D3D12_RANGE read_range{0,4};
    void* mapped=nullptr;
    check_hiz(hiz_qa_buffer->Map(0,&read_range,&mapped),"Map(HiZ QA)");
    float z=0.f;
    std::memcpy(&z,mapped,sizeof(z));
    D3D12_RANGE no_writes{0,0};
    hiz_qa_buffer->Unmap(0,&no_writes);
    hiz_qa_pending=false;
    if(!std::isfinite(z)||z<0.f||z>1.f)
        throw std::runtime_error("D3D12 HiZ depth pyramid produced nonfinite/out-of-range data");
    std::fprintf(stderr,
        "[INFO] [render.d3d12.hiz] GPU sampled mip0 centre depth=%.6f\n",
        double(z));
    if(enabled("NORTHSTARCPP_D3D12_HIZ_EXPECT_SURFACE") && z>=.9999f)
        throw std::runtime_error("D3D12 HiZ QA: expected opaque central surface depth < 1");
}
} // namespace northstarcpp::render::d3d12::detail

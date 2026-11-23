#pragma once
// D3D12: GPU compacted particle buffer + GPU-generated indirect draw command
// -> offscreen color target -> real GPU readback. No CPU vertex expansion.
#include <fstream>
#include <iterator>
#include <string>
struct D3D12ParticleIndirectDraw {
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    ComPtr<ID3D12CommandSignature> signature;
    ComPtr<ID3D12DescriptorHeap> rtv_heap;
    ComPtr<ID3D12Resource> target,readback;
    static constexpr UINT width=64,height=64,pitch=256;
    void encode(ID3D12Device* device,ID3D12GraphicsCommandList* cmd,
                ID3D12Resource* gpu_particles,ID3D12Resource* gpu_args,
                const char* shader_path){
        std::ifstream input(shader_path,std::ios::binary);
        ck(bool(input),"Indirect draw HLSL missing");
        std::string source{std::istreambuf_iterator<char>(input),{}};
        ComPtr<ID3DBlob> vertex,pixel,errors;
        hr(D3DCompile(source.data(),source.size(),shader_path,nullptr,nullptr,
             "vs_main","vs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,
             vertex.GetAddressOf(),errors.ReleaseAndGetAddressOf()),
             "Compile particle indirect VS");
        hr(D3DCompile(source.data(),source.size(),shader_path,nullptr,nullptr,
             "ps_main","ps_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,
             pixel.GetAddressOf(),errors.ReleaseAndGetAddressOf()),
             "Compile particle indirect PS");
        D3D12_ROOT_PARAMETER param{};
        param.ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
        param.Descriptor.ShaderRegister=0;
        param.ShaderVisibility=D3D12_SHADER_VISIBILITY_VERTEX;
        D3D12_ROOT_SIGNATURE_DESC rd{};
        rd.NumParameters=1;rd.pParameters=&param;
        D3D12_INDIRECT_ARGUMENT_DESC draw{};
        draw.Type=D3D12_INDIRECT_ARGUMENT_TYPE_DRAW;
        D3D12_COMMAND_SIGNATURE_DESC cd{};
        cd.ByteStride=sizeof(DrawInstancedIndirect);
        cd.NumArgumentDescs=1;cd.pArgumentDescs=&draw;
        hr(device->CreateCommandSignature(&cd,nullptr,IID_PPV_ARGS(&signature)),
            "D3D12 DRAW command signature");
        ComPtr<ID3DBlob> binary;
        hr(D3D12SerializeRootSignature(&rd,D3D_ROOT_SIGNATURE_VERSION_1,
            binary.GetAddressOf(),nullptr),"D3D12 draw root serialize");
        hr(device->CreateRootSignature(0,binary->GetBufferPointer(),
            binary->GetBufferSize(),IID_PPV_ARGS(&root)),"D3D12 draw root");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC ps{};
        ps.pRootSignature=root.Get();
        ps.VS={vertex->GetBufferPointer(),vertex->GetBufferSize()};
        ps.PS={pixel->GetBufferPointer(),pixel->GetBufferSize()};
        ps.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
        ps.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        ps.RasterizerState.DepthClipEnable=TRUE;
        ps.BlendState.RenderTarget[0].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
        ps.DepthStencilState.DepthEnable=FALSE;
        ps.DepthStencilState.StencilEnable=FALSE;
        ps.SampleMask=UINT_MAX;
        ps.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        ps.NumRenderTargets=1;
        ps.RTVFormats[0]=DXGI_FORMAT_R8G8B8A8_UNORM;
        ps.SampleDesc.Count=1;
        hr(device->CreateGraphicsPipelineState(&ps,IID_PPV_ARGS(&pipeline)),
            "Particle indirect graphics pipeline");
        D3D12_HEAP_PROPERTIES h{};
        h.Type=D3D12_HEAP_TYPE_DEFAULT;
        h.CreationNodeMask=1;h.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC texture{};
        texture.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        texture.Width=width;texture.Height=height;
        texture.DepthOrArraySize=1;texture.MipLevels=1;
        texture.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        texture.SampleDesc.Count=1;
        texture.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_CLEAR_VALUE cv{};cv.Format=texture.Format;cv.Color[3]=1.f;
        hr(device->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&texture,
            D3D12_RESOURCE_STATE_RENDER_TARGET,&cv,IID_PPV_ARGS(&target)),
            "Create particle graphics target");
        readback=buffer(device,UINT64(pitch)*height,
             D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.NumDescriptors=1;hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        hr(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&rtv_heap)),
            "Create particle RTV");
        auto rtv=rtv_heap->GetCPUDescriptorHandleForHeapStart();
        device->CreateRenderTargetView(target.Get(),nullptr,rtv);
        barrier(cmd,gpu_particles,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        barrier(cmd,gpu_args,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
        const float clear[4]{0,0,0,1};
        cmd->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
        cmd->ClearRenderTargetView(rtv,clear,0,nullptr);
        D3D12_VIEWPORT vp{0,0,float(width),float(height),0,1};
        D3D12_RECT sc{0,0,LONG(width),LONG(height)};
        cmd->RSSetViewports(1,&vp);cmd->RSSetScissorRects(1,&sc);
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cmd->SetGraphicsRootSignature(root.Get());
        cmd->SetGraphicsRootShaderResourceView(0,gpu_particles->GetGPUVirtualAddress());
        cmd->SetPipelineState(pipeline.Get());
        cmd->ExecuteIndirect(signature.Get(),1,gpu_args,0,nullptr,0);
        barrier(cmd,target.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION dst{},src{};
        dst.pResource=readback.Get();
        dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Footprint.Format=texture.Format;
        dst.PlacedFootprint.Footprint.Width=width;
        dst.PlacedFootprint.Footprint.Height=height;
        dst.PlacedFootprint.Footprint.Depth=1;
        dst.PlacedFootprint.Footprint.RowPitch=pitch;
        src.pResource=target.Get();src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        cmd->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        barrier(cmd,gpu_particles,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                D3D12_RESOURCE_STATE_COPY_SOURCE);
        barrier(cmd,gpu_args,D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT,
                D3D12_RESOURCE_STATE_COPY_SOURCE);
    }
    void verify(){
        void* map=nullptr;
        D3D12_RANGE range{0,UINT64(pitch)*height};
        hr(readback->Map(0,&range,&map),"Read back GPU indirect pixels");
        const auto* pixels=static_cast<unsigned char*>(map);
        const auto offset=32*pitch+32*4;
        const bool actual=pixels[offset]>160 && pixels[offset+1]>10 &&
                          pixels[offset+2]<120;
        D3D12_RANGE no_write{0,0};
        readback->Unmap(0,&no_write);
        ck(actual,"GPU ExecuteIndirect produced no visible particle pixels");
    }
};

// GPU compute acceptance: same 48-byte layout, 60 dispatches as Vulkan.
// Real Direct3D12 ExecuteCommandLists and UAV readback, not a CPU emulation.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>
using Microsoft::WRL::ComPtr;
namespace {
void req(bool ok,const char* reason){if(!ok)throw std::runtime_error(reason);}
void ck(HRESULT r,const char* reason){if(FAILED(r))throw std::runtime_error(reason);}
struct alignas(16) Particle {float position_age[4];float velocity_drag[4];float params[4];};
static_assert(sizeof(Particle)==48);
struct Step {float dt;std::uint32_t count;};
D3D12_HEAP_PROPERTIES heap(D3D12_HEAP_TYPE t) {
    D3D12_HEAP_PROPERTIES x{};x.Type=t;x.CreationNodeMask=1;x.VisibleNodeMask=1;return x;
}
D3D12_RESOURCE_DESC buf(std::size_t len,D3D12_RESOURCE_FLAGS flags) {
    D3D12_RESOURCE_DESC x{};
    x.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;x.Width=len;
    x.Height=1;x.DepthOrArraySize=1;x.MipLevels=1;
    x.SampleDesc.Count=1;x.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;x.Flags=flags;
    return x;
}
D3D12_RESOURCE_BARRIER transition(ID3D12Resource* r,D3D12_RESOURCE_STATES a,
                                  D3D12_RESOURCE_STATES b) {
    D3D12_RESOURCE_BARRIER x{};x.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    x.Transition.pResource=r;x.Transition.StateBefore=a;x.Transition.StateAfter=b;
    x.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    return x;
}
}
int main(int argc,char** argv){
try{
    req(argc==2,"HLSL path expected");
    std::ifstream src(argv[1],std::ios::binary);
    req(bool(src),"HLSL source missing");
    const std::string hlsl{std::istreambuf_iterator<char>(src),{}};
    ComPtr<ID3DBlob> shader,errors;
    const HRESULT compiled=D3DCompile(hlsl.data(),hlsl.size(),argv[1],nullptr,
        nullptr,"main","cs_5_0",D3DCOMPILE_ENABLE_STRICTNESS,0,
        shader.GetAddressOf(),errors.GetAddressOf());
    if(FAILED(compiled)&&errors)std::cerr<<static_cast<char const*>(
        errors->GetBufferPointer())<<"\n";
    ck(compiled,"D3DCompile GPU particle compute");
    ComPtr<ID3D12Device> device;
    bool warp=false;
    if(FAILED(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,
        IID_PPV_ARGS(&device)))) {
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter1> adapter;
        ck(CreateDXGIFactory1(IID_PPV_ARGS(&factory)),"CreateDXGIFactory");
        ck(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)),"EnumWarpAdapter");
        ck(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,
           IID_PPV_ARGS(&device)),"D3D12CreateDevice(WARP)");
        warp=true;
    }
    D3D12_COMMAND_QUEUE_DESC qd{};qd.Type=D3D12_COMMAND_LIST_TYPE_COMPUTE;
    ComPtr<ID3D12CommandQueue> queue;
    ck(device->CreateCommandQueue(&qd,IID_PPV_ARGS(&queue)),"Create compute queue");
    D3D12_ROOT_PARAMETER root[2]{};
    root[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;
    root[0].Descriptor.ShaderRegister=0;
    root[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    root[1].Constants.Num32BitValues=2;
    root[1].Constants.ShaderRegister=0;
    D3D12_ROOT_SIGNATURE_DESC rs{};rs.NumParameters=2;rs.pParameters=root;
    ComPtr<ID3DBlob> serial;
    ck(D3D12SerializeRootSignature(&rs,D3D_ROOT_SIGNATURE_VERSION_1,
        serial.GetAddressOf(),nullptr),"D3D12SerializeRootSignature");
    ComPtr<ID3D12RootSignature> signature;
    ck(device->CreateRootSignature(0,serial->GetBufferPointer(),
        serial->GetBufferSize(),IID_PPV_ARGS(&signature)),"CreateRootSignature");
    D3D12_COMPUTE_PIPELINE_STATE_DESC ps{};
    ps.pRootSignature=signature.Get();
    ps.CS={shader->GetBufferPointer(),shader->GetBufferSize()};
    ComPtr<ID3D12PipelineState> pipeline;
    ck(device->CreateComputePipelineState(&ps,IID_PPV_ARGS(&pipeline)),
       "CreateComputePipelineState");
    constexpr std::uint32_t count=8192,iterations=60;
    std::vector<Particle> initial(count);
    for(std::uint32_t i=0;i<count;++i){
        auto& p=initial[i];
        p.position_age[0]=float(i%10);
        p.position_age[1]=2;
        p.position_age[2]=float(i%100)/10;
        p.velocity_drag[0]=3;p.velocity_drag[1]=6;p.velocity_drag[3]=2;
        p.params[0]=i==1?.02f:10.f;p.params[1]=9.81f;p.params[2]=.03f;p.params[3]=1;
    }
    const auto size=initial.size()*sizeof(Particle);
    const auto gpu_heap=heap(D3D12_HEAP_TYPE_DEFAULT);
    const auto upload_heap=heap(D3D12_HEAP_TYPE_UPLOAD);
    const auto read_heap=heap(D3D12_HEAP_TYPE_READBACK);
    const auto gpu_desc=buf(size,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const auto cpu_desc=buf(size,D3D12_RESOURCE_FLAG_NONE);
    ComPtr<ID3D12Resource> gpu,upload,readback;
    ck(device->CreateCommittedResource(&gpu_heap,D3D12_HEAP_FLAG_NONE,&gpu_desc,
        D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&gpu)),"Create GPU UAV");
    ck(device->CreateCommittedResource(&upload_heap,D3D12_HEAP_FLAG_NONE,&cpu_desc,
        D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,
        IID_PPV_ARGS(&upload)),"Create upload buffer");
    ck(device->CreateCommittedResource(&read_heap,D3D12_HEAP_FLAG_NONE,&cpu_desc,
        D3D12_RESOURCE_STATE_COPY_DEST,nullptr,
        IID_PPV_ARGS(&readback)),"Create readback buffer");
    void* mapped=nullptr;
    D3D12_RANGE empty{0,0};
    ck(upload->Map(0,&empty,&mapped),"Map upload");
    std::memcpy(mapped,initial.data(),size);upload->Unmap(0,nullptr);
    ComPtr<ID3D12CommandAllocator> allocator;
    ck(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COMPUTE,
        IID_PPV_ARGS(&allocator)),"Create allocator");
    ComPtr<ID3D12GraphicsCommandList> list;
    ck(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_COMPUTE,
       allocator.Get(),pipeline.Get(),IID_PPV_ARGS(&list)),"Create command list");
    list->CopyBufferRegion(gpu.Get(),0,upload.Get(),0,size);
    auto b=transition(gpu.Get(),D3D12_RESOURCE_STATE_COPY_DEST,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    list->ResourceBarrier(1,&b);
    list->SetPipelineState(pipeline.Get());
    list->SetComputeRootSignature(signature.Get());
    list->SetComputeRootUnorderedAccessView(0,gpu->GetGPUVirtualAddress());
    Step step{.01f,count};
    for(unsigned i=0;i<iterations;++i){
        list->SetComputeRoot32BitConstants(1,2,&step,0);
        list->Dispatch((count+63u)/64u,1,1);
        D3D12_RESOURCE_BARRIER sync{};
        sync.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
        sync.UAV.pResource=gpu.Get();
        list->ResourceBarrier(1,&sync);
    }
    b=transition(gpu.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->ResourceBarrier(1,&b);
    list->CopyBufferRegion(readback.Get(),0,gpu.Get(),0,size);
    ck(list->Close(),"Close compute command list");
    ID3D12CommandList* cmds[]={list.Get()};
    queue->ExecuteCommandLists(1,cmds);
    ComPtr<ID3D12Fence> fence;
    ck(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,
        IID_PPV_ARGS(&fence)),"Create fence");
    ck(queue->Signal(fence.Get(),1),"Signal fence");
    HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    req(bool(event),"CreateEvent failed");
    ck(fence->SetEventOnCompletion(1,event),"Fence completion");
    const DWORD result=WaitForSingleObject(event,20000);
    CloseHandle(event);
    req(result==WAIT_OBJECT_0,"GPU compute timeout");
    D3D12_RANGE all{0,size};
    ck(readback->Map(0,&all,&mapped),"Map GPU readback");
    std::vector<Particle> actual(count);
    std::memcpy(actual.data(),mapped,size);
    readback->Unmap(0,&empty);
    float x=0,y=2,vx=3,vy=6;
    for(unsigned i=0;i<iterations;++i){
        float const attenuation=std::exp(-.02f);
        float const travel=(1.f-attenuation)/2.f;
        x+=vx*travel;y+=vy*travel-.5f*9.81f*.0001f;
        vx*=attenuation;vy=vy*attenuation-.0981f;
    }
    req(std::abs(actual[0].position_age[0]-x)<.006f,"GPU X differs");
    req(std::abs(actual[0].position_age[1]-y)<.006f,"GPU Y differs");
    req(std::abs(actual[0].position_age[3]-.6f)<.0002f,"GPU age differs");
    req(std::abs(actual[1].position_age[3]-.02f)<.0001f,
        "Expired GPU particle continues to evolve");
    req(std::abs(actual[4096].position_age[0]-
        (initial[4096].position_age[0]+x))<.006f,
        "Out-of-workgroup GPU dispatch failed");
    std::cout<<"PASS NorthStar D3D12 GPU particle compute "
             <<(warp?"WARP":"hardware")<<" "<<count<<" particles "
             <<iterations<<" dispatches\n";
    return 0;
}catch(std::exception const& e){
    std::cerr<<"FAIL NorthStar D3D12 compute: "<<e.what()<<"\n";return 1;
}
}

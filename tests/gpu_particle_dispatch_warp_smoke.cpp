// A real WARP GPU execution of the canonical 64-byte particle compute stage.
// Isolated QA only: production D3D12/Vulkan dispatch and render-graph
// collision stages are separate integration tasks.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include "../engine/northstarcpp/modules/render/shared/vfx/gpu_particles.hpp"
#include <northstarcpp/sky_wind.hpp>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
using Microsoft::WRL::ComPtr;
using northstarcpp::render::particles::GpuParticle;
using northstarcpp::render::particles::GpuFrame;
static void need(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
static void hr(HRESULT result,const char* msg){
    if(FAILED(result)) {
        std::fprintf(stderr,"%s HRESULT 0x%08lx\n",msg,(unsigned long)result);
        throw std::runtime_error(msg);
    }
}
static D3D12_HEAP_PROPERTIES heap(D3D12_HEAP_TYPE t) {
    D3D12_HEAP_PROPERTIES h{};h.Type=t;
    h.CreationNodeMask=h.VisibleNodeMask=1;return h;
}
static D3D12_RESOURCE_DESC desc(UINT64 bytes,D3D12_RESOURCE_FLAGS flags) {
    D3D12_RESOURCE_DESC d{};
    d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width=bytes;d.Height=1;d.DepthOrArraySize=1;
    d.MipLevels=1;d.SampleDesc.Count=1;
    d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;d.Flags=flags;
    return d;
}
static ComPtr<ID3D12Resource> buffer(ID3D12Device* dev,UINT64 bytes,
    D3D12_HEAP_TYPE type,D3D12_RESOURCE_FLAGS flags,
    D3D12_RESOURCE_STATES state) {
    auto h=heap(type);auto d=desc(bytes,flags);
    ComPtr<ID3D12Resource> r;
    hr(dev->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&d,
        state,nullptr,IID_PPV_ARGS(&r)),"GPU buffer");
    return r;
}
static void upload(ID3D12Resource* r,const void* src,size_t size) {
    void* mapped=nullptr;hr(r->Map(0,nullptr,&mapped),"map upload");
    std::memcpy(mapped,src,size);r->Unmap(0,nullptr);
}
static D3D12_RESOURCE_BARRIER transition(ID3D12Resource* r,
    D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource=r;
    b.Transition.StateBefore=from;b.Transition.StateAfter=to;
    b.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    return b;
}
int main(int argc,char** argv){
try{
    need(argc==2,"Expected canonical particle_simulate.hlsl path");
    ComPtr<IDXGIFactory4> factory;
    hr(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)),"DXGI");
    ComPtr<IDXGIAdapter> warp;
    hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)),"WARP adapter");
    ComPtr<ID3D12Device> device;
    hr(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,
        IID_PPV_ARGS(&device)),"D3D12 WARP");
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC q{};q.Type=D3D12_COMMAND_LIST_TYPE_COMPUTE;
    hr(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)),"GPU queue");
    ComPtr<ID3D12CommandAllocator> allocator;
    hr(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COMPUTE,
        IID_PPV_ARGS(&allocator)),"GPU allocator");
    ComPtr<ID3D12GraphicsCommandList> command;
    hr(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_COMPUTE,
        allocator.Get(),nullptr,IID_PPV_ARGS(&command)),"GPU command list");
    D3D12_DESCRIPTOR_RANGE ranges[2]{};
    ranges[0].RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    ranges[0].NumDescriptors=1;ranges[0].OffsetInDescriptorsFromTableStart=
        D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    ranges[1].RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    ranges[1].NumDescriptors=4;ranges[1].OffsetInDescriptorsFromTableStart=
        D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    D3D12_ROOT_PARAMETER params[3]{};
    params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[0].Descriptor.ShaderRegister=0;
    for(int i=0;i<2;++i){
        params[i+1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[i+1].DescriptorTable.NumDescriptorRanges=1;
        params[i+1].DescriptorTable.pDescriptorRanges=&ranges[i];
    }
    D3D12_ROOT_SIGNATURE_DESC root_desc{};
    root_desc.NumParameters=3;root_desc.pParameters=params;
    ComPtr<ID3DBlob> blob,errors;
    hr(D3D12SerializeRootSignature(&root_desc,D3D_ROOT_SIGNATURE_VERSION_1,
        &blob,&errors),"GPU root serialize");
    ComPtr<ID3D12RootSignature> root;
    hr(device->CreateRootSignature(0,blob->GetBufferPointer(),
        blob->GetBufferSize(),IID_PPV_ARGS(&root)),"GPU root");
    std::ifstream stream(argv[1],std::ios::binary);
    need(stream.good(),"Missing canonical HLSL source");
    std::string source((std::istreambuf_iterator<char>(stream)),
        std::istreambuf_iterator<char>());
    D3D_SHADER_MACRO macros[]={{"NS_GPU_DISABLE_DEPTH","1"},{nullptr,nullptr}};
    ComPtr<ID3DBlob> shader,error;
    auto compiled=D3DCompile(source.data(),source.size(),argv[1],macros,
        nullptr,"cs_simulate","cs_5_0",0,0,&shader,&error);
    if(error)std::fprintf(stderr,"%.*s\n",int(error->GetBufferSize()),
        (const char*)error->GetBufferPointer());
    hr(compiled,"GPU particle shader");
    D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline{};
    pipeline.pRootSignature=root.Get();
    pipeline.CS={shader->GetBufferPointer(),shader->GetBufferSize()};
    ComPtr<ID3D12PipelineState> pso;
    hr(device->CreateComputePipelineState(&pipeline,
        IID_PPV_ARGS(&pso)),"GPU particle PSO");
    constexpr UINT capacity=64;
    constexpr UINT bytes=capacity*sizeof(GpuParticle);
    auto input=buffer(device.Get(),bytes,D3D12_HEAP_TYPE_UPLOAD,
        D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_GENERIC_READ);
    auto uniform=buffer(device.Get(),256,D3D12_HEAP_TYPE_UPLOAD,
        D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_GENERIC_READ);
    auto zero=buffer(device.Get(),16,D3D12_HEAP_TYPE_UPLOAD,
        D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_GENERIC_READ);
    auto output=buffer(device.Get(),bytes,D3D12_HEAP_TYPE_DEFAULT,
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    auto counter=buffer(device.Get(),16,D3D12_HEAP_TYPE_DEFAULT,
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_COPY_DEST);
    auto draw_args=buffer(device.Get(),16,D3D12_HEAP_TYPE_DEFAULT,
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    auto dead=buffer(device.Get(),capacity*4,D3D12_HEAP_TYPE_DEFAULT,
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    auto readback=buffer(device.Get(),bytes+16,D3D12_HEAP_TYPE_READBACK,
        D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_COPY_DEST);
    std::array<GpuParticle,capacity> seeds{};
    seeds[0].position_age={0.f,10.f,0.f,0.f};
    seeds[0].velocity_life={0.f,-5.f,0.f,2.f};
    seeds[0].visual={.03f,.2f,9.81f,0.f};
    seeds[0].metadata={7u,19u,42u,0u}; // rain
    upload(input.Get(),seeds.data(),sizeof(seeds));
    const auto wind=northstarcpp::SkyWindField::sample(1.,.03,120.,0.);
    GpuFrame frame{};
    frame.time_wind={.1f,1.f,float(wind.x_mps),float(wind.z_mps)};
    frame.camera_ground={0.f,0.f,0.f,9.6f};
    frame.counts_flags={1u,capacity,0u,1u}; // ground collision
    frame.collision_soft={.001f,.05f,.20f,0.f};
    upload(uniform.Get(),&frame,sizeof(frame));
    std::array<UINT,4> zeros{};upload(zero.Get(),zeros.data(),16);
    D3D12_DESCRIPTOR_HEAP_DESC dh{};
    dh.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    dh.NumDescriptors=5;dh.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ComPtr<ID3D12DescriptorHeap> descriptors;
    hr(device->CreateDescriptorHeap(&dh,IID_PPV_ARGS(&descriptors)),
        "Descriptor heap");
    UINT const step=device->GetDescriptorHandleIncrementSize(dh.Type);
    auto handle=descriptors->GetCPUDescriptorHandleForHeapStart();
    D3D12_SHADER_RESOURCE_VIEW_DESC sr{};
    sr.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sr.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;
    sr.Buffer.NumElements=capacity;sr.Buffer.StructureByteStride=sizeof(GpuParticle);
    device->CreateShaderResourceView(input.Get(),&sr,handle);
    D3D12_UNORDERED_ACCESS_VIEW_DESC uv{};
    uv.ViewDimension=D3D12_UAV_DIMENSION_BUFFER;
    uv.Buffer.NumElements=capacity;uv.Buffer.StructureByteStride=sizeof(GpuParticle);
    handle.ptr+=step;
    device->CreateUnorderedAccessView(output.Get(),nullptr,&uv,handle);
    uv.Format=DXGI_FORMAT_R32_TYPELESS;
    uv.Buffer.NumElements=4;uv.Buffer.StructureByteStride=0;
    uv.Buffer.Flags=D3D12_BUFFER_UAV_FLAG_RAW;
    handle.ptr+=step;
    device->CreateUnorderedAccessView(counter.Get(),nullptr,&uv,handle);
    handle.ptr+=step;
    device->CreateUnorderedAccessView(draw_args.Get(),nullptr,&uv,handle);
    uv.Format=DXGI_FORMAT_UNKNOWN;
    uv.Buffer.NumElements=capacity;uv.Buffer.StructureByteStride=4;
    uv.Buffer.Flags=D3D12_BUFFER_UAV_FLAG_NONE;
    handle.ptr+=step;
    device->CreateUnorderedAccessView(dead.Get(),nullptr,&uv,handle);
    command->CopyBufferRegion(counter.Get(),0,zero.Get(),0,16);
    auto initial=transition(counter.Get(),D3D12_RESOURCE_STATE_COPY_DEST,
                            D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    command->ResourceBarrier(1,&initial);
    command->SetPipelineState(pso.Get());
    command->SetComputeRootSignature(root.Get());
    ID3D12DescriptorHeap* heaps[]={descriptors.Get()};
    command->SetDescriptorHeaps(1,heaps);
    command->SetComputeRootConstantBufferView(0,uniform->GetGPUVirtualAddress());
    auto gpu=descriptors->GetGPUDescriptorHandleForHeapStart();
    command->SetComputeRootDescriptorTable(1,gpu);
    gpu.ptr+=step;command->SetComputeRootDescriptorTable(2,gpu);
    command->Dispatch(1,1,1);
    D3D12_RESOURCE_BARRIER transitions[2]{
        transition(output.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                   D3D12_RESOURCE_STATE_COPY_SOURCE),
        transition(counter.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                   D3D12_RESOURCE_STATE_COPY_SOURCE)};
    command->ResourceBarrier(2,transitions);
    command->CopyBufferRegion(readback.Get(),0,output.Get(),0,bytes);
    command->CopyBufferRegion(readback.Get(),bytes,counter.Get(),0,16);
    hr(command->Close(),"Command close");
    ID3D12CommandList* commands[]{command.Get()};
    queue->ExecuteCommandLists(1,commands);
    ComPtr<ID3D12Fence> fence;
    hr(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,
        IID_PPV_ARGS(&fence)),"Create fence");
    hr(queue->Signal(fence.Get(),1),"GPU signal");
    HANDLE done=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    need(done!=nullptr,"Fence event");
    hr(fence->SetEventOnCompletion(1,done),"Fence wait");
    auto wait=WaitForSingleObject(done,10000);
    CloseHandle(done);
    need(wait==WAIT_OBJECT_0,"GPU dispatch timed out");
    hr(device->GetDeviceRemovedReason(),"GPU device removal");
    D3D12_RANGE read{0,bytes+16};
    void* ptr=nullptr;
    hr(readback->Map(0,&read,&ptr),"Readback map");
    GpuParticle observed{};
    std::memcpy(&observed,ptr,sizeof(observed));
    std::array<UINT,4> counters{};
    std::memcpy(counters.data(),static_cast<char*>(ptr)+bytes,16);
    D3D12_RANGE empty{0,0};readback->Unmap(0,&empty);
    need(counters[0]==1 && counters[1]==0 && counters[2]==0,
         "Compute UAV counter wrong");
    need(std::abs(observed.position_age[0]-
         float(wind.x_mps)*.02f)<.01f &&
         std::abs(observed.position_age[2]-
         float(wind.z_mps)*.02f)<.01f,
         "Wind X/Z GPU particle motion wrong");
    need(std::abs(observed.position_age[1]-9.6f)<.002f &&
         observed.velocity_life[1]>=0.f,
         "GPU ground collision missing");
    need(std::abs(observed.position_age[3]-.1f)<.0001f,
         "GPU simulation did not advance");
    std::puts("PASS D3D12 WARP actual GPU particle dispatch, wind, collision");
    return 0;
}catch(std::exception const& e){
    std::fprintf(stderr,"FAIL GPU particle WARP: %s\\n",e.what());
    return 1;
}
}

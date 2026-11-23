// Hardware dispatch smoke for 64-byte GPU particles (D3D12 and WARP).
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include "../engine/northstarcpp/modules/render/shared/vfx/gpu_particles.hpp"
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
using Microsoft::WRL::ComPtr;
using namespace northstarcpp::render::particles;
namespace {
void ck(bool v,const char* m){if(!v)throw std::runtime_error(m);}
void hr(HRESULT code,const char* m){ck(SUCCEEDED(code),m);}
D3D12_RESOURCE_DESC desc(size_t n,bool uav=false){
 D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
 d.Width=n;d.Height=1;d.DepthOrArraySize=1;d.MipLevels=1;
 d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
 d.Flags=uav?D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS:D3D12_RESOURCE_FLAG_NONE;return d;
}
ComPtr<ID3D12Resource> buffer(ID3D12Device* dev,size_t n,D3D12_HEAP_TYPE type,
                               D3D12_RESOURCE_STATES state,bool uav=false){
 D3D12_HEAP_PROPERTIES h{};h.Type=type;h.CreationNodeMask=1;h.VisibleNodeMask=1;
 auto d=desc(n,uav);ComPtr<ID3D12Resource> out;
 hr(dev->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,
    IID_PPV_ARGS(&out)),"Create particle buffer");return out;
}
void put(ID3D12Resource* resource,const void* source,size_t bytes){
 void* p=nullptr;D3D12_RANGE r{0,0};hr(resource->Map(0,&r,&p),"Map upload");
 std::memcpy(p,source,bytes);resource->Unmap(0,nullptr);
}
void barrier(ID3D12GraphicsCommandList* cmd,ID3D12Resource* resource,
             D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){
 D3D12_RESOURCE_BARRIER v{};v.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
 v.Transition.pResource=resource;v.Transition.StateBefore=a;
 v.Transition.StateAfter=b;v.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
 cmd->ResourceBarrier(1,&v);
}
void uavbarrier(ID3D12GraphicsCommandList* cmd){
 D3D12_RESOURCE_BARRIER v{};v.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
 cmd->ResourceBarrier(1,&v);
}
}
#include "gpu_particle_v2_d3d12_draw.hpp"
int main(int argc,char** argv){
try {
 ck(argc==3,"Particle compute and draw HLSL paths required");
 std::ifstream source(argv[1],std::ios::binary);ck(bool(source),"HLSL missing");
 std::string text{std::istreambuf_iterator<char>(source),{}};
 D3D_SHADER_MACRO defines[]={{"NS_GPU_DISABLE_DEPTH","1"},{nullptr,nullptr}};
 ComPtr<ID3DBlob> cs[3];
 for(unsigned i=0;i<3;++i){
   const char* entries[]={"cs_simulate","cs_emit","cs_finalize"};
   ComPtr<ID3DBlob> error;
   auto rc=D3DCompile(text.data(),text.size(),argv[1],defines,nullptr,
       entries[i],"cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,
       cs[i].GetAddressOf(),error.GetAddressOf());
   if(FAILED(rc)&&error)std::cerr<<static_cast<char const*>(error->GetBufferPointer())<<"\n";
   hr(rc,"Compile compute shader");
 }
 ComPtr<ID3D12Device> device;bool warp=false;
 if(FAILED(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)))){
   ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter1> adapter;
   hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)),"DXGI");
   hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)),"WARP adapter");
   hr(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,
       IID_PPV_ARGS(&device)),"WARP device");warp=true;
 }
 D3D12_COMMAND_QUEUE_DESC queue_info{};queue_info.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
 ComPtr<ID3D12CommandQueue> queue;
 hr(device->CreateCommandQueue(&queue_info,IID_PPV_ARGS(&queue)),"Compute queue");
 D3D12_ROOT_PARAMETER roots[7]{};
 for(unsigned i=0;i<2;++i){
   roots[i].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
   roots[i].Descriptor.ShaderRegister=i;
 }
 for(unsigned i=2;i<6;++i){
   roots[i].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;
   roots[i].Descriptor.ShaderRegister=i-2;
 }
 roots[6].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
 D3D12_ROOT_SIGNATURE_DESC root_desc{};root_desc.pParameters=roots;root_desc.NumParameters=7;
 ComPtr<ID3DBlob> serialized;
 hr(D3D12SerializeRootSignature(&root_desc,D3D_ROOT_SIGNATURE_VERSION_1,
    serialized.GetAddressOf(),nullptr),"Root signature serialize");
 ComPtr<ID3D12RootSignature> signature;
 hr(device->CreateRootSignature(0,serialized->GetBufferPointer(),
    serialized->GetBufferSize(),IID_PPV_ARGS(&signature)),"Root signature");
 ComPtr<ID3D12PipelineState> pipelines[3];
 for(unsigned i=0;i<3;++i){
   D3D12_COMPUTE_PIPELINE_STATE_DESC d{};d.pRootSignature=signature.Get();
   d.CS={cs[i]->GetBufferPointer(),cs[i]->GetBufferSize()};
   hr(device->CreateComputePipelineState(&d,IID_PPV_ARGS(&pipelines[i])),
      "Compute PSO");
 }
 constexpr unsigned cap=64,bytes=cap*sizeof(GpuParticle);
 GpuParticle seed{};
 seed.position_age={0.f,2.f,0.f,0.f};
 seed.velocity_life={1.f,0.f,0.f,10.f};
 seed.visual={.2f,1.f,0.f,0.f};
 seed.metadata={2u,17u,1u,0u};
 GpuEmitter emitter{};
 emitter.position_rate={1.f,3.f,0.f,20.f};
 emitter.velocity_spread={0.f,1.f,0.f,0.f};
 emitter.lifetime_size={1.f,1.f,.15f,0.f};
 emitter.metadata={2u,123u,99u,2u};
 GpuFrame frame{};frame.time_wind={.1f,0.f,0.f,0.f};
 frame.counts_flags={2u,cap,1u,0u};
 auto input=buffer(device.Get(),2*sizeof(seed),D3D12_HEAP_TYPE_UPLOAD,
                   D3D12_RESOURCE_STATE_GENERIC_READ);
 auto emit=buffer(device.Get(),sizeof(emitter),D3D12_HEAP_TYPE_UPLOAD,
                  D3D12_RESOURCE_STATE_GENERIC_READ);
 auto cb=buffer(device.Get(),256,D3D12_HEAP_TYPE_UPLOAD,
                D3D12_RESOURCE_STATE_GENERIC_READ);
 auto clear=buffer(device.Get(),16,D3D12_HEAP_TYPE_UPLOAD,
                   D3D12_RESOURCE_STATE_GENERIC_READ);
 auto output=buffer(device.Get(),bytes,D3D12_HEAP_TYPE_DEFAULT,
                    D3D12_RESOURCE_STATE_UNORDERED_ACCESS,true);
 auto counts=buffer(device.Get(),16,D3D12_HEAP_TYPE_DEFAULT,
                    D3D12_RESOURCE_STATE_COPY_DEST,true);
 auto args=buffer(device.Get(),16,D3D12_HEAP_TYPE_DEFAULT,
                  D3D12_RESOURCE_STATE_UNORDERED_ACCESS,true);
 auto dead=buffer(device.Get(),cap*4,D3D12_HEAP_TYPE_DEFAULT,
                  D3D12_RESOURCE_STATE_UNORDERED_ACCESS,true);
 auto readback=buffer(device.Get(),bytes+32,D3D12_HEAP_TYPE_READBACK,
                      D3D12_RESOURCE_STATE_COPY_DEST);
 std::uint32_t zeros[4]{};
 GpuParticle initial[2]{seed,seed};
 initial[1].velocity_life[3]=.05f;
 put(input.Get(),initial,sizeof(initial));put(emit.Get(),&emitter,sizeof(emitter));
 put(cb.Get(),&frame,sizeof(frame));put(clear.Get(),zeros,16);
 ComPtr<ID3D12CommandAllocator> allocator;
 hr(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
    IID_PPV_ARGS(&allocator)),"Allocator");
 ComPtr<ID3D12GraphicsCommandList> cmd;
 hr(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,
     allocator.Get(),pipelines[0].Get(),IID_PPV_ARGS(&cmd)),"Command list");
 cmd->CopyBufferRegion(counts.Get(),0,clear.Get(),0,16);
 barrier(cmd.Get(),counts.Get(),D3D12_RESOURCE_STATE_COPY_DEST,
         D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
 cmd->SetComputeRootSignature(signature.Get());
 cmd->SetComputeRootShaderResourceView(0,input->GetGPUVirtualAddress());
 cmd->SetComputeRootShaderResourceView(1,emit->GetGPUVirtualAddress());
 cmd->SetComputeRootUnorderedAccessView(2,output->GetGPUVirtualAddress());
 cmd->SetComputeRootUnorderedAccessView(3,counts->GetGPUVirtualAddress());
 cmd->SetComputeRootUnorderedAccessView(4,args->GetGPUVirtualAddress());
 cmd->SetComputeRootUnorderedAccessView(5,dead->GetGPUVirtualAddress());
 cmd->SetComputeRootConstantBufferView(6,cb->GetGPUVirtualAddress());
 for(unsigned i=0;i<3;++i) {
   cmd->SetPipelineState(pipelines[i].Get());cmd->Dispatch(1,1,1);
   uavbarrier(cmd.Get());
 }
 D3D12ParticleIndirectDraw indirect_draw;
 indirect_draw.encode(device.Get(),cmd.Get(),output.Get(),args.Get(),argv[2]);
 barrier(cmd.Get(),counts.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
         D3D12_RESOURCE_STATE_COPY_SOURCE);
 cmd->CopyBufferRegion(readback.Get(),0,output.Get(),0,bytes);
 cmd->CopyBufferRegion(readback.Get(),bytes,counts.Get(),0,16);
 cmd->CopyBufferRegion(readback.Get(),bytes+16,args.Get(),0,16);
 hr(cmd->Close(),"Close command list");
 ID3D12CommandList* lists[]={cmd.Get()};queue->ExecuteCommandLists(1,lists);
 ComPtr<ID3D12Fence> fence;
 hr(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"Fence");
 hr(queue->Signal(fence.Get(),1),"Queue signal");
 HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
 ck(event!=nullptr,"Completion event");
 hr(fence->SetEventOnCompletion(1,event),"Fence event");
 auto const wait=WaitForSingleObject(event,20000);CloseHandle(event);
 ck(wait==WAIT_OBJECT_0,"GPU compute timeout");
 void* mapping=nullptr;D3D12_RANGE range{0,bytes+32};
 hr(readback->Map(0,&range,&mapping),"GPU readback");
 GpuParticle actual{};
 std::memcpy(&actual,mapping,sizeof(actual));
 std::uint32_t counter[4]{};
 std::memcpy(counter,static_cast<const char*>(mapping)+bytes,16);
 DrawInstancedIndirect draw{};
 std::memcpy(&draw,static_cast<const char*>(mapping)+bytes+16,sizeof(draw));
 D3D12_RANGE untouched{0,0};readback->Unmap(0,&untouched);
 ck(counter[0]==3u && counter[1]==1u && counter[2]==0u,
    "Alive/dead/overflow GPU counters wrong");
 ck(draw.vertex_count==6 && draw.instance_count==3,
    "GPU-generated indirect draw argument wrong");
 indirect_draw.verify();
 ck(std::abs(actual.position_age[0]-(1.f-std::exp(-.1f)))<.005f,
    "GPU drag integration failed");
 std::cout<<"PASS GPU VFX2 D3D12 "<<(warp?"WARP":"hardware")
          <<" simulated, emitted, generated indirect args"<<std::endl;
 return 0;

} catch(std::exception const& e){std::cerr<<"FAIL GPU VFX2 D3D12 "<<e.what()<<"\n";return 1;}
}

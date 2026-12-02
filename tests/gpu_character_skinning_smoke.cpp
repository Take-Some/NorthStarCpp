// Isolated D3D11 compute readback of the dynamic LBS palette.
// Does not certify the post-skin garment correction or production GPU dispatch.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <northstarcpp/assets.hpp>
#include <northstarcpp/advanced_deformation.hpp>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
using Microsoft::WRL::ComPtr;
using namespace northstarcpp;
using namespace northstarcpp::deformation;
struct Input{float p[4],n[4];unsigned j[8];float w[8];};
struct Output{float p[4],n[4];};
static_assert(sizeof(Input)==96 && sizeof(Output)==32 && sizeof(math::float4x4)==64);
static void hr(HRESULT x,char const* what){if(FAILED(x))throw std::runtime_error(std::string(what)+" HRESULT "+std::to_string(static_cast<unsigned>(x)));}
int main(int argc,char** argv) {
 try{
  if(argc!=3)return 2;
  ComPtr<ID3D11Device> dev;ComPtr<ID3D11DeviceContext> ctx;
  D3D_FEATURE_LEVEL fl=D3D_FEATURE_LEVEL_11_0,got;
  HRESULT init=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,&fl,1,D3D11_SDK_VERSION,&dev,&got,&ctx);
  bool warp=FAILED(init);
  if(warp)hr(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,&fl,1,D3D11_SDK_VERSION,&dev,&got,&ctx),"WARP device");
  std::cout<<"D3D11 device="<<(warp?"WARP":"hardware")<<"\n";
  std::ifstream in(argv[1],std::ios::binary);if(!in)throw std::runtime_error("Missing compute HLSL");
  std::string source((std::istreambuf_iterator<char>(in)),{});
  ComPtr<ID3DBlob> code,errors;
  auto result=D3DCompile(source.data(),source.size(),argv[1],nullptr,nullptr,"cs_skin","cs_5_0",D3DCOMPILE_ENABLE_STRICTNESS,0,&code,&errors);
  if(errors)std::cerr<<static_cast<char const*>(errors->GetBufferPointer())<<"\n";
  hr(result,"Compile compute skin");ComPtr<ID3D11ComputeShader> cs;hr(dev->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&cs),"Create compute skin");
  AssetManager assets;assets.mount_directory("",argv[2]);
  auto model=load_native_model_resource(assets,"characters/humanoid/variants/male_urban_01_deformation_driven/models/male_urban_01_deformation_driven.ydd");
  if(!model.has_skin())throw std::runtime_error("Missing male model skin");
  auto const& rig=*model.skeleton;
  std::vector<Input> input;input.reserve(model.mesh.vertices.size());
  for(size_t i=0;i<model.mesh.vertices.size();++i){
   auto const& v=model.mesh.vertices[i];auto const& s=model.vertex_skin[i];Input q{};
   q.p[0]=v.position.x;q.p[1]=v.position.y;q.p[2]=v.position.z;q.p[3]=1;
   q.n[0]=v.normal.x;q.n[1]=v.normal.y;q.n[2]=v.normal.z;
   for(unsigned j=0;j<8;++j){q.j[j]=s.joints[j];q.w[j]=s.weights[j];}
   input.push_back(q);
  }
  // Extend to 344 matrices; use a high joint index for an independent extra
  // vertex so the actual shader must read above the old ABI's 255 boundary.
  Input high{};high.p[0]=.25f;high.p[3]=1;high.n[1]=1;high.j[0]=343;high.w[0]=1;input.push_back(high);
  auto buffer=[&](UINT count,UINT stride,UINT bind,D3D11_USAGE usage,UINT access,void const* data){
   D3D11_BUFFER_DESC d{};d.ByteWidth=count*stride;d.StructureByteStride=usage==D3D11_USAGE_STAGING?0:stride;d.Usage=usage;d.BindFlags=bind;d.CPUAccessFlags=access;
   if(usage!=D3D11_USAGE_STAGING&&bind!=D3D11_BIND_CONSTANT_BUFFER)d.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
   if(bind==D3D11_BIND_CONSTANT_BUFFER)d.StructureByteStride=0;
   D3D11_SUBRESOURCE_DATA init{};init.pSysMem=data;ComPtr<ID3D11Buffer> b;hr(dev->CreateBuffer(&d,data?&init:nullptr,&b),"Create buffer");return b;
  };
  UINT count=static_cast<UINT>(input.size()),joint_count=344;
  auto vb=buffer(count,sizeof(Input),D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_IMMUTABLE,0,input.data());
  auto pb=buffer(joint_count,sizeof(math::float4x4),D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_DEFAULT,0,nullptr);
  auto ob=buffer(count,sizeof(Output),D3D11_BIND_UNORDERED_ACCESS,D3D11_USAGE_DEFAULT,0,nullptr);
  auto rb=buffer(count,sizeof(Output),0,D3D11_USAGE_STAGING,D3D11_CPU_ACCESS_READ,nullptr);
  unsigned constants[4]={count,joint_count,0,0};
  auto cb=buffer(1,16,D3D11_BIND_CONSTANT_BUFFER,D3D11_USAGE_IMMUTABLE,0,constants);
  auto srv=[&](ID3D11Buffer* b,UINT n){D3D11_SHADER_RESOURCE_VIEW_DESC d{};d.Format=DXGI_FORMAT_UNKNOWN;d.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;d.Buffer.NumElements=n;ComPtr<ID3D11ShaderResourceView> v;hr(dev->CreateShaderResourceView(b,&d,&v),"SRV");return v;};
  auto vs=srv(vb.Get(),count),ps=srv(pb.Get(),joint_count);
  D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};ud.Format=DXGI_FORMAT_UNKNOWN;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;ud.Buffer.NumElements=count;
  ComPtr<ID3D11UnorderedAccessView> u;hr(dev->CreateUnorderedAccessView(ob.Get(),&ud,&u),"UAV");
  float worst=0,worst_normal=0;unsigned poses=0;
  for(std::string state:{"idle","walk","run","walk_upstairs"}){
   auto clip=load_skeletal_clips(assets,"characters/humanoid/male_base/animations/"+state+".ycd",{state},rig).front();
   for(float fraction:{.13f,.41f,.79f}){
    SkeletonPose pose(rig);pose.sample(rig,clip,(clip.frames-1.f)*fraction/clip.sample_rate,true);
    auto palette=pose.palette();solve_rigid_helpers(rig,palette,71,true);
    auto expected=skin_native_model_cpu(model,palette);
    std::vector<math::float4x4> local;remap_skin_palette_to_mesh(local,palette,model.mesh_to_skeleton);
    local.resize(joint_count);for(size_t i=palette.size();i<local.size();++i)local[i].identity();
    local[343].elements[3][0]=.5f;ctx->UpdateSubresource(pb.Get(),0,nullptr,local.data(),0,0);
    ID3D11ShaderResourceView* srvs[]={vs.Get(),ps.Get()};auto up=u.Get();auto cp=cb.Get();
    ctx->CSSetShader(cs.Get(),nullptr,0);ctx->CSSetShaderResources(0,2,srvs);ctx->CSSetUnorderedAccessViews(0,1,&up,nullptr);ctx->CSSetConstantBuffers(0,1,&cp);
    ctx->Dispatch((count+63)/64,1,1);
    ID3D11ShaderResourceView* nulls[2]={};ID3D11UnorderedAccessView* nu=nullptr;
    ctx->CSSetShaderResources(0,2,nulls);ctx->CSSetUnorderedAccessViews(0,1,&nu,nullptr);
    ctx->CopyResource(rb.Get(),ob.Get());D3D11_MAPPED_SUBRESOURCE map{};hr(ctx->Map(rb.Get(),0,D3D11_MAP_READ,0,&map),"Readback");
    auto o=static_cast<Output const*>(map.pData);float pos=0,norm=0;
    for(size_t i=0;i<expected.vertices.size();++i){
     auto const& v=expected.vertices[i];auto p=math::float3{o[i].p[0],o[i].p[1],o[i].p[2]};auto n=math::float3{o[i].n[0],o[i].n[1],o[i].n[2]};
     if(!p.valid()||!n.valid()){ctx->Unmap(rb.Get(),0);throw std::runtime_error("Nonfinite compute skin");}
     pos=std::max(pos,(p-v.position).magnitude());norm=std::max(norm,(n-v.normal).magnitude());
    }
    float high_error=std::abs(o[count-1].p[0]-.75f);ctx->Unmap(rb.Get(),0);
    if(high_error>1.e-6f)throw std::runtime_error("Dynamic palette index 343 failed");
    worst=std::max(worst,pos);worst_normal=std::max(worst_normal,norm);++poses;
    std::cout<<"GPU_LBS "<<state<<" phase="<<fraction<<" pos_error="<<pos<<" normal_error="<<norm<<"\n";
   }
  }
  std::cout<<"GPU_LBS_PARITY "<<(worst<.0001f&&worst_normal<.001f?"PASS":"FAIL")<<" poses="<<poses<<" model_vertices="<<count-1<<" joint_count=344 max_position_m="<<worst<<" max_normal="<<worst_normal<<"\n";
  return worst<.0001f&&worst_normal<.001f?0:3;
 }catch(std::exception const& e){std::cerr<<e.what()<<"\n";return 1;}
}

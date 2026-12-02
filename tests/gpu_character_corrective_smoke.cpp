// Isolated D3D11 compute skinning and colored garment corrective readback.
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
  if(argc!=4)return 2;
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
  auto ob=buffer(count,sizeof(Output),D3D11_BIND_UNORDERED_ACCESS|D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_DEFAULT,0,nullptr);
  auto rb=buffer(count,sizeof(Output),0,D3D11_USAGE_STAGING,D3D11_CPU_ACCESS_READ,nullptr);
  unsigned constants[4]={count,joint_count,0,0};
  auto cb=buffer(1,16,D3D11_BIND_CONSTANT_BUFFER,D3D11_USAGE_IMMUTABLE,0,constants);
  auto srv=[&](ID3D11Buffer* b,UINT n){D3D11_SHADER_RESOURCE_VIEW_DESC d{};d.Format=DXGI_FORMAT_UNKNOWN;d.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;d.Buffer.NumElements=n;ComPtr<ID3D11ShaderResourceView> v;hr(dev->CreateShaderResourceView(b,&d,&v),"SRV");return v;};
  auto vs=srv(vb.Get(),count),ps=srv(pb.Get(),joint_count);
  D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};ud.Format=DXGI_FORMAT_UNKNOWN;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;ud.Buffer.NumElements=count;
  ComPtr<ID3D11UnorderedAccessView> u;hr(dev->CreateUnorderedAccessView(ob.Get(),&ud,&u),"UAV");
  SkeletonPose bind(rig);auto base=skin_native_model_cpu(model,bind.palette());
  GarmentCorrective garment(base);auto topology=garment.gpu_topology();
  topology.vertex_group.push_back(UINT32_MAX);topology.adjacency.push_back({0,0});
  std::cout<<"GPU_CORRECTIVE_TOPOLOGY groups="<<topology.groups.size()<<" edges="<<topology.edges.size()<<" colors="<<topology.colors.size()<<"\n";
  std::ifstream correction_file(argv[3],std::ios::binary);
  if(!correction_file)throw std::runtime_error("Missing corrective shader");
  std::string hlsl((std::istreambuf_iterator<char>(correction_file)),{});
  auto shader=[&](char const* entry){
   ComPtr<ID3DBlob> blob,error;
   auto rc=D3DCompile(hlsl.data(),hlsl.size(),argv[3],nullptr,nullptr,entry,"cs_5_0",D3DCOMPILE_ENABLE_STRICTNESS,0,&blob,&error);
   if(error)std::cerr<<static_cast<char const*>(error->GetBufferPointer())<<"\n";
   hr(rc,entry);ComPtr<ID3D11ComputeShader> sh;hr(dev->CreateComputeShader(blob->GetBufferPointer(),blob->GetBufferSize(),nullptr,&sh),entry);return sh;
  };
  auto anchor_shader=shader("cs_anchor"),project_shader=shader("cs_project"),final_shader=shader("cs_finalize");
  bool fused=std::getenv("NORTHSTARCPP_QA_FUSED_CORRECTIVE")!=nullptr;
  auto fused_shader=fused?shader("cs_project_fused"):ComPtr<ID3D11ComputeShader>{};
  // All immutable topology uploaded once; only bone matrices and small dispatch constants change per pose.
  auto static_srv=[&](auto const& data){auto b=buffer(UINT(data.size()),UINT(sizeof(data[0])),D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_IMMUTABLE,0,data.data());return srv(b.Get(),UINT(data.size()));};
  auto skin_srv=srv(ob.Get(),count);
  auto colors_srv=static_srv(topology.colors);
  auto groups_srv=static_srv(topology.groups),members_srv=static_srv(topology.members),edges_srv=static_srv(topology.edges),
   group_srv=static_srv(topology.vertex_group),adj_srv=static_srv(topology.adjacency),faces_srv=static_srv(topology.faces),tri_srv=static_srv(topology.triangles);
  UINT ng=UINT(topology.groups.size());
  auto anchors=buffer(ng,16,D3D11_BIND_UNORDERED_ACCESS,D3D11_USAGE_DEFAULT,0,nullptr);
  auto points=buffer(ng,16,D3D11_BIND_UNORDERED_ACCESS,D3D11_USAGE_DEFAULT,0,nullptr);
  auto final=buffer(count,sizeof(Output),D3D11_BIND_UNORDERED_ACCESS|D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_DEFAULT,0,nullptr);
  auto uav=[&](ID3D11Buffer* b,UINT n){D3D11_UNORDERED_ACCESS_VIEW_DESC d{};d.Format=DXGI_FORMAT_UNKNOWN;d.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;d.Buffer.NumElements=n;ComPtr<ID3D11UnorderedAccessView> v;hr(dev->CreateUnorderedAccessView(b,&d,&v),"Corrective UAV");return v;};
  auto au=uav(anchors.Get(),ng),pu=uav(points.Get(),ng),fu=uav(final.Get(),count);
  // UAVs are unbound at each dispatch boundary. Immediate-context ordering
  // ensures visibility before the next batch; no CPU readback between stages.
  struct Settings{unsigned start,count,vertices,groups;float offset,stretch;unsigned pad[2];};
  auto settings=buffer(1,sizeof(Settings),D3D11_BIND_CONSTANT_BUFFER,D3D11_USAGE_DEFAULT,0,nullptr);
  // Direct indexed draw, vertex pulling from the final UAV's SRV.
  auto stage_blob=[&](char const* entry,char const* profile){
   ComPtr<ID3DBlob> blob,error;
   auto rc=D3DCompile(hlsl.data(),hlsl.size(),argv[3],nullptr,nullptr,entry,profile,D3DCOMPILE_ENABLE_STRICTNESS,0,&blob,&error);
   if(error)std::cerr<<static_cast<char const*>(error->GetBufferPointer())<<"\n";
   hr(rc,entry);return blob;
  };
  auto vsb=stage_blob("vs_corrected","vs_5_0"),psb=stage_blob("ps_corrected","ps_5_0");
  ComPtr<ID3D11VertexShader> draw_vs;ComPtr<ID3D11PixelShader> draw_ps;
  hr(dev->CreateVertexShader(vsb->GetBufferPointer(),vsb->GetBufferSize(),nullptr,&draw_vs),"Diagnostic VS");
  hr(dev->CreatePixelShader(psb->GetBufferPointer(),psb->GetBufferSize(),nullptr,&draw_ps),"Diagnostic PS");
  D3D11_BUFFER_DESC ibd{};ibd.ByteWidth=UINT(model.mesh.indices.size()*sizeof(std::uint32_t));ibd.Usage=D3D11_USAGE_IMMUTABLE;ibd.BindFlags=D3D11_BIND_INDEX_BUFFER;
  D3D11_SUBRESOURCE_DATA ibinit{};ibinit.pSysMem=model.mesh.indices.data();ComPtr<ID3D11Buffer> ib;
  hr(dev->CreateBuffer(&ibd,&ibinit,&ib),"Immutable index buffer");
  auto draw_srv=srv(final.Get(),count);
  D3D11_TEXTURE2D_DESC td{};td.Width=td.Height=512;td.MipLevels=td.ArraySize=1;td.Format=DXGI_FORMAT_R8G8B8A8_UNORM;td.SampleDesc.Count=1;td.Usage=D3D11_USAGE_DEFAULT;td.BindFlags=D3D11_BIND_RENDER_TARGET;
  ComPtr<ID3D11Texture2D> rt,read_image;hr(dev->CreateTexture2D(&td,nullptr,&rt),"Diagnostic target");
  ComPtr<ID3D11RenderTargetView> rtv;hr(dev->CreateRenderTargetView(rt.Get(),nullptr,&rtv),"Diagnostic RTV");
  td.Usage=D3D11_USAGE_STAGING;td.BindFlags=0;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
  hr(dev->CreateTexture2D(&td,nullptr,&read_image),"Diagnostic image staging");
  td.Usage=D3D11_USAGE_DEFAULT;td.BindFlags=D3D11_BIND_DEPTH_STENCIL;td.CPUAccessFlags=0;td.Format=DXGI_FORMAT_D32_FLOAT;
  ComPtr<ID3D11Texture2D> depth;hr(dev->CreateTexture2D(&td,nullptr,&depth),"Diagnostic depth");
  ComPtr<ID3D11DepthStencilView> dsv;hr(dev->CreateDepthStencilView(depth.Get(),nullptr,&dsv),"Diagnostic DSV");
  D3D11_RASTERIZER_DESC raster{};raster.FillMode=D3D11_FILL_SOLID;raster.CullMode=D3D11_CULL_NONE;raster.DepthClipEnable=TRUE;
  ComPtr<ID3D11RasterizerState> rs;hr(dev->CreateRasterizerState(&raster,&rs),"Diagnostic rasterizer");
  std::vector<unsigned char> previous;size_t draw_min=512*512,draw_changed=0;
  auto draw_corrected=[&]{
   // UAV already unbound after cs_finalize. No intervening CopyResource/Map.
   auto view=rtv.Get();ctx->OMSetRenderTargets(1,&view,dsv.Get());
   float clear[4]={0,0,0,1};ctx->ClearRenderTargetView(view,clear);ctx->ClearDepthStencilView(dsv.Get(),D3D11_CLEAR_DEPTH,1,0);
   D3D11_VIEWPORT vp{0,0,512,512,0,1};ctx->RSSetViewports(1,&vp);ctx->RSSetState(rs.Get());
   ctx->IASetInputLayout(nullptr);ctx->IASetIndexBuffer(ib.Get(),DXGI_FORMAT_R32_UINT,0);ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
   ctx->VSSetShader(draw_vs.Get(),nullptr,0);ctx->PSSetShader(draw_ps.Get(),nullptr,0);
   auto src=draw_srv.Get();ctx->VSSetShaderResources(8,1,&src);
   ctx->DrawIndexed(UINT(model.mesh.indices.size()),0,0);
   ID3D11ShaderResourceView* none=nullptr;ctx->VSSetShaderResources(8,1,&none);ctx->OMSetRenderTargets(0,nullptr,nullptr);
   ctx->CopyResource(read_image.Get(),rt.Get());D3D11_MAPPED_SUBRESOURCE image{};
   hr(ctx->Map(read_image.Get(),0,D3D11_MAP_READ,0,&image),"Diagnostic draw readback");
   std::vector<unsigned char> rgb;rgb.reserve(512*512*3);size_t pixels=0;
   for(unsigned y=0;y<512;++y){auto row=static_cast<unsigned char const*>(image.pData)+y*image.RowPitch;for(unsigned x=0;x<512;++x){auto p=row+x*4;pixels+=p[0]||p[1]||p[2];rgb.insert(rgb.end(),p,p+3);}}
   ctx->Unmap(read_image.Get(),0);
   if(pixels<1000)throw std::runtime_error("GPU corrected draw empty");
   draw_min=std::min(draw_min,pixels);if(!previous.empty())for(size_t i=0;i<rgb.size();i+=3)draw_changed+=std::abs(int(rgb[i])-int(previous[i]))>10;
   previous=std::move(rgb);
  };
  auto query=[&](D3D11_QUERY type){D3D11_QUERY_DESC d{};d.Query=type;ComPtr<ID3D11Query> q;hr(dev->CreateQuery(&d,&q),"Timestamp query");return q;};
  auto disjoint=query(D3D11_QUERY_TIMESTAMP_DISJOINT),begin=query(D3D11_QUERY_TIMESTAMP),end=query(D3D11_QUERY_TIMESTAMP);
  auto dispatch=[&](ID3D11ComputeShader* sh,unsigned start,unsigned n){
   if(!n)return;
   Settings s{start,n,count,ng,.025f,1.5f,{0,0}};ctx->UpdateSubresource(settings.Get(),0,nullptr,&s,0,0);
   ID3D11UnorderedAccessView* us[]={au.Get(),pu.Get(),fu.Get()};auto cp=settings.Get();
   ctx->CSSetShader(sh,nullptr,0);ctx->CSSetUnorderedAccessViews(0,3,us,nullptr);ctx->CSSetConstantBuffers(0,1,&cp);
   ctx->Dispatch((n+63)/64,1,1);
   ID3D11UnorderedAccessView* none[3]={};ctx->CSSetUnorderedAccessViews(0,3,none,nullptr);
  };
  float worst=0,worst_normal=0,worst_strain=1;unsigned poses=0;double gpu_ms_sum=0,cpu_ms_sum=0,solver_ms_sum=0;unsigned valid_timestamps=0;
  for(std::string state:{"idle","walk","run","walk_upstairs"}){
   auto clip=load_skeletal_clips(assets,"characters/humanoid/male_base/animations/"+state+".ycd",{state},rig).front();
   for(float fraction:{.13f,.41f,.79f}){
    SkeletonPose pose(rig);pose.sample(rig,clip,(clip.frames-1.f)*fraction/clip.sample_rate,true);
    auto solver_start=std::chrono::steady_clock::now();
    auto palette=pose.palette();solve_rigid_helpers(rig,palette,71,true);
    auto cpu_start=std::chrono::steady_clock::now();
    solver_ms_sum+=std::chrono::duration<double,std::milli>(cpu_start-solver_start).count();
    auto expected=skin_native_model_cpu(model,palette);
    garment.apply(expected,.025f,1.5f,24,true,&topology);
    cpu_ms_sum+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-cpu_start).count();
    std::vector<math::float4x4> local;remap_skin_palette_to_mesh(local,palette,model.mesh_to_skeleton);
    local.resize(joint_count);for(size_t i=palette.size();i<local.size();++i)local[i].identity();
    local[343].elements[3][0]=.5f;ctx->UpdateSubresource(pb.Get(),0,nullptr,local.data(),0,0);
    ID3D11ShaderResourceView* srvs[]={vs.Get(),ps.Get()};auto up=u.Get();auto cp=cb.Get();
    ctx->CSSetShader(cs.Get(),nullptr,0);ctx->CSSetShaderResources(0,2,srvs);ctx->CSSetUnorderedAccessViews(0,1,&up,nullptr);ctx->CSSetConstantBuffers(0,1,&cp);
    ctx->Begin(disjoint.Get());ctx->End(begin.Get());
    ctx->Dispatch((count+63)/64,1,1);
    ID3D11ShaderResourceView* nulls[2]={};ID3D11UnorderedAccessView* nu=nullptr;
    ctx->CSSetShaderResources(0,2,nulls);ctx->CSSetUnorderedAccessViews(0,1,&nu,nullptr);
    ID3D11ShaderResourceView* cr[]={skin_srv.Get(),groups_srv.Get(),members_srv.Get(),edges_srv.Get(),group_srv.Get(),adj_srv.Get(),faces_srv.Get(),tri_srv.Get()};
    ctx->CSSetShaderResources(0,8,cr);
    dispatch(anchor_shader.Get(),0,ng);
    if(fused){
     auto crs=colors_srv.Get();ctx->CSSetShaderResources(10,1,&crs);
     Settings settings_data{24,UINT(topology.colors.size()),count,ng,.025f,1.5f,{0,0}};
     ctx->UpdateSubresource(settings.Get(),0,nullptr,&settings_data,0,0);
     ID3D11UnorderedAccessView* us[]={au.Get(),pu.Get(),fu.Get()};auto cp=settings.Get();
     ctx->CSSetShader(fused_shader.Get(),nullptr,0);ctx->CSSetUnorderedAccessViews(0,3,us,nullptr);ctx->CSSetConstantBuffers(0,1,&cp);
     ctx->Dispatch(1,1,1);
     ID3D11UnorderedAccessView* nu[3]={};ID3D11ShaderResourceView* ns=nullptr;
     ctx->CSSetUnorderedAccessViews(0,3,nu,nullptr);ctx->CSSetShaderResources(10,1,&ns);
    }else for(unsigned iteration=0;iteration<24;++iteration)for(size_t k=0;k<topology.colors.size();++k){
     auto c=topology.colors[iteration%2?topology.colors.size()-1-k:k];dispatch(project_shader.Get(),c.start,c.count);
    }
    dispatch(final_shader.Get(),0,count);
    ID3D11ShaderResourceView* cn[8]={};ctx->CSSetShaderResources(0,8,cn);
    ctx->End(end.Get());ctx->End(disjoint.Get());
    draw_corrected();
    ctx->CopyResource(rb.Get(),final.Get());D3D11_MAPPED_SUBRESOURCE map{};hr(ctx->Map(rb.Get(),0,D3D11_MAP_READ,0,&map),"Readback");
    auto o=static_cast<Output const*>(map.pData);float pos=0,norm=0;
    for(size_t i=0;i<expected.vertices.size();++i){
     auto const& v=expected.vertices[i];auto p=math::float3{o[i].p[0],o[i].p[1],o[i].p[2]};auto n=math::float3{o[i].n[0],o[i].n[1],o[i].n[2]};
     if(!p.valid()||!n.valid()){ctx->Unmap(rb.Get(),0);throw std::runtime_error("Nonfinite compute skin");}
     pos=std::max(pos,(p-v.position).magnitude());norm=std::max(norm,(n-v.normal).magnitude());
    }
    float strain=1;
    for(size_t k=0;k<base.indices.size();k+=3)for(unsigned e=0;e<3;++e){
     auto i=base.indices[k+e],j=base.indices[k+(e+1)%3];
     auto l=(base.vertices[i].position-base.vertices[j].position).magnitude();if(l<.002f)continue;
     auto a=math::float3{o[i].p[0],o[i].p[1],o[i].p[2]},b=math::float3{o[j].p[0],o[j].p[1],o[j].p[2]};
     strain=std::max(strain,(a-b).magnitude()/l);
    }
    worst_strain=std::max(worst_strain,strain);
    float high_error=std::abs(o[count-1].p[0]-.75f);ctx->Unmap(rb.Get(),0);
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};UINT64 ta=0,tb=0;double ms=-1;
    if(ctx->GetData(disjoint.Get(),&dj,sizeof(dj),0)==S_OK&&!dj.Disjoint&&dj.Frequency&&ctx->GetData(begin.Get(),&ta,sizeof(ta),0)==S_OK&&ctx->GetData(end.Get(),&tb,sizeof(tb),0)==S_OK&&tb>=ta){ms=1000.*double(tb-ta)/dj.Frequency;gpu_ms_sum+=ms;++valid_timestamps;}
    std::cout<<"CORRECTIVE strain="<<strain<<" compute_gpu_ms="<<ms<<"\n";
    if(high_error>1.e-6f)throw std::runtime_error("Dynamic palette index 343 failed");
    worst=std::max(worst,pos);worst_normal=std::max(worst_normal,norm);++poses;
    std::cout<<"GPU_CORRECTIVE "<<state<<" phase="<<fraction<<" pos_error="<<pos<<" normal_error="<<norm<<"\n";
   }
  }
  std::cout<<"GPU_CORRECTIVE_PARITY "<<(worst<.0001f&&worst_normal<.001f?"PASS":"FAIL")<<" poses="<<poses<<" model_vertices="<<count-1<<" joint_count=344 max_position_m="<<worst<<" max_normal="<<worst_normal<<"\n";
  std::cout<<"GPU_CORRECTIVE_MODE "<<(fused?"fused":"colored")<<"\n";
  std::cout<<"GPU_CORRECTIVE_SUMMARY worst_strain="<<worst_strain<<" timestamp_samples="<<valid_timestamps<<" mean_gpu_ms="<<(valid_timestamps?gpu_ms_sum/valid_timestamps:-1)<<" mean_cpu_reference_ms="<<cpu_ms_sum/poses<<" mean_cpu_solver_ms="<<solver_ms_sum/poses<<"\n";
  std::cout<<"GPU_RESIDENT_DRAW "<<(draw_changed>1000?"PASS":"FAIL")<<" min_nonblack_pixels="<<draw_min<<" changed_pixel_samples="<<draw_changed<<"\n";
  std::ofstream ppm("gpu_character_corrective_diagnostic.ppm",std::ios::binary);ppm<<"P6\n512 512\n255\n";ppm.write(reinterpret_cast<char const*>(previous.data()),previous.size());
  return worst<.0001f&&worst_normal<.001f&&worst_strain<=3.f&&draw_changed>1000?0:3;
 }catch(std::exception const& e){std::cerr<<e.what()<<"\n";return 1;}
}

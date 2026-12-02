// Actual production provider GPU vertex readback, no replacement compute implementation.
// Two poses per frame share immutable mesh topology but own their output.
#include <northstarcpp/assets.hpp>
#include <northstarcpp/native_model.hpp>
#include <northstarcpp/advanced_deformation.hpp>
#include <northstarcpp/character_secondary_motion.hpp>
#include <northstarcpp/render_plugin.h>
#include <northstarcpp/render_deformation_api.h>
#include "cloth_geometry_qa.hpp"
#include <memory>
#include <windows.h>
#include <array>
#include <cmath>
#include <cstring>
#include <chrono>
#include <algorithm>
#include <northstarcpp/render_timing_api.h>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace northstarcpp;
using namespace northstarcpp::deformation;
using Readback=int(*)(void*,uint64_t,NorthStarMaterialVertex*,uint32_t);
int main(int argc,char** argv){
 if(argc!=4)return 2;
 HMODULE dll=nullptr;HWND window=nullptr;void* ctx=nullptr;
 NorthStarRenderApi const* renderer=nullptr;NorthStarModule const* base=nullptr;
 auto require=[&](bool ok,char const* message){if(!ok)throw std::runtime_error(std::string(message)+(base&&base->last_error?std::string(": ")+base->last_error():""));};
 auto cleanup=[&]{if(ctx&&renderer)renderer->destroy(ctx);if(window)DestroyWindow(window);if(dll)FreeLibrary(dll);};
 try{
  dll=LoadLibraryA(argv[1]);require(dll,"Load provider");
  auto query=(NorthStarModuleQuery)GetProcAddress(dll,"northstar_module_query");require(query,"Provider query");
  base=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_ABI);
  auto ext=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_DEFORMATION_MODULE_ABI);
  require(base&&ext&&base->api&&ext->api&&(std::string(base->provider)==argv[3]||(std::string(argv[3])=="d3d11"&&std::string(base->provider)=="Direct3D 11")),"Provider ABI");
  renderer=static_cast<NorthStarRenderApi const*>(base->api);auto api=static_cast<NorthStarRenderDeformationApi const*>(ext->api);
  require(api->abi_version==1&&api->struct_size==sizeof(*api),"Deformation ABI");
  auto read=(Readback)GetProcAddress(dll,"northstar_render_qa_deformation_readback");require(read,"QA readback export");
  auto read_previous=(Readback)GetProcAddress(dll,"northstar_render_qa_deformation_previous");require(read_previous,"QA history export");
  const bool history=std::getenv("NORTHSTARCPP_ENABLE_CHARACTER_HISTORY")!=nullptr;
  const bool skin_only=std::getenv("NORTHSTARCPP_QA_INDEXED_SKIN")!=nullptr;
  auto skin_ext=skin_only?query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_RESIDENT_SKIN_MODULE_ABI):nullptr;
  if(skin_only)require(skin_ext&&skin_ext->api,"Indexed skin API missing");


  WNDCLASSA cls{};cls.lpfnWndProc=DefWindowProcA;cls.hInstance=GetModuleHandleA(nullptr);cls.lpszClassName="NorthStarDeformationParity";
  require(RegisterClassA(&cls)!=0,"Register window");window=CreateWindowExA(0,cls.lpszClassName,"NorthStar QA",WS_OVERLAPPEDWINDOW,0,0,480,360,nullptr,nullptr,cls.hInstance,nullptr);
  require(window,"Create window");ShowWindow(window,SW_SHOWNA);UpdateWindow(window);
  ctx=renderer->create(window,std::getenv("NORTHSTARCPP_QA_WARP")?1:0);require(ctx,"Create renderer");
  AssetManager assets;assets.mount_directory("",argv[2]);
  if(std::getenv("NORTHSTARCPP_QA_GPU_XPBD")){
   auto cloth_ext=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_GPU_CLOTH_MODULE_ABI);
   require(cloth_ext&&cloth_ext->api,"GPU cloth API unavailable");
   auto cloth=static_cast<NorthStarRenderGpuClothApi const*>(cloth_ext->api);
   require(cloth->abi_version==1&&cloth->struct_size==sizeof(*cloth),"Cloth ABI");
   auto contact_ext=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_CLOTH_CONTACT_MODULE_ABI);
   auto contact=contact_ext?static_cast<NorthStarRenderClothContactApi const*>(contact_ext->api):nullptr;
   const bool expect_contact=std::getenv("NORTHSTARCPP_QA_GPU_CLOTH_CONTACT")!=nullptr;
   require(!expect_contact||contact,"Contact API missing");
   // Two independently simulated actors share one immutable original garment.
   auto model=load_native_model_resource(assets,"characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd");
   require(model.has_skin(),"Cloth rig");auto const& rig=*model.skeleton;
   CharacterSecondaryMotion cpu;
   CharacterSecondaryMotionConfig cfg;cfg.hair=false;cfg.xpbd=true;cfg.simulation_cell_size=.035f;
   cfg.bend_distances=std::getenv("NORTHSTARCPP_EXPERIMENTAL_GPU_CLOTH_BEND")!=nullptr;
   SkeletonPose bind(rig);auto rest=skin_native_model_cpu(model,bind.palette());
   cpu.initialize(rest,cfg);auto t=cpu.gpu_cloth_topology();
   require(!t.groups.empty()&&!t.edges.empty()&&!t.triangles.empty()&&t.groups.size()<cpu.stats().cloth_vertices,"Reduced cloth topology");
   size_t bend_edges=std::count_if(t.edges.begin(),t.edges.end(),[](auto const& e){return e.pad==1;});
   require(!cfg.bend_distances||bend_edges>0,"Missing reduced bending constraints");
   std::vector<NorthStarSkinMaterialVertex> vertices;
   for(size_t i=0;i<model.mesh.vertices.size();++i){
    auto const& v=model.mesh.vertices[i];auto const& w=model.vertex_skin[i];NorthStarSkinMaterialVertex p{};
    p.x=v.position.x;p.y=v.position.y;p.z=v.position.z;p.nx=v.normal.x;p.ny=v.normal.y;p.nz=v.normal.z;p.u=v.u;p.v=v.v;
    for(unsigned j=0;j<8;++j){p.joints[j]=w.joints[j];p.weights[j]=w.weights[j];}vertices.push_back(p);
   }
   std::vector<NorthStarDeformSection> sections;std::vector<NorthStarResidentSkinSection> materials;
   for(auto const& q:model.mesh.sections){NorthStarDeformSection a{};a.first_index=q.first_index;a.index_count=q.index_count;
    for(float& x:a.material.base_color)x=1.f;a.material.roughness=.6f;sections.push_back(a);
    NorthStarResidentSkinSection b{};b.first_index=a.first_index;b.index_count=a.index_count;b.material.material=a.material;b.material.opacity=1;b.material.alpha_cutoff=.5f;materials.push_back(b);}
   NorthStarGpuClothMesh c{};auto& m=c.topology;m.mesh_key=101;m.vertices=vertices.data();m.vertex_count=uint32_t(vertices.size());m.joint_count=uint32_t(rig.joints.size());
   m.indices=model.mesh.indices.data();m.index_count=uint32_t(model.mesh.indices.size());m.sections=sections.data();m.section_count=uint32_t(sections.size());
   m.groups=t.groups.data();m.group_count=uint32_t(t.groups.size());m.members=t.members.data();m.member_count=uint32_t(t.members.size());
   m.edges=t.edges.data();m.edge_count=uint32_t(t.edges.size());m.colors=t.colors.data();m.color_count=uint32_t(t.colors.size());
   m.vertex_group=t.vertex_group.data();m.adjacency=t.adjacency.data();m.faces=t.faces.data();m.face_count=uint32_t(t.faces.size());m.triangles=t.triangles.data();m.triangle_count=uint32_t(t.triangles.size());
   c.mobility=t.mobility.data();c.materials=materials.data();c.max_offset=.015f;c.compliance=1.e-7f;c.gravity=6.f;c.damping=.94f;c.follow=.13f;c.iterations=4;
   require(api->begin_frame(ctx),"Cloth begin");require(cloth->register_mesh(ctx,&c),"Register cloth");
   NorthStarRenderFrame f{};f.first_person=1;f.camera_override=1;f.camera_y=1;f.camera_z=-4;f.camera_fov_y_degrees=65;f.camera_near_clip=.1f;f.camera_far_clip=100;
   std::vector<NorthStarMaterialVertex> gpu(vertices.size()),control(vertices.size());
   size_t moved=0,pinned=0,unmapped=0,samples=0,face_checks=0;float max_offset=0,max_pin=0,min_area=1.f;unsigned moving_frames=0;
   size_t capsule_checks=0,additional_penetrations=0,near_contacts=0;
   std::unique_ptr<cloth_geometry_qa::Audit> geometry;
   cloth_geometry_qa::Stats geometry_stats;
   if(std::getenv("NORTHSTARCPP_QA_CLOTH_GEOMETRY")){
    cloth_geometry_qa::selftest();
    geometry=std::make_unique<cloth_geometry_qa::Audit>(t.triangles,t.vertex_group);
   }
   const bool expect_self=std::getenv("NORTHSTARCPP_EXPERIMENTAL_VULKAN_CLOTH_SELF_CONTACT")!=nullptr||std::getenv("NORTHSTARCPP_EXPERIMENTAL_D3D12_CLOTH_SELF_CONTACT")!=nullptr;
   size_t self_pairs=0,self_near=0,self_violations=0,bend_samples=0;
   float self_max_increase=0,bend_max_error=0;
   double bend_error_sum=0;
   float max_penetration_increase=0;
   constexpr unsigned frames=36;
   for(unsigned frame=0;frame<frames;++frame){
    if(frame)require(api->begin_frame(ctx),"Next cloth frame");
    if(frame==18)require(api->begin_frame(ctx),"Cloth history gap");
    auto clip=load_skeletal_clips(assets,"characters/humanoid/variants/female_urban_01/animations/walk.ycd",{"walk"},rig).front();
    SkeletonPose pose(rig);pose.sample(rig,clip,frame/60.f,true);
    std::vector<math::float4x4> local;remap_skin_palette_to_mesh(local,pose.palette(),model.mesh_to_skeleton);
    std::vector<float> packed;for(auto const& mat:local)for(auto const& row:mat.elements)packed.insert(packed.end(),row,row+4);
    auto body=character_animated_body_capsules(rig,local,model.mesh_to_skeleton);
    require(!body.empty()&&body.size()<=NORTHSTARCPP_GPU_CLOTH_MAX_CAPSULES,"Animated capsule fixture");
    std::vector<NorthStarGpuClothCapsule> caps;
    for(auto const& c:body)caps.push_back({{c.start.x,c.start.y,c.start.z},c.radius,{c.end.x,c.end.y,c.end.z},.006f});
    for(unsigned k=0;k<2;++k){
     NorthStarGpuClothPose p{};p.skin.mesh_key=m.mesh_key;p.skin.entity_id=k+1;p.skin.joint_count=m.joint_count;p.skin.palette=packed.data();
     p.skin.world[0]=p.skin.world[5]=p.skin.world[10]=p.skin.world[15]=1;
     p.dt=1.f/60;p.reset=k==1||frame==27;
     if(expect_contact){
      NorthStarGpuClothContactPose cp{p,caps.data(),uint32_t(caps.size())};
      require(contact->submit_pose(ctx,&cp),"Cloth contact pose");
     }else require(cloth->submit_pose(ctx,&p),"Cloth pose");
    }
    require(renderer->draw(ctx,&f),"Cloth draw");
    require(read(ctx,1,gpu.data(),m.vertex_count)&&read(ctx,2,control.data(),m.vertex_count),"Cloth GPU readback");
    bool moving=false;
    for(size_t i=0;i<gpu.size();++i){
     auto const& a=gpu[i];auto const& b=control[i];
     for(float v:{a.x,a.y,a.z,a.nx,a.ny,a.nz,a.u,a.v})require(std::isfinite(v),"Nonfinite cloth output");
     float d=math::float3{a.x-b.x,a.y-b.y,a.z-b.z}.magnitude();max_offset=std::max(max_offset,d);
     auto g=t.vertex_group[i];require(d<=c.max_offset+1.e-5f,"Cloth displacement exceeded bound");
     if(g==UINT32_MAX||t.mobility[g]==0||frame==0||frame==18||frame==27){
      max_pin=std::max(max_pin,d);require(d<1.e-6f,"Pinned, noncloth or reset vertex moved");
      if(g==UINT32_MAX)++unmapped;else if(t.mobility[g]==0)++pinned;
     }
     if(d>1.e-5f){++moved;moving=true;}
     require(a.u==b.u&&a.v==b.v,"Cloth UV changed");++samples;
    }
    if(moving)++moving_frames;
    if(geometry&&(frame%6==0||frame==35))geometry->sample(control,gpu,geometry_stats);
    auto pos=[](auto const& v){return math::float3{v.x,v.y,v.z};};
    std::vector<math::float3> bases(t.groups.size()),actuals(t.groups.size());
    for(size_t i=0;i<t.groups.size();++i){
     auto g=t.groups[i];math::float3 base{0,0,0},actual{0,0,0};
     for(uint32_t j=0;j<g.count;++j){
      auto v=t.members[g.start+j];base+=pos(control[v]);actual+=pos(gpu[v]);
     }
     base/=float(g.count);actual/=float(g.count);
     bases[i]=base;actuals[i]=actual;
     for(auto const& cap:body){
      auto distance=[&](math::float3 p){
       auto d=cap.end-cap.start;
       float u=std::clamp((p-cap.start).dot_product(d)/std::max(d.dot_product(d),1.e-12f),0.f,1.f);
       return (p-(cap.start+d*u)).magnitude();
      };
      float radius=cap.radius+.006f;
      float baseline=std::max(0.f,radius-distance(base));
      float final=std::max(0.f,radius-distance(actual));
      float increase=final-baseline;
      if(distance(base)<radius+c.max_offset)++near_contacts;
      max_penetration_increase=std::max(max_penetration_increase,increase);
      if(increase>.00008f)++additional_penetrations;
      ++capsule_checks;
     }
    }
    for(size_t i=0;i<bases.size();++i)for(size_t j=i+1;j<bases.size();++j){
     ++self_pairs;
     auto d=actuals[i]-actuals[j];float l2=d.dot_product(d);
     if(l2>=.012f*.012f)continue;
     ++self_near;
     float target=std::min(.012f,(bases[i]-bases[j]).magnitude());
     float inc=target-std::sqrt(l2);
     self_max_increase=std::max(self_max_increase,inc);
     if(inc>.00008f)++self_violations;
    }
    for(auto const& e:t.edges)if(e.pad==1){
     float error=std::abs((actuals[e.a]-actuals[e.b]).magnitude()-(bases[e.a]-bases[e.b]).magnitude());
     ++bend_samples;bend_error_sum+=error;bend_max_error=std::max(bend_max_error,error);
    }
    for(auto tr:t.triangles){
     auto normal=[&](auto const& mesh){return math::cross_product(pos(mesh[tr.b])-pos(mesh[tr.a]),pos(mesh[tr.c])-pos(mesh[tr.a]));};
     auto a=normal(control),b=normal(gpu);float aa=a.dot_product(a);
     if(aa>1.e-16f){float ratio=a.dot_product(b)/aa;min_area=std::min(min_area,ratio);require(ratio>=.199f,"Cloth face inversion/area");++face_checks;}
    }
   }
   NorthStarDeformStats st{};require(api->stats(ctx,&st),"Cloth counters");
   std::cout<<"GPU_CLOTH_DIAGNOSTIC moving_frames="<<moving_frames<<" moved="<<moved<<" self_violations="<<self_violations<<" capsule_violations="<<additional_penetrations<<" min_area_ratio="<<min_area<<"\n";
   require(moved&&moving_frames>0&&pinned&&unmapped&&st.mesh_uploads==1&&st.active_instances==2&&st.deformed_upload_bytes==0&&st.compute_dispatches==frames*8,"Cloth simulation/residency");
   std::cout<<"GPU_XPBD PASS frames="<<frames<<" moving_frames="<<moving_frames<<" samples="<<samples<<" moved="<<moved<<" pinned="<<pinned<<" unmapped="<<unmapped
    <<" particles="<<t.groups.size()<<" source_particles="<<cpu.stats().cloth_vertices<<" edges="<<t.edges.size()<<" bend_edges="<<bend_edges<<" colors="<<t.colors.size()<<" face_checks="<<face_checks
    <<" min_area_ratio="<<min_area<<" max_offset="<<max_offset<<" pin_error="<<max_pin<<" uploads="<<st.mesh_uploads<<" palette_bytes="<<st.palette_upload_bytes<<" deformed_bytes="<<st.deformed_upload_bytes<<" dispatches="<<st.compute_dispatches<<"\n";
   require(near_contacts>0,"No near contact samples");
   if(expect_contact)require(additional_penetrations==0,"Capsule penetration increased");
   std::cout<<"GPU_CLOTH_CONTACT "<<(expect_contact?"PASS":"BASELINE")<<" capsule_checks="<<capsule_checks
     <<" near_contacts="<<near_contacts<<" increased_penetration_samples="<<additional_penetrations
     <<" max_increase_m="<<max_penetration_increase<<" moving_frames="<<moving_frames<<"\n";
   require(self_near>0,"No self-contact neighborhood samples");
   if(expect_self)require(self_violations==0,"New reduced self penetration");
   std::cout<<"GPU_CLOTH_SELF "<<(expect_self?"PASS":"BASELINE")<<" pairs="<<self_pairs<<" near="<<self_near
    <<" violations="<<self_violations<<" max_increase_m="<<self_max_increase<<" moving_frames="<<moving_frames<<"\n";
   std::cout<<"GPU_CLOTH_BEND "<<(cfg.bend_distances?"ACTIVE":"OFF")<<" edges="<<bend_edges<<" samples="<<bend_samples
    <<" mean_abs_error_m="<<(bend_samples?bend_error_sum/bend_samples:0)<<" max_abs_error_m="<<bend_max_error<<"\n";
   if(geometry){
    auto const& g=geometry_stats;
    require(g.frames==7&&g.vertex_triangle_tests&&g.edge_triangle_tests,"Geometric QA sample coverage");
    std::cout<<"GPU_CLOTH_GEOMETRY AUDIT frames="<<g.frames<<" vertices="<<geometry->verts.size()<<" triangles="<<geometry->tris.size()<<" edges="<<geometry->edges.size()
     <<" vertex_triangle_tests="<<g.vertex_triangle_tests<<" near_pairs="<<g.near_pairs<<" new_near_violations="<<g.new_near_violations
     <<" max_distance_loss_m="<<g.max_distance_loss_m<<" edge_triangle_tests="<<g.edge_triangle_tests<<" strict_crossings="<<g.strict_crossings<<" new_crossings="<<g.new_crossings<<"\n";
   }
   cleanup();return 0;
  }
  auto model=load_native_model_resource(assets,"characters/humanoid/variants/male_urban_01_coverage/models/male_urban_01_coverage.ydd");
  require(model.has_skin(),"Model rig");auto const& rig=*model.skeleton;
  SkeletonPose bind(rig);auto rest=skin_native_model_cpu(model,bind.palette());
  GarmentCorrective correction(rest);auto t=correction.gpu_topology();
  std::vector<NorthStarSkinMaterialVertex> vertices;
  for(size_t i=0;i<model.mesh.vertices.size();++i){
   auto const& v=model.mesh.vertices[i];auto const& w=model.vertex_skin[i];NorthStarSkinMaterialVertex p{};
   p.x=v.position.x;p.y=v.position.y;p.z=v.position.z;p.nx=v.normal.x;p.ny=v.normal.y;p.nz=v.normal.z;p.u=v.u;p.v=v.v;
   for(unsigned j=0;j<8;++j){p.joints[j]=w.joints[j];p.weights[j]=w.weights[j];}vertices.push_back(p);
  }
  // Extra non-rendered probe proves that the actual provider addresses bone 343.
  NorthStarSkinMaterialVertex high{};high.x=.25f;high.ny=1;high.u=.17f;high.v=.83f;high.joints[0]=343;high.weights[0]=1;
  vertices.push_back(high);
  std::vector<NorthStarDeformRange> groups,colors,adj;
  for(auto q:t.groups)groups.push_back({q.start,q.count});
  for(auto q:t.colors)colors.push_back({q.start,q.count});
  for(auto q:t.adjacency)adj.push_back({q.start,q.count});
  adj.push_back({0,0});auto vertex_group=t.vertex_group;vertex_group.push_back(UINT32_MAX);
  std::vector<NorthStarDeformEdge> edges;for(auto q:t.edges)edges.push_back({q.a,q.b,q.rest,0});
  std::vector<NorthStarDeformTriangle> triangles;for(auto q:t.triangles)triangles.push_back({q[0],q[1],q[2],0});
  std::vector<NorthStarDeformSection> sections;
  for(auto const& q:model.mesh.sections){NorthStarDeformSection a{};a.first_index=q.first_index;a.index_count=q.index_count;
   for(float& x:a.material.base_color)x=1.f;a.material.roughness=.6f;sections.push_back(a);}
  NorthStarDeformMesh m{};
  m.mesh_key=42;m.vertices=vertices.data();m.vertex_count=uint32_t(vertices.size());m.joint_count=344;
  m.indices=model.mesh.indices.data();m.index_count=uint32_t(model.mesh.indices.size());m.sections=sections.data();m.section_count=uint32_t(sections.size());
  m.groups=groups.data();m.group_count=uint32_t(groups.size());m.members=t.members.data();m.member_count=uint32_t(t.members.size());
  m.edges=edges.data();m.edge_count=uint32_t(edges.size());m.colors=colors.data();m.color_count=uint32_t(colors.size());
  m.vertex_group=vertex_group.data();m.adjacency=adj.data();m.faces=t.faces.data();m.face_count=uint32_t(t.faces.size());m.triangles=triangles.data();m.triangle_count=uint32_t(triangles.size());
  require(api->begin_frame(ctx),"Begin");
  if(skin_only){
   std::vector<NorthStarResidentSkinSection> ss;
   for(auto const& q:sections){NorthStarResidentSkinSection a{};a.first_index=q.first_index;a.index_count=q.index_count;
    a.material.material=q.material;a.material.opacity=1.f;a.material.alpha_cutoff=.5f;a.material.blend_mode=1;ss.push_back(a);}
   NorthStarResidentSkinMesh skin{};skin.mesh_key=m.mesh_key;skin.vertices=m.vertices;skin.vertex_count=m.vertex_count;
   skin.joint_count=m.joint_count;skin.indices=m.indices;skin.index_count=m.index_count;skin.sections=ss.data();skin.section_count=uint32_t(ss.size());
   auto sa=static_cast<NorthStarRenderResidentSkinApi const*>(skin_ext->api);
   require(sa->register_mesh(ctx,&skin),"Register indexed skin");
  }else require(api->register_mesh(ctx,&m),"Register real mesh");
  std::vector<NorthStarMaterialVertex> gpu(vertices.size());
  std::array<std::vector<NorthStarMaterialVertex>,2> prior{gpu,gpu};auto previous=gpu;
  unsigned history_matches=0,history_resets=0;

  NorthStarRenderFrame f{};f.first_person=1;f.camera_override=1;f.camera_y=1;f.camera_z=-4;f.camera_fov_y_degrees=65;f.camera_near_clip=.1f;f.camera_far_clip=100;
  float max_pos=0,max_normal=0,max_uv=0,max_high=0;size_t samples=0;unsigned frames=0;
  for(std::string state:{"idle","walk","run","walk_upstairs"}){
   auto clip=load_skeletal_clips(assets,"characters/humanoid/male_base/animations/"+state+".ycd",{state},rig).front();
   for(float phase:{.13f,.41f,.79f}){
    if(frames)require(api->begin_frame(ctx),"Begin next pose");
    const bool gap=frames==6;
    if(gap)require(api->begin_frame(ctx),"Simulated frame without submitted characters");

    std::array<MeshAsset,2> expected;
    for(unsigned k=0;k<2;++k){
     SkeletonPose pose(rig);float sample=k?1.f-phase:phase;pose.sample(rig,clip,(clip.frames-1.f)*sample/clip.sample_rate,true);
     auto palette=pose.palette();solve_rigid_helpers(rig,palette,71,true);
     expected[k]=skin_native_model_cpu(model,palette);if(!skin_only)correction.apply(expected[k],.025f,1.5f,24,true,&t);
     std::vector<math::float4x4> local;remap_skin_palette_to_mesh(local,palette,model.mesh_to_skeleton);local.resize(344);
     for(size_t i=palette.size();i<local.size();++i)local[i].identity();
     local[343].elements[3][0]=.5f+float(k)*.1f;
     std::vector<float> packed;packed.reserve(344*16);for(auto const& mat:local)for(auto const& row:mat.elements)packed.insert(packed.end(),row,row+4);
     NorthStarDeformPose p{};p.mesh_key=m.mesh_key;p.entity_id=k+1;p.joint_count=344;p.palette=packed.data();
     p.world[0]=p.world[5]=p.world[10]=p.world[15]=1;
     p.world[12]=float(k)*1.5f;p.world[14]=.25f;
     require(api->submit_pose(ctx,&p),"Submit pose");
    }

    require(!read(ctx,1,gpu.data(),m.vertex_count),"Unrendered output incorrectly exposed");
    require(renderer->draw(ctx,&f),"Draw production frame");
    for(unsigned k=0;k<2;++k){
     require(read(ctx,k+1,gpu.data(),m.vertex_count),"Read production VB");
     if(history&&frames&&!gap){
      require(read_previous(ctx,k+1,previous.data(),m.vertex_count),"Read previous GPU VB");
      require(std::memcmp(previous.data(),prior[k].data(),gpu.size()*sizeof(gpu[0]))==0,"Previous GPU VB differs from last rendered frame");
      ++history_matches;
     }else{
      require(!read_previous(ctx,k+1,previous.data(),m.vertex_count),"Stale previous geometry exposed");
      ++history_resets;
     }
     prior[k]=gpu;

     float pos=0,normal=0,uv=0;
     for(size_t j=0;j<expected[k].vertices.size();++j){
      auto const& a=gpu[j];auto const& b=expected[k].vertices[j];
      for(float z:{a.x,a.y,a.z,a.nx,a.ny,a.nz,a.u,a.v})require(std::isfinite(z),"Nonfinite GPU vertex");
      auto p=math::float3{a.x-float(k)*1.5f,a.y,a.z-.25f};auto n=math::float3{a.nx,a.ny,a.nz};
      pos=std::max(pos,(p-b.position).magnitude());normal=std::max(normal,(n-b.normal).magnitude());uv=std::max({uv,std::abs(a.u-b.u),std::abs(a.v-b.v)});
     }
     auto const& a=gpu.back();float h=std::max({std::abs(a.x-(.75f+1.6f*k)),std::abs(a.y),std::abs(a.z-.25f),std::abs(a.ny-1),std::abs(a.u-.17f),std::abs(a.v-.83f)});
     max_pos=std::max(max_pos,pos);max_normal=std::max(max_normal,normal);max_uv=std::max(max_uv,uv);max_high=std::max(max_high,h);
     samples+=gpu.size();std::cout<<"PARITY "<<argv[3]<<" "<<state<<" phase="<<phase<<" entity="<<k+1<<" position_m="<<pos<<" normal="<<normal<<" uv="<<uv<<" high="<<h<<"\n";
    }
    ++frames;
   }
  }
  NorthStarDeformStats stats{};require(api->stats(ctx,&stats),"Stats");
  require(stats.mesh_uploads==1&&stats.resident_meshes==1&&stats.active_instances==2&&stats.compute_dispatches==frames*(skin_only?(std::string(argv[3])=="d3d11"?2:4):8)&&stats.deformed_upload_bytes==0&&stats.palette_upload_bytes==uint64_t(frames)*2*344*64,"Residency/multiple instance contract");
  bool ok=max_pos<.0001f&&max_normal<.001f&&max_uv<1.e-6f&&max_high<1.e-6f;
  std::cout<<"PRODUCTION_PARITY "<<(ok?"PASS":"FAIL")<<" skin_only="<<skin_only<<" provider="<<argv[3]<<" frames="<<frames<<" instances=2 samples="<<samples<<" vertices="<<m.vertex_count<<" palette=344 max_position_m="<<max_pos<<" max_normal="<<max_normal<<" max_uv="<<max_uv<<" high_joint_error="<<max_high<<" uploads="<<stats.mesh_uploads<<" dispatches="<<stats.compute_dispatches<<" deformed_bytes="<<stats.deformed_upload_bytes<<"\n";

  require(history?history_matches==20&&history_resets==4:history_matches==0&&history_resets==24,"History counters");
  std::cout<<"TEMPORAL_HISTORY PASS provider="<<argv[3]<<" enabled="<<history<<" exact_previous_matches="<<history_matches<<" rejected_invalid_history="<<history_resets<<"\n";

  if(ok)if(auto size=std::getenv("NORTHSTARCPP_QA_CROWD_SIZE")){
   auto count=std::stoul(size);require(count>=2&&count<=100,"Crowd fixture count");
   auto timing_ext=query(NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_TIMING_MODULE_ABI);
   require(timing_ext&&timing_ext->api,"Missing timestamp API");
   auto timing=static_cast<NorthStarRenderTimingApi const*>(timing_ext->api);
   auto clip=load_skeletal_clips(assets,"characters/humanoid/male_base/animations/walk.ycd",{"walk"},rig).front();
   f.camera_y=4;f.camera_z=-20;f.camera_pitch=-.15f;f.camera_far_clip=150;
   std::vector<double> cpu_ms,gpu_ms;
   constexpr unsigned crowd_frames=8;
   for(unsigned frame=0;frame<crowd_frames;++frame){
    auto start=std::chrono::steady_clock::now();
    require(api->begin_frame(ctx),"Crowd begin");
    for(unsigned k=0;k<count;++k){
     SkeletonPose pose(rig);float phase=std::fmod(.071f*k+.073f*frame,1.f);
     pose.sample(rig,clip,(clip.frames-1.f)*phase/clip.sample_rate,true);
     auto palette=pose.palette();solve_rigid_helpers(rig,palette,71,true);
     std::vector<math::float4x4> local;remap_skin_palette_to_mesh(local,palette,model.mesh_to_skeleton);local.resize(344);
     for(size_t j=palette.size();j<local.size();++j)local[j].identity();
     local[343].elements[3][0]=.5f+.001f*k;
     std::vector<float> packed;packed.reserve(344*16);for(auto const& mat:local)for(auto const& row:mat.elements)packed.insert(packed.end(),row,row+4);
     NorthStarDeformPose p{};p.mesh_key=m.mesh_key;p.entity_id=k+1;p.joint_count=344;p.palette=packed.data();
     p.world[0]=p.world[5]=p.world[10]=p.world[15]=1;
     p.world[12]=float(k%10)*1.7f-7.65f;p.world[14]=float(k/10)*2.1f;
     require(api->submit_pose(ctx,&p),"Crowd pose");
    }
    require(renderer->draw(ctx,&f),"Crowd frame");
    auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    NorthStarRenderTimingStats ts{};require(timing->read(ctx,&ts),"Crowd GPU timestamps");
    if(frame>=2){cpu_ms.push_back(elapsed);if(ts.valid)gpu_ms.push_back(ts.total_gpu_ms);}
   }
   NorthStarDeformStats now{};require(api->stats(ctx,&now),"Crowd stats");
   require(now.mesh_uploads==1&&now.active_instances==count&&now.resident_meshes==1&&now.deformed_upload_bytes==0,"Crowd residency");
   require(now.compute_dispatches-stats.compute_dispatches==uint64_t(count)*crowd_frames*4,"Crowd dispatch count");
   require(now.indexed_draws-stats.indexed_draws==uint64_t(count)*crowd_frames*40,"Crowd multi-pass draw count");
   // Confirm the first and last actor have different independent GPU output.
   for(unsigned k:{0u,unsigned(count-1)}){
    require(read(ctx,k+1,gpu.data(),m.vertex_count),"Crowd readback");
    auto const& a=gpu.back();
    require(std::abs(a.x-(.75f+.001f*k+float(k%10)*1.7f-7.65f))<1.e-5f&&std::abs(a.z-float(k/10)*2.1f)<1.e-5f,"Crowd pose alias");
   }
   auto median=[](std::vector<double> v){std::sort(v.begin(),v.end());return v.empty()?-1.:v[v.size()/2];};
   std::cout<<"CROWD_RESIDENCY PASS provider="<<argv[3]<<" actors="<<count<<" frames="<<crowd_frames
            <<" source_uploads="<<now.mesh_uploads<<" palette_bytes="<<now.palette_upload_bytes-stats.palette_upload_bytes
            <<" deformed_bytes="<<now.deformed_upload_bytes<<" dispatches="<<now.compute_dispatches-stats.compute_dispatches
            <<" indexed_draws="<<now.indexed_draws-stats.indexed_draws<<" cpu_wall_p50_ms="<<median(cpu_ms)
            <<" total_gpu_p50_ms="<<median(gpu_ms)<<" gpu_samples="<<gpu_ms.size()<<"\n";
  }
  cleanup();return ok?0:3;
 }catch(std::exception const& e){std::cerr<<e.what()<<"\n";cleanup();return 1;}
}

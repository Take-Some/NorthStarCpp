// Export actual skinned triangle positions/normals, preserving section and index order.
#include <northstarcpp/assets.hpp>
#include <northstarcpp/native_model.hpp>
#include <northstarcpp/skeleton.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <array>
#include <northstarcpp/character_secondary_motion.hpp>
#include <northstarcpp/endorphin_support_skin.hpp>
#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstdlib>
using namespace northstarcpp;
namespace fs=std::filesystem;
static void cloth_test(AssetManager& assets,NativeModelResource const& model,std::string const& ref){
 auto const& rig=*model.skeleton;
 for(int mode=0;mode<6;++mode){
    bool xpbd=mode!=0;
  size_t frames=0,fallbacks=0,repairs=0,projections=0,particles=0;
  float max_error=0.f,min_area=1.f,max_offset=0.f;
  std::vector<double> times;
  double integrate=0,project=0,contact=0,guard=0,normals=0,self_contact=0,body_contact=0;size_t batches=0,colors=0,sim_vertices=0,sim_edges=0,sim_fallbacks=0,contact_rejections=0;double transfer=0;
  for(std::string name:{"idle","walk","run"}){
   auto clips=load_skeletal_clips(assets,"characters/humanoid/variants/female_urban_01/animations/"+name+".ycd",{name},rig);
   if(clips.size()!=1)throw std::runtime_error("Missing cloth clip");
   CharacterSecondaryMotion solver;CharacterSecondaryMotionConfig cfg;cfg.xpbd=xpbd;cfg.bend_distances=false;cfg.profile=true;cfg.colored_constraints=mode>=2;cfg.parallel_constraints=mode==3;cfg.simulation_cell_size=mode==4?.02f:mode==5?.035f:0.f;
   SkeletonPose pose(rig);
   for(unsigned frame=0;frame<30;++frame){
    pose.sample(rig,clips.front(),frame/60.f,true);
    auto source=skin_native_model_cpu(model,pose.palette());auto mesh=source;
    if(!frame){solver.initialize(source,cfg);particles=solver.stats().vertices;}
    std::vector<math::float4x4> palette;remap_skin_palette_to_mesh(palette,pose.palette(),model.mesh_to_skeleton);
    auto capsules=character_animated_body_capsules(rig,palette,model.mesh_to_skeleton);
    auto start=std::chrono::steady_clock::now();solver.step(mesh,1.f/60.f,{0,0,.004f},capsules);
    times.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
    auto st=solver.stats();sim_vertices=st.simulation_vertices;sim_edges=st.simulation_edges;sim_fallbacks+=st.simulation_fallbacks;contact_rejections+=st.transfer_contact_rejections;transfer+=st.transfer_ms;integrate+=st.integrate_ms;project+=st.project_ms;contact+=st.contact_ms;self_contact+=st.self_contact_ms;body_contact+=st.body_contact_ms;guard+=st.guard_ms;normals+=st.normals_ms;batches+=st.parallel_batches;colors=st.stretch_colors;++frames;fallbacks+=st.orientation_fallbacks;repairs+=st.orientation_corrections;projections+=st.xpbd_projections;
    max_error=std::max(max_error,st.max_relative_edge_error);max_offset=std::max(max_offset,st.max_offset);
    if(mesh.indices!=source.indices||!particles||(xpbd&&st.max_relative_edge_error>.35001f))throw std::runtime_error("Invalid cloth topology or strain");
    auto sub=[](Vector3 a,Vector3 b){return Vector3{a.x-b.x,a.y-b.y,a.z-b.z};};
    auto cross=[](Vector3 a,Vector3 b){return Vector3{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};};
    auto dot=[](Vector3 a,Vector3 b){return a.x*b.x+a.y*b.y+a.z*b.z;};
    for(size_t i=0;i+2<mesh.indices.size();i+=3){
     auto a=mesh.indices[i],b=mesh.indices[i+1],c=mesh.indices[i+2];
     auto n=cross(sub(source.vertices[b].position,source.vertices[a].position),sub(source.vertices[c].position,source.vertices[a].position));
     if(dot(n,n)<=1.e-18f)continue;
     auto m=cross(sub(mesh.vertices[b].position,mesh.vertices[a].position),sub(mesh.vertices[c].position,mesh.vertices[a].position));
     auto ratio=dot(n,m)/dot(n,n);
     if(!std::isfinite(ratio)||ratio<.1999f)throw std::runtime_error("Cloth orientation violation");
     min_area=std::min(min_area,ratio);
    }
    if(mode>=4)for(size_t i=0;i<mesh.vertices.size();++i){
     auto a=source.vertices[i].position,b=mesh.vertices[i].position;
     if(a.x==b.x&&a.y==b.y&&a.z==b.z)continue;
     for(auto const& c:capsules){
      auto d=sub(c.end,c.start);float len=dot(d,d);
      auto dist=[&](Vector3 p){auto u=sub(p,c.start);float t=len>1.e-8f?std::clamp(dot(u,d)/len,0.f,1.f):0.f;Vector3 v{u.x-t*d.x,u.y-t*d.y,u.z-t*d.z};return dot(v,v);};
      float r=c.radius+cfg.body_contact_margin;
      float depth=std::sqrt(std::min(r*r,dist(a)))-std::sqrt(dist(b));
      if(depth>.0001f){std::cerr<<"CAPSULE_FAIL model="<<ref<<" clip="<<name<<" frame="<<frame<<" vertex="<<i<<" depth_m="<<depth<<"\n";throw std::runtime_error("Reduced cloth added capsule penetration");}
     }
    }
   }
  }
  std::sort(times.begin(),times.end());
  if(mode>=4&&sim_vertices>=particles)throw std::runtime_error("Simulation mesh not reduced");
  if(xpbd&&!projections)throw std::runtime_error("XPBD inactive");
  std::cout<<"NATIVE_CLOTH_PASS mode="<<(mode==0?"legacy":mode==1?"xpbd_stretch":mode==2?"xpbd_colored":mode==3?"xpbd_parallel":mode==4?"reduced_20mm":"reduced_35mm")<<" model="<<ref<<" frames="<<frames<<" particles="<<particles
   <<" sim_vertices="<<sim_vertices<<" sim_edges="<<sim_edges<<" contact_rejections="<<contact_rejections<<" sim_fallbacks="<<sim_fallbacks<<" transfer_mean_ms="<<transfer/frames<<" fallbacks="<<fallbacks<<" repairs="<<repairs<<" projections="<<projections<<" min_area="<<min_area<<" max_xpbd_edge_error="<<max_error
   <<" max_offset="<<max_offset<<" colors="<<colors<<" parallel_batches="<<batches<<" integrate_mean_ms="<<integrate/frames<<" project_mean_ms="<<project/frames<<" contact_mean_ms="<<contact/frames<<" self_contact_mean_ms="<<self_contact/frames<<" body_contact_mean_ms="<<body_contact/frames<<" guard_mean_ms="<<guard/frames<<" normals_mean_ms="<<normals/frames<<" step_p50_ms="<<times[times.size()/2]<<" step_p95_ms="<<times[times.size()*95/100]<<"\n";
 }
}
static void legwear_fit_test(AssetManager& assets,NativeModelResource const& model,std::string const& ref){
 auto const& rig=*model.skeleton;auto fitted=model,previous=model;
 auto bytes=assets.read(ref+".endorphin");
 auto profile=endorphin::parse_profile(std::string(bytes.begin(),bytes.end()),rig);
 auto old_profile=profile;
 old_profile.skin_fit_sections.erase(std::remove_if(old_profile.skin_fit_sections.begin(),old_profile.skin_fit_sections.end(),
    [](auto const& name){return name.rfind("shoes_boots_",0)==0;}),old_profile.skin_fit_sections.end());
 auto old=endorphin::fit_support_skin(rig,old_profile,model.mesh,model.mesh_to_skeleton,previous.vertex_skin,false);
 if(!old)throw std::runtime_error("Missing previous support skin fit");
 for(auto const& sec:model.mesh.sections)if(sec.name.rfind("shoes_boots_",0)==0&&std::find(profile.skin_fit_sections.begin(),profile.skin_fit_sections.end(),sec.name)==profile.skin_fit_sections.end())profile.skin_fit_sections.push_back(sec.name);
 auto report=endorphin::fit_support_skin(rig,profile,model.mesh,model.mesh_to_skeleton,fitted.vertex_skin);
 if(!report||!report->changed)throw std::runtime_error("Missing support skin fit");
 struct Counts{size_t bad=0,total=0;float worst=0;};Counts orig,fit,prev,boot_orig,boot_fit;
 for(std::string name:{"idle","walk","run"}){
  auto clips=load_skeletal_clips(assets,"characters/humanoid/variants/female_urban_01/animations/"+name+".ycd",{name},rig);
  if(clips.size()!=1)throw std::runtime_error("Missing clip");
  SkeletonPose pose(rig);
  for(unsigned f=0;f<30;++f){
   pose.sample(rig,clips.front(),f/60.f,true);
   auto a=skin_native_model_cpu(model,pose.palette()),b=skin_native_model_cpu(fitted,pose.palette()),c=skin_native_model_cpu(previous,pose.palette());
   for(auto const& sec:model.mesh.sections){
    bool boot=sec.name.rfind("shoes_boots_",0)==0;
    if(!boot&&sec.name.rfind("pants",0)!=0&&sec.name.rfind("jeans",0)!=0)continue;
    for(size_t k=sec.first_index;k+2<sec.first_index+sec.index_count;k+=3)for(unsigned e=0;e<3;++e){
     auto i=model.mesh.indices[k+e],j=model.mesh.indices[k+(e+1)%3];
     float rest=(model.mesh.vertices[i].position-model.mesh.vertices[j].position).magnitude();
     if(rest<.005f)continue;
     for(auto pair:{std::pair<MeshAsset const*,Counts*>{&a,boot?&boot_orig:&orig},{&b,boot?&boot_fit:&fit},{&c,boot?nullptr:&prev}}){
      if(!pair.second)continue;
      float posed=(pair.first->vertices[i].position-pair.first->vertices[j].position).magnitude();
      float ratio=posed/rest;++pair.second->total;
      pair.second->worst=std::max(pair.second->worst,ratio);
      if(ratio>2.f&&posed-rest>.01f)++pair.second->bad;
     }
    }
   }
  }
 }
 std::cout<<"LEGWEAR_WEIGHTS_AB model="<<ref<<" changed="<<report->changed<<" samples="<<orig.total<<" original_stretched="<<orig.bad<<" fitted_stretched="<<fit.bad<<" original_max_ratio="<<orig.worst<<" fitted_max_ratio="<<fit.worst<<" previous_stretched="<<prev.bad<<" previous_max_ratio="<<prev.worst<<" boot_original_stretched="<<boot_orig.bad<<" boot_fitted_stretched="<<boot_fit.bad<<" boot_original_max_ratio="<<boot_orig.worst<<" boot_fitted_max_ratio="<<boot_fit.worst<<"\n";
}
static void legwear_test(AssetManager& assets,NativeModelResource const& model,std::string const& ref){
 auto const& rig=*model.skeleton;size_t tested=0,frames=0;
 for(std::string name:{"idle","walk","run"}){
  auto clips=load_skeletal_clips(assets,"characters/humanoid/variants/female_urban_01/animations/"+name+".ycd",{name},rig);
  if(clips.size()!=1)throw std::runtime_error("Missing legwear clip");
  CharacterSecondaryMotion solver;SkeletonPose pose(rig);
  for(unsigned f=0;f<30;++f){
   pose.sample(rig,clips.front(),f/60.f,true);auto source=skin_native_model_cpu(model,pose.palette());auto mesh=source;
   if(!f)solver.initialize(source);
   std::vector<math::float4x4> palette;remap_skin_palette_to_mesh(palette,pose.palette(),model.mesh_to_skeleton);
   solver.step(mesh,1.f/60.f,{0,0,.004f},character_animated_body_capsules(rig,palette,model.mesh_to_skeleton));
   for(auto const& sec:source.sections){
    if(sec.name.rfind("pants",0)!=0&&sec.name.rfind("jeans",0)!=0)continue;
    for(size_t i=sec.first_index;i<sec.first_index+sec.index_count;++i){
     auto k=source.indices[i];auto const& a=source.vertices[k];auto const& b=mesh.vertices[k];
     if(a.position.x!=b.position.x||a.position.y!=b.position.y||a.position.z!=b.position.z||a.normal.x!=b.normal.x||a.normal.y!=b.normal.y||a.normal.z!=b.normal.z)
      throw std::runtime_error("Fitted pants changed by secondary motion");
     ++tested;
    }
   }
   ++frames;
  }
 }
 if(!tested)throw std::runtime_error("No fitted legwear tested");
 std::cout<<"NATIVE_LEGWEAR_PASS model="<<ref<<" frames="<<frames<<" index_samples="<<tested<<"\n";
}
int main(int argc,char** argv){
 if(argc<4)return 2;
 try{
  AssetManager assets;assets.mount_directory("",argv[1]);
  fs::path dest=argv[2];fs::create_directories(dest);
  for(int k=3;k<argc;++k){
   std::string ref=argv[k];auto model=load_native_model_resource(assets,ref);
   if(!model.has_skin()||model.skeleton->joints.size()!=71)throw std::runtime_error("Expected female wardrobe rig");
   if(std::getenv("NORTHSTARCPP_QA_LEGWEAR_WEIGHTS")){legwear_fit_test(assets,model,ref);continue;}
   if(std::getenv("NORTHSTARCPP_QA_FITTED_LEGWEAR")){legwear_test(assets,model,ref);continue;}
   if(std::getenv("NORTHSTARCPP_QA_XPBD_CLOTH")){cloth_test(assets,model,ref);continue;}
   auto const& rig=*model.skeleton;
   const bool ankle_audit=std::getenv("NORTHSTARCPP_QA_ANKLE_COMPATIBILITY")!=nullptr;
   if(ankle_audit){
    try{
     auto bytes=assets.read(ref+".endorphin");
     auto profile=endorphin::parse_profile(std::string(bytes.begin(),bytes.end()),rig);
     if(!endorphin::fit_support_skin(rig,profile,model.mesh,model.mesh_to_skeleton,model.vertex_skin))
       throw std::runtime_error("Invalid ankle QA support profile");
    }catch(std::exception const& e){
     if(std::string(e.what()).find("Asset not found:")==std::string::npos)throw;
    }
   }
   for(std::string clip:{"idle","walk","run"}){
    auto clips=load_skeletal_clips(assets,"characters/humanoid/variants/female_urban_01/animations/"+clip+".ycd",{clip},rig);
    if(clips.size()!=1)throw std::runtime_error("Missing clip "+clip);
    auto const& c=clips.front();
    for(unsigned sample=0;sample<(ankle_audit?1u:3u);++sample){
     SkeletonPose pose(rig);pose.sample(rig,c,(c.frames-1.f)/c.sample_rate*(.17f+.33f*sample),true);
     auto mesh=skin_native_model_cpu(model,pose.palette());
     std::ofstream file(dest/(fs::path(ref).stem().string()+"_"+clip+"_"+std::to_string(sample)+".bin"),std::ios::binary);
     if(!file)throw std::runtime_error("Cannot open export");
     auto u32=[&](uint32_t x){file.write(reinterpret_cast<char const*>(&x),4);};
     file.write("NWP1",4);u32(uint32_t(mesh.sections.size()));
     for(auto const& sec:mesh.sections){
      u32(uint32_t(sec.name.size()));file.write(sec.name.data(),sec.name.size());u32(uint32_t(sec.index_count/3));
      if(sec.index_count%3)throw std::runtime_error("Section topology");
      for(size_t i=sec.first_index;i<sec.first_index+sec.index_count;++i){
       auto const& v=mesh.vertices.at(mesh.indices.at(i));
       float data[]={v.position.x,v.position.y,v.position.z,v.normal.x,v.normal.y,v.normal.z};
       file.write(reinterpret_cast<char const*>(data),sizeof(data));
      }
     }
     if(!file)throw std::runtime_error("Pose export failed");
    }
   }
   std::cout<<"POSE_EXPORT_PASS "<<ref<<" poses="<<(ankle_audit?3:9)<<"\n";
  }
  return 0;
 }catch(std::exception const& e){std::cerr<<e.what()<<"\n";return 1;}
}

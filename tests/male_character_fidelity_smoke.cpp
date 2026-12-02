// Native male fidelity QA: real assets, all named clips, actual CPU skinning.
// Reports geometric strain; does not certify visual garment intersections.
#include <northstarcpp/assets.hpp>
#include <northstarcpp/native_model.hpp>
#include <northstarcpp/skeleton.hpp>
#include <northstarcpp/advanced_deformation.hpp>
#include <northstarcpp/section_skin_palette.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
using namespace northstarcpp;
int main(int argc,char** argv){
 if(argc<2||argc>4)return 2;
 try{
  AssetManager a;a.mount_directory("",argv[1]);
  const std::string mode=argc>=3?argv[2]:"base";
  const bool inter=argc==4&&std::string(argv[3])=="interpolated";
  const bool dense=inter||(argc==4&&std::string(argv[3])=="dense");
  if(argc==4&&!dense)return 2;
  const bool coverage=mode=="coverage_corrective";
  const bool colored=mode=="colored_corrective"||coverage;
  const bool anatomical=mode=="anatomical"||mode=="anatomical_corrective"||colored;
  const bool corrective=mode=="corrective"||mode=="anatomical_corrective"||colored;
  const bool rigid=mode=="rigid"||mode=="advanced"||corrective||anatomical;
  const bool dual=mode=="dual"||mode=="advanced";
  const bool driven=mode=="drivers"||rigid||dual;
  if(mode!="base"&&mode!="deformation"&&!driven)return 2;
  using namespace northstarcpp::deformation;
  auto q=quaternion(float4{.2f,.3f,.4f,.8f}).normalize();
  auto m=matrix(q,{.2f,.3f,-.4f});auto rt=rotation(m);
  if(std::abs(dot(q,rt))<.99999f||!deformation::rigid(m))throw std::runtime_error("Row quaternion roundtrip");
  auto st=swing_twist(q,{1,0,0});if(std::abs(dot(mul(st.swing,st.twist),q))<.99999f||std::abs(st.twist.y)>1.e-6f||std::abs(st.twist.z)>1.e-6f)throw std::runtime_error("Swing twist roundtrip");
  auto d=dual_quat(m);auto t=scale(mul(d.dual,conj(d.real)),2);
  if((float3{t.x,t.y,t.z}-translation(m)).magnitude()>1.e-5f)throw std::runtime_error("DQ translation roundtrip");
  std::cout<<"ADVANCED_MATH_PASS\n";
  // 344-joint source palette with two disjoint 172-joint sections.
  // Deliberately include a weighted influence above 255.
  MeshAsset fixture;std::vector<SkinWeights> sw(348);
  std::vector<float4x4> full(344);
  for(unsigned j=0;j<344;++j){full[j].identity();full[j].elements[3][0]=.001f*j;}
  for(unsigned j=0;j<348;++j){
   MeshVertex v{};v.position={float(j)*.001f,0,0};fixture.vertices.push_back(v);
   fixture.indices.push_back(j);sw[j].joints.fill(0);sw[j].weights.fill(0);
   unsigned id=j<174?j%172:172+(j-174)%172;
   sw[j].joints[0]=id;sw[j].weights[0]=.75f;
   sw[j].joints[1]=j<174?0:343;sw[j].weights[1]=.25f;
  }
  fixture.sections={{"a","a",0,174,true},{"b","b",174,174,true}};
  auto compact=compact_skin_sections(fixture,sw,full.size());
  if(!compact||compact->size()!=2)throw std::runtime_error("344-joint palette failed");
  std::vector<float4x4> local;
  for(size_t section=0;section<2;++section){
   auto const& part=compact->at(section);gather_section_palette(local,full,part);
   if(local.size()!=172||part.vertices.size()!=174)throw std::runtime_error("Compact draw topology");
   for(size_t j=0;j<part.vertices.size();++j){
    auto const& v=part.vertices[j];auto const& weights=sw[section*174+j];float actual=0,expected=0;
    for(unsigned k=0;k<8;++k)if(weights.weights[k]>0){
     if(part.global_joints[v.joints[k]]!=weights.joints[k]||v.weights[k]!=weights.weights[k])
      throw std::runtime_error("Compact skin influence changed");
     actual+=v.weights[k]*(v.x+local[v.joints[k]].elements[3][0]);
     expected+=weights.weights[k]*(v.x+full[weights.joints[k]].elements[3][0]);
    }
    if(std::abs(actual-expected)>1.e-6f)throw std::runtime_error("Compact palette parity");
   }
  }
  fixture.sections={{"oversize","a",0,348,true}};
  if(compact_skin_sections(fixture,sw,full.size()))throw std::runtime_error("Oversize section must fall back");
  std::cout<<"SECTION_PALETTE_PASS source=344 max_draw=172 oversized_fallback=1\n";

  const bool extended=driven||(argc==3&&std::string(argv[2])=="deformation");
  auto rig=load_skeleton(a,driven?"characters/humanoid/skeletons/male_base_deformation_driven.ymt":extended?"characters/humanoid/skeletons/male_base_deformation.ymt":"characters/humanoid/skeletons/male_base.ymt");
  std::string slug=coverage?"male_urban_01_coverage":driven?"male_urban_01_deformation_driven":extended?"male_urban_01_deformation":"male_urban_01";
  if(driven && rig.secondary_palette_constraints.empty())throw std::runtime_error("Missing authored drivers");
  std::cout<<"RIG joints="<<rig.joints.size()<<" drivers="<<rig.secondary_palette_constraints.size()<<"\n";
  auto model=load_native_model_resource(a,"characters/humanoid/variants/"+slug+"/models/"+slug+".ydd");
  if(rig.joints.size()!=(extended?187u:71u) || !model.has_skin() || model.mesh.sections.size()!=(coverage?10u:11u) || !model.unresolved_materials.empty() || model.materials.size()!=5)
   throw std::runtime_error("male YDD/YMT/PBR unresolved");
  auto primary=load_skeleton(a,"characters/humanoid/skeletons/male_base.ymt");
  for(size_t i=0;i<primary.joints.size();++i)
   if(primary.joints[i].name!=rig.joints[i].name || primary.joints[i].parent!=rig.joints[i].parent)
    throw std::runtime_error("Primary YCD index mapping changed");
  size_t extra_vertices=0;
  for(auto const& skin:model.vertex_skin){
   bool extra=false;float sum=0;
   for(int k=0;k<8;++k){
    if(skin.joints[k]>=rig.joints.size() || !std::isfinite(skin.weights[k]) || skin.weights[k]<0)
     throw std::runtime_error("Invalid extended skin influence");
    sum+=skin.weights[k];extra|=skin.joints[k]>=71&&skin.weights[k]>0;
   }
   if(std::abs(sum-1.f)>.01f)throw std::runtime_error("Unnormalized skin");
   extra_vertices+=extra;
  }
  if(extended&&extra_vertices==0)throw std::runtime_error("No extended vertex weights");
  SkeletonPose rest(rig);
  for(auto const& m:rest.palette())for(int i=0;i<4;++i)for(int j=0;j<4;++j)
   if(std::abs(m.elements[i][j]-(i==j?1.f:0.f))>.001f)
    throw std::runtime_error("Nonidentity bind palette");
  std::cout<<"BIND_AND_WEIGHTS_PASS extended_vertices="<<extra_vertices<<"\n";
  auto base=skin_native_model_cpu(model,rest.palette());
  if(dual){SkinStats bs;auto db=skin_dual_cpu(model,rest.palette(),bs);for(size_t i=0;i<base.vertices.size();++i)if((db.vertices[i].position-base.vertices[i].position).magnitude()>1.e-4f)throw std::runtime_error("DQ bind mismatch");}
  SolverStats total_solver;SkinStats total_skin;CorrectiveStats total_corrective;
  GarmentCorrective garment(base);
  auto topology=colored?garment.gpu_topology():GarmentCorrective::GpuTopology{};
  if(colored)std::cout<<"COLOR_TOPOLOGY groups="<<topology.groups.size()<<" edges="<<topology.edges.size()<<" colors="<<topology.colors.size()<<"\n";
  auto distance=[](auto const& a,auto const& b){
   auto d=a-b;return std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z);
  };
  double worst=1; size_t sampled=0;
  for(auto state:{"idle","walk","walk_backward","run","walk_start","walk_stop","walk_upstairs","walk_downstairs","turn_left","turn_right"}){
   auto clips=load_skeletal_clips(a,"characters/humanoid/male_base/animations/"+std::string(state)+".ycd",{state},rig);
   if(clips.size()!=1||clips[0].frames<2)throw std::runtime_error("missing clip "+std::string(state));
   auto const& c=clips.front();double strain=1,motion=0; size_t worst_index=0; unsigned wi=0,wj=0;
   const unsigned last=dense?(c.frames-1)*(inter?2:1):8;
   for(unsigned frame=0;frame<=last;++frame){
    ++sampled;float seconds=dense?frame/(c.sample_rate*(inter?2.f:1.f)):(c.frames-1.f)/c.sample_rate*frame/8.f;
    SkeletonPose pose(rig);pose.sample(rig,c,seconds,true);
    SkeletonPose original(primary);original.sample(primary,c,seconds,true);
    for(size_t i=0;i<primary.joints.size();++i)for(int row=0;row<4;++row)for(int col=0;col<4;++col)
     if(std::abs(pose.palette()[i].elements[row][col]-original.palette()[i].elements[row][col])>1.e-5f)
      throw std::runtime_error("Deformation driver modified primary pose");
    auto palette=pose.palette();
    if(rigid){auto ss=solve_rigid_helpers(rig,palette,71,anatomical);total_solver.rigid_drivers+=ss.rigid_drivers;total_solver.affine_fallbacks+=ss.affine_fallbacks;}
    for(size_t i=0;i<primary.joints.size();++i)for(int row=0;row<4;++row)for(int col=0;col<4;++col)
     if(std::abs(palette[i].elements[row][col]-original.palette()[i].elements[row][col])>1.e-5f)
      throw std::runtime_error("Advanced solver modified primary pose");
    SkinStats sk;auto mesh=dual?skin_dual_cpu(model,palette,sk):skin_native_model_cpu(model,palette);
    total_skin.dual_vertices+=sk.dual_vertices;total_skin.linear_fallbacks+=sk.linear_fallbacks;
    if(corrective){auto st=garment.apply(mesh,.025f,1.5f,colored?24:16,colored,&topology);total_corrective.moved_vertices+=st.moved_vertices;total_corrective.max_displacement=std::max(total_corrective.max_displacement,st.max_displacement);}
    if(mesh.vertices.size()!=base.vertices.size())throw std::runtime_error("skin size mismatch");
    for(size_t i=0;i<mesh.vertices.size();++i){
     auto p=mesh.vertices[i].position;
     if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||std::abs(p.x)>5||std::abs(p.y)>5||std::abs(p.z)>5)throw std::runtime_error("nonfinite or runaway vertex");
     motion=std::max(motion,double(distance(p,base.vertices[i].position)));
    }
    for(size_t k=0;k+2<base.indices.size();k+=3)for(int e=0;e<3;++e){
     auto i=base.indices[k+e],j=base.indices[k+(e+1)%3];float l=distance(base.vertices[i].position,base.vertices[j].position);
     if(l<.002f)continue;
     auto ratio=double(distance(mesh.vertices[i].position,mesh.vertices[j].position)/l); if(ratio>strain){strain=ratio;worst_index=k;wi=i;wj=j;}
    }
   }
   worst=std::max(worst,strain);
   for(auto const& sec:model.mesh.sections)if(worst_index>=sec.first_index&&worst_index<sec.first_index+sec.index_count)std::cout<<" section="<<sec.name;
   for(auto i:{wi,wj}){auto p=base.vertices[i].position;std::cout<<" v="<<i<<" ("<<p.x<<","<<p.y<<","<<p.z<<")";auto const& sk=model.vertex_skin[i];for(int j=0;j<8;++j)if(sk.weights[j]>.01)std::cout<<" "<<rig.joints[sk.joints[j]].name<<":"<<sk.weights[j];}
   std::cout<<"\n";
   std::cout<<"MALE_CPU_SKIN "<<state<<" frames="<<c.frames<<" max_edge_ratio="<<strain<<" max_pose_delta_m="<<motion<<"\n";
  }
  std::cout<<"SOLVER_STATS rigid="<<total_solver.rigid_drivers<<" affine_fallbacks="<<total_solver.affine_fallbacks<<" dq_vertices="<<total_skin.dual_vertices<<" lbs_fallbacks="<<total_skin.linear_fallbacks<<"\n";
  std::cout<<"CORRECTIVE_STATS moved="<<total_corrective.moved_vertices<<" max_offset_m="<<total_corrective.max_displacement<<"\n";
  std::cout<<"PRIMARY_POSE_PARITY_PASS "<<sampled<<" poses\n";
  std::cout<<"NATIVE_ASSET_PLAYBACK_PASS vertices="<<base.vertices.size()<<" max_edge_ratio="<<worst<<"\n";
  if(worst>3.){std::cerr<<"FIDELITY_GATE_FAIL edge stretch > 3x; candidate not admitted\n";return 3;}
  return 0;
 }catch(std::exception const& e){std::cerr<<e.what()<<"\n";return 1;}
}

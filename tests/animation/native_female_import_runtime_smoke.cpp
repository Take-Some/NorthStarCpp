#include <northstarcpp/assets.hpp>
#include <northstarcpp/character.hpp>
#include <northstarcpp/native_model.hpp>
#include <northstarcpp/posture_ik.hpp>
#include <northstarcpp/material.hpp>
#include <northstarcpp/skeleton.hpp>
#include <northstarcpp/scene.hpp>
#include <filesystem>
#include "viewport_arm_visibility.hpp"
#include "viewport_skeletal_animation.hpp"
#include <cmath>
#include <array>
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <set>
#include <stdexcept>
using namespace northstarcpp;
int main(int argc,char** argv) {
 if(argc!=2)return 2;
 try {
  AssetManager a;a.mount_directory("",argv[1]);
  std::string pre="characters/humanoid/variants/female_urban_01/";
  auto prefab=load_scene(std::filesystem::path(argv[1])/
      "prefabs/characters/female_urban_01.nprefab");
  if(prefab.objects.size()!=1 ||
     prefab.objects.front().node.asset!=pre+"models/female_urban_01.ydd")
      throw std::runtime_error("composite prefab model binding");
  bool found_native_idle=false;
  for(auto const& component:prefab.components)
      if(component.entity_id==prefab.objects.front().node.id &&
         component.type=="engine.model.animation" &&
         component.payload==pre+"animations/idle.ycd@idle")
          found_native_idle=true;
  if(!found_native_idle)
      throw std::runtime_error("prefab native animation not installed");
  auto rig=load_skeleton(a,"characters/humanoid/skeletons/female_base.ymt");
  if(rig.joints.size()!=71 || rig.joint_index("WeaponRight")!=26 ||
     rig.joints[26].parent!=24 || !rig.humanoid.valid ||
     rig.humanoid.r_hand_prop!=26 || rig.humanoid.l_hand_prop!=25)
     throw std::runtime_error("humanoid rig or weapon socket mapping");
  // The native WeaponRight helper must orient a zero-offset handgun
  // forward when the right wrist is aligned to the canonical grip frame.
  math::float4x4 basic_grip;
  basic_grip.identity();
  basic_grip.elements[0][0]=0.f;
  basic_grip.elements[0][1]=0.f;
  basic_grip.elements[0][2]=1.f;
  basic_grip.elements[1][0]=-1.f;
  basic_grip.elements[1][1]=0.f;
  basic_grip.elements[1][2]=0.f;
  basic_grip.elements[2][0]=0.f;
  basic_grip.elements[2][1]=-1.f;
  basic_grip.elements[2][2]=0.f;
  auto gun_socket_basis=math::create_rotation(rig.joints[26].bind.rotation)*
      basic_grip;
  auto gun_forward=gun_socket_basis.transform_direction({0.f,0.f,1.f});
  std::cout<<"WEAPON native forward="<<gun_forward.x<<","
      <<gun_forward.y<<","<<gun_forward.z<<"\\n";
  if(gun_forward.z<.98f || std::abs(gun_forward.x)>.12f ||
     std::abs(gun_forward.y)>.12f)
     throw std::runtime_error("WeaponRight barrel misaligned with actor");
  auto model=load_character_model(a,pre+"models/female_urban_01.ydd",rig);
  // The actual viewport uses load_native_model_resource(), NOT just
  // load_character_model(). A valid YDD without a companion YMT or
  // with unresolved YMAT slots can otherwise look invisible in-game.
  auto viewport_model=load_native_model_resource(a,pre+"models/female_urban_01.ydd");
  if(!viewport_model.has_skin() ||
     viewport_model.mesh.sections.size()!=13 ||
     !viewport_model.unresolved_materials.empty() ||
     viewport_model.materials.size()!=13)
      throw std::runtime_error("actual viewport native YDD/YMT/PBR coverage");
  if(std::abs(viewport_model.mesh_to_skeleton.elements[0][0]+1.f)>.001f ||
     std::abs(viewport_model.mesh_to_skeleton.elements[2][2]+1.f)>.001f ||
     std::abs(viewport_model.mesh_to_skeleton.elements[1][1]-1.f)>.001f)
      throw std::runtime_error("RED4 -Z forward presentation basis not applied");
  // Verify that the actual rendered CPU reference retains a volumetric
  // torso after animating; merely having sweater sections in the YDD is
  // not a sufficient regression check.
  auto idle_test=load_skeletal_clips(a,pre+"animations/idle.ycd",{"idle"},rig);
  if(idle_test.size()!=1)throw std::runtime_error("HD idle missing");
  SkeletonPose pose_test(rig);
  pose_test.sample(rig,idle_test.front(),.5f,true);
  // Imported RED4 faces toward -Z. After the authored RY(180) basis,
  // +Z is the gaze-forward direction of the native actor. Check both
  // yaw and pitch signs from the actual Head joint, not only source math.
  const auto head=rig.joint_index("Head");
  const auto neck=rig.joint_index("Neck");
  if(head>=rig.joints.size() || neck>=rig.joints.size())
    throw std::runtime_error("required look-at bones missing");
  math::float3 const actor_forward=
    viewport_model.mesh_to_skeleton.transform_direction({0.f,0.f,-1.f});
  if(actor_forward.z<.99f)
    throw std::runtime_error("actor forward not converted to +Z");
  auto const head_local=rig.inverse_bind[head].transform_direction(actor_forward);
  auto const neck_local=rig.inverse_bind[neck].transform_direction(actor_forward);
  auto measure=[&](math::float3 target) {
    DistributedLookAt ik(rig,{
      {"Neck",.32f,.27f,neck_local},
      {"Head",1.f,.72f,head_local}});
    SkeletonPose pose(rig);
    math::float4x4 identity;identity.identity();
    if(!ik.set_direction(target,1.f))throw std::runtime_error("invalid look direction");
    for(int frame=0;frame<120;++frame) {
      pose.sample(rig,idle_test.front(),.5f,true);
      ik.apply(pose,identity,1.f/60.f);
    }
    return pose.joints_world()[head].transform_direction(head_local);
  };
  auto center=measure({0.f,0.f,1.f});
  auto right=measure({.45f,0.f,1.f});
  auto left=measure({-.45f,0.f,1.f});
  auto up=measure({0.f,.30f,1.f});
  auto down=measure({0.f,-.30f,1.f});
  if(right.x<center.x+.12f || left.x>center.x-.12f ||
     up.y<center.y+.08f || down.y>center.y-.08f)
    throw std::runtime_error("reversed camera-to-head look direction");
  std::cout<<"LOOK PASS neutral="<<center.x<<","<<center.y
           <<" right="<<right.x<<" left="<<left.x
           <<" up="<<up.y<<" down="<<down.y<<"\n";
  auto deformed=skin_native_model_cpu(viewport_model,pose_test.palette());
  for(auto const& section:deformed.sections) {
   if(section.name!="sweater_body_skinned" &&
      section.name!="vest_body_skinned" &&
      section.name!="hair_skinned" &&
      section.name!="face_skinned")continue;
   float low[3]{1.e9f,1.e9f,1.e9f};
   float high[3]{-1.e9f,-1.e9f,-1.e9f};
   std::size_t count=0;
   for(std::size_t k=section.first_index;k<section.first_index+section.index_count;++k) {
    if(k>=deformed.indices.size())throw std::runtime_error("section indices overflow");
    auto const index=deformed.indices[k];
    if(index>=deformed.vertices.size())throw std::runtime_error("vertex overflow");
    auto const& xyz=deformed.vertices[index].position;
    for(int j=0;j<3;++j) {
     low[j]=std::min(low[j],(&xyz.x)[j]);
     high[j]=std::max(high[j],(&xyz.x)[j]);
    }
    ++count;
   }
   if(count<100 || high[0]-low[0]<.10f ||
      high[1]-low[1]<.05f ||high[2]-low[2]<.03f)
     throw std::runtime_error("animated HD body section collapsed: "+section.name);
   std::cout<<"PART "<<section.name
            <<" x="<<low[0]<<".."<<high[0]
            <<" y="<<low[1]<<".."<<high[1]
            <<" z="<<low[2]<<".."<<high[2]<<"\\n";
  }
  std::size_t nv=0,ni=0,arm_verts=0;
  std::set<std::string> materials;
  for(auto const& part:model.parts) {
   if(part.skin.size()!=part.mesh.vertices.size())throw std::runtime_error("skin count");
   auto arm_mask=viewport_detail::first_person_arm_visibility(rig,part.skin);
   arm_verts+=std::count(arm_mask.begin(),arm_mask.end(),std::uint8_t{1});
   nv+=part.skin.size();ni+=part.mesh.indices.size();
   materials.insert(part.mesh.material);
   for(auto const& skin:part.skin) {
    float total=0.f;
    for(int i=0;i<8;++i) {
     if(skin.joints[i]>=71||skin.weights[i]<0||skin.weights[i]>1)
      throw std::runtime_error("skin palette");
     total+=skin.weights[i];
    }
    if(std::abs(total-1.f)>.005f)throw std::runtime_error("weight sum");
   }
  }
  if(nv!=45831||ni!=63956*3||model.parts.size()!=13||materials.size()!=13)
   throw std::runtime_error("native mesh totals");
  auto looks=load_character_appearance(a,model,pre+"materials/hd_appearance.ymat",
                                      pre+"textures/hd_appearance.ytd");
  if(looks.size()!=13)throw std::runtime_error("texture section coverage");
  for(auto const& look:looks)
   if(look.texture.mips.empty()||look.texture.mips.front().width<32||look.texture.data.empty())
    throw std::runtime_error("missing character texture");
  // Every high-definition component uses its own native named material.
  // The original 128px light-crowd atlas is NOT an active material source.
  std::set<std::string> named_slots;
  for(auto const& ref:materials) {
   auto m=load_material_definition(a,ref);
   auto at=ref.rfind('@');
   if(at==std::string::npos)throw std::runtime_error("unnamed PBR section");
   named_slots.insert(ref.substr(at+1));
   if(m.textures[0].rgba8.size()<4)
    throw std::runtime_error("missing HD material albedo");
   if(ref.find("@hair")!=std::string::npos) {
    if(m.blend_mode!=1 || m.alpha_cutoff<.18f ||
       m.textures[0].rgba8.size()<1024u*1024u*4u)
       throw std::runtime_error("hair masked PBR texture is invalid");
    bool transparent=false,visible=false;
    auto const& pixels=m.textures[0].rgba8;
    for(std::size_t i=3;i<pixels.size();i+=4) {
     transparent|=pixels[i]<128;
     visible|=pixels[i]>180;
    }
    if(!transparent || !visible)
     throw std::runtime_error("original hair strand transparency missing");
   } else {
    if(m.blend_mode!=0)
     throw std::runtime_error("opaque HD skin/cloth shader is wrong");
   }
  }
  std::set<std::string> expected={
   "neck","hands","face","face_details",
   "sweater_body","sweater_sleeves","sweater_trim",
   "vest_body","vest_trim","jeans","sneakers_body","sneakers_details","hair"
  };
  if(named_slots!=expected || arm_verts<150)
   throw std::runtime_error("HD anatomy/material/arm coverage");
  std::pair<char const*,char const*> clips[]={
    {"idle.ycd","idle"},
    {"walk.ycd","walk"},{"walk_backward.ycd","walk_backward"},
    {"run.ycd","run"},{"sprint.ycd","sprint"},
    {"jump.ycd","jump"},{"fall.ycd","fall"},
    {"land_soft.ycd","land_soft"},{"land_medium.ycd","land_medium"},
    {"land_hard.ycd","land_hard"},
    {"walk_talk_back.ycd","walk_0__talk__neutral_back__01"},
    {"walk_talk_right.ycd","walk_0__talk__neutral_right__01"}};
  for(auto const& [file,entry]:clips) {
   auto c=load_skeletal_clips(a,pre+"animations/"+file,{entry},rig);
   if(c.size()!=1||c[0].joints.size()!=71||c[0].frames<2)
    throw std::runtime_error("YCD source incompatible");
   SkeletonPose pose(rig);pose.sample(rig,c[0],0.25f,true);
   if(pose.palette().size()!=71)throw std::runtime_error("YCD playback");
   // Crucially validate actual skeletal displacement over the timeline.
   // Loading a clip with correct track counts does not prove animated motion.
   auto const leftFoot=rig.joint_index("LeftFoot");
   auto const rightFoot=rig.joint_index("RightFoot");
   auto const leftHand=rig.joint_index("LeftHand");
   if(leftFoot>=71||rightFoot>=71||leftHand>=71)
      throw std::runtime_error("Female native joint indices lost");
   auto joint_at=[&](std::size_t index) {
       return pose.joints_world()[index].transform_position({0.f,0.f,0.f});
   };
   pose.sample(rig,c[0],0.f,true);
   auto const footA=joint_at(leftFoot);
   auto const handA=joint_at(leftHand);
   float largest=0.f;
   for(int i=1;i<=8;++i) {
      pose.sample(rig,c[0],((float(c[0].frames)-1.f)/c[0].sample_rate)*float(i)/9.f,true);
      auto const footB=joint_at(leftFoot);
      auto const handB=joint_at(leftHand);
      auto const leg=(footB-footA).magnitude();
      auto const arm=(handB-handA).magnitude();
      largest=std::max(largest,std::max(leg,arm));
   }
   std::string const state=file;
   if((state=="walk.ycd"||state=="walk_backward.ycd"||
       state=="run.ycd"||state=="sprint.ycd"||
       state=="jump.ycd"||state=="fall.ycd") && largest<.025f)
      throw std::runtime_error("Animation stays in bind/static pose: "+state);
   if(state=="idle.ycd") {
      SkeletonPose bind_pose(rig);
      auto const base=bind_pose.joints_world()[leftHand].transform_position({0.f,0.f,0.f});
      if(handA.y > base.y-.08f)
         throw std::runtime_error("Idle failed to lower the T-pose arms");
   }
   if(state=="walk.ycd"||state=="run.ycd"||state=="jump.ycd")
      std::cout<<"MOTION "<<state<<" max_joint_displacement_m="<<largest<<"\\n";
  }
  // Native source-backed 2-hand single-pistol capture (not dual-wield).
   struct PistolCapture{char const* file;char const* clip;float max_gap;};
   for(auto const& source:std::array<PistolCapture,3>{{
        {"pistol_aim.ycd","pistol_aim",.12f},
        {"pistol_fingers.ycd","pistol_fingers",.10f},
        {"pistol_range_aim.ycd","pistol_range_aim",.18f}}}) {
       auto original=load_skeletal_clips(a,pre+"animations/"+
           std::string(source.file),{source.clip},rig);
       if(original.size()!=1||original[0].joints.size()!=71)
           throw std::runtime_error("Original woman_base pistol motion missing");
       SkeletonPose pistol(rig);
       pistol.sample(rig,original[0],0.f,true);
       auto const rh=rig.joint_index("RightHand");
       auto const lh=rig.joint_index("LeftHand");
       if(rh>=71||lh>=71)throw std::runtime_error("Pistol hands missing");
       auto const right=pistol.joints_world()[rh].transform_position(
           {0.f,0.f,0.f});
       auto const left=pistol.joints_world()[lh].transform_position(
           {0.f,0.f,0.f});
       float const gap=(right-left).magnitude();
       if(gap<.01f||gap>source.max_gap)
           throw std::runtime_error("Original weapon grip is not two-handed");
       std::cout<<"PISTOL_SOURCE "<<source.clip<<" hand_gap_m="<<gap<<"\n";
   }
   // The renderer's REAL upper-body composition must preserve original
   // close-hand grip while the locomotion legs keep their walk cycle.
   {
       auto walking=load_skeletal_clips(a,pre+"animations/walk.ycd",{"walk"},rig);
       auto source=load_skeletal_clips(a,pre+"animations/pistol_aim.ycd",
                                      {"pistol_aim"},rig);
       SkeletonPose locomotion(rig),pistol(rig),composed(rig);
       locomotion.sample(rig,walking[0],.43f,true);
       pistol.sample(rig,source[0],1.f,true);
       std::vector<JointTransform> layered;
       std::vector<std::uint8_t> key_mask;
       if(!viewport_detail::compose_upper_body_reload(
             rig,locomotion.local_transforms(),pistol.local_transforms(),
             layered,key_mask,source[0],&walking[0],1.f))
           throw std::runtime_error("Original pistol upper-body layer unavailable");
       for(auto const* name:{"LeftUpLeg","RightUpLeg","LeftLeg","RightLeg"}) {
           auto const idx=rig.joint_index(name);
           auto const& a=locomotion.local_transforms()[idx].rotation;
           auto const& b=layered[idx].rotation;
           if(std::abs(a.x-b.x)+std::abs(a.y-b.y)+std::abs(a.z-b.z)+
              std::abs(a.w-b.w)>1.e-5f)
               throw std::runtime_error("Pistol layer replaced real locomotion");
       }
       composed.set_local_transforms(rig,layered,key_mask);
       auto const right=composed.joints_world()[
           rig.joint_index("RightHand")].transform_position({0.f,0.f,0.f});
       auto const left=composed.joints_world()[
           rig.joint_index("LeftHand")].transform_position({0.f,0.f,0.f});
       auto const gap=(right-left).magnitude();
       std::cout<<"PISTOL_LAYER animated_walk_hand_gap_m="<<gap<<"\n";
       if(!std::isfinite(gap)||gap>.18f)
           throw std::runtime_error("Original pistol layering separates wrists");
   }
   // Compare hand skinning under all original source-backed clips to bind.
  auto hand_section=std::find_if(viewport_model.mesh.sections.begin(),
      viewport_model.mesh.sections.end(),
      [](MeshSection const& s){return s.name=="hands_skinned";});
  if(hand_section==viewport_model.mesh.sections.end())
      throw std::runtime_error("hands section not found");
  SkeletonPose baseline_pose(rig);
  auto baseline_skin=skin_native_model_cpu(viewport_model,baseline_pose.palette());
  auto length=[&](MeshAsset const& m,unsigned i,unsigned j){
      auto const& a=m.vertices[i].position;
      auto const& b=m.vertices[j].position;
      auto x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;
      return std::sqrt(x*x+y*y+z*z);
  };
  float worst_stretch=1.f;
  float worst_reference=0.f,worst_animated=0.f;
  unsigned worst_i=0,worst_j=0;
  std::string worst_state="bind";
  for(auto const* state:{"idle","walk","run","sprint","jump","fall"}) {
      auto motion=load_skeletal_clips(a,pre+"animations/"+
          std::string(state)+".ycd",{state},rig);
      if(motion.size()!=1)throw std::runtime_error("hand QA clip missing");
      for(int frame=0;frame<=4;++frame) {
          SkeletonPose skeletal(rig);
          auto const& c=motion[0];
          skeletal.sample(rig,c,(c.frames-1.f)/c.sample_rate*frame/4.f,true);
          auto posed=skin_native_model_cpu(viewport_model,skeletal.palette());
          auto end=hand_section->first_index+hand_section->index_count;
          for(auto k=hand_section->first_index;k+2<end;k+=3) {
              auto x=baseline_skin.indices[k];
              auto y=baseline_skin.indices[k+1];
              auto z=baseline_skin.indices[k+2];
              for(auto e:std::array<std::pair<unsigned,unsigned>,3>{
                   {{x,y},{y,z},{z,x}}}) {
                  auto orig=length(baseline_skin,e.first,e.second);
                  if(orig<.002f)continue;
                  auto stretch=length(posed,e.first,e.second)/orig;
                  if(stretch>worst_stretch){
                      worst_stretch=stretch;worst_state=state;
                      worst_i=e.first;worst_j=e.second;
                      worst_reference=orig;
                      worst_animated=length(posed,e.first,e.second);
                  }
              }
          }
      }
  }
  if(worst_stretch>3.0f)
      throw std::runtime_error("animated hand stretch regression: incorrect mesh-to-rig bind basis");
  std::cout<<"HAND QA worst triangle edge ratio="<<worst_stretch
           <<" state="<<worst_state<<" initial="<<worst_reference
           <<" animated="<<worst_animated
           <<" verts="<<worst_i<<","<<worst_j<<"\\n";
  for(auto i:{worst_i,worst_j}) {
      auto const& v=baseline_skin.vertices.at(i).position;
      auto const& skin=viewport_model.vertex_skin.at(i);
      std::cout<<"  VERTEX "<<i<<" rest="<<v.x<<","<<v.y<<","<<v.z;
      for(int k=0;k<8;++k)if(skin.weights[k]>.005f)
        std::cout<<" "<<rig.joints[skin.joints[k]].name<<"="<<skin.weights[k];
      std::cout<<"\\n";
  }
  std::cout<<"PASS YDD="<<nv<<" verts YMT=71 PBR="<<materials.size()
           <<" textured_parts="<<looks.size()<<" fps_arm_vertices="<<arm_verts
           <<" YCD=12 WeaponRight=26\n";
  return 0;
 }catch(std::exception const& e){
  std::cerr<<"FAIL "<<e.what()<<"\n";return 1;
 }
}

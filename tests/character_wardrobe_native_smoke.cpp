#include <northstarcpp/assets.hpp>
#include <northstarcpp/native_model.hpp>
#include <northstarcpp/character_appearance.hpp>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <unordered_map>
#include <cmath>
#include <cstdlib>
#include <northstarcpp/render_materials_api.h>
using namespace northstarcpp;
namespace fs=std::filesystem;
static void check(bool value,char const* message){if(!value)throw std::runtime_error(message);}
int main(int argc,char** argv){
 if(argc!=2)return 2;
 try{
  fs::path shared=argv[1];AssetManager store;store.mount_directory("",shared);
  std::unordered_map<std::string,NativeModelResource> cache;
  std::unordered_map<std::string,std::vector<std::string>> categories;
  const bool specialized=std::getenv("NORTHSTARCPP_EXPERIMENTAL_CHARACTER_SHADING")!=nullptr;
  const std::pair<const char*,uint32_t> shading_fixtures[]={
   {"female_face_detail/appearance.ymat@skin_young",1},
   {"female_face_detail/appearance.ymat@skin_middle",1},
   {"female_face_detail/appearance.ymat@eye_young",2},
   {"female_face_detail/appearance.ymat@eye_middle",2},
   {"male_diversity/appearance.ymat@head_young",1},
   {"male_diversity/appearance.ymat@head_older",1},
   {"male_diversity/appearance.ymat@cards_black_carbon",3},
   {"male_diversity/appearance.ymat@cards_brown_medium",3},
   {"male_diversity/appearance.ymat@cards_ginger_copper",3},
   {"male_hair/hair.ymat@cards",3},
   {"female_face_detail/appearance.ymat@oral",0},
   {"female_face_detail/appearance.ymat@lashes",0},
   {"female_hair_detail/hair.ymat@corpo_bun_cap",0}
  };
  for(auto const& entry:shading_fixtures){
   auto m=load_material_definition(store,std::string("characters/wardrobe/materials/")+entry.first);
   auto expected=specialized?entry.second:0u;
   if(expected==1u&&std::getenv("NORTHSTARCPP_EXPERIMENTAL_SCREEN_SPACE_SSS"))expected=4u;
   check(m.shading_model==expected,"Native character material dispatch");
   if(expected==3u&&std::getenv("NORTHSTARCPP_EXPERIMENTAL_HAIR_FLOW"))
    check(m.textures[3].width==512&&m.textures[3].height==512&&
          m.textures[3].rgba8.size()==512u*512u*4u&&m.metallic==0.f,"Original hair flow texture binding");
   else if(entry.second==3u)check(m.textures[3].rgba8.empty(),"Hair flow disabled fallback");
   check(m.graph_shader_defines.empty(),"Character material unexpectedly uses graph variant");
  }
  check(northstar_material_shading_model(0)==0&&northstar_material_shading_model(3)==0&&
        northstar_material_shading_model(NORTHSTARCPP_CHARACTER_SHADING_TAG+3)==3&&
        northstar_material_shading_model(NORTHSTARCPP_CHARACTER_SHADING_TAG+4)==4&&
        northstar_material_shading_model(NORTHSTARCPP_CHARACTER_SHADING_TAG+5)==5&&
        northstar_material_shading_model(NORTHSTARCPP_CHARACTER_SHADING_TAG+6)==0,"Character shading tag");
  std::cout<<"CHARACTER_SHADING_MATERIAL_PASS specialized="<<specialized<<" fixtures="<<std::size(shading_fixtures)<<"\n";
  auto wet=load_material_definition(store,"characters/wardrobe/materials/eye_wetness_qa/wetness.ymat@wetness");
  check(wet.blend_mode==2&&wet.metallic==0.f&&wet.opacity==1.f&&
    wet.shading_model==(specialized&&std::getenv("NORTHSTARCPP_EXPERIMENTAL_EYE_WETNESS")?5u:0u),"Wetness material dispatch");
  check(wet.base_color[3]==(wet.shading_model==5u?1.f:0.f),"Wetness disabled fallback");
  size_t sections=0,vertices=0;
  for(auto const& f:fs::recursive_directory_iterator(shared/"characters/wardrobe")){
   if(!f.is_regular_file()||f.path().extension()!=".ydd")continue;
   auto path=fs::relative(f.path(),shared).generic_string();
   auto category=f.path().parent_path().filename().string();
   auto model=load_native_model_resource(store,path,true);
   check(model.has_skin(),"Wardrobe bind");
   auto joints=model.skeleton->joints.size();check(joints==71||joints==187,"Wardrobe rig count");
   check(!model.mesh.sections.empty()&&model.unresolved_materials.empty(),"Wardrobe unresolved materials");
   for(auto const& s:model.mesh.sections)check(model.materials.count(s.material_reference)!=0,"Missing wardrobe material");
   for(auto const& w:model.vertex_skin){
    float sum=0;for(unsigned k=0;k<8;k++){check(w.joints[k]<joints&&std::isfinite(w.weights[k])&&w.weights[k]>=0,"Wardrobe skin weights");sum+=w.weights[k];}
    check(std::abs(sum-1)<.01f,"Wardrobe weight sum");
   }
   sections+=model.mesh.sections.size();vertices+=model.mesh.vertices.size();
   categories[std::to_string(joints)+"/"+category].push_back(path);
   // Retain geometry and material metadata, not large decoded texture arrays,
   // for composition tests; material availability was checked above.
   for(auto& entry:model.materials)entry.second={};
   cache.emplace(path,std::move(model));
   std::cout<<"WARDROBE_ITEM_PASS "<<path<<"\n";
  }
  check(cache.size()>=67,"Wardrobe inventory incomplete");
  std::string base="characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd";
  CharacterAppearanceRegistry reg;
  const std::string mandatory[]={"Head","Hair","UpperBody","LowerBody","Footwear"};
  for(size_t i=0;i<20;i++){
   uint64_t id=i+1;
   for(size_t k=0;k<5;k++){
    auto& v=categories.at("71/"+mandatory[k]);auto path=v[(i*(k+1)+k)%v.size()];
    check(!reg.equip(id,base,*parse_appearance_slot(mandatory[k]),{path,{}}).empty(),"Wardrobe slot");
   }
   if(i%2){auto& v=categories.at("71/Accessories");reg.equip(id,base,AppearanceSlot::Accessories,{v[i%v.size()],{}});}
   auto snap=reg.inspect(id);check(snap.has_value(),"Missing snapshot");
   auto composite=compose_native_character_appearance(*snap,[&](auto const& path){return cache.at(path);});
   check(composite.has_skin()&&composite.mesh.vertices.size()>10000,"Invalid native composition");
   check(composite.mesh.indices.size()>20000,"Invalid native triangles");
   for(auto const& slot:mandatory){
    bool found=false;for(auto const& section:composite.mesh.sections)if(section.name.rfind(slot+"_",0)==0)found=true;
    check(found,"Missing mandatory composed slot");
   }
   CharacterAppearanceRegistry restored;restored.restore(id,reg.serialize(id));
   check(restored.inspect(id)->parts==snap->parts,"Wardrobe serialization");
  }
  // Verify every new cross-source upper bundle in an actual character.
  size_t cross=0;
  for(auto const& path:categories.at("71/UpperLayers")){
   const uint64_t id=100+cross;
   for(auto const& slot:mandatory){
    auto model=slot=="UpperBody"?path:categories.at("71/"+slot).front();
    reg.equip(id,base,*parse_appearance_slot(slot),{model,{}});
   }
   auto composed=compose_native_character_appearance(*reg.inspect(id),[&](auto const& p){return cross==0?load_native_model_resource(store,p,true):cache.at(p);});
   check(composed.has_skin()&&composed.unresolved_materials.empty(),"Cross layers materials");
   bool inner=false,outer=false;
   for(auto const& sec:composed.mesh.sections){
    inner|=sec.name.rfind("UpperBody_shirt_",0)==0;
    outer|=sec.name.rfind("UpperBody_jacket_",0)==0;
    check(sec.name.rfind("UpperBody_skin_",0)!=0,"Hidden body leaked");
   }
   check(inner&&outer,"Cross layers incomplete");++cross;
  }
  check(cross==9,"Missing cross-layer bundle");
  size_t male=0;
  const std::string maleBase="characters/humanoid/variants/male_urban_01_coverage/models/male_urban_01_coverage.ydd";
  for(auto const& path:categories.at("187/UpperBody")){
   const uint64_t id=200+male;
   for(auto const& slot:{"Head","UpperBody","LowerBody","Footwear"}){
    auto model=std::string(slot)=="UpperBody"?path:categories.at("187/"+std::string(slot)).front();
    reg.equip(id,maleBase,*parse_appearance_slot(slot),{model,{}});
   }
   reg.unequip(id,AppearanceSlot::Hair);
   auto snap=reg.inspect(id);check(snap&&snap->parts[1].model.empty(),"Male bald slot");
   auto composed=compose_native_character_appearance(*snap,[&](auto const& p){return male==0?load_native_model_resource(store,p,true):cache.at(p);});
   check(composed.has_skin()&&composed.skeleton->joints.size()==187&&composed.unresolved_materials.empty(),"Male modular rig/materials");
   check(!composed.skeleton->secondary_palette_constraints.empty(),"Male deformation constraints lost");
   auto bad=*snap;bad.parts[1].model=categories.at("71/Hair").front();
   bool rejected=false;
   try{compose_native_character_appearance(bad,[&](auto const& p){return cache.at(p);});}
   catch(std::invalid_argument const&){rejected=true;}
   check(rejected,"Mixed skeleton accepted");++male;
  }
  check(male==2,"Missing male tops");
  size_t hair=0;
  for(auto const& path:categories.at("187/Hair")){
   auto id=300+hair;
   for(auto const& slot:{"Head","UpperBody","LowerBody","Footwear"})
    reg.equip(id,maleBase,*parse_appearance_slot(slot),{categories.at("187/"+std::string(slot)).front(),{}});
   reg.equip(id,maleBase,AppearanceSlot::Hair,{path,{}});
   auto composed=compose_native_character_appearance(*reg.inspect(id),[&](auto const& p){return cache.at(p);});
   check(composed.has_skin()&&composed.skeleton->joints.size()==187&&composed.unresolved_materials.empty(),"Male hair composition");
   size_t hair_sections=0;for(auto const& sec:composed.mesh.sections)hair_sections+=sec.name.rfind("Hair_",0)==0;
   check(hair_sections==2,"Male hair cards/cap missing");++hair;
  }
  check(hair==8,"Missing male hair variants");
  size_t head_compositions=0;
  check(categories.at("187/Head").size()==3,"Missing male head variants");
  for(auto const& head:categories.at("187/Head"))for(auto const& hairstyle:categories.at("187/Hair")){
   auto id=1000+head_compositions;
   reg.equip(id,maleBase,AppearanceSlot::Head,{head,{}});
   reg.equip(id,maleBase,AppearanceSlot::Hair,{hairstyle,{}});
   for(auto const& slot:{"UpperBody","LowerBody","Footwear"})
    reg.equip(id,maleBase,*parse_appearance_slot(slot),{categories.at("187/"+std::string(slot)).front(),{}});
   auto composed=compose_native_character_appearance(*reg.inspect(id),[&](auto const& p){return cache.at(p);});
   check(composed.has_skin()&&composed.skeleton->joints.size()==187&&composed.unresolved_materials.empty(),"Male head/hair composition");
   size_t head_sections=0,hair_sections=0;
   for(auto const& sec:composed.mesh.sections){head_sections+=sec.name.rfind("Head_",0)==0;hair_sections+=sec.name.rfind("Hair_",0)==0;}
   check(head_sections==2&&hair_sections==2,"Incomplete head/hair composition");++head_compositions;
  }
  check(head_compositions==24,"Male diversity composition count");
  std::cout<<"MALE_DIVERSITY_NATIVE_PASS compositions="<<head_compositions<<"\n";
  std::cout<<"MALE_HAIR_NATIVE_PASS compositions="<<hair<<"\n";

  size_t detailed_faces=0;
  for(auto const& path:categories.at("71/Head")){
   if(path.find("_detail.ydd")==std::string::npos)continue;
   auto id=1500+detailed_faces;
   for(auto const& slot:mandatory)
    reg.equip(id,base,*parse_appearance_slot(slot),{slot=="Head"?path:categories.at("71/"+slot).front(),{}});
   auto composed=compose_native_character_appearance(*reg.inspect(id),[&](auto const& p){return load_native_model_resource(store,p,true);});
   check(composed.has_skin()&&composed.skeleton->joints.size()==71&&composed.unresolved_materials.empty(),"Detailed face material or rig");
   for(auto const& name:{"Head_face_eyes_skinned","Head_face_eyelashes_skinned","Head_face_oral_skinned"}){
    bool found=false;
    for(auto const& sec:composed.mesh.sections)if(sec.name==name){found=true;check(sec.index_count>0,"Empty facial geometry");}
    check(found,"Missing original facial component");
   }
   ++detailed_faces;
  }
  check(detailed_faces==2,"Female detailed face inventory");
  std::cout<<"FEMALE_FACE_DETAIL_NATIVE_PASS compositions="<<detailed_faces<<"\n";
  size_t detailed_hair=0;
  for(auto const& path:categories.at("71/Hair")){
   if(path.find("/female_hair_")==std::string::npos)continue;
   for(auto const& head:categories.at("71/Head")){
    auto id=1700+detailed_hair;
    for(auto const& slot:mandatory)
     reg.equip(id,base,*parse_appearance_slot(slot),{slot=="Hair"?path:slot=="Head"?head:categories.at("71/"+slot).front(),{}});
    auto composed=compose_native_character_appearance(*reg.inspect(id),[&](auto const& p){return cache.at(p);});
    check(composed.has_skin()&&composed.skeleton->joints.size()==71&&composed.unresolved_materials.empty(),"Female hair composition");
    size_t hair_sections=0;
    for(auto const& sec:composed.mesh.sections)if(sec.name.rfind("Hair_",0)==0){
     ++hair_sections;check(sec.index_count>0,"Empty hair section");
    }
    check(hair_sections==(path.find("corpo_bun")!=std::string::npos?2u:1u),"Female hair sections");
    ++detailed_hair;
   }
  }
  check(detailed_hair==14,"Female detailed hair inventory");
  std::cout<<"FEMALE_HAIR_DETAIL_NATIVE_PASS compositions="<<detailed_hair<<"\n";
  size_t wetness_count=0;
  for(auto const& path:categories.at("71/WetnessQA")){
   const auto slug=path.find("young")!=std::string::npos?"young":"middle";
   auto original=std::string("characters/wardrobe/Head/female_head_")+slug+"_detail.ydd";
   auto const& src=cache.at(original);auto const& dst=cache.at(path);
   check(dst.mesh.sections.size()==src.mesh.sections.size()+1,"Wetness source sections");
   auto const& sec=dst.mesh.sections.back();
   check(sec.name=="face_wetness_skinned"&&sec.index_count==720,"Original wetness topology");
   auto id=1800+wetness_count;
   for(auto const& slot:mandatory)
    reg.equip(id,base,*parse_appearance_slot(slot),{slot=="Head"?path:categories.at("71/"+slot).front(),{}});
   auto composed=compose_native_character_appearance(*reg.inspect(id),[&](auto const& p){return cache.at(p);});
   check(composed.has_skin()&&composed.unresolved_materials.empty(),"Wetness composition");
   bool found=false;for(auto const& s:composed.mesh.sections)if(s.name=="Head_face_wetness_skinned")found=s.index_count==720;
   check(found,"Wetness section missing");++wetness_count;
  }
  check(wetness_count==2,"Wetness fixtures");
  std::cout<<"EYE_WETNESS_NATIVE_PASS compositions="<<wetness_count<<"\n";
  size_t fitted_count=0;
  for(auto const& path:categories.at("71/FittingQA")){
   auto id=400+fitted_count;
   for(auto const& slot:mandatory)
    reg.equip(id,base,*parse_appearance_slot(slot),{slot=="UpperBody"?path:categories.at("71/"+slot).front(),{}});
   auto composed=compose_native_character_appearance(*reg.inspect(id),[&](auto const& p){return cache.at(p);});
   check(composed.has_skin()&&composed.unresolved_materials.empty(),"Fitted model composition");++fitted_count;
  }
  check(fitted_count==5,"Fitted inventory");
  size_t masked_count=0,hidden=0;
  for(auto const& path:categories.at("71/CoverageQA")){
   auto original="characters/wardrobe/FittingQA/"+fs::path(path).filename().string().substr(9);
   auto const& a=cache.at(original);auto const& b=cache.at(path);
   check(a.mesh.vertices.size()==b.mesh.vertices.size()&&a.mesh.sections.size()==b.mesh.sections.size(),"Mask changed vertices");
   for(size_t j=0;j<a.mesh.vertices.size();++j){
    auto const& x=a.mesh.vertices[j];auto const& y=b.mesh.vertices[j];
    check(x.position.x==y.position.x&&x.position.y==y.position.y&&x.position.z==y.position.z&&x.normal.x==y.normal.x&&x.normal.y==y.normal.y&&x.normal.z==y.normal.z&&x.u==y.u&&x.v==y.v,"Mask modified vertex payload");
    check(a.vertex_skin[j].joints==b.vertex_skin[j].joints&&a.vertex_skin[j].weights==b.vertex_skin[j].weights,"Mask modified skin");
   }
   for(size_t j=0;j<a.mesh.sections.size();++j){
    auto const& x=a.mesh.sections[j];auto const& y=b.mesh.sections[j];
    check(x.name==y.name&&x.material_reference==y.material_reference&&x.index_count>=y.index_count,"Mask section mismatch");
    if(x.name.rfind("hands",0)!=0)check(x.index_count==y.index_count,"Garment triangle removed");
    size_t i=x.first_index;
    for(size_t k=y.first_index;k<y.first_index+y.index_count;k+=3){
     while(i<x.first_index+x.index_count&&(a.mesh.indices[i]!=b.mesh.indices[k]||a.mesh.indices[i+1]!=b.mesh.indices[k+1]||a.mesh.indices[i+2]!=b.mesh.indices[k+2]))i+=3;
     check(i<x.first_index+x.index_count,"Mask rewrote indices");i+=3;
    }
    hidden+=(x.index_count-y.index_count)/3;
   }
   auto id=500+masked_count;
   for(auto const& slot:mandatory)
    reg.equip(id,base,*parse_appearance_slot(slot),{slot=="UpperBody"?path:categories.at("71/"+slot).front(),{}});
   auto composed=compose_native_character_appearance(*reg.inspect(id),[&](auto const& p){return cache.at(p);});
   check(composed.has_skin()&&composed.unresolved_materials.empty(),"Masked native composition");++masked_count;
  }
  check(masked_count==1&&hidden==94,"Coverage fixture");
  size_t constrained_count=0;
  for(auto const& path:categories.at("71/ConstrainedQA")){
   auto id=600+constrained_count;
   for(auto const& slot:mandatory)
    reg.equip(id,base,*parse_appearance_slot(slot),{slot=="UpperBody"?path:categories.at("71/"+slot).front(),{}});
   auto composed=compose_native_character_appearance(*reg.inspect(id),[&](auto const& p){return cache.at(p);});
   check(composed.has_skin()&&composed.unresolved_materials.empty(),"Constrained garment native composition");
   ++constrained_count;
  }
  check(constrained_count==5,"Constrained fitting inventory");
  std::cout<<"WARDROBE_CONSTRAINED_NATIVE_PASS compositions="<<constrained_count<<"\n";
  std::cout<<"WARDROBE_FITTING_NATIVE_PASS fitted="<<fitted_count<<" masked="<<masked_count<<" hidden_triangles="<<hidden<<"\n";
  std::cout<<"WARDROBE_LAYER_NATIVE_PASS cross="<<cross<<" male="<<male<<" mixed_rig_rejected=2\n";
  std::cout<<"WARDROBE_NATIVE_PASS packages="<<cache.size()<<" sections="<<sections<<" vertices="<<vertices<<" compositions="<<(20+cross+male+hair+head_compositions+detailed_faces+detailed_hair+wetness_count+fitted_count+masked_count+constrained_count)<<"\n";
  return 0;
 }catch(std::exception const& e){std::cerr<<"WARDROBE_NATIVE_FAIL "<<e.what()<<"\n";return 1;}
}

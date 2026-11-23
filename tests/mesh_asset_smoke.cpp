// NorthStarCpp Wavefront OBJ / Scene V3 mesh smoke.
// Copyright (C) 2026 Kayla's Systems - Kayla Verner.
#include <northstarcpp/mesh_asset.hpp>
#include <northstarcpp/native_model.hpp>
#include <northstarcpp/assets.hpp>
#include <northstarcpp/material.hpp>
#include <northstarcpp/scene_pawn.hpp>
#include "../engine/northstarcpp/modules/editor/editor_tools.hpp"
#include "../engine/northstarcpp/modules/editor/editor_visual_prefab.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <sstream>
#include <cmath>
#include <functional>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
using namespace northstarcpp;
namespace {
void require(bool condition,const char* problem) {
    if(!condition) throw std::runtime_error(problem);
}
void reject(std::function<void()> f) {
    bool rejected=false;
    try { f(); } catch(std::exception const&) {rejected=true;}
    require(rejected,"Malformed OBJ was accepted");
}
int audit_scene_materials(std::filesystem::path const& path,
                          std::filesystem::path const& shared) {
    auto scene=load_scene(path);
    AssetStore assets;
    assets.mount_project_assets(std::filesystem::absolute(path).parent_path(),shared);
    auto const prefabs=editor::visual_prefab::links(scene);
    for(auto const& [id,reference]:prefabs) {
        auto const data=assets.read(reference);
        editor::visual_prefab::apply(scene,id,parse_scene_data(
            std::string(data.begin(),data.end())));
    }

    std::set<std::uint64_t> lights;
    std::map<std::uint64_t,std::string const*> overrides;
    for(auto const& component:scene.components) {
        if(component.type=="engine.render.light")
            lights.insert(component.entity_id);
        if(component.type==editor_tools::actor_material_component_type &&
           component.version==1 && component.entity_id && !component.payload.empty())
            overrides[component.entity_id]=&component.payload;
    }

    MaterialLoadSession material_session(assets);
    std::set<std::string> checked_materials;
    std::size_t failures=0;
    auto check_material=[&](std::string const& material,std::string const& owner) {
        if(material.empty()) {
            ++failures;
            std::cerr<<owner<<": missing material assignment\n";
            return;
        }
        if(!checked_materials.insert(material).second)return;
        try {
            (void)material_session.load(material);
        } catch(std::exception const& error) {
            ++failures;
            std::cerr<<owner<<": "<<material<<": "<<error.what()<<'\n';
        }
    };

    auto const local_pawn=scene_pawn::startup_pawn(scene).id;
    std::map<std::string,std::size_t> mesh_instances;
    std::size_t primitive_instances=0, pawn_proxies=0;
    for(auto const& object:scene.objects) {
        auto const id=object.node.id;
        auto const assignment=overrides.find(id);
        if(assignment!=overrides.end())
            check_material(*assignment->second,object.name);
        if(!object.node.asset.empty())
            ++mesh_instances[object.node.asset];
        else if(object.node.visible && !lights.count(id)) {
            if(local_pawn && id==local_pawn && scene_pawn::is_pawn(scene,id))
                ++pawn_proxies;
            else {
                ++primitive_instances;
                if(assignment==overrides.end())
                    check_material({},object.name);
            }
        }
    }

    std::size_t mesh_sections=0, placed_sections=0;
    for(auto const& [reference,instances]:mesh_instances) {
        try {
            auto const mesh=load_scene_mesh(assets,reference);
            require(!mesh.sections.empty(),"mesh has no drawable sections");
            mesh_sections+=mesh.sections.size();
            placed_sections+=instances*mesh.sections.size();
            for(auto const& section:mesh.sections)
                check_material(section.material_reference,reference);
        } catch(std::exception const& error) {
            ++failures;
            std::cerr<<reference<<": "<<error.what()<<'\n';
        }
    }
    std::cout<<"scene objects="<<scene.objects.size()
             <<" visual prefabs="<<prefabs.size()
             <<" light entities="<<lights.size()
             <<" visible meshless primitives="<<primitive_instances
             <<" local Pawn proxies="<<pawn_proxies
             <<" material overrides="<<overrides.size()
             <<" mesh references="<<mesh_instances.size()
             <<" sections="<<mesh_sections
             <<" placed sections="<<placed_sections
             <<" material references="<<checked_materials.size()
             <<" material errors="<<failures<<'\n';
    return failures?1:0;
}
std::string quad=R"OBJ(
# two triangles from a four-sided polygon
v -1 0 -1
v 1 0 -1
v 1 0 1
v -1 0 1
vt 0 0
vt 1 0
vt 1 1
vt 0 1
vn 0 1 0
f 1/1/1 2/2/1 3/3/1 4/4/1
)OBJ";
}
int main(int argc,char** argv) {
    try {
        if(argc==4 && std::string(argv[1])=="--scene-materials")
            return audit_scene_materials(std::filesystem::u8path(argv[2]),
                                         std::filesystem::u8path(argv[3]));
        auto mesh=parse_obj_mesh(quad);
        require(mesh.vertices.size()==6 && mesh.indices.size()==6,"Quad triangulation");
        require(std::abs(mesh.minimum.x+1.f)<0.0001f &&
                std::abs(mesh.maximum.z-1.f)<0.0001f,"Mesh bounds");
        require(mesh.vertices[0].normal.y==1.f &&
                mesh.vertices[4].v==1.f,"OBJ normal and UV decoding");
        auto negative=parse_obj_mesh(R"OBJ(
v 0 0 0
v 1 0 0
v 0 1 0
f -3 -2 -1
)OBJ");
        require(negative.indices.size()==3 && negative.vertices[1].position.x==1.f,
                "Negative vertex indices");
        reject([]{parse_obj_mesh("v 0 0 0\nv 1 0 0\nf 0 1 2\n");});
        reject([]{parse_obj_mesh("v 0 0 0\nv 1 0 0\nv 2 0 0\nf 1 2 3\n");});
        reject([]{parse_obj_mesh("v nan 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");});
        reject([]{parse_obj_mesh("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 4\n");});
        reject([]{parse_obj_mesh(std::string(8*1024*1024+1,'x'));});
        if(argc==4 && std::string(argv[1])=="--rustsea") {
            AssetStore assets;
            assets.mount_project_assets(argv[2],argv[3]);
            std::vector<std::string> models;
            for(auto const& entry:std::filesystem::directory_iterator(
                    std::filesystem::path(argv[2])/"assets/models/rustsea")) {
                if(entry.is_regular_file() && entry.path().extension()==".ydr")
                    models.push_back("models/rustsea/"+
                                     entry.path().filename().string());
            }
            std::sort(models.begin(),models.end());
            require(models.size()==45,"Rust Sea project missing native YDR assets");
            std::size_t total=0;
            try {
                auto verify_ymat=load_material_definition(assets,
                    "materials/rustsea.ymat@steel_corroded");
                std::cout<<"[rustsea] direct YMAT textures="
                         <<verify_ymat.textures[0].width<<std::endl;
            }catch(std::exception const& e) {
                std::cerr<<"[rustsea] direct YMAT decode FAILED: "<<e.what()<<std::endl;
                throw;
            }
            for(auto const& model:models) {
                auto native=load_native_model_resource(assets,model,false);
                std::cout<<"[rustsea] "<<model<<" sections="<<native.mesh.sections.size()
                         <<" loaded_materials="<<native.materials.size()<<std::endl;
                for(auto const& sec:native.mesh.sections)
                    std::cout<<"[rustsea] section YMAT="<<sec.material_reference<<std::endl;
                require(native.unresolved_materials.empty(),
                    "Rust Sea native model has unresolved YMAT slots");
                require(native.materials.size()==1,
                    "Rust Sea expected one PBR material per model");
                require(native.mesh.indices.size()>=6,
                    "Rust Sea model has missing triangles");
                auto const& material=native.materials.begin()->second;
                require(material.textures[0].width==512 &&
                        material.textures[0].height==512 &&
                        material.textures[0].rgba8.size()==512u*512u*4u,
                    "Rust Sea YTD albedo was not decoded");
                if(model.find("bastion_dust_puff.ydr")!=std::string::npos) {
                    require(material.blend_mode==2,
                        "Dust puff must have translucent native YMAT");
                    auto const& pixels=material.textures[0].rgba8;
                    require(pixels[3]==0 && pixels[(512*256+256)*4+3]>0,
                        "Dust YTD alpha channel was lost");
                }else{
                    require(material.textures[1].width==512 &&
                            material.textures[2].width==512,
                        "Rust Sea YTD normal/roughness map missing");
                }
                auto const& vertices=native.mesh.vertices;
                std::size_t nonzero=0;
                for(auto const& vertex:vertices) {
                    auto const xyz=vertex.position;
                    if(std::abs(xyz.x)+std::abs(xyz.y)+std::abs(xyz.z)>.0001f)
                        ++nonzero;
                    require(std::isfinite(xyz.x)&&std::isfinite(xyz.y)&&
                            std::isfinite(xyz.z),"Non-finite Rust Sea position");
                }
                require(nonzero*2>=vertices.size(),
                    "Rust Sea vertex stream is corrupted by auxiliary stride");
                total+=native.mesh.indices.size()/3;
            }
            std::cout<<"Rust Sea native NEF8 YDR/YMAT/YTD: PASS "
                     <<models.size()<<" assets, "<<total<<" tris with albedo/normal/roughness"
                     <<std::endl;
            return 0;
        }
        if(argc==4 && std::string(argv[1])=="--mt28") {
            AssetStore assets;
            assets.mount_project_assets(argv[2],argv[3]);
            static constexpr char body[]=
                "models/mahir_mt28/v_mahir_mt28_coach__ext01_body_01.ydr";
            std::cerr<<"MT28 basic mesh loading..."<<std::endl;
            auto const basic=load_scene_mesh(assets,body);
            std::cerr<<"MT28 basic geometry "<<basic.vertices.size()<<std::endl;
            auto const native=load_native_model_resource(assets,body,true);
            require(native.mesh.vertices.size()>600000,"MT28 body geometry missing");
            require(native.mesh.indices.size()>2000000,"MT28 body triangles missing");
            require(native.mesh.sections.size()>=30,"MT28 material groups missing");
            std::cout<<"MT28 native geometry PASS: "<<native.mesh.vertices.size()
                <<" vertices "<<native.mesh.indices.size()/3<<" triangles "
                <<native.mesh.sections.size()<<" material slots; unresolved "
                <<native.unresolved_materials.size()<<'\n';
            return 0;
        }
        if(argc==3) {
            std::ifstream input(argv[1],std::ios::binary);
            require(input.good(),"Missing actual OBJ lab asset");
            std::ostringstream data;
            data<<input.rdbuf();
            auto lab=parse_obj_mesh(data.str());
            require(lab.vertices.size()>=6 && lab.indices.size()%3==0,
                    "Actual mesh is not triangulated");
            auto scene=load_scene(argv[2]);
            require(scene.version==3,"Lab scene not V3");
            bool found=false;
            for(auto const& actor:scene.objects) {
                if(actor.node.asset=="assets/models/pedestal.obj") found=true;
            }
            require(found,"Lab scene lacks a mesh instance");
        }
        std::cout<<"OBJ mesh and Scene V3 integration PASS\n";
        return 0;
    } catch(std::exception const& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}

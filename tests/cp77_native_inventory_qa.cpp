// Read every generated CP77 wardrobe candidate using production native AssetManager.
#include <northstarcpp/assets.hpp>
#include <northstarcpp/native_model.hpp>
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <filesystem>
#include <iostream>
#include <cmath>
#include <stdexcept>
#include <unordered_set>
using namespace northstarcpp;
namespace fs=std::filesystem;
static void require(bool yes,char const* message){
    if(!yes)throw std::runtime_error(message);
}
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    try {
        auto const root=fs::path(argv[1]);
        boost::property_tree::ptree doc;
        boost::property_tree::read_json(
            (root/"characters/wardrobe/materials/mass_import_v2_qa/import.json").string(),doc);
        require(doc.get<std::string>("schema")=="northstar.wardrobe.mass_import_qa.v1","Unexpected QA schema");
        require(!doc.get<bool>("visualCombinationApproval"),"Unaccepted visual was promoted");
        AssetManager store;
        store.mount_directory("",root);
        std::unordered_set<std::string> ids;
        unsigned hair=0,garments=0,caps=0;
        for(auto const& member:doc.get_child("items")) {
            auto const& item=member.second;
            auto const id=item.get<std::string>("id");
            require(ids.insert(id).second,"Duplicate CP77 appearance ID");
            require(item.get<bool>("candidate")&&!item.get<bool>("nativeVisualAccepted"),"Visual gate failure");
            auto const category=item.get<std::string>("category");
            auto const rig=item.get<std::string>("rig");
            auto const source=item.get<std::string>("model");
            require(source.rfind("characters/wardrobe/"+category+"/",0)==0,"Invalid slot path");
            auto const model=load_native_model_resource(store,source);
            require(model.has_skin()&&model.unresolved_materials.empty(),"Missing rig/material");
            auto const expected=rig=="female_base"?71u:rig=="male_base_deformation_driven"?187u:0u;
            require(expected && model.skeleton->joints.size()==expected,"Incorrect source skeleton");
            require(model.mesh.sections.size()==item.get<unsigned>("sourceSubmeshCount"),"Source submesh loss");
            require(!model.vertex_skin.empty()&&model.vertex_skin.size()==model.mesh.vertices.size(),"Invalid skinned mesh");
            for(auto const& v:model.vertex_skin) {
                float sum=0.f;
                for(unsigned k=0;k<8;++k) {
                    require(v.joints[k]<expected && std::isfinite(v.weights[k]) && v.weights[k]>=0.f,
                        "Invalid source skin weights");
                    sum+=v.weights[k];
                }
                require(std::abs(sum-1.f)<.012f,"Normalized skin weights missing");
            }
            if(category=="Hair") {
                ++hair;
                if(item.get<bool>("originalCapMaterialRestored",false)) {
                    ++caps;
                    require(model.mesh.sections.size()==2u,"Restored cap missing");
                    auto const& part=model.mesh.sections.back();
                    require(part.name.rfind("cap_",0)==0,"Cap must be rigid");
                    require(part.material_reference.find("mass_hair_caps_qa/caps.ymat@")!=std::string::npos,
                        "Original cap source material not bound");
                }
            } else ++garments;
            std::cout<<"CP77_INVENTORY_ITEM_PASS "<<id<<" parts="<<model.mesh.sections.size()<<"\n";
        }
        require(ids.size()==26u && hair==9u && garments==17u && caps==3u,
            "Incorrect QA inventory cardinality");
        std::cout<<"CP77_NATIVE_INVENTORY_PASS 26 items 9 hair 17 garment 3 separate caps\n";
        return 0;
    } catch(std::exception const& e) {
        std::cerr<<"CP77_NATIVE_INVENTORY_FAIL "<<e.what()<<"\n";
        return 1;
    }
}

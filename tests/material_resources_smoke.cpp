// Native XML YMAT and VFS raster acceptance; legacy JSON material rejected.
// The build never modifies user's source projects or shared assets.
#include <northstarcpp/assets.hpp>
#include <northstarcpp/material.hpp>
#include <northstarcpp/material_ymat_authoring.hpp>
#include <northstarcpp/shared_assets.hpp>
#include <northstarcpp/native_model.hpp>
#include <array>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif
namespace fs=std::filesystem;
void require(bool ok,char const* message) {
    if(!ok)throw std::runtime_error(message);
}
int main(int argc,char** argv) {
    // Optional real-scene diagnostic. It verifies runtime VFS decoding of
    // source-backed multilayer stacks rather than only checking NETD indices.
    // Never modifies benchmark assets or overwrites generated YMAT.
    if(argc==4 && std::string(argv[1])=="--project-smoke") {
        try {
            northstarcpp::AssetStore source;
            source.mount_project_assets(fs::u8path(argv[2]),fs::u8path(argv[3]));
            auto materials=northstarcpp::shared_assets::load_materials(
                source,"materials/cp77_official.ymat");
            northstarcpp::MaterialLoadSession session(source);
            unsigned passed=0;
            for(auto const& material:materials) {
                if(material.layers.size()<2)continue;
                const auto ref="materials/cp77_official.ymat@"+material.name;
                auto compiled=session.load(ref);
                require(compiled.gpu_layers.params.size()==material.layers.size() &&
                        !compiled.gpu_layers.textures[0].rgba8.empty() &&
                        !compiled.textures[0].rgba8.empty(),
                        "Real CP77 source multilayer PBR decode failed");
                ++passed;
                std::cout<<"[PASS] "<<ref<<" layers="<<material.layers.size()
                         <<" base="<<compiled.gpu_layers.textures[0].width
                         <<"x"<<compiled.gpu_layers.textures[0].height<<"\n";
                if(passed==3)break;
            }
            require(passed==3,"Insufficient original source multilayer stacks");
            return 0;
        }catch(std::exception const& error) {
            std::cerr<<"[FAIL] Real CP77 runtime multilayer: "<<error.what()<<"\n";
            return 1;
        }
    }
    if(argc==4 && std::string(argv[1])=="--jackson-native-smoke") {
        try {
            northstarcpp::AssetStore assets;
            assets.mount_project_assets(fs::u8path(argv[2]),fs::u8path(argv[3]));
            auto const name="models/jackson_highres_qa/pat-jackson-downtown-market_jackson_x-2_z1_00.ydr";
            auto model=northstarcpp::load_native_model_resource(assets,name,false);
            std::size_t base=0;
            for(auto const& pair:model.materials)
                if(pair.second.textures[0].width>=256 &&
                   !pair.second.textures[0].rgba8.empty())++base;
            std::cout<<"JACKSON_NATIVE_RESOLVE models=1 parts="
                     <<model.mesh.sections.size()<<" loadedMaterials="
                     <<model.materials.size()<<" hdBase="<<base
                     <<" unresolved="<<model.unresolved_materials.size()<<"\n";
            if(!model.unresolved_materials.empty() || base==0)
                throw std::runtime_error("Native geometry material resolve failed");
            return 0;
        }catch(std::exception const& e) {
            std::cerr<<"JACKSON_NATIVE_RESOLVE_FAIL "<<e.what()<<"\n";
            return 1;
        }
    }
    // Jackson: exercise the exact VFS + binary YMAT/YTD -> MaterialDefinition
    // loader used by the renderer; static file/packer checks are insufficient.
    if(argc==4 && std::string(argv[1])=="--jackson-hd-smoke") {
        try {
            northstarcpp::AssetStore source;
            source.mount_project_assets(fs::u8path(argv[2]),fs::u8path(argv[3]));
            northstarcpp::MaterialLoadSession session(source);
            std::array<std::string,6> banks{{
                "pat-jackson-downtown-market",
                "pat-jackson-downtown-bar",
                "pat-jackson-downtown-playground",
                "pat-jackson-downtown-low",
                "pat-jackson-downtown-gardens-low",
                "part-level-pat-jackson-downtown-playground"}};
            std::size_t decoded=0,missing=0,processed=0;
            for(auto const& bank:banks) {
                auto const base="materials/jackson_highres/"+bank+".ymat";
                auto entries=northstarcpp::shared_assets::load_materials(source,base);
                for(auto const& material:entries) {
                    bool expected=false;
                    for(auto const& tex:material.textures)
                        if(tex.slot=="base_color")expected=true;
                    if(!expected){++missing;continue;}
                    auto const ref=base+"@"+material.name;
                    auto const result=session.load(ref);
                    if(result.textures[0].rgba8.empty() ||
                       result.textures[0].width<256 ||
                       result.textures[0].height<256)
                        throw std::runtime_error("Missing actual HD GPU pixels: "+ref);
                    ++decoded;
                    std::cout<<"JACKSON_MATERIAL_RUNTIME_PASS "<<ref
                             <<" "<<result.textures[0].width<<"x"
                             <<result.textures[0].height<<"\n";
                    if(decoded>=4)break;
                }
                ++processed;
                if(decoded>=4)break;
            }
            if(decoded<4)throw std::runtime_error("Insufficient HD materials decoded");
            std::cout<<"JACKSON_HIRES_VFS_PASS decoded="<<decoded
                     <<" missing="<<missing<<" banks="<<processed<<"\n";
            return 0;
        }catch(std::exception const& error) {
            std::cerr<<"JACKSON_HIRES_VFS_FAIL "<<error.what()<<"\n";
            return 1;
        }
    }
    if(argc!=2)return 2;
    auto const shared=fs::u8path(argv[1]);
    auto const directory=fs::temp_directory_path()/
        ("northstar-material-loader-"+std::to_string(
#ifdef _WIN32
          GetCurrentProcessId()
#else
          42
#endif
        ));
    struct Cleanup {
        fs::path path;
        ~Cleanup(){std::error_code ec;fs::remove_all(path,ec);}
    } cleanup{directory};
    try {
        fs::create_directories(directory/"assets"/"Materials");
        fs::create_directories(directory/"assets"/"Textures");
        // Exact 2x2 24bpp BMP, row pitch 8; WIC converts it into RGBA8.
        std::array<unsigned char,70> bmp{};
        bmp[0]='B';bmp[1]='M';bmp[2]=70;
        bmp[10]=54;bmp[14]=40;bmp[18]=2;bmp[22]=2;
        bmp[26]=1;bmp[28]=24;bmp[34]=16;
        // bottom row BGR: red, green
        bmp[54]=0;bmp[55]=0;bmp[56]=255;
        bmp[57]=0;bmp[58]=255;bmp[59]=0;
        // top row: blue, white
        bmp[62]=255;bmp[63]=0;bmp[64]=0;
        bmp[65]=255;bmp[66]=255;bmp[67]=255;
        {
            std::ofstream out(directory/"assets"/"Textures"/"palette.bmp",
                              std::ios::binary);
            out.write(reinterpret_cast<char const*>(bmp.data()),bmp.size());
        }
        auto const encoded=northstarcpp::shared_assets::encode_editor_ymat(
            R"({"schema":1,"name":"Test","shader":"standard_lit",
                "base_color":"#804020","metallic":0.2,"roughness":0.75,
                "base_color_texture":"","normal_texture":"",
                "roughness_texture":"","metallic_texture":"",
                "emissive_texture":""})");
        {
            std::ofstream out(directory/"assets"/"Materials"/"test.ymat",
                              std::ios::binary);
            out.write(reinterpret_cast<char const*>(encoded.data()),encoded.size());
        }
        northstarcpp::AssetStore assets;
        assets.mount_project_assets(directory,shared);
        if(std::getenv("NORTHSTARCPP_SHARED_REDIRECT_ONLY")) {
            for(auto const& ref:std::array<std::pair<char const*,char const*>,3>{{
                {"materials/weapon_pistol.ymat","materials/weapon/pistol.ymat"},
                {"materials/weapon_rifle_mini14.ymat","materials/weapon/rifle_mini14.ymat"},
                {"materials/weapon_shell.ymat","materials/weapon/shell.ymat"}
            }}) {
                auto const old=assets.read(ref.first);
                auto const current=assets.read(ref.second);
                require(old==current && !old.empty(),"Legacy material redirect mismatched");
                require(assets.size(ref.first)==current.size(),
                        "Legacy material size mismatch");
                if(assets.native_range_reads())
                    require(assets.read_range(ref.first,0,4)==
                            assets.read_range(ref.second,0,4),
                            "Legacy material native range-read mismatch");
            }
            std::cout<<"Built-in weapon material legacy VFS redirects: PASS\n";
            return 0;
        }
        auto loaded=northstarcpp::load_material_definition(
            assets,"Materials/test.ymat");
        // BMP/JPEG/PNG decoding remains available as a separate image
        // service, not as a JSON material texture binding.
        auto raster=northstarcpp::load_native_texture_image(
            assets,"Textures/palette.bmp");
        require(raster.width==2 && raster.height==2 && raster.rgba8.size()==16,
                "WIC raster VFS decode failed");
        require(std::abs(loaded.roughness-.75f)<.00001f &&
                std::abs(loaded.metallic-.2f)<.00001f,"Native XML material factors incorrect");
        require(loaded.base_color[0]>.18f && loaded.base_color[0]<.24f,
                "Native XML YMAT color conversion incorrect");
        std::cout<<"XML YMAT + WIC raster VFS: PASS\n";
        // Full native YMAT ordered stack -> runtime PBR maps ->
        // inherited Material Instance layer overrides/masks.
        // No guessed filename mappings or renderer-specific material parser.
        const std::string layered_xml=R"(<?xml version="1.0" encoding="utf-8"?>
<YmatMaterialLibrary version="2" schema="northstarcpp.ymat.material_library.v2">
  <Material name="stack" shader="pbr.default">
    <Surface blend="opaque" two_sided="false" alpha_cutoff="0"/>
    <Layers>
      <Layer id="base" base_color="1,0,0,1" roughness="0.2" metallic="0.1"/>
      <Layer id="coat" base_color="0,0,1,1" opacity="0.5"
             roughness="0.8" metallic="0.9" blend="mix" mask_channel="r"/>
    </Layers>
  </Material>
</YmatMaterialLibrary>)";
        auto const layered_bytes=northstarcpp::shared_assets::encode_xml_ymat(
            layered_xml,1);
        {
            std::ofstream output(directory/"assets"/"Materials"/"layers.ymat",
                                std::ios::binary);
            output.write(reinterpret_cast<char const*>(layered_bytes.data()),
                         static_cast<std::streamsize>(layered_bytes.size()));
        }
        auto const layered_list=northstarcpp::shared_assets::load_materials_from_bytes(
            layered_bytes,"Materials/layers.ymat");
        require(layered_list.size()==1 && layered_list[0].layers.size()==2 &&
                layered_list[0].layers[1].id=="coat" &&
                layered_list[0].layers[1].mask_channel=="r",
                "XML YMAT multilayer stack did not survive native decoding");
        auto const layered=northstarcpp::load_material_definition(
            assets,"Materials/layers.ymat@stack");
        require(layered.layers.size()==2 && layered.textures[0].width==1 &&
                layered.textures[2].rgba8.size()==4 &&
                layered.textures[3].rgba8.size()==4,
                "Native multilayer PBR compilation failed");
        require(layered.gpu_layers.params.size()==2 &&
                layered.gpu_layers.textures[0].slices==2 &&
                layered.gpu_layers.textures[5].slices==2 &&
                layered.gpu_layers.params[1].factors[2]==0.5f,
                "Native GPU multilayer stack was flattened or lost");
        require(layered.textures[0].rgba8[0]>170 &&
                layered.textures[0].rgba8[2]>170 &&
                layered.textures[2].rgba8[0]>115 &&
                layered.textures[3].rgba8[0]>115,
                "Linear-light masked multilayer blend was not evaluated");
        {
            const std::string instance=R"({
              "schema":1,"parent":"Materials/layers.ymat@stack",
              "overrides":{"layers":[{"id":"coat","opacity":1,
                "mask_texture":"Textures/palette.bmp","mask_channel":"r"}]}
            })";
            std::ofstream out(directory/"assets"/"Materials"/
                              "masked.material-instance.json",std::ios::binary);
            out<<instance;
        }
        auto const masked=northstarcpp::load_material_definition(
            assets,"Materials/masked.material-instance.json");
        require(masked.layers.size()==2 &&
                masked.textures[0].width==2 &&
                masked.textures[0].height==2,
                "Material Instance failed to inherit and recompile masked layers");
        unsigned min_blue=255,max_blue=0;
        for(std::size_t i=2;i<masked.textures[0].rgba8.size();i+=4) {
            min_blue=std::min(min_blue,unsigned(masked.textures[0].rgba8[i]));
            max_blue=std::max(max_blue,unsigned(masked.textures[0].rgba8[i]));
        }
        require(min_blue<100 && max_blue>170,
                "Layer mask channel was ignored during instance rendering");
        {
            const std::string instance=R"({
              "schema":1,"parent":"Materials/layers.ymat@stack",
              "overrides":{"layers":[{"id":"coat","remove":true}]}
            })";
            std::ofstream out(directory/"assets"/"Materials"/
                              "removed.material-instance.json",std::ios::binary);
            out<<instance;
        }
        // End-to-end RED4-exported masklist -> WIC image -> YMAT/MI -> PBR.
        auto black_bmp=bmp;
        std::fill(black_bmp.begin()+54,black_bmp.end(),0);
        {
            std::ofstream out(directory/"assets"/"Textures"/"black.bmp",
                              std::ios::binary);
            out.write(reinterpret_cast<char const*>(black_bmp.data()),
                      static_cast<std::streamsize>(black_bmp.size()));
        }
        {
            std::ofstream out(directory/"assets"/"Textures"/"surfaces.masklist");
            out<<"palette.bmp\nblack.bmp\n";
        }
        auto instance_with_mask=[&](char const* file,int index) {
            std::ofstream out(directory/"assets"/"Materials"/file);
            out<<R"({"schema":1,"parent":"Materials/layers.ymat@stack",)";
            out<<R"("overrides":{"layers":[{"id":"coat","opacity":1,)";
            out<<R"("mask_channel":"r","mask_texture":"Textures/surfaces.masklist@)";
            out<<index<<R"("}]}})";
        };
        instance_with_mask("masklist_0.material-instance.json",0);
        instance_with_mask("masklist_1.material-instance.json",1);
        northstarcpp::MaterialLoadSession session(assets);
        auto const mask0=session.load("Materials/masklist_0.material-instance.json");
        auto const mask1=session.load("Materials/masklist_1.material-instance.json");
        require(mask0.textures[0].width==2 && mask1.textures[0].width==2 &&
                mask0.textures[0].rgba8!=mask1.textures[0].rgba8,
                "RED4 .masklist@N did not select distinct PBR masks");
        for(std::size_t i=0;i<mask1.textures[0].rgba8.size();i+=4)
            require(mask1.textures[0].rgba8[i]>245 &&
                    mask1.textures[0].rgba8[i+2]<10,
                    "Black MLMask must expose base layer without overlay");

        std::string masked_xml=layered_xml;
        auto const where=masked_xml.find("mask_channel=\"r\"");
        require(where!=std::string::npos,"Layered YMAT test anchor missing");
        masked_xml.replace(where,std::string("mask_channel=\"r\"").size(),
            "mask_channel=\"g\" mask=\"Textures/surfaces.masklist@0\"");
        auto native_masked=northstarcpp::shared_assets::encode_xml_ymat(
            masked_xml,1);
        {
            std::ofstream out(directory/"assets"/"Materials"/"masklist.ymat",
                              std::ios::binary);
            out.write(reinterpret_cast<char const*>(native_masked.data()),
                      static_cast<std::streamsize>(native_masked.size()));
        }
        auto const native_selected=session.load("Materials/masklist.ymat@stack");
        require(native_selected.textures[0].width==2 &&
                native_selected.layers[1].mask_channel=="g",
                "Native YMAT RED4 masklist/channel import failed");
        // Inventory must detect multilayer mask dependencies and continue
        // after an unrelated malformed model, reporting every useful issue.
        std::string missing_xml=layered_xml;
        auto const missing_anchor=missing_xml.find("mask_channel=\"r\"");
        require(missing_anchor!=std::string::npos,"Missing layer fixture anchor");
        missing_xml.replace(missing_anchor,std::string("mask_channel=\"r\"").size(),
            "mask_channel=\"r\" mask=\"Textures/absent.ytd@mask\"");
        auto const missing_bytes=northstarcpp::shared_assets::encode_xml_ymat(
            missing_xml,1);
        {
            std::ofstream out(directory/"assets"/"Materials"/"missing_mask.ymat",
                              std::ios::binary);
            out.write(reinterpret_cast<char const*>(missing_bytes.data()),
                      static_cast<std::streamsize>(missing_bytes.size()));
        }
        fs::create_directories(directory/"assets"/"Models");
        {
            std::ofstream out(directory/"assets"/"Models"/"invalid.ydr",
                              std::ios::binary);
            out<<"not a NEF8 native drawable";
        }
        auto const inventory=northstarcpp::shared_assets::inspect_directory(
            directory/"assets");
        require(std::any_of(inventory.missing_references.begin(),
                inventory.missing_references.end(),
                [](std::string const& ref) {
                    return ref.find("Materials/missing_mask.ymat@stack")!=
                              std::string::npos &&
                           ref.find("layer=coat mask")!=std::string::npos &&
                           ref.find("Textures/absent.ytd@mask")!=
                              std::string::npos;
                }),"Missing multilayer mask reference was not diagnosed");
        require(std::any_of(inventory.invalid_assets.begin(),
                inventory.invalid_assets.end(),
                [](std::string const& issue) {
                    return issue.find("Models/invalid.ydr")!=std::string::npos;
                }),"Malformed model prevented complete asset inventory");
        std::cout<<"Multilayer inventory and invalid asset aggregation: PASS\n";
        // Isolated CTest gate does not require the optional full character packs.
        if(std::getenv("NORTHSTARCPP_MATERIAL_INVENTORY_ONLY"))return 0;
        bool rejected_mask_index=false;
        instance_with_mask("masklist_bad.material-instance.json",5);
        try {
            (void)session.load("Materials/masklist_bad.material-instance.json");
        }catch(std::out_of_range const&) {rejected_mask_index=true;}
        require(rejected_mask_index,"Out-of-range MLMask index was accepted");
        std::cout<<"RED4 .masklist indexed masks / YMAT / MI / WIC: PASS\n";
        auto const removed=northstarcpp::load_material_definition(
            assets,"Materials/removed.material-instance.json");
        require(removed.layers.size()==1 && removed.textures[0].rgba8[0]>245 &&
                removed.textures[0].rgba8[2]<10,
                "Layer removal did not restore underlying authored material");
        std::cout<<"Native YMAT layers / mask channel / PBR maps / inherited instances: PASS\n";
        // Native engine material reads original YMAT via sharedAssets; do
        // not rewrite the source to a JSON proxy.
        auto original=northstarcpp::load_material_definition(
            assets,"materials/skydome.ymat");
        require(original.base_color[0]>=0 && original.base_color[0]<=1,
                "Original YMAT base color invalid");
        std::cout<<"Original YMAT + YTD native material: PASS\n";
        // Character and weapon YMAT must use canonical XML NEF8 kind4.
        auto const abby=northstarcpp::shared_assets::load_materials(
            assets,"characters/abby/materials/abby.ymat");
        require(abby.size()==35 && abby.front().name=="m00" &&
                abby.front().shader=="pbr.default" &&
                !abby.front().textures.empty(),
                "Character XML YMAT failed native material parsing");
        auto const pistol=northstarcpp::shared_assets::load_materials(
            assets,"materials/weapon/pistol.ymat");
        require(pistol.size()==4 && pistol.front().name=="m00" &&
                pistol.front().textures.front().slot=="base_color",
                "Weapon XML YMAT failed native material parsing");
        auto const pistol_entry=assets.load_material(
            "materials/weapon/pistol.ymat@m01");
        require(pistol_entry.name=="m01" && pistol_entry.shader=="pbr.default",
                "Weapon XML YMAT @entry selection failed");
        auto const entries=northstarcpp::shared_assets::list_dictionary_entries(
            assets,"characters/abby/materials/abby.ymat");
        require(entries.size()==abby.size() && entries.front().name=="m00",
                "Character JSON YMAT cannot be enumerated by Content Browser");
        auto source=assets.read("materials/weapon/pistol.ymat");
        auto const imported=northstarcpp::shared_assets::load_materials_from_bytes(
            source,"materials/weapon/pistol.ymat");
        require(imported.size()==4 && imported[1].name=="m01",
                "Source-bytes weapon YMAT preview cannot decode kind 30");
        require(pistol[1].parameters.size()>=2 &&
                pistol[1].blend=="opaque" && !pistol[1].two_sided,
                "Weapon JSON YMAT PBR parameters were lost");
        // Refs are retained verbatim. Unavailable imported texture
        // dictionaries must not become invented or silently rewritten.
        require(pistol.front().textures.front().reference==
                "textures/weapon/pistol.ytd@m00_base",
                "JSON YMAT imported texture reference was rewritten");
        std::cout<<"Character + weapon NEF8 kind 30 YMAT: PASS\n";

        // Both pistol and rifle case prefabs reference the same native YDD.
        // Its source material URI MUST be the supported YMAT entry, not an
        // obsolete .nemat or a non-mounted "shared/materials" prefix.
        auto const casings=northstarcpp::shared_assets::load_drawables(
            assets,"models/weapon/pistol/pistol_shell.ydd");
        require(casings.size()==1 && !casings.front().meshes.empty(),
                "Physical shell YDD has no render sections");
        constexpr char brass_ref[]="materials/weapon/shell.ymat@brass";
        for(auto const& mesh:casings.front().meshes) {
            require(mesh.material==brass_ref,
                    "Pistol/rifle shell embedded material reference is not canonical YMAT");
        }
        auto const brass=assets.load_material(brass_ref);
        require(brass.name=="brass" && brass.shader=="pbr.default",
                "Missing original native YMAT brass entry");
        auto const brass_gpu=northstarcpp::load_material_definition(
            assets,brass_ref);
        require(brass_gpu.textures[0].width>0 &&
                brass_gpu.textures[0].height>0 &&
                brass_gpu.textures[0].rgba8.size()==
                    std::size_t(brass_gpu.textures[0].width)*
                    brass_gpu.textures[0].height*4,
                "Physical brass shells do not have a valid YTD albedo");
        require(brass_gpu.metallic>.8f && brass_gpu.roughness>.2f &&
                brass_gpu.roughness<.5f,
                "Brass material PBR metallic/roughness values were lost");
        std::cout<<"Pistol/rifle shell native YDD -> YMAT@brass -> YTD: PASS\n";

        // This QA is opportunistic: full-resolution Naughty Dog source
        // textures are private, ignored by Git and absent from clean CI.
        // If installed locally, exercise exactly the production VFS/BCn
        // material path, including the new masked base-alpha adapter.
        bool has_private_ellie=false;
        try {
            has_private_ellie=
                assets.size("characters/ellie/textures/ellie.ytd")>
                    64ull*1024*1024;
        }catch(std::exception const&) {}
        if(has_private_ellie) {
            northstarcpp::MaterialLoadSession ellie_session(assets);
            auto const head=ellie_session.load(
                "characters/ellie/materials/ellie.ymat@"
                "mat_6a62136608a09d90_ellie-head");
            require(head.blend_mode==1 &&
                    head.textures[0].width>=256 &&
                    head.textures[0].height>=256 &&
                    head.textures[0].rgba8.size()==
                        std::size_t(head.textures[0].width)*
                        head.textures[0].height*4u,
                "Original Ellie hair material has no full-res color or masked alpha");
            auto const eyes=ellie_session.load(
                "characters/ellie/materials/ellie.ymat@"
                "mat_06bc3e1c7790b27c_ellie-head");
            require(!eyes.textures[0].rgba8.empty() &&
                    eyes.textures[0].width>=64 &&
                    eyes.roughness<0.2f,
                "Original Ellie eye material has no sclera and glassy PBR fallback");
            std::cout<<"Private Ellie fullres/alpha/eyes VFS runtime: PASS\n";
            auto debug_mean=[](northstarcpp::MaterialImage const& tex) {
                if(tex.rgba8.empty())return 0.;
                std::uint64_t sum=0;
                for(std::size_t i=0;i<tex.rgba8.size();i+=4)
                    sum+=std::uint64_t(tex.rgba8[i])+
                         tex.rgba8[i+1]+tex.rgba8[i+2];
                return double(sum)/(tex.rgba8.size()/4)/3.;
            };
            auto const face=ellie_session.load(
                "characters/ellie/materials/ellie.ymat@"
                "mat_34b53614ceaace8d_ellie-head");
            std::cout<<"Ellie source BCn albedo averages [0..255]: "
                     <<"head="<<debug_mean(face.textures[0])
                     <<" eyes="<<debug_mean(eyes.textures[0])
                     <<" hair="<<debug_mean(head.textures[0])
                     <<static_cast<char>(10);

            // Regression: the canonical outfit must resolve every actual
            // original YMAT slot through ONE shared YTD cache. A previous
            // 15-part partial import left the hair/jacket/gear out entirely.
            auto const ellie=northstarcpp::shared_assets::load_drawables(
                assets,"characters/ellie/models/ellie.ydd");
            require(ellie.size()==1 && ellie.front().meshes.size()==38,
                    "Ellie canonical YDD is incomplete");
            std::size_t with_albedo=0,with_mask=0;
            std::size_t triangles=0;
            northstarcpp::MaterialLoadSession all_ellie_materials(assets);
            for(auto const& part:ellie.front().meshes) {
                require(!part.material.empty() &&
                    part.material.find("characters/ellie/materials/ellie.ymat@")==0,
                    "Ellie part did not receive original YMAT binding");
                auto const value=all_ellie_materials.load(part.material);
                triangles+=part.indices.size()/3;
                if(!value.textures[0].rgba8.empty()) {
                    ++with_albedo;
                    require(value.textures[0].width>0 &&
                        value.textures[0].rgba8.size()==
                        std::size_t(value.textures[0].width)*
                        value.textures[0].height*4,
                        "Ellie linked texture is malformed");
                }
                if(value.blend_mode==1)++with_mask;
            }
            require(with_albedo>=31 && triangles==147367,
                "Ellie canonical outfit is missing original textured materials");
            std::cout<<"Ellie complete outfit/material links: "
                     <<ellie.front().meshes.size()<<" meshes, "
                     <<triangles<<" triangles, "
                     <<with_albedo<<" textured, "<<with_mask
                     <<" masked: PASS\n";

        }
        // Private Isaac game assets are ignored by Git. Exercise the *real*
        // materials, fullres YTD decoder and source drawable bindings only
        // when the original local source content is present.
        bool has_private_isaac=false;
        try {
            has_private_isaac=assets.size("characters/isaac/textures/isaac.ytd")>
                10ull*1024*1024;
        }catch(std::exception const&) {}
        if(has_private_isaac) {
            auto const source=northstarcpp::shared_assets::load_drawables(
                assets,"characters/isaac/models/isaac.ydd");
            require(source.size()==1 && source.front().meshes.size()==22,
                    "Native Isaac body/head drawable missing original mesh parts");
            northstarcpp::MaterialLoadSession isaac_session(assets);
            std::size_t textured=0,masked=0,triangles=0;
            for(auto const& part:source.front().meshes) {
                require(part.material.find("characters/isaac/materials/isaac.ymat@")==0,
                        "Isaac mesh lost its native material binding");
                auto const material=isaac_session.load(part.material);
                triangles+=part.indices.size()/3;
                if(!material.textures[0].rgba8.empty()) {
                    ++textured;
                    auto const& tex=material.textures[0];
                    require(tex.width>0 && tex.height>0 &&
                            tex.rgba8.size()==std::size_t(tex.width)*tex.height*4,
                            "Isaac fullres albedo is malformed");
                }
                if(material.blend_mode==1)++masked;
            }
            auto const eye=isaac_session.load(
                "characters/isaac/materials/isaac.ymat@"
                "mat_7d3a58427bb3dbb5_isaac-head_00083870");
            require(!eye.textures[0].rgba8.empty() &&
                    eye.textures[0].width>=256 &&
                    eye.roughness<0.2f,
                    "Isaac eyes have no original sclera/iris PBR fallback");
            require(textured>=16 && masked>=5 && triangles==110029,
                    "Isaac original fullres materials were not applied to all meshes");
            std::cout<<"Isaac fullres material/skinning-preview VFS: "
                     <<source.front().meshes.size()<<" meshes, "
                     <<textured<<" textured, "<<masked<<" masked, "
                     <<triangles<<" triangles: PASS"<<static_cast<char>(10);
        }
        // Private source-asset acceptance test: never commit extracted
        // Cyberpunk resources. The env guard keeps clean CI independent of
        // game ownership and still exercises actual 2-20 layer RED4 imports.
        if(auto const* path=std::getenv("NORTHSTARCPP_CP77_PRIVATE_ASSET_ROOT");
           path&&*path) {
            northstarcpp::AssetStore source_store;
            source_store.mount_project_assets(fs::u8path(path),shared);
            auto const entries=northstarcpp::shared_assets::load_materials(
                source_store,"materials/cp77_official.ymat");
            auto found=std::find_if(entries.begin(),entries.end(),
                [](auto const& m) {
                    return m.layers.size()>=2u && m.layers.size()<=4u;
                });
            require(found!=entries.end(),
                "Original multilayer source project has no native YMAT stack");
            auto const count=found->layers.size();
            const auto started=std::chrono::steady_clock::now();
            northstarcpp::MaterialLoadSession session(source_store);
            auto native=session.load("materials/cp77_official.ymat@"+found->name);
            auto const elapsed_ms=std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-started).count();
            require(native.layers.size()==count &&
                    native.textures[0].width>0 &&
                    native.textures[0].height>0 &&
                    native.textures[1].width>0 &&
                    native.textures[0].rgba8.size()==
                      std::size_t(native.textures[0].width)*
                        native.textures[0].height*4u,
                "Original RED4 source YMAT -> mask + layers -> composite failed");
            require(!native.layers.front().mask_reference.empty(),
                "Source layer mask provenance was lost");
            require(native.layers.front().textures[0].rgba8.empty(),
                "Source layer temporary pixels were retained after composition");
            std::cout<<"Original Cyberpunk source "+count
                <<"-layer masked material load: PASS, "
                <<native.textures[0].width<<"x"<<native.textures[0].height
                <<", "<<elapsed_ms<<" ms"<<static_cast<char>(10);
        }
        bool rejected=false;
        try {
            (void)northstarcpp::load_material_definition(assets,
                "../Materials/test.ymat");
        }catch(std::exception const&){rejected=true;}
        require(rejected,"VFS material path traversal accepted");
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"Material loader regression: "<<e.what()<<"\n";
        return 1;
    }
}

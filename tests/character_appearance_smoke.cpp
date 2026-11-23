// Engine-level modular appearance integration regression: no game assets used.
#include "../engine/northstarcpp/modules/viewport/viewport_appearance.hpp"
#include <northstarcpp/assets.hpp>
#include <northstarcpp/character_secondary_motion.hpp>
#include <iostream>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <stdexcept>
#include <string>
#include <unordered_map>
using namespace northstarcpp;

static NativeModelResource fixture(std::string const& path) {
    NativeModelResource model;
    model.skeleton_reference="characters/tests/female_base.ymt";
    Skeleton rig;
    rig.joints.push_back({"Hips",-1,{}});
    model.skeleton=std::move(rig);
    model.mesh_to_skeleton.identity();
    const std::string names[]={
        "head_skinned","hair_skinned","outfit_skinned",
        "legwear_skinned","footwear_skinned","accessory_bag"
    };
    for(auto const& name:names) {
        auto base=static_cast<std::uint32_t>(model.mesh.vertices.size());
        const auto ix=model.mesh.indices.size();
        for(int i=0;i<3;++i) {
            MeshVertex v;
            v.position={float(i),float(base),float(path.size())};
            model.mesh.vertices.push_back(v);
            SkinWeights w{};w.joints[0]=0;w.weights[0]=1;
            model.vertex_skin.push_back(w);
            model.mesh.indices.push_back(base+static_cast<unsigned>(i));
        }
        model.mesh.sections.push_back({
            name,"characters/tests/materials/test.ymat@"+name,ix,3,true
        });
    }
    model.mesh.minimum={0,0,0};
    model.mesh.maximum={3,20,60};
    return model;
}
static void verify_viewport_appearance(std::string const& base, std::string const& coat) {
    CharacterAppearanceRegistry registry;
    viewport_detail::ViewportAppearance appearance;
    Scene scene;
    auto warnings = 0;
    auto warn = [&](std::uint64_t, std::exception const&) { ++warnings; };

    auto const runtime_path = registry.equip(101, base, AppearanceSlot::Hair, {coat, ""});
    CharacterAppearanceRegistry defaults;
    auto const authored_path = defaults.equip(101, base, AppearanceSlot::UpperBody, {coat, ""});
    auto const payload = defaults.serialize(101);
    scene.components.push_back({101, std::string(character_appearance_component_type), 1, payload});
    appearance.reconcile(scene, registry, warn);
    auto const runtime_snapshot = registry.active_paths_snapshot();
    assert(runtime_snapshot->at(101)==runtime_path);
    appearance.reconcile(scene, registry, warn);
    assert(registry.active_paths_snapshot()==runtime_snapshot);

    // An edited component supersedes the earlier default; removing it erases the binding.
    scene.components.front().payload.clear();
    appearance.reconcile(scene, registry, warn);
    assert(registry.active_paths_snapshot()->empty());
    scene.components.front().payload = payload;
    appearance.reconcile(scene, registry, warn);
    auto const authored_snapshot = registry.active_paths_snapshot();
    assert(authored_snapshot->at(101)==authored_path);
    scene.components.front().payload = "malformed";
    appearance.reconcile(scene, registry, warn);
    appearance.reconcile(scene, registry, warn);
    assert(warnings==1 && registry.active_paths_snapshot()==authored_snapshot);
    scene.components.clear();
    appearance.reconcile(scene, registry, warn);
    assert(registry.active_paths_snapshot()->empty());
    assert(authored_snapshot->at(101)==authored_path);
    assert(runtime_snapshot->at(101)==runtime_path);
}

int main(int argc,char** argv) {
    CharacterAppearanceRegistry registry;
    const std::string base="characters/tests/base.ydd";
    const std::string coat="characters/tests/coat.ydd";
    verify_viewport_appearance(base, coat);
    auto const empty_paths = registry.active_paths_snapshot();
    assert(empty_paths->empty());
    const auto upper=parse_appearance_slot("UpperBody");
    assert(upper && !parse_appearance_slot("Unknown"));
    assert(!registry.inspect(101));
    const auto first=registry.equip(101,base,*upper,{coat,""});
    const auto equipped_paths = registry.active_paths_snapshot();
    assert(equipped_paths->at(101)==first && empty_paths->empty());
    assert(registry.equip(101,base,*upper,{coat,""})==first);
    assert(registry.active_paths_snapshot()==equipped_paths);
    const auto after=registry.inspect(101);
    assert(after && after->virtual_path==first);
    assert(after->parts[0].model==base);
    assert(after->parts[2].model==coat);
    assert(after->parts[4].model==base);
    assert(!registry.inspect(102));
    std::unordered_map<std::string,unsigned> loaded;
    auto composer=[&](std::string const& path) {
        ++loaded[path];return fixture(path);
    };
    auto combined=compose_native_character_appearance(*after,composer);
    assert(combined.has_skin());
    assert(combined.mesh.sections.size()==5);
    assert(combined.mesh.vertices.size()==15);
    assert(combined.mesh.indices.size()==15);
    assert(loaded.size()==2 && loaded[base]==1 && loaded[coat]==1);
    assert(combined.mesh.sections[2].name=="UpperBody_outfit_skinned");
    // Editing a slot does not alter scene identity, other actors or a queued
    // old snapshot. Existing animation is intentionally not part of state.
    const auto old=registry.snapshot(first);
    const auto second=registry.equip(101,base,AppearanceSlot::Hair,{coat,"hair_skinned"});
    assert(second!=first);
    assert(registry.active_paths_snapshot()->at(101)==second);
    assert(equipped_paths->at(101)==first);
    assert(old && old->parts[1].model==base);
    assert(registry.inspect(101)->parts[1].model==coat);
    assert(registry.snapshot(first).has_value());
    // Durable scene/savegame persistence. No generated virtual path in data.
    auto payload=registry.serialize(101);
    assert(payload.find("NorthStarAppearance 1")==0);
    assert(payload.find("characters/_appearance/")==std::string::npos);
    CharacterAppearanceRegistry restored;
    assert(!restored.restore(908,payload).empty());
    assert(restored.inspect(908));
    assert(restored.inspect(908)->parts==registry.inspect(101)->parts);
    assert(restored.serialize(908)==payload);
    bool bad=false;
    try {restored.restore(909,payload+"junk");}
    catch(std::invalid_argument const&) {bad=true;}
    assert(bad && !restored.inspect(909));
    bad=false;
    try {
        auto forged=payload;
        const auto offset=forged.find(coat);
        assert(offset!=std::string::npos);
        forged.replace(offset,coat.size(),"../foreign.ydd");
        restored.restore(909,forged);
    }catch(std::invalid_argument const&) {bad=true;}
    assert(bad && !restored.inspect(909));

    auto hair=registry.unequip(101,AppearanceSlot::Hair);
    assert(registry.active_paths_snapshot()->at(101)==hair);
    assert(!hair.empty());
    assert(registry.inspect(101)->parts[1].model.empty());
    assert(compose_native_character_appearance(*registry.inspect(101),composer)
        .mesh.sections.size()==4);
    // Explicit accessory is an optional sixth mesh slot.
    registry.equip(101,base,AppearanceSlot::Accessories,{coat,"accessory_bag"});
    assert(compose_native_character_appearance(*registry.inspect(101),composer)
        .mesh.sections.size()==5);
    // Skeleton mismatch must fail as a unit, never silently stretch skin.
    bool rejected=false;
    try {
        compose_native_character_appearance(*after,[&](auto const& path) {
            auto x=fixture(path);
            if(path==coat)x.skeleton->joints[0].name="IncompatibleHip";
            return x;
        });
    } catch(std::invalid_argument const&) {rejected=true;}
    assert(rejected);
    rejected=false;
    try {registry.equip(101,base,AppearanceSlot::Hair,{"../escape.ydd",""});}
    catch(std::invalid_argument const&) {rejected=true;}
    assert(rejected);
    registry.erase(101);
    assert(registry.path(101).empty());
    assert(registry.snapshot(first)); // Safe for outstanding async worker.
    assert(registry.active_paths_snapshot()->empty());
    auto const restored_paths = restored.active_paths_snapshot();
    assert(restored_paths->at(908)==second);
    restored.clear();
    assert(restored.active_paths_snapshot()->empty() && restored_paths->at(908)==second);
    registry.clear();
    assert(!registry.snapshot(first));
    if(argc>=2) {
        AssetStore store;
        store.mount_shared_assets(argv[1]);
        const std::string corporate=
            "characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd";
        const std::string punk=
            "characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd";
        // Acceptance gate: all 4 actual source-backed skins load natively,
        // with correctly resolved YMAT materials and original YTD references.
        for(auto const* name:{"female_corporate_01","female_casual_02",
                              "female_streetworn_01","female_punk_01"}) {
            std::string base="characters/humanoid/variants/";
            std::string source=base+name+"/models/"+name+".ydd";
            auto model=load_native_model_resource(store,source,true);
            assert(model.has_skin());
            assert(model.skeleton && model.skeleton->joints.size()==71);
            // Bone capsules must resolve on the actual source RED4/71-joint
            // YMT, not only on synthetic capsule fixtures.
            std::vector<math::float4x4> neutral(model.skeleton->joints.size());
            for(auto& matrix:neutral)matrix.identity();
            auto const capsules=character_animated_body_capsules(
                *model.skeleton,neutral,model.mesh_to_skeleton);
            assert(capsules.size()>=10);
            // Capsule endpoints follow animated bone palette changes.
            auto shifted_palette=neutral;
            for(auto& transform:shifted_palette)
                transform.elements[3][0]+=.09f;
            auto const shifted=character_animated_body_capsules(
                *model.skeleton,shifted_palette,model.mesh_to_skeleton);
            assert(shifted.size()==capsules.size());
            assert(std::abs(shifted.front().start.x-
                capsules.front().start.x-.09f)<.001f);
            for(auto const& capsule:capsules)
                assert(capsule.radius>.03f && capsule.radius<.2f);
            assert(model.mesh.sections.size()>=13);
            assert(model.mesh.vertices.size()>=39000);
            assert(model.vertex_skin.size()==model.mesh.vertices.size());
            assert(model.unresolved_materials.empty());
            for(auto const& section:model.mesh.sections)
                assert(model.materials.find(section.material_reference)!=model.materials.end());
            std::size_t authored_masked=0, resident_gpu_layers=0;
            for(auto const& [material_ref,definition]:model.materials) {
                if(definition.layers.size()<2)continue;
                ++authored_masked;
                assert(definition.layers[0].mask_reference.empty());
                assert(!definition.layers[1].mask_reference.empty());
                assert(definition.layers[1].mask_reference.find(
                    "/textures/distinct_appearance.ytd@")!=std::string::npos);
                // CPU source RGBA layers are freed after composition;
                // the actual GPU arrays must retain the original MLMask.
                if(!definition.gpu_layers.empty()) {
                    assert(definition.gpu_layers.params.size()==definition.layers.size());
                    auto const& masks=definition.gpu_layers.textures[
                        NORTHSTARCPP_MATERIAL_LAYER_MASK];
                    assert(masks.slices==definition.layers.size());
                    assert(!masks.rgba8.empty());
                    ++resident_gpu_layers;
                }
            }
            assert(authored_masked>=1);
            std::cout<<"CP77_SOURCE_LAYER_PASS "<<name
                     <<" layered_sections="<<authored_masked
                     <<" gpu_resident_sections="<<resident_gpu_layers<<"\n";
            std::cout<<"CP77_DISTINCT_NATIVE_PASS "<<name
                     <<" vertices="<<model.mesh.vertices.size()
                     <<" materials="<<model.materials.size()
                     <<" sections="<<model.mesh.sections.size()<<"\n";
        }
        // Eight authentic source-backed standalone/composite accessory sets
        // share the 71-joint native rig and their own resolvable PBR maps.
        for(auto const* name:{"necklace_gold","scarf_denim","goggles_nomad",
                              "cap_urban","corporate_gold_cap",
                              "street_scarf_goggles","nomad_cap_goggles",
                              "punk_gold_goggles"}) {
            auto const src="characters/accessories/"+std::string(name)+
                "/models/"+name+".ydd";
            auto model=load_native_model_resource(store,src,true);
            assert(model.has_skin() && model.skeleton->joints.size()==71);
            assert(!model.mesh.sections.empty());
            assert(model.unresolved_materials.empty());
            for(auto const& section:model.mesh.sections)
                assert(section.name.rfind("accessory_",0)==0 &&
                       model.materials.count(section.material_reference));
            std::cout<<"ACCESSORY_SOURCE_PASS "<<name
                     <<" vertices="<<model.mesh.vertices.size()
                     <<" sections="<<model.mesh.sections.size()<<"\n";
        }
        for(auto const* garment:{"formal_vest","lab_shirt","misty_blouse",
                                  "casual_tank"}) {
            auto src="characters/garments/"+std::string(garment)+
                "/models/"+garment+".ydd";
            auto model=load_native_model_resource(store,src,true);
            assert(model.has_skin() && model.skeleton->joints.size()==71);
            assert(model.mesh.sections.size()>=3);
            assert(model.unresolved_materials.empty());
            bool exposed=false,inner=false;
            for(auto const& sec:model.mesh.sections) {
                assert(sec.name.rfind("upper_skin_",0)!=0);
                exposed|=sec.name.rfind("upper_exposed_skin_",0)==0;
                inner|=sec.name.rfind("upper_underlayer_business_",0)==0;
            }
            assert(exposed==(std::string_view(garment)=="casual_tank"));
            assert(inner==(std::string_view(garment)=="formal_vest"));
            bool cloth=false;
            for(auto const& section:model.mesh.sections) {
                assert(model.materials.count(section.material_reference));
                cloth|=section.name.rfind("shirt_",0)==0;
            }
            assert(cloth);
            std::cout<<"ORIGINAL_GARMENT_SOURCE_PASS "<<garment
                     <<" vertices="<<model.mesh.vertices.size()
                     <<" sections="<<model.mesh.sections.size()<<"\n";
        }
        CharacterAppearanceRegistry garment_look;
        garment_look.equip(712,corporate,AppearanceSlot::UpperBody,
           {"characters/garments/lab_shirt/models/lab_shirt.ydd",{}});
        garment_look.equip(712,corporate,AppearanceSlot::Accessories,
           {"characters/accessories/goggles_nomad/models/goggles_nomad.ydd",{}});
        auto garment_composite=compose_native_character_appearance(
            *garment_look.inspect(712),[&](auto const& path) {
               return load_native_model_resource(store,path,true);
            });
        assert(garment_composite.has_skin());
        assert(garment_composite.unresolved_materials.empty());
        assert(garment_composite.mesh.sections.size()>=9);
        // Body-only fragments bundled with a skinned UpperBody source must
        // never punch through the visible clothing in the composite.
        for(auto const& section:garment_composite.mesh.sections)
            assert(section.name.rfind("UpperBody_upper_skin_",0)!=0 &&
                   section.name.rfind("UpperBody_skin_",0)!=0);
        CharacterAppearanceRegistry live;
        live.equip(411,corporate,AppearanceSlot::UpperBody,{punk,{}});
        live.equip(411,corporate,AppearanceSlot::Accessories,
          {"characters/accessories/street_scarf_goggles/models/street_scarf_goggles.ydd",{}});
        live.equip(411,corporate,AppearanceSlot::Hair,{punk,{}});
        auto real=compose_native_character_appearance(*live.inspect(411),
            [&](auto const& path) {
                auto source=load_native_model_resource(store,path,true);
                std::cerr<<"SOURCE "<<path<<" skin="<<source.has_skin()
                         <<" verts="<<source.mesh.vertices.size()
                         <<" weights="<<source.vertex_skin.size()
                         <<" rig="<<source.skeleton_reference
                         <<" joints="<<(source.skeleton?source.skeleton->joints.size():0)
                         <<" sections="<<source.mesh.sections.size()<<"\n";
                return source;
            });
        assert(real.has_skin());
        assert(real.skeleton && real.skeleton->joints.size()==71);
        assert(real.mesh.sections.size()>=11);
        assert(real.mesh.vertices.size()>10000);
        assert(real.mesh.indices.size()>20000);
        std::cout<<"CP77_SOURCE_COMPOSITE_PASS vertices="<<real.mesh.vertices.size()
                 <<" sections="<<real.mesh.sections.size()
                 <<" materials="<<real.materials.size()<<"\n";
    }
    return 0;
}

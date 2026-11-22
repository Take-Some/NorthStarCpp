#include <northstarcpp/terrain_authoring.hpp>
#include <northstarcpp/landscape_entity.hpp>
#include <northstarcpp/world_foundation.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
using namespace northstarcpp::world;
namespace {
void check(bool ok,char const* why) {
    if(!ok)throw std::runtime_error(why);
}
bool near(double a,double b,double eps=1.e-4) {
    return std::abs(a-b)<=eps;
}
}
int main() {
    TerrainConfig cfg;
    cfg.vertical_scale_m=8;
    TerrainProvider base(cfg);
    auto edits=std::make_shared<TerrainEditDocument>(cfg);
    auto baseline=base.height(64,11);
    auto sample=[&](double x,double z){return base.height(x,z);};
    edits->set_material(0,"materials/land.ymat@dirt");
    edits->set_material(1,"materials/land.ymat@grass");
    edits->apply({TerrainBrushMode::Raise,64,11,12,3},sample);
    check(edits->modified_heights()>0,"missing sculpt samples");
    check(edits->height_delta(64,11)>2.5,"raise must affect center");
    check(near(edits->height_delta(200,200),0),"raise must not leak");
    edits->apply({TerrainBrushMode::Paint,64,11,9,.9,0,1},sample);
    auto w=edits->weights(64,11);
    check(w[1]>.7 && near(w[0]+w[1]+w[2]+w[3],1,1.e-5),
          "splat paint must normalize");
    edits->apply({TerrainBrushMode::FoliageScatter,64,11,8,1,0,1,29,16},sample);
    check(edits->foliage().size()==16,"foliage scatter");
    const auto rev=edits->revision();
    bool failed=false;
    try {edits->apply({TerrainBrushMode::Raise,64,11,-1,3},sample);}
    catch(std::invalid_argument const&){failed=true;}
    check(failed && edits->revision()==rev,"invalid brush must be atomic");
    auto path=std::filesystem::temp_directory_path()/
        "northstar_terrain_authoring_smoke.nterrain.xml";
    edits->save(path);
    auto restored=TerrainEditDocument::load(path);
    std::filesystem::remove(path);
    check(near(restored.height_delta(64,11),edits->height_delta(64,11),1.e-4),
          "serialized height changed");
    check(near(restored.weights(64,11)[1],w[1],1.e-4),
          "serialized splat changed");
    check(restored.foliage().size()==16 && restored.materials()[1]==
          "materials/land.ymat@grass","serialized material/foliage lost");
    auto immutable=std::make_shared<TerrainEditDocument>(std::move(restored));
    TerrainProvider edited(cfg,immutable);
    check(edited.height(64,11)>baseline+2.5,"world sampler ignored edit");
    auto left=edited.generate({0,0},0);
    auto right=edited.generate({1,0},2);
    check(left.surface_weights.size()==left.render.vertices.size(),
          "render splat attributes missing");
    check(right.surface_weights.size()==right.render.vertices.size(),
          "LOD splat attributes missing");
    for(int j=0;j<=8;++j) {
        const auto lh=left.render.vertices[j*4*33+32].position.y;
        const auto rh=right.render.vertices[j*9].position.y;
        check(near(lh,rh,1.e-5),"terrain editing introduces LOD seam");
        check(near(lh,edited.height(64,j*8),1.e-4),
              "render mesh diverges from authored sampler");
    }
    check(near(left.collision.vertices[8*17+16].y,
               edited.height(64,32),1.e-4),
          "physics ground diverges from authored terrain");
    TerrainStreamer streamer(cfg,immutable);
    auto initial=streamer.update({64,0,11});
    check(initial.resident_count==49,"authored streaming resident count");
    TerrainAsyncStreamer async(cfg,immutable);
    auto async_initial=async.update({64,0,11});
    check(async_initial && async_initial->resident_count==49,
          "async authored streaming bootstrap");
    edits->apply({TerrainBrushMode::FoliageErase,64,11,8,1,0,1},sample);
    check(edits->foliage().empty(),"foliage eraser failed");
    edits->apply({TerrainBrushMode::Flatten,64,11,5,1,5},sample);
    check(near(base.height(64,11)+edits->height_delta(64,11),5,.5),
          "flatten brush missed target");
    edits->apply({TerrainBrushMode::Smooth,64,11,5,.6},sample);
    edits->apply({TerrainBrushMode::Lower,64,11,5,.5},sample);
    edits->apply({TerrainBrushMode::Noise,64,11,5,.2,0,0,42},sample);
    auto before=std::make_shared<TerrainEditDocument>(cfg);
    auto sculpt=std::make_shared<TerrainEditDocument>(*before);
    sculpt->apply({TerrainBrushMode::Raise,63,63,5,3},sample);
    auto height_region=sculpt->changed_from(*before);
    check(height_region.heights && !height_region.all,"height diff not bounded");
    TerrainStreamer incremental(cfg,before);
    incremental.update({64,0,64});
    incremental.replace_edits(sculpt,height_region);
    auto dirty_height=incremental.update({64,0,64});
    check(!dirty_height.uploaded.empty() && dirty_height.uploaded.size()<49 &&
          dirty_height.collision_dirty.size()==dirty_height.uploaded.size(),
          "height edit must recook only nearby geometry");
    auto painted=std::make_shared<TerrainEditDocument>(*sculpt);
    painted->apply({TerrainBrushMode::Paint,63,63,5,1,0,1},sample);
    auto paint_region=painted->changed_from(*sculpt);
    check(!paint_region.heights && paint_region.weights,"paint diff classification");
    incremental.replace_edits(painted,paint_region);
    auto dirty_paint=incremental.update({64,0,64});
    check(!dirty_paint.uploaded.empty() && dirty_paint.uploaded.size()<49 &&
          dirty_paint.collision_dirty.empty(),"paint must not recook physics");
    incremental.replace_edits(painted,painted->changed_from(*painted));
    auto unchanged=incremental.update({64,0,64});
    check(unchanged.uploaded.empty(),"unchanged terrain must not invalidate");
    // A finite rotated Landscape must use one world transform for GPU and Jolt.
    TerrainConfig finite=cfg;
    finite.finite=true;
    finite.components_x=3;finite.components_z=2;
    finite.origin_x=163.5;finite.origin_y=27.;finite.origin_z=-48.25;
    finite.yaw_degrees=37.;
    TerrainProvider placed(finite);
    auto origin=placed.local_to_world(0.,0.);
    auto inverse=placed.world_to_local(origin.x,origin.z);
    check(near(inverse.x,0.,1.e-6)&&near(inverse.z,0.,1.e-6),
          "Landscape placement transform not invertible");
    check(near(placed.height(origin.x,origin.z),
               finite.origin_y+TerrainProvider(cfg).height(0,0),1.e-4),
          "origin and local elevation not applied");
    auto boundary=placed.generate({0,0},0);
    for(auto const& vertex:boundary.render.vertices) {
        if(vertex.position.y<finite.origin_y-1000)continue;
        const auto x=boundary.anchor.x+vertex.position.x;
        const auto z=boundary.anchor.z+vertex.position.z;
        // Skirt vertices are deliberately below the true surface.
        const auto y=boundary.anchor.y+vertex.position.y;
        check(y<=placed.height(x,z)+1.e-3,
              "rendered landscape vertex exceeds authoritative height");
    }
    for(auto const& vertex:boundary.collision.vertices)
        check(near(vertex.y,placed.height(vertex.x,vertex.z),1.e-3),
              "placed landscape collider diverges from renderer");
    TerrainStreamer finite_stream(finite);
    auto loaded=finite_stream.update(origin);
    check(loaded.resident_count==6,"finite landscape loaded outside component bounds");
    for(auto const& part:loaded.uploaded)
        check(part.key.x>=0&&part.key.x<3&&part.key.z>=0&&part.key.z<2,
              "finite streaming generated invalid component key");
    auto moved=finite_stream.update({9000.,0.,9000.});
    check(moved.resident_count==0 && moved.evicted.size()==6,
          "leaving finite landscape must evict all chunks");

    auto finiteEdits=std::make_shared<TerrainEditDocument>(finite);
    check(finiteEdits->component_enabled({1,1}),"default finite terrain mask");
    finiteEdits->set_component_enabled({1,1},false);
    check(!finiteEdits->component_enabled({1,1}) &&
          finiteEdits->disabled_components()==1,"Manage Delete component");
    auto componentFile=std::filesystem::temp_directory_path()/
        "northstar_landscape_component_mask_smoke.nterrain.xml";
    finiteEdits->save(componentFile);
    auto componentReload=TerrainEditDocument::load(componentFile);
    std::filesystem::remove(componentFile);
    check(!componentReload.component_enabled({1,1}) &&
          componentReload.disabled_components()==1,
          "Manage component deletion did not survive XML roundtrip");
    TerrainStreamer managed(finite,std::make_shared<TerrainEditDocument>(componentReload));
    auto managedInitial=managed.update(origin);
    check(managedInitial.resident_count==5,
          "deleted terrain component incorrectly remained resident");
    auto reinstated=std::make_shared<TerrainEditDocument>(componentReload);
    reinstated->set_component_enabled({1,1},true);
    auto topologyChange=reinstated->changed_from(componentReload);
    check(topologyChange.topology && !topologyChange.heights,
          "Manage Add change misclassified as sculpt");
    managed.replace_edits(reinstated,topologyChange);
    auto managedNext=managed.update(origin);
    check(managedNext.resident_count==6 && managedNext.uploaded.size()==1 &&
          managedNext.uploaded.front().key==ChunkKey{1,1},
          "restoring one component must allocate precisely one chunk");
    auto disabledAgain=std::make_shared<TerrainEditDocument>(*reinstated);
    disabledAgain->set_component_enabled({1,1},false);
    managed.replace_edits(disabledAgain,disabledAgain->changed_from(*reinstated));
    auto manageRemoved=managed.update(origin);
    check(manageRemoved.resident_count==5 && manageRemoved.evicted.size()==1 &&
          manageRemoved.evicted.front()==ChunkKey{1,1},
          "deleting one component must evict precisely one GPU/Jolt chunk");
    bool invalidCell=false;
    try {disabledAgain->set_component_enabled({-1,0},false);}
    catch(std::out_of_range const&) {invalidCell=true;}
    check(invalidCell,"out-of-bounds component edit must be rejected");

    std::uint64_t const sampleX=std::uint64_t(finite.components_x)*
        finite.quads_per_axis+1;
    std::uint64_t const sampleZ=std::uint64_t(finite.components_z)*
        finite.quads_per_axis+1;
    std::vector<std::uint16_t> sourceR16(sampleX*sampleZ,32768u);
    auto importBase=[&](double x,double z) {
        auto pt=placed.local_to_world(x,z);
        return placed.height(pt.x,pt.z)-finite.origin_y;
    };
    auto imported=std::make_shared<TerrainEditDocument>(*reinstated);
    imported->import_heightmap_r16(sourceR16,-32.,32.,importBase);
    auto exportR16=imported->export_heightmap_r16(-32.,32.,importBase);
    check(exportR16==sourceR16,"16-bit heightmap import/export roundtrip");
    auto importedRevision=imported->revision();
    bool rejectedR16=false;
    try {imported->import_heightmap_r16({42u},-32.,32.,importBase);}
    catch(std::invalid_argument const&) {rejectedR16=true;}
    check(rejectedR16 && imported->revision()==importedRevision,
          "invalid R16 dimensions must leave terrain unchanged");
    // UE-like independent brush profiles and absolute height clamping.
    auto flat=[](double,double){return 0.0;};
    TerrainBrush profile{};
    profile.mode=TerrainBrushMode::Raise;
    profile.x=64;profile.z=64;profile.radius_m=12;
    profile.strength=1.;profile.falloff_fraction=1.;
    TerrainEditDocument brushSmooth(cfg);
    brushSmooth.apply(profile,flat);
    double const smoothEdge=brushSmooth.height_delta(72,64);
    check(smoothEdge>0 && smoothEdge<.4,
          "Smooth outer falloff does not attenuate correctly");
    TerrainEditDocument brushLinear(cfg);
    profile.falloff=TerrainBrushFalloff::Linear;
    brushLinear.apply(profile,flat);
    check(brushLinear.height_delta(72,64)>smoothEdge,
          "Linear falloff differs from Smooth incorrectly");
    TerrainEditDocument brushSpherical(cfg);
    profile.falloff=TerrainBrushFalloff::Spherical;
    brushSpherical.apply(profile,flat);
    check(brushSpherical.height_delta(72,64)>
          brushLinear.height_delta(72,64),"Spherical profile missing");
    TerrainEditDocument brushTip(cfg);
    profile.falloff=TerrainBrushFalloff::Tip;
    brushTip.apply(profile,flat);
    check(brushTip.height_delta(72,64)<smoothEdge,
          "Tip falloff should have a sharper rim");
    TerrainEditDocument brushHard(cfg);
    profile.falloff_fraction=0.;
    brushHard.apply(profile,flat);
    check(near(brushHard.height_delta(72,64),1.,1.e-5),
          "Hard brush must preserve full strength inside radius");

    profile.falloff_fraction=1.;
    profile.falloff=TerrainBrushFalloff::Smooth;
    profile.pressure=.25;
    TerrainEditDocument brushPressure(cfg);
    brushPressure.apply(profile,flat);
    check(near(brushPressure.height_delta(64,64),.25,1.e-5),
          "Pressure multiplier ignored at brush center");
    profile.pressure=1.;
    profile.clamp_height=true;
    profile.min_height_m=-2.;
    profile.max_height_m=2.;
    profile.strength=100.;
    TerrainEditDocument brushClamped(cfg);
    brushClamped.apply(profile,flat);
    check(near(brushClamped.height_delta(64,64),2.,1.e-5),
          "Composed elevation was not clamped to editor max");
    profile.mode=TerrainBrushMode::Lower;
    brushClamped.apply(profile,flat);
    check(near(brushClamped.height_delta(64,64),-2.,1.e-5),
          "Composed elevation was not clamped to editor min");
    auto const revisionBeforeInvalid=brushClamped.revision();
    profile.min_height_m=5.;profile.max_height_m=-5.;
    bool rejectedBadClamp=false;
    try {brushClamped.apply(profile,flat);}
    catch(std::invalid_argument const&) {rejectedBadClamp=true;}
    check(rejectedBadClamp && brushClamped.revision()==revisionBeforeInvalid,
          "Invalid height clamp must be atomic");
    profile.min_height_m=-10000.;profile.max_height_m=10000.;

    TerrainEditDocument claySculpt(cfg);
    TerrainBrush clay{};
    clay.x=64;clay.z=64;clay.radius_m=12;clay.strength=3.;
    clay.clay=true;
    claySculpt.apply(clay,flat);
    check(near(claySculpt.height_delta(64,64),3.),"Clay did not build a plane above the surface");
    clay.subtract=true;
    claySculpt.apply(clay,flat);
    check(near(claySculpt.height_delta(64,64),0.),"Shift Sculpt did not invert Clay");

    TerrainEditDocument paintedTools(cfg);
    TerrainBrush paint{};
    paint.mode=TerrainBrushMode::Paint;
    paint.x=64;paint.z=64;paint.radius_m=8;paint.layer=1;
    paintedTools.apply(paint,flat);
    check(near(paintedTools.weights(64,64)[1],1.),"Paint did not set layer");
    paint.mode=TerrainBrushMode::PaintFlatten;
    paint.target_height_m=.35;
    paintedTools.apply(paint,flat);
    check(near(paintedTools.weights(64,64)[1],.35),"Paint Flatten missed target weight");
    paint.mode=TerrainBrushMode::PaintSmooth;
    paintedTools.apply(paint,flat);
    check(!near(paintedTools.weights(64,64)[1],.35),"Paint Smooth did not average layer weight");
    paint.mode=TerrainBrushMode::Paint;
    paint.subtract=true;
    paintedTools.apply(paint,flat);
    check(near(paintedTools.weights(64,64)[1],0.),"Shift Paint did not erase layer weight");

    TerrainEditDocument noiseBoth(cfg),noiseAdds(cfg),noiseSubtracts(cfg);
    TerrainBrush noise{};
    noise.mode=TerrainBrushMode::Noise;
    noise.x=64;noise.z=64;noise.radius_m=32;noise.strength=2.;
    noiseBoth.apply(noise,flat);
    noise.noise_mode=TerrainNoiseMode::Add;
    noiseAdds.apply(noise,flat);
    noise.noise_mode=TerrainNoiseMode::Subtract;
    noiseSubtracts.apply(noise,flat);
    check(noiseBoth.modified_heights()>0,"Noise did not sculpt any samples");
    for(int z=42;z<=86;z+=2)
    for(int x=42;x<=86;x+=2) {
        const double total=noiseBoth.height_delta(x,z);
        check(near(noiseAdds.height_delta(x,z),std::max(0.,total)) &&
              near(noiseSubtracts.height_delta(x,z),std::min(0.,total)),
              "Noise mode must filter a stable noise field by elevation direction");
    }

    TerrainEditDocument regions(cfg);
    TerrainBrush peak{};
    peak.x=40.;peak.z=40.;peak.radius_m=4.;peak.strength=8.;
    regions.apply(peak,flat);
    auto clipboard=regions.copy_height_region(44.,44.,36.,36.,flat);
    check(clipboard.width==5 && clipboard.height==5,
          "Region selection must snap both corners to the native height grid");
    regions.paste_height_region(clipboard,80.,80.,flat);
    check(near(regions.height_delta(84.,84.),8.) &&
          near(regions.height_delta(40.,40.),8.) &&
          near(regions.height_delta(88.,88.),0.),
          "Region paste failed to copy absolute heights or changed the source");

    TerrainConfig layerCfg=cfg;
    layerCfg.finite=true;
    layerCfg.components_x=layerCfg.components_z=1;
    layerCfg.origin_x=layerCfg.origin_y=layerCfg.origin_z=0.;
    layerCfg.yaw_degrees=0.;
    TerrainEditDocument layered(layerCfg);
    TerrainBrush layerBrush{};
    layerBrush.radius_m=8.;
    layerBrush.strength=2.;
    layered.apply(layerBrush,flat);
    layered.add_edit_layer("Road");
    layerBrush.strength=4.;
    layered.apply(layerBrush,flat);
    check(layered.edit_layer_count()==2 && layered.active_edit_layer()==1 &&
          near(layered.height_delta(0.,0.),6.),"Non-destructive sculpt layer did not compose");
    auto road=layered.edit_layer(1);
    road.opacity=.25;
    layered.update_edit_layer(1,road);
    check(near(layered.height_delta(0.,0.),3.),"Edit layer opacity did not compose");
    road.visible=false;
    layered.update_edit_layer(1,road);
    check(near(layered.height_delta(0.,0.),2.),"Hidden layer discarded its underlying terrain");
    road.visible=true;
    road.locked=true;
    layered.update_edit_layer(1,road);
    bool layerRejected=false;
    auto lockedRevision=layered.revision();
    try {layered.apply(layerBrush,flat);}
    catch(std::invalid_argument const&) {layerRejected=true;}
    check(layerRejected && layered.revision()==lockedRevision,"Locked layer accepted a stamp");
    road.opacity=1.;
    road.locked=false;
    layered.update_edit_layer(1,road);

    TerrainBrush cut{};
    cut.mode=TerrainBrushMode::Visibility;
    cut.x=cut.z=1.;
    cut.radius_m=1.1;
    auto beforeCut=layered;
    layered.apply(cut,flat);
    check(layered.visibility_hole(1.,1.) && !layered.visibility_hole(-1.,1.),
          "Visibility did not cut exactly one authored cell");
    auto cutSnapshot=std::make_shared<TerrainEditDocument>(layered);
    auto withHole=TerrainProvider(layerCfg,cutSnapshot).generate({0,0},2);
    auto const quads=layerCfg.quads_per_axis;
    check(withHole.render.indices.size()==6u*(quads*quads-1u)+24u*quads &&
          withHole.collision.indices.size()==6u*(quads*quads-1u),
          "Visibility hole must remove the same cell from renderer and collision at distant LOD");
    auto dirtyCut=layered.changed_from(beforeCut);
    check(dirtyCut.geometry() && dirtyCut.heights && !dirtyCut.all,
          "Visibility did not invalidate both render and collision meshes");
    auto layerFile=std::filesystem::temp_directory_path()/
        "northstar_landscape_edit_layers_smoke.nterrain.xml";
    layered.save(layerFile);
    auto loadedLayers=TerrainEditDocument::load(layerFile);
    std::filesystem::remove(layerFile);
    check(loadedLayers.edit_layer_count()==2 && loadedLayers.edit_layer(1).name=="Road" &&
          loadedLayers.visibility_hole(1.,1.) && near(loadedLayers.height_delta(0.,0.),6.),
          "Edit layers did not survive XML reload");
    road.visible=false;
    loadedLayers.update_edit_layer(1,road);
    check(!loadedLayers.visibility_hole(1.,1.) && near(loadedLayers.height_delta(0.,0.),2.),
          "Visibility and heights on a hidden edit layer still affect the scene");
    road.visible=true;
    loadedLayers.update_edit_layer(1,road);
    cut.subtract=true;
    loadedLayers.apply(cut,flat);
    check(!loadedLayers.visibility_hole(1.,1.),"Visibility restore did not replace the surface");

    loadedLayers.select_edit_layer(0);
    TerrainBrush layerPaint{};
    layerPaint.mode=TerrainBrushMode::Paint;
    layerPaint.radius_m=6.;
    layerPaint.layer=1;
    loadedLayers.apply(layerPaint,flat);
    loadedLayers.select_edit_layer(1);
    layerPaint.layer=2;
    loadedLayers.apply(layerPaint,flat);
    check(near(loadedLayers.weights(0.,0.)[2],1.),"Upper paint layer must override the lower one");
    loadedLayers.move_edit_layer(1,0);
    check(near(loadedLayers.weights(0.,0.)[1],1.) && loadedLayers.active_edit_layer()==0,
          "Layer reorder did not change paint composition");

    TerrainEditDocument route(layerCfg);
    TerrainSpline spline{3.,4.,{{-16.,0.,3.},{0.,0.,4.},{16.,8.,5.}}};
    route.edit_spline("Track",std::nullopt,spline,flat);
    check(route.edit_layer_count()==2 && route.edit_layer_spline(1) &&
          near(route.height_delta(0.,0.),4.) && near(route.height_delta(0.,22.),0.),
          "Spline failed to deform only the terrain corridor");
    const auto splinePath=std::filesystem::temp_directory_path()/
        "northstar_landscape_spline_smoke.nterrain.xml";
    route.save(splinePath);
    route=TerrainEditDocument::load(splinePath);
    std::filesystem::remove(splinePath);
    check(route.edit_layer_spline(1) && route.edit_layer_spline(1)->points.size()==3 &&
          near(route.height_delta(0.,0.),4.),"Spline control points or heights did not survive reload");
    spline.points[1].height=8.;
    route.edit_spline("Track",1,spline,flat);
    check(near(route.height_delta(0.,0.),8.),"Editing a spline must replace its earlier deformation");
    auto splineLayer=route.edit_layer(1);
    splineLayer.visible=false;
    route.update_edit_layer(1,splineLayer);
    check(near(route.height_delta(0.,0.),0.),"Hiding a spline must restore the base terrain");

    auto mask=std::make_shared<TerrainBrushMask>();
    mask->width=2;mask->height=2;
    mask->grayscale={0,255,0,255}; // grayscale left-to-right gradient
    profile.mode=TerrainBrushMode::Raise;
    profile.strength=1.;
    profile.falloff_fraction=0.;
    profile.shape=TerrainBrushShape::Alpha;
    profile.alpha_mask=mask;
    TerrainEditDocument alphaStamped(cfg);
    alphaStamped.apply(profile,flat);
    check(near(alphaStamped.height_delta(64,64),.5,1.e-3),
          "Bilinear alpha mask sampling failed");
    profile.shape=TerrainBrushShape::Pattern;
    profile.pattern_tile_m=8.;
    TerrainEditDocument patterned(cfg);
    patterned.apply(profile,flat);
    check(patterned.height_delta(66,64)>0. &&
          patterned.height_delta(66,64)<1.,
          "Tiled grayscale brush pattern missing");
    profile.alpha_mask.reset();
    auto const stampRevision=patterned.revision();
    bool badAlphaRejected=false;
    try {patterned.apply(profile,flat);}
    catch(std::invalid_argument const&) {badAlphaRejected=true;}
    check(badAlphaRejected && patterned.revision()==stampRevision,
          "Pattern brush without valid mask mutated asset");

    TerrainBrush shaped{};
    shaped.x=64;shaped.z=64;shaped.radius_m=10;shaped.strength=2;
    TerrainEditDocument eroded(cfg);
    eroded.apply(shaped,flat);
    double const ridgeBefore=eroded.height_delta(64,64);
    const auto volume=[&] {
        double sum=0.;
        for(int z=52;z<=76;z+=2)
        for(int x=52;x<=76;x+=2)
            sum+=eroded.height_delta(x,z);
        return sum;
    };
    const double originalVolume=volume();
    shaped.mode=TerrainBrushMode::Erosion;
    shaped.strength=1.;
    eroded.apply(shaped,flat);
    check(eroded.height_delta(64,64)<ridgeBefore,
          "Thermal erosion failed to relax raised peak");
    check(near(volume(),originalVolume,1.e-3),"Thermal erosion did not conserve displaced material");
    shaped.mode=TerrainBrushMode::HydraulicErosion;
    auto const beforeWater=eroded.height_delta(64,64);
    eroded.apply(shaped,flat);
    check(eroded.height_delta(64,64)<=beforeWater,
          "Hydraulic erosion did not wash ridge");
    check(near(volume(),originalVolume,1.e-3),"Hydraulic erosion did not conserve sediment");
    shaped.mode=TerrainBrushMode::Erase;shaped.strength=1.;
    eroded.apply(shaped,flat);
    check(std::abs(eroded.height_delta(64,64))<1.e-5,
          "Erase did not restore the unedited heightfield");

    TerrainBrush rampSeed{};
    rampSeed.x=56;rampSeed.z=64;rampSeed.radius_m=2;
    rampSeed.mode=TerrainBrushMode::Raise;rampSeed.strength=10.;
    TerrainEditDocument ramped(cfg);
    ramped.apply(rampSeed,flat);
    rampSeed.x=40;rampSeed.z=64;
    rampSeed.end_x=56;rampSeed.end_z=64;
    rampSeed.radius_m=4;
    rampSeed.mode=TerrainBrushMode::Ramp;rampSeed.strength=1.;
    ramped.apply(rampSeed,flat);
    check(ramped.height_delta(48,64)>1. &&
          ramped.height_delta(48,64)<10.,
          "Ramp did not interpolate between sampled endpoints");

    // Finite brush must never paint outside or into fully removed tiles.
    TerrainConfig finiteBrushCfg=finite;
    finiteBrushCfg.components_x=2;finiteBrushCfg.components_z=2;
    // Regression: unsigned negation used to wrap the finite x0/z0 bounds
    // to +137 billion metres, silently rejecting every Sculpt click.
    TerrainEditDocument finiteEditable(finiteBrushCfg);
    TerrainBrush finiteRaise{};
    finiteRaise.x=-32.;finiteRaise.z=-32.;
    finiteRaise.radius_m=12.;finiteRaise.strength=4.;
    finiteEditable.apply(finiteRaise,flat);
    check(finiteEditable.revision()>0 &&
          finiteEditable.modified_heights()>0 &&
          finiteEditable.height_delta(-32.,-32.)>3.9,
          "Finite Landscape Sculpt must raise an active component");
    auto finiteEditsShared=std::make_shared<TerrainEditDocument>(finiteEditable);
    TerrainProvider raised(finiteBrushCfg,finiteEditsShared);
    TerrainProvider untouched(finiteBrushCfg);
    auto chunkRaised=raised.generate({0,0},0);
    auto chunkBefore=untouched.generate({0,0},0);
    bool collisionRaised=false;
    auto targetWorld=raised.local_to_world(-32.,-32.);
    for(std::size_t i=0;i<chunkRaised.collision.vertices.size();++i) {
        auto const& v=chunkRaised.collision.vertices[i];
        if(std::hypot(double(v.x)-targetWorld.x,
                      double(v.z)-targetWorld.z)<.1) {
            auto const& old=chunkBefore.collision.vertices[i];
            collisionRaised=v.y>old.y+3.;
            break;
        }
    }
    check(collisionRaised,
          "Finite Landscape Sculpt must update generated Jolt collision mesh");
    TerrainEditDocument finiteBrush(finiteBrushCfg);
    finiteBrush.set_component_enabled({0,0},false);
    TerrainBrush outside{};
    outside.x=-60;outside.z=-60;outside.radius_m=4.;
    outside.strength=10.;
    finiteBrush.apply(outside,flat);
    check(finiteBrush.modified_heights()==0,
          "Deleted terrain component received sculpt edits");
    outside.x=10000;outside.z=10000;
    finiteBrush.apply(outside,flat);
    check(finiteBrush.modified_heights()==0,
          "Outside finite terrain bounds accepted brush edits");

    TerrainEditDocument retopology(layerCfg);
    retopology.add_edit_layer("Retopology");
    TerrainBrush retopo{};
    retopo.mode=TerrainBrushMode::Retopologize;
    retopo.radius_m=6.;
    retopology.apply(retopo,[](double x,double){return std::max(0.,x)*4.;});
    const auto offset=retopology.vertex_offset(0.,0.);
    check(offset[0]>.15 && near(offset[1],0.) &&
          near(retopology.height_delta(0.,0.),0.),
          "Retopologize did not redistribute vertices along the existing slope");
    auto retopoProvider=TerrainProvider(layerCfg,std::make_shared<TerrainEditDocument>(retopology));
    auto retopoChunk=retopoProvider.generate({0,0},2);
    const auto center=(layerCfg.quads_per_axis+1)*(layerCfg.quads_per_axis/2)+
        layerCfg.quads_per_axis/2;
    check(near(retopoChunk.anchor.x+retopoChunk.render.vertices.at(center).position.x,offset[0]) &&
          near(retopoChunk.collision.vertices.at(center).x,offset[0]),
          "Render and collision must use identical retopologized vertex offsets");
    const auto retopoFile=std::filesystem::temp_directory_path()/
        "northstar_landscape_retopology_smoke.nterrain.xml";
    retopology.save(retopoFile);
    retopology=TerrainEditDocument::load(retopoFile);
    std::filesystem::remove(retopoFile);
    check(near(retopology.vertex_offset(0.,0.)[0],offset[0]),"Retopology was lost on reload");
    retopo.subtract=true;
    retopology.apply(retopo,flat);
    check(near(retopology.vertex_offset(0.,0.)[0],0.),"Shift Retopologize did not restore regular vertices");

    TerrainConfig sectioned=layerCfg;
    sectioned.components_x=4;
    sectioned.sections_per_axis=2;
    TerrainProvider sectionProvider(sectioned);
    TerrainSectionLods lods{0,1,2,3};
    auto mixed=sectionProvider.generate({1,0},lods);
    check(mixed.section_count==4 && mixed.render_sections[0].lod==0 &&
          mixed.render_sections[3].lod==3,
          "Landscape did not generate four independently tessellated sections");
    std::size_t indexSum=0;
    for(auto const& section:mixed.render_sections) {
        check(section.first_index==indexSum && section.index_count>0,
              "Landscape section index ranges overlap or leave gaps");
        indexSum+=section.index_count;
    }
    check(indexSum==mixed.render.indices.size() &&
          mixed.collision.indices==sectionProvider.generate({1,0},0).collision.indices,
          "Section LOD changed component collision or mismatched render indices");
    TerrainStreamer sectionStream(sectioned);
    auto streamedSections=sectionStream.update({-126.,10.,0.});
    auto found=std::find_if(streamedSections.uploaded.begin(),streamedSections.uploaded.end(),
        [](TerrainChunk const& chunk){return chunk.key==ChunkKey{1,0};});
    check(found!=streamedSections.uploaded.end() &&
          found->render_sections[0].lod<found->render_sections[1].lod,
          "Landscape streamer did not select section LOD from section centers");

    LandscapeDefinition definition;
    definition.asset="assets/streaming/landscapes/harbor.nterrain.xml";
    definition.material="materials/terrain.ymat@dirt";
    definition.components_x=3;definition.components_z=2;
    definition.terrain=finite;
    definition.terrain.sections_per_axis=2;
    auto component=encode_landscape_component(27,definition);
    auto decoded=decode_landscape_component(component);
    check(decoded.asset==definition.asset && decoded.components_x==3 &&
          decoded.components_z==2 && decoded.terrain.seed==finite.seed &&
          decoded.terrain.sections_per_axis==2,
          "Landscape Scene V3 component roundtrip");
    bool rejected=false;
    try {auto invalid=definition;invalid.asset="../bad.nterrain.xml";
         encode_landscape_component(27,invalid);}
    catch(std::invalid_argument const&) {rejected=true;}
    check(rejected,"Landscape entity accepted unsafe asset reference");
    std::cout<<"PASS Terrain Authoring XML roundtrip, sculpt, splat, foliage, seams, "
                "visual/physics agreement and async streaming\n";
}

#include <northstarcpp/fps_weapon_effects.hpp>
#include <northstarcpp/physics.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace northstarcpp;
void check(bool x,char const* reason){if(!x)throw std::runtime_error(reason);}
int main(){
 try {
    Scene scene;scene.version=3;scene.name="Persistent pistol ejection QA";
    PhysicsScene world(scene);
    FpsWeaponEffects fx;
    check(world.supports_runtime_entities(),"No runtime physics bodies");
    {
        FpsWeaponEffects pressure;
        pressure.configure_budget({3,8});
        bool rejected=false;
        try {pressure.configure_budget({0,8});}
        catch(std::invalid_argument const&) {rejected=true;}
        check(rejected,"Invalid VFX policy was accepted");
        for(int i=0;i<45;++i)
            check(pressure.emit_at({float(i)*.01f,1.6f,0.f},{0.f,0.f,1.f}),
                "Budgeted VFX emission failed");
        auto const stats=pressure.telemetry();
        check(stats.active_emitters==3 && stats.evicted_emitters==42,
            "Emitter budget failed to retire oldest cosmetic effects");
        check(stats.active_visuals<=8 && stats.active_visuals>0 &&
              stats.suppressed_this_frame>0 && stats.peak_visuals<=8,
            "Sprite budget exceeded or lacked overload reporting");
        check(std::any_of(pressure.visuals().begin(),pressure.visuals().end(),
            [](WeaponFxVisual const& p) {
                return p.kind==0 && p.position.x>.42f;
            }),"Newest muzzle flash was starved by obsolete particles");
        for(int i=0;i<7;++i)pressure.advance(.25f);
        check(pressure.telemetry().active_emitters==0 &&
              pressure.telemetry().active_visuals==0,
            "Expired effects retained frame-budget occupancy");
        pressure.reset();
        check(pressure.telemetry().evicted_emitters==0 &&
              pressure.telemetry().suppressed_visuals==0,
            "Reset retained stale VFX budget telemetry");
    }
    // Reference-backed weapon event categories: collisions are already
    // resolved by ballistics; VFX never performs a second query.
    {
        FpsWeaponEffects reaction;
        check(!reaction.emit_impact({0,1,0},{0,0,0},{0,0,1},
                WeaponImpactSurface::metal),
            "Zero collision normal was accepted");
        check(!reaction.emit_tracer({0,0,0},{0,0,0}),
            "Zero-length tracer was accepted");
        check(reaction.emit_impact({0,1,2},{0,0,-1},{0,0,1},
                WeaponImpactSurface::metal),
            "Metal impact rejected");
        check(std::any_of(reaction.visuals().begin(),reaction.visuals().end(),
            [](WeaponFxVisual const& v){return v.kind==1;}),
            "Metal impact has no sparks");
        check(std::any_of(reaction.visuals().begin(),reaction.visuals().end(),
            [](WeaponFxVisual const& v){return v.kind==5;}),
            "Metal impact mark was not projected onto surface");
        check(std::none_of(reaction.visuals().begin(),reaction.visuals().end(),
            [](WeaponFxVisual const& v){return v.kind==0;}),
            "Impact unexpectedly emitted a muzzle flash");
        check(reaction.emit_impact({0,1,1},{0,1,0},{0,-1,0},
                WeaponImpactSurface::soil),
            "Ground dust impact rejected");
        reaction.advance(.05f);
        check(std::any_of(reaction.visuals().begin(),reaction.visuals().end(),
            [](WeaponFxVisual const& v){return v.kind==3;}),
            "Material-aware impact dust missing");
        check(reaction.emit_tracer({0,1,0},{0,1,42}),
            "Authoritative shot ray did not emit optical tracer");
        check(std::any_of(reaction.visuals().begin(),reaction.visuals().end(),
            [](WeaponFxVisual const& v){
                return v.kind==4 && v.motion.z>.9f;
            }),"Visual tracer direction not derived from shot ray");
        for(int i=0;i<12;++i)reaction.advance(.25f);
        check(reaction.visuals().empty() &&
              reaction.telemetry().active_emitters==0,
            "Visual-only impact/tracer emitter retained past expiry");
        check(world.scene().objects.empty(),
            "Visual impact or tracer unexpectedly spawned a physics object");
    }
    check(fx.emit_shot({0,1.6f,0},{0,0,1}),"Visual shot failed");
    check(std::any_of(fx.visuals().begin(),fx.visuals().end(),
        [](WeaponFxVisual const& v){return v.kind==1;}),
        "Shot did not emit moving spark particles");
    check(fx.casing_count()==0 &&world.scene().objects.empty(),
        "Visual shot created a duplicate casing");
    fx.advance(.12f);
    check(std::any_of(fx.visuals().begin(),fx.visuals().end(),
        [](WeaponFxVisual const& v){return v.kind==2;}),
        "Shot did not emit independent smoke particles");
    check(!fx.visuals().empty(),"Smoke expired with muzzle flash");
    fx.advance(.19f);
    fx.advance(.19f);
    check(!fx.visuals().empty(),"Reference smoke should remain at 500ms");
    // Delayed, buoyant smoke persists beyond 600 ms and fades by 1.5 s.
    fx.advance(.11f);
    check(!fx.visuals().empty(),"Smoke terminated prematurely at 610ms");
    for(int i=0;i<7;++i)fx.advance(.20f);
    check(fx.visuals().empty(),"Smoke exceeded its 1.5s lifetime");
    fx.reset();
    check(!fx.on_shot(world,{0,1.6f,0},{0,0,0}),"Invalid aim accepted");
    auto const baseline=world.scene().objects.size();
    for(unsigned i=0;i<24;++i) {
      check(fx.on_shot(world,{0,1.6f,0},{0,0,1}),"Failed casing spawn");
      check(fx.casing_count()==i+1,"Not 1 casing per shot");
    }
    check(!fx.visuals().empty(),"Missing flash smoke visuals");
    for(int i=0;i<240;++i) {
      world.step(1.f/60.f);
      fx.advance(1.f/60.f);
    }
    check(fx.visuals().empty(),"Flash and smoke did not expire");
    check(fx.casing_count()==24,"Casings disappeared from controller");
    check(world.scene().objects.size()==baseline+24,
        "Physical casings disappeared from scene");
    for(auto const idx:fx.casing_indices()){
      check(world.runtime_alive(idx),"Missing physical casing");
      auto const& c=world.scene().objects[idx];
      check(c.mass>0.f && c.node.layer=="Weapon debris",
          "Casing lacks physics/debris identity");
      check(std::isfinite(c.position.y)&&c.position.y>=-.1f&&c.position.y<2.5f,
          "Casing fell through ground");
    }
    fx.reset();
    check(world.scene().objects.size()==baseline+24,
        "Effect reset removed live physical casings");
    std::cout<<"Weapon FX PASS: 24 brass bodies persist; flash and smoke expire\n";
    return 0;
 }catch(std::exception const& e){std::cerr<<"Weapon FX FAIL: "<<e.what()<<"\n";return 1;}
}

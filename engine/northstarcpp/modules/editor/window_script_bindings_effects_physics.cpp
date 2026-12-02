#include "window_app_internal.hpp"
#include "window_script_bindings.hpp"
#include <northstarcpp/collision_authoring.hpp>
#include <northstarcpp/physics_surface.hpp>
namespace northstarcpp::window_app_internal {
void App::configure_effects_physics_script_bindings(ScriptRuntime& runtime) {
        // Replaceable Engine.VFX domains. The scene has exactly one
        // authoritative VFX world, shared with the weapon-effects renderer.
        // Native handlers only enqueue visual-only events: neither Jolt nor
        // gameplay hit points are mutated here.
        runtime.bind("engine.vfx.explosions","emit",
            [this](std::string_view json) {
                const auto args=script_args(json);
                if(args.size()!=5 || !preview || !graphics)
                    throw std::invalid_argument(
                        "vfx.explosions.emit(x,y,z,radius,intensity)");
                const Vector3 position{
                    static_cast<float>(script_number(args[0])),
                    static_cast<float>(script_number(args[1])),
                    static_cast<float>(script_number(args[2]))};
                const float radius=static_cast<float>(script_number(args[3]));
                const float intensity=static_cast<float>(script_number(args[4]));
                if(!script_weapon_fx)
                    script_weapon_fx=std::make_unique<FpsWeaponEffects>();
                const bool ok=script_weapon_fx->world_vfx().explode(
                    position,radius,intensity);
                return ok?std::string("true"):std::string("false");
            });
        runtime.bind("engine.vfx.fire","start",
            [this](std::string_view json) {
                const auto args=script_args(json);
                if(args.size()!=5 || !preview || !graphics)
                    throw std::invalid_argument(
                        "vfx.fire.start(x,y,z,radius,lifetime)");
                const Vector3 position{
                    static_cast<float>(script_number(args[0])),
                    static_cast<float>(script_number(args[1])),
                    static_cast<float>(script_number(args[2]))};
                const float radius=static_cast<float>(script_number(args[3]));
                const float lifetime=static_cast<float>(script_number(args[4]));
                if(!script_weapon_fx)
                    script_weapon_fx=std::make_unique<FpsWeaponEffects>();
                return std::to_string(script_weapon_fx->world_vfx().ignite(
                    position,radius,lifetime));
            });
        runtime.bind("engine.vfx.fire","stop",
            [this](std::string_view json) {
                const auto args=script_args(json);
                if(args.size()!=1 || !preview || !script_weapon_fx)
                    return std::string("false");
                const auto index=script_index(args[0]);
                return script_weapon_fx->world_vfx().extinguish(index)?
                    std::string("true"):std::string("false");
            });
        runtime.bind("engine.vfx.weather","configure",
            [this](std::string_view json) {
                const auto args=script_args(json);
                if(args.size()!=2 || !preview || !graphics)
                    throw std::invalid_argument(
                        "vfx.weather.configure(type,intensity)");
                const auto type=args[0]=="rain"?vfx::WeatherSystem::Type::rain:
                    args[0]=="snow"?vfx::WeatherSystem::Type::snow:
                    args[0]=="clear"?vfx::WeatherSystem::Type::clear:
                        throw std::invalid_argument("Invalid weather type");
                const float intensity=static_cast<float>(script_number(args[1]));
                if(!script_weapon_fx)
                    script_weapon_fx=std::make_unique<FpsWeaponEffects>();
                script_weapon_fx->world_vfx().precipitation(type,intensity);
                return std::string("true");
            });
        runtime.bind("engine.vfx.weather","state",
            [this](std::string_view json) {
                if(!script_args(json).empty())
                    throw std::invalid_argument("vfx.weather.state()");
                if(!script_weapon_fx)return std::string(
                    "{\"type\":\"clear\",\"intensity\":0}");
                auto const& w=script_weapon_fx->world_vfx().weather();
                auto const name=w.type()==vfx::WeatherSystem::Type::rain?
                    "rain":w.type()==vfx::WeatherSystem::Type::snow?
                    "snow":"clear";
                return std::string("{\"type\":\"")+name+
                    "\",\"intensity\":"+std::to_string(w.intensity())+"}";
            });
        runtime.bind("engine.vfx.decals","add",
            [this](std::string_view json) {
                const auto args=script_args(json);
                if(args.size()!=10 || !preview || !graphics)
                    throw std::invalid_argument(
                        "vfx.decals.add(x,y,z,nx,ny,nz,width,height,life,material)");
                auto vec=[&](unsigned at) {
                    return Vector3{
                        static_cast<float>(script_number(args[at])),
                        static_cast<float>(script_number(args[at+1])),
                        static_cast<float>(script_number(args[at+2]))};
                };
                const auto material=script_number(args[9]);
                if(material<0 || material>8 || std::floor(material)!=material)
                    throw std::invalid_argument("Physical decal material 0..8");
                if(!script_weapon_fx)
                    script_weapon_fx=std::make_unique<FpsWeaponEffects>();
                return std::to_string(script_weapon_fx->decals().add(
                    vec(0),vec(3),
                    static_cast<float>(script_number(args[6])),
                    static_cast<float>(script_number(args[7])),
                    static_cast<float>(script_number(args[8])),
                    static_cast<std::uint32_t>(material)));
            });
        runtime.bind("engine.vfx.decals","remove",
            [this](std::string_view json) {
                const auto args=script_args(json);
                if(args.size()!=1 || !preview || !script_weapon_fx)
                    return std::string("false");
                return script_weapon_fx->decals().erase(
                    script_index(args[0]))?
                    std::string("true"):std::string("false");
            });
        // Drain animation foot-plant events on the simulation thread. A
        // second physical query verifies the real material and precise point.
        runtime.bind("engine.vfx.particles","sandContacts",
            [this](std::string_view json) {
                const auto args=script_args(json);
                if((args.size()!=1&&args.size()!=7) || !preview || !graphics)return std::string("[]");
                const float speed=std::clamp(float(script_number(args[0])),0.f,12.f);
                auto const actor=preview->controlled_index();
                auto events=preview->drain_foot_plants();
                bool estimated=false;
                if(args.size()==7&&actor&&events.empty()&&*actor<preview->scene().objects.size()) {
                    const Vector3 p{float(script_number(args[1])),
                        float(script_number(args[2])),float(script_number(args[3]))};
                    const Vector3 forward{float(script_number(args[4])),0.f,float(script_number(args[5]))};
                    const auto origin=preview->scene().objects[*actor].position;
                    if(p.valid()&&forward.valid()&&forward.magnitude()>.5f&&
                       (p-origin).magnitude()<.75f) {
                        events.push_back({*actor,p,{0,1,0},forward,script_number(args[6])!=0});
                        estimated=true;
                    }
                }
                std::string result="[";
                unsigned count=0;
                for(auto const& e:events) {
                    if(!actor||e.actor!=*actor||speed<.15f)continue;
                    const auto from=e.position+Vector3{0,estimated?.45f:.22f,0};
                    const auto to=e.position-Vector3{0,estimated?.55f:.20f,0};
                    constexpr float radius=.018f;
                    const auto hit=preview->sweep_sphere(from,to,radius,*actor);
                    if(!hit||hit->normal.y<.45f||
                       (hit->material_id!=physics_surface::sand && hit->material_id!=physics_surface::sand_compact))continue;
                    const auto p=from+(to-from)*hit->fraction-hit->normal*radius;
                    if(!script_weapon_fx)
                        script_weapon_fx=std::make_unique<FpsWeaponEffects>();
                    auto& fx=*script_weapon_fx;
                    const auto id=fx.decals().add_footprint(p,hit->normal,e.forward,e.left,220.f);
                    auto& pool=fx.world_vfx().pool();
                    const bool compact=hit->material_id==physics_surface::sand_compact;
                    const unsigned dust=unsigned(std::clamp((5.f+speed*2.1f)*(compact?.55f:1.f),3.f,23.f));
                    const auto forward=e.forward;
                    for(unsigned i=0;i<dust;++i) {
                        const auto seed=std::uint32_t(id*2654435761ull+i*7919u);
                        const float a=(vfx::noise(seed)+1.f)*3.14159265f;
                        const float power=.25f+.13f*speed;
                        vfx::Particle part;
                        const bool grain=i%3==0;
                        part.kind=vfx::ParticleKind::dust;
                        part.seed=seed;
                        part.position=p+hit->normal*.045f;
                        part.velocity={std::cos(a)*power-forward.x*.15f*speed,
                            .20f+power*(.5f+.4f*vfx::noise(seed+1)),
                            std::sin(a)*power-forward.z*.15f*speed};
                        part.size=grain?.009f:.035f+.04f*power;
                        part.lifetime=grain?.28f:.65f+.16f*power;
                        part.gravity=grain?7.0f:.55f;
                        part.damping=grain?1.7f:3.5f;
                        part.turbulence=grain?.04f:.18f;
                        pool.spawn(part);
                    }
                    if(count++)result+=",";
                    result+="{\"x\":"+std::to_string(p.x)+
                        ",\"y\":"+std::to_string(p.y)+
                        ",\"z\":"+std::to_string(p.z)+
                        ",\"left\":"+(e.left?"true":"false")+
                        ",\"id\":"+std::to_string(id)+
                        ",\"surface\":\""+std::string(physics_surface::name(hit->material_id))+"\""+
                        ",\"estimated\":"+(estimated?"true":"false")+"}";
                }
                return result+"]";
            });
        runtime.bind("engine.vfx.particles","stats",
            [this](std::string_view json) {
                if(!script_args(json).empty())
                    throw std::invalid_argument("vfx.particles.stats()");
                const auto count=script_weapon_fx?
                    script_weapon_fx->world_vfx().pool().particles().size():0;
                const auto decals=script_weapon_fx?
                    script_weapon_fx->decals().decals().size():0;
                const auto collisions=script_weapon_fx?
                    script_weapon_fx->world_vfx().pool().stats().collided:0;
                return std::string("{\"backend\":\"cpu-swept-physics\",")+
                    "\"particles\":"+std::to_string(count)+
                    ",\"decals\":"+std::to_string(decals)+",\"collisions\":"+std::to_string(collisions)+"}";
            });
        // Runtime VFX is independent of physics and shared across weapons.
        // Scripted weapons specify the exact world muzzle transform; the
        // physics shell uses a separate engine-side Prefab API.
        runtime.bind("engine.weaponfx.effects","emitShot",
            [this](std::string_view json) {
                auto const args=script_args(json);
                if(args.size()!=6 || !preview || !graphics)
                    throw std::invalid_argument(
                        "weaponfx.emitShot(mx,my,mz,dx,dy,dz)");
                Vector3 const muzzle{
                    static_cast<float>(script_number(args[0])),
                    static_cast<float>(script_number(args[1])),
                    static_cast<float>(script_number(args[2]))};
                Vector3 const direction{
                    static_cast<float>(script_number(args[3])),
                    static_cast<float>(script_number(args[4])),
                    static_cast<float>(script_number(args[5]))};
                if(!muzzle.valid() || !direction.valid() ||
                   direction.magnitude()<.5f || direction.magnitude()>2.f)
                    throw std::invalid_argument("Invalid muzzle flash vectors");
                if(!script_weapon_fx)
                    script_weapon_fx=std::make_unique<FpsWeaponEffects>();
                const bool emitted=script_weapon_fx->emit_at(muzzle,direction);
                if(std::getenv("NORTHSTARCPP_QA_WEAPON_TRACE"))
                    northstarcpp::diagnostics::console::logf(
                        "[WEAPON FX TRACE] flash emitted=%d muzzle=(%.4f %.4f %.4f)"
                        " barrel=(%.3f %.3f %.3f)\n",
                        int(emitted),muzzle.x,muzzle.y,muzzle.z,
                        direction.x,direction.y,direction.z);
                return emitted?std::string("true"):std::string("false");
            });
        // Ballistics has already resolved the collision. These routes only
        // enqueue cosmetic particles; never retrace or mutate a physics body.
        runtime.bind("engine.weaponfx.effects","emitImpact",
            [this](std::string_view json) {
                const auto args=script_args(json);
                if(args.size()!=10 || !preview || !graphics)
                    throw std::invalid_argument(
                        "weaponfx.emitImpact(px,py,pz,nx,ny,nz,dx,dy,dz,surface)");
                auto vector=[&](unsigned index) {
                    return Vector3{
                        static_cast<float>(script_number(args[index])),
                        static_cast<float>(script_number(args[index+1])),
                        static_cast<float>(script_number(args[index+2]))};
                };
                const auto position=vector(0);
                const auto normal=vector(3);
                const auto incoming=vector(6);
                auto const& key=args[9];
                WeaponImpactSurface surface{};
                if(key=="unknown")surface=WeaponImpactSurface::unknown;
                else if(key=="metal")surface=WeaponImpactSurface::metal;
                else if(key=="concrete")surface=WeaponImpactSurface::concrete;
                else if(key=="wood")surface=WeaponImpactSurface::wood;
                else if(key=="soil")surface=WeaponImpactSurface::soil;
                else if(key=="glass")surface=WeaponImpactSurface::glass;
                else if(key=="organic")surface=WeaponImpactSurface::organic;
                else throw std::invalid_argument("Unknown impact surface");
                if(!script_weapon_fx)
                    script_weapon_fx=std::make_unique<FpsWeaponEffects>();
                return script_weapon_fx->emit_impact(
                    position,normal,incoming,surface)?
                    std::string("true"):std::string("false");
            });
        runtime.bind("engine.weaponfx.effects","emitTracer",
            [this](std::string_view json) {
                const auto args=script_args(json);
                if(args.size()!=6 || !preview || !graphics)
                    throw std::invalid_argument(
                        "weaponfx.emitTracer(ax,ay,az,bx,by,bz)");
                auto vector=[&](unsigned index) {
                    return Vector3{
                        static_cast<float>(script_number(args[index])),
                        static_cast<float>(script_number(args[index+1])),
                        static_cast<float>(script_number(args[index+2]))};
                };
                if(!script_weapon_fx)
                    script_weapon_fx=std::make_unique<FpsWeaponEffects>();
                return script_weapon_fx->emit_tracer(vector(0),vector(3))?
                    std::string("true"):std::string("false");
            });
        // Provider-neutral physics contact stream. The provider reports
        // Begin/End with scene indices; UINT32_MAX represents native ground.
        runtime.bind("engine.physics.contacts","pollContacts",
            [this](std::string_view json) {
                auto const args=script_args(json);
                if(args.size()!=1 || !preview)
                    throw std::invalid_argument("physics.pollContacts(max=256)");
                const auto max=script_index(args[0]);
                if(max>256)throw std::out_of_range("Physics event batch exceeds 256");
                const auto contacts=preview->poll_collision_events(max);
                std::string result="[";
                bool first=true;
                for(auto const& c:contacts) {
                    if(!first)result+=',';
                    first=false;
                    const auto idx=[](std::uint32_t v) {
                        return v==UINT32_MAX ? std::string("-1"):
                            std::to_string(v);
                    };
                    result+="{\"first\":"+idx(c.first_index)+
                        ",\"second\":"+idx(c.second_index)+
                        ",\"phase\":"+std::to_string(c.phase)+
                        ",\"response\":"+std::to_string(c.response)+"}";
                }
                return result+"]";
            });
        runtime.bind("engine.physics.bodies","setBodyMaterial",
            [this](std::string_view json) {
                const auto args=script_args(json);
                if(args.size()!=3 || !preview)
                    throw std::invalid_argument(
                        "physics.setBodyMaterial(index,friction,restitution)");
                const auto index=script_index(args[0]);
                const auto friction=static_cast<float>(script_number(args[1]));
                const auto restitution=static_cast<float>(script_number(args[2]));
                return preview->set_body_material(index,friction,restitution)?
                    std::string("true"):std::string("false");
            });
        runtime.bind("engine.physics.bodies","applyImpulse",
            [this](std::string_view json) {
                auto args=script_args(json);
                if (args.size()!=4 || !preview)
                    throw std::invalid_argument("applyImpulse(index,x,y,z)");
                auto const index=script_index(args[0]);
                if (index>=preview->scene().objects.size())
                    throw std::out_of_range("Invalid scene object index");
                preview->apply_impulse(index,{
                    static_cast<float>(script_number(args[1])),
                    static_cast<float>(script_number(args[2])),
                    static_cast<float>(script_number(args[3]))});
                return std::string("null");
            });
        runtime.bind("engine.physics.bodies","startRagdoll",
            [this](std::string_view json) {
                const auto args=script_args(json);
                if(args.size()!=1 ||!preview)
                    throw std::invalid_argument("startRagdoll(entityId)");
                const auto id=script_number(args[0]);
                if(!std::isfinite(id) ||id<1 ||id>9007199254740991.0 ||
                   std::floor(id)!=id)
                    throw std::invalid_argument("Invalid ragdoll entity ID");
                return preview->request_ragdoll(
                    static_cast<std::uint64_t>(id))?"true":"false";
            });
        runtime.bind("engine.physics.bodies","getUpRagdoll",
            [this](std::string_view json) {
                const auto args=script_args(json);
                if(args.size()!=1 ||!preview)
                    throw std::invalid_argument("getUpRagdoll(entityId)");
                const auto id=script_number(args[0]);
                if(!std::isfinite(id) ||id<1 ||id>9007199254740991.0 ||
                   std::floor(id)!=id)
                    throw std::invalid_argument("Invalid ragdoll entity ID");
                return preview->request_ragdoll_getup(
                    static_cast<std::uint64_t>(id))?"true":"false";
            });
        runtime.bind("engine.physics.bodies","ragdollState",
            [this](std::string_view json) {
                const auto args=script_args(json);
                if(args.size()!=1 ||!preview)
                    throw std::invalid_argument("ragdollState(entityId)");
                const auto id=script_number(args[0]);
                if(!std::isfinite(id) ||id<1 ||id>9007199254740991.0 ||
                   std::floor(id)!=id)
                    throw std::invalid_argument("Invalid ragdoll entity ID");
                const auto actor=static_cast<std::uint64_t>(id);
                return std::string("{\"requested\":")+
                    (preview->ragdoll_requested(actor)?"true":"false")+
                    ",\"active\":"+
                    (preview->ragdoll_motor_suspended(actor)?"true":"false")+
                    ",\"getupRequested\":"+
                    (preview->ragdoll_getup_requested(actor)?"true":"false")+"}";
            });
}
} // namespace northstarcpp::window_app_internal

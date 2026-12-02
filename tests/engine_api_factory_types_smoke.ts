// Compile-time public SDK contract for all project types.
import {API, EngineAPI, Factory, WeaponProfile, Vector3, Entity, VehicleHandle,
        WeaponController, PhysicsHit, Script, EntityScript, AuthoredEntityHandle,
        ScriptOwner} from "@northstar/engine";

const singleton: EngineAPI = API;
const spawnPoint: Vector3 = {x:1,y:2,z:3};
const entity: Entity = Factory.entity({name:"Crate",position:spawnPoint});
entity.setPosition({x:0,y:1,z:0});
const fromGeneric: Entity = Factory.create("entity",{position:spawnPoint});
const existing = Factory.existing("Authored",false);
if(existing?.alive) existing.setPosition(spawnPoint);
const bus = Factory.prefab("prefabs/bus.nprefab",{position:spawnPoint});
const drive: VehicleHandle = Factory.vehicle(bus.root.index);
drive.drive({throttle:0.2,brake:0.1});
drive.navigate({x:10,z:20,speed:12});
const cv = Factory.camera({initialMode:"third_person"});
cv.setMode("first_person");
const sphereHit = API.collision.traceSphere(spawnPoint,{x:3,y:2,z:4});
const hit: PhysicsHit | undefined = sphereHit?.hit;
const audioVoice: number | void = API.audio.play({
    asset:"audio/robots/voice.nac",clip:"greeting",gain:0.75
});
const vfxResult: boolean = API.particles.tryEmit("world.dust",{position:spawnPoint});
const recoil = API.weaponEffects.kick({pitchRadians:0.04,recoverySeconds:0.3});
const profile: WeaponProfile = {
    enabled:true,prefab:"prefabs/weapon.nprefab",
    grip:{bone:"hand"},position:spawnPoint,
    muzzleLocal:spawnPoint,ejectionLocal:spawnPoint,
    magazineSize:12,reserveAmmo:0,roundsPerSecond:5,reloadSeconds:1.2,
    range:80,sweepRadius:0.01,fireMode:"semi"
};
const weapon: WeaponController = Factory.weapon({
    profile:()=>profile,controls:()=>({trigger:false,reload:false}),
    aim:()=>({mode:"barrel"})
});
weapon.fire();
const extension = Factory.register("project.test",(_descriptor,api)=>api.entity);
extension.dispose();
API.camera.lookAt("track",spawnPoint,{x:0,y:0,z:0});
// Declarative creation preserves the concrete subclass, just like direct factories.
class ProjectScript extends Script {
    projectValue(): number { return 42; }
}
class ProjectEntityScript extends EntityScript {
    actorValue(): number { return this.entity.index; }
}
const typedScript: ProjectScript = Factory.create("script",{Type:ProjectScript});
const typedActor: ProjectEntityScript = Factory.create("entityScript",{
    Type:ProjectEntityScript,entity
});
const directActor: ProjectEntityScript = Factory.entityScript(ProjectEntityScript,entity);
const scriptValue: number = typedScript.projectValue();
const actorValue: number = typedActor.actorValue();
const extensionResult: unknown = Factory.create("project.test",{});
void [singleton,entity,fromGeneric,hit,audioVoice,vfxResult,recoil,weapon,
    typedScript,typedActor,directActor,scriptValue,actorValue,extensionResult];

// Factory passes a single options object; concrete constructors own its shape.
class SpeedScript extends Script {
    readonly speed:number;
    constructor(options:{speed:number;label?:string}) {
        super();
        this.speed=options.speed;
    }
}
class MovingActor extends EntityScript {
    readonly speed:number;
    constructor(options:{entity:Entity | AuthoredEntityHandle;
        owner?:ScriptOwner;speed:number}) {
        super(options);
        this.speed=options.speed;
    }
}
class NoOptionsScript extends Script {
    constructor() { super(); }
}
const directSpeed:SpeedScript = Factory.script(SpeedScript,{speed:3});
const genericSpeed:SpeedScript = Factory.create("script",{
    Type:SpeedScript,options:{speed:4,label:"patrol"}
});
const directMoving:MovingActor = Factory.entityScript(MovingActor,entity,{speed:2});
const genericMoving:MovingActor = Factory.create("entityScript",{
    Type:MovingActor,entity,options:{speed:5}
});
const noOptions:NoOptionsScript = Factory.script(NoOptionsScript);
const genericNoOptions:NoOptionsScript = Factory.create("script",{Type:NoOptionsScript});
// Editors may choose a recipe at runtime; that result must remain unknown.
const dynamicKind:string = Factory.kinds()[0] ?? "entity";
const dynamicResult:unknown = Factory.create(dynamicKind,{});
void [directSpeed,genericSpeed,directMoving,genericMoving,noOptions,
    genericNoOptions,dynamicResult];
const releaseClock:()=>boolean = API.time.attach();
const clockReleased:boolean = releaseClock();
API.time.release();
API.time.detach();
const unsubscribeEvent:()=>boolean = API.events.on("sample",()=>{});
const unsubscribeOnce:()=>boolean = API.events.once("sample",()=>{});
void [clockReleased,unsubscribeEvent,unsubscribeOnce];

// @ts-expect-error required constructor options cannot be omitted
Factory.script(SpeedScript);
// @ts-expect-error constructor-owned option values retain their types
Factory.script(SpeedScript,{speed:"fast"});
// @ts-expect-error misspelled custom options do not silently pass through a record
Factory.script(SpeedScript,{speeed:3});
// @ts-expect-error required options apply to declarative script creation too
Factory.create("script",{Type:SpeedScript});
// @ts-expect-error invalid built-in descriptors cannot use the dynamic fallback
Factory.create("script",{Type:SpeedScript,options:{speed:"fast"}});
// @ts-expect-error missing Type cannot use the dynamic fallback
Factory.create("script",{});
// @ts-expect-error entity injection does not supply required custom speed
Factory.entityScript(MovingActor,entity);
// @ts-expect-error entity-script constructor options retain value types
Factory.entityScript(MovingActor,entity,{speed:"fast"});
// @ts-expect-error entity is supplied by the separate factory argument
Factory.entityScript(MovingActor,entity,{speed:3,entity});
// @ts-expect-error declarative entity scripts also require custom options
Factory.create("entityScript",{Type:MovingActor,entity});
// @ts-expect-error missing entity cannot use the dynamic fallback
Factory.create("entityScript",{Type:MovingActor,options:{speed:3}});
// @ts-expect-error bad built-in vehicle descriptors must be rejected
Factory.create("vehicle","not-an-index");
// @ts-expect-error built-in scene descriptor fields remain checked
Factory.create("entity",{name:"Invalid",mass:"heavy"});

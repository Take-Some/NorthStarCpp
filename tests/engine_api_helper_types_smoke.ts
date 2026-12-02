// Compile-only contracts for returned/nested helpers and advanced SDK hooks.
import {API, Endorphin, Factory, PlayerCharacterVisual, PlayerInventory, UI,
    VFX, WeaponController, WeaponEffects, WeaponInventory} from "@northstar/engine";
import type {EntityRootHandle, EndorphinState, ImpactSurface, PhysicsHit,
    PrefabInstance, UiNode, UIRootConstructor, UiShaderMaterialBinding,
    UIShaderMaterialBinding, UiShaderMaterialDefinition, Vector3, VFXDecals,
    VFXExplosions, VFXFire, VFXParticles, VFXWeather,
    WeaponHolder} from "@northstar/engine";

const position:Vector3 = {x:0,y:1,z:0};
const prefab:PrefabInstance = Factory.prefab("prefabs/actor.nprefab");
const rootHandle:EntityRootHandle = prefab;
const removed:number = prefab.destroy();

const explosions:VFXExplosions = VFX.explosions;
const fire:VFXFire = API.VFX.fire;
const weather:VFXWeather = VFX.weather;
const decals:VFXDecals = VFX.decals;
const particles:VFXParticles = VFX.particles;
const exploded:boolean = explosions.emit({position,radius:2});
const flame:number = fire.start({position,lifetime:10});
const stopped:boolean = fire.stop(flame);
const configured:boolean = weather.configure({type:"rain",intensity:0.5});
weather.configure();
const precipitation:"clear"|"rain"|"snow" = weather.state().type;
const decal:number = decals.add({position,normal:{x:0,y:1,z:0}});
decals.remove(decal);
const particleCount:number = particles.stats().particles;

const motion = new Endorphin();
motion.land();
motion.land({impactSpeed:4,fallDistance:1.5});
const canProbe:boolean = Endorphin.canProbe();
const supported:boolean = Endorphin.probeSupport(position,0);
Endorphin.probeSupport(position);
const label:string = Endorphin.animationLabel("landingHard",{landingHard:"heavy"});
Endorphin.animationLabel("walk");
Endorphin.animationLabel("idle",null);
const sample = motion.sample(position,1/60);
const state:EndorphinState = sample.state;
const travelHeading:number = sample.travelHeading;
if(sample.phase === "braking") {
    const speed:number = sample.speed;
    void speed;
}

const visual = new PlayerCharacterVisual();
const holder:EntityRootHandle|null = visual.holder;
const weaponHolder:WeaponHolder|null = holder;
// An authored visual has no prefab ownership or destroy() promise.
const weapon = Factory.weapon({holder:()=>visual.holder});
const inventory = new WeaponInventory({holder:()=>visual.holder});
const active:WeaponController|null = WeaponController.activePlayer;
active?.fire();

const hit:PhysicsHit = {index:3,fraction:0.5,materialId:7};
const surface:ImpactSurface|null = WeaponEffects.surfaceFromHit(hit);
WeaponEffects.surfaceFromHit({surface:"metal"});
WeaponEffects.surfaceFromHit({materialId:7});
WeaponEffects.surfaceFromHit(null);
WeaponEffects.surfaceFromHit();

declare const RootType:UIRootConstructor;
UI.registerRoot(RootType);
const root = UI.createRoot("status");
const elements:UiNode[] = [{id:"heading",type:"text",props:{text:"Ready"}}];
const rendered:ReturnType<typeof UI.mount> = UI.render(elements);
const released:boolean = UI.releaseAssetRoot(root);
const definitions:readonly UiShaderMaterialDefinition[] = [
    {id:"heading",effect:"glow",strength:0.5}
];
// Inference must use the one canonical signature, including readonly input arrays.
const reflectedDefinitions:Parameters<typeof UI.bindShaderMaterials>[2] = definitions;
const materialBinding = UI.bindShaderMaterials(root,"heading",reflectedDefinitions);
const canonicalBinding:Readonly<UiShaderMaterialBinding> = materialBinding;
const legacyBinding:Readonly<UIShaderMaterialBinding> = materialBinding;
const chainedBinding:typeof materialBinding = materialBinding.set("heading",{opacity:0.5});
const boundMaterials:number = materialBinding.count;
const owner = new PlayerInventory();
owner._bindWeaponEquipment(inventory);
owner._releaseWeaponEquipment(inventory);

// Type-only helper shapes must not create nonexistent named runtime exports.
type RuntimeExports = typeof import("@northstar/engine");
declare const runtime:RuntimeExports;
// @ts-expect-error prefab instances are returned by factories, not exported constructors
runtime.PrefabInstance;
// @ts-expect-error use VFX.explosions at runtime
runtime.VFXExplosions;
// @ts-expect-error use VFX.fire at runtime
runtime.VFXFire;
// @ts-expect-error use VFX.weather at runtime
runtime.VFXWeather;
// @ts-expect-error use VFX.decals at runtime
runtime.VFXDecals;
// @ts-expect-error use VFX.particles at runtime
runtime.VFXParticles;
// @ts-expect-error a holder for an authored visual does not own entity destruction
holder?.destroy();
// @ts-expect-error activePlayer is a getter owned by the controller lifecycle
WeaponController.activePlayer = weapon;
// @ts-expect-error the visual owns its current holder
visual.holder = rootHandle;
// @ts-expect-error only recognized states can be mapped to animation labels
Endorphin.animationLabel("flying");
// @ts-expect-error authored labels are strings
Endorphin.animationLabel("walk",{walking:4});
// @ts-expect-error landing measurements are numbers
motion.land({impactSpeed:"hard"});
// @ts-expect-error support probes need a vector
Endorphin.probeSupport("ground",0);
// @ts-expect-error scene indices are numbers
Endorphin.probeSupport(position,"actor");
// @ts-expect-error surface metadata preserves numeric material IDs
WeaponEffects.surfaceFromHit({materialId:"water"});
// @ts-expect-error water can intentionally suppress the dry impact surface
const alwaysSurface:ImpactSurface = WeaponEffects.surfaceFromHit(hit);
// @ts-expect-error registered roots must fulfill the authoring-root contract
UI.registerRoot(class MissingRootMethods {});
// @ts-expect-error the compatibility renderer still accepts typed document nodes
UI.render([{id:"bad",type:"unsupported"}]);
// @ts-expect-error cleanup tracks actual UI roots
UI.releaseAssetRoot({});
// @ts-expect-error inventory coordination requires weapon equipment
owner._bindWeaponEquipment({});
// @ts-expect-error VFX options retain vector validation at the type boundary
fire.start({position:"origin"});
// @ts-expect-error weather kinds remain bounded
weather.configure({type:"hail"});
// @ts-expect-error nested VFX providers are read-only namespace properties
VFX.fire = fire;
// @ts-expect-error the native binding exposes a read-only count
materialBinding.count = 4;
// @ts-expect-error material selector IDs are chosen at bind time
materialBinding.set("heading",{id:"renamed"});

void [removed,exploded,stopped,configured,precipitation,particleCount,canProbe,
    supported,label,state,travelHeading,weaponHolder,active,surface,rendered,released,
    canonicalBinding,legacyBinding,chainedBinding,boundMaterials];

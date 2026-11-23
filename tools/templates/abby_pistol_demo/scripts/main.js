// Abby demo: project owns character presentation and target rules.
// All weapon operations are implemented by the common engine WeaponController.
import { API, Engine, Script, Factory, Player, Scene, Input, Camera, Logger, UI, WeaponEffects, PickupSystem, Events, PlayerCharacterVisual } from "@northstar/engine";

// Character visuals are optional and never implement player possession.
// Any script can instantiate prefab assets independently of this controller.
// Only author project-specific hit reactions here. Ammunition, firing,
// YCD fire/reload playback, physical casings, VFX and camera recoil are
// implemented by the replaceable root @northstar/engine weapon service.
// The world owns daylight, clouds and celestial motion via the shared API.
// No per-level Vulkan/D3D12 workaround or second skydome entity.
API.render.sky.configure({
    enabled:true,
    timeOfDay:17.5,
    dayLengthSeconds:1800,
    latitudeDegrees:42,
    dayOfYear:172,
    cloudCoverage:.42,
    cloudSpeed:.025,
    sun:true,moon:true,stars:true,clouds:true
});
const character=Factory.script(PlayerCharacterVisual);

// Screen-space crosshair belongs to the project HUD, not to a world entity
// or a weapon muzzle. A single root provides a tiny light dot with a dark
// outline so it stays readable against both night scenes and bright skies.
class CenterDotCrosshair extends Script {
    #root=null;
    #width=0;
    #height=0;
    #elapsed=0;
    #warned=false;

    #sync() {
        if(!Player.hasPawn || Player.paused) {
            this.#root?.unmount();
            return;
        }
        // The legacy D3D11 renderer exposes no GPU UI compositor. Mounting
        // any screen document there aborts the first frame. The demo's native
        // HUD is intentionally GPU-only; keep gameplay functional on D3D11.
        let provider=null;
        try{provider=API.render.provider.name();}catch(_){/* Optional GPU provider. */}
        if(typeof provider==="string" &&
           /^(d3d11|direct3d\s*11)$/i.test(provider.trim())) {
            this.#root?.unmount();
            return;
        }
        // Game viewport pixel bounds, not the full desktop/editor dimensions.
        const size=UI.viewportSize();
        const width=size?.width, height=size?.height;
        if(!Number.isSafeInteger(width) || !Number.isSafeInteger(height) ||
           width<16 || height<16) {
            this.#root?.unmount();
            return;
        }
        try {
            if(!this.#root) {
                this.#root=UI.createRoot("crosshair");
                this.#root.batch(root=>{
                    root.panel("outline",{
                        x:Math.floor((width-6)/2), y:Math.floor((height-6)/2),
                        width:6, height:6, padding:0, gap:0,
                        background:"#090c10d9"
                    });
                    root.panel("dot",{
                        x:Math.floor((width-4)/2), y:Math.floor((height-4)/2),
                        width:4, height:4, padding:0, gap:0,
                        background:"#f8f9f8ff"
                    });
                });
                this.#width=width;
                this.#height=height;
            } else if(width!==this.#width || height!==this.#height) {
                // Atomic reposition: one engine.ui submission on resize.
                this.#root.batch(root=>{
                    root.set("outline",{
                        x:Math.floor((width-6)/2), y:Math.floor((height-6)/2)
                    });
                    root.set("dot",{
                        x:Math.floor((width-4)/2), y:Math.floor((height-4)/2)
                    });
                });
                this.#width=width;
                this.#height=height;
            }
            this.#root.mount();
        } catch(error) {
            if(!this.#warned) {
                this.#warned=true;
                Logger.warn("[AbbyPistolDemo] Crosshair UI: "+String(error));
            }
        }
    }

    start() {
        this.#elapsed=0;
        this.#sync();
    }
    update(dt) {
        // Pause/Unpossess immediately hides the HUD without throttling.
        if(!Player.hasPawn || Player.paused) {
            this.#root?.unmount();
            this.#elapsed=0;
            return;
        }
        this.#elapsed+=Number.isFinite(dt)&&dt>0?Math.min(dt,.5):0;
        if(!this.#root?.mounted || this.#elapsed>=.10) {
            this.#elapsed=0;
            this.#sync();
        }
    }
    stop() {
        this.#root?.dispose();
        this.#root=null;
        this.#width=this.#height=this.#elapsed=0;
        this.#warned=false;
    }
    onDestroy() {this.stop();}
}
Factory.script(CenterDotCrosshair);

// The authored gun is initially a WORLD PICKUP, not player equipment.
// PickupSystem owns streaming, proximity, interaction and despawning.
// Player.inventory owns the acquired item; Engine.Weapon only executes it.
class PistolWorldPickup extends Script {
    #pickups=null;
    #owner=null;
    #releaseHit=null;
    #placed=false;

    #setup() {
        if(this.#placed || !Player.hasPawn)return;
        const pawn=Scene.findPawn();
        if(!pawn || !Number.isFinite(pawn.position?.x))return;

        const id="demo.pistol";
        if(!Engine.Weapon.get(id))
            Engine.Weapon.register(id,{
                ...Player.config.weapon,
                worldPrefab:Player.config.weapon.prefab
            });
        this.#owner=Player.inventory;
        const weapons=this.#owner.weapons;
        this.#releaseHit=weapons.on("hit",({impact})=>{
            if(impact?.target?.name?.startsWith("Target "))
                Scene.setColor(impact.hit.index,0x67D6A6);
        });
        const pickup=new PickupSystem({
            inventory:this.#owner,
            collector:()=>Player.hasPawn?Scene.findPawn():null,
            interactKey:Player.config.interaction?.useKey??null,
            grant:reward=>{
                if(reward.kind!=="weapon" || reward.id!==id ||
                   reward.count!==1)return false;
                const instance=this.#owner.giveWeapon(id);
                try {
                    this.#owner.equipWeapon(instance.id);
                }catch(error) {
                    weapons.take(instance.id);
                    Logger.warn("[AbbyPistolDemo] Pickup equip: "+String(error));
                    return false;
                }
                Logger.info("[AbbyPistolDemo] Picked up pistol "+instance.id);
                return true;
            }
        });
        pickup.define("world.pistol",{
            name:"Pistol",mode:"interact",radius:2.3,
            lineOfSight:true,respawnSeconds:0,
            prefab:Player.config.weapon.prefab,
            rotation:{x:90,y:0,z:0},
            hint:"Подобрать",
            reward:{kind:"weapon",id,count:1}
        });
        pickup.place("range.pistol.start","world.pistol",{
            x:pawn.position.x+0.45,
            y:pawn.position.y+0.15,
            z:pawn.position.z+1.75
        });
        this.#pickups=pickup.install();
        this.#placed=true;
        Logger.info("[AbbyPistolDemo] Pistol on ground: press E to collect");
    }
    start() {this.#setup();}
    update(dt) {
        if(!this.#placed)this.#setup();
        if(this.#owner && !Player.paused &&
           Number.isFinite(dt) && dt>=0 && dt<=.5)
            this.#owner.weapons.update(dt);
    }
    stop() {
        this.#pickups?.dispose();
        this.#pickups=null;
        this.#releaseHit?.();
        this.#releaseHit=null;
        this.#owner?.dispose();
        this.#owner=null;
        this.#placed=false;
    }
    onDestroy() {this.stop();}
}
Factory.script(PistolWorldPickup);

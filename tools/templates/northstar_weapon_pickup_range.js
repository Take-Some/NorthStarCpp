// Independent from-scratch V8 gameplay entrypoint; project VFS only.
import { API, Engine, Script, Factory, Player, Scene, Input, Keys, Logger,
         UI, PickupSystem, PlayerCharacterVisual } from "@northstar/engine";
Logger.info("[WeaponRange] SCRIPT_EVALUATED: project VFS entry");
API.render.sky.configure({enabled:true,timeOfDay:15.6,
    dayLengthSeconds:1800,latitudeDegrees:42,dayOfYear:174,
    cloudCoverage:.3,cloudSpeed:.025,sun:true,moon:true,
    stars:true,clouds:true});
Factory.script(PlayerCharacterVisual);

class ScriptLifecycleProbe extends Script {
    #started=false;
    #root=null;
    start() {Logger.info("[WeaponRange] SCRIPT_START: lifecycle");}
    update() {
        if(!this.#started) {
            this.#started=true;
            Logger.info("[WeaponRange] SCRIPT_UPDATE: first tick");
        }
        if(Player.paused||!Player.hasPawn){this.#root?.unmount();return;}
        if(this.#root)return;
        try {
            const size=UI.viewportSize();
            if(!size||size.width<16||size.height<16)return;
            this.#root=UI.createRoot("scratchCrosshair");
            this.#root.batch(root=>{
                root.panel("border",{x:Math.floor((size.width-6)/2),
                    y:Math.floor((size.height-6)/2),
                    width:6,height:6,padding:0,background:"#070a0eda"});
                root.panel("center",{x:Math.floor((size.width-4)/2),
                    y:Math.floor((size.height-4)/2),
                    width:4,height:4,padding:0,background:"#f6f8ffff"});
            });
            this.#root.mount();
        }catch(error){
            Logger.warn("[WeaponRange] Crosshair optional: "+String(error));
            this.#root?.dispose();this.#root=null;
        }
    }
    stop(){this.#root?.dispose();this.#root=null;
           Logger.info("[WeaponRange] SCRIPT_STOP: lifecycle");}
    onDestroy(){this.stop();}
}
Factory.script(ScriptLifecycleProbe);


// Weapon range: project-owned pickup placement and scene target reactions.
// PickupSystem / PlayerInventory / WeaponController own spawn, ammo,
// real hitscan, physics, VFX, animations, reload and weapon attachment.
const WEAPON_IDS=Object.freeze({
    pistol:"range.pistol",rifle:"range.mini14"
});
const PLACEMENTS=Object.freeze([
    {type:"pistol",name:"spawn",x:0,z:-5.5},
    {type:"rifle",name:"east",x:6,z:-6},
    {type:"pistol",name:"west",x:-13,z:-15},
    {type:"rifle",name:"northwest",x:-15,z:5},
    {type:"pistol",name:"east",x:14,z:6},
    {type:"rifle",name:"northeast",x:13,z:16},
    {type:"pistol",name:"northwest",x:-12,z:16},
    {type:"rifle",name:"tower",x:2.5,z:21}
]);

class WeaponRangeDirector extends Script {
    #pickupSystem=null;
    #owner=null;
    #releaseHit=null;
    #started=false;
    #pressedOne=false;
    #pressedTwo=false;
    #message="Find a pistol or Mini-14, then press E to pick it up";

    #defineWeapons() {
        const pistol=Player.config.weapon;
        if(!pistol?.prefab)
            throw new Error("FPS playerConfig.js must define the pistol profile");
        if(!Engine.Weapon.get(WEAPON_IDS.pistol)) {
            Engine.Weapon.register(WEAPON_IDS.pistol,{
                ...pistol,
                displayName:"Pistol",
                worldPrefab:"prefabs/weapon/pistol.nprefab",
                fireMode:"semi"
            });
        }
        if(!Engine.Weapon.get(WEAPON_IDS.rifle)) {
            Engine.Weapon.register(WEAPON_IDS.rifle,{
                ...pistol,
                displayName:"Mini-14 Rifle",
                prefab:"prefabs/weapon/rifle_mini14.nprefab",
                worldPrefab:"prefabs/weapon/rifle_mini14.nprefab",
                audio:"audio/weapon/mini14/mini14.nac",
                fireCue:"fire_01",
                fireMode:"semi",
                magazineSize:20,initialAmmo:20,reserveAmmo:120,
                roundsPerSecond:6.5,reloadSeconds:2.4,
                damage:46,minimumDamage:20,
                damageFalloffStart:35,damageFalloffEnd:150,
                range:180,sweepRadius:0.055,
                casingType:"rifle",
                casingPrefab:"prefabs/weapon/rifle_shell.nprefab",
                recoil:{
                    ...pistol.recoil,
                    pitchRadians:0.013,recoverySeconds:0.22,
                    weaponBackMeters:0.050,
                    armImpulse:0.75
                },
                animations:{
                    dictionary:"animations/weapon/rifle_mini14/rifle_mini14.ycd",
                    idle:"idle",fire:"assault-fire",
                    reload:"assault-reload",empty:"empty-mini14"
                },
                // Authored model socket; first-person camera is not the gun.
                grip:{
                    ...pistol.grip,
                    aimDownSights:{
                        forward:.77,drop:.135,right:.08,armPitch:0
                    }
                },
                muzzleLocal:{x:0,y:.045,z:.87},
                ejectionLocal:{x:.04,y:.06,z:.18}
            });
        }
    }

    #grant(reward) {
        if(reward.kind!=="weapon" || reward.count!==1 ||
           !Object.values(WEAPON_IDS).includes(reward.id))
            return false;
        let item=null;
        try {
            item=this.#owner.giveWeapon(reward.id);
            this.#owner.equipWeapon(item.id);
            const type=reward.id===WEAPON_IDS.pistol?"pistol":"rifle";
            this.#message="Picked up "+(type==="pistol"?"Pistol":"Mini-14")+
                " — 1 pistol / 2 rifle";
            Logger.info("[WeaponRange] PICKED_UP "+type+
                " instance="+item.id);
            return true;
        } catch(error) {
            if(item) {
                try {this.#owner.weapons.take(item.id);}
                catch(_){}
            }
            Logger.warn("[WeaponRange] Pickup rejected: "+String(error));
            return false;
        }
    }

    #setup() {
        if(this.#started || !Player.hasPawn)return;
        const pawn=Scene.findPawn();
        if(!pawn || !Number.isFinite(pawn.position?.x))return;
        this.#defineWeapons();
        const inventory=Player.inventory;
        const weapons=inventory.weapons;
        const system=new PickupSystem({
            inventory,
            collector:()=>Player.hasPawn?Scene.findPawn():null,
            interactKey:Player.config.interaction?.useKey??null,
            grant:reward=>this.#grant(reward)
        });
        try {
            for(const type of ["pistol","rifle"]) {
                const pistol=type==="pistol";
                system.define("pickup."+type,{
                    name:pistol?"Pistol":"Mini-14 Rifle",
                    mode:"interact",radius:2.5,
                    lineOfSight:true,respawnSeconds:0,
                    prefab:pistol?"prefabs/weapon/pistol.nprefab":
                        "prefabs/weapon/rifle_mini14.nprefab",
                    mass:pistol?0.85:3.8,
                    rotation:{x:90,y:0,z:0},
                    hint:pistol?"Подобрать пистолет":"Подобрать винтовку",
                    reward:{kind:"weapon",id:WEAPON_IDS[type],count:1}
                });
            }
            for(const point of PLACEMENTS) {
                // Fixed authored locations within the arena: pickups do not
                // follow player after spawn and remain physical world props.
                system.place("range."+point.type+"."+point.name,
                    "pickup."+point.type,{x:point.x,y:.55,z:point.z});
            }
            this.#pickupSystem=system.install();
            this.#owner=inventory;
            this.#releaseHit=weapons.on("hit",({impact})=>{
                if(impact?.target?.name?.startsWith("Target ") &&
                   Number.isSafeInteger(impact?.hit?.index))
                    Scene.setColor(impact.hit.index,0x67D6A6);
            });
            this.#started=true;
            Logger.info("[WeaponRange] READY: 4 pistols, 4 Mini-14 rifles; E pickup, 1/2 select");
        }catch(error) {
            try{system.dispose();}catch(_){}
            throw error;
        }
    }

    #select(type) {
        if(!this.#owner)return;
        const weapons=this.#owner.weapons;
        const id=WEAPON_IDS[type];
        const entries=weapons.list().filter(x=>x.definitionId===id);
        if(entries.length===0) {
            this.#message="No "+type+" collected yet — explore the map";
            return;
        }
        const active=weapons.equipped;
        const selected=entries.find(x=>x.id===active)??entries[0];
        if(selected.id===active)return;
        try {
            this.#owner.equipWeapon(selected.id);
            this.#message="Equipped "+(type==="rifle"?"Mini-14":"Pistol");
            Logger.info("[WeaponRange] EQUIPPED "+type+" instance="+selected.id);
        }catch(error){
            this.#message="Weapon equip failed";
            Logger.warn("[WeaponRange] Select "+type+": "+String(error));
        }
    }

    #updateInput() {
        const first=Input.isDown(Keys.Digit1);
        const second=Input.isDown(Keys.Digit2);
        if(first&&!this.#pressedOne)this.#select("pistol");
        if(second&&!this.#pressedTwo)this.#select("rifle");
        this.#pressedOne=first;
        this.#pressedTwo=second;
    }

    start() {
        Logger.info("[WeaponRange] SCRIPT_START: director");
        this.#setup();
    }
    update(dt) {
        if(!this.#started)this.#setup();
        if(!this.#started||Player.paused)return;
        this.#updateInput();
        if(this.#owner && Number.isFinite(dt)&&dt>=0&&dt<=.5)
            this.#owner.weapons.update(dt);
    }
    stop() {
        Logger.info("[WeaponRange] SCRIPT_STOP: director");
        this.#pickupSystem?.dispose();this.#pickupSystem=null;
        this.#releaseHit?.();this.#releaseHit=null;
        this.#owner?.dispose();this.#owner=null;
        this.#started=false;this.#pressedOne=false;
        this.#pressedTwo=false;
    }
    onDestroy(){this.stop();}
}
Factory.script(WeaponRangeDirector);

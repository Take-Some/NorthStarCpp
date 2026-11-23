    // Equipment and persistent ammunition belong to the owning actor.
    // The existing WeaponController alone executes firing, physics, NAC,
    // recoil, socket attachment, YCD and particles.
    class WeaponInventory {
        #holder;
        #controls;
        #aim;
        #onHit;
        #playerDriven;
        #ownerInventory;
        #ownsInventory=false;
        #disposedItems=new Map();
        #disposedAmmo=new Map();
        get #items() {return PlayerInventoryStorage.get(this.#ownerInventory)?.weapons??
            this.#disposedItems;}
        set #items(value) {PlayerInventoryStorage.get(this.#ownerInventory).weapons=value;}
        #active=null;
        #controller=null;
        #listeners=new Map();
        #disposed=false;
        #serial=0;
        get #ammoPools() {return PlayerInventoryStorage.get(this.#ownerInventory)?.ammoPools??
            this.#disposedAmmo;}
        set #ammoPools(value) {PlayerInventoryStorage.get(this.#ownerInventory).ammoPools=value;}
        #revision=0;
        #ownerId="local";
        #lastRemoteRevision=-1;
        #visualAttachments=[];

        constructor({holder=null,controls=null,aim=null,onHit=null,
                     playerDriven=false,ownerId="local",inventory=null}={}) {
            for(const [key,value] of Object.entries({holder,controls,aim,onHit}))
                if(value!==null && typeof value!=="function")
                    throw new TypeError("WeaponInventory "+key+" must be a function");
            if(typeof playerDriven!=="boolean")
                throw new TypeError("WeaponInventory playerDriven must be boolean");
            if(typeof ownerId!=="string" ||
               !/^[A-Za-z][A-Za-z0-9_.:-]{0,95}$/.test(ownerId))
                throw new TypeError("WeaponInventory ownerId must be stable");
            this.#ownerId=ownerId;
            this.#holder=holder;
            this.#controls=controls;
            this.#aim=aim;
            this.#onHit=onHit;
            this.#playerDriven=playerDriven;
            if(inventory!==null && !(inventory instanceof PlayerInventory))
                throw new TypeError("Weapon equipment requires PlayerInventory");
            this.#ownsInventory=inventory===null;
            this.#ownerInventory=inventory??new PlayerInventory({
                ownerId,holder,controls,aim,onHit,playerDriven
            });
            if(this.#ownerInventory.ownerId!==ownerId)
                throw new Error("Weapon equipment ownerId mismatch");
            this.#ownerInventory._bindWeaponEquipment(this);
        }
        get inventory() {return this.#ownerInventory;}
        #assertActive() {
            if(this.#disposed)throw new Error("WeaponInventory is disposed");
        }
        #emit(event,data={}) {
            ++this.#revision;
            const payload=Object.freeze({event,weapon:this.#active,
                revision:this.#revision,ownerId:this.#ownerId,...data});
            const listeners=this.#listeners.get(event);
            if(listeners)for(const callback of [...listeners]) {
                try {callback(payload);}
                catch(error) {
                    if(typeof Logger!=="undefined" && Logger.warn)
                        Logger.warn("[engine.weapon] inventory event: "+String(error));
                }
            }
        }
        on(event,callback) {
            this.#assertActive();
            if(typeof event!=="string" || !event || typeof callback!=="function")
                throw new TypeError("Weapon inventory listener needs an event and callback");
            if(!this.#listeners.has(event))this.#listeners.set(event,new Set());
            const set=this.#listeners.get(event);
            set.add(callback);
            return ()=>set.delete(callback);
        }
        #entry(id) {
            const item=this.#items.get(id);
            if(!item)throw new RangeError("Weapon not in inventory: "+id);
            return item;
        }
        #snapshot(id,item) {
            const definition=Weapon.get(item.definitionId);
            const ammoType=definition?.ammoType??null;
            const reserve=ammoType?
                (this.#ammoPools.get(ammoType)??0):item.reserve;
            return Object.freeze({
                id,definitionId:item.definitionId,ammoType,
                ammo:item.ammo,reserveAmmo:reserve,
                components:Object.freeze([...item.components.entries()].map(
                    ([slot,installed])=>Object.freeze({
                        slot,id:installed.id,active:installed.active,
                        tint:installed.tint
                    }))),
                equipped:this.#active===id
            });
        }
        get equipped() {return this.#active;}
        get controller() {return this.#controller;}
        get disposed() {return this.#disposed;}
        get revision() {return this.#revision;}
        get ownerId() {return this.#ownerId;}
        ammo(type) {
            this.#assertActive();
            if(!Weapon.ammoType(type))
                throw new RangeError("Unknown ammo type: "+type);
            return this.#ammoPools.get(type)??0;
        }
        addAmmo(type,count) {
            this.#assertActive();
            const descriptor=Weapon.ammoType(type);
            if(!descriptor)throw new RangeError("Unknown ammo type: "+type);
            if(!Number.isSafeInteger(count)||count<0)
                throw new RangeError("Invalid ammo grant");
            // The active controller caches reserve ammo; modifying the pool
            // during an active reload would desynchronize a magazine.
            if(this.#active &&
               Weapon.get(this.#entry(this.#active).definitionId)?.ammoType===type)
                throw new Error("Unequip before editing active ammo pool");
            const old=this.#ammoPools.get(type)??0;
            const total=Math.min(descriptor.capacity,old+count);
            this.#ammoPools.set(type,total);
            if(total!==old)this.#emit("ammoPool",{type,count:total});
            return total;
        }
        takeAmmo(type,count) {
            this.#assertActive();
            if(!Weapon.ammoType(type))
                throw new RangeError("Unknown ammo type: "+type);
            if(!Number.isSafeInteger(count)||count<1)
                throw new RangeError("Invalid ammo consumption");
            if(this.#active &&
               Weapon.get(this.#entry(this.#active).definitionId)?.ammoType===type)
                throw new Error("Unequip before changing active ammo pool");
            const previous=this.#ammoPools.get(type)??0;
            if(previous<count)return false;
            this.#ammoPools.set(type,previous-count);
            this.#emit("ammoPool",{type,count:previous-count});
            return true;
        }
        list() {
            return Object.freeze([...this.#items].map(
                ([id,item])=>this.#snapshot(id,item)));
        }
        has(id) {return this.#items.has(id);}
        state(id=this.#active) {
            if(!id)return null;
            const item=this.#items.get(id);
            return item?this.#snapshot(id,item):null;
        }
        give(id,{ammo=null,reserveAmmo=null,instanceId=null}={}) {
            this.#assertActive();
            const definition=Weapon.get(id);
            if(!definition)throw new RangeError("Unknown weapon: "+id);
            const magazine=ammo??definition.magazineSize;
            const reserve=reserveAmmo??definition.reserveAmmo??0;
            if(!Number.isSafeInteger(magazine)||magazine<0 ||
               magazine>definition.magazineSize ||
               !Number.isSafeInteger(reserve)||reserve<0)
                throw new RangeError("Invalid initial ammunition");
            if(instanceId!==null &&
               (typeof instanceId!=="string" ||
                !/^[A-Za-z][A-Za-z0-9_.:#-]{0,95}$/.test(instanceId)))
                throw new TypeError("Invalid weapon instanceId");
            // The first item retains its legacy ID, subsequent identical
            // definitions receive unique inventory-scoped instance IDs.
            const uid=instanceId??(!this.#items.has(id)?id:
                id+"#"+(++this.#serial));
            if(this.#items.has(uid))
                throw new Error("Weapon instance already held: "+uid);
            const ammoType=definition.ammoType??null;
            if(ammoType && !Weapon.ammoType(ammoType))
                throw new RangeError("Unregistered ammo type: "+ammoType);
            const current=ammoType?(this.#ammoPools.get(ammoType)??0):0;
            // Only the first weapon grants its authored default pool.
            const grant=ammoType && this.#ammoPools.has(ammoType) &&
                reserveAmmo===null?0:reserve;
            if(ammoType) {
                const cap=Weapon.ammoType(ammoType).capacity;
                if(current+grant>cap)
                    throw new RangeError("Ammo pool capacity exceeded");
                this.#ammoPools.set(ammoType,current+grant);
            }
            const item={definitionId:id,ammo:magazine,
                reserve:ammoType?0:reserve,components:new Map()};
            this.#items.set(uid,item);
            this.#emit("added",{id:uid,state:this.#snapshot(uid,item)});
            return this.state(uid);
        }
        #profile(id) {
            const item=this.#entry(id);
            const definition=Weapon.get(item.definitionId);
            if(!definition)throw new Error(
                "Weapon definition was unregistered: "+item.definitionId);
            const stats={...definition};
            for(const installed of item.components.values()) {
                if(!installed.active)continue;
                const part=Weapon.component(installed.id);
                if(!part)throw new Error("Missing component definition: "+installed.id);
                for(const [key,value] of Object.entries(part.modifiers??{}))
                    stats[key]=(stats[key]??0)+value;
                if(part.fireCue!==undefined)stats.fireCue=part.fireCue;
                if(part.fireGainScale!==undefined)
                    stats.fireGainScale=(stats.fireGainScale??1)*
                        part.fireGainScale;
                if(part.emitMuzzleFlash!==undefined)
                    stats.emitMuzzleFlash=part.emitMuzzleFlash;
            }
            WeaponStatRules.validate(stats);
            const loaded=Math.min(item.ammo,stats.magazineSize);
            const reserve=definition.ammoType?
                (this.#ammoPools.get(definition.ammoType)??0):item.reserve;
            const available=reserve+(item.ammo-loaded);
            if(definition.ammoType &&
               available>Weapon.ammoType(definition.ammoType).capacity)
                throw new RangeError("Modified magazine overflows ammo pool");
            return {...stats,enabled:true,initialAmmo:loaded,
                reserveAmmo:available};
        }
        // This exposes the exact stat resolver used by equipment and
        // combat, instead of letting editor HUD or AI duplicate modifiers.
        stats(id=this.#active) {
            this.#assertActive();
            if(!id)return null;
            const profile=this.#profile(id);
            const keys=["magazineSize","roundsPerSecond","reloadSeconds",
                "range","sweepRadius","aimSweepRadius","damage",
                "minimumDamage","damageFalloffStart","damageFalloffEnd",
                "accuracyDegrees","aimAccuracyDegrees",
                "burstCooldownSeconds"];
            const result={};
            for(const key of keys) {
                const value=profile[key];
                if(value!==undefined)result[key]=value;
            }
            return Object.freeze(result);
        }
        #persist() {
            if(!this.#active || !this.#controller)return;
            const item=this.#entry(this.#active);
            const ammo=this.#controller.ammo;
            const reserve=this.#controller.reserveAmmo;
            if(!Number.isSafeInteger(ammo) || !Number.isSafeInteger(reserve) ||
               ammo<0 || reserve<0)
                throw new Error("Invalid runtime weapon ammunition");
            const definition=Weapon.get(item.definitionId);
            const type=definition?.ammoType??null;
            const oldReserve=type?
                (this.#ammoPools.get(type)??0):item.reserve;
            if(item.ammo===ammo && oldReserve===reserve)return;
            if(type && reserve>Weapon.ammoType(type).capacity)
                throw new RangeError("Ammo pool exceeded maximum");
            const previous=this.#snapshot(this.#active,item);
            item.ammo=ammo;
            if(type)this.#ammoPools.set(type,reserve);
            else item.reserve=reserve;
            const state=this.state(this.#active);
            this.#emit("ammo",{id:this.#active,previous,state});
        }
        #createAttachments(id,controller,into=this.#visualAttachments) {
            const item=this.#entry(id);
            const gunIndex=controller.weaponIndex;
            for(const installed of item.components.values()) {
                if(!installed.active)continue;
                const part=Weapon.component(installed.id);
                if(!part?.visualPrefab)continue;
                const record=Scene.get(gunIndex);
                const holder=this.#holder?.();
                const position=record?.position??
                    holder?.root?.snapshot?.position??
                    holder?.snapshot?.position;
                if(!position)throw new Error(
                    "Cannot attach component without a world position");
                const visual=Factory.prefab(part.visualPrefab,{
                    position,physics:"visual"
                });
                try {
                    if(!visual?.alive || !Number.isSafeInteger(visual.root?.index))
                        throw new Error("Component prefab did not produce a live entity");
                    if(Scene.attachToBone(visual.root.index,gunIndex,
                            part.socket,part.offset??{},part.rotation??{},
                            "socket")===false)
                        throw new Error("Weapon component socket is unavailable: "+
                            part.socket);
                    into.push(visual);
                }catch(error) {
                    if(visual?.alive)visual.destroy();
                    throw error;
                }
            }
        }
        #destroyAttachments(visuals=this.#visualAttachments) {
            for(const visual of visuals.splice(0).reverse()) {
                if(!visual?.alive)continue;
                try {Scene.detachFromBone(visual.root.index);}
                catch(error) {Logger.warn("[engine.weapon] detach: "+String(error));}
                try {visual.destroy();}
                catch(error) {Logger.warn("[engine.weapon] destroy: "+String(error));}
            }
        }
        #refreshEquipped(id,profile,visualsChanged) {
            if(this.#active!==id || !this.#controller)return;
            if(!visualsChanged) {
                // Pure numeric modifiers do not re-create the scope/laser
                // or touch the render graph. No frame of flicker.
                this.#controller.reconfigure(profile);
                this.#persist();
                return;
            }
            const staged=[];
            try {
                // First stage every visual child against the existing gun.
                // Only after all attachments succeed commit the stat change.
                this.#createAttachments(id,this.#controller,staged);
                this.#controller.reconfigure(profile);
            } catch(error) {
                this.#destroyAttachments(staged);
                throw error;
            }
            const prior=this.#visualAttachments;
            this.#visualAttachments=staged;
            this.#destroyAttachments(prior);
            // Persist a reduced magazine and its returned spare rounds.
            this.#persist();
        }
        equip(id) {
            this.#assertActive();
            if(!this.#items.has(id))throw new RangeError("Weapon not held: "+id);
            if(this.#active===id)return this.#controller;
            this.#persist();
            const profile=this.#profile(id); // validate before removing prior gun
            this.unequip();
            const controller=new WeaponController({
                profile:()=>profile,
                holder:this.#holder,
                controls:this.#controls,
                aim:this.#aim,
                playerDriven:this.#playerDriven,
                onHit:hit=>{
                    this.#onHit?.(hit);
                    this.#emit("hit",{id,impact:hit});
                }
            });
            try {
                controller.start(); // exactly one prefab and socket-owning controller
                this.#createAttachments(id,controller);
            }catch(error) {
                this.#destroyAttachments();
                try {controller.stop();}catch(_cleanupError) {}
                throw error;
            }
            this.#controller=controller;
            this.#active=id;
            this.#emit("equipped",{id,state:this.state(id)});
            return controller;
        }
        unequip() {
            this.#assertActive();
            if(!this.#controller)return false;
            this.#persist();
            const id=this.#active;
            if(typeof WeaponAccessories!=="undefined")
                WeaponAccessories.release(this.#ownerId);
            this.#destroyAttachments();
            this.#controller.stop();
            this.#controller=null;this.#active=null;
            this.#emit("unequipped",{id});
            return true;
        }
        take(id) {
            this.#assertActive();
            if(!this.#items.has(id))return false;
            if(this.#active===id)this.unequip();
            this.#items.delete(id);
            this.#emit("removed",{id});
            return true;
        }
        install(id,componentId,{active=true,tint=0}={}) {
            this.#assertActive();
            const item=this.#entry(id);
            const definition=Weapon.get(item.definitionId);
            const part=Weapon.component(componentId);
            if(!definition || !part)
                throw new RangeError("Unknown weapon or weapon component");
            if(part.allowedWeapons &&
               !part.allowedWeapons.includes(item.definitionId))
                throw new RangeError("Weapon component incompatible with "+id);
            if(!Number.isSafeInteger(tint)||tint<0||tint>255 ||
               typeof active!=="boolean")
                throw new RangeError("Invalid component active/tint");
            if(item.components.has(part.slot))
                throw new Error("Attachment slot occupied: "+part.slot);
            if(this.#active===id)this.#persist();
            item.components.set(part.slot,{id:componentId,active,tint});
            try {
                const profile=this.#profile(id);
                this.#refreshEquipped(id,profile,
                    Boolean(active && part.visualPrefab));
            } catch(error) {
                item.components.delete(part.slot);
                throw error;
            }
            // A live weapon keeps its entity ID and skeleton socket.
            // Components/visual children are staged and swapped atomically.
            this.#emit("component",{id,action:"installed",slot:part.slot,componentId});
            return this.state(id);
        }
        removeComponent(id,slot) {
            this.#assertActive();
            const item=this.#entry(id);
            const prior=item.components.get(slot);
            if(!prior)return false;
            if(this.#active===id)this.#persist();
            item.components.delete(slot);
            try {
                const profile=this.#profile(id);
                this.#refreshEquipped(id,profile,
                    Boolean(prior.active &&
                        Weapon.component(prior.id)?.visualPrefab));
            } catch(error) {
                item.components.set(slot,prior);
                throw error;
            }
            this.#emit("component",{id,action:"removed",slot,componentId:prior.id});
            return true;
        }
        /**
         * Runtime switch for flashlight/laser/optic and other authored
         * components. Preserves the instance and its ammo; on failure the
         * previous active flag and visual attachments survive.
         */
        setComponentActive(id,slot,active) {
            this.#assertActive();
            if(typeof active!=="boolean")
                throw new TypeError("Component active must be boolean");
            const item=this.#entry(id);
            const prior=item.components.get(slot);
            if(!prior || prior.active===active)return false;
            const component=Weapon.component(prior.id);
            if(!component)
                throw new RangeError("Missing component: "+prior.id);
            if(this.#active===id)this.#persist();
            item.components.set(slot,{...prior,active});
            try {
                const profile=this.#profile(id);
                this.#refreshEquipped(id,profile,Boolean(component.visualPrefab));
            } catch(error) {
                item.components.set(slot,prior);
                throw error;
            }
            const state=this.state(id);
            this.#emit("component",{id,action:active?"activated":"deactivated",
                slot,componentId:prior.id,state});
            return state;
        }
        fire() {
            this.#assertActive();
            if(!this.#controller)return false;
            const before=this.#controller.ammo;
            const fired=this.#controller.fire();
            this.#persist();
            if(fired && this.#controller.ammo<before)
                this.#emit("fired",{id:this.#active,state:this.state()});
            return fired;
        }
        reload() {
            this.#assertActive();
            if(!this.#controller)return false;
            const started=this.#controller.reload();
            if(started)this.#emit("reload",{id:this.#active});
            return started;
        }
        notifyAnimation(name) {
            this.#assertActive();
            const applied=this.#controller?.notifyAnimation(name)??false;
            if(applied) {
                this.#persist();
                this.#emit("reloadCommit",{id:this.#active,state:this.state()});
            }
            return applied;
        }
        cancelReload() {
            this.#assertActive();
            if(!this.#controller)return false;
            const cancelled=this.#controller.cancelReload();
            if(cancelled)this.#emit("reloadCancelled",{
                id:this.#active,state:this.state()});
            return cancelled;
        }
        update(dt) {
            this.#assertActive();
            if(!this.#controller)return;
            const before=this.#controller.ammo;
            const wasReloading=this.#controller.reloading;
            this.#controller.update(dt);
            if(typeof WeaponAccessories!=="undefined") {
                try {
                    const item=this.#entry(this.#active);
                    WeaponAccessories.update({ownerId:this.#ownerId,
                        weaponIndex:this.#controller.weaponIndex,
                        components:this.#snapshot(this.#active,item).components,
                        ignoreIndex:this.#holder?.()?.root?.index??-1});
                }catch(error){
                    Logger.warn("[engine.weapon] Accessory update: "+String(error));
                }
            }
            this.#persist();
            if(this.#controller.ammo<before)
                this.#emit("fired",{id:this.#active,state:this.state()});
            if(wasReloading && !this.#controller.reloading)
                this.#emit("reloaded",{id:this.#active,state:this.state()});
        }
        /** Deterministic AI selection with no hidden equip/fire side effects. */
        recommend({distance=0,preferredTags=[],allowUnloaded=false}={}) {
            this.#assertActive();
            if(!Number.isFinite(distance)||distance<0 ||
               !Array.isArray(preferredTags) ||
               preferredTags.some(x=>typeof x!=="string") ||
               typeof allowUnloaded!=="boolean")
                throw new TypeError("Invalid weapon-selection query");
            this.#persist();
            let best=null;
            for(const [id,item] of this.#items) {
                const definition=Weapon.get(item.definitionId);
                if(!definition)continue;
                const reserve=definition.ammoType?
                    (this.#ammoPools.get(definition.ammoType)??0):item.reserve;
                const ammunition=item.ammo+reserve;
                if(!ammunition && !allowUnloaded)continue;
                let profile;
                try {profile=this.#profile(id);}
                catch(_invalidComponent) {continue;}
                const effectiveRange=profile.effectiveRange??profile.range;
                const maxRange=profile.range;
                const reachPenalty=distance>maxRange?Math.min(
                    200,(distance-maxRange)*2):0;
                const precision=distance>effectiveRange?
                    Math.min(30,(distance-effectiveRange)/Math.max(1,effectiveRange)*20):0;
                const tags=Array.isArray(profile.tags)?profile.tags:[];
                const affinity=preferredTags.reduce(
                    (total,tag)=>total+(tags.includes(tag)?3:0),0);
                const score=(Number.isFinite(profile.priority)?
                    profile.priority:0)+affinity-
                    reachPenalty-precision+(item.ammo>0?8:0)+
                    (ammunition?4:0);
                if(!best || score>best.score ||
                   (score===best.score && id<best.id))
                    best={id,definitionId:item.definitionId,
                          score,ammo:item.ammo,reserveAmmo:reserve};
            }
            return best?Object.freeze(best):null;
        }
        equipBest(options={}) {
            const best=this.recommend(options);
            return best?this.equip(best.id):null;
        }
        /** Ground-world drop uses an authored physical prefab, never a fake rigid body. */
        drop(id,position) {
            this.#assertActive();
            const item=this.#entry(id);
            const definition=Weapon.get(item.definitionId);
            if(!definition?.worldPrefab)
                throw new Error("Weapon does not specify a physical worldPrefab");
            Contracts.vector(position,"Weapon drop position");
            this.#persist();
            const world=Factory.prefab(definition.worldPrefab,{
                position,physics:"authored"
            });
            if(!world?.alive)
                throw new Error("Native world weapon prefab failed to spawn");
            if(!this.take(id)) {
                world.destroy();
                throw new Error("Failed to transfer weapon from inventory");
            }
            this.#emit("dropped",{id,definitionId:item.definitionId,
                state:this.#snapshot(id,item),entityIndex:world.root.index});
            return world;
        }
        /** Stable save-game/replication packet. No live input handlers included. */
        saveState() {
            this.#assertActive();
            this.#persist();
            return Object.freeze({
                schemaVersion:2,ownerId:this.#ownerId,revision:this.#revision,
                selected:this.#active,serial:this.#serial,
                ammoPools:Object.freeze([...this.#ammoPools].map(
                    ([type,amount])=>Object.freeze({type,amount}))),
                items:Object.freeze([...this.#items].map(([id,item])=>
                    Object.freeze({
                        id,definitionId:item.definitionId,
                        ammo:item.ammo,reserveAmmo:item.reserve,
                        components:Object.freeze([...item.components].map(
                            ([slot,value])=>Object.freeze({
                                slot,id:value.id,active:value.active,
                                tint:value.tint
                            })))
                    })))
            });
        }
        /** Validation is transactional. Restore only on an inactive inventory. */
        loadState(packet) {
            this.#assertActive();
            if(this.#controller || this.#items.size)
                throw new Error("Load weapon state into an empty, unequipped inventory");
            if(!packet || packet.schemaVersion!==2 ||
               packet.ownerId!==this.#ownerId ||
               !Number.isSafeInteger(packet.revision) || packet.revision<0 ||
               packet.revision<=this.#lastRemoteRevision ||
               !Number.isSafeInteger(packet.serial) || packet.serial<0 ||
               !Array.isArray(packet.items) || packet.items.length>256 ||
               !Array.isArray(packet.ammoPools) || packet.ammoPools.length>64)
                throw new Error("Invalid or stale weapon state packet");
            const pools=new Map();
            for(const p of packet.ammoPools) {
                const type=Weapon.ammoType(p?.type);
                if(!type || pools.has(type.id) ||
                   !Number.isSafeInteger(p.amount) ||
                   p.amount<0 || p.amount>type.capacity)
                    throw new RangeError("Invalid serialized ammo pool");
                pools.set(type.id,p.amount);
            }
            const items=new Map();
            for(const raw of packet.items) {
                if(!raw || typeof raw.id!=="string" ||
                   !/^[A-Za-z][A-Za-z0-9_.:#-]{0,95}$/.test(raw.id) ||
                   items.has(raw.id))
                    throw new RangeError("Invalid or duplicate weapon instance ID");
                const definition=Weapon.get(raw.definitionId);
                if(!definition ||
                   !Number.isSafeInteger(raw.ammo)||raw.ammo<0 ||
                   raw.ammo>definition.magazineSize ||
                   !Number.isSafeInteger(raw.reserveAmmo) ||
                   raw.reserveAmmo<0 ||
                   !Array.isArray(raw.components) ||
                   raw.components.length>32)
                    throw new RangeError("Invalid serialized weapon instance");
                if(definition.ammoType && !pools.has(definition.ammoType))
                    throw new RangeError("Missing serialized ammo pool");
                const comps=new Map();
                for(const c of raw.components) {
                    const part=Weapon.component(c?.id);
                    if(!part || part.slot!==c.slot ||
                       comps.has(c.slot) ||
                       (part.allowedWeapons &&
                        !part.allowedWeapons.includes(raw.definitionId)) ||
                       typeof c.active!=="boolean" ||
                       !Number.isSafeInteger(c.tint) ||
                       c.tint<0 || c.tint>255)
                        throw new RangeError("Invalid serialized component");
                    comps.set(c.slot,{id:c.id,active:c.active,tint:c.tint});
                }
                items.set(raw.id,{definitionId:raw.definitionId,
                    ammo:raw.ammo,reserve:raw.reserveAmmo,components:comps});
            }
            if(packet.selected!==null &&
               (typeof packet.selected!=="string" ||
                !items.has(packet.selected)))
                throw new RangeError("Invalid selected weapon in state packet");
            this.#items=items;
            this.#ammoPools=pools;
            this.#serial=packet.serial;
            this.#lastRemoteRevision=packet.revision;
            this.#revision=packet.revision;
            // Do not auto-equip until the owner and skeletal rig are ready.
            this.#emit("restored",{selected:packet.selected});
            return packet.selected;
        }
        dispose() {
            if(this.#disposed)return false;
            this.unequip();
            this.#items.clear();
            this.#ammoPools.clear();
            this.#listeners.clear();
            this.#disposed=true;
            this.#ownerInventory._releaseWeaponEquipment(this);
            if(this.#ownsInventory)this.#ownerInventory.dispose();
            return true;
        }
    }

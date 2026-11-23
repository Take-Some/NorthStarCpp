    // Single authoritative item container per actor. Weapon equipment is a
    // specialized system operating on this container, not another inventory.
    const PlayerInventoryStorage=new WeakMap();

    class PlayerInventory extends PickupInventory {
        static #owners=new Map();
        static #definitions=new Map();
        #ownerId;
        #weaponOptions;
        #equipment=null;
        #closed=false;
        #revision=0;
        #listeners=new Set();
        #slots;
        #stackLimit;

        constructor({ownerId="local",slots=32,stackLimit=99,
                     holder=null,controls=null,aim=null,onHit=null,
                     playerDriven=false}={}) {
            super({slots,stackLimit});
            if(typeof ownerId!=="string" ||
               !/^[A-Za-z0-9_][A-Za-z0-9_.:#-]{0,95}$/.test(ownerId))
                throw new TypeError("PlayerInventory requires a stable owner ID");
            this.#ownerId=ownerId;
            this.#slots=slots;this.#stackLimit=stackLimit;
            this.#weaponOptions={holder,controls,aim,onHit,playerDriven};
            PlayerInventoryStorage.set(this,{
                weapons:new Map(),ammoPools:new Map()
            });
        }
        static forOwner(ownerId,options={}) {
            if(typeof ownerId!=="string" || !ownerId)
                throw new TypeError("Inventory owner ID is required");
            const existing=PlayerInventory.#owners.get(ownerId);
            if(existing && !existing.disposed)return existing;
            const result=new PlayerInventory({...options,ownerId});
            PlayerInventory.#owners.set(ownerId,result);
            return result;
        }
        static releaseOwner(ownerId) {
            const inventory=PlayerInventory.#owners.get(ownerId);
            return inventory?inventory.dispose():false;
        }
        static registerItem(id,{category="misc",maxStack=99,weight=0,
                               displayName=id}={}) {
            Contracts.identifier(id,"Item ID");
            if(!["misc","consumable","material","quest","equipment",
                 "weapon","ammo","tool","currency"].includes(category) ||
               !Number.isSafeInteger(maxStack) || maxStack<1 ||
               maxStack>1000000 || !Number.isFinite(weight) || weight<0 ||
               typeof displayName!=="string")
                throw new TypeError("Invalid item definition");
            if(PlayerInventory.#definitions.has(id))
                throw new Error("Item already registered: "+id);
            const data=Object.freeze({id,category,maxStack,weight,displayName});
            PlayerInventory.#definitions.set(id,data);
            return data;
        }
        static item(id) {return PlayerInventory.#definitions.get(id)??null;}
        static unregisterItem(id) {return PlayerInventory.#definitions.delete(id);}
        get ownerId() {return this.#ownerId;}
        get disposed() {return this.#closed;}
        get revision() {return this.#revision;}
        #requireActive() {
            if(this.#closed)throw new Error("PlayerInventory is disposed");
        }
        #changed(action,data={}) {
            ++this.#revision;
            const event=Object.freeze({action,ownerId:this.#ownerId,
                revision:this.#revision,...data});
            for(const callback of [...this.#listeners]) {
                try {callback(event);}
                catch(error) {
                    if(typeof Logger!=="undefined" && Logger.warn)
                        Logger.warn("[engine.player.inventory] "+String(error));
                }
            }
        }
        onChange(callback) {
            this.#requireActive();
            if(typeof callback!=="function")
                throw new TypeError("Inventory listener must be a function");
            this.#listeners.add(callback);
            return ()=>this.#listeners.delete(callback);
        }
        // WeaponInventory registers against its owner's exact storage.
        _bindWeaponEquipment(adapter) {
            this.#requireActive();
            if(this.#equipment && this.#equipment!==adapter &&
               !this.#equipment.disposed)
                throw new Error("Actor already has weapon equipment");
            this.#equipment=adapter;
        }
        _releaseWeaponEquipment(adapter) {
            if(this.#equipment===adapter)this.#equipment=null;
        }
        get weapons() {
            this.#requireActive();
            if(!this.#equipment || this.#equipment.disposed)
                this.#equipment=new WeaponInventory({
                    ...this.#weaponOptions,ownerId:this.#ownerId,inventory:this
                });
            return this.#equipment;
        }
        get stacks() {
            this.#requireActive();
            return super.list();
        }
        add(item,count=1) {
            this.#requireActive();
            if(typeof Weapon!=="undefined" && Weapon.ammoType(item)) {
                if(!Number.isSafeInteger(count)||count<1)
                    throw new RangeError("Item quantity must be positive");
                const old=this.weapons.ammo(item);
                const added=this.weapons.addAmmo(item,count);
                if(added!==old)this.#changed("ammo.added",{item,count:added-old});
                return added-old===count;
            }
            const spec=PlayerInventory.item(item);
            if(spec && (count>spec.maxStack || super.count(item)>spec.maxStack-count))
                return false;
            const added=super.add(item,count);
            if(added)this.#changed("item.added",{item,count});
            return added;
        }
        take(item,count=1) {
            this.#requireActive();
            if(typeof Weapon!=="undefined" && Weapon.ammoType(item)) {
                if(!Number.isSafeInteger(count)||count<1)
                    throw new RangeError("Item quantity must be positive");
                const removed=this.weapons.takeAmmo(item,count);
                if(removed)this.#changed("ammo.removed",{item,count});
                return removed;
            }
            const taken=super.take(item,count);
            if(taken)this.#changed("item.removed",{item,count});
            return taken;
        }
        count(item) {
            this.#requireActive();
            return typeof Weapon!=="undefined" && Weapon.ammoType(item)?
                this.weapons.ammo(item):super.count(item);
        }
        // Regular inventory listing includes consumables, quests, ammo,
        // and uniquely identified weapons; no independent weapon bag exists.
        list() {
            this.#requireActive();
            const entries=super.list().map(({item,count})=>Object.freeze({
                kind:"stack",id:item,item,count,
                category:PlayerInventory.item(item)?.category??"misc"
            }));
            const storage=PlayerInventoryStorage.get(this);
            for(const [id,item] of storage.weapons)
                entries.push(Object.freeze({
                    kind:"weapon",id,item:id,definitionId:item.definitionId,
                    count:1,ammo:item.ammo
                }));
            for(const [id,count] of storage.ammoPools)
                if(count)entries.push(Object.freeze({
                    kind:"ammo",id,item:id,count,category:"ammo"
                }));
            return Object.freeze(entries);
        }
        entries() {return this.list();}
        // New ergonomic entrance: Player.inventory.giveWeapon / equipWeapon.
        giveWeapon(definition,options) {
            const item=this.weapons.give(definition,options);
            this.#changed("weapon.added",{id:item.id});
            return item;
        }
        equipWeapon(id) {
            const instance=this.weapons.equip(id);
            this.#changed("weapon.equipped",{id});
            return instance;
        }
        unequipWeapon() {
            const changed=this.weapons.unequip();
            if(changed)this.#changed("weapon.unequipped");
            return changed;
        }
        weaponState(id) {return this.weapons.state(id);}
        saveState() {
            this.#requireActive();
            return Object.freeze({
                schemaVersion:1,ownerId:this.#ownerId,
                revision:this.#revision,
                stacks:this.stacks,
                equipment:this.weapons.saveState()
            });
        }
        // Prepare stack capacity/limits before touching the owner's state.
        // Weapon state validation is delegated to its equipment adapter.
        loadState(snapshot) {
            this.#requireActive();
            if(!snapshot || snapshot.schemaVersion!==1 ||
               snapshot.ownerId!==this.#ownerId ||
               !Array.isArray(snapshot.stacks) ||
               snapshot.stacks.length>this.#slots ||
               this.stacks.length || this.weapons.list().length)
                throw new Error("Invalid or nonempty player inventory restore");
            const check=new PickupInventory({
                slots:this.#slots,stackLimit:this.#stackLimit
            });
            for(const entry of snapshot.stacks) {
                if(!entry || typeof entry.item!=="string" ||
                   !Number.isSafeInteger(entry.count) || entry.count<1 ||
                   !check.add(entry.item,entry.count))
                    throw new RangeError("Invalid item stack in inventory snapshot");
            }
            const selected=this.weapons.loadState(snapshot.equipment);
            for(const {item,count} of snapshot.stacks)
                super.add(item,count);
            this.#revision=snapshot.revision;
            this.#changed("restored",{selected});
            return selected;
        }
        dispose() {
            if(this.#closed)return false;
            this.#equipment?.dispose();
            this.#equipment=null;
            this.#closed=true;
            this.#listeners.clear();
            PlayerInventoryStorage.delete(this);
            if(PlayerInventory.#owners.get(this.#ownerId)===this)
                PlayerInventory.#owners.delete(this.#ownerId);
            return true;
        }
    }

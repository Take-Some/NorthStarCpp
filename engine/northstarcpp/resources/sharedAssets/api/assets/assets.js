    // One resource facade: delegate to authoritative scene/UI asset paths.
    // Generic asset streaming requires the native engine.assets capability.
    class Assets {
        /** Canonical character/animation XML read through the Assets provider. */
        static readAnimationManifest(path) {
            Contracts.vfs(path, ".xml");
            const reader = engine.assets?.animations;
            if (typeof reader?.readManifest !== "function")
                throw new EngineCapabilityError("assets.animations.readManifest");
            return reader.readManifest(path);
        }
        // Per-V8-context cache matches AnimationCatalog's immutable lifetime.
        // Avoid rebuilding the weapon clip-name index for repeated requests.
        static #weaponAnimations=new Map();
        static animationLibrary(path) { return AnimationCatalog.load(path); }
        static characterPrefab(path) { return CharacterPrefabProfile.load(path); }
        // Weapon animation clips live in shared XML, not per-project scripts.
        // Require all roles to belong to the same authored dictionary because
        // the current WeaponController accepts one dictionary per weapon.
        static weaponAnimations(kind) {
            if(typeof kind!=="string" || !/^[a-z][a-z0-9_]{0,63}$/.test(kind))
                throw new TypeError("Invalid weapon animation library ID");
            const cached=this.#weaponAnimations.get(kind);
            if(cached)return cached;
            const clips=AnimationCatalog.load(
                "animations/weapon/"+kind+"/animations.xml");
            const byName=new Map(clips.map(item=>[item.name,item]));
            const roles=["idle","fire","reload","empty"].map(role=>{
                const entry=byName.get("weapon_"+kind+"_"+role);
                if(!entry)throw new Error("Weapon "+kind+" missing "+role+" clip");
                return entry;
            });
            if(roles.some(item=>item.source!==roles[0].source))
                throw new Error("Weapon "+kind+" needs a single YCD dictionary");
            const descriptor=Object.freeze({dictionary:roles[0].source,
                idle:roles[0].clip,fire:roles[1].clip,
                reload:roles[2].clip,empty:roles[3].clip});
            this.#weaponAnimations.set(kind,descriptor);
            return descriptor;
        }
        static available(kind) {
            if(kind==="prefab"||kind==="ui")return true;
            return typeof engine.assets?.files?.open==="function";
        }
        static prefab(path,options={}) {
            return Factory.prefab(path,options);
        }
        static ui(path,options={}) {
            return UI.loadAsset(Contracts.vfs(path,".nui","ui/"),
                Contracts.options(options,"UI asset options"));
        }
        static open(path,kind,options={}) {
            Contracts.vfs(path,"","");
            if(typeof kind!=="string" || !kind)
                throw new TypeError("Asset kind is required");
            if(kind==="prefab")return Assets.prefab(path,options);
            if(kind==="ui")return Assets.ui(path,options);
            if(!Assets.available(kind))
                throw new EngineCapabilityError("assets.open:"+kind);
            return engine.assets.files.open(kind,path,
                Contracts.options(options,"Asset load options"));
        }
    }

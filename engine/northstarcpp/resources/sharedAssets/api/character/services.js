    // Shared merge contract: runtime resource identity is canonical, while
    // per-actor states, locomotion and tuning can be overridden independently.
    function composeCharacterProfile(profile,overrides={}) {
        return {...profile,...overrides,
            resources:profile.resources,
            states:{...profile.states,...overrides.states},
            locomotion:{...profile.locomotion,...overrides.locomotion},
            tuning:{...profile.tuning,...overrides.tuning},
            presentation:{...profile.presentation,...overrides.presentation}};
    }

    // Public, engine-owned modular appearance component. The Native C++
    // compositor retains the actor's ID and animation graph when slot models
    // are changed; gameplay never recreates the character prefab.
    class AppearanceService {
        static #names=new Set([
            "Head","Hair","UpperBody","LowerBody","Footwear","Accessories"
        ]);
        #actor(index) {
            if(!Number.isSafeInteger(index) || index<0)
                throw new RangeError("Appearance needs a live scene entity index");
        }
        #slot(slot) {
            if(!AppearanceService.#names.has(slot))
                throw new RangeError("Unknown NorthStar appearance slot: "+slot);
        }
        equip(index,slot,model,section="") {
            this.#actor(index);this.#slot(slot);
            if(typeof model!=="string" ||
               !/^(?:characters|assets|models)\/[A-Za-z0-9_./-]+\.ydd$/.test(model) ||
               model.includes("..") || model.includes("//") || model.length>256 ||
               typeof section!=="string" || !/^[A-Za-z0-9_-]{0,96}$/.test(section))
                throw new TypeError("Appearance requires a safe native skinned YDD/section");
            return engine.character.appearance.equip(index,slot,model,section);
        }
        unequip(index,slot) {
            this.#actor(index);this.#slot(slot);
            return engine.character.appearance.unequip(index,slot);
        }
        slot(index,slot) {
            this.#actor(index);this.#slot(slot);
            return engine.character.appearance.slot(index,slot);
        }
        serialize(index) {
            this.#actor(index);
            return engine.character.appearance.serialize(index);
        }
        restore(index,payload) {
            this.#actor(index);
            if(typeof payload!=="string" || payload.length>4096)
                throw new TypeError("Appearance restore requires native component payload");
            return engine.character.appearance.restore(index,payload);
        }
        reset(index) {
            this.#actor(index);
            return engine.character.appearance.reset(index);
        }
        get slots() {return Object.freeze([...AppearanceService.#names]);}
    }
    const nativeAppearance=new AppearanceService();

    class CharacterService {
        #Controller = null;

        constructor() { Object.freeze(this); }

        registerController(Controller) {
            if (this.#Controller !== null)
                throw new Error("NorthStar character controller is already registered");
            if (typeof Controller !== "function")
                throw new TypeError("Character controller must be a class");
            this.#Controller = Controller;
        }

        get Controller() { return this.#Controller; }
        get appearance() { return nativeAppearance; }

        // Single adapter for the native character presentation provider.
        // Character controllers never address engine.character directly.
        loadVisual(resources) {
            return engine.character.visual.load(resources);
        }
        poseVisual(index, heading, animation, firstPersonArms = false) {
            return engine.character.visual.pose(index, heading, animation, firstPersonArms);
        }
        hideVisual() { return engine.character.visual.hide(); }
        clearVisual() { return engine.character.visual.clear(); }

        createController(options = {}) {
            if (this.#Controller === null)
                throw new Error("Character.js has not registered its controller class");
            // The same prefab descriptor works for NPCs and playable actors.
            // Explicit per-instance overrides are allowed without copying assets.
            if(options.prefab && !options.resources)
                options=composeCharacterProfile(
                    CharacterPrefabProfile.load(options.prefab),options);
            return new this.#Controller(options);
        }
    }

    // Character-local and shared animation references are resolved once
    // through the native, read-only VFS. The runtime never scans directories
    // or parses YCD dictionaries on the gameplay frame thread.
    class AnimationCatalog {
        static #cache=new Map();

        static load(path,stack=[]) {
            if(typeof path!=="string" ||
               !/^(?:characters\/[a-zA-Z0-9_-]+\/(?:variants\/[a-zA-Z0-9_-]+\/)?animations\/|animations\/)[a-zA-Z0-9_./-]+\.xml$/.test(path) ||
               path.includes("..") || path.includes("//"))
                throw new TypeError("Invalid animation catalog VFS path: "+path);
            if(stack.includes(path) || stack.length>=12)
                throw new Error("Animation catalog include cycle/depth: "+path);
            if(this.#cache.has(path))return this.#cache.get(path);
            const xml=Assets.readAnimationManifest(path);
            if(typeof xml!=="string" || xml.length>262144 ||
               /<!DOCTYPE|<!ENTITY|<\?|<!--/i.test(xml.replace(/^<\?xml\s+[^>]*\?>\s*/,"")))
                throw new Error("Unsupported animation catalog XML: "+path);
            const tags=xml.replace(/^\s*<\?xml\s+[^>]*\?>\s*/,"").trim()
                .match(/<[^>]+>|[^<]+/g)??[];
            if(tags.length>2048)throw new Error("Animation catalog node limit");
            const entries=new Map();
            let opened=false,closed=false;
            const attribute=(tag,name) => {
                const m=tag.match(new RegExp("(?:\\s)"+name+"=\\\"([^\\\"]*)\\\""));
                return m?m[1]:null;
            };
            for(const raw of tags) {
                const tag=raw.trim();
                if(!tag)continue;
                if(!opened && /^<AnimationLibrary(?:\s[^<>]*)?>$/.test(tag)) {
                    if(attribute(tag,"version")!=="1")
                        throw new Error("Unsupported animation catalog version: "+path);
                    opened=true;
                } else if(opened && !closed && tag==="</AnimationLibrary>") {
                    closed=true;
                } else if(opened && !closed && /^<Include\s[^<>]*\/>$/.test(tag)) {
                    const src=attribute(tag,"src");
                    if(!src)throw new Error("Animation include missing src: "+path);
                    for(const item of this.load(src,[...stack,path]))
                        entries.set(item.name,item);
                } else if(opened && !closed && /^<Animation\s[^<>]*\/>$/.test(tag)) {
                    const name=attribute(tag,"name");
                    const source=attribute(tag,"source");
                    const clip=attribute(tag,"clip");
                    if(!name || !/^[a-zA-Z0-9_-]{1,96}$/.test(name) ||
                       !source || !clip || !/^[^\\:@]+\.ycd$/.test(source) ||
                       source.includes("..") || !/^[a-zA-Z0-9_\^.-]{1,160}$/.test(clip))
                        throw new Error("Invalid animation reference in "+path);
                    const directory=path.slice(0,path.lastIndexOf("/")+1);
                    const resolved=source.startsWith("animations/") ||
                        source.startsWith("characters/")?source:directory+source;
                    if(resolved.includes("..") || resolved.includes("//"))
                        throw new Error("Unsafe animation source: "+resolved);
                    const turnFields=["turnDegrees","turnBegin","turnEnd","turnFinish"]
                        .map(key=>attribute(tag,key));
                    const entry={name,source:resolved,clip};
                    if(turnFields.some(value=>value!==null)) {
                        const [degrees,begin,end,finish]=turnFields.map(Number);
                        if(turnFields.some(value=>value===null || !value.trim()) ||
                           ![degrees,begin,end,finish].every(Number.isFinite) ||
                           Math.abs(degrees)<15 || Math.abs(degrees)>180 ||
                           begin<0 || end<=begin || finish<=end || finish>5)
                            throw new Error("Invalid turn animation timing in "+path+": "+name);
                        entry.turn=Object.freeze({degrees,begin,end,finish});
                    }
                    entries.set(name,Object.freeze(entry));
                } else {
                    throw new Error("Malformed animation catalog: "+path);
                }
            }
            if(!opened || !closed || entries.size>4096)
                throw new Error("Invalid animation catalog root/count: "+path);
            const result=Object.freeze([...entries.values()]);
            this.#cache.set(path,result);
            return result;
        }

        static resolve(resources) {
            if(!resources || typeof resources!=="object")return resources;
            const manifest=resources.animationLibrary;
            if(!manifest)return resources;
            const catalog=this.load(manifest);
            const overrides=resources.animations??[];
            if(!Array.isArray(overrides))
                throw new TypeError("Character animation overrides must be an array");
            const entries=new Map(catalog.map(item=>[item.name,item]));
            for(const item of overrides) {
                if(!item || typeof item.name!=="string" ||
                   typeof item.source!=="string" || typeof item.clip!=="string")
                    throw new TypeError("Invalid character animation override");
                entries.set(item.name,item);
            }
            return {...resources,animations:[...entries.values()]};
        }
    }

    // A playable character prefab owns its complete presentation profile.
    // Convention: prefabs/characters/<id>.nprefab resolves to
    // characters/<id>/character.xml; the profile validates the owning prefab.
    class CharacterPrefabProfile {
        static #cache=new Map();

        static load(prefab) {
            if(typeof prefab!=="string" ||
               !/^prefabs\/characters\/[A-Za-z0-9_-]+\.nprefab$/.test(prefab))
                throw new TypeError("Character prefab must use prefabs/characters/<id>.nprefab");
            if(this.#cache.has(prefab))return this.#cache.get(prefab);
            const id=prefab.slice("prefabs/characters/".length,-".nprefab".length);
            const path="characters/"+id+"/character.xml";
            const xml=Assets.readAnimationManifest(path);
            if(typeof xml!=="string" || xml.length>262144 ||
               /<!DOCTYPE|<!ENTITY|<!--/.test(xml))
                throw new Error("Invalid character XML: "+path);
            const body=xml.replace(/^\s*<\?xml\s+[^>]*\?>\s*/,"").trim();
            const root=body.match(/^<Character\s+([^<>]+)>([\s\S]*?)<\/Character>$/);
            if(!root)throw new Error("Invalid character profile root: "+path);
            const parse=(attributes) => {
                const output={};
                const expression=/([A-Za-z][A-Za-z0-9_]*)="([^"<>]*)"/g;
                let match;
                while((match=expression.exec(attributes))!==null) {
                    if(Object.hasOwn(output,match[1]))
                        throw new Error("Duplicate character profile attribute");
                    output[match[1]]=match[2];
                }
                if(attributes.replace(expression,"").trim())
                    throw new Error("Malformed character profile attributes: "+path);
                return output;
            };
            const header=parse(root[1]);
            if(header.version!=="1" || header.prefab!==prefab)
                throw new Error("Character profile does not match prefab: "+path);
            // A variant may reuse another character's rig and source data.
            const resourceId=header.resourceOwner??id;
            if(!/^[A-Za-z0-9_-]{1,72}$/.test(resourceId))
                throw new Error("Invalid character resource owner: "+path);
            const tags=root[2].trim().match(/<[^>]+>|[^<]+/g)??[];
            const data={};
            for(const value of tags) {
                const tag=value.trim();
                if(!tag)continue;
                const match=tag.match(/^<(Resources|States|Locomotion|Presentation)\s+([^<>]+)\/>$/);
                if(!match || Object.hasOwn(data,match[1]))
                    throw new Error("Unsupported character profile element: "+path);
                data[match[1]]=parse(match[2]);
            }
            if(!data.Resources || !data.Resources.animationLibrary)
                throw new Error("Character requires resources and an animation catalog");
            const resources=data.Resources;
            for(const [key,suffix] of Object.entries({
                model:".ydd",skeleton:".ymt",material:".ymat",textures:".ytd"
            })) {
                if(typeof resources[key]!=="string" ||
                   !resources[key].startsWith("characters/"+resourceId+"/") ||
                   !resources[key].endsWith(suffix) ||
                   resources[key].includes("..") ||
                   resources[key].includes("\\"))
                    throw new Error("Invalid character resource "+key+": "+path);
            }
            // Opt-in character AnimationGraph is a VFS resource rather than
            // a numeric locomotion constant. Default stays direct YCD.
            if(resources.locomotionGraph!==undefined &&
               (typeof resources.locomotionGraph!=="string" ||
                !resources.locomotionGraph.startsWith("characters/"+resourceId+"/animations/") ||
                !/^[A-Za-z0-9_./-]+\.nagraph\.xml$/.test(resources.locomotionGraph) ||
                resources.locomotionGraph.includes("..")))
                throw new Error("Invalid character native locomotion Blend2D graph");
            const ownerRoot="characters/"+resourceId+"/";
            const ownLibrary=ownerRoot+"animations/animations.xml";
            const variantLibrary=ownerRoot+"variants/"+id+"/animations/animations.xml";
            if(resources.animationLibrary!==ownLibrary &&
               resources.animationLibrary!==variantLibrary)
                throw new Error("Character animation library must belong to its prefab");
            const states=data.States??{};
            for(const value of Object.values(states))
                if(!/^[A-Za-z0-9_-]{1,96}$/.test(value))
                    throw new Error("Invalid character state: "+path);
            const locomotion={};
            for(const [name,value] of Object.entries(data.Locomotion??{})) {
                const number=Number(value);
                if(!Number.isFinite(number) || number<0 || number>100)
                    throw new Error("Invalid locomotion setting "+name+": "+path);
                locomotion[name]=number;
            }
            // Source skeletons may face -Z, while the native Pawn and
            // Endorphin velocity use +Z forward. Keep the visual yaw
            // conversion in the character profile, not in the renderer.
            const authoredPresentation=data.Presentation??{};
            const axis=authoredPresentation.forwardAxis??"+Z";
            const yawSign=Number(authoredPresentation.yawSign??1);
            const yawOffsetDegrees=Number(
                authoredPresentation.yawOffsetDegrees??0);
            if(!["+Z","-Z"].includes(axis) ||
               (yawSign!==1 && yawSign!==-1) ||
               !Number.isFinite(yawOffsetDegrees) ||
               Math.abs(yawOffsetDegrees)>360)
                throw new Error("Invalid character presentation basis: "+path);
            const presentation=Object.freeze({
                forwardAxis:axis,yawSign,yawOffsetDegrees
            });
            const resolved=AnimationCatalog.resolve(resources);
            const names=new Set(resolved.animations.map(item=>item.name));
            const missingAnimations=Object.freeze(
                [...new Set(Object.values(states).filter(clip=>!names.has(clip)))]);
            const animationReady=names.size>0 && missingAnimations.length===0;
            const tuning={};
            const mapping={
                movementThreshold:"walkSpeed",walkToRun:"walkToRun",
                runToSprint:"runToSprint",hysteresis:"gaitHysteresis",
                smoothingSeconds:"headingSeconds"
            };
            for(const [source,target] of Object.entries(mapping))
                if(Object.hasOwn(locomotion,source))
                    tuning[target]=locomotion[source];
            const profile=Object.freeze({
                characterId:id,resourceOwner:resourceId,prefab,
                presentation,resources:resolved,
                states:Object.freeze(states),
                locomotion:Object.freeze(locomotion),
                tuning:Object.freeze(tuning),
                animationReady,missingAnimations
            });
            this.#cache.set(prefab,profile);
            return profile;
        }
    }

    // Project-owned player definitions are registered exactly once by
    // scripts/playerConfig.js, before all root lifecycle scripts. No named
    // character, model or input mapping is compiled into the engine.
    class PlayerService {
        #config = null;
        #index = -1;
        #paused = false;

        constructor() { Object.freeze(this); }

        configure(definition) {
            if (this.#config !== null)
                throw new Error("Player config already registered");
            if (!definition || typeof definition !== "object" ||
                typeof definition.enabled !== "boolean")
                throw new TypeError("playerConfig.js must specify enabled:boolean");
            const freezeTree = value => {
                if (!value || typeof value !== "object") return value;
                if (Array.isArray(value)) return Object.freeze(value.map(freezeTree));
                const result = {};
                for (const [key, item] of Object.entries(value))
                    result[key] = freezeTree(item);
                return Object.freeze(result);
            };
            if(definition.character?.prefab &&
               !definition.character.resources &&
               /^prefabs\/characters\/[A-Za-z0-9_-]+\.nprefab$/.test(
                   definition.character.prefab)) {
                const profile=CharacterPrefabProfile.load(definition.character.prefab);
                if(definition.enabled && !profile.animationReady)
                    throw new Error("Character "+definition.character.prefab+
                        " has no complete playable YCD animation library; missing: "+
                        (profile.missingAnimations.length?
                         profile.missingAnimations.join(", ") : "all clips")+".");
                definition={...definition,character:
                    composeCharacterProfile(profile,definition.character)};
            } else if(definition.character?.resources?.animationLibrary) {
                const resources=AnimationCatalog.resolve(definition.character.resources);
                definition={...definition,character:{...definition.character,resources}};
            }
            this.#config = freezeTree(definition);
            return this.#config;
        }

        switchCharacter(prefab) {
            if (this.#config===null || !this.#config.enabled)
                throw new Error("Character switch requires an enabled Player");
            if (typeof prefab!=="string" ||
                !/^prefabs\/characters\/[A-Za-z0-9_-]+\.nprefab$/.test(prefab))
                throw new TypeError("Invalid character prefab path");
            if (this.#config.character?.prefab===prefab)
                return this.#config.character;
            const next=CharacterPrefabProfile.load(prefab);
            if (!next.animationReady)
                throw new Error("Character "+prefab+" is missing YCD animations: "+
                    next.missingAnimations.join(", "));
            const name=this.#config.character?.entityName??"SkeletalMesh";
            if (typeof Scene!=="undefined" && typeof Scene.findByName==="function" &&
                Scene.findByName(name))
                throw new Error("Switch requires a dynamic visual. Remove authored "+name);
            const descriptor=NorthStar.sceneTypes.Prefab.readDescriptor(prefab);
            const roots=descriptor?.objects?.filter(item=>item?.parent==="0")??[];
            if (roots.length!==1 || roots[0].asset!==next.resources.model)
                throw new Error("Character prefab mesh disagrees with character.xml");
            const old=this.#config.character;
            const character=Object.freeze({
                ...next,
                entityName:old.entityName,
                renderedByProject:old.renderedByProject,
                firstPersonViewmodel:old.firstPersonViewmodel,
                headLook:old.headLook,
                hideInFirstPerson:old.hideInFirstPerson,
                footsteps:old.footsteps
            });
            this.#config=Object.freeze({...this.#config,character});
            return character;
        }

        get config() {
            if (!this.#config) throw new Error("playerConfig.js was not evaluated");
            return this.#config;
        }
        get enabled() { return this.#config !== null && this.#config.enabled; }
        get index() { return this.#index; }
        setIndex(index) {
            if (!Number.isSafeInteger(index) || index < -1)
                throw new RangeError("Invalid player scene index");
            this.#index = index;
        }
        get paused() { return this.#paused; }
        setPaused(value) {
            if (typeof value !== "boolean") throw new TypeError("paused must be boolean");
            this.#paused = value;
        }
        reset() {
            this.#index = -1;
            this.#paused = false;
        }
    }

    // Public class exports consumed by project imports from @northstar/engine.
    // Calls remain provider-neutral and pass through replaceable engine.* APIs.

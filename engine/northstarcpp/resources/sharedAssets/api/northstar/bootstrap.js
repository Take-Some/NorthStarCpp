// NorthStarCpp shared scripting SDK: class-based, per-context services.
// Loads before scripts/character/Character.js, scripts/camera/playerCamera.js and project scripts.
// Only thin engine API contracts are required; gameplay remains project-owned.
(() => {
    "use strict";

    if (Object.prototype.hasOwnProperty.call(globalThis, "NorthStar"))
        throw new Error("NorthStar shared script API already registered");
    // One engine-owned validation contract. All high-level service facades
    // delegate to host providers; no secondary physics/scene implementation.
    class Contracts {
        static options(value, label = "Options") {
            if (value === null || typeof value !== "object" ||
                Array.isArray(value))
                throw new TypeError(label + " must be an object");
            return value;
        }
        static number(value, label, min = -Infinity, max = Infinity) {
            if (typeof value !== "number" || !Number.isFinite(value) ||
                value < min || value > max)
                throw new RangeError(label + " must be a finite number within " +
                    min + ".." + max);
            return value;
        }
        static identifier(value, label = "Identifier") {
            if (typeof value !== "string" ||
                !/^[a-zA-Z0-9_.:-]{1,80}$/.test(value))
                throw new TypeError(label + " must be a valid identifier");
            return value;
        }
        static index(value, label = "Scene index") {
            if (!Number.isSafeInteger(value) || value < 0)
                throw new RangeError(label + " must be a nonnegative integer");
            return value;
        }
        static vector(value, label = "Vector3", maxAbs = 1e6) {
            if (!value || typeof value !== "object" || Array.isArray(value))
                throw new TypeError(label + " must be {x,y,z}");
            for (const axis of ["x","y","z"])
                Contracts.number(value[axis], label + "." + axis, -maxAbs, maxAbs);
            return value;
        }
        static vfs(path, extension, prefix = "") {
            if (typeof path !== "string" || path.length > 512 ||
                !/^[a-zA-Z0-9_./-]+$/.test(path) ||
                path.startsWith("/") || path.includes("..") || path.includes("//") ||
                (prefix && !path.startsWith(prefix)) ||
                (extension && !path.endsWith(extension)))
                throw new TypeError("Invalid project-relative VFS asset path: " + path);
            return path;
        }
    }
    class CameraViewController {
        #toggleKey;
        #transitionSeconds;
        #initialMode;
        #minDistance;
        #maxDistance;
        #wheelStep;
        #previousKeyDown = false;
        #followDistance = null;
        #started = false;

        constructor(options = {}) {
            this.#toggleKey = options.toggleKey === undefined ? 86 : options.toggleKey;
            this.#transitionSeconds = options.transitionSeconds === undefined
                ? 0.45 : options.transitionSeconds;
            this.#initialMode = options.initialMode || "first_person";
            this.#minDistance = options.minDistance === undefined ? 1.5 : options.minDistance;
            this.#maxDistance = options.maxDistance === undefined ? 12 : options.maxDistance;
            this.#wheelStep = options.wheelStep === undefined ? 0.7 : options.wheelStep;

            if (!Number.isInteger(this.#toggleKey) || this.#toggleKey < 0 ||
                this.#toggleKey > 255)
                throw new RangeError("Camera toggle key must be a virtual-key code (0..255)");
            this.#validateDuration(this.#transitionSeconds);
            if (!CameraViewController.MODES.includes(this.#initialMode))
                throw new RangeError("Invalid initial camera view");
            if (!Number.isFinite(this.#minDistance) || this.#minDistance < 0.5 ||
                !Number.isFinite(this.#maxDistance) ||
                this.#maxDistance <= this.#minDistance || this.#maxDistance > 100)
                throw new RangeError("Camera follow distance must be within 0.5..100 metres");
            if (!Number.isFinite(this.#wheelStep) || this.#wheelStep <= 0 ||
                this.#wheelStep > 10)
                throw new RangeError("Camera wheel step must be within (0, 10] metres");

            Object.freeze(this);
        }

        static get MODES() { return ["first_person", "third_person"]; }

        #validateDuration(value) {
            if (!Number.isFinite(value) || value < 0 || value > 10)
                throw new RangeError("Camera transition duration must be 0..10 seconds");
        }

        #clamp(value) {
            return Math.max(this.#minDistance, Math.min(this.#maxDistance, value));
        }

        #initializeDistance() {
            const current = Camera.followDistance();
            if (!Number.isFinite(current))
                throw new RangeError("Camera follow distance is not finite");
            this.#followDistance = this.#clamp(current);
            if (this.#followDistance !== current)
                Camera.setFollowDistance(this.#followDistance);
        }

        start() {
            this.#initializeDistance();
            // A key held during startup must not immediately reverse the view.
            this.#previousKeyDown = Input.isDown(this.#toggleKey);
            Camera.setMode(this.#initialMode, 0);
            this.#started = true;
        }

        stop() {
            this.#started = false;
            this.#previousKeyDown = false;
        }

        mode() { return Camera.mode(); }

        distance() {
            if (this.#followDistance === null) this.#initializeDistance();
            return this.#followDistance;
        }

        setMode(mode, duration = this.#transitionSeconds) {
            if (!CameraViewController.MODES.includes(mode))
                throw new RangeError("Unknown camera view");
            this.#validateDuration(duration);
            Camera.setMode(mode, duration);
            return mode;
        }

        toggle() {
            return this.setMode(this.mode() === "first_person"
                ? "third_person" : "first_person");
        }

        update() {
            if (!this.#started) return;
            const down = Input.isDown(this.#toggleKey);
            if (down && !this.#previousKeyDown) this.toggle();
            this.#previousKeyDown = down;

            // Wheel units are signed, fractional notches. Positive is closer.
            const steps = Input.wheelDelta();
            if (!Number.isFinite(steps))
                throw new RangeError("Non-finite camera wheel input");
            if (this.mode() !== "third_person" || steps === 0) return;
            if (this.#followDistance === null) this.#initializeDistance();
            const next = this.#clamp(this.#followDistance - steps * this.#wheelStep);
            if (next !== this.#followDistance) {
                Camera.setFollowDistance(next);
                this.#followDistance = next;
            }
        }
    }

    class CameraService {
        #defaultScript = null;

        constructor() {
            Object.defineProperty(this, "ViewController", {
                value: CameraViewController, enumerable: true
            });
            Object.freeze(this);
        }

        createViewController(options = {}) {
            return new CameraViewController(options);
        }

        installDefaultScript(ScriptType) {
            if (this.#defaultScript !== null)
                throw new Error("Default player camera script is already installed");
            if (typeof ScriptType !== "function")
                throw new TypeError("Default camera script must be a class");
            const instance = new ScriptType();
            instance.install();
            this.#defaultScript = instance;
            return instance;
        }

        get defaultScript() { return this.#defaultScript; }
    }

    // A module registers exactly one class. This service is allocated once
    // per V8 context; instances retain their own private runtime state.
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
    // Generated by tools/qa/cook_character_population.py.
    const PopulationCatalog = [
  {
    "id": "casual_walker",
    "prefab": "prefabs/characters/female_casual_02.nprefab",
    "model": "characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd",
    "slots": {
      "Accessories": "characters/accessories/scarf_denim/models/scarf_denim.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": false
  },
  {
    "id": "corporate_dispatcher",
    "prefab": "prefabs/characters/female_corporate_01.nprefab",
    "model": "characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd",
    "slots": {
      "Accessories": "characters/accessories/necklace_gold/models/necklace_gold.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": false
  },
  {
    "id": "corporate_field_agent",
    "prefab": "prefabs/characters/female_corporate_01.nprefab",
    "model": "characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd",
    "slots": {
      "Hair": "characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd",
      "UpperBody": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
      "LowerBody": "characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd",
      "Footwear": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
      "Accessories": "characters/accessories/urban_gold_gear/models/urban_gold_gear.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": true
  },
  {
    "id": "corporate_security",
    "prefab": "prefabs/characters/female_corporate_01.nprefab",
    "model": "characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd",
    "slots": {
      "Hair": "characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd",
      "UpperBody": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
      "LowerBody": "characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd",
      "Footwear": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
      "Accessories": "characters/accessories/cap_urban/models/cap_urban.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": false
  },
  {
    "id": "executive_assistant",
    "prefab": "prefabs/characters/female_corporate_01.nprefab",
    "model": "characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd",
    "slots": {
      "Hair": "characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd",
      "LowerBody": "characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd",
      "Accessories": "characters/accessories/corporate_gold_cap/models/corporate_gold_cap.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": false
  },
  {
    "id": "field_medic",
    "prefab": "prefabs/characters/female_streetworn_01.nprefab",
    "model": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
    "slots": {
      "Hair": "characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd",
      "UpperBody": "characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd",
      "Footwear": "characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd",
      "Accessories": "characters/accessories/cap_urban/models/cap_urban.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": false
  },
  {
    "id": "garage_mechanic",
    "prefab": "prefabs/characters/female_casual_02.nprefab",
    "model": "characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd",
    "slots": {
      "Hair": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
      "UpperBody": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
      "LowerBody": "characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd",
      "Footwear": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
      "Accessories": "characters/accessories/scarf_denim/models/scarf_denim.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": false
  },
  {
    "id": "junction_traveler",
    "prefab": "prefabs/characters/female_casual_02.nprefab",
    "model": "characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd",
    "slots": {
      "Hair": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
      "UpperBody": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
      "LowerBody": "characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd",
      "Footwear": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
      "Accessories": "characters/accessories/nomad_full_gear/models/nomad_full_gear.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": true
  },
  {
    "id": "market_vendor",
    "prefab": "prefabs/characters/female_casual_02.nprefab",
    "model": "characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd",
    "slots": {
      "Hair": "characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd",
      "LowerBody": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
      "Accessories": "characters/accessories/necklace_gold/models/necklace_gold.ydd",
      "UpperBody": "characters/garments/casual_tank/models/casual_tank.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": false
  },
  {
    "id": "night_market_runner",
    "prefab": "prefabs/characters/female_punk_01.nprefab",
    "model": "characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd",
    "slots": {
      "Hair": "characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd",
      "LowerBody": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
      "Accessories": "characters/accessories/street_cap_scarf/models/street_cap_scarf.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": true
  },
  {
    "id": "night_runner",
    "prefab": "prefabs/characters/female_punk_01.nprefab",
    "model": "characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd",
    "slots": {
      "Hair": "characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd",
      "LowerBody": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
      "Accessories": "characters/accessories/nomad_cap_goggles/models/nomad_cap_goggles.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": false
  },
  {
    "id": "nomad_scout",
    "prefab": "prefabs/characters/female_streetworn_01.nprefab",
    "model": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
    "slots": {
      "Hair": "characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd",
      "LowerBody": "characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd",
      "Accessories": "characters/accessories/nomad_full_gear/models/nomad_full_gear.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": true
  },
  {
    "id": "nomad_traveler",
    "prefab": "prefabs/characters/female_streetworn_01.nprefab",
    "model": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
    "slots": {
      "Hair": "characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd",
      "LowerBody": "characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd",
      "Accessories": "characters/accessories/street_scarf_goggles/models/street_scarf_goggles.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": false
  },
  {
    "id": "punk_junction",
    "prefab": "prefabs/characters/female_punk_01.nprefab",
    "model": "characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd",
    "slots": {
      "Accessories": "characters/accessories/punk_gold_goggles/models/punk_gold_goggles.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": false
  },
  {
    "id": "street_courier",
    "prefab": "prefabs/characters/female_streetworn_01.nprefab",
    "model": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
    "slots": {
      "Accessories": "characters/accessories/street_cap_scarf/models/street_cap_scarf.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": true
  },
  {
    "id": "street_rocker",
    "prefab": "prefabs/characters/female_punk_01.nprefab",
    "model": "characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd",
    "slots": {
      "LowerBody": "characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd",
      "Footwear": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
      "Accessories": "characters/accessories/punk_gold_goggles/models/punk_gold_goggles.ydd",
      "UpperBody": "characters/garments/misty_blouse/models/misty_blouse.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": false
  },
  {
    "id": "street_walker",
    "prefab": "prefabs/characters/female_streetworn_01.nprefab",
    "model": "characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd",
    "slots": {
      "Accessories": "characters/accessories/goggles_nomad/models/goggles_nomad.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": false
  },
  {
    "id": "urban_technician",
    "prefab": "prefabs/characters/female_casual_02.nprefab",
    "model": "characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd",
    "slots": {
      "Accessories": "characters/accessories/urban_gold_gear/models/urban_gold_gear.ydd"
    },
    "rig": "female_base",
    "graph": "characters/humanoid/variants/female_urban_01/animations/population_locomotion.nagraph.xml",
    "candidate": true
  }
];
    // Generated wardrobe data; do not edit individual SDK fragments.
    // Emitter: tools/dev/generate_wardrobe_catalog.py; data: characters/wardrobe/repository.json.
    const WardrobeCatalog = JSON.parse("{\"schema\":\"northstar.character.wardrobe.repository.v3\",\"items\":[],\"bundles\":[],\"bases\":[],\"upperBundles\":[],\"hairProfiles\":[],\"compatibility\":{\"rig\":\"exact skeleton and mesh basis\",\"headwear\":\"short pixie only; visual QA pending\",\"neckwear\":\"mutually exclusive\",\"nativeSlots\":6},\"excluded\":[],\"visualCombinationApproval\":false}");
    // Generated wardrobe data; do not edit individual SDK fragments.
    // Emitter: tools/dev/generate_wardrobe_catalog.py; data: characters/wardrobe/repository.json.
    WardrobeCatalog["items"].push(...JSON.parse("[{\"id\":\"female_casual_02_head\",\"category\":\"Head\",\"model\":\"characters/wardrobe/Head/female_casual_02_head.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd\"],\"sections\":[\"neck_skinned\",\"face_skinned\",\"face_details_skinned\"],\"vertices\":7361,\"triangles\":13416,\"sha256\":\"4a314d0737bb1a1450ee9844d9d8c51c750acc008a38fd6222f6c746229418c9\",\"style\":\"casual\",\"hairFit\":\"unknown\"},{\"id\":\"female_casual_02_hair\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/female_casual_02_hair.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd\"],\"sections\":[\"hair_pixie_0_skinned\",\"hair_pixie_1_skinned\",\"hair_pixie_2_skinned\"],\"vertices\":15815,\"triangles\":15142,\"sha256\":\"a4b5cb774df880b49a204a9d5139a79b970db1b272fcd5618de1071fe3ffa5d6\",\"style\":\"casual\",\"hairFit\":\"short\"},{\"id\":\"female_casual_02_upperbody\",\"category\":\"UpperBody\",\"model\":\"characters/wardrobe/UpperBody/female_casual_02_upperbody.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd\"],\"sections\":[\"hands_skinned\",\"shirt_casual_0_skinned\"],\"vertices\":5700,\"triangles\":10054,\"sha256\":\"1e4426351ad0d9c01c126d7d20a36132bc4766c3e013ee114a798a8fb4f8c709\",\"style\":\"casual\",\"hairFit\":\"unknown\"},{\"id\":\"female_casual_02_lowerbody\",\"category\":\"LowerBody\",\"model\":\"characters/wardrobe/LowerBody/female_casual_02_lowerbody.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd\"],\"sections\":[\"jeans_skinned\"],\"vertices\":4612,\"triangles\":6364,\"sha256\":\"c98185b34921e2725820de9b5908466acd64daeb678947fef55632758a598025\",\"style\":\"casual\",\"hairFit\":\"unknown\"},{\"id\":\"female_casual_02_footwear\",\"category\":\"Footwear\",\"model\":\"characters/wardrobe/Footwear/female_casual_02_footwear.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd\"],\"sections\":[\"sneakers_body_skinned\",\"sneakers_details_skinned\"],\"vertices\":4736,\"triangles\":6420,\"sha256\":\"920cd95782f0b0af164ef92ad422c515fb6a110c040af2590c846a25e9fd8162\",\"style\":\"casual\",\"hairFit\":\"unknown\"},{\"id\":\"female_casual_02_inner\",\"category\":\"InnerTop\",\"model\":\"characters/wardrobe/InnerTop/female_casual_02_inner.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd\"],\"sections\":[\"shirt_casual_0_skinned\"],\"vertices\":2898,\"triangles\":5120,\"sha256\":\"9b2859173b69e9f6423b17f3296213ef5cdd96527c4c9b1e68a0b6149ddb01bc\",\"style\":\"casual\"},{\"id\":\"female_corporate_01_head\",\"category\":\"Head\",\"model\":\"characters/wardrobe/Head/female_corporate_01_head.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd\"],\"sections\":[\"neck_skinned\",\"face_business_0_skinned\"],\"vertices\":7349,\"triangles\":13416,\"sha256\":\"c2806baec57cdc304e82b2e0fc3894cd5ae863306c2df74c9056ce73e34310c1\",\"style\":\"corporate\",\"hairFit\":\"unknown\"},{\"id\":\"female_corporate_01_hair\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/female_corporate_01_hair.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd\"],\"sections\":[\"hair_corporate_0_skinned\"],\"vertices\":15064,\"triangles\":14356,\"sha256\":\"fa9a41c44de912fa7e46be3ce3967549aafc7326d7d7f07a30b9126521ae335d\",\"style\":\"corporate\",\"hairFit\":\"unknown\"},{\"id\":\"female_corporate_01_upperbody\",\"category\":\"UpperBody\",\"model\":\"characters/wardrobe/UpperBody/female_corporate_01_upperbody.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd\"],\"sections\":[\"hands_skinned\",\"shirt_business_0_skinned\",\"jacket_business_0_skinned\",\"jacket_business_1_skinned\",\"jacket_business_2_skinned\",\"jacket_business_3_skinned\"],\"vertices\":15032,\"triangles\":24732,\"sha256\":\"cb7ebf5ab9dc9ccf1eb4264f2595b45ef5186cc5135b4c29800f41509c900748\",\"style\":\"corporate\",\"hairFit\":\"unknown\"},{\"id\":\"female_corporate_01_lowerbody\",\"category\":\"LowerBody\",\"model\":\"characters/wardrobe/LowerBody/female_corporate_01_lowerbody.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd\"],\"sections\":[\"jeans_skinned\"],\"vertices\":4612,\"triangles\":6364,\"sha256\":\"312d9394da23b83faa0bb3792c69302a18e1d352b68195b68c0cd829f93c9f70\",\"style\":\"corporate\",\"hairFit\":\"unknown\"},{\"id\":\"female_corporate_01_footwear\",\"category\":\"Footwear\",\"model\":\"characters/wardrobe/Footwear/female_corporate_01_footwear.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd\"],\"sections\":[\"shoes_business_0_skinned\"],\"vertices\":1244,\"triangles\":1904,\"sha256\":\"889af68d6b620cd716b486a59a6bb73ff2b1d0b553d831ffbd271fe475be47b4\",\"style\":\"corporate\",\"hairFit\":\"unknown\"},{\"id\":\"female_corporate_01_inner\",\"category\":\"InnerTop\",\"model\":\"characters/wardrobe/InnerTop/female_corporate_01_inner.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd\"],\"sections\":[\"shirt_business_0_skinned\"],\"vertices\":3946,\"triangles\":7054,\"sha256\":\"387f0bbeab3e80cd5572d78156f977f53bcc5b32c3a9514c40fc636468e38141\",\"style\":\"corporate\"},{\"id\":\"female_corporate_01_outer\",\"category\":\"Outerwear\",\"model\":\"characters/wardrobe/Outerwear/female_corporate_01_outer.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd\"],\"sections\":[\"jacket_business_0_skinned\",\"jacket_business_1_skinned\",\"jacket_business_2_skinned\",\"jacket_business_3_skinned\"],\"vertices\":8284,\"triangles\":12744,\"sha256\":\"75420a57e145b939e47d9e7c0ce7538a37c765ae89103c451b4170c2e76dbda3\",\"style\":\"corporate\"},{\"id\":\"female_punk_01_head\",\"category\":\"Head\",\"model\":\"characters/wardrobe/Head/female_punk_01_head.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd\"],\"sections\":[\"neck_skinned\",\"face_skinned\",\"face_details_skinned\"],\"vertices\":7361,\"triangles\":13416,\"sha256\":\"28975848003984c49c47ab4ef109ebe134dcf9e743196fec0fc9ee239b8ed39a\",\"style\":\"punk\",\"hairFit\":\"unknown\"},{\"id\":\"female_punk_01_hair\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/female_punk_01_hair.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd\"],\"sections\":[\"hair_pixie_0_skinned\",\"hair_pixie_1_skinned\",\"hair_pixie_2_skinned\"],\"vertices\":15815,\"triangles\":15142,\"sha256\":\"973077e100aecc3a39940e11463fefdb41c3c4e669de0ef4d575ca1788d6076d\",\"style\":\"punk\",\"hairFit\":\"short\"},{\"id\":\"female_punk_01_upperbody\",\"category\":\"UpperBody\",\"model\":\"characters/wardrobe/UpperBody/female_punk_01_upperbody.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd\"],\"sections\":[\"hands_skinned\",\"shirt_punk_0_skinned\",\"shirt_punk_1_skinned\",\"shirt_punk_2_skinned\",\"shirt_punk_3_skinned\",\"jacket_punk_0_skinned\",\"jacket_punk_1_skinned\"],\"vertices\":15478,\"triangles\":24658,\"sha256\":\"1c96559c9e20dc659efd60a52236a45c14e8a4eef6d18b7854964d278ff0921d\",\"style\":\"punk\",\"hairFit\":\"unknown\"},{\"id\":\"female_punk_01_lowerbody\",\"category\":\"LowerBody\",\"model\":\"characters/wardrobe/LowerBody/female_punk_01_lowerbody.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd\"],\"sections\":[\"pants_punk_0_skinned\",\"pants_punk_1_skinned\"],\"vertices\":15086,\"triangles\":23530,\"sha256\":\"8acab0d09f28b597c9a7fee28354ddce6e7ddff93dab96cd4c5ba951dc75683f\",\"style\":\"punk\",\"hairFit\":\"unknown\"},{\"id\":\"female_punk_01_footwear\",\"category\":\"Footwear\",\"model\":\"characters/wardrobe/Footwear/female_punk_01_footwear.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd\"],\"sections\":[\"shoes_boots_0_skinned\",\"shoes_boots_1_skinned\"],\"vertices\":8945,\"triangles\":12671,\"sha256\":\"b91737992c30f8ce90f6f53be4dac2cc706bc3a50579b36ea04448ec78c71819\",\"style\":\"punk\",\"hairFit\":\"unknown\"},{\"id\":\"female_punk_01_inner\",\"category\":\"InnerTop\",\"model\":\"characters/wardrobe/InnerTop/female_punk_01_inner.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd\"],\"sections\":[\"shirt_punk_0_skinned\",\"shirt_punk_1_skinned\",\"shirt_punk_2_skinned\",\"shirt_punk_3_skinned\"],\"vertices\":5936,\"triangles\":8320,\"sha256\":\"ac2b6e2d9275f884e75fefe2b0d954a2ad5b396f145c6a1cf854d129ccb0a332\",\"style\":\"punk\"},{\"id\":\"female_punk_01_outer\",\"category\":\"Outerwear\",\"model\":\"characters/wardrobe/Outerwear/female_punk_01_outer.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd\"],\"sections\":[\"jacket_punk_0_skinned\",\"jacket_punk_1_skinned\"],\"vertices\":6740,\"triangles\":11404,\"sha256\":\"6dfcfb98e15532c8d94376ad880ffa31d6b13aa799ef1cd4e03b7aee97307b6e\",\"style\":\"punk\"},{\"id\":\"female_streetworn_01_head\",\"category\":\"Head\",\"model\":\"characters/wardrobe/Head/female_streetworn_01_head.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd\"],\"sections\":[\"neck_skinned\",\"face_street_0_skinned\"],\"vertices\":7351,\"triangles\":13416,\"sha256\":\"9d78884444cf90658227ab745fbe774b10a34ee12571803b5f6ccbd8f3d2a374\",\"style\":\"streetworn\",\"hairFit\":\"unknown\"},{\"id\":\"female_streetworn_01_hair\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/female_streetworn_01_hair.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd\"],\"sections\":[\"hair_skinned\"],\"vertices\":15479,\"triangles\":14548,\"sha256\":\"cd56c7a9d136569ab33e535e869f8b59e20eeaa21d42941482444b8c6e39ebf5\",\"style\":\"streetworn\",\"hairFit\":\"unknown\"},{\"id\":\"female_streetworn_01_upperbody\",\"category\":\"UpperBody\",\"model\":\"characters/wardrobe/UpperBody/female_streetworn_01_upperbody.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd\"],\"sections\":[\"hands_skinned\",\"shirt_workwear_0_skinned\",\"shirt_workwear_1_skinned\",\"jacket_street_0_skinned\",\"jacket_street_1_skinned\"],\"vertices\":15000,\"triangles\":24229,\"sha256\":\"6de4a290878165653c988eb47348613c9bfedb8fa027143adbe8f7cf52ee41d0\",\"style\":\"streetworn\",\"hairFit\":\"unknown\"},{\"id\":\"female_streetworn_01_lowerbody\",\"category\":\"LowerBody\",\"model\":\"characters/wardrobe/LowerBody/female_streetworn_01_lowerbody.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd\"],\"sections\":[\"pants_street_0_skinned\"],\"vertices\":5314,\"triangles\":9580,\"sha256\":\"8f02994636c575c4d1153f83b86aed10464f3b58a8000ff4c356e065c6cd4a2e\",\"style\":\"streetworn\",\"hairFit\":\"unknown\"},{\"id\":\"female_streetworn_01_footwear\",\"category\":\"Footwear\",\"model\":\"characters/wardrobe/Footwear/female_streetworn_01_footwear.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd\"],\"sections\":[\"shoes_boots_0_skinned\",\"shoes_boots_1_skinned\"],\"vertices\":8945,\"triangles\":12671,\"sha256\":\"5a04658bb99a4e78b18a366c96ed3312af74cdbdfd977091bebdcaa28dd5a806\",\"style\":\"streetworn\",\"hairFit\":\"unknown\"},{\"id\":\"female_streetworn_01_inner\",\"category\":\"InnerTop\",\"model\":\"characters/wardrobe/InnerTop/female_streetworn_01_inner.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd\"],\"sections\":[\"shirt_workwear_0_skinned\",\"shirt_workwear_1_skinned\"],\"vertices\":3378,\"triangles\":5808,\"sha256\":\"c4c1e0f7cdcf6c1ccf6a3412054fc9f7aa035a982ead480f1758160238b87a2e\",\"style\":\"streetworn\"},{\"id\":\"female_streetworn_01_outer\",\"category\":\"Outerwear\",\"model\":\"characters/wardrobe/Outerwear/female_streetworn_01_outer.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd\"],\"sections\":[\"jacket_street_0_skinned\",\"jacket_street_1_skinned\"],\"vertices\":8820,\"triangles\":13487,\"sha256\":\"858296ae6337031d4550c9677e1f6ccf335e1ba2af720917f408297c989cea0c\",\"style\":\"streetworn\"},{\"id\":\"female_urban_01_head\",\"category\":\"Head\",\"model\":\"characters/wardrobe/Head/female_urban_01_head.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd\"],\"sections\":[\"neck_skinned\",\"face_skinned\",\"face_details_skinned\"],\"vertices\":7361,\"triangles\":13416,\"sha256\":\"7aa1470bbffd2f98d4437015c914f05125732459449a5d85537309b9d7324841\",\"style\":\"urban\",\"hairFit\":\"unknown\"},{\"id\":\"female_urban_01_hair\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/female_urban_01_hair.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd\"],\"sections\":[\"hair_skinned\"],\"vertices\":15479,\"triangles\":14548,\"sha256\":\"e6ec18ce38326cb339baaa47f1cddba1c5d4c002d9747650761d447065fdfb71\",\"style\":\"urban\",\"hairFit\":\"unknown\"},{\"id\":\"female_urban_01_upperbody\",\"category\":\"UpperBody\",\"model\":\"characters/wardrobe/UpperBody/female_urban_01_upperbody.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd\"],\"sections\":[\"hands_skinned\",\"sweater_body_skinned\",\"sweater_sleeves_skinned\",\"sweater_trim_skinned\",\"vest_body_skinned\",\"vest_trim_skinned\"],\"vertices\":13643,\"triangles\":23208,\"sha256\":\"8686585ab988d74c4d3ddefce574a2b6edbd90be417552818aa62e1f717bf6ad\",\"style\":\"urban\",\"hairFit\":\"unknown\"},{\"id\":\"female_urban_01_lowerbody\",\"category\":\"LowerBody\",\"model\":\"characters/wardrobe/LowerBody/female_urban_01_lowerbody.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd\"],\"sections\":[\"jeans_skinned\"],\"vertices\":4612,\"triangles\":6364,\"sha256\":\"b8596843af72ceb2c4a45ac5de3c3acb670022b0c54d938f21a26cfff2292499\",\"style\":\"urban\",\"hairFit\":\"unknown\"},{\"id\":\"female_urban_01_footwear\",\"category\":\"Footwear\",\"model\":\"characters/wardrobe/Footwear/female_urban_01_footwear.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd\"],\"sections\":[\"sneakers_body_skinned\",\"sneakers_details_skinned\"],\"vertices\":4736,\"triangles\":6420,\"sha256\":\"8e748e3db16b0c709cbbd106bc9cace35bd3a66c6c3a26da5cea7fe3256eadee\",\"style\":\"urban\",\"hairFit\":\"unknown\"},{\"id\":\"female_urban_01_inner\",\"category\":\"InnerTop\",\"model\":\"characters/wardrobe/InnerTop/female_urban_01_inner.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd\"],\"sections\":[\"sweater_body_skinned\",\"sweater_sleeves_skinned\",\"sweater_trim_skinned\"],\"vertices\":7678,\"triangles\":13218,\"sha256\":\"669bf6402b80add5e3d65237762431807baf74a19defeb2a6d79476373ed5df6\",\"style\":\"urban\"},{\"id\":\"female_urban_01_outer\",\"category\":\"Outerwear\",\"model\":\"characters/wardrobe/Outerwear/female_urban_01_outer.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd\"],\"sections\":[\"vest_body_skinned\",\"vest_trim_skinned\"],\"vertices\":3163,\"triangles\":5056,\"sha256\":\"20987e9ec61fe77e52c7dff5a9507b5c1d21cafd169f48655ad90781c5108def\",\"style\":\"urban\"},{\"id\":\"cap_player\",\"category\":\"Headwear\",\"model\":\"characters/wardrobe/Headwear/cap_player.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/accessories/cap_urban/models/cap_urban.ydd\"],\"sections\":[\"accessory_cap_player_0_skinned\"],\"vertices\":1987,\"triangles\":2376,\"sha256\":\"479cc19dd48789f9f17892a5dc43574547fac34ebc1839379c66433f78090633\",\"requiresHairFit\":\"short\"},{\"id\":\"goggles_nomad\",\"category\":\"Eyewear\",\"model\":\"characters/wardrobe/Eyewear/goggles_nomad.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/accessories/goggles_nomad/models/goggles_nomad.ydd\"],\"sections\":[\"accessory_goggles_nomad_0_skinned\"],\"vertices\":1474,\"triangles\":1982,\"sha256\":\"161d50600788c2dd11b324a2a2ab8f09fe4639d246a40b8381aa99e87b22b986\",\"requiresHairFit\":\"\"},{\"id\":\"necklace_valentino\",\"category\":\"Neckwear\",\"model\":\"characters/wardrobe/Neckwear/necklace_valentino.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/accessories/necklace_gold/models/necklace_gold.ydd\"],\"sections\":[\"accessory_necklace_valentino_0_skinned\"],\"vertices\":315,\"triangles\":288,\"sha256\":\"2ab33948e7c7945e04030c83b4375c4dbba4448ed3048c17cf775c7dbfb53c9e\",\"requiresHairFit\":\"\"},{\"id\":\"scarf_rogue\",\"category\":\"Neckwear\",\"model\":\"characters/wardrobe/Neckwear/scarf_rogue.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/accessories/scarf_denim/models/scarf_denim.ydd\"],\"sections\":[\"accessory_scarf_rogue_0_skinned\"],\"vertices\":1570,\"triangles\":2900,\"sha256\":\"f4ef2fb128f36821ec9abfed0946f8184f9d466bb7f5d350a26eb8f54ac5e1f7\",\"requiresHairFit\":\"\"},{\"id\":\"casual_tank\",\"category\":\"UpperBody\",\"model\":\"characters/wardrobe/UpperBody/casual_tank.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"characters/garments/casual_tank/models/casual_tank.ydd\",\"characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd\"],\"sections\":[\"hands_skinned\",\"upper_exposed_skin_stomach_skinned\",\"upper_exposed_skin_hips_skinned\",\"upper_exposed_skin_shoulders_skinned\",\"upper_exposed_skin_forearms_skinned\",\"shirt_casual_tank_0_skinned\",\"shirt_casual_tank_1_skinned\"],\"vertices\":15708,\"triangles\":25207,\"sha256\":\"64d4aa482d2079e1738b11fc4c4fd8ed2c24b9c90271b890664dcc01e8e4aea7\",\"style\":\"casual\",\"hairFit\":\"unknown\"},{\"id\":\"misty_blouse\",\"category\":\"UpperBody\",\"model\":\"characters/wardrobe/UpperBody/misty_blouse.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"characters/garments/misty_blouse/models/misty_blouse.ydd\",\"characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd\"],\"sections\":[\"hands_skinned\",\"shirt_misty_blouse_0_skinned\"],\"vertices\":12223,\"triangles\":21572,\"sha256\":\"a2992f4f3fd1b913972bb34f896da63a74a2ccf99f3ebc89dd406b90008eb84f\",\"style\":\"casual\",\"hairFit\":\"unknown\"},{\"id\":\"male_coverage_head\",\"category\":\"Head\",\"model\":\"characters/wardrobe/Head/male_coverage_head.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"characters/humanoid/variants/male_urban_01_coverage/models/male_urban_01_coverage.ydd\"],\"sections\":[\"head_head_0_skinned\",\"neck_skinned\"],\"vertices\":7432,\"triangles\":13542,\"sha256\":\"914180d82d9f8c9b21185f0cc80e4099d24ebbd24501d36a607b9e04997119ae\"},{\"id\":\"male_coverage_lowerbody\",\"category\":\"LowerBody\",\"model\":\"characters/wardrobe/LowerBody/male_coverage_lowerbody.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"characters/humanoid/variants/male_urban_01_coverage/models/male_urban_01_coverage.ydd\"],\"sections\":[\"pants_pants_0_skinned\"],\"vertices\":3518,\"triangles\":6558,\"sha256\":\"2335ae71cb42ccd138d5891985d2d3e562364feca520b21a9bb25b1c189c7f50\"},{\"id\":\"male_coverage_footwear\",\"category\":\"Footwear\",\"model\":\"characters/wardrobe/Footwear/male_coverage_footwear.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"characters/humanoid/variants/male_urban_01_coverage/models/male_urban_01_coverage.ydd\"],\"sections\":[\"footwear_boots_0_skinned\",\"footwear_boots_1_skinned\",\"footwear_boots_2_skinned\"],\"vertices\":8405,\"triangles\":12167,\"sha256\":\"7601c3ebf8e61bb523d2a6794b91b8902e71086e681810726d4a982f41db8448\"},{\"id\":\"male_basic_tshirt\",\"category\":\"UpperBody\",\"model\":\"characters/wardrobe/UpperBody/male_basic_tshirt.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"characters/humanoid/variants/male_urban_01_coverage/models/male_urban_01_coverage.ydd\"],\"sections\":[\"upper_exposed_skin_arm\",\"upper_exposed_skin_9\",\"upper_exposed_skin_10\",\"shirt_shirt_0_skinned\"],\"vertices\":11361,\"triangles\":20248,\"sha256\":\"8757a322806c1d0353a3e09d4fd9139167160ca4d69793f48033fa6a909b0f3b\",\"coverage\":{\"policy\":\"source-exposed-sections\",\"visibleSkin\":[\"upper_exposed_skin_arm\",\"upper_exposed_skin_9\",\"upper_exposed_skin_10\"]}},{\"id\":\"male_short_tshirt\",\"category\":\"UpperBody\",\"model\":\"characters/wardrobe/UpperBody/male_short_tshirt.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"characters/humanoid/variants/male_urban_01_deformation_driven/models/male_urban_01_deformation_driven.ydd\"],\"sections\":[\"upper_exposed_skin_arm\",\"upper_exposed_skin_9\",\"upper_exposed_skin_10\",\"shirt_shirt_0_skinned\"],\"vertices\":12010,\"triangles\":21636,\"sha256\":\"50f8527fa6f0ed93ffa280125389d585144503f0bd48af7972d6d02b2ff5d553\",\"coverage\":{\"policy\":\"source-exposed-sections\",\"visibleSkin\":[\"upper_exposed_skin_arm\",\"upper_exposed_skin_9\",\"upper_exposed_skin_10\"]}},{\"id\":\"male_pompadour\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/male_pompadour.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"raw\\\\hh_025_ma__pompadour.glb\"],\"sections\":[\"hair_pompadour_cards\",\"hair_pompadour_cap\"],\"vertices\":11354,\"triangles\":12700,\"sha256\":\"f645d9dbb5d6defe7fe1a324984e9e1c8f14fd106d5022bfbf0aedeaa29ba8f9\",\"hairFit\":\"unknown\",\"materialApproximation\":\"source profile baked masked PBR\"},{\"id\":\"male_scavenger\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/male_scavenger.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"raw\\\\hh_027_ma__scavenger.glb\"],\"sections\":[\"hair_scavenger_cards\",\"hair_scavenger_cap\"],\"vertices\":9595,\"triangles\":10004,\"sha256\":\"7b86c5f807bf14fbb762a1f3f5382532e93f5ad792b2bf10930a3bdeb6b69ffe\",\"hairFit\":\"unknown\",\"materialApproximation\":\"source profile baked masked PBR\"}]"));
    // Generated wardrobe data; do not edit individual SDK fragments.
    // Emitter: tools/dev/generate_wardrobe_catalog.py; data: characters/wardrobe/repository.json.
    WardrobeCatalog["items"].push(...JSON.parse("[{\"id\":\"male_head_young\",\"category\":\"Head\",\"model\":\"characters/wardrobe/Head/male_head_young.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\head\\\\ma\\\\h0_002_ma_b__young\\\\h0_002_ma_b__young.mesh\"],\"sections\":[\"head_young_skinned\",\"neck_skinned\"],\"vertices\":7433,\"triangles\":13542,\"sha256\":\"33845e4a340fdba45e22d0163c6114de54ddc60f7e8974e4960b0b5d46587a05\",\"sourceMeshSha256\":\"0e64b666fd3a4d006395f8d5dbc8f0cbee62747ac1ac0dbccda4966f32ef5e71\",\"sourceGlbSha256\":\"8acd6c1373ddb48eaf93a4cc9bf49186255cd02f1152f070c114a1202e67e001\",\"sourceLOD\":\"LOD1\",\"sourceMaterial\":\"01_ca_pale\",\"skinMaterialApproximation\":\"original albedo, normal, roughness; no RED4 SSS or wrinkle blend\",\"facialRigParity\":false},{\"id\":\"male_head_older\",\"category\":\"Head\",\"model\":\"characters/wardrobe/Head/male_head_older.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\head\\\\ma\\\\h0_022_ma_c__older\\\\h0_022_ma_c__older.mesh\"],\"sections\":[\"head_older_skinned\",\"neck_skinned\"],\"vertices\":7431,\"triangles\":13542,\"sha256\":\"a0ea2a4014a5287842fefdd9723855d12bfb5c9a38b62c6f492b656b7e4d8a03\",\"sourceMeshSha256\":\"e2b61f8063176cd00547f828837cf05e594344924d9bd5db59dc6b7b17383e02\",\"sourceGlbSha256\":\"b9bcb97d1e070377f1b9bb5d91329f1368b8d34a41e1a03ccf55906f9744af3a\",\"sourceLOD\":\"LOD1\",\"sourceMaterial\":\"01_ca_pale\",\"skinMaterialApproximation\":\"original albedo, normal, roughness; no RED4 SSS or wrinkle blend\",\"facialRigParity\":false},{\"id\":\"male_pompadour_black_carbon\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/male_pompadour_black_carbon.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"characters/wardrobe/Hair/male_pompadour.ydd\"],\"sections\":[\"hair_pompadour_cards\",\"hair_pompadour_cap\"],\"vertices\":11354,\"triangles\":12700,\"sha256\":\"31359677ff8d4a0e1a4ba85087da68fa75899566e8d97f09cb6f2b5dcf327e06\",\"hairFit\":\"unknown\",\"hairProfile\":\"black_carbon\",\"sourceProfileSha256\":\"3e69ab15158a7afb21fdd3dff5f0bf6d03cefec6d7db8d873e2145d010145e4e\",\"sourceCapGradientSha256\":\"a0778cb50c223798f9f649f44727a7be88aeb29d4ab2560e2fb73ab63a6a8065\",\"materialApproximation\":\"original HP and cap gradient baked masked PBR\",\"geometryUnchanged\":true},{\"id\":\"male_scavenger_black_carbon\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/male_scavenger_black_carbon.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"characters/wardrobe/Hair/male_scavenger.ydd\"],\"sections\":[\"hair_scavenger_cards\",\"hair_scavenger_cap\"],\"vertices\":9595,\"triangles\":10004,\"sha256\":\"2ff1d09167e89afecf2729b90c958db1fff349b8c25e9742444b8d8949a4573c\",\"hairFit\":\"unknown\",\"hairProfile\":\"black_carbon\",\"sourceProfileSha256\":\"3e69ab15158a7afb21fdd3dff5f0bf6d03cefec6d7db8d873e2145d010145e4e\",\"sourceCapGradientSha256\":\"a0778cb50c223798f9f649f44727a7be88aeb29d4ab2560e2fb73ab63a6a8065\",\"materialApproximation\":\"original HP and cap gradient baked masked PBR\",\"geometryUnchanged\":true},{\"id\":\"male_pompadour_brown_medium\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/male_pompadour_brown_medium.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"characters/wardrobe/Hair/male_pompadour.ydd\"],\"sections\":[\"hair_pompadour_cards\",\"hair_pompadour_cap\"],\"vertices\":11354,\"triangles\":12700,\"sha256\":\"b5ab4a5488aa0c21188a44e81c6bee9605ea33413403b4422c1555d26278afc0\",\"hairFit\":\"unknown\",\"hairProfile\":\"brown_medium\",\"sourceProfileSha256\":\"2c89b15b9daa9d4380d8c77e0d9ea36c2c50e009c9a7345bf1537b26c35596ce\",\"sourceCapGradientSha256\":\"44f25cbb63b07efe92898fde7c1908ef3488013b470306daa17c737ef1b62d34\",\"materialApproximation\":\"original HP and cap gradient baked masked PBR\",\"geometryUnchanged\":true},{\"id\":\"male_scavenger_brown_medium\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/male_scavenger_brown_medium.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"characters/wardrobe/Hair/male_scavenger.ydd\"],\"sections\":[\"hair_scavenger_cards\",\"hair_scavenger_cap\"],\"vertices\":9595,\"triangles\":10004,\"sha256\":\"1ac42eb8243f93557a5080e24d98e09f859db12c6556b8e7322536fab4fc0a44\",\"hairFit\":\"unknown\",\"hairProfile\":\"brown_medium\",\"sourceProfileSha256\":\"2c89b15b9daa9d4380d8c77e0d9ea36c2c50e009c9a7345bf1537b26c35596ce\",\"sourceCapGradientSha256\":\"44f25cbb63b07efe92898fde7c1908ef3488013b470306daa17c737ef1b62d34\",\"materialApproximation\":\"original HP and cap gradient baked masked PBR\",\"geometryUnchanged\":true},{\"id\":\"male_pompadour_ginger_copper\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/male_pompadour_ginger_copper.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"characters/wardrobe/Hair/male_pompadour.ydd\"],\"sections\":[\"hair_pompadour_cards\",\"hair_pompadour_cap\"],\"vertices\":11354,\"triangles\":12700,\"sha256\":\"9515a91d80bcfef9e631d58e913e15113470c4230bfd0ffddccca44b0bbfaca1\",\"hairFit\":\"unknown\",\"hairProfile\":\"ginger_copper\",\"sourceProfileSha256\":\"a05e0f976b3cef2b418d7e600616ee9e60275f189d1a779cdcc4f686d2192628\",\"sourceCapGradientSha256\":\"841619f455814c5e045be62f28834ffc5f99140e2c0e1b25684b303249471c64\",\"materialApproximation\":\"original HP and cap gradient baked masked PBR\",\"geometryUnchanged\":true},{\"id\":\"male_scavenger_ginger_copper\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/male_scavenger_ginger_copper.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"characters/wardrobe/Hair/male_scavenger.ydd\"],\"sections\":[\"hair_scavenger_cards\",\"hair_scavenger_cap\"],\"vertices\":9595,\"triangles\":10004,\"sha256\":\"c5b2aa3f0dd52fa33102ff9ccc6763eb80d6d24510b82d71cd31c66aebdf9d0e\",\"hairFit\":\"unknown\",\"hairProfile\":\"ginger_copper\",\"sourceProfileSha256\":\"a05e0f976b3cef2b418d7e600616ee9e60275f189d1a779cdcc4f686d2192628\",\"sourceCapGradientSha256\":\"841619f455814c5e045be62f28834ffc5f99140e2c0e1b25684b303249471c64\",\"materialApproximation\":\"original HP and cap gradient baked masked PBR\",\"geometryUnchanged\":true},{\"id\":\"female_head_young_detail\",\"category\":\"Head\",\"model\":\"characters/wardrobe/Head/female_head_young_detail.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\head\\\\wa\\\\h0_009_wa_c__young\\\\h0_009_wa_c__young.mesh\",\"face_components\\\\base\\\\characters\\\\head\\\\wa\\\\h0_009_wa_c__young\\\\he_009_wa_c__young.mesh\",\"face_components\\\\base\\\\characters\\\\head\\\\wa\\\\h0_009_wa_c__young\\\\ht_009_wa_c__young.mesh\"],\"sections\":[\"face_young_skinned\",\"face_young_detail_skinned\",\"face_eyes_skinned\",\"face_eyelashes_skinned\",\"face_oral_skinned\",\"neck_skinned\"],\"vertices\":10068,\"triangles\":17206,\"sha256\":\"d239092fa1770ac6a7dcc75f311b12aaeea9e9d539e76cba9edc7cf4fb3f7634\",\"sourceLOD\":\"LOD1\",\"sourceAppearance\":\"skin_c_nomakeup\",\"sourceEyeAppearance\":\"default\",\"sourceEyeMaterials\":[\"eye_mat_color\",\"h0_009_wa_c__young_eyelashes_eyeWetness_MAT1\",\"eyelashes1\"],\"originalSources\":[{\"mesh\":\"h0_009_wa_c__young.mesh\",\"meshSha256\":\"50213aa6bc98e1e96e0115991f74193b49090621db3d3f8354c13910ffaf0a74\",\"glbSha256\":\"8860076605db710654779707eb856289023cb7504c2a1f3fedbc7a25636a4e5c\"},{\"mesh\":\"he_009_wa_c__young.mesh\",\"meshSha256\":\"accd6cba5ca9c08b7269e4fde6a7214e697579fb7b6414c6dba446c2bd4aa43e\",\"glbSha256\":\"a80ca6b0c62b86853c56c3aabf888acd7aa59ee044baf5fb2cce1ae32de33449\"},{\"mesh\":\"ht_009_wa_c__young.mesh\",\"meshSha256\":\"fc7daf092d464b675e28edbddfb729facf1829a4711246c9b8791cc2296e7bc4\",\"glbSha256\":\"f5f413708c5757d009bf4a7dbae7336bdacd647b6a36ff90b8f2d386199b64ec\"}],\"omittedWetnessVertices\":154,\"facialRigParity\":false,\"materialApproximation\":\"source skin/eye/oral PBR, original lash coverage; no wetness/SSS\"},{\"id\":\"female_head_middle_detail\",\"category\":\"Head\",\"model\":\"characters/wardrobe/Head/female_head_middle_detail.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\head\\\\wa\\\\h0_021_wa_c__middle\\\\h0_021_wa_c__middle.mesh\",\"face_components\\\\base\\\\characters\\\\head\\\\wa\\\\h0_021_wa_c__middle\\\\he_021_wa_c__middle.mesh\",\"face_components\\\\base\\\\characters\\\\head\\\\wa\\\\h0_021_wa_c__middle\\\\ht_021_wa_c__middle.mesh\"],\"sections\":[\"face_middle_skinned\",\"face_eyes_skinned\",\"face_eyelashes_skinned\",\"face_oral_skinned\",\"neck_skinned\"],\"vertices\":10120,\"triangles\":17206,\"sha256\":\"a27be225f261624fcf86ddaa6a3939476ea5fb92582f32fb46b58e3af10dd769\",\"sourceLOD\":\"LOD1\",\"sourceAppearance\":\"01_ca_pale\",\"sourceEyeAppearance\":\"default\",\"sourceEyeMaterials\":[\"eye_mat_color\",\"eyeWetness_MAT8\",\"eyelashes2\"],\"originalSources\":[{\"mesh\":\"h0_021_wa_c__middle.mesh\",\"meshSha256\":\"29836d7223e854034bf39e1fd16443ce6cb819ab5e3895e66f5b0b01cb6337c9\",\"glbSha256\":\"60fc8bc43bea3a53d18128cf9d6352c8952c41a9e2d398ccd7fdbb8d8c7a0c1f\"},{\"mesh\":\"he_021_wa_c__middle.mesh\",\"meshSha256\":\"272884b1247ebbf1dfd17bb4e2f4d062b8138252021766e7e36af3b5d1013717\",\"glbSha256\":\"12592ea4852abe6c5113843fb04b15f52efa6f5f85e789695fad0f2b5eed84ce\"},{\"mesh\":\"ht_021_wa_c__middle.mesh\",\"meshSha256\":\"e924406bfc20077e657ab0e9ec0adba094e0b7bdd910b14f810582ae7df044e8\",\"glbSha256\":\"98d87bfc997f9e16e5df48303d33e4436fedca592579365dfedaa9cc6ea6b8a1\"}],\"omittedWetnessVertices\":152,\"facialRigParity\":false,\"materialApproximation\":\"source skin/eye/oral PBR, original lash coverage; no wetness/SSS\"},{\"id\":\"female_hair_corpo_bun\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/female_hair_corpo_bun.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\common\\\\hair\\\\hh_028_wa__corpo_bun\\\\hh_028_wa__corpo_bun.mesh\"],\"sections\":[\"hair_corpo_bun_cards_skinned\",\"hair_corpo_bun_cap_skinned\"],\"vertices\":9210,\"triangles\":9220,\"sha256\":\"d82adc419e799d4e86e18e6df8ce01000cc4d2119a70c15e37cae35c3705155b\",\"hairFit\":\"unknown\",\"sourceLOD\":\"LOD1\",\"hairProfile\":\"black_carbon\",\"sourceMeshSha256\":\"f7cd7cefb5d2e6cfa0cf5237804e1e5ec990ad56c2989496717b377e8ed5515a\",\"sourceGlbSha256\":\"74aef981ff1e622a6dcabdd9cc3dc5a01e65344dfcd11bd7057b05181a0baee8\",\"sourceAppearance\":[\"black_carbon_cards\",\"black_carbon_cap\"],\"materialApproximation\":\"source HP baked PBR; shared original strand atlas\",\"originalDynamicsPreserved\":false,\"mappedExtraWeight\":[0.0,0.3493929283640999]},{\"id\":\"female_hair_dual_braids\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/female_hair_dual_braids.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\common\\\\hair\\\\hh_048_ma__dual_braids\\\\hh_048_wa__dual_braids.mesh\"],\"sections\":[\"hair_dual_braids_cards_skinned\"],\"vertices\":15756,\"triangles\":13506,\"sha256\":\"40e2084abfa721ce29c2072f083129cbbfdbac78f7f1f5b25681d9fb39bedb8b\",\"hairFit\":\"unknown\",\"sourceLOD\":\"LOD1\",\"hairProfile\":\"black_carbon\",\"sourceMeshSha256\":\"ab189c4b25af0cd56fe3328c46d20b2a80cf06eadca9f436b2a1b68e27a60d9c\",\"sourceGlbSha256\":\"b50d0afb0ce6ef3ad0f2bb35c1189fb61e4642786f8f6473c785415ebd5e9a9f\",\"sourceAppearance\":[\"black_carbon_cards\"],\"materialApproximation\":\"source HP baked PBR; shared original strand atlas\",\"originalDynamicsPreserved\":false,\"mappedExtraWeight\":[0.22651628774718938]},{\"id\":\"cp77_female_midlength_wavy\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/cp77_female_midlength_wavy.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\common\\\\hair\\\\hh_061_ma__midlength_wavy\\\\hh_061_wa__midlength_wavy.mesh\"],\"sections\":[\"hair_cp77_female_midlength_wavy_0_skinned\"],\"vertices\":16254,\"triangles\":15064,\"sha256\":\"078c59beb0d1170d42bc96733e404e94df772d550ce172243a4c9d1461bd8d6e\",\"sourceMeshSha256\":\"088be6d53f514d5ce3b13d7b72fccee8ac3a978d97cb03977a8eb5714147976b\",\"sourceGlbSha256\":\"e45c17b4466bb60c8dbe6e05d928b4134566ff820b0d4a89e9e0664a5b4c1705\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.0,\"sourceJointCount\":1,\"materialApproximation\":\"original shared blonde_platinum hair atlas; no cap reconstruction\",\"materialSource\":null,\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":false,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_male_midlength_wavy\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/cp77_male_midlength_wavy.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\common\\\\hair\\\\hh_061_ma__midlength_wavy\\\\hh_061_ma__midlength_wavy.mesh\"],\"sections\":[\"hair_cp77_male_midlength_wavy_0_skinned\"],\"vertices\":16254,\"triangles\":15064,\"sha256\":\"81898e22afd7c45187e2509f6c20b9b3042899a5d160bb4b11329233d8478550\",\"sourceMeshSha256\":\"55171b80b5a7a3e71d66e2e40204034779c56d1fedb3ee5b2630b568f843b1ab\",\"sourceGlbSha256\":\"2ed965d931451beb9bec3be2ee75e746aa5f23ae7008f40427380af889b94f6e\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.4222718455567562,\"sourceJointCount\":63,\"materialApproximation\":\"original shared blonde_platinum hair atlas; no cap reconstruction\",\"materialSource\":null,\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":false,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_female_messy_bob\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/cp77_female_messy_bob.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\common\\\\hair\\\\hh_063_wa_messy_bob\\\\hh_063_wa__messy_bob.mesh\"],\"sections\":[\"hair_cp77_female_messy_bob_0_skinned\"],\"vertices\":20917,\"triangles\":19410,\"sha256\":\"6d8a70adbe5ec9d1be1b3c8e95dbb7baccc61f542658263d641a1ec23870dd32\",\"sourceMeshSha256\":\"41c9fe6e2da05b4df24e523790da949d5271d4f8dfb912995e7e3fe3532ed21e\",\"sourceGlbSha256\":\"5eefbd055e76cdddc3874562002dc2d2ac97e3a77c576cdc79f42875acc14040\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.6463107645464699,\"sourceJointCount\":59,\"materialApproximation\":\"original shared blonde_platinum hair atlas; no cap reconstruction\",\"materialSource\":null,\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":false,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_male_messy_bob\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/cp77_male_messy_bob.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\common\\\\hair\\\\hh_063_wa_messy_bob\\\\hh_063_ma__messy_bob.mesh\"],\"sections\":[\"hair_cp77_male_messy_bob_0_skinned\"],\"vertices\":20919,\"triangles\":19410,\"sha256\":\"60bb716a03f00b0c99e62f29b16cdb37d5834cc09ff071d273bf0025882c7b37\",\"sourceMeshSha256\":\"dd41a355a3270e61a5588a8816d551c091a2f865de08f6565668c7dc399f405f\",\"sourceGlbSha256\":\"2a24d1229ea6143f3a0074d0a4c357b94494b5c55ec73f17c79042bddfc0bb03\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.6463970373028002,\"sourceJointCount\":59,\"materialApproximation\":\"original shared blonde_platinum hair atlas; no cap reconstruction\",\"materialSource\":null,\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":false,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_female_chinos\",\"category\":\"LowerBody\",\"model\":\"characters/wardrobe/LowerBody/cp77_female_chinos.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\garment\\\\gang_valentino\\\\legs\\\\l1_085_pants__chinos\\\\l1_085_wa_pants__chinos.mesh\"],\"sections\":[\"pants_cp77_female_chinos_0_skinned\"],\"vertices\":3273,\"triangles\":5924,\"sha256\":\"b3794471dacc17f3583da472710c535c52e6954b98235ce53d4327b73c8a1fb4\",\"sourceMeshSha256\":\"d48b9646df025aacee5dd10d5e41d5e69ea2abe794537e24316a99f111253c8e\",\"sourceGlbSha256\":\"df1f306bfa9650ff74b4170832b3154916f98d24fbe230c6a13dc76e0125a35e\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.531634024694093,\"sourceJointCount\":28,\"materialApproximation\":\"RED4 original first MLSetup layer only; original multi-layer mask not reconstructed\",\"materialSource\":{\"sourceSetup\":\"base\\\\characters\\\\garment\\\\gang_valentino\\\\legs\\\\l1_085_pants__chinos\\\\textures\\\\l1_085_pants__chinos_khaki.mlsetup\",\"sourceTemplate\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\canvas\\\\canvas_clean_01_30.mltemplate\",\"sourceColorScale\":\"a17a1a_d42857\",\"sourceMaterialTile\":6,\"templateTile\":8,\"sourceTotalLayers\":20,\"textures\":{\"base_color\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\canvas\\\\canvas_clean_01_30_d.xbm\",\"normal\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\canvas\\\\canvas_clean_01_30_n.xbm\",\"roughness\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\canvas\\\\canvas_clean_01_30_r.xbm\"},\"sourceTint\":[0.299899995,0.299899995,0.290600002],\"selectedAppearance\":\"default\",\"selectedMaterial\":\"khaki\"},\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":null,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_male_chinos\",\"category\":\"LowerBody\",\"model\":\"characters/wardrobe/LowerBody/cp77_male_chinos.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\garment\\\\gang_valentino\\\\legs\\\\l1_085_pants__chinos\\\\l1_085_ma_pants__chinos.mesh\"],\"sections\":[\"pants_cp77_male_chinos_0_skinned\"],\"vertices\":3273,\"triangles\":5924,\"sha256\":\"0f7ae7c8e7910878917f17437a7b5544b809dcd23c14dc84dcaaa7ca853966d3\",\"sourceMeshSha256\":\"4a5054b41a2d7fe96419a0d9c190c6cc1223c5b88bf8794a8cabbc0c5ce72c52\",\"sourceGlbSha256\":\"bbebb7536dbb576da4c071d0cc8c02b95bdb3d2b9ce4827ae9583ea824d114db\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.0,\"sourceJointCount\":38,\"materialApproximation\":\"RED4 original first MLSetup layer only; original multi-layer mask not reconstructed\",\"materialSource\":{\"sourceSetup\":\"base\\\\characters\\\\garment\\\\gang_valentino\\\\legs\\\\l1_085_pants__chinos\\\\textures\\\\l1_085_pants__chinos_khaki.mlsetup\",\"sourceTemplate\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\canvas\\\\canvas_clean_01_30.mltemplate\",\"sourceColorScale\":\"a17a1a_d42857\",\"sourceMaterialTile\":6,\"templateTile\":8,\"sourceTotalLayers\":20,\"textures\":{\"base_color\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\canvas\\\\canvas_clean_01_30_d.xbm\",\"normal\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\canvas\\\\canvas_clean_01_30_n.xbm\",\"roughness\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\canvas\\\\canvas_clean_01_30_r.xbm\"},\"sourceTint\":[0.299899995,0.299899995,0.290600002],\"selectedAppearance\":\"default\",\"selectedMaterial\":\"khaki\"},\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":null,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_female_velcro_boots\",\"category\":\"Footwear\",\"model\":\"characters/wardrobe/Footwear/cp77_female_velcro_boots.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\garment\\\\citizen_casual\\\\feet\\\\s1_031_boot__velcro\\\\s1_031_wa_boot__velcro.mesh\"],\"sections\":[\"boots_cp77_female_velcro_boots_0_skinned\"],\"vertices\":5607,\"triangles\":9028,\"sha256\":\"4a683ad8ab045a85636f0fd1ecb5868860672cde43394fe93dc28b87dc779169\",\"sourceMeshSha256\":\"1237036ed4b1ba7a77ae8096ebeff62181a81519fec08b2815698fbeb64e04f5\",\"sourceGlbSha256\":\"1b44b9d766c30470e61bddf6e06f60a08cd5ddc27d9a4fa331e4fea6e6b2f6e6\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.1576200488450503,\"sourceJointCount\":14,\"materialApproximation\":\"RED4 original first MLSetup layer only; original multi-layer mask not reconstructed\",\"materialSource\":{\"sourceSetup\":\"base\\\\characters\\\\garment\\\\citizen_casual\\\\feet\\\\s1_031_boot__velcro\\\\textures\\\\ml_s1_031_wa_boot__velcro.mlsetup\",\"sourceTemplate\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\leather\\\\leather_rough_01_30.mltemplate\",\"sourceColorScale\":\"cd1a1d_a1b637\",\"sourceMaterialTile\":99.9899979,\"templateTile\":2,\"sourceTotalLayers\":8,\"textures\":{\"base_color\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\leather\\\\leather_rough_01_30_d.xbm\",\"normal\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\leather\\\\leather_rough_01_30_n.xbm\",\"roughness\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\leather\\\\leather_rough_01_30_r.xbm\"},\"sourceTint\":[0.118000001,0.0720300004,0.0563200004],\"selectedAppearance\":\"default\",\"selectedMaterial\":\"ml_s1_031_wa_boot__velcro_masksset\"},\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":null,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_male_fleece_jacket\",\"category\":\"Outerwear\",\"model\":\"characters/wardrobe/Outerwear/cp77_male_fleece_jacket.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\garment\\\\gang_scavenger\\\\torso\\\\t2_048_jacket__fleece\\\\t2_048_ma_jacket__fleece.mesh\"],\"sections\":[\"jacket_cp77_male_fleece_jacket_0_skinned\"],\"vertices\":9093,\"triangles\":15992,\"sha256\":\"d89328246741d14438d74de0767cc1dbf5ec499748eb1e2e76d034b21ffd05e9\",\"sourceMeshSha256\":\"16beff80b1eb13523f3af225d9499812fe8b9b4ff05964955196566192aac63f\",\"sourceGlbSha256\":\"ff09aa3b25308295a8c9189e1ba5565b0a9d99a6ccef2e7894e4a87eb20a6ca0\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.05278024817270492,\"sourceJointCount\":75,\"materialApproximation\":\"RED4 original first MLSetup layer only; original multi-layer mask not reconstructed\",\"materialSource\":{\"sourceSetup\":\"base\\\\characters\\\\garment\\\\gang_scavenger\\\\torso\\\\t2_048_jacket__fleece\\\\textures\\\\ml_t2_048_default.mlsetup\",\"sourceTemplate\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\polyester\\\\polyester_knit_clean_01_30.mltemplate\",\"sourceColorScale\":\"6849b7_a1b637\",\"sourceMaterialTile\":4.55999994,\"templateTile\":8,\"sourceTotalLayers\":20,\"textures\":{\"base_color\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\polyester\\\\polyester_knit_clean_01_30_d.xbm\",\"normal\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\polyester\\\\polyester_knit_clean_01_30_n.xbm\",\"roughness\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\polyester\\\\polyester_knit_clean_01_30_r.xbm\"},\"sourceTint\":[0.0364699997,0.0522300005,0.1127],\"selectedAppearance\":\"default\",\"selectedMaterial\":\"ml_t2_048_default\"},\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":null,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"}]"));
    // Generated wardrobe data; do not edit individual SDK fragments.
    // Emitter: tools/dev/generate_wardrobe_catalog.py; data: characters/wardrobe/repository.json.
    WardrobeCatalog["items"].push(...JSON.parse("[{\"id\":\"cp77_female_buns\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/cp77_female_buns.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\common\\\\hair\\\\hh_080_wa__buns_01\\\\hh_080_wa__buns_01.mesh\"],\"sections\":[\"hair_cp77_female_buns_0_skinned\"],\"vertices\":12389,\"triangles\":13452,\"sha256\":\"23adc810157315abcf56efa49188a45b4bb29f95a9fa1ccb40729f8cdc5edc27\",\"sourceMeshSha256\":\"28dd48bb3ed7c666efb50a340620f2aca9a8a899872d6ad21565d07e764fe83e\",\"sourceGlbSha256\":\"727ef265ee7a27ff4838872fc02adeda30a0cc99cf7771a4dc1eda9a591ba101\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.19785797232657487,\"sourceJointCount\":51,\"materialApproximation\":\"original shared blonde_platinum hair atlas; no cap reconstruction\",\"materialSource\":null,\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":false,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_female_nomad_hair\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/cp77_female_nomad_hair.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\common\\\\hair\\\\hh_077_wa__nomad_02\\\\hh_077_wa__nomad_02.mesh\"],\"sections\":[\"hair_cp77_female_nomad_hair_0_skinned\"],\"vertices\":14856,\"triangles\":14072,\"sha256\":\"f7022796096820a76fec2e9d9067cce7bbb19085209916af0cd4df51efcc74f0\",\"sourceMeshSha256\":\"1f2a6406f26150275534930f6bd9fcb9b1c3c98686c77d2f97345343c141da8b\",\"sourceGlbSha256\":\"c52b076dbb0f1064d2cadde8a6fccbf7ca1f36acf5f79b5a1ad8a7326f077681\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.21846914245154234,\"sourceJointCount\":43,\"materialApproximation\":\"original shared blonde_platinum hair atlas; no cap reconstruction\",\"materialSource\":null,\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":false,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_female_afrohawk\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/cp77_female_afrohawk.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\common\\\\hair\\\\hh_142_ma__afrohawk\\\\hh_142_wa__afrohawk.mesh\"],\"sections\":[\"hair_cp77_female_afrohawk_0_skinned\",\"cap_cp77_female_afrohawk_1_skinned\"],\"vertices\":24565,\"triangles\":20158,\"sha256\":\"76b34bbba99fad5cb98dbaf0ef7247b088a3deaed878c2be50b981b24671c4a5\",\"sourceMeshSha256\":\"317fa44151852ee359a6b2c0154e27b58279b61a9c29c55ba193c064a9e51b71\",\"sourceGlbSha256\":\"a07e45b332b8548a7ddb8993788a35d069989914084faf91d967b017e0928c41\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":2,\"originalExtraWeightsRetargeted\":0.326529961348254,\"sourceJointCount\":84,\"materialApproximation\":\"original shared blonde_platinum hair atlas; no cap reconstruction\",\"materialSource\":null,\"originalCapMaterialRestored\":true,\"originalCapMaskRestored\":true,\"physicalCapRigid\":true,\"hairDynamicsPreserved\":false,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_male_afrohawk\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/cp77_male_afrohawk.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\common\\\\hair\\\\hh_142_ma__afrohawk\\\\hh_142_ma__afrohawk.mesh\"],\"sections\":[\"hair_cp77_male_afrohawk_0_skinned\",\"cap_cp77_male_afrohawk_1_skinned\"],\"vertices\":24439,\"triangles\":20158,\"sha256\":\"ba83ab0924939313038f87e5fc25d637df9366aba881e2e11c01f5be844fc7aa\",\"sourceMeshSha256\":\"e31a93ed838bfa4f4ca67886aaf1341765c2c13308e4764eacf3624091b67dc2\",\"sourceGlbSha256\":\"83d6eaf4fb10526ad300e7c5eebbd393908f89cd6a82fd76f5070a84dc1b52f1\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":2,\"originalExtraWeightsRetargeted\":0.3267044544423963,\"sourceJointCount\":84,\"materialApproximation\":\"original shared blonde_platinum hair atlas; no cap reconstruction\",\"materialSource\":null,\"originalCapMaterialRestored\":true,\"originalCapMaskRestored\":true,\"physicalCapRigid\":true,\"hairDynamicsPreserved\":false,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_male_mohawk\",\"category\":\"Hair\",\"model\":\"characters/wardrobe/Hair/cp77_male_mohawk.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\common\\\\hair\\\\hh_035_ma__mohawk_tall\\\\hh_035_ma__mohawk_tall.mesh\"],\"sections\":[\"hair_cp77_male_mohawk_0_skinned\",\"cap_cp77_male_mohawk_1_skinned\"],\"vertices\":11912,\"triangles\":9462,\"sha256\":\"8bd278177d3314df85de5de95b2b265bc7ea21dade693205c021c756fea5fa9b\",\"sourceMeshSha256\":\"351593fbed91ac92bc4f022dab3be241000894bf4c920df86ab547a3a19ec5da\",\"sourceGlbSha256\":\"cf27b66656efc6068f4c16b1b730d47998cb4b815f41fc078e4d61f2bceaa57d\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":2,\"originalExtraWeightsRetargeted\":0.5790473989283264,\"sourceJointCount\":84,\"materialApproximation\":\"original shared blonde_platinum hair atlas; no cap reconstruction\",\"materialSource\":null,\"originalCapMaterialRestored\":true,\"originalCapMaskRestored\":true,\"physicalCapRigid\":true,\"hairDynamicsPreserved\":false,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_female_short_tshirt\",\"category\":\"UpperBody\",\"model\":\"characters/wardrobe/UpperBody/cp77_female_short_tshirt.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\garment\\\\citizen_casual\\\\torso\\\\t1_019_tshirt__short\\\\t1_019_wa_tshirt__short.mesh\"],\"sections\":[\"shirt_cp77_female_short_tshirt_0_skinned\"],\"vertices\":2898,\"triangles\":5120,\"sha256\":\"dea0b5501aff8a24ad2efbde95a4a8e81dd978a464d9b9f6766e69b8abd502d0\",\"sourceMeshSha256\":\"d224d200f09d16c09b410bbdd1c2a7133036dd6ad0520ef185258b5100c600dc\",\"sourceGlbSha256\":\"06a229a2da8ad44b46f1d68a9e42a40e019113a116311fecc9fd69a9055aa03b\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.6426646209796254,\"sourceJointCount\":54,\"materialApproximation\":\"RED4 original first MLSetup layer only; original multi-layer mask not reconstructed\",\"materialSource\":{\"sourceSetup\":\"base\\\\characters\\\\garment\\\\citizen_casual\\\\torso\\\\t1_019_tshirt__short\\\\textures\\\\ml_t1_019_wa_tshirt__short.mlsetup\",\"sourceTemplate\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\silk\\\\silk_clean_01_30.mltemplate\",\"sourceColorScale\":\"79a684_a1b637\",\"sourceMaterialTile\":4,\"templateTile\":8,\"sourceTotalLayers\":5,\"textures\":{\"base_color\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\silk\\\\silk_clean_01_30_d.xbm\",\"normal\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\silk\\\\silk_clean_01_30_n.xbm\",\"roughness\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\silk\\\\silk_clean_01_30_r.xbm\"},\"sourceTint\":[0.0761300027,0.0761099979,0.219099998],\"selectedAppearance\":\"default\",\"selectedMaterial\":\"ml_t1_019_wa_tshirt__short_masksset\"},\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":null,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_male_short_tshirt\",\"category\":\"UpperBody\",\"model\":\"characters/wardrobe/UpperBody/cp77_male_short_tshirt.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\garment\\\\citizen_casual\\\\torso\\\\t1_019_tshirt__short\\\\t1_019_ma_tshirt__short.mesh\"],\"sections\":[\"shirt_cp77_male_short_tshirt_0_skinned\"],\"vertices\":2905,\"triangles\":5120,\"sha256\":\"d782c8fc72ddad012bd562767e1cc65b8b27e6c3cbc15da6c48f67d302c8e5f8\",\"sourceMeshSha256\":\"eac41459a99ceee59edde25fa06783da3aadb735a5a2439f50307e2aac14e23a\",\"sourceGlbSha256\":\"688348077246a3b295ccf3600793a6b1dcfe00fa69ad0dfbf1359a9b903147ad\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.0,\"sourceJointCount\":54,\"materialApproximation\":\"RED4 original first MLSetup layer only; original multi-layer mask not reconstructed\",\"materialSource\":{\"sourceSetup\":\"base\\\\characters\\\\garment\\\\citizen_casual\\\\torso\\\\t1_019_tshirt__short\\\\textures\\\\ml_t1_019_wa_tshirt__short.mlsetup\",\"sourceTemplate\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\silk\\\\silk_clean_01_30.mltemplate\",\"sourceColorScale\":\"79a684_a1b637\",\"sourceMaterialTile\":4,\"templateTile\":8,\"sourceTotalLayers\":5,\"textures\":{\"base_color\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\silk\\\\silk_clean_01_30_d.xbm\",\"normal\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\silk\\\\silk_clean_01_30_n.xbm\",\"roughness\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\silk\\\\silk_clean_01_30_r.xbm\"},\"sourceTint\":[0.0761300027,0.0761099979,0.219099998],\"selectedAppearance\":\"default\",\"selectedMaterial\":\"ml_t1_019_wa_tshirt__short_masksset\"},\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":null,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_male_long_blouse\",\"category\":\"UpperBody\",\"model\":\"characters/wardrobe/UpperBody/cp77_male_long_blouse.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\garment\\\\citizen_casual\\\\torso\\\\t1_023_tshirt__blouse_long\\\\t1_023_ma_tshirt__blouse_long.mesh\"],\"sections\":[\"shirt_cp77_male_long_blouse_0_skinned\"],\"vertices\":4239,\"triangles\":7760,\"sha256\":\"7c6f5ae2c96a4cfc4372f57010f7e90f185103e7f0258ccf36709b9c9269b765\",\"sourceMeshSha256\":\"7efff6e44f1472714461f508a0bdccc4813c907dfd9a09c425494cf18ad42316\",\"sourceGlbSha256\":\"fd4e59a06028a60ac913f04917cd7f26de6e32a46436608f99f8a4a03e49d2b9\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.0,\"sourceJointCount\":42,\"materialApproximation\":\"RED4 original first MLSetup layer only; original multi-layer mask not reconstructed\",\"materialSource\":{\"sourceSetup\":\"base\\\\characters\\\\garment\\\\citizen_casual\\\\torso\\\\t1_023_tshirt__blouse_long\\\\textures\\\\ml_t1_023_ma_tshirt__blouse_long.mlsetup\",\"sourceTemplate\":\"base\\\\surfaces\\\\materials\\\\plastic\\\\rubber_simple\\\\rubber_simple_clean_01_30.mltemplate\",\"sourceColorScale\":\"cf6e24_null\",\"sourceMaterialTile\":5,\"templateTile\":1,\"sourceTotalLayers\":8,\"textures\":{\"base_color\":\"base\\\\surfaces\\\\materials\\\\common\\\\plastic_common_01_300_d.xbm\",\"normal\":\"base\\\\surfaces\\\\materials\\\\plastic\\\\rubber_simple\\\\rubber_simple_clean_01_30_n.xbm\",\"roughness\":\"base\\\\surfaces\\\\materials\\\\plastic\\\\rubber_simple\\\\rubber_simple_clean_01_30_r.xbm\"},\"sourceTint\":[0.140000001,0.190500006,0.00651500002],\"selectedAppearance\":\"default\",\"selectedMaterial\":\"ml_t1_023_ma_tshirt__blouse_long_masksset\"},\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":null,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_female_latino_shoes\",\"category\":\"Footwear\",\"model\":\"characters/wardrobe/Footwear/cp77_female_latino_shoes.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\garment\\\\citizen_casual\\\\feet\\\\s1_051_shoe__latino\\\\s1_051_wa_shoe__latino.mesh\"],\"sections\":[\"boots_cp77_female_latino_shoes_0_skinned\",\"boots_cp77_female_latino_shoes_1_skinned\"],\"vertices\":4536,\"triangles\":6526,\"sha256\":\"a46efe4193f22442bed1c1d25dcc791d76a8145abbb1ecf27d5b3de82f20c860\",\"sourceMeshSha256\":\"68ec4afc0ea15f71056325ebb86da78e99512a59bc6bd60e7b8adb3e14d4eb94\",\"sourceGlbSha256\":\"6b2d191a3fb7f40358e3bb61a8aecff0b55a3556b35df23cbaebbef0c191a6ce\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":2,\"originalExtraWeightsRetargeted\":0.10963546267626036,\"sourceJointCount\":8,\"materialApproximation\":\"RED4 original first MLSetup layer only; original multi-layer mask not reconstructed\",\"materialSource\":{\"sourceSetup\":\"base\\\\characters\\\\garment\\\\citizen_casual\\\\feet\\\\s1_051_shoe__latino\\\\textures\\\\ml_s1_051_wa_shoe__latino.mlsetup\",\"sourceTemplate\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\felt\\\\felt_clean_01_30.mltemplate\",\"sourceColorScale\":\"1a5c5f_d42857\",\"sourceMaterialTile\":2.27999997,\"templateTile\":4,\"sourceTotalLayers\":11,\"textures\":{\"base_color\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\felt\\\\felt_clean_01_30_d.xbm\",\"normal\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\felt\\\\felt_clean_01_30_n.xbm\",\"roughness\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\felt\\\\felt_clean_01_30_r.xbm\"},\"sourceTint\":[0.387100011,0.368299991,0.368299991],\"selectedAppearance\":\"default\",\"selectedMaterial\":\"ml_s1_051_wa_shoe__latino_masksset\"},\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":null,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_male_suit_pants\",\"category\":\"LowerBody\",\"model\":\"characters/wardrobe/LowerBody/cp77_male_suit_pants.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\garment\\\\citizen_formal\\\\legs\\\\l1_052_pants__suit_paulnight\\\\l1_052_ma_pants__suit_paulnight.mesh\"],\"sections\":[\"pants_cp77_male_suit_pants_0_skinned\",\"pants_cp77_male_suit_pants_1_skinned\"],\"vertices\":3158,\"triangles\":5374,\"sha256\":\"114bcaa6e03148311af044367cf6550b3be02d53aedce2e5416ed23195e1ad5b\",\"sourceMeshSha256\":\"ad015a07917a25f61668f8815c286622b2abfd99043377acc7283b2bc4df7e96\",\"sourceGlbSha256\":\"86b24e9560087e759277db56ba4b39f1448dca8b6050efec986aad109fd0bc48\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":2,\"originalExtraWeightsRetargeted\":0.0,\"sourceJointCount\":32,\"materialApproximation\":\"RED4 original first MLSetup layer only; original multi-layer mask not reconstructed\",\"materialSource\":{\"sourceSetup\":\"base\\\\characters\\\\garment\\\\citizen_formal\\\\legs\\\\l1_052_pants__suit_paulnight\\\\textures\\\\ml_l1_052_ma_pants__suit_paulnight.mlsetup\",\"sourceTemplate\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\nylon\\\\nylon_metallic_01_30.mltemplate\",\"sourceColorScale\":\"2251f0_b0f317\",\"sourceMaterialTile\":10.1000004,\"templateTile\":8,\"sourceTotalLayers\":20,\"textures\":{\"base_color\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\nylon\\\\nylon_metallic_01_d.xbm\",\"normal\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\nylon\\\\nylon_metallic_01_n.xbm\",\"roughness\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\nylon\\\\nylon_metallic_01_r.xbm\"},\"sourceTint\":[0.133399993,0.119400002,0.158899993],\"selectedAppearance\":\"default\",\"selectedMaterial\":\"ml_l1_052_ma_pants__suit_paulnight_masksset\"},\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":null,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_female_chinos_black\",\"category\":\"LowerBody\",\"model\":\"characters/wardrobe/LowerBody/cp77_female_chinos_black.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\garment\\\\gang_valentino\\\\legs\\\\l1_085_pants__chinos\\\\l1_085_wa_pants__chinos.mesh\"],\"sections\":[\"pants_cp77_female_chinos_black_0_skinned\"],\"vertices\":3273,\"triangles\":5924,\"sha256\":\"dbeb10376fddc246c670e01704e6730f30cb913336c4677c05641693a07be5ae\",\"sourceMeshSha256\":\"d48b9646df025aacee5dd10d5e41d5e69ea2abe794537e24316a99f111253c8e\",\"sourceGlbSha256\":\"df1f306bfa9650ff74b4170832b3154916f98d24fbe230c6a13dc76e0125a35e\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.531634024694093,\"sourceJointCount\":28,\"materialApproximation\":\"RED4 original first MLSetup layer only; original multi-layer mask not reconstructed\",\"materialSource\":{\"sourceSetup\":\"base\\\\characters\\\\garment\\\\gang_valentino\\\\legs\\\\l1_085_pants__chinos\\\\textures\\\\l1_085__black.mlsetup\",\"sourceTemplate\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\canvas\\\\canvas_clean_01_30.mltemplate\",\"sourceColorScale\":\"3eaf77_69039f\",\"sourceMaterialTile\":4,\"templateTile\":8,\"sourceTotalLayers\":20,\"textures\":{\"base_color\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\canvas\\\\canvas_clean_01_30_d.xbm\",\"normal\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\canvas\\\\canvas_clean_01_30_n.xbm\",\"roughness\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\canvas\\\\canvas_clean_01_30_r.xbm\"},\"sourceTint\":[0.0302600004,0.0302600004,0.0302600004],\"selectedAppearance\":\"black\",\"selectedMaterial\":\"black\"},\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":null,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_male_chinos_navy\",\"category\":\"LowerBody\",\"model\":\"characters/wardrobe/LowerBody/cp77_male_chinos_navy.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\garment\\\\gang_valentino\\\\legs\\\\l1_085_pants__chinos\\\\l1_085_ma_pants__chinos.mesh\"],\"sections\":[\"pants_cp77_male_chinos_navy_0_skinned\"],\"vertices\":3273,\"triangles\":5924,\"sha256\":\"416f6a47d7ed4d5a21744cd89f13137dbe20fa5ed01763f24b792a7510df8a28\",\"sourceMeshSha256\":\"4a5054b41a2d7fe96419a0d9c190c6cc1223c5b88bf8794a8cabbc0c5ce72c52\",\"sourceGlbSha256\":\"bbebb7536dbb576da4c071d0cc8c02b95bdb3d2b9ce4827ae9583ea824d114db\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.0,\"sourceJointCount\":38,\"materialApproximation\":\"RED4 original first MLSetup layer only; original multi-layer mask not reconstructed\",\"materialSource\":{\"sourceSetup\":\"base\\\\characters\\\\garment\\\\gang_valentino\\\\legs\\\\l1_085_pants__chinos\\\\textures\\\\l1_085__navy.mlsetup\",\"sourceTemplate\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\canvas\\\\canvas_clean_01_30.mltemplate\",\"sourceColorScale\":\"6849b7_b70712\",\"sourceMaterialTile\":4,\"templateTile\":8,\"sourceTotalLayers\":20,\"textures\":{\"base_color\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\canvas\\\\canvas_clean_01_30_d.xbm\",\"normal\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\canvas\\\\canvas_clean_01_30_n.xbm\",\"roughness\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\canvas\\\\canvas_clean_01_30_r.xbm\"},\"sourceTint\":[0.0462599993,0.0534199998,0.0808999985],\"selectedAppearance\":\"navy\",\"selectedMaterial\":\"navy\"},\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":null,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_male_fleece_black\",\"category\":\"Outerwear\",\"model\":\"characters/wardrobe/Outerwear/cp77_male_fleece_black.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\garment\\\\gang_scavenger\\\\torso\\\\t2_048_jacket__fleece\\\\t2_048_ma_jacket__fleece.mesh\"],\"sections\":[\"jacket_cp77_male_fleece_black_0_skinned\"],\"vertices\":9093,\"triangles\":15992,\"sha256\":\"47e5085dd0beea921bd0523f4658f6163c36182ff52f06d8fd7eee49c2b65c43\",\"sourceMeshSha256\":\"16beff80b1eb13523f3af225d9499812fe8b9b4ff05964955196566192aac63f\",\"sourceGlbSha256\":\"ff09aa3b25308295a8c9189e1ba5565b0a9d99a6ccef2e7894e4a87eb20a6ca0\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.05278024817270492,\"sourceJointCount\":75,\"materialApproximation\":\"RED4 original first MLSetup layer only; original multi-layer mask not reconstructed\",\"materialSource\":{\"sourceSetup\":\"base\\\\characters\\\\garment\\\\gang_scavenger\\\\torso\\\\t2_048_jacket__fleece\\\\textures\\\\ml_t2_048_black.mlsetup\",\"sourceTemplate\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\silk\\\\silk_clean_01_30.mltemplate\",\"sourceColorScale\":\"7c089e_d42857\",\"sourceMaterialTile\":2,\"templateTile\":8,\"sourceTotalLayers\":20,\"textures\":{\"base_color\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\silk\\\\silk_clean_01_30_d.xbm\",\"normal\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\silk\\\\silk_clean_01_30_n.xbm\",\"roughness\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\silk\\\\silk_clean_01_30_r.xbm\"},\"sourceTint\":[0.0359699987,0.0328699984,0.0336299986],\"selectedAppearance\":\"black\",\"selectedMaterial\":\"black\"},\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":null,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_female_velcro_pink\",\"category\":\"Footwear\",\"model\":\"characters/wardrobe/Footwear/cp77_female_velcro_pink.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\garment\\\\citizen_casual\\\\feet\\\\s1_031_boot__velcro\\\\s1_031_wa_boot__velcro.mesh\"],\"sections\":[\"boots_cp77_female_velcro_pink_0_skinned\"],\"vertices\":5607,\"triangles\":9028,\"sha256\":\"5d424d62a960b22e1f0c05a639cbbac0b01510ee0eb2b691f94f0ede6b3d39d3\",\"sourceMeshSha256\":\"1237036ed4b1ba7a77ae8096ebeff62181a81519fec08b2815698fbeb64e04f5\",\"sourceGlbSha256\":\"1b44b9d766c30470e61bddf6e06f60a08cd5ddc27d9a4fa331e4fea6e6b2f6e6\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.1576200488450503,\"sourceJointCount\":14,\"materialApproximation\":\"RED4 original first MLSetup layer only; original multi-layer mask not reconstructed\",\"materialSource\":{\"sourceSetup\":\"base\\\\characters\\\\garment\\\\citizen_casual\\\\feet\\\\s1_031_boot__velcro\\\\textures\\\\ml_s1_031_wa_boot__velcro_pink.mlsetup\",\"sourceTemplate\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\leather\\\\leather_rough_01_30.mltemplate\",\"sourceColorScale\":\"81e7a1_69039f\",\"sourceMaterialTile\":99.9899979,\"templateTile\":2,\"sourceTotalLayers\":8,\"textures\":{\"base_color\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\leather\\\\leather_rough_01_30_d.xbm\",\"normal\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\leather\\\\leather_rough_01_30_n.xbm\",\"roughness\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\leather\\\\leather_rough_01_30_r.xbm\"},\"sourceTint\":[0.742500007,0.383100003,0.742600024],\"selectedAppearance\":\"pink\",\"selectedMaterial\":\"ml_s1_031_wa_boot__velcro_pink\"},\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":null,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"}]"));
    // Generated wardrobe data; do not edit individual SDK fragments.
    // Emitter: tools/dev/generate_wardrobe_catalog.py; data: characters/wardrobe/repository.json.
    WardrobeCatalog["items"].push(...JSON.parse("[{\"id\":\"cp77_female_tshirt_green\",\"category\":\"UpperBody\",\"model\":\"characters/wardrobe/UpperBody/cp77_female_tshirt_green.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\garment\\\\citizen_casual\\\\torso\\\\t1_019_tshirt__short\\\\t1_019_wa_tshirt__short.mesh\"],\"sections\":[\"shirt_cp77_female_tshirt_green_0_skinned\"],\"vertices\":2898,\"triangles\":5120,\"sha256\":\"46e5689fd42515fbf4b26c34f19c103ae76b66d1cb3060c950639c6feeefc912\",\"sourceMeshSha256\":\"d224d200f09d16c09b410bbdd1c2a7133036dd6ad0520ef185258b5100c600dc\",\"sourceGlbSha256\":\"06a229a2da8ad44b46f1d68a9e42a40e019113a116311fecc9fd69a9055aa03b\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.6426646209796254,\"sourceJointCount\":54,\"materialApproximation\":\"RED4 original first MLSetup layer only; original multi-layer mask not reconstructed\",\"materialSource\":{\"sourceSetup\":\"base\\\\characters\\\\garment\\\\citizen_casual\\\\torso\\\\t1_019_tshirt__short\\\\textures\\\\ml_t1_019_wa_tshirt__short_green.mlsetup\",\"sourceTemplate\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\corduroy\\\\corduroy_clean_01_30.mltemplate\",\"sourceColorScale\":\"ad02b1_a1b637\",\"sourceMaterialTile\":2.20000005,\"templateTile\":8,\"sourceTotalLayers\":3,\"textures\":{\"base_color\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\corduroy\\\\corduroy_clean_01_30_d.xbm\",\"normal\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\corduroy\\\\corduroy_clean_01_30_n.xbm\",\"roughness\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\corduroy\\\\corduroy_clean_01_30_r.xbm\"},\"sourceTint\":[0.134000003,0.134000003,0.0865600035],\"selectedAppearance\":\"green\",\"selectedMaterial\":\"ml_t1_019_wa_tshirt__short_green_masksset\"},\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":null,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_male_tshirt_blue\",\"category\":\"UpperBody\",\"model\":\"characters/wardrobe/UpperBody/cp77_male_tshirt_blue.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\garment\\\\citizen_casual\\\\torso\\\\t1_019_tshirt__short\\\\t1_019_ma_tshirt__short.mesh\"],\"sections\":[\"shirt_cp77_male_tshirt_blue_0_skinned\"],\"vertices\":2905,\"triangles\":5120,\"sha256\":\"ec7880c11914acabea462c4194e30facf965f82793d6c088ff675ec6bddd8adc\",\"sourceMeshSha256\":\"eac41459a99ceee59edde25fa06783da3aadb735a5a2439f50307e2aac14e23a\",\"sourceGlbSha256\":\"688348077246a3b295ccf3600793a6b1dcfe00fa69ad0dfbf1359a9b903147ad\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":1,\"originalExtraWeightsRetargeted\":0.0,\"sourceJointCount\":54,\"materialApproximation\":\"RED4 original first MLSetup layer only; original multi-layer mask not reconstructed\",\"materialSource\":{\"sourceSetup\":\"base\\\\characters\\\\garment\\\\citizen_casual\\\\torso\\\\t1_019_tshirt__short\\\\textures\\\\ml_t1_019_wa_tshirt__short_beige_blue.mlsetup\",\"sourceTemplate\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\velvet\\\\velvet_clean_01_30.mltemplate\",\"sourceColorScale\":\"5a5170_69039f\",\"sourceMaterialTile\":3.0999999,\"templateTile\":8,\"sourceTotalLayers\":5,\"textures\":{\"base_color\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\velvet\\\\velvet_clean_01_30_d.xbm\",\"normal\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\velvet\\\\velvet_clean_01_30_n.xbm\",\"roughness\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\velvet\\\\velvet_clean_01_30_r.xbm\"},\"sourceTint\":[0.253300011,0.457599998,0.674199998],\"selectedAppearance\":\"blue\",\"selectedMaterial\":\"ml_t1_019_wa_tshirt__short_blue\"},\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":null,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_female_latino_red\",\"category\":\"Footwear\",\"model\":\"characters/wardrobe/Footwear/cp77_female_latino_red.ydd\",\"rig\":\"female_base\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\garment\\\\citizen_casual\\\\feet\\\\s1_051_shoe__latino\\\\s1_051_wa_shoe__latino.mesh\"],\"sections\":[\"boots_cp77_female_latino_red_0_skinned\",\"boots_cp77_female_latino_red_1_skinned\"],\"vertices\":4536,\"triangles\":6526,\"sha256\":\"073b44832fb074ae7bc0e9887c061b653e79ffd036dcf78e3bb62bf28d1d504c\",\"sourceMeshSha256\":\"68ec4afc0ea15f71056325ebb86da78e99512a59bc6bd60e7b8adb3e14d4eb94\",\"sourceGlbSha256\":\"6b2d191a3fb7f40358e3bb61a8aecff0b55a3556b35df23cbaebbef0c191a6ce\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":2,\"originalExtraWeightsRetargeted\":0.10963546267626036,\"sourceJointCount\":8,\"materialApproximation\":\"RED4 original first MLSetup layer only; original multi-layer mask not reconstructed\",\"materialSource\":{\"sourceSetup\":\"base\\\\characters\\\\garment\\\\citizen_casual\\\\feet\\\\s1_051_shoe__latino\\\\textures\\\\ml_s1_051_wa_shoe__latino_red.mlsetup\",\"sourceTemplate\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\leather\\\\leather_bull_01_30.mltemplate\",\"sourceColorScale\":\"40df5b_69039f\",\"sourceMaterialTile\":2.27999997,\"templateTile\":4,\"sourceTotalLayers\":11,\"textures\":{\"base_color\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\leather\\\\leather_bull_01_30_d.xbm\",\"normal\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\leather\\\\leather_bull_01_30_n.xbm\",\"roughness\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\leather\\\\leather_bull_01_30_r.xbm\"},\"sourceTint\":[0.127399996,0.0178500004,0.0178500004],\"selectedAppearance\":\"red\",\"selectedMaterial\":\"ml_s1_051_wa_shoe__latino_masksset_red\"},\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":null,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cp77_male_suit_pants_black\",\"category\":\"LowerBody\",\"model\":\"characters/wardrobe/LowerBody/cp77_male_suit_pants_black.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"source\":[\"base\\\\characters\\\\garment\\\\citizen_formal\\\\legs\\\\l1_052_pants__suit_paulnight\\\\l1_052_ma_pants__suit_paulnight.mesh\"],\"sections\":[\"pants_cp77_male_suit_pants_black_0_skinned\",\"pants_cp77_male_suit_pants_black_1_skinned\"],\"vertices\":3158,\"triangles\":5374,\"sha256\":\"26c9feb21e4fa459d98fe79df17b7d12edec929b95a8e01dda420dd3823c0fbc\",\"sourceMeshSha256\":\"ad015a07917a25f61668f8815c286622b2abfd99043377acc7283b2bc4df7e96\",\"sourceGlbSha256\":\"86b24e9560087e759277db56ba4b39f1448dca8b6050efec986aad109fd0bc48\",\"sourceLOD\":\"LOD1\",\"originalVertexIndicesPreserved\":true,\"originalUVPreserved\":true,\"sourceSubmeshCount\":2,\"originalExtraWeightsRetargeted\":0.0,\"sourceJointCount\":32,\"materialApproximation\":\"RED4 original first MLSetup layer only; original multi-layer mask not reconstructed\",\"materialSource\":{\"sourceSetup\":\"base\\\\characters\\\\garment\\\\citizen_formal\\\\legs\\\\l1_052_pants__suit_paulnight\\\\textures\\\\ml_l1_052_ma_pants__suit_paulnight_black.mlsetup\",\"sourceTemplate\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\nylon\\\\nylon_metallic_01_30.mltemplate\",\"sourceColorScale\":\"078fe3_d42857\",\"sourceMaterialTile\":10.1000004,\"templateTile\":8,\"sourceTotalLayers\":20,\"textures\":{\"base_color\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\nylon\\\\nylon_metallic_01_d.xbm\",\"normal\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\nylon\\\\nylon_metallic_01_n.xbm\",\"roughness\":\"base\\\\surfaces\\\\materials\\\\fabric\\\\nylon\\\\nylon_metallic_01_r.xbm\"},\"sourceTint\":[0.0429899991,0.0429899991,0.0429899991],\"selectedAppearance\":\"black\",\"selectedMaterial\":\"ml_l1_052_ma_pants__suit_paulnight_masksset_black\"},\"originalCapMaterialRestored\":false,\"originalCapMaskRestored\":false,\"physicalCapRigid\":false,\"hairDynamicsPreserved\":null,\"nativeVisualAccepted\":false,\"sourceGame\":\"Cyberpunk 2077\"}]"));
    // Generated wardrobe data; do not edit individual SDK fragments.
    // Emitter: tools/dev/generate_wardrobe_catalog.py; data: characters/wardrobe/repository.json.
    WardrobeCatalog["bundles"].push(...JSON.parse("[{\"id\":\"combo_necklace_valentino\",\"category\":\"Accessories\",\"model\":\"characters/wardrobe/Accessories/combo_necklace_valentino.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/wardrobe/Neckwear/necklace_valentino.ydd\"],\"sections\":[\"accessory_necklace_valentino_0_skinned\"],\"vertices\":315,\"triangles\":288,\"sha256\":\"123591520e945787fde72b41241309e848251b28c603219e4ac87f3954b91256\",\"components\":[\"necklace_valentino\"]},{\"id\":\"combo_scarf_rogue\",\"category\":\"Accessories\",\"model\":\"characters/wardrobe/Accessories/combo_scarf_rogue.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/wardrobe/Neckwear/scarf_rogue.ydd\"],\"sections\":[\"accessory_scarf_rogue_0_skinned\"],\"vertices\":1570,\"triangles\":2900,\"sha256\":\"af8a9d96cacd1d45f5829794a7f4f1aacd55670736e01fde20a866b6cdcd68bc\",\"components\":[\"scarf_rogue\"]},{\"id\":\"combo_goggles_nomad\",\"category\":\"Accessories\",\"model\":\"characters/wardrobe/Accessories/combo_goggles_nomad.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/wardrobe/Eyewear/goggles_nomad.ydd\"],\"sections\":[\"accessory_goggles_nomad_0_skinned\"],\"vertices\":1474,\"triangles\":1982,\"sha256\":\"d9e01719ca433d54ba158c2cec1bd9eff50fcdaf038b5659e68a691c8c09bf58\",\"components\":[\"goggles_nomad\"]},{\"id\":\"combo_goggles_nomad_necklace_valentino\",\"category\":\"Accessories\",\"model\":\"characters/wardrobe/Accessories/combo_goggles_nomad_necklace_valentino.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/wardrobe/Eyewear/goggles_nomad.ydd\",\"characters/wardrobe/Neckwear/necklace_valentino.ydd\"],\"sections\":[\"accessory_goggles_nomad_0_skinned\",\"accessory_necklace_valentino_0_skinned\"],\"vertices\":1789,\"triangles\":2270,\"sha256\":\"8cdad57ca928abafaf8d94f1e5c888c207d8357426e401396e1463f42609d94b\",\"components\":[\"goggles_nomad\",\"necklace_valentino\"]},{\"id\":\"combo_goggles_nomad_scarf_rogue\",\"category\":\"Accessories\",\"model\":\"characters/wardrobe/Accessories/combo_goggles_nomad_scarf_rogue.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/wardrobe/Eyewear/goggles_nomad.ydd\",\"characters/wardrobe/Neckwear/scarf_rogue.ydd\"],\"sections\":[\"accessory_goggles_nomad_0_skinned\",\"accessory_scarf_rogue_0_skinned\"],\"vertices\":3044,\"triangles\":4882,\"sha256\":\"b41ca226baf1aaa657b5cfc5c1f835086ae21fc12eea6caa9c5607451afb8c1f\",\"components\":[\"goggles_nomad\",\"scarf_rogue\"]},{\"id\":\"combo_cap_player\",\"category\":\"Accessories\",\"model\":\"characters/wardrobe/Accessories/combo_cap_player.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/wardrobe/Headwear/cap_player.ydd\"],\"sections\":[\"accessory_cap_player_0_skinned\"],\"vertices\":1987,\"triangles\":2376,\"sha256\":\"863d4c5bd778297858b194e2771573614d1077283a0715eff09d8a9c827962c3\",\"components\":[\"cap_player\"]},{\"id\":\"combo_cap_player_necklace_valentino\",\"category\":\"Accessories\",\"model\":\"characters/wardrobe/Accessories/combo_cap_player_necklace_valentino.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/wardrobe/Headwear/cap_player.ydd\",\"characters/wardrobe/Neckwear/necklace_valentino.ydd\"],\"sections\":[\"accessory_cap_player_0_skinned\",\"accessory_necklace_valentino_0_skinned\"],\"vertices\":2302,\"triangles\":2664,\"sha256\":\"9103b8f7f43fcbce36cbd3bd1b6ccac970349ab66a861db52d97bc70e867d79d\",\"components\":[\"cap_player\",\"necklace_valentino\"]},{\"id\":\"combo_cap_player_scarf_rogue\",\"category\":\"Accessories\",\"model\":\"characters/wardrobe/Accessories/combo_cap_player_scarf_rogue.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/wardrobe/Headwear/cap_player.ydd\",\"characters/wardrobe/Neckwear/scarf_rogue.ydd\"],\"sections\":[\"accessory_cap_player_0_skinned\",\"accessory_scarf_rogue_0_skinned\"],\"vertices\":3557,\"triangles\":5276,\"sha256\":\"38f7e3029b30205baf0527e9e5c1d244ed1e8d2a4c2500657ff126e939cff24e\",\"components\":[\"cap_player\",\"scarf_rogue\"]},{\"id\":\"combo_cap_player_goggles_nomad\",\"category\":\"Accessories\",\"model\":\"characters/wardrobe/Accessories/combo_cap_player_goggles_nomad.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/wardrobe/Headwear/cap_player.ydd\",\"characters/wardrobe/Eyewear/goggles_nomad.ydd\"],\"sections\":[\"accessory_cap_player_0_skinned\",\"accessory_goggles_nomad_0_skinned\"],\"vertices\":3461,\"triangles\":4358,\"sha256\":\"d3bdde0f197775c93b2ec9999dae8d16f494f306e6186efb0678b558a63e669e\",\"components\":[\"cap_player\",\"goggles_nomad\"]},{\"id\":\"combo_cap_player_goggles_nomad_necklace_valentino\",\"category\":\"Accessories\",\"model\":\"characters/wardrobe/Accessories/combo_cap_player_goggles_nomad_necklace_valentino.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/wardrobe/Headwear/cap_player.ydd\",\"characters/wardrobe/Eyewear/goggles_nomad.ydd\",\"characters/wardrobe/Neckwear/necklace_valentino.ydd\"],\"sections\":[\"accessory_cap_player_0_skinned\",\"accessory_goggles_nomad_0_skinned\",\"accessory_necklace_valentino_0_skinned\"],\"vertices\":3776,\"triangles\":4646,\"sha256\":\"8e310f9e4bf253a40ae00c76c82bed339e4f0f5c6d672d7562d1395aab14edaa\",\"components\":[\"cap_player\",\"goggles_nomad\",\"necklace_valentino\"]},{\"id\":\"combo_cap_player_goggles_nomad_scarf_rogue\",\"category\":\"Accessories\",\"model\":\"characters/wardrobe/Accessories/combo_cap_player_goggles_nomad_scarf_rogue.ydd\",\"rig\":\"female_base\",\"candidate\":false,\"source\":[\"characters/wardrobe/Headwear/cap_player.ydd\",\"characters/wardrobe/Eyewear/goggles_nomad.ydd\",\"characters/wardrobe/Neckwear/scarf_rogue.ydd\"],\"sections\":[\"accessory_cap_player_0_skinned\",\"accessory_goggles_nomad_0_skinned\",\"accessory_scarf_rogue_0_skinned\"],\"vertices\":5031,\"triangles\":7258,\"sha256\":\"a71a7adf7b400296606c8365aff745f771c91df23021424fc401150d91b97066\",\"components\":[\"cap_player\",\"goggles_nomad\",\"scarf_rogue\"]}]"));
    // Generated wardrobe data; do not edit individual SDK fragments.
    // Emitter: tools/dev/generate_wardrobe_catalog.py; data: characters/wardrobe/repository.json.
    WardrobeCatalog["bases"].push(...JSON.parse("[{\"id\":\"female_casual_02\",\"prefab\":\"prefabs/characters/female_casual_02.nprefab\",\"model\":\"characters/humanoid/variants/female_casual_02/models/female_casual_02.ydd\",\"rig\":\"female_base\"},{\"id\":\"female_corporate_01\",\"prefab\":\"prefabs/characters/female_corporate_01.nprefab\",\"model\":\"characters/humanoid/variants/female_corporate_01/models/female_corporate_01.ydd\",\"rig\":\"female_base\"},{\"id\":\"female_punk_01\",\"prefab\":\"prefabs/characters/female_punk_01.nprefab\",\"model\":\"characters/humanoid/variants/female_punk_01/models/female_punk_01.ydd\",\"rig\":\"female_base\"},{\"id\":\"female_streetworn_01\",\"prefab\":\"prefabs/characters/female_streetworn_01.nprefab\",\"model\":\"characters/humanoid/variants/female_streetworn_01/models/female_streetworn_01.ydd\",\"rig\":\"female_base\"},{\"id\":\"female_urban_01\",\"prefab\":\"prefabs/characters/female_urban_01.nprefab\",\"model\":\"characters/humanoid/variants/female_urban_01/models/female_urban_01.ydd\",\"rig\":\"female_base\"},{\"id\":\"male_urban_01_coverage\",\"prefab\":\"prefabs/characters/male_urban_01_coverage_qa.nprefab\",\"model\":\"characters/humanoid/variants/male_urban_01_coverage/models/male_urban_01_coverage.ydd\",\"rig\":\"male_base_deformation_driven\",\"candidate\":true,\"allowBald\":true,\"graph\":\"characters/humanoid/male_base/animations/wardrobe_locomotion.nagraph.xml\",\"actions\":[\"upstairs\",\"downstairs\",\"start\",\"stop\",\"left\",\"right\"]}]"));
    // Generated wardrobe data; do not edit individual SDK fragments.
    // Emitter: tools/dev/generate_wardrobe_catalog.py; data: characters/wardrobe/repository.json.
    WardrobeCatalog["upperBundles"].push(...JSON.parse("[{\"model\":\"characters/wardrobe/UpperBody/female_casual_02_upperbody.ydd\",\"rig\":\"female_base\",\"inner\":\"female_casual_02_inner\",\"outer\":null,\"candidate\":false,\"coverage\":{\"policy\":\"source-verified-section-selection\",\"visibleSkin\":[\"hands_skinned\"],\"hiddenRawBody\":true}},{\"model\":\"characters/wardrobe/UpperBody/female_corporate_01_upperbody.ydd\",\"rig\":\"female_base\",\"inner\":\"female_corporate_01_inner\",\"outer\":\"female_corporate_01_outer\",\"candidate\":false,\"coverage\":{\"policy\":\"source-verified-section-selection\",\"visibleSkin\":[\"hands_skinned\"],\"hiddenRawBody\":true}},{\"model\":\"characters/wardrobe/UpperBody/female_punk_01_upperbody.ydd\",\"rig\":\"female_base\",\"inner\":\"female_punk_01_inner\",\"outer\":\"female_punk_01_outer\",\"candidate\":false,\"coverage\":{\"policy\":\"source-verified-section-selection\",\"visibleSkin\":[\"hands_skinned\"],\"hiddenRawBody\":true}},{\"model\":\"characters/wardrobe/UpperBody/female_streetworn_01_upperbody.ydd\",\"rig\":\"female_base\",\"inner\":\"female_streetworn_01_inner\",\"outer\":\"female_streetworn_01_outer\",\"candidate\":false,\"coverage\":{\"policy\":\"source-verified-section-selection\",\"visibleSkin\":[\"hands_skinned\"],\"hiddenRawBody\":true}},{\"model\":\"characters/wardrobe/UpperBody/female_urban_01_upperbody.ydd\",\"rig\":\"female_base\",\"inner\":\"female_urban_01_inner\",\"outer\":\"female_urban_01_outer\",\"candidate\":false,\"coverage\":{\"policy\":\"source-verified-section-selection\",\"visibleSkin\":[\"hands_skinned\"],\"hiddenRawBody\":true}},{\"model\":\"characters/wardrobe/UpperLayers/layer_female_casual_02_inner__female_corporate_01_outer.ydd\",\"rig\":\"female_base\",\"inner\":\"female_casual_02_inner\",\"outer\":\"female_corporate_01_outer\",\"candidate\":true,\"collision\":{\"method\":\"bind-pose-grid-strict-segment-triangle-v1\",\"innerTriangles\":5120,\"outerTriangles\":12744,\"testedPairs\":28947,\"intersectionPairs\":1560,\"affectedInnerTriangles\":566,\"status\":\"intersection_detected\",\"animationVerified\":false,\"coplanarVerified\":false},\"bodyMasks\":[{\"section\":\"hands_skinned\",\"triangles\":4934,\"hidden\":0,\"visible\":4934,\"maskHex\":\"0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000\",\"sourceSha256\":\"bce1d7ca8726bd93cd9d87d2f50fe703800346ff56acfc390426c34d79b006eb\"}],\"coverage\":{\"policy\":\"conservative-section-mask\",\"visibleSkin\":[\"hands_skinned\"],\"hiddenRawBody\":true}},{\"model\":\"characters/wardrobe/UpperLayers/layer_female_casual_02_inner__female_punk_01_outer.ydd\",\"rig\":\"female_base\",\"inner\":\"female_casual_02_inner\",\"outer\":\"female_punk_01_outer\",\"candidate\":true,\"collision\":{\"method\":\"bind-pose-grid-strict-segment-triangle-v1\",\"innerTriangles\":5120,\"outerTriangles\":11404,\"testedPairs\":23961,\"intersectionPairs\":2265,\"affectedInnerTriangles\":926,\"status\":\"intersection_detected\",\"animationVerified\":false,\"coplanarVerified\":false},\"bodyMasks\":[{\"section\":\"hands_skinned\",\"triangles\":4934,\"hidden\":0,\"visible\":4934,\"maskHex\":\"0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000\",\"sourceSha256\":\"bce1d7ca8726bd93cd9d87d2f50fe703800346ff56acfc390426c34d79b006eb\"}],\"coverage\":{\"policy\":\"conservative-section-mask\",\"visibleSkin\":[\"hands_skinned\"],\"hiddenRawBody\":true}},{\"model\":\"characters/wardrobe/UpperLayers/layer_female_casual_02_inner__female_streetworn_01_outer.ydd\",\"rig\":\"female_base\",\"inner\":\"female_casual_02_inner\",\"outer\":\"female_streetworn_01_outer\",\"candidate\":true,\"collision\":{\"method\":\"bind-pose-grid-strict-segment-triangle-v1\",\"innerTriangles\":5120,\"outerTriangles\":13487,\"testedPairs\":27737,\"intersectionPairs\":2985,\"affectedInnerTriangles\":1061,\"status\":\"intersection_detected\",\"animationVerified\":false,\"coplanarVerified\":false},\"bodyMasks\":[{\"section\":\"hands_skinned\",\"triangles\":4934,\"hidden\":0,\"visible\":4934,\"maskHex\":\"0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000\",\"sourceSha256\":\"bce1d7ca8726bd93cd9d87d2f50fe703800346ff56acfc390426c34d79b006eb\"}],\"coverage\":{\"policy\":\"conservative-section-mask\",\"visibleSkin\":[\"hands_skinned\"],\"hiddenRawBody\":true}},{\"model\":\"characters/wardrobe/UpperLayers/layer_female_corporate_01_inner__female_punk_01_outer.ydd\",\"rig\":\"female_base\",\"inner\":\"female_corporate_01_inner\",\"outer\":\"female_punk_01_outer\",\"candidate\":true,\"collision\":{\"method\":\"bind-pose-grid-strict-segment-triangle-v1\",\"innerTriangles\":7054,\"outerTriangles\":11404,\"testedPairs\":16286,\"intersectionPairs\":848,\"affectedInnerTriangles\":449,\"status\":\"intersection_detected\",\"animationVerified\":false,\"coplanarVerified\":false},\"bodyMasks\":[{\"section\":\"hands_skinned\",\"triangles\":4934,\"hidden\":160,\"visible\":4774,\"maskHex\":\"000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001400000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000e0ff7fc300000000000080000000000000f0ff7f3f0001f8ffffff00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000080f8ffffffa763d30f00000000000000000040000000700000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000fcffff3f\",\"sourceSha256\":\"bce1d7ca8726bd93cd9d87d2f50fe703800346ff56acfc390426c34d79b006eb\"}],\"coverage\":{\"policy\":\"conservative-section-mask\",\"visibleSkin\":[\"hands_skinned\"],\"hiddenRawBody\":true}},{\"model\":\"characters/wardrobe/UpperLayers/layer_female_corporate_01_inner__female_streetworn_01_outer.ydd\",\"rig\":\"female_base\",\"inner\":\"female_corporate_01_inner\",\"outer\":\"female_streetworn_01_outer\",\"candidate\":true,\"collision\":{\"method\":\"bind-pose-grid-strict-segment-triangle-v1\",\"innerTriangles\":7054,\"outerTriangles\":13487,\"testedPairs\":31256,\"intersectionPairs\":1989,\"affectedInnerTriangles\":761,\"status\":\"intersection_detected\",\"animationVerified\":false,\"coplanarVerified\":false},\"bodyMasks\":[{\"section\":\"hands_skinned\",\"triangles\":4934,\"hidden\":160,\"visible\":4774,\"maskHex\":\"000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001400000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000e0ff7fc300000000000080000000000000f0ff7f3f0001f8ffffff00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000080f8ffffffa763d30f00000000000000000040000000700000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000fcffff3f\",\"sourceSha256\":\"bce1d7ca8726bd93cd9d87d2f50fe703800346ff56acfc390426c34d79b006eb\"}],\"coverage\":{\"policy\":\"conservative-section-mask\",\"visibleSkin\":[\"hands_skinned\"],\"hiddenRawBody\":true}},{\"model\":\"characters/wardrobe/UpperLayers/layer_female_punk_01_inner__female_corporate_01_outer.ydd\",\"rig\":\"female_base\",\"inner\":\"female_punk_01_inner\",\"outer\":\"female_corporate_01_outer\",\"candidate\":true,\"collision\":{\"method\":\"bind-pose-grid-strict-segment-triangle-v1\",\"innerTriangles\":8320,\"outerTriangles\":12744,\"testedPairs\":14224,\"intersectionPairs\":544,\"affectedInnerTriangles\":80,\"status\":\"intersection_detected\",\"animationVerified\":false,\"coplanarVerified\":false},\"bodyMasks\":[{\"section\":\"hands_skinned\",\"triangles\":4934,\"hidden\":0,\"visible\":4934,\"maskHex\":\"0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000\",\"sourceSha256\":\"bce1d7ca8726bd93cd9d87d2f50fe703800346ff56acfc390426c34d79b006eb\"}],\"coverage\":{\"policy\":\"conservative-section-mask\",\"visibleSkin\":[\"hands_skinned\"],\"hiddenRawBody\":true}},{\"model\":\"characters/wardrobe/UpperLayers/layer_female_punk_01_inner__female_streetworn_01_outer.ydd\",\"rig\":\"female_base\",\"inner\":\"female_punk_01_inner\",\"outer\":\"female_streetworn_01_outer\",\"candidate\":true,\"collision\":{\"method\":\"bind-pose-grid-strict-segment-triangle-v1\",\"innerTriangles\":8320,\"outerTriangles\":13487,\"testedPairs\":6339,\"intersectionPairs\":579,\"affectedInnerTriangles\":132,\"status\":\"intersection_detected\",\"animationVerified\":false,\"coplanarVerified\":false},\"bodyMasks\":[{\"section\":\"hands_skinned\",\"triangles\":4934,\"hidden\":0,\"visible\":4934,\"maskHex\":\"0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000\",\"sourceSha256\":\"bce1d7ca8726bd93cd9d87d2f50fe703800346ff56acfc390426c34d79b006eb\"}],\"coverage\":{\"policy\":\"conservative-section-mask\",\"visibleSkin\":[\"hands_skinned\"],\"hiddenRawBody\":true}},{\"model\":\"characters/wardrobe/UpperLayers/layer_female_streetworn_01_inner__female_corporate_01_outer.ydd\",\"rig\":\"female_base\",\"inner\":\"female_streetworn_01_inner\",\"outer\":\"female_corporate_01_outer\",\"candidate\":true,\"collision\":{\"method\":\"bind-pose-grid-strict-segment-triangle-v1\",\"innerTriangles\":5808,\"outerTriangles\":12744,\"testedPairs\":41976,\"intersectionPairs\":3201,\"affectedInnerTriangles\":858,\"status\":\"intersection_detected\",\"animationVerified\":false,\"coplanarVerified\":false},\"bodyMasks\":[{\"section\":\"hands_skinned\",\"triangles\":4934,\"hidden\":0,\"visible\":4934,\"maskHex\":\"0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000\",\"sourceSha256\":\"bce1d7ca8726bd93cd9d87d2f50fe703800346ff56acfc390426c34d79b006eb\"}],\"coverage\":{\"policy\":\"conservative-section-mask\",\"visibleSkin\":[\"hands_skinned\"],\"hiddenRawBody\":true}},{\"model\":\"characters/wardrobe/UpperLayers/layer_female_streetworn_01_inner__female_punk_01_outer.ydd\",\"rig\":\"female_base\",\"inner\":\"female_streetworn_01_inner\",\"outer\":\"female_punk_01_outer\",\"candidate\":true,\"collision\":{\"method\":\"bind-pose-grid-strict-segment-triangle-v1\",\"innerTriangles\":5808,\"outerTriangles\":11404,\"testedPairs\":33864,\"intersectionPairs\":2959,\"affectedInnerTriangles\":945,\"status\":\"intersection_detected\",\"animationVerified\":false,\"coplanarVerified\":false},\"bodyMasks\":[{\"section\":\"hands_skinned\",\"triangles\":4934,\"hidden\":0,\"visible\":4934,\"maskHex\":\"0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000\",\"sourceSha256\":\"bce1d7ca8726bd93cd9d87d2f50fe703800346ff56acfc390426c34d79b006eb\"}],\"coverage\":{\"policy\":\"conservative-section-mask\",\"visibleSkin\":[\"hands_skinned\"],\"hiddenRawBody\":true}}]"));
    // Generated wardrobe data; do not edit individual SDK fragments.
    // Emitter: tools/dev/generate_wardrobe_catalog.py; data: characters/wardrobe/repository.json.
    WardrobeCatalog["hairProfiles"].push(...JSON.parse("[{\"id\":\"black_carbon\",\"source\":\"base/characters/common/hair/textures/hair_profiles/black_carbon.hp\",\"sourceSha256\":\"3e69ab15158a7afb21fdd3dff5f0bf6d03cefec6d7db8d873e2145d010145e4e\",\"imageSha256\":\"757c81d75a87f5cb642ebcb5132efa68db6afaa52a7c90d7a6cbc99905757442\",\"previewColor\":\"#212322\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@black_carbon\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":4},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"black_salt_n_pepper\",\"source\":\"base/characters/common/hair/textures/hair_profiles/black_salt_n_pepper.hp\",\"sourceSha256\":\"f93f39db3a20cf15307d0c7fcb2024c56f15af85573d56eb1317f3eb27a6ee33\",\"imageSha256\":\"cb899a116f71b1a6036147a18137b0cd8f745a3eb3364179e94ac1722f8cb2b1\",\"previewColor\":\"#322e29\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@black_salt_n_pepper\",\"sourceGradientStops\":{\"rootToTip\":3,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"blonde_dishwater\",\"source\":\"base/characters/common/hair/textures/hair_profiles/blonde_dishwater.hp\",\"sourceSha256\":\"d95c3fc8aa7167ec42c5190ae879748d4b9fc7c7cf475b642a3cb87cd7136334\",\"imageSha256\":\"c26b6225f9097b824cd9d0cbb0e653cd23eb807df6dcb018a281cb7dcdb4a379\",\"previewColor\":\"#79735a\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@blonde_dishwater\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":4},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"blonde_golden\",\"source\":\"base/characters/common/hair/textures/hair_profiles/blonde_golden.hp\",\"sourceSha256\":\"5f4b01616d3729566b387d7f45686143f43f3a5a86745c35b6c2946793ccf497\",\"imageSha256\":\"cd6f72c2f0537df34534e4529f7aa9cc51a395c6143176979168b7700cb4a987\",\"previewColor\":\"#c8a477\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@blonde_golden\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"blonde_platinum\",\"source\":\"base/characters/common/hair/textures/hair_profiles/blonde_platinum.hp\",\"sourceSha256\":\"cdaae3d30f97a8d21626da647904a19596df7d1496bdc9f0482a2acca282e8c1\",\"imageSha256\":\"0d04a4b82d10f8971c32df57b2839a768207f23d77e53e63fd888d1a3cd863ea\",\"previewColor\":\"#beb898\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@blonde_platinum\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":4},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"blue_red_ombre\",\"source\":\"base/characters/common/hair/textures/hair_profiles/blue_red_ombre.hp\",\"sourceSha256\":\"b9424294b58c1bb9e991be674c5c2c0bf2607a1f63f13359328e138928b7502b\",\"imageSha256\":\"b1a8597044a97cc166f7703d2ac45ba024afb30934e40e7afb18dd674b134469\",\"previewColor\":\"#3f237d\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@blue_red_ombre\",\"sourceGradientStops\":{\"rootToTip\":5,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"blue_sapphire\",\"source\":\"base/characters/common/hair/textures/hair_profiles/blue_sapphire.hp\",\"sourceSha256\":\"4bb014f9a4be8a7eb07686363c36d7eb3e6fc568a639722046026fdb6b2c2e39\",\"imageSha256\":\"88ebe7ec3936a0db308eb9164d005706888109ad087b82b7edc20d8ea2abfe12\",\"previewColor\":\"#225a94\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@blue_sapphire\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"blue_sky\",\"source\":\"base/characters/common/hair/textures/hair_profiles/blue_sky.hp\",\"sourceSha256\":\"eb7bbd891bce7e18f14ec9bde0eba7d02610f10f0d8b3a313a09338fb7b81f89\",\"imageSha256\":\"d9cf87d1f5f3c71f5a7966a280abf4f140f82a5b366a48a0d263a9ad18710469\",\"previewColor\":\"#7ca8b7\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@blue_sky\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":4},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"blue_steel\",\"source\":\"base/characters/common/hair/textures/hair_profiles/blue_steel.hp\",\"sourceSha256\":\"421bbf02ac548aaff38115552499467c96cbf71a72a79d1fa4d1f8c639a66d08\",\"imageSha256\":\"61a98aaa2bade470886a4774047cb418f4f4767dfa8091524b305f45ec75c7c1\",\"previewColor\":\"#595b8d\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@blue_steel\",\"sourceGradientStops\":{\"rootToTip\":5,\"strandId\":4},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"brown_liquorice\",\"source\":\"base/characters/common/hair/textures/hair_profiles/brown_liquorice.hp\",\"sourceSha256\":\"57b9999e9918137ada13e536ccc130caca48f6aca08290525063b54b9e2cdcec\",\"imageSha256\":\"a22bcaee0d56e7d3e44f50ddd54d3eefd646760eab57b2aafe5b19ca47fa66be\",\"previewColor\":\"#453c34\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@brown_liquorice\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":4},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"brown_medium\",\"source\":\"base/characters/common/hair/textures/hair_profiles/brown_medium.hp\",\"sourceSha256\":\"2c89b15b9daa9d4380d8c77e0d9ea36c2c50e009c9a7345bf1537b26c35596ce\",\"imageSha256\":\"4a5ba94924ee207216946bf9855f6fe95c4e8e01c2f572c16c122a1b35e0ab97\",\"previewColor\":\"#574232\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@brown_medium\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":4},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"brown_ombre\",\"source\":\"base/characters/common/hair/textures/hair_profiles/brown_ombre.hp\",\"sourceSha256\":\"df87d54232071ec55236159b040f86ef73c3c70fc8aebbfd02fc2c046dfa2fc8\",\"imageSha256\":\"5811298335f93817e79bcb60971bc162da02d251e388b0ac51a79d135f7b4870\",\"previewColor\":\"#453e39\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@brown_ombre\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":4},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"citrus_yellow\",\"source\":\"base/characters/common/hair/textures/hair_profiles/citrus_yellow.hp\",\"sourceSha256\":\"be680f0f234eb0cbe56ad34b198aca3386b342a82d47649585247b6938019f76\",\"imageSha256\":\"c1fe2205cf4c77606a001c331c483750f07ecf398d51c8b75af5417a7201e38a\",\"previewColor\":\"#c0ad27\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@citrus_yellow\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cold_white\",\"source\":\"base/characters/common/hair/textures/hair_profiles/cold_white.hp\",\"sourceSha256\":\"098fe5856ba0e23208a6c5766ce4f7566aacf1029b66c23dd40cebb85126e9c2\",\"imageSha256\":\"24f6ed1d36ab778942f1ef62f19d319923179e4ce08c149102b9ce567871a83d\",\"previewColor\":\"#a6b9be\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@cold_white\",\"sourceGradientStops\":{\"rootToTip\":5,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"cyberpunk_yellow\",\"source\":\"base/characters/common/hair/textures/hair_profiles/cyberpunk_yellow.hp\",\"sourceSha256\":\"11e69e7dfc713dfce7d45c152d7b9a187e94a7136695d6a77402c2af2462f4c3\",\"imageSha256\":\"3a8c8616a849e463501aa88f9e5a24b45930ce2ed60413129529b15575963840\",\"previewColor\":\"#60d45f\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@cyberpunk_yellow\",\"sourceGradientStops\":{\"rootToTip\":5,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"dark_purple\",\"source\":\"base/characters/common/hair/textures/hair_profiles/dark_purple.hp\",\"sourceSha256\":\"c8f4d1d8534828df9cf59a1727909050dac9b1e12cf6977abed32e0fd933fa9a\",\"imageSha256\":\"fd6e2673f0ffde3fc84ff15e46444dfc183f5c76c8c345b41b44b5706d85add3\",\"previewColor\":\"#4b2379\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@dark_purple\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"ginger_copper\",\"source\":\"base/characters/common/hair/textures/hair_profiles/ginger_copper.hp\",\"sourceSha256\":\"a05e0f976b3cef2b418d7e600616ee9e60275f189d1a779cdcc4f686d2192628\",\"imageSha256\":\"e4c29ef3e9bf3805fbbd5d5eeeb58ab89ecebaf5df9cad6e6ec6cc307cd5d9ba\",\"previewColor\":\"#a15640\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@ginger_copper\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"ginger_strawberry\",\"source\":\"base/characters/common/hair/textures/hair_profiles/ginger_strawberry.hp\",\"sourceSha256\":\"f4b8924889b4dfb94881277efb31c8ddf6262260ee30da7ae8a10a2c51345d0f\",\"imageSha256\":\"4eb017f0954df760a8b82d4c2b8bda4aab113fdac36bdb6fe6d5507a161196a1\",\"previewColor\":\"#b23633\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@ginger_strawberry\",\"sourceGradientStops\":{\"rootToTip\":3,\"strandId\":3},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"goblin_green\",\"source\":\"base/characters/common/hair/textures/hair_profiles/goblin_green.hp\",\"sourceSha256\":\"33d881944115d70d7bbd8a128390a8c15eab83acc822ec0654a3750639867164\",\"imageSha256\":\"25c1499a2698557eca2a5267326df9ea4959dac4763ab26162cc314ef48b3b30\",\"previewColor\":\"#037a22\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@goblin_green\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":4},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"gray_gunmetal\",\"source\":\"base/characters/common/hair/textures/hair_profiles/gray_gunmetal.hp\",\"sourceSha256\":\"73597c82b9f65aa6c859157c44bdb5d884b28b212511cbe164af59838251416d\",\"imageSha256\":\"3927572568027af4e3795b26c8b77bbe1dee3b9bb0a4767225fb656d0ee186ae\",\"previewColor\":\"#767678\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@gray_gunmetal\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":4},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"green_orange\",\"source\":\"base/characters/common/hair/textures/hair_profiles/green_orange.hp\",\"sourceSha256\":\"fd3c4f0c54c4f0085d1bfa4f9a607127541542838645fb91b618d9329478b06f\",\"imageSha256\":\"05158d3fe8b60d71391f82d4b9f830bd4b2db3a0beaf2ab9ee4829d7470a5d97\",\"previewColor\":\"#599b42\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@green_orange\",\"sourceGradientStops\":{\"rootToTip\":5,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"green_toxic\",\"source\":\"base/characters/common/hair/textures/hair_profiles/green_toxic.hp\",\"sourceSha256\":\"857283fa8728ef369fb874ab8c8b8222fc80d03db9d24f72c994db38038f9559\",\"imageSha256\":\"31ad4283e5c24caea5de963a3d1696f8a4515861ed19b2581045b8dad6291cf4\",\"previewColor\":\"#61d527\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@green_toxic\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"liliac\",\"source\":\"base/characters/common/hair/textures/hair_profiles/liliac.hp\",\"sourceSha256\":\"2c114947d5f05b0737a8a92061418183bdd8c85755de306b19b0f108c3e314d8\",\"imageSha256\":\"e8980047ffeb1e1d6ccc34292190f925574c1b9b6d97b0e54a7f9e9c9d42a578\",\"previewColor\":\"#af38bb\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@liliac\",\"sourceGradientStops\":{\"rootToTip\":3,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"liliac_ombre\",\"source\":\"base/characters/common/hair/textures/hair_profiles/liliac_ombre.hp\",\"sourceSha256\":\"7b0e23ed1988fa3ff6f55a6332410cd7eb6ca7d19ecbee92a54063daec631df0\",\"imageSha256\":\"b0aabba5ad081998135fb18f3fd27d5eeaa251225c6e0a3170d121cbd73923b3\",\"previewColor\":\"#af6485\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@liliac_ombre\",\"sourceGradientStops\":{\"rootToTip\":5,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"mermaid_aquamarine\",\"source\":\"base/characters/common/hair/textures/hair_profiles/mermaid_aquamarine.hp\",\"sourceSha256\":\"5c3530949b33d20fae1a3732114ec6956d95b03cdfe5e70411a41a7e99f80884\",\"imageSha256\":\"1eb784e18be984abb5782c55342d9c293f56e80446ce5ecf043c7c9455933635\",\"previewColor\":\"#1f666a\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@mermaid_aquamarine\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"phoenix_fire\",\"source\":\"base/characters/common/hair/textures/hair_profiles/phoenix_fire.hp\",\"sourceSha256\":\"4274722314a70f90c81bbb6bf66fa9d51f95c4c56737cbca6240cb5f061565de\",\"imageSha256\":\"415d2f967344bd218140821e3698c6f3bff7c430470091976cb7d9cd1853cd58\",\"previewColor\":\"#f47127\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@phoenix_fire\",\"sourceGradientStops\":{\"rootToTip\":5,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"pink_magenta\",\"source\":\"base/characters/common/hair/textures/hair_profiles/pink_magenta.hp\",\"sourceSha256\":\"9d1483bbbc66ae441bdced4da652fd9a11217a7869faf4b5fe9d8da32e47dbe7\",\"imageSha256\":\"c4b5de2ddd521ae5f068c244f4e732f4a6e73f1c26439bb2a1df50016756920d\",\"previewColor\":\"#c83961\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@pink_magenta\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":3},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"pink_rose\",\"source\":\"base/characters/common/hair/textures/hair_profiles/pink_rose.hp\",\"sourceSha256\":\"27466442858d565cd18ee4f2eb338faab97a7d11c32835ab46da85e4e74291ae\",\"imageSha256\":\"5919377419d17066a67e5c9dc46a88f9dbc7fe52de1493bb21512bacef344d12\",\"previewColor\":\"#bc7176\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@pink_rose\",\"sourceGradientStops\":{\"rootToTip\":3,\"strandId\":3},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"purple_blonde\",\"source\":\"base/characters/common/hair/textures/hair_profiles/purple_blonde.hp\",\"sourceSha256\":\"3125e8ae0d39d3f7a0ba856d93f692d12426adea2592777a8d9ab80ab1f00027\",\"imageSha256\":\"73b0a1919ac773b1d240a4ae4401c113ea3775e5e00be557b9f03d2aee2fb86f\",\"previewColor\":\"#bf875d\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@purple_blonde\",\"sourceGradientStops\":{\"rootToTip\":5,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"purple_ombre\",\"source\":\"base/characters/common/hair/textures/hair_profiles/purple_ombre.hp\",\"sourceSha256\":\"f82652ecb384f73da0d9f46aa1c863fc435373697a5365f4ccce64c2f8e5c81b\",\"imageSha256\":\"45d539c6ecdc98a0b0d3ef5ddc86076a55344a54e0eb37d7d21b96403d5ad9b1\",\"previewColor\":\"#cc2eab\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@purple_ombre\",\"sourceGradientStops\":{\"rootToTip\":5,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"red_apple\",\"source\":\"base/characters/common/hair/textures/hair_profiles/red_apple.hp\",\"sourceSha256\":\"bf0916cc24386a41b682948f7e1b618d28c8c9bcddaa215c6950177845cdc5d5\",\"imageSha256\":\"0df9a2eec009b7e1b0e6ab555ac8946ba3b7baae8015281d49c1652c79bb69bb\",\"previewColor\":\"#b22319\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@red_apple\",\"sourceGradientStops\":{\"rootToTip\":3,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"red_merlot\",\"source\":\"base/characters/common/hair/textures/hair_profiles/red_merlot.hp\",\"sourceSha256\":\"60d5495886645ae44b6bdfc0de5d34fd32f73a580f2b28aac9ca85071f7bc793\",\"imageSha256\":\"42ce0d09fe2f0d0fa46cf4d0a4de681fcc6a15a5d695b6a7875ea402db7338dd\",\"previewColor\":\"#612126\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@red_merlot\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":4},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"silver_rose\",\"source\":\"base/characters/common/hair/textures/hair_profiles/silver_rose.hp\",\"sourceSha256\":\"f1836975ba6788557144e5350b1f117709f3d020687e09fb1ae2754b834f0874\",\"imageSha256\":\"bd2d78fd635a006e9f1bc2e1ab58d7d3f2406d2576dea6ee2aa6b07da65df191\",\"previewColor\":\"#868390\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@silver_rose\",\"sourceGradientStops\":{\"rootToTip\":5,\"strandId\":5},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"teal_ash\",\"source\":\"base/characters/common/hair/textures/hair_profiles/teal_ash.hp\",\"sourceSha256\":\"230f0890420acc01b22906c862dfe664c5538708228139dd4d7ac43e757619d3\",\"imageSha256\":\"878b3ae0f3bb388115795916db69bb990b2a30e6375838a9635e1a64fa6f5abe\",\"previewColor\":\"#56ca9f\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@teal_ash\",\"sourceGradientStops\":{\"rootToTip\":4,\"strandId\":4},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"teal_ombre\",\"source\":\"base/characters/common/hair/textures/hair_profiles/teal_ombre.hp\",\"sourceSha256\":\"3f1f7a644ae4a1ce4c769d5bde779fff386be61c018adef3b1efadbbe9406604\",\"imageSha256\":\"ec55da93572f3ca29979710a2e9daaac10de99cd12362f04135ef2db93564fbd\",\"previewColor\":\"#295645\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@teal_ombre\",\"sourceGradientStops\":{\"rootToTip\":5,\"strandId\":4},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"},{\"id\":\"default\",\"source\":\"engine/materials/defaults/default.hp\",\"sourceSha256\":\"8aba6bc82ba24d0d0e84f36d797c494a1cdc37e8134ec352f095bcb5a8f30e31\",\"imageSha256\":\"6d9edee3d696afaea593aa12dc685326bc15010ed725f502a8cb64f86a5c91c1\",\"previewColor\":\"#241c14\",\"material\":\"characters/wardrobe/materials/hair_profiles/profiles.ymat@default\",\"sourceGradientStops\":{\"rootToTip\":2,\"strandId\":3},\"runtimeSelectable\":false,\"candidate\":true,\"sourceGame\":\"Cyberpunk 2077\"}]"));
    // Generated wardrobe data; do not edit individual SDK fragments.
    // Emitter: tools/dev/generate_wardrobe_catalog.py; data: characters/wardrobe/repository.json.
    WardrobeCatalog["excluded"].push(...JSON.parse("[\"formal_vest\",\"lab_shirt\"]"));
    // Repository metadata is cooked from native source sections; no authored look combinations.
    class CharacterWardrobe {
        #seed; #rig; #items; #bases; #bundles; #upper; #last="";
        constructor({seed=1,rig="female_base",includeCandidates=false}={}) {
            if(!Number.isSafeInteger(seed)||seed<0||seed>0xffffffff||typeof includeCandidates!=="boolean")
                throw new TypeError("Invalid wardrobe options");
            this.#seed=seed>>>0;this.#rig=rig;
            this.#items=WardrobeCatalog.items.filter(x=>x.rig===rig&&(includeCandidates||!x.candidate));
            this.#bases=WardrobeCatalog.bases.filter(x=>x.rig===rig&&(includeCandidates||!x.candidate));
            this.#upper=WardrobeCatalog.upperBundles.filter(x=>x.rig===rig&&(includeCandidates||!x.candidate)&&(!x.candidate||x.collision?.status==="no_strict_crossing_detected"));
            this.#bundles=new Map(WardrobeCatalog.bundles.filter(x=>x.rig===rig).map(x=>[x.components.join("|"),x]));
            if(!this.#bases.length)throw new RangeError("No compatible wardrobe base for "+rig);
            for(const slot of ["Head","UpperBody","LowerBody","Footwear"])
                if(!this.#items.some(x=>x.category===slot))throw new RangeError("Empty wardrobe slot "+slot);
        }
        #random(){
            // Independent random stream from population/locomotion selection.
            this.#seed=(this.#seed+0x6D2B79F5)>>>0;
            let t=this.#seed;t=Math.imul(t^(t>>>15),t|1);
            t^=t+Math.imul(t^(t>>>7),t|61);
            return ((t^(t>>>14))>>>0)/4294967296;
        }
        #pick(items){return items[Math.floor(this.#random()*items.length)];}
        #choose(category){return this.#pick(this.#items.filter(x=>x.category===category));}
        #optional(category,probability,predicate=()=>true){
            const pool=this.#items.filter(x=>x.category===category&&predicate(x));
            return pool.length&&this.#random()<probability?this.#pick(pool):null;
        }
        list(category){
            return Object.freeze(this.#items.filter(x=>category===undefined||x.category===category)
                .map(x=>Object.freeze({id:x.id,category:x.category,model:x.model,rig:x.rig,candidate:x.candidate})));
        }
        generate(){
            let look;
            for(let attempt=0;attempt<8;attempt++){
                const base=this.#pick(this.#bases);
                const selected={};
                for(const slot of ["Head","UpperBody","LowerBody","Footwear"])
                    selected[slot]=this.#choose(slot);
                selected.Hair=base.allowBald?this.#optional("Hair",.85):this.#choose("Hair");
                const upper=this.#upper.find(x=>x.model===selected.UpperBody.model);
                let layers=upper??null;
                if(upper){
                    // Choose a compatible outer independently of the inner.
                    // Original pair is the default; cross-source combinations require opt-in.
                    layers=this.#pick(this.#upper.filter(x=>x.inner===upper.inner));
                }
                selected.Headwear=this.#optional("Headwear",.32,x=>!x.requiresHairFit||x.requiresHairFit===selected.Hair?.hairFit);
                selected.Eyewear=this.#optional("Eyewear",.28);
                selected.Neckwear=this.#optional("Neckwear",.36);
                const accessories=["Headwear","Eyewear","Neckwear"].map(k=>selected[k]?.id).filter(Boolean).sort();
                const slots={};
                for(const slot of ["Head","Hair","UpperBody","LowerBody","Footwear"])if(selected[slot])slots[slot]=selected[slot].model;
                if(layers)slots.UpperBody=layers.model;
                if(accessories.length){
                    const bundle=this.#bundles.get(accessories.join("|"));
                    if(!bundle)throw new Error("Missing cooked accessory combination");
                    slots.Accessories=bundle.model;
                }
                const items=Object.fromEntries(Object.entries(selected).map(([k,v])=>[k,v?.id??null]));
                const layerIds=Object.freeze({inner:layers?.inner??null,outer:layers?.outer??null});
                const id=Object.values(items).map(x=>x??"-").join("|")+(layers?"|"+(layers.outer??"-"):"");
                look=Object.freeze({id,rig:this.#rig,prefab:base.prefab,model:base.model,
                    items:Object.freeze(items),slots:Object.freeze(slots),layers:layerIds,coverage:layers?.coverage?Object.freeze({...layers.coverage,visibleSkin:Object.freeze([...layers.coverage.visibleSkin])}):null,
                    graph:base.graph,actions:base.actions?Object.freeze([...base.actions]):undefined,
                    candidate:!!(base.candidate||layers?.candidate||Object.values(selected).some(x=>x?.candidate===true)),visualVerified:false});
                if(id!==this.#last)break;
            }
            this.#last=look.id;return look;
        }
    }
    // Population service owns only runtime prefab instances it creates.
    // Native C++ retains pose evaluation, collision and skinning authority.
    class CharacterPopulation {
        #seed; #pool; #bag=[]; #last=null; #owned=new Map(); #wardrobe=null;
        static #actions=["relaxed","upstairs","downstairs","upslope","downslope","start","stop","left","right"];
        constructor({seed=1,includeCandidates=false,rig="female_base",randomize=true}={}) {
            if(!Number.isSafeInteger(seed)||seed<0||seed>0xffffffff||typeof includeCandidates!=="boolean"||typeof randomize!=="boolean")
                throw new TypeError("Invalid population options");
            this.#seed=seed>>>0;
            this.#pool=PopulationCatalog.filter(p=>p.rig===rig && (includeCandidates||!p.candidate));
            if(randomize)this.#wardrobe=new CharacterWardrobe({seed,rig,includeCandidates});
            if(!this.#pool.length){
                if(!randomize||!includeCandidates)throw new RangeError("No admitted population presets for "+rig);
                this.#pool=WardrobeCatalog.bases.filter(x=>x.rig===rig&&x.candidate).map(x=>({...x,slots:{}}));
                if(!this.#pool.length)throw new RangeError("No candidate population base for "+rig);
            }
        }
        #random() {
            this.#seed=(Math.imul(1664525,this.#seed)+1013904223)>>>0;
            return this.#seed/4294967296;
        }
        #next() {
            if(!this.#bag.length) {
                this.#bag=this.#pool.slice();
                for(let i=this.#bag.length-1;i>0;--i) {
                    const j=Math.floor(this.#random()*(i+1));
                    [this.#bag[i],this.#bag[j]]=[this.#bag[j],this.#bag[i]];
                }
                const n=this.#bag.length-1;
                if(n>0&&this.#bag[n].id===this.#last)
                    [this.#bag[0],this.#bag[n]]=[this.#bag[n],this.#bag[0]];
            }
            const p=this.#bag.pop();this.#last=p.id;return p;
        }
        get capacity(){return this.#pool.length;}
        nextPreset(){const p=this.#next();return Object.freeze({...p,slots:Object.freeze({...p.slots})});}
        nextLook(){return this.#wardrobe?this.#wardrobe.generate():this.nextPreset();}
        spawn(position,{collision=true}={}) {
            Contracts.vector(position,"Population spawn position");
            if(typeof collision!=="boolean")throw new TypeError("Invalid collision option");
            const look=this.nextLook();
            const p={...look,graph:look.graph??this.#pool[0].graph};
            const inst=Factory.prefab(p.prefab,{position,collision,physics:"authored"});
            try {
                const actor=inst.root;
                if(!actor?.alive||this.#owned.has(actor.id))throw new Error("Invalid population prefab root");
                for(const [slot,model] of Object.entries(p.slots)) {
                    const result=Character.appearance.equip(actor.index,slot,model);
                    if(typeof result!=="string"||!result)throw new Error("Appearance rejected: "+slot);
                }
                if(look.items&&look.items.Hair===null)Character.appearance.unequip(actor.index,"Hair");
                Scene.setAnimationGraph(actor.index,p.graph);
                this.#owned.set(actor.id,{inst,actor,preset:p.id,actions:look.actions??CharacterPopulation.#actions,action:"",speed:0});
                return Object.freeze({actor,preset:p.id,rig:p.rig,look});
            } catch(e) {inst.destroy();throw e;}
        }
        #entry(actor) {
            const e=this.#owned.get(actor?.id);
            if(!e||e.actor!==actor||!actor.alive)throw new Error("Stale or foreign population actor");
            return e;
        }
        setMotion(actor,{speed=0,action=""}={}) {
            Contracts.number(speed,"Population speed",0,4.44);
            if(action!==""&&!CharacterPopulation.#actions.includes(action))
                throw new RangeError("Unknown population action");
            const e=this.#entry(actor);
            if(action&&!e.actions.includes(action))throw new RangeError("Action unavailable for this rig");
            if(speed!==e.speed) {
                Scene.setAnimationGraphParameter(actor.index,"speed",speed);e.speed=speed;
            }
            if(e.action!==action) {
                if(e.action)Scene.setAnimationGraphParameter(actor.index,e.action,0);
                if(action)Scene.setAnimationGraphParameter(actor.index,action,1);
                e.action=action;
            }
        }
        despawn(actor) {
            const e=this.#owned.get(actor?.id);
            if(!e||e.actor!==actor)return false;
            e.inst.destroy();this.#owned.delete(actor.id);return true;
        }
        clear() {for(const e of [...this.#owned.values()])this.despawn(e.actor);}
        get size(){return this.#owned.size;}
    }
    class Camera {
        static available() { return engine.camera.views.available(); }
        static mode() { return engine.camera.views.mode(); }
        static setMode(mode, seconds = 0.45) {
            return engine.camera.views.setMode(mode, seconds);
        }
        static angles() { return engine.camera.views.angles(); }
        static setAngles(yaw, pitch) { return engine.camera.views.setAngles(yaw, pitch); }
        static followDistance() { return engine.camera.views.followDistance(); }
        static setFollowDistance(distance) {
            return engine.camera.views.setFollowDistance(distance);
        }
        static setZoom(amount) { return engine.camera.views.setZoom(amount); }
        static shake(amplitudeMetres, seconds) {
            return engine.camera.effects.shake(amplitudeMetres, seconds);
        }
        static recoil(pitchRadians,yawRadians=0,seconds=.24) {
            return engine.camera.effects.recoil(pitchRadians,yawRadians,seconds);
        }
        static cut() { return engine.camera.shots.cut(); }
        /** Highest priority request wins; ties go to the latest source. */
        static pushShot(source, pose, priority = 0, blendSeconds = 0.35) {
            Contracts.identifier(source, "Camera shot source");
            if (!pose || typeof pose !== "object" || !pose.position)
                throw new TypeError("Camera shot requires a world-space pose");
            const p = pose.position;
            const values = [
                p.x, p.y, p.z, pose.yaw, pose.pitch,
                pose.roll === undefined ? 0 : pose.roll,
                pose.fovY === undefined ? 75 : pose.fovY,
                priority, blendSeconds
            ];
            if (!values.every(Number.isFinite) ||
                !Number.isInteger(priority) || priority < -100 ||
                priority > 100 || blendSeconds < 0 || blendSeconds > 10)
                throw new RangeError("Invalid camera shot transform, priority or blend");
            return engine.camera.shots.pushShot(source, ...values);
        }
        static clearShot(source) {
            Contracts.identifier(source, "Camera shot source");
            return engine.camera.shots.clearShot(source);
        }
        static clearShots() { return engine.camera.shots.clearShots(); }
        static activeShot() { return engine.camera.shots.activeShot(); }
        /** Read a named preset from project VFS gameplay/camera_presets.json. */
        static applyPreset(id) {
            Contracts.identifier(id, "Camera preset identifier");
            return engine.camera.shots.applyPreset(id);
        }
        /** Drive a camera by world-space point-of-interest, without project math. */
        static lookAt(source, position, target, {fovY = 75,
                           priority = 0, blendSeconds = 0.35} = {}) {
            Contracts.vector(position,"Camera position");
            Contracts.vector(target,"Camera target");
            const dx = target.x-position.x, dy = target.y-position.y,
                  dz = target.z-position.z;
            if (Math.hypot(dx,dy,dz) < 1e-6)
                throw new RangeError("Camera look-at target coincides with eye");
            if (!Number.isFinite(fovY) || fovY <= 1 || fovY >= 179)
                throw new RangeError("Camera field of view must be 1..179 degrees");
            return Camera.pushShot(source, {
                position, yaw: Math.atan2(dx,dz),
                pitch: Math.atan2(dy,Math.hypot(dx,dz)), fovY
            }, priority, blendSeconds);
        }
        static #asset(path) {
            return Contracts.vfs(path,"");
        }
        static playTrack(path, loop = false, blendSeconds = 0.5) {
            Camera.#asset(path);
            if (typeof loop !== "boolean" || !Number.isFinite(blendSeconds) ||
                blendSeconds < 0 || blendSeconds > 10)
                throw new RangeError("Invalid camera track options");
            return engine.camera.cinematics.playTrack(path,loop,blendSeconds);
        }
        static playCutscene(path, {loop = false,
                entrySeconds = 0.55,exitSeconds = 0.55} = {}) {
            Camera.#asset(path);
            if (typeof loop !== "boolean" ||
                ![entrySeconds,exitSeconds].every(n =>
                    Number.isFinite(n) && n >= 0 && n <= 10))
                throw new RangeError("Invalid camera cutscene transition");
            return engine.camera.cinematics.playCutscene(path,loop,entrySeconds,exitSeconds);
        }
        static stopCutscene(exitSeconds = 0.55) {
            if (!Number.isFinite(exitSeconds) || exitSeconds < 0 || exitSeconds > 10)
                throw new RangeError("Invalid cutscene exit time");
            return engine.camera.cinematics.stopCutscene(exitSeconds);
        }
        static pauseCutscene(paused = true) {
            if (typeof paused !== "boolean") throw new TypeError("Expected pause boolean");
            return engine.camera.cinematics.pauseCutscene(paused);
        }
        static seekCutscene(seconds) {
            if (!Number.isFinite(seconds) || seconds < 0)
                throw new RangeError("Cutscene seek time must be nonnegative");
            return engine.camera.cinematics.seekCutscene(seconds);
        }
        static cutsceneState() { return engine.camera.cinematics.cutsceneState(); }
        static lensState() { return engine.camera.cinematics.lensState(); }

        static createViewController(options = {}) {
            return new CameraViewController(options);
        }
    }

    // Key enumerations are self-contained classes loaded from scripts/input/.
    // Register once per V8 context before other SDK/gameplay scripts execute.
    class InputTypes {
        #keys = null;
        #gamepadButtons = null;

        registerKeys(KeysType) {
            if (this.#keys !== null)
                throw new Error("Keyboard Keys class was already registered");
            if (typeof KeysType !== "function" || !Object.isFrozen(KeysType))
                throw new TypeError("Keys must be a frozen class");
            this.#keys = KeysType;
        }

        registerGamepadButtons(ButtonsType) {
            if (this.#gamepadButtons !== null)
                throw new Error("GamepadButtons class was already registered");
            if (typeof ButtonsType !== "function" || !Object.isFrozen(ButtonsType))
                throw new TypeError("GamepadButtons must be a frozen class");
            this.#gamepadButtons = ButtonsType;
        }

        get Keys() {
            if (this.#keys === null)
                throw new Error("scripts/input/Keys.js must load before gameplay");
            return this.#keys;
        }

        get GamepadButtons() {
            if (this.#gamepadButtons === null)
                throw new Error("scripts/input/GamepadButtons.js must load before gameplay");
            return this.#gamepadButtons;
        }
    }

    class SceneTypes {
        #entity = null;
        #prefab = null;
        registerPrefab(PrefabType) {
            if (this.#prefab !== null)
                throw new Error("Prefab class was already registered");
            if (typeof PrefabType !== "function")
                throw new TypeError("Prefab must be a class");
            this.#prefab = PrefabType;
        }
        get Prefab() {
            if (!this.#prefab)
                throw new Error("scripts/scene/Prefab.js must load before gameplay");
            return this.#prefab;
        }
        registerEntity(EntityType) {
            if (this.#entity !== null) throw new Error("Entity class was already registered");
            if (typeof EntityType !== "function")
                throw new TypeError("Scene Entity must be a class");
            this.#entity = EntityType;
        }
        get Entity() {
            if (!this.#entity)
                throw new Error("scripts/scene/Entity.js must load before gameplay");
            return this.#entity;
        }
    }

    class Input {
        static get Keys() { return NorthStar.inputTypes.Keys; }
        static get GamepadButtons() { return NorthStar.inputTypes.GamepadButtons; }
        static isDown(key) { return engine.input.keyboard.isDown(key); }
        static mouseDown(button) { return engine.input.pointer.mouseDown(button); }
        static pointerDelta() { return engine.input.pointer.pointerDelta(); }
        static wheelDelta() { return engine.input.pointer.wheelDelta(); }
        static gamepad(index) { return engine.input.gamepads.gamepad(index); }

        // The first connected pad, or null. Call once per frame and reuse.
        static firstGamepad(maxPlayers = 4) {
            if (!Number.isInteger(maxPlayers) || maxPlayers < 1 || maxPlayers > 16)
                throw new RangeError("maxPlayers must be an integer from 1 to 16");
            for (let index = 0; index < maxPlayers; ++index) {
                const pad = engine.input.gamepads.gamepad(index);
                if (pad) return pad;
            }
            return null;
        }

        static hasButton(gamepad, button) {
            return Boolean(gamepad && ((gamepad.buttons & button) !== 0));
        }
        static action(key, button = null, gamepad = null) {
            return Input.isDown(key) ||
                (button !== null && Input.hasButton(gamepad, button));
        }
        static axis(positive, negative, analogue = 0,
                    gamepadPositive = null, gamepadNegative = null, gamepad = null) {
            return Number(Input.isDown(positive)) - Number(Input.isDown(negative)) +
                (Number.isFinite(analogue) ? analogue : 0) +
                Number(gamepadPositive !== null && Input.hasButton(gamepad, gamepadPositive)) -
                Number(gamepadNegative !== null && Input.hasButton(gamepad, gamepadNegative));
        }
        static createAction(key, button = null) {
            return new InputAction(key, button);
        }

        /** Clamp diagonal input to length 1, preserving analogue magnitude. */
        static normalized2D(x, y) {
            if (![x,y].every(Number.isFinite))
                throw new TypeError("Input.normalized2D expects finite x and y");
            const length = Math.hypot(x,y);
            return length > 1 ? {x:x/length,y:y/length} : {x,y};
        }
    }

    class InputAction {
        #key;
        #button;
        #wasDown = false;
        constructor(key, button = null) {
            if (!Number.isInteger(key) || key < 0 || key > 255 ||
                (button !== null && (!Number.isInteger(button) || button < 0)))
                throw new RangeError("Invalid input action key or button");
            this.#key = key;
            this.#button = button;
        }
        held(gamepad = null) { return Input.action(this.#key, this.#button, gamepad); }
        pressed(gamepad = null) {
            const down = this.held(gamepad);
            const result = down && !this.#wasDown;
            this.#wasDown = down;
            return result;
        }
        reset() { this.#wasDown = false; }
    }

    // Per-owner event subscription lifetime, shared by all root scripts.
    // The native engine.on/off dispatcher remains the only event bus.
    class EventScope {
        #subscriptions = new Set();
        #disposed = false;

        on(name, handler) {
            if (this.#disposed)
                throw new Error("Event scope has already been disposed");
            const unsubscribe = Events.on(name, handler);
            let active = true;
            const dispose = () => {
                if (!active) return false;
                active = false;
                this.#subscriptions.delete(dispose);
                return unsubscribe();
            };
            // A native provider can synchronously deliver a buffered event
            // whose callback disposes this scope before on() returns.
            if (this.#disposed) dispose();
            else this.#subscriptions.add(dispose);
            return dispose;
        }

        dispose() {
            if (this.#disposed) return;
            this.#disposed = true;
            const subscriptions = [...this.#subscriptions];
            this.#subscriptions.clear();
            let failed = false, failure;
            for (const unsubscribe of subscriptions) {
                try { unsubscribe(); }
                catch (error) {
                    if (!failed) { failed = true; failure = error; }
                }
            }
            if (failed) throw failure;
        }
    }

    class Events {
        /** Native event availability is owned by the Events adapter. */
        static available() { return typeof engine.on === "function"; }
        static #contracts = new Map();
        static #subscriptions = new Map();
        static #emitted = new Map();
        static #recent = [];
        static #sequence = 0;
        static #validateName(name) {
            if (typeof name !== "string" ||
                !/^[a-zA-Z_][a-zA-Z0-9_.:-]{0,95}$/.test(name))
                throw new TypeError("Invalid event identifier");
        }

        static define(name, validator = null) {
            Events.#validateName(name);
            if (validator !== null && typeof validator !== "function")
                throw new TypeError("Validator must be a function");
            if (Events.#contracts.size >= 256)
                throw new RangeError("Too many event contracts");
            if (Events.#contracts.has(name))
                throw new Error("Event already declared: " + name);
            Events.#contracts.set(name, validator);
        }

        static on(name, handler) {
            Events.#validateName(name);
            if (typeof handler !== "function")
                throw new TypeError("Event listener must be a function");
            let active = true;
            // Even a failing native unsubscribe must not execute a disposed
            // script through a callback retained by the host.
            const listener = function(...args) {
                if (active) return handler.apply(this, args);
            };
            let nativeDispose;
            try { nativeDispose = engine.on(name, listener); }
            catch (error) {
                active = false;
                // Registration can throw after eager delivery of a callback.
                // Preserve that original error while undoing native ownership.
                try {
                    if (typeof engine.off === "function") engine.off(name, listener);
                } catch (_) {}
                throw error;
            }
            let records = Events.#subscriptions.get(name);
            if (!records) {
                records = new Map();
                Events.#subscriptions.set(name, records);
            }
            const dispose = () => {
                if (!active) return false;
                active = false;
                try {
                    if (typeof nativeDispose === "function") nativeDispose();
                    else if (typeof engine.off === "function") engine.off(name, listener);
                } finally {
                    // A failing native disposer must not corrupt JS bookkeeping.
                    records.delete(dispose);
                    if (!records.size) Events.#subscriptions.delete(name);
                }
                return true;
            };
            records.set(dispose, handler);
            return dispose;
        }
        static off(name, handler) {
            Events.#validateName(name);
            const records = Events.#subscriptions.get(name);
            if (!records) return false;
            let removed = false;
            let failed = false, failure;
            for (const [dispose, callback] of [...records]) {
                if (callback !== handler) continue;
                try { removed = dispose() || removed; }
                catch (error) {
                    if (!failed) { failed = true; failure = error; }
                }
            }
            if (failed) throw failure;
            return removed;
        }
        static emit(name, payload = null) {
            Events.#validateName(name);
            const validate = Events.#contracts.get(name);
            if (validate && !validate(payload))
                throw new TypeError("Invalid event payload: " + name);
            const result = engine.emit(name, payload);
            // Only events published through Events.emit are recorded;
            // raw native "start"/"update" signals bypass this lightweight log.
            if (Events.#emitted.size < 256 || Events.#emitted.has(name))
                Events.#emitted.set(name, (Events.#emitted.get(name) || 0) + 1);
            Events.#recent.push(Object.freeze({sequence: ++Events.#sequence, name}));
            if (Events.#recent.length > 64) Events.#recent.shift();
            return result;
        }

        static #pending = [];
        static #dispatchIndex = 0;
        static #flushing = false;

        static enqueue(name, payload = null, priority = 0) {
            Events.#validateName(name);
            if (!Number.isSafeInteger(priority))
                throw new TypeError("Event priority must be a safe integer");
            if (Events.#pending.length - Events.#dispatchIndex >= 256)
                return false;
            Events.#pending.push({name, payload, priority});
            return true;
        }

        static flush(limit = 256) {
            if (!Number.isSafeInteger(limit) || limit < 1 || limit > 256)
                throw new RangeError("Event dispatch limit must be 1..256");
            if (Events.#flushing) return 0;
            const pending = Events.#pending;
            const count = Math.min(limit, pending.length);
            // Stable sort preserves arrival order within each priority.
            pending.sort((a, b) => b.priority - a.priority);
            Events.#flushing = true;
            try {
                while (Events.#dispatchIndex < count) {
                    const event = pending[Events.#dispatchIndex++];
                    Events.emit(event.name, event.payload);
                }
                return count;
            } finally {
                // A throwing listener may already have delivered side effects.
                // Consume that event and retain everything still awaiting dispatch.
                pending.splice(0, Events.#dispatchIndex);
                Events.#dispatchIndex = 0;
                Events.#flushing = false;
            }
        }

        static scope() { return new EventScope(); }

        static stats() {
            const subscriptions = Object.fromEntries(
                [...Events.#subscriptions].map(([name, records]) => [name, records.size]));
            return Object.freeze({
                declared: Events.#contracts.size,
                emitted: Events.#sequence,
                emittedByEvent: Object.freeze(
                    Object.fromEntries(Events.#emitted)),
                subscribers: Object.values(subscriptions).reduce(
                    (sum, count) => sum + count, 0),
                byEvent: Object.freeze(subscriptions)
            });
        }
        static history(limit = 32) {
            if (!Number.isSafeInteger(limit) || limit < 1 || limit > 64)
                throw new RangeError("Event history limit must be 1..64");
            return Object.freeze(Events.#recent.slice(-limit));
        }

        static once(name, handler) {
            if (typeof handler !== "function")
                throw new TypeError("Event listener must be a function");
            // Native providers may synchronously deliver a queued event while
            // registering. Mark it consumed even before on() returns a handle.
            let fired = false;
            let unsubscribe = null;
            const dispose = Events.on(name, value => {
                if (fired) return;
                fired = true;
                unsubscribe?.();
                handler(value);
            });
            unsubscribe = dispose;
            if (fired) dispose();
            return dispose;
        }
    }
    class Character {
        // Public @northstar/engine facade; implementation and slots belong
        // to the native NorthStar character appearance provider.
        static get appearance() { return NorthStar.character.appearance; }
        static createPopulation(options = {}) { return new CharacterPopulation(options); }
        static createWardrobe(options = {}) { return new CharacterWardrobe(options); }
        static createController(options = {}) {
            return NorthStar.character.createController(options);
        }
        static get Controller() { return NorthStar.character.Controller; }

        static on(action, handler) {
            if (typeof action !== "string" ||
                !/^(action|jump|apex|fall|land|obstacle|move\.(start|stop)|state\.changed)$/.test(action))
                throw new TypeError("Unknown character action");
            return Events.on("character." + action, handler);
        }
    }

    // Non-owning authored-entity handle. Keep stable identity, not just
    // an array slot; an index can be reused by a different ECS entity.
    class AuthoredEntityHandle {
        #id;
        #index;
        constructor(record) {
            if (!record || typeof record.id !== "string" ||
                !Number.isSafeInteger(record.index) || record.index < 0)
                throw new TypeError("Invalid authored entity record");
            this.#id = record.id;
            this.#index = record.index;
            Object.freeze(this);
        }
        get id() { return this.#id; }
        get index() { return this.#index; }
        get alive() {
            return Scene.get(this.#index)?.id === this.#id;
        }
        get snapshot() {
            const record = Scene.get(this.#index);
            return record?.id === this.#id ? record : null;
        }
        get position() { return this.snapshot?.position ?? null; }
        getComponent(name) {
            this.#requireAlive();
            return ECS.get(this,name);
        }
        hasComponent(name) {
            return this.alive && ECS.has(this,name);
        }
        setComponent(name,value) {
            this.#requireAlive();
            ECS.set(this,name,value);
            return this;
        }

        #requireAlive() {
            if (!this.alive)
                throw new Error("Authored entity handle is stale: " + this.#id);
        }
        setPosition(value) {
            this.#requireAlive();
            Scene.moveStatic(this.#index,value);
            return this;
        }
        setRotation(value) {
            this.#requireAlive();
            Scene.rotateStatic(this.#index,value);
            return this;
        }
    }

    // Clear, minimal facades over the replaceable host capability namespaces.
    class Scene {
        /** Native scene capability stays behind the Scene adapter. */
        static readPrefab(path) {
            Contracts.vfs(path, ".nprefab", "prefabs/");
            return engine.scene.prefabs.read(path);
        }
        static available() {
            return typeof engine.scene?.entities?.objects === "function";
        }
        // Allocated once per V8 isolate, not on every entity spawn.
        static #spawnOptionNames = new Set([
            "name", "position", "size", "mass", "color", "asset", "layer",
            "parent", "collision", "scale"
        ]);
        // Page size matches the native engine.scene.entities.objects maximum (512).
        static objects(start = 0, count = 256) {
            if (!Number.isSafeInteger(start) || start < 0 ||
                !Number.isSafeInteger(count) || count < 1 || count > 512)
                throw new RangeError("Scene page requires start >= 0 and count 1..512");
            return engine.scene.entities.objects(start, count);
        }

        static objectCount() { return engine.scene.entities.objectCount(); }

        static spawn(options = {}) {
            if (!options || typeof options !== "object" || Array.isArray(options))
                throw new TypeError("Scene.spawn requires an entity descriptor");
            for (const name of Object.keys(options)) {
                if (!Scene.#spawnOptionNames.has(name))
                    throw new RangeError("Unsupported Scene.spawn option: " + name);
            }
            const {name = "Runtime Entity", position, size = 1,
                mass = 0, color = 0x46b9d8, asset = "", layer = "Default",
                parent = null, collision = true,
                scale = {x:1,y:1,z:1}} = options;
            if (typeof name !== "string" || !name ||
                typeof layer !== "string" || !layer ||
                typeof asset !== "string" ||
                !position || ![position.x, position.y, position.z].every(Number.isFinite) ||
                !Number.isFinite(size) || size <= 0 || size > 1000 ||
                !Number.isFinite(mass) || mass < 0 || mass > 1000000 ||
                typeof collision !== "boolean" ||
                !scale || ![scale.x,scale.y,scale.z].every(
                    value=>Number.isFinite(value) && value>0 && value<=100) ||
                !Number.isInteger(color) || color < 0 || color > 0xffffff)
                throw new TypeError("Invalid Scene.spawn entity descriptor");
            let parentId = "0";
            if (parent !== null) {
                if (parent instanceof NorthStar.sceneTypes.Entity) {
                    if (!parent.alive)
                        throw new Error("Cannot parent to a destroyed entity");
                    parentId = parent.id;
                } else if (typeof parent === "string" && /^[0-9]+$/.test(parent)) {
                    parentId = parent;
                } else {
                    throw new TypeError("Scene.spawn parent must be an Entity or stable ID");
                }
            }
            const args = [name, position.x, position.y, position.z, size, mass,
                color, asset, layer, parentId];
            if(scale.x!==1 || scale.y!==1 || scale.z!==1) {
                // Visual mesh scale independent of the physics proxy size.
                args.push(collision,scale.x,scale.y,scale.z);
            } else if(!collision)args.push(false);
            const record = engine.scene.entities.spawn(...args);
            return new NorthStar.sceneTypes.Entity(record);
        }

        static get(index) {
            if (!Number.isSafeInteger(index) || index < 0)
                throw new RangeError("Scene object index must be nonnegative");
            return Scene.objects(index, 1)[0] || null;
        }

        static *iterate(pageSize = 256) {
            if (!Number.isSafeInteger(pageSize) || pageSize < 1 || pageSize > 512)
                throw new RangeError("Scene page size must be 1..512");
            for (let start = 0; ; start += pageSize) {
                const page = Scene.objects(start, pageSize);
                for (const object of page) if (object) yield object;
                if (page.length < pageSize) return;
            }
        }

        static findByName(name) {
            if (typeof name !== "string" || !name)
                throw new TypeError("Scene object name must be a nonempty string");
            for (const object of Scene.iterate()) {
                if (object.name === name) return object;
            }
            return null;
        }

        /** Use for required authored scene dependencies with useful errors. */
        static requireByName(name) {
            const object = Scene.findByName(name);
            if (!object) throw new Error('Scene entity "' + name + '" was not found');
            return object;
        }

        /** Handle to an already-authored entity, without instancing a prefab. */
        static handleByName(name) {
            const record = Scene.findByName(name);
            return record ? new AuthoredEntityHandle(record) : null;
        }
        static handle(index) {
            const record = Scene.get(Contracts.index(index,"Entity index"));
            return record ? new AuthoredEntityHandle(record) : null;
        }

        /** Strong alternative to Scene.get() for required entity indices. */
        static require(index) {
            const object = Scene.get(index);
            if (!object) throw new Error("Scene entity index " + index + " does not exist");
            return object;
        }

        // Ordered by scene index, not proximity. maxResults is an explicit
        // query budget to avoid unbounded allocations on large maps.
        static nearby(center, radius, maxResults = 256) {
            if (!center || ![center.x, center.y, center.z].every(Number.isFinite) ||
                !Number.isFinite(radius) || radius < 0 ||
                !Number.isSafeInteger(maxResults) || maxResults < 1 ||
                maxResults > 16384)
                throw new RangeError("Invalid scene sphere query");
            const result = [];
            const squared = radius * radius;
            for (const object of Scene.iterate()) {
                const p = object.position;
                const dx = p.x - center.x;
                const dy = p.y - center.y;
                const dz = p.z - center.z;
                if (dx * dx + dy * dy + dz * dz <= squared) {
                    result.push(object);
                    if (result.length === maxResults) break;
                }
            }
            return result;
        }

        static findPawn() {
            const index = Player.index;
            return index < 0 ? null : Scene.get(index);
        }
        // Deprecated name retained as a thin alias; no duplicate O(n) scan.
        static findPlayer() { return Scene.findPawn(); }

        static moveRuntime(id, position) {
            if (typeof id !== "string" || !/^[0-9]+$/.test(id))
                throw new TypeError("Runtime scene ID must be stable");
            Contracts.vector(position, "Runtime scene position");
            return engine.scene.transforms.moveRuntime(
                id, position.x, position.y, position.z);
        }

        static rotateRuntime(id, rotation) {
            if (typeof id !== "string" || !/^[0-9]+$/.test(id))
                throw new TypeError("Runtime scene ID must be stable");
            Contracts.vector(rotation, "Runtime scene rotation");
            return engine.scene.transforms.rotateRuntime(
                id, rotation.x, rotation.y, rotation.z);
        }

        static destroyRuntime(id) {
            if (typeof id !== "string" || !/^[0-9]+$/.test(id))
                throw new TypeError("Runtime scene ID must be stable");
            return engine.scene.entities.destroy(id);
        }

        static moveStatic(index, position) {
            if (!position || ![position.x, position.y, position.z].every(Number.isFinite))
                throw new TypeError("Scene position requires finite x/y/z");
            if (Math.max(Math.abs(position.x), Math.abs(position.y),
                         Math.abs(position.z)) > 1e6)
                throw new RangeError("Scene position is outside world bounds");
            return engine.scene.transforms.moveStatic(index,
                position.x, position.y, position.z);
        }

        static rotateStatic(index, rotation) {
            if (!Number.isSafeInteger(index) || index < 0 ||
                !rotation || ![rotation.x, rotation.y, rotation.z].every(Number.isFinite))
                throw new TypeError("Scene rotation requires a valid entity index and finite Euler angles");
            if (Math.max(Math.abs(rotation.x), Math.abs(rotation.y),
                         Math.abs(rotation.z)) > 360000)
                throw new RangeError("Scene rotation exceeds the supported limits");
            return engine.scene.transforms.rotateStatic(index,
                rotation.x, rotation.y, rotation.z);
        }

        static setColor(index, rgb) {
            if (!Number.isInteger(rgb) || rgb < 0 || rgb > 0xffffff)
                throw new RangeError("Scene RGB color must be 0x000000..0xFFFFFF");
            return engine.scene.transforms.setColor(index, rgb);
        }

        /** Render presentation of an existing skinned Entity, not a prefab swap.
         *  The camera rig stays an independent scene object. */
        static setVisualMode(index, mode, settings = {}) {
            if (!Number.isSafeInteger(index) || index < 0 ||
                (mode !== "world" && mode !== "first_person_arms" &&
                 mode !== "first_person_body"))
                throw new TypeError("Invalid scene visual mode");
            if (settings == null || typeof settings !== "object")
                throw new TypeError("Invalid camera presentation settings");
            const forward = settings.forward ?? 0.55;
            const drop = settings.drop ?? 0.98;
            const pitch = settings.armPitch ?? 55;
            // Authored sight-line lateral offset (metres, +right). This is
            // also used by the attached character's two-hand grip solver.
            const right = settings.right ?? 0;
            // Explicitly tag aim-down-sights; no arbitrary drop-height heuristic.
            const ads = settings.ads === true;
            const weaponReload = settings.weaponReload === true;
            if (settings.weaponReload !== undefined && typeof settings.weaponReload !== "boolean")
                throw new TypeError("Weapon reload presentation state must be boolean");
            const recoilBack = settings.recoilBack ?? 0;
            const recoilArm = settings.recoilArm ?? 0;
            if (settings.ads !== undefined && typeof settings.ads !== "boolean")
                throw new TypeError("ADS presentation state must be boolean");
            if (![forward, drop, pitch, right,recoilBack,recoilArm].every(Number.isFinite) ||
                recoilBack < 0 || recoilBack > 0.06 ||
                recoilArm < 0 || recoilArm > 1 ||
                forward < 0 || forward > 3 || drop < 0 || drop > 3 ||
                Math.abs(pitch) > 180 || Math.abs(right) > 1)
                throw new RangeError("Invalid first-person presentation/grip offsets");
            return engine.scene.animation.setVisualMode(index, mode, forward, drop,
                pitch, right, ads, recoilBack, recoilArm, weaponReload);
        }

        // Per-entity native 8-weight YDD/YMT playback. The C++ host owns
        // VFS validation, clip selection and renderer synchronization.
        // Native scene-graph socket attachment; generic for any skinned YDD.
        // The attachment is evaluated with the same joint pose as rendering.
        static attachToBone(childIndex,parentIndex,bone,offset={},rotation={},alignment="socket") {
            if(!Number.isSafeInteger(childIndex) || childIndex<0 ||
               !Number.isSafeInteger(parentIndex) || parentIndex<0 ||
               typeof bone!=="string" || !/^[A-Za-z0-9_]{1,96}$/.test(bone))
                throw new TypeError("Invalid scene bone attachment");
            const pos=[offset.x??0,offset.y??0,offset.z??0];
            const angles=[rotation.x??0,rotation.y??0,rotation.z??0];
            if(![...pos,...angles].every(x=>typeof x==="number" &&
                Number.isFinite(x) && Math.abs(x)<=360))
                throw new RangeError("Invalid bone socket offset/angles");
            if(!["socket","camera_forward"].includes(alignment))
                throw new RangeError("Unknown bone alignment mode");
            return engine.scene.animation.attachBone(childIndex,parentIndex,bone,...pos,...angles,alignment);
        }

        // A weapon-local point transformed by the REAL skinned attachment.
        // A missing skeletal frame returns null rather than a camera guess.
        static attachmentPoint(childIndex, offset) {
            if(!Number.isSafeInteger(childIndex) || childIndex<0 ||
               !offset || ![offset.x,offset.y,offset.z].every(Number.isFinite))
                throw new TypeError("Scene.attachmentPoint needs entity index and local xyz");
            return engine.scene.animation.attachmentPoint(
                childIndex,offset.x,offset.y,offset.z);
        }

        static detachFromBone(childIndex) {
            if(!Number.isSafeInteger(childIndex)||childIndex<0)
                throw new RangeError("Invalid scene bone attachment index");
            return engine.scene.animation.detachBone(childIndex);
        }

        // Opt-in native 2D/1D AnimationGraph. The graph is sampled and
        // blended by the C++ skeletal renderer, never by JavaScript.
        static setAnimationGraph(index, graphReference) {
            if(!Number.isSafeInteger(index)||index<0 ||
               typeof graphReference!=="string" ||
               (graphReference!=="" && (!/^(?:characters\/|animations\/)[a-zA-Z0-9_./-]+\.nagraph\.xml$/.test(graphReference) ||
                  graphReference.includes("..") ||graphReference.includes("//"))))
                throw new TypeError("Expected safe .nagraph.xml graph VFS path");
            return engine.scene.animation.setAnimationGraph(index,graphReference);
        }

        static setAnimationGraphParameter(index, parameter, value) {
            if(!Number.isSafeInteger(index)||index<0 ||
               typeof parameter!=="string" ||
               !/^[a-zA-Z][a-zA-Z0-9_]{0,63}$/.test(parameter) ||
               !Number.isFinite(value) ||Math.abs(value)>1000)
                throw new TypeError("Invalid native AnimationGraph parameter");
            return engine.scene.animation.setAnimationGraphParameter(index,parameter,value);
        }

        static playAnimation(index, clipReference, playbackRate = 1) {
            if (!Number.isFinite(playbackRate) || playbackRate < 0.1 || playbackRate > 4)
                throw new RangeError("Animation playback rate must be 0.1..4");
            if (!Number.isSafeInteger(index) || index < 0 ||
                typeof clipReference !== "string" ||
                !/^[^\\:@]+\.ycd@[^\\/:@]+$/.test(clipReference) ||
                clipReference.includes("..") || clipReference.length > 512)
                throw new TypeError("Expected native YCD dictionary@clip reference");
            return engine.scene.animation.setAnimation(index, clipReference, playbackRate);
        }

        /** Steer the rendered head and neck in world space. Pass null to release. */
        static setLookDirection(index, direction, weight = 1) {
            if (!Number.isSafeInteger(index) || index < 0)
                throw new RangeError("Scene look index must be nonnegative");
            const animation = engine.scene?.animation;
            const available = typeof animation?.setLookDirection === "function";
            if (direction === null) return available && animation.setLookDirection(index);
            Contracts.vector(direction,"Scene look direction");
            Contracts.number(weight,"Scene look weight",0,1);
            const {x,y,z} = direction;
            const length = Math.hypot(x,y,z);
            if (!Number.isFinite(length) || length < 1e-6)
                throw new RangeError("Scene look direction must be nonzero");
            return available && animation.setLookDirection(index,x/length,y/length,z/length,weight);
        }

        static stopAnimation(index) {
            if (!Number.isSafeInteger(index) || index < 0)
                throw new RangeError("Scene animation index must be nonnegative");
            return engine.scene.animation.setAnimation(index, "");
        }
    }
    class Physics {
        // The native response provider exposes a DESTRUCTIVE contact drain.
        // Exactly one owner drains it per game update; consumers receive the
        // same immutable batch instead of competing for native messages.
        static #contactListeners = new Set();
        static #contactUpdate = null;
        static #contactStop = null;
        static #contactSnapshot = Object.freeze([]);
        static #contactEpoch = 0;

        static #dispatchContacts(dt) {
            if (typeof dt !== "number" || !Number.isFinite(dt) || dt < 0)
                return;
            const native = typeof engine.physics?.contacts?.pollContacts === "function" ?
                engine.physics.contacts.pollContacts(256) : [];
            if (!Array.isArray(native))
                throw new TypeError("Native physics contacts must be an array");
            const frozen = Object.freeze(native.map(contact => {
                if (!contact || typeof contact !== "object")
                    throw new TypeError("Malformed physics contact event");
                return Object.freeze({...contact});
            }));
            Physics.#contactSnapshot = frozen;
            Physics.#contactEpoch++;
            for (const listener of [...Physics.#contactListeners]) {
                if (!Physics.#contactListeners.has(listener)) continue;
                try { listener(frozen,dt); }
                catch(error) { Logger.warn("[engine.physics] contact subscriber: " +
                    String(error)); }
            }
        }

        static #detachContactDispatcher() {
            const update = Physics.#contactUpdate, stop = Physics.#contactStop;
            Physics.#contactUpdate = Physics.#contactStop = null;
            if (typeof update === "function") update();
            if (typeof stop === "function") stop();
        }

        static onContacts(listener) {
            if (typeof listener !== "function")
                throw new TypeError("Physics.onContacts requires a listener");
            if (!Events.available())
                throw new Error("Native engine event provider is unavailable");
            Physics.#contactListeners.add(listener);
            if (!Physics.#contactUpdate) {
                Physics.#contactUpdate = Events.on("update",
                    dt => Physics.#dispatchContacts(dt));
                Physics.#contactStop = Events.on("stop", () => Physics.resetContacts());
            }
            let active = true;
            return () => {
                if (!active) return false;
                active = false;
                Physics.#contactListeners.delete(listener);
                if (!Physics.#contactListeners.size)
                    Physics.#detachContactDispatcher();
                return true;
            };
        }

        static resetContacts() {
            Physics.#contactListeners.clear();
            Physics.#contactSnapshot = Object.freeze([]);
            Physics.#detachContactDispatcher();
        }

        static contacts() { return Physics.#contactSnapshot; }
        static get contactEpoch() { return Physics.#contactEpoch; }

        static raycast(from,to,ignoreIndex=-1) {
            Contracts.vector(from,"Raycast origin");
            Contracts.vector(to,"Raycast target");
            if(!Number.isSafeInteger(ignoreIndex)||ignoreIndex< -1)
                throw new RangeError("Invalid ignored scene index");
            Capabilities.require("physics.raycast");
            return engine.physics.queries.raycast(from.x,from.y,from.z,
                to.x,to.y,to.z,ignoreIndex);
        }
        static sweepSphereChannel(from,to,radius,channel,ignoreIndex=-1) {
            Contracts.vector(from,"Sweep origin");
            Contracts.vector(to,"Sweep target");
            Contracts.number(radius,"Sweep radius",Number.MIN_VALUE,100);
            Contracts.identifier(channel,"Collision channel");
            if(!Number.isSafeInteger(ignoreIndex)||ignoreIndex< -1)
                throw new RangeError("Invalid ignored scene index");
            Capabilities.require("physics.sweepSphereChannel");
            return engine.physics.queries.sweepSphereChannel(
                from.x,from.y,from.z,to.x,to.y,to.z,radius,channel,ignoreIndex);
        }

        static sweepSphere(from, to, radius, ignoreIndex = -1) {
            Contracts.vector(from,"Sweep origin");
            Contracts.vector(to,"Sweep destination");
            if (!Number.isFinite(radius) || radius <= 0 || radius > 100 ||
                !Number.isSafeInteger(ignoreIndex) || ignoreIndex < -1)
                throw new RangeError("Invalid radius or ignored scene index");
            return engine.physics.queries.sweepSphere(
                from.x, from.y, from.z, to.x, to.y, to.z,
                radius, ignoreIndex);
        }
        // Native provider contact events; -1 represents the implicit
        // physics ground. Begin/End are delivered at most once per pair.
        static pollContacts(max=256) {
            if(!Number.isSafeInteger(max) || max<1 || max>256)
                throw new RangeError("Physics contact batch must be 1..256");
            if(typeof engine.physics?.contacts?.pollContacts!=="function")
                return [];
            // Compatibility: while a dispatcher is active, this is a
            // non-consuming view. Outside it, keep legacy polling available.
            return Physics.#contactUpdate ?
                Physics.#contactSnapshot.slice(0,max) :
                engine.physics.contacts.pollContacts(max);
        }
        static setBodyMaterial(index,{friction=.30,restitution=.42}={}) {
            if(!Number.isSafeInteger(index)||index<0 ||
               !Number.isFinite(friction)||friction<0||friction>1 ||
               !Number.isFinite(restitution)||restitution<0||restitution>1)
                throw new RangeError("Invalid physics body surface material");
            if(typeof engine.physics?.bodies?.setBodyMaterial!=="function")return false;
            return Boolean(engine.physics.bodies.setBodyMaterial(index,friction,restitution));
        }
        // Ragdoll is opt-in. No implicit get-up while an authored recovery
        // clip is unavailable: the dynamic body must remain authoritative.
        static startRagdoll(entityId) {
            entityId=typeof entityId==="string" && /^\d+$/.test(entityId)? Number(entityId):entityId;
            if(!Number.isSafeInteger(entityId) ||entityId<=0)
                throw new RangeError("Invalid ragdoll entity ID");
            if(typeof engine.physics?.bodies?.startRagdoll!=="function")
                return false;
            return Boolean(engine.physics.bodies.startRagdoll(entityId));
        }
        static getUpRagdoll(entityId) {
            entityId=typeof entityId==="string" && /^\d+$/.test(entityId)? Number(entityId):entityId;
            if(!Number.isSafeInteger(entityId) ||entityId<=0)
                throw new RangeError("Invalid ragdoll entity ID");
            if(typeof engine.physics?.bodies?.getUpRagdoll!=="function")
                return false;
            return Boolean(engine.physics.bodies.getUpRagdoll(entityId));
        }
        static ragdollState(entityId) {
            entityId=typeof entityId==="string" && /^\d+$/.test(entityId)? Number(entityId):entityId;
            if(!Number.isSafeInteger(entityId) ||entityId<=0)
                throw new RangeError("Invalid ragdoll entity ID");
            return typeof engine.physics?.bodies?.ragdollState==="function"?
                engine.physics.bodies.ragdollState(entityId):
                {requested:false,active:false,getupRequested:false};
        }
        static applyImpulse(index, vector) {
            if (!Number.isSafeInteger(index) || index < 0)
                throw new RangeError("Physics index must be nonnegative");
            Contracts.vector(vector,"Impulse");
            return engine.physics.bodies.applyImpulse(index,
                vector.x, vector.y, vector.z);
        }
    }

    // Provider-agnostic FPS ballistics; weapon definitions only supply local
    // muzzle metadata. The renderer owns attachment transforms, while this
    // shared script owns sight-to-muzzle convergence and collision queries.
    // Shared geometric collision queries across all games and native providers.
    class Collision {
        static raycast(from,to,ignoreIndex=-1) {
            return Physics.raycast(from,to,ignoreIndex);
        }
        static sweepSphere(from, to, radius = 0.025, ignoreIndex = -1) {
            return Physics.sweepSphere(from, to, radius, ignoreIndex);
        }
        static lineOfSight(from, to, {radius = 0.01, ignoreIndex = -1} = {}) {
            return Collision.sweepSphere(from, to, radius, ignoreIndex) === null;
        }
        /** Position of the swept center at first contact (not the surface point). */
        static traceSphere(from, to, radius = 0.025, ignoreIndex = -1) {
            const hit = Collision.sweepSphere(from, to, radius, ignoreIndex);
            if (!hit) return null;
            const f = hit.fraction;
            if (typeof f !== "number" || !Number.isFinite(f) || f < 0 || f > 1)
                throw new Error("Physics provider returned invalid hit fraction");
            const point = Object.freeze({
                x: from.x + (to.x - from.x) * f,
                y: from.y + (to.y - from.y) * f,
                z: from.z + (to.z - from.z) * f
            });
            return Object.freeze({hit, point});
        }
    }
    // Engine-side effect providers are optional and replaceable. Weapon muzzle
    // FX are supported by the current native viewport, generic particles aren't.
    class WeaponBallistics {
        // Pure gameplay impact metadata; actor health and damage policy stay
        // in the receiving game/system, not in physics or the renderer.
        static impact({shot,damage=0,minimumDamage=0,
                       damageFalloffStart=null,damageFalloffEnd=null}) {
            const ray=shot?.shotRay,hit=shot?.hit;
            const finite=p=>p && [p.x,p.y,p.z].every(Number.isFinite);
            if(!ray || !hit || !finite(ray.from) || !finite(ray.to) ||
               !Number.isFinite(hit.fraction) ||
               !Number.isFinite(damage) || damage<0 || damage>1000000 ||
               !Number.isFinite(minimumDamage) ||
               minimumDamage<0 || minimumDamage>damage)
                throw new RangeError("Invalid weapon impact parameters");
            const length=Math.hypot(ray.to.x-ray.from.x,
                ray.to.y-ray.from.y,ray.to.z-ray.from.z);
            // End-only falloff starts from the muzzle; missing end means
            // no damage falloff at all, preserving legacy weapons.
            const near=damageFalloffStart??0;
            const far=damageFalloffEnd;
            if(!Number.isFinite(near) || near<0 ||
               (far!==null &&
                (!Number.isFinite(far) || far<=near)))
                throw new RangeError("Invalid weapon falloff interval");
            const distance=length*Math.max(0,Math.min(1,hit.fraction));
            const factor=far!==null?
                Math.max(0,Math.min(1,(distance-near)/(far-near))):0;
            return Object.freeze({
                damage:damage+(minimumDamage-damage)*factor,
                distance,falloff:factor,baseDamage:damage,minimumDamage
            });
        }

        static solve({weaponIndex, muzzleLocal, ejectionLocal=null,
                      barrelAxisLocal={x:0,y:0,z:1},
                      eye=null, aimDirection=null, mode="auto",
                      range, radius, adsRadius=null,
                      aimRadius=0.006, ignoreIndex=-1,
                      spreadDegrees=0,shotSerial=0}) {
            // Explicit mode/aim makes this usable for NPC and free weapons.
            // Player input is consulted only for the convenience "auto" mode.
            // A possessed first-person gun must hit what the camera is
            // pointing at even while firing from the hip. RMB affects the
            // presentation and precision, not which target is selected.
            // Explicit "barrel" remains available for NPCs/turrets.
            const requestedMode=mode;
            // Explicit AI/turret fire is independent of Player and Camera.
            // Query native view/input only for the user-controlled auto mode.
            const firstPerson=mode==="auto" && Camera.mode()==="first_person";
            const adsActive=firstPerson && Input.mouseDown(1);
            if(mode==="auto")mode=firstPerson?"sight":"barrel";
            if(mode!=="sight" && mode!=="barrel")
                throw new RangeError("Ballistics mode must be auto/sight/barrel");
            // Keep the hip-fire projectile radius separate from the precise
            // ADS radius. Explicit sight-mode callers may opt into ADS.
            if(mode==="sight" && adsRadius!==null &&
               (adsActive || requestedMode==="sight"))
                radius=adsRadius;
            const finitePoint=p=>p && [p.x,p.y,p.z].every(Number.isFinite);
            const unit=p=>{
                const length=Math.hypot(p.x,p.y,p.z);
                if(!Number.isFinite(length) || length<1e-6)
                    throw new RangeError("Ballistics direction must be nonzero");
                return {x:p.x/length,y:p.y/length,z:p.z/length};
            };
            if(!Number.isSafeInteger(weaponIndex) || weaponIndex<0 ||
               !finitePoint(muzzleLocal) || !finitePoint(barrelAxisLocal) ||
               (ejectionLocal!==null && !finitePoint(ejectionLocal)) ||
               (eye!==null && !finitePoint(eye)) ||
               (aimDirection!==null && !finitePoint(aimDirection)) ||
               !Number.isFinite(range) ||
               range<=0 || range>100000 || !Number.isFinite(radius) ||
               radius<=0 || radius>5 || !Number.isFinite(aimRadius) ||
               aimRadius<=0 || aimRadius>5 ||
               !Number.isSafeInteger(ignoreIndex) || ignoreIndex< -1 ||
               !Number.isFinite(spreadDegrees) ||
               spreadDegrees<0 || spreadDegrees>20 ||
               !Number.isSafeInteger(shotSerial) ||
               shotSerial<0 || shotSerial>2147483647)
                throw new TypeError("Invalid shared weapon ballistic parameters");
            const muzzle=Scene.attachmentPoint(weaponIndex,muzzleLocal);
            if(!finitePoint(muzzle))return null; // no guessed origin
            const axis=unit(barrelAxisLocal);
            const barrelSample=Scene.attachmentPoint(weaponIndex,{
                x:muzzleLocal.x+axis.x*.10,
                y:muzzleLocal.y+axis.y*.10,
                z:muzzleLocal.z+axis.z*.10
            });
            if(!finitePoint(barrelSample))return null;
            const barrel=unit({
                x:barrelSample.x-muzzle.x,
                y:barrelSample.y-muzzle.y,
                z:barrelSample.z-muzzle.z
            });
            // Ejection port and both local basis directions are sampled from
            // the SAME weapon transform as muzzle. They remain correct when
            // the pistol turns, holsters, goes free or switches to ADS.
            const eject=ejectionLocal===null?null:
                Scene.attachmentPoint(weaponIndex,ejectionLocal);
            if(ejectionLocal!==null && !finitePoint(eject))return null;
            const relative=(p,axis)=>Scene.attachmentPoint(weaponIndex,{
                x:p.x+axis.x*.10,y:p.y+axis.y*.10,z:p.z+axis.z*.10
            });
            const ejectX=eject?relative(ejectionLocal,{x:1,y:0,z:0}):null;
            const ejectY=eject?relative(ejectionLocal,{x:0,y:1,z:0}):null;
            if(eject && (!finitePoint(ejectX)||!finitePoint(ejectY)))
                return null;
            const casing=eject?{
                origin:eject,
                right:unit({x:ejectX.x-eject.x,y:ejectX.y-eject.y,
                            z:ejectX.z-eject.z}),
                up:unit({x:ejectY.x-eject.x,y:ejectY.y-eject.y,
                         z:ejectY.z-eject.z})
            }:null;
            if(mode==="sight") {
                // Require an explicit NPC aim or the native possessed camera.
                if(eye===null)eye=Player.eye();
                if(aimDirection===null) {
                    const {yaw,pitch}=Camera.angles();
                    aimDirection={
                        x:Math.sin(yaw)*Math.cos(pitch),
                        y:Math.sin(pitch),
                        z:Math.cos(yaw)*Math.cos(pitch)
                    };
                }
            } else {
                // A free weapon does not need a player camera; its authoritative
                // scene/physics muzzle transform is already available here.
                if(eye===null)eye=muzzle;
                if(aimDirection===null)aimDirection=barrel;
            }
            if(!finitePoint(eye) || !finitePoint(aimDirection))
                throw new TypeError("Invalid eye or aim direction");
            const aim=unit(aimDirection);
            const sightEnd={
                x:eye.x+aim.x*range,y:eye.y+aim.y*range,
                z:eye.z+aim.z*range};
            const cameraHit=mode==="sight"?Collision.sweepSphere(
                eye,sightEnd,aimRadius,ignoreIndex):null;
            const fraction=cameraHit && Number.isFinite(cameraHit.fraction)?
                Math.max(0,Math.min(1,cameraHit.fraction)):1;
            const aimPoint=mode==="sight"?{
                x:eye.x+aim.x*range*fraction,
                y:eye.y+aim.y*range*fraction,
                z:eye.z+aim.z*range*fraction
            }:{
                x:muzzle.x+barrel.x*range,
                y:muzzle.y+barrel.y*range,
                z:muzzle.z+barrel.z*range
            };
            const toward={
                x:aimPoint.x-muzzle.x,
                y:aimPoint.y-muzzle.y,
                z:aimPoint.z-muzzle.z};
            // A camera obstruction immediately behind the muzzle must not
            // cause a backward muzzle ray or originate through a wall.
            let forward=mode==="barrel"?barrel:
                (Math.hypot(toward.x,toward.y,toward.z)>0.001?
                    unit(toward):aim);
            // Deterministic low-discrepancy cone, starting at the actual
            // muzzle. Camera aim picks the target; it never fakes the origin.
            if(spreadDegrees>0) {
                const up=Math.abs(forward.y)<.95?
                    {x:0,y:1,z:0}:{x:0,y:0,z:1};
                const right=unit({
                    x:up.y*forward.z-up.z*forward.y,
                    y:up.z*forward.x-up.x*forward.z,
                    z:up.x*forward.y-up.y*forward.x
                });
                const vertical={
                    x:forward.y*right.z-forward.z*right.y,
                    y:forward.z*right.x-forward.x*right.z,
                    z:forward.x*right.y-forward.y*right.x
                };
                const index=shotSerial+1;
                const disk=Math.sqrt((index*.7548776662466927)%1);
                const phi=index*2.399963229728653;
                const cone=Math.tan(spreadDegrees*Math.PI/180)*disk;
                forward=unit({
                    x:forward.x+cone*(right.x*Math.cos(phi)+vertical.x*Math.sin(phi)),
                    y:forward.y+cone*(right.y*Math.cos(phi)+vertical.y*Math.sin(phi)),
                    z:forward.z+cone*(right.z*Math.cos(phi)+vertical.z*Math.sin(phi))
                });
            }
            const muzzleDistance=Math.hypot(toward.x,toward.y,toward.z);
            const blocked=mode==="sight" &&
                (muzzleDistance<0.001 ||
                 forward.x*aim.x+forward.y*aim.y+forward.z*aim.z<=0);
            const shotDistance=cameraHit?muzzleDistance:range;
            const end=blocked?muzzle:(cameraHit && spreadDegrees===0?
                aimPoint:{
                x:muzzle.x+forward.x*shotDistance,
                y:muzzle.y+forward.y*shotDistance,
                z:muzzle.z+forward.z*shotDistance});
            const hit=blocked?null:Collision.sweepSphere(
                muzzle,end,radius,ignoreIndex);
            return Object.freeze({
                muzzle, aimPoint, direction:forward, barrelDirection:barrel,
                hit, blocked, mode, casing,spreadDegrees,shotSerial,
                effects:{
                    flash:{origin:muzzle,direction:barrel},
                    smoke:{origin:muzzle,direction:barrel},
                    casing
                },
                cameraRay:{from:eye,to:sightEnd},
                shotRay:{from:muzzle,to:end}
            });
        }
    }

    // Universal weapon-shot service. Each gun supplies a ballistic solution;
    // the engine owns short-lived muzzle VFX and persistent physical brass.
    // No game or weapon prefab contains duplicate ejection logic.
    class Particles {
        static available(effect = "weapon.muzzle") {
            if(effect==="weapon.muzzle")
                return Capabilities.has("particles.muzzle");
            if(effect==="weapon.impact")
                return Capabilities.has("particles.impact");
            if(effect==="weapon.tracer")
                return Capabilities.has("particles.tracer");
            return Capabilities.has("particles.emit");
        }
        static emit(effect, {position,direction={x:0,y:1,z:0},normal=null,end=null,surface="unknown",scale=1} = {}) {
            if (typeof effect !== "string" ||
                !/^[a-zA-Z0-9_.:-]{1,96}$/.test(effect))
                throw new TypeError("Particle effect identifier is invalid");
            Contracts.vector(position,"Particle position");
            Contracts.vector(direction,"Particle direction");
            Contracts.number(scale,"Particle scale",Number.MIN_VALUE,100);
            const len = Math.hypot(direction.x,direction.y,direction.z);
            if (len < 1e-6) throw new RangeError("Particle direction must be nonzero");
            const dir = {x:direction.x/len,y:direction.y/len,z:direction.z/len};
            if(effect==="weapon.impact") {
                Contracts.vector(normal,"Collision surface normal");
                if(typeof surface!=="string" ||
                   !["unknown","metal","concrete","wood","soil","glass",
                     "organic"].includes(surface))
                    throw new RangeError("Invalid collision surface identifier");
                if(scale!==1)throw new RangeError(
                    "Native impact intensity is determined by the emitter");
                if(!Particles.available(effect))return false;
                return Boolean(engine.weaponfx.effects.emitImpact(
                    position.x,position.y,position.z,
                    normal.x,normal.y,normal.z,dir.x,dir.y,dir.z,
                    surface));
            }
            if(effect==="weapon.tracer") {
                Contracts.vector(end,"Ballistic endpoint");
                if(scale!==1)throw new RangeError("Tracer scale is fixed");
                if(!Particles.available(effect))return false;
                return Boolean(engine.weaponfx.effects.emitTracer(
                    position.x,position.y,position.z,end.x,end.y,end.z));
            }
            if (effect === "weapon.muzzle") {
                if (scale !== 1)
                    throw new RangeError("Native muzzle effect has no scale support");
                if (!Particles.available(effect))
                    throw new Error("Native muzzle effect provider unavailable");
                return Boolean(engine.weaponfx.effects.emitShot(position.x,position.y,position.z,
                    dir.x,dir.y,dir.z));
            }
            if (!Particles.available(effect))
                throw new Error("Generic particle provider unavailable: "+effect);
            // Optional provider ABI: emit({effect,position,direction,scale}).
            return Boolean(engine.particles.emit({effect,position,direction:dir,scale}));
        }
        static tryEmit(effect, options = {}) {
            if (!Particles.available(effect)) return false;
            return Particles.emit(effect, options);
        }
    }
    // Engine.VFX: one replaceable, typed facade for independent visual domains.
    // The native provider owns particle and decal state. These methods never
    // perform physics queries, deal damage or silently create scene entities.
    class VFXExplosions {
        static emit({position,radius=1,intensity=1}={}) {
            Contracts.vector(position,"Explosion position");
            Contracts.number(radius,"Explosion radius",.1,30);
            Contracts.number(intensity,"Explosion intensity",.05,5);
            if(typeof engine.vfx?.explosions?.emit!=="function")
                throw new EngineCapabilityError("vfx.explosions");
            return Boolean(engine.vfx.explosions.emit(
                position.x,position.y,position.z,radius,intensity));
        }
    }
    class VFXFire {
        static start({position,radius=.25,lifetime=30}={}) {
            Contracts.vector(position,"Fire position");
            Contracts.number(radius,"Fire radius",.05,12);
            Contracts.number(lifetime,"Fire lifetime",.05,3600);
            if(typeof engine.vfx?.fire?.start!=="function")
                throw new EngineCapabilityError("vfx.fire");
            const handle=engine.vfx.fire.start(
                position.x,position.y,position.z,radius,lifetime);
            if(!Number.isSafeInteger(handle)||handle<1)
                throw new Error("Native VFX fire did not return a valid handle");
            return handle;
        }
        static stop(handle) {
            if(!Number.isSafeInteger(handle)||handle<1)
                throw new RangeError("Fire handle must be a positive integer");
            if(typeof engine.vfx?.fire?.stop!=="function")
                throw new EngineCapabilityError("vfx.fire");
            return Boolean(engine.vfx.fire.stop(handle));
        }
    }
    class VFXWeather {
        static configure({type="clear",intensity=0}={}) {
            if(!["clear","rain","snow"].includes(type))
                throw new RangeError("Unknown VFX weather precipitation");
            Contracts.number(intensity,"Precipitation intensity",0,1);
            if(typeof engine.vfx?.weather?.configure!=="function")
                throw new EngineCapabilityError("vfx.weather");
            return Boolean(engine.vfx.weather.configure(type,intensity));
        }
        static state() {
            if(typeof engine.vfx?.weather?.state!=="function")
                return Object.freeze({type:"clear",intensity:0});
            const state=engine.vfx.weather.state();
            if(!state || typeof state!=="object" ||
               !["clear","rain","snow"].includes(state.type) ||
               !Number.isFinite(state.intensity))
                throw new TypeError("Malformed native VFX weather state");
            return Object.freeze({...state});
        }
    }
    class VFXDecals {
        static add({position,normal,width=.09,height=.09,
                    lifetime=180,materialId=0}={}) {
            Contracts.vector(position,"Decal contact position");
            Contracts.vector(normal,"Decal surface normal");
            Contracts.number(width,"Decal width",.01,3);
            Contracts.number(height,"Decal height",.01,3);
            Contracts.number(lifetime,"Decal lifetime",.05,86400);
            if(!Number.isSafeInteger(materialId)||materialId<0||materialId>8)
                throw new RangeError("Physical surface category must be 0..8");
            if(typeof engine.vfx?.decals?.add!=="function")
                throw new EngineCapabilityError("vfx.decals");
            const handle=engine.vfx.decals.add(
                position.x,position.y,position.z,
                normal.x,normal.y,normal.z,
                width,height,lifetime,materialId);
            if(!Number.isSafeInteger(handle)||handle<1)
                throw new Error("Native VFX decal did not return a valid handle");
            return handle;
        }
        static remove(handle) {
            if(!Number.isSafeInteger(handle)||handle<1)
                throw new RangeError("Decal handle must be a positive integer");
            if(typeof engine.vfx?.decals?.remove!=="function")
                throw new EngineCapabilityError("vfx.decals");
            return Boolean(engine.vfx.decals.remove(handle));
        }
    }
    class VFXParticles {
        static stats() {
            if(typeof engine.vfx?.particles?.stats!=="function")
                return Object.freeze({backend:"unavailable",particles:0,decals:0});
            const stats=engine.vfx.particles.stats();
            if(!stats || !Number.isSafeInteger(stats.particles) ||
               !Number.isSafeInteger(stats.decals) ||
               typeof stats.backend!=="string")
                throw new TypeError("Malformed native particle telemetry");
            return Object.freeze({...stats});
        }
    }
    class VFX {
        static get explosions(){return VFXExplosions;}
        static get fire(){return VFXFire;}
        static get weather(){return VFXWeather;}
        static get decals(){return VFXDecals;}
        static get particles(){return VFXParticles;}
    }
    // Pure deterministic viewmodel recoil. Sampling is frame-rate independent:
    // the shot impulse is authored once; no random camera noise and no
    // modification of the physical muzzle or the authoritative aim ray.
    class WeaponRecoilMotion {
        #time=1;
        #back=0;
        #arm=0;
        #snap=.042;
        #accent=.038;
        #recovery=.135;
        #aftershock=.20;

        trigger({weaponBackMeters=0,armImpulse=0,
                 snapSeconds=.045,accentSeconds=.035,
                 settleSeconds=.14,aftershock=.18}={}) {
            const values=[weaponBackMeters,armImpulse,snapSeconds,
                          accentSeconds,settleSeconds,aftershock];
            if(!values.every(Number.isFinite) ||
               weaponBackMeters<0 || weaponBackMeters>.06 ||
               armImpulse<0 || armImpulse>1 ||
               snapSeconds<.015 || snapSeconds>.2 ||
               accentSeconds<.01 || accentSeconds>.2 ||
               settleSeconds<.06 || settleSeconds>.8 ||
               aftershock<0 || aftershock>1)
                throw new RangeError("Invalid authored recoil motion");
            // Closely spaced shots compound but cannot push the gun through
            // the camera or accumulate unlimited elbow bending.
            const existing=this.sample();
            this.#back=Math.min(.048,weaponBackMeters+existing.backMeters*.35);
            this.#arm=Math.min(1,armImpulse+existing.armImpulse*.30);
            this.#snap=snapSeconds;
            this.#accent=accentSeconds;
            this.#recovery=settleSeconds;
            this.#aftershock=aftershock;
            this.#time=0;
        }

        advance(dt) {
            if(!Number.isFinite(dt) || dt<0 || dt>.5)
                throw new RangeError("Invalid weapon recoil frame time");
            this.#time=Math.min(this.#time+dt,
                this.#snap+this.#accent+this.#recovery+.3);
            return this.sample();
        }

        sample() {
            const t=this.#time;
            const snap=this.#snap,accent=this.#accent;
            const finish=snap+accent+this.#recovery;
            if(t>=finish)return {backMeters:0,armImpulse:0,active:false};
            let shape;
            if(t<snap) {
                const u=t/snap;
                shape=1-(1-u)*(1-u)*(1-u);
            } else if(t<snap+accent) {
                const u=(t-snap)/accent;
                shape=1-.16*u;
            } else {
                const u=(t-snap-accent)/this.#recovery;
                // A critically settled recoil with one small, authored
                // aftershock, not continuous random jitter.
                const spring=Math.pow(1-u,2)*(1+.18*Math.sin(2*Math.PI*u));
                shape=.84*Math.max(0,spring);
            }
            const armShape=shape*(1+this.#aftershock*.10*
                Math.sin(Math.min(1,t/finish)*Math.PI*3));
            return {
                backMeters:this.#back*shape,
                armImpulse:Math.min(1,Math.max(0,this.#arm*armShape)),
                active:true
            };
        }

        reset() {this.#time=1;this.#back=0;this.#arm=0;}
    }
    class WeaponEffects {
        static #shots=0;
        // Jolt PhysicsSurface ABI 1: IDs are physical contact categories,
        // not material filename guesses. Unknown is explicit and harmless.
        static surfaceFromHit(hit) {
            if(hit && typeof hit.surface==="string" &&
               ["unknown","metal","concrete","wood","soil",
                "glass","organic"].includes(hit.surface))
                return hit.surface;
            const categories=["unknown","soil","soil","metal","soil",
                              "soil","concrete",null,"wood"];
            const id=hit?.materialId;
            return Number.isSafeInteger(id) && id>=0 && id<categories.length?
                categories[id]:"unknown";
        }
        // Automatic, rig-independent ejection port for every firearm.
        // Author-supplied ejectionLocal always takes precedence.
        static resolveEjectionLocal(profile) {
            if(!profile || typeof profile!=="object")
                throw new TypeError("Invalid weapon ejection profile");
            if(profile.emitCasing===false)return null;
            const point=p=>p && [p.x,p.y,p.z].every(Number.isFinite);
            if(profile.ejectionLocal!==undefined && profile.ejectionLocal!==null) {
                if(!point(profile.ejectionLocal))
                    throw new TypeError("Invalid authored casing port");
                return profile.ejectionLocal;
            }
            const muzzle=profile.muzzleLocal;
            const barrel=profile.barrelAxisLocal??{x:0,y:0,z:1};
            if(!point(muzzle)||!point(barrel))
                throw new TypeError("Automatic casing ejection requires a muzzle");
            const magnitude=Math.hypot(barrel.x,barrel.y,barrel.z);
            if(magnitude<1e-6)throw new RangeError("Invalid barrel axis");
            const forward={x:barrel.x/magnitude,y:barrel.y/magnitude,
                z:barrel.z/magnitude};
            const side={x:forward.z,y:0,z:-forward.x};
            const n=Math.hypot(side.x,side.z);
            const right=n>.05?{x:side.x/n,y:0,z:side.z/n}:
                {x:1,y:0,z:0};
            return Object.freeze({
                x:muzzle.x-forward.x*.115+right.x*.025,
                y:muzzle.y-forward.y*.115+.015,
                z:muzzle.z-forward.z*.115+right.z*.025
            });
        }
        static #recoilMotion=new WeaponRecoilMotion();
        static advanceMotion(dt) {return WeaponEffects.#recoilMotion.advance(dt);}
        static viewMotion() {return WeaponEffects.#recoilMotion.sample();}
        static resetMotion() {WeaponEffects.#recoilMotion.reset();}
        static #casingFailures=0;
        static #casingsSpawned=0;
        // Registry only observes Jolt contact events; the actual shell remains
        // a persistent dynamic Scene entity, never a visual-only particle.
        static #shellContacts=new Map();
        static #contactClock=0;
        static #contactSounds=0;
        static #rollSounds=0;
        static #contactSubscription=null;
        static #contactStop=null;
        static #ensureContacts() {
            if (WeaponEffects.#contactSubscription || !Events.available())
                return;
            WeaponEffects.#contactSubscription=Physics.onContacts((events,dt)=>
                WeaponEffects.#processContacts(events,dt));
            WeaponEffects.#contactStop=Events.on("stop",()=>{
                WeaponEffects.#shellContacts.clear();
                WeaponEffects.#contactSubscription=null;
                WeaponEffects.#contactStop?.();
                WeaponEffects.#contactStop=null;
            });
        }
        static #playShell(shell,index,clip,variation,gain) {
            // Each impact is emitted at the *actual* Jolt casing position.
            // In an audio ABI-1 environment the 2D NAC fallback still works.
            if(Scene.available() &&
               typeof Audio.playNacAt==="function") {
                const position=Scene.get(index)?.position;
                if(position)
                    return Audio.playNacAt(shell.audio,clip,
                        position,variation,gain);
            }
            return Audio.playNac(shell.audio,clip,variation,gain);
        }

        static #processContacts(events,dt) {
            if(!Number.isFinite(dt)||dt<=0||dt>.5)return;
            WeaponEffects.#contactClock+=dt;
            for(const event of events) {
                if(event.phase!==0 || event.response!==2)continue;
                const index=WeaponEffects.#shellContacts.has(event.first)?
                    event.first:event.second;
                const shell=WeaponEffects.#shellContacts.get(index);
                if(!shell)continue;
                const time=WeaponEffects.#contactClock;
                if(time-shell.lastContact<.075)continue;
                shell.lastContact=time;
                ++shell.contacts;
                // The contact stream identifies real rigid-body collisions,
                // including the native ground (-1). An initial impact rings
                // strongly; subsequent bounces use lighter NAC variations.
                const category=shell.contacts===1?"shell_contact_hard":
                    shell.contacts===2?"shell_contact_medium":
                    shell.contacts===3?"shell_contact_small":
                    "shell_contact_soft";
                const gain=shell.contacts===1?.48:
                    shell.contacts===2?.34:shell.contacts===3?.24:.14;
                try {
                    WeaponEffects.#playShell(shell,index,category,
                        (shell.serial+shell.contacts)%7,gain);
                    ++WeaponEffects.#contactSounds;
                } catch(error) {
                    if(shell.contacts===1)
                        Logger.warn("[engine.weaponfx] shell impact NAC: "+String(error));
                }
                // Rolling is a separate sound layer; only after multiple
                // actual ground/bodies contacts, not at spawn.
                if(!shell.rolled && shell.contacts>=3) {
                    shell.rolled=true;
                    try {
                        WeaponEffects.#playShell(shell,index,"shell_roll",
                            shell.serial%3,.14);
                        ++WeaponEffects.#rollSounds;
                    } catch(error) {
                        Logger.warn("[engine.weaponfx] shell roll NAC: "+String(error));
                    }
                }
            }
        }

        /** Compatibility for tools without the engine event bus.
         *  Runtime contacts are consumed only by Physics.onContacts. */
        static update(dt) {
            if (WeaponEffects.#contactSubscription) return;
            if (Events.available()) return;
            WeaponEffects.#processContacts(Physics.pollContacts(256),dt);
        }

        /** Independent recoil: even missing muzzle geometry or VFX must not suppress it. */
        static kick({amplitude = 0.010, duration = 0.10,
                     pitchRadians = 0.045, yawRadians = 0,
                     recoverySeconds = 0.25,
                     weaponBackMeters=0,armImpulse=0,
                     snapSeconds=.045,accentSeconds=.035,
                     settleSeconds=.14,aftershock=.18} = {}) {
            const values = [amplitude,duration,pitchRadians,yawRadians,recoverySeconds];
            if (!values.every(Number.isFinite) || amplitude < 0 || amplitude > 0.2 ||
                duration <= 0 || duration > 2 || Math.abs(pitchRadians) > 0.4 ||
                Math.abs(yawRadians) > 0.4 ||
                recoverySeconds <= 0 || recoverySeconds > 4)
                throw new RangeError("Invalid weapon recoil parameters");
            // Viewmodel impulse uses a spring envelope, distinct from the
            // low-amplitude camera kick. This happens *after* ballistics.
            WeaponEffects.#recoilMotion.trigger({
                weaponBackMeters,armImpulse,snapSeconds,
                accentSeconds,settleSeconds,aftershock
            });
            let shake = false, rotation = false;
            try {
                Camera.shake(amplitude * 0.12, duration);
                shake = true;
            } catch(error) {
                Logger.warn("[engine.weaponfx] camera shake: " + String(error));
            }
            try {
                Camera.recoil(pitchRadians,yawRadians,recoverySeconds);
                rotation = true;
            } catch(error) {
                Logger.warn("[engine.weaponfx] camera recoil: " + String(error));
            }
            return Object.freeze({shake,rotation});
        }

        static fire({shot, casingType="pistol", casingPrefab=null,
                      shellImpulse=1, emitCasing=true,emitMuzzleFlash=true,
                      casingAudio=null,
                      casingMaterial={friction:.30,restitution:.42},
                      recoil=null}={}) {
            const point=p=>p && [p.x,p.y,p.z].every(Number.isFinite);
            if(!shot || !point(shot.muzzle) ||
               !point(shot.barrelDirection) ||
               !Number.isFinite(shellImpulse) ||
               shellImpulse<0 || shellImpulse>10 ||
               (casingType!=="pistol"&&casingType!=="rifle") ||
               (typeof emitCasing!=="boolean" ||
                typeof emitMuzzleFlash!=="boolean"))
                throw new TypeError("Invalid weapon effects descriptor");
            const normal=v=>{
                const length=Math.hypot(v.x,v.y,v.z);
                if(length<1e-6)throw new RangeError("Invalid shot vector");
                return {x:v.x/length,y:v.y/length,z:v.z/length};
            };
            if(emitCasing && !shot.casing)
                throw new Error("Every firearm must provide a valid ejectionLocal socket");
            if(recoil!==null) {
                const {amplitude=.020,duration=.13}=recoil;
                if(!Number.isFinite(amplitude)||amplitude<0||amplitude>.2||
                   !Number.isFinite(duration)||duration<=0||duration>2)
                    throw new RangeError("Invalid camera recoil");
            }
            const barrel=normal(shot.barrelDirection);
            // Real native Viewport muzzle effect, independent of the Jolt
            // scene. Missing optional VFX provider must not suppress brass.
            // Failure of one optional visual provider must not suppress
            // camera recoil or the *physical* brass ejection.
            let particles=false;
            try {
                if(emitMuzzleFlash)
                    particles=Particles.tryEmit("weapon.muzzle", {
                        position:shot.muzzle, direction:barrel
                    });
            } catch(error) {
                Logger.warn("[engine.weaponfx] muzzle VFX: "+String(error));
            }
            // All visuals consume the original, authoritative ballistic hit.
            if(!shot.blocked && shot.shotRay &&
               point(shot.shotRay.from) && point(shot.shotRay.to)) {
                const {from,to}=shot.shotRay;
                const h=shot.hit;
                const fraction=h && Number.isFinite(h.fraction)?
                    Math.max(0,Math.min(1,h.fraction)):1;
                const resolvedEnd=h?{
                    x:from.x+(to.x-from.x)*fraction,
                    y:from.y+(to.y-from.y)*fraction,
                    z:from.z+(to.z-from.z)*fraction
                }:to;
                try {
                    Particles.tryEmit("weapon.tracer",{
                        position:from,end:resolvedEnd,direction:barrel
                    });
                    if(h) {
                        const incoming=shot.direction;
                        const hitNormal=point(h.normal) &&
                            Math.hypot(h.normal.x,h.normal.y,h.normal.z)>0.5?
                            h.normal:{
                                x:-incoming.x,y:-incoming.y,z:-incoming.z
                            };
                        const surface=WeaponEffects.surfaceFromHit(h);
                        // Water is an explicit category; until a real
                        // splash emitter is available, do not paint a
                        // dusty bullet hole onto a liquid surface.
                        if(surface!==null)
                            Particles.tryEmit("weapon.impact",{
                                position:resolvedEnd,normal:hitNormal,
                                direction:incoming,surface
                            });
                    }
                } catch(error) {
                    Logger.warn("[engine.weaponfx] ballistic visual: "+
                        String(error));
                }
            }
            // Recoil is independent from smoke, mesh/material loading and
            // cartridge spawning. Never leave it behind a throwing branch.
            if (recoil !== null) WeaponEffects.kick(recoil);
            let casing=null;
            const socket=shot.casing;
            if(emitCasing && socket!==null && socket!==undefined) {
                if(!point(socket.origin) || !point(socket.right) ||
                   !point(socket.up))
                    throw new TypeError("Invalid ejection socket world frame");
                const right=normal(socket.right),up=normal(socket.up);
                // The physically observed ejection port is the source of
                // truth. The gun profile selects pistol/rifle prefab type.
                const prefab=casingPrefab ?? (
                    casingType==="rifle" ?
                        "prefabs/weapon/rifle_shell.nprefab":
                        "prefabs/weapon/pistol_shell.nprefab");
                if(typeof prefab!=="string" ||
                   !/^prefabs\/weapon\/[A-Za-z0-9_-]+\.nprefab$/.test(prefab))
                    throw new TypeError("Unsafe casing prefab reference");
                const variation=(++WeaponEffects.#shots%7-3)*.075;
                const factor=shellImpulse*(1+variation);
                const origin=socket.origin;
                try {
                    const instance=Factory.prefab(prefab,{position:origin});
                    const index=instance?.root?.index;
                    if(!Number.isSafeInteger(index)||index<0)
                        throw new Error("Casing prefab returned no dynamic scene body");
                    const vector={
                        x:(right.x*.018+up.x*.012-barrel.x*.003)*factor,
                        y:(right.y*.018+up.y*.012-barrel.y*.003)*factor,
                        z:(right.z*.018+up.z*.012-barrel.z*.003)*factor
                    };
                    // Contact-material/audio providers are optional: neither
                    // may interrupt the physical eject impulse.
                    try {
                        const configured=Physics.setBodyMaterial(index,casingMaterial);
                        if(!configured && WeaponEffects.#shots===1)
                            Logger.warn("[engine.weaponfx] Casing uses default body material");
                    } catch(error) {
                        if(WeaponEffects.#shots===1)
                            Logger.warn("[engine.weaponfx] Casing material fallback: "+
                                String(error));
                    }
                    Physics.applyImpulse(index,vector);
                    casing=instance;
                    ++WeaponEffects.#casingsSpawned;
                    if(casingAudio) {
                        try {
                            if(WeaponEffects.#shellContacts.size>=2048) {
                                const oldest=WeaponEffects.#shellContacts.keys().next().value;
                                WeaponEffects.#shellContacts.delete(oldest);
                            }
                            WeaponEffects.#shellContacts.set(index,{
                                audio:casingAudio,serial:WeaponEffects.#shots,
                                contacts:0,lastContact:-1,rolled:false
                            });
                            WeaponEffects.#ensureContacts();
                        } catch(error) {
                            if(WeaponEffects.#shots===1)
                                Logger.warn("[engine.weaponfx] Casing audio fallback: "+
                                    String(error));
                        }
                    }
                } catch(error) {
                    ++WeaponEffects.#casingFailures;
                    // Failure remains observable, but a missing optional
                    // casing must not abort input, the firing animation, or
                    // the recoil and muzzle flash on subsequent frames.
                    Logger.warn("[engine.weaponfx] physical casing: "+String(error));
                }
            } else ++WeaponEffects.#shots;
            return Object.freeze({particles,casing,
                serial:WeaponEffects.#shots,
                casingFailed:emitCasing && casing===null});
        }

        static stats() {
            return Object.freeze({shots:WeaponEffects.#shots,
                casingsSpawned:WeaponEffects.#casingsSpawned,
                casingFailures:WeaponEffects.#casingFailures,
                trackedShells:WeaponEffects.#shellContacts.size,
                contactSounds:WeaponEffects.#contactSounds,
                rollSounds:WeaponEffects.#rollSounds});
        }
    }
    class Session {
        static pause(paused) { return engine.session.lifecycle.pause(paused); }
        static scene() { return engine.session.scenes.scene(); }
        static loadScene(path) { return engine.session.scenes.loadScene(path); }
        static quit() { return engine.session.lifecycle.quit(); }
        static restart() { return engine.session.lifecycle.restart(); }
    }

    // Game-agnostic UI renderer. Project scripts own every semantic layer:
    // quests, health, inventory, notifications, and screen advertising.
    // Only engine.ui.documents.apply(document) crosses into native C++.
    // Native GPU UI shader material parameter binding, factored out of UI.
    // It is not a second UI document or renderer implementation.
    class UIShaderMaterials {
        static bind(root,panelId,definitions) {
            if(!root || typeof root.onChange!=="function" ||
               typeof root.set!=="function" || !root.has(panelId))
                throw new TypeError("Shader materials need a valid UI root panel");
            if(!Array.isArray(definitions) || definitions.length>12)
                throw new RangeError("GPU UI materials accept at most 12 selectors");
            const effects=Object.freeze({none:0,glow:1,scan:2,phosphor:3});
            const defs=new Map(),bounds=new Map();
            const number=(v,name)=> {
                if(typeof v!=="number" || !Number.isFinite(v)||v<0||v>1)
                    throw new RangeError("Invalid UI material "+name);
                return v;
            };
            const parseColor=value=>{
                if(typeof value!=="string" || !/^#[0-9a-fA-F]{6}$/.test(value))
                    throw new TypeError("UI material tint requires #RRGGBB");
                return [1,3,5].map(i=>parseInt(value.slice(i,i+2),16)/255);
            };
            const normalize=(id,options)=>{
                if(typeof id!=="string" || !/^[A-Za-z][A-Za-z0-9_-]{0,39}$/.test(id))
                    throw new TypeError("Invalid UI material selector name");
                if(!options || typeof options!=="object" || Array.isArray(options))
                    throw new TypeError("Invalid UI material parameters");
                const effect=options.effect??"glow";
                if(!Object.hasOwn(effects,effect))
                    throw new TypeError("Unknown GPU UI material effect");
                return {
                    effect:effects[effect],
                    strength:number(options.strength??0.75,"strength"),
                    radius:number(options.radius??0.3,"radius"),
                    tint:parseColor(options.tint??"#72d9ff"),
                    opacity:number(options.opacity??1,"opacity")
                };
            };
            for(const def of definitions) {
                if(!def || defs.has(def.id))
                    throw new TypeError("GPU UI material selectors must be unique");
                defs.set(def.id,normalize(def.id,def));
            }
            let disposed=false,lastPayload="";
            const publish=()=>{
                if(disposed)return;
                const items=[];
                for(const [id,def] of defs){
                    const rect=bounds.get(id);
                    if(!rect)continue;
                    items.push({id,rect,effect:def.effect,
                        strength:def.strength,radius:def.radius,
                        tint:[...def.tint,def.opacity]});
                }
                const json=JSON.stringify({version:1,regions:items});
                if(json.length>2048)
                    throw new RangeError("GPU material property exceeds 2048 bytes");
                if(json===lastPayload)return;
                // Preserve the previous signature if native publication fails.
                root.set(panelId,{ui_shader_materials:json});
                lastPayload=json;
            };
            const listener=event=>{
                let message;
                try {message=JSON.parse(String(event?.value??""));} catch {return;}
                if(message?.ns_material_layout!==1 || !Array.isArray(message.regions))
                    return;
                const next=new Map();
                for(const record of message.regions.slice(0,12)){
                    if(!Array.isArray(record)||record.length!==5 ||
                       !defs.has(record[0]))continue;
                    const rect=record.slice(1);
                    if(!rect.every(v=>typeof v==="number"&&Number.isFinite(v)&&
                                   v>=0&&v<=1) ||
                       rect[2]<=0||rect[3]<=0 ||
                       rect[0]+rect[2]>1.002||rect[1]+rect[3]>1.002)continue;
                    next.set(record[0],rect);
                }
                bounds.clear();
                for(const [id,rect] of next)bounds.set(id,rect);
                publish();
            };
            root.onChange(panelId,listener);
            return Object.freeze({
                set(id,values){
                    if(disposed||!defs.has(id))
                        throw new RangeError("Shader material is not active: "+id);
                    const before=defs.get(id);
                    const effect=Object.keys(effects).find(k=>effects[k]===before.effect);
                    const next=normalize(id,{
                        effect,strength:before.strength,radius:before.radius,
                        tint:"#"+before.tint.map(x=>Math.round(x*255).toString(16).padStart(2,"0")).join(""),
                        opacity:before.opacity,
                        ...values
                    });
                    defs.set(id,next);
                    try { publish(); }
                    catch(error) {
                        defs.set(id,before);
                        throw error;
                    }
                    return this;
                },
                dispose(){
                    if(disposed)return;
                    disposed=true;
                    root.off(panelId,"change",listener);
                    bounds.clear();
                    root.set(panelId,{ui_shader_materials:JSON.stringify({version:1,regions:[]})});
                },
                get count(){return bounds.size;}
            });
        }
    }

    class UI {
        /** Public viewport query for gameplay/UI consumers. */
        static viewportSize() {
            const getSize = engine.ui?.viewport?.viewportSize;
            return typeof getSize === "function" ? getSize() : null;
        }
        static #layers = new Map();
        static #RootType = null;
        static #surfaces = new Map();
        static #assetRoots = new Map();
        static #htmlRoots = new Map();
        static #assetWatchEnabled = false;
        static #assetWatchElapsed = 0;
        static #animationClock = 0;

        // The default authoring implementation is loaded from
        // scripts/ui/UI.js before any project script. A project can override
        // that root module without replacing the native UI provider.
        static registerRoot(RootType) {
            if (UI.#RootType !== null)
                throw new Error("UI root script has already been registered");
            if (typeof RootType !== "function" ||
                typeof RootType.prototype.mount !== "function" ||
                typeof RootType.prototype.unmount !== "function")
                throw new TypeError("UI root must implement mount/unmount");
            UI.#RootType = RootType;
        }

        static createRoot(layer = "default") {
            if (UI.#RootType === null)
                throw new Error("scripts/ui/UI.js is not registered");
            return new UI.#RootType(layer);
        }

        /** Build a generic UI document rendered on an Entity's front face. */
        static createSurface(entityId, options = {}) {
            if (!UI.#RootType)
                throw new Error("scripts/ui/UI.js is not registered");
            return new UI.#RootType(options.layer ?? "surface",
                {...options,entityId:String(entityId),target:"world"});
        }

        /**
         * Create an ordinary UIRoot backed by HTML/CSS source assets from VFS.
         * There is no parallel UI implementation: the root still flows through
         * engine.ui.documents.apply, the provider owns DOM and IPC.
         * Only CEF can present HTML; native provider remains a fallback for
         * conventional .nui assets. Call .mount() after registering handlers.
         *
         * const page=UI.loadHtmlAsset("ui/cef_provider_demo.html",{
         *   layer:"menu",css:"ui/cef_provider_demo.css",captureInput:true
         * }).onClick("htmlPanel",event=>{}).mount();
         */
        /**
         * GPU UI material binding shared by HTML and V8; no parallel UI tree.
         * Native CEF reports normalized real DOM rectangles to the bound
         * htmlPanel through the existing engine.ui change event ABI.
         * Updating uniforms writes one bounded JSON document property; the
         * Vulkan compositor changes its UBO, never its PSO/CEF DOM.
         *
         * const fx=UI.bindShaderMaterials(page,"htmlPanel",[
         *   {id:"panel",effect:"glow",strength:.65,tint:"#58d9ff"},
         *   {id:"primary",effect:"phosphor",strength:1,tint:"#8bffc9"}
         * ]);
         * fx.set("panel",{strength:.9});
         */
        static bindShaderMaterials(root,panelId,definitions) {
            return UIShaderMaterials.bind(root,panelId,definitions);
        }


        static loadHtmlAsset(path,options={}) {
            const safe=value=>typeof value==="string" &&
                /^ui\/[A-Za-z0-9_.\/-]+$/.test(value) &&
                !value.split("/").some(piece=>piece==="."||piece===".."||!piece);
            if(!safe(path)||!/\.html?$/.test(path))
                throw new TypeError("CEF HTML assets must use a trusted ui/*.html VFS path");
            const cssPath=options.css===false?null:
                (options.css??path.replace(/\.html?$/,".css"));
            if(cssPath!==null && (!safe(cssPath)||!cssPath.endsWith(".css")))
                throw new TypeError("CEF CSS assets must use a trusted ui/*.css VFS path");
            if(options.shaderSpirv!==undefined &&
               (typeof options.shaderSpirv!=="string" ||
                !/^ui\/[A-Za-z0-9_.\/-]+\.spv$/.test(options.shaderSpirv) ||
                !safe(options.shaderSpirv)))
                throw new TypeError("CEF Vulkan UI shader must use a trusted ui/*.spv VFS path");
            if(options.entityId!==undefined)
                throw new TypeError("CEF HTML world-space surfaces require the GPU residency integration");
            const read=engine.ui?.documents?.readTextAsset;
            if(typeof read!=="function")
                throw new Error("engine.ui.documents.readTextAsset unavailable");
            const markup=read(path);
            const css=cssPath===null?"":read(cssPath);
            if(typeof markup!=="string"||!markup.length||markup.length>65536 ||
               typeof css!=="string"||css.length>131072)
                throw new TypeError("Invalid bounded CEF HTML/CSS source");
            const viewport=UI.viewportSize()??{};
            const width=options.width??(Number.isFinite(viewport.width)&&viewport.width>=32?viewport.width:1280);
            const height=options.height??(Number.isFinite(viewport.height)&&viewport.height>=32?viewport.height:720);
            if(!Number.isFinite(width)||!Number.isFinite(height)||
               width<32||height<32||width>8192||height>8192)
                throw new RangeError("CEF HTML viewport dimensions out of bounds");
            if(options.captureInput!==undefined && typeof options.captureInput!=="boolean")
                throw new TypeError("CEF captureInput must be a boolean");
            const root=UI.createRoot(options.layer??"html");
            root.panel("htmlPanel",{
                x:0,y:0,width,height,
                css:options.responsive===false?"":"width:100%;height:100%;",
                html:markup,stylesheet:css,
                capture_input:options.captureInput===true,
                ...(options.shaderSpirv?{ui_shader_spirv:options.shaderSpirv}:{})
            });
            UI.#htmlRoots.set(root,{path,cssPath,markup,css,
                resizeWidth:options.width===undefined && options.responsive!==false,
                resizeHeight:options.height===undefined && options.responsive!==false,
                width,height,rejected:null});
            UI.#startAssetWatch();
            return root;
        }

        /**
         * Instantiate a declarative .nui UI asset from the shared/project VFS.
         * Project assets override identically named engine assets. The returned
         * UIRoot is editable at runtime and can register click/event handlers.
         * Call .mount() when bindings have been attached.
         *
         * UI.loadAsset("ui/main_menu.nui", {layer:"menu"})
         * UI.loadAsset("ui/terminal.nui", {layer:"terminal",
         *     entityId:targetEntityId})
         */
        static loadAsset(path, options = {}) {
            if(typeof path!=="string" ||
               !/^ui\/[a-zA-Z0-9_.\/-]+\.nui$/.test(path) ||
               path.split("/").some(segment=>segment==="." || segment===".." ||
                                              segment.length===0))
                throw new TypeError("UI assets must be relative ui/*.nui files");
            const source=engine.ui.documents.readAsset(path);
            if(typeof source!=="string" || source.length>262144)
                throw new TypeError("Invalid UI asset contents");
            const doc=JSON.parse(source);
            if(!doc || !["northstar.ui/1","northstar.ui/2"].includes(doc.schema) ||
               !["screen","world"].includes(doc.target) ||
               !Array.isArray(doc.nodes) || doc.nodes.length>256)
                throw new TypeError("Unsupported or malformed NorthStar UI document");
            // UI/2: design tokens and reusable named styles are source-level
            // authoring metadata, never new engine.ui ABI or gameplay logic.
            const version2=doc.schema==="northstar.ui/2";
            const tokens=version2?(doc.tokens??{}):{};
            const styles=version2?(doc.styles??{}):{};
            const plain=value=>value!==null && typeof value==="object" &&
                !Array.isArray(value);
            const ident=/^[a-zA-Z][a-zA-Z0-9_.-]{0,63}$/;
            if(!plain(tokens)||!plain(styles) ||
               Object.keys(tokens).length>128 ||
               Object.keys(styles).length>128)
                throw new TypeError("Invalid UI token or style dictionary");
            for(const [key,value] of Object.entries(tokens))
                if(!ident.test(key) ||
                   !(typeof value==="string" || typeof value==="boolean" ||
                     (typeof value==="number" && Number.isFinite(value))))
                    throw new TypeError("Invalid UI design token: "+key);
            for(const [key,rule] of Object.entries(styles))
                if(!ident.test(key) || !plain(rule) ||
                   Object.keys(rule).length>48)
                    throw new TypeError("Invalid UI style: "+key);
            const valueOf=(value)=>{
                let resolved=value;
                if(plain(value) && Object.keys(value).length===1 &&
                   Object.prototype.hasOwnProperty.call(value,"token")) {
                    const name=value.token;
                    if(typeof name!=="string" ||
                       !Object.prototype.hasOwnProperty.call(tokens,name))
                        throw new TypeError("Unknown UI design token: "+name);
                    resolved=tokens[name];
                }
                if(typeof resolved==="number" &&
                   (!Number.isFinite(resolved) || Math.abs(resolved)>1000000))
                    throw new TypeError("UI numeric property exceeds runtime bounds");
                return resolved;
            };
            const layer=options.layer??doc.layer??"asset";
            const surface=doc.target==="world";
            if(surface && options.entityId===undefined)
                throw new TypeError("World UI asset requires options.entityId");
            if(!surface && options.entityId!==undefined)
                throw new TypeError("Screen UI asset does not accept entityId");
            const root=options.__reuseRoot??(surface?
                UI.createSurface(options.entityId,{
                    layer,width:doc.width??512,height:doc.height??256,
                    worldWidth:doc.worldWidth??1.8,
                    worldHeight:doc.worldHeight??1
                }):UI.createRoot(layer));
            const components=doc.components??{};
            const actions=doc.actions??[];
            const animations=doc.animations??[];
            const breakpoints=doc.breakpoints??[];
            if(!plain(components) || Object.keys(components).length>64 ||
               !Array.isArray(actions)||actions.length>128 ||
               !Array.isArray(animations)||animations.length>128 ||
               !Array.isArray(breakpoints)||breakpoints.length>64)
                throw new TypeError("Invalid XML component/action/animation/breakpoint metadata");
            const viewport=UI.viewportSize()??{};
            const viewportWidth=options.viewportWidth??viewport?.width??1920;
            const active=breakpoints.filter(rule=>
                viewportWidth>=rule.minWidth && viewportWidth<=rule.maxWidth);
            const responsive=new Map();
            for(const rule of active)
                for(const [id,overrides] of Object.entries(rule.overrides))
                    responsive.set(id,{...(responsive.get(id)??{}),...overrides});
            const elements=[];
            for(const node of doc.nodes) {
                    if(!node || typeof node!=="object" ||
                       !Array.isArray(Object.keys(node)) ||
                       !["panel","text","button","image","input"].includes(node.type))
                        throw new TypeError("Unsupported UI asset element");
                    const style=node.style;
                    if(style!==undefined &&
                       (typeof style!=="string" || !ident.test(style) ||
                        !Object.prototype.hasOwnProperty.call(styles,style)))
                        throw new TypeError("Unknown UI style: "+String(style));
                    const component=node.component;
                    let inherited={};
                    if(component!==undefined){
                        if(typeof component!=="string" || !ident.test(component) ||
                           !plain(components[component]) ||
                           components[component].type!==node.type)
                            throw new TypeError("Unknown reusable .nui component: "+component);
                        inherited=components[component].props??{};
                        if(!plain(inherited))
                            throw new TypeError("UI component props must be an object");
                    }
                    const props={...inherited,...(style?styles[style]:{}),
                        ...(node.props??{}),...(responsive.get(node.id)??{})};
                    for(const [name,value] of Object.entries(props))
                        props[name]=valueOf(value);
                    elements.push({type:node.type,id:node.id,props,parent:node.parent??""});
                }
            const names=new Set(elements.map(node=>node.id));
            const animationsByName=new Map();
            for(const spec of animations) {
                if(typeof spec.name!=="string" || !ident.test(spec.name) ||
                   animationsByName.has(spec.name) || !names.has(spec.id) ||
                   !["x","y","width","height","font_scale"].includes(spec.property) ||
                   !Number.isFinite(spec.from) || !Number.isFinite(spec.to) ||
                   !Number.isFinite(spec.duration)||spec.duration<=0||spec.duration>30 ||
                   !["linear","easeOutCubic","easeInOut"].includes(spec.easing) ||
                   !["manual","mount"].includes(spec.trigger))
                    throw new TypeError("Invalid .nui animation definition");
                animationsByName.set(spec.name,spec);
            }
            for(const action of actions) {
                if(!names.has(action.id) ||
                   !["click","press","change"].includes(action.event) ||
                   !/^[a-zA-Z_][a-zA-Z0-9_.:-]{0,95}$/.test(action.emit) ||
                   (action.animation && !animationsByName.has(action.animation)))
                    throw new TypeError("Invalid declarative UI action");
            }
            // Existing callbacks survive hot reload. Remove only callbacks
            // generated by this XML document, never user-installed callbacks.
            const previous=UI.#assetRoots.get(root);
            if(previous?.boundActions)
                for(const [action,callback] of previous.boundActions)
                    root.off(action.id,action.event,callback);
            if(options.__reuseRoot)
                root.reloadFromAsset(elements);
            else root.batch(editor=>{
                for(const node of elements)
                    editor.add(node.type,node.id,node.props,node.parent);
            });
            const boundActions=[];
            for(const action of actions) {
                const callback=event=>{
                    if(action.animation)UI.playAssetAnimation(root,action.animation);
                    Events.emit(action.emit,{
                        source:"nui",id:action.id,layer,event
                    });
                };
                root.on(action.id,action.event,callback);
                boundActions.push([action,callback]);
            }
            UI.#assetRoots.set(root,{path,source,
                options:{layer,entityId:options.entityId,
                    viewportWidth:options.viewportWidth},
                rejected:null,boundActions,animationsByName,
                activeAnimations:previous?.activeAnimations??[],
                startAnimations:!options.__reuseRoot || previous?.startAnimations,
                width:viewportWidth});
            UI.#startAssetWatch();
            return root;
        }

        static #startAssetWatch() {
            if(UI.#assetWatchEnabled || typeof Events==="undefined" ||
               !Events.available())return;
            UI.#assetWatchEnabled=true;
            Events.on("ui.update",dt=>{
                UI.advanceAnimations(dt);
                UI.#assetWatchElapsed+=Math.min(0.1,Math.max(0,Number(dt)||0));
                if(UI.#assetWatchElapsed<0.5)return;
                UI.#assetWatchElapsed=0;
                const hot=typeof engine.ui.documents.hotReloadEnabled==="function" &&
                    engine.ui.documents.hotReloadEnabled()===true;
                if(hot) {
                    UI.reloadChangedAssets();
                    UI.reloadChangedHtmlAssets();
                }
                // Responsive rules must be reapplied after viewport resize,
                // independent of whether hot reload is enabled.
                const viewport=UI.viewportSize();
                if(viewport) {
                    UI.resizeHtmlAssets(viewport);
                    const width=viewport.width;
                    if(Number.isFinite(width))for(const [root,meta] of UI.#assetRoots)
                        if(root.mounted && meta.width!==width) {
                            UI.loadAsset(meta.path,{
                                ...meta.options,__reuseRoot:root});
                        }
                }
            });
        }
        /** Released by UIRoot.dispose(), including packaged Player instances. */
        static releaseAssetRoot(root) {
            UI.#htmlRoots.delete(root);
            return UI.#assetRoots.delete(root);
        }
        /** Auto-sized HTML roots track the Player viewport, not Qt chrome. */
        static resizeHtmlAssets(viewport) {
            if(!viewport || !Number.isFinite(viewport.width) ||
               !Number.isFinite(viewport.height))return 0;
            const width=viewport.width,height=viewport.height;
            if(width<32||height<32||width>8192||height>8192)return 0;
            let updated=0;
            for(const [root,meta] of UI.#htmlRoots) {
                if(!root.mounted)continue;
                const nextWidth=meta.resizeWidth?width:meta.width;
                const nextHeight=meta.resizeHeight?height:meta.height;
                if(nextWidth===meta.width && nextHeight===meta.height)continue;
                root.set("htmlPanel",{width:nextWidth,height:nextHeight});
                meta.width=nextWidth;meta.height=nextHeight;
                updated++;
            }
            return updated;
        }
        /** Reload from trusted VFS; existing UIRoot and callbacks survive. */
        static reloadChangedHtmlAssets() {
            const read=engine.ui?.documents?.readTextAsset;
            if(typeof read!=="function")return 0;
            let updated=0;
            for(const [root,meta] of UI.#htmlRoots) {
                if(!root.mounted)continue;
                let markup,css;
                try {
                    markup=read(meta.path);
                    css=meta.cssPath===null?"":read(meta.cssPath);
                }catch(_){continue;}
                if(markup===meta.markup && css===meta.css)continue;
                if(meta.rejected?.markup===markup && meta.rejected?.css===css)
                    continue;
                if(typeof markup!=="string"||!markup.length||markup.length>65536||
                   typeof css!=="string"||css.length>131072) {
                    meta.rejected={markup,css};
                    try{Logger.warn("CEF HTML reload rejected: invalid source");}catch(_){}
                    continue;
                }
                try {
                    const changes={};
                    if(markup!==meta.markup)changes.html=markup;
                    if(css!==meta.css)changes.stylesheet=css;
                    root.set("htmlPanel",changes);
                    meta.markup=markup;meta.css=css;meta.rejected=null;
                    updated++;
                }catch(error){
                    meta.rejected={markup,css};
                    try{Logger.warn("CEF HTML reload rejected: "+String(error));}catch(_){}
                }
            }
            return updated;
        }
        static playAssetAnimation(root,name) {
            const meta=UI.#assetRoots.get(root);
            const animation=meta?.animationsByName.get(name);
            if(!animation)return false;
            meta.activeAnimations=meta.activeAnimations.filter(a=>a.name!==name);
            meta.activeAnimations.push({...animation,elapsed:0});
            root.setTransient(animation.id,{[animation.property]:animation.from});
            return true;
        }
        /** Deterministic time-step; called on ui.update, available to tests. */
        static advanceAnimations(dt) {
            const elapsed=Math.max(0,Math.min(0.1,Number(dt)||0));
            for(const [root,meta] of UI.#assetRoots) {
                if(!root.mounted)continue;
                if(meta.startAnimations) {
                    meta.startAnimations=false;
                    for(const spec of meta.animationsByName.values())
                        if(spec.trigger==="mount")UI.playAssetAnimation(root,spec.name);
                }
                if(!elapsed || !meta.activeAnimations.length)continue;
                const next=[];
                root.batch(()=>{
                    for(const spec of meta.activeAnimations){
                        spec.elapsed=Math.min(spec.duration,spec.elapsed+elapsed);
                        const t=spec.elapsed/spec.duration;
                        const eased=spec.easing==="easeOutCubic"?1-(1-t)**3:
                            spec.easing==="easeInOut"?t*t*(3-2*t):t;
                        root.setTransient(spec.id,{
                            [spec.property]:spec.from+(spec.to-spec.from)*eased
                        });
                        if(t<1)next.push(spec);
                    }
                });
                meta.activeAnimations=next;
            }
        }
        static reloadChangedAssets() {
            let updated=0;
            for(const [root,meta] of UI.#assetRoots) {
                if(!root.mounted && root.size===0){
                    UI.#assetRoots.delete(root);continue;
                }
                let next;
                try{next=engine.ui.documents.readAsset(meta.path);}
                catch(err){continue;}
                if(next===meta.source || next===meta.rejected)continue;
                try{
                    UI.loadAsset(meta.path,{...meta.options,__reuseRoot:root});
                    updated++;
                }catch(err){
                    meta.rejected=next;
                    try{Logger.warn("UI reload rejected: "+String(err));}catch(_){}
                }
            }
            return updated;
        }
        static hasSurface(entityId) { return UI.#surfaces.has(String(entityId)); }
        static setTitle(text) { return engine.ui.viewport.setTitle(text); }
        /** Whether a named presentation layer is currently registered. */
        static hasLayer(layer) { return UI.#layers.has(layer); }

        static #typed(value) {
            if (typeof value === "number") {
                if (!Number.isFinite(value))
                    throw new TypeError("UI numeric property must be finite");
                return {type:"number",value};
            }
            if (typeof value === "boolean") return {type:"bool",value};
            if (typeof value === "string") {
                if (/^#[0-9a-fA-F]{8}$/.test(value))
                    return {type:"color",value};
                return {type:"text",value};
            }
            throw new TypeError("UI property must be string, boolean or number");
        }

        static #flush() {
            const nodes = [];
            for (const [layer, items] of UI.#layers) {
                for (const node of items) {
                    const props = {};
                    for (const [key, value] of Object.entries(node.props ?? {}))
                        props[key] = UI.#typed(value);
                    if (layer.length + 1 + node.id.length > 96 ||
                        (node.parent && layer.length + 1 + node.parent.length > 96))
                        throw new RangeError("UI scoped node identifier exceeds 96 characters");
                    if (nodes.length >= 256)
                        throw new RangeError("UI document exceeds 256 elements");
                    nodes.push({
                        id: layer + "." + node.id,
                        parent: node.parent ? layer + "." + node.parent : "",
                        type: node.type,
                        props
                    });
                }
            }
            return engine.ui.documents.apply({target:"screen",nodes});
        }

        static mount(layer, elements) {
            if (typeof layer !== "string" ||
                !/^[a-zA-Z][a-zA-Z0-9_-]{0,47}$/.test(layer) ||
                !Array.isArray(elements) || elements.length > 256)
                throw new TypeError("UI.mount requires a layer and bounded element array");
            // Clone user data so later mutation cannot silently desynchronize
            // the native document from its script-owned source.
            const owned = elements.map(node => {
                if (!node || typeof node !== "object" ||
                    !/^[a-zA-Z][a-zA-Z0-9_.-]{0,63}$/.test(node.id) ||
                    (node.parent !== undefined && node.parent !== "" &&
                     !/^[a-zA-Z][a-zA-Z0-9_.-]{0,63}$/.test(node.parent)) ||
                    !["panel","text","button","image","input"].includes(node.type))
                    throw new TypeError("UI node descriptor is invalid");
                return {
                    id: node.id, type:node.type, parent:node.parent ?? "",
                    props:{...node.props}
                };
            });
            // Validate the public authoring tree before it reaches the native
            // provider. Errors point to the actual layer and offending node.
            const known = new Set();
            for (const node of owned) {
                if (known.has(node.id))
                    throw new Error('UI layer "' + layer +
                        '" declares duplicate element "' + node.id + '"');
                if (node.parent && !known.has(node.parent))
                    throw new Error('UI layer "' + layer + '" element "' +
                        node.id + '" must follow its parent "' + node.parent + '"');
                known.add(node.id);
            }
            const previous = UI.#layers.get(layer);
            const unchanged = previous && previous.length === owned.length &&
                previous.every((item,i) => {
                    const next = owned[i];
                    if (item.id !== next.id || item.parent !== next.parent ||
                        item.type !== next.type) return false;
                    const keys = Object.keys(item.props);
                    const nextKeys = Object.keys(next.props);
                    return keys.length === nextKeys.length &&
                        keys.every(key => Object.prototype.hasOwnProperty.call(
                            next.props,key) && Object.is(item.props[key],next.props[key]));
                });
            if (unchanged) return;
            UI.#layers.set(layer, owned);
            try { return UI.#flush(); }
            catch (error) {
                if (previous === undefined) UI.#layers.delete(layer);
                else UI.#layers.set(layer, previous);
                throw error;
            }
        }

        static unmount(layer) {
            if (!UI.#layers.has(layer)) return;
            const previous = UI.#layers.get(layer);
            UI.#layers.delete(layer);
            try { return UI.#flush(); }
            catch (error) {
                UI.#layers.set(layer, previous);
                throw error;
            }
        }

        static mountSurface(entityId, layer, elements, options = {}) {
            const id=String(entityId);
            if (!/^[0-9]{1,32}$/.test(id))
                throw new TypeError("World UI needs a stable Entity ID");
            const width=options.width ?? 512, height=options.height ?? 256;
            const worldWidth=options.worldWidth ?? 1.8;
            const worldHeight=options.worldHeight ?? 1;
            if (!Number.isInteger(width)||!Number.isInteger(height)||
                width<32||height<32||width>1024||height>1024||
                width*height>524288||
                !Number.isFinite(worldWidth)||!Number.isFinite(worldHeight)||
                worldWidth<0.1||worldWidth>20||
                worldHeight<0.1||worldHeight>20)
                throw new RangeError("Invalid world UI dimensions");
            if(typeof layer!=="string"||
               !/^[a-zA-Z][a-zA-Z0-9_-]{0,47}$/.test(layer)||
               !Array.isArray(elements)||elements.length>256)
                throw new TypeError("World UI needs a valid layer and elements");
            const seen=new Set();
            const nodes=elements.map(node=>{
                if(!node||typeof node.id!=="string"||
                   !/^[a-zA-Z][a-zA-Z0-9_.-]{0,63}$/.test(node.id)||
                   !["panel","text","button","image","input"].includes(node.type)||
                   seen.has(node.id)||(node.parent&&!seen.has(node.parent)))
                    throw new TypeError("Invalid world UI element or parent");
                seen.add(node.id);
                const props={};
                for(const [key,value] of Object.entries(node.props??{}))
                    props[key]=UI.#typed(value);
                return {id:layer+"."+node.id,
                    parent:node.parent?layer+"."+node.parent:"",
                    type:node.type,props};
            });
            const data={target:"world",entityId:id,width,height,
                worldWidth,worldHeight,nodes};
            const signature=JSON.stringify(data);
            if(UI.#surfaces.get(id)===signature)return;
            engine.ui.documents.apply(data);
            UI.#surfaces.set(id,signature);
        }
        static unmountSurface(entityId) {
            const id=String(entityId);
            if(!UI.#surfaces.has(id))return;
            engine.ui.documents.apply({target:"world",entityId:id,nodes:[]});
            UI.#surfaces.delete(id);
        }

        static render(elements) { return UI.mount("default", elements); }

        static clear() {
            if (!UI.#layers.size) return;
            const previous = UI.#layers;
            UI.#layers = new Map();
            try { return UI.#flush(); }
            catch(error) {
                UI.#layers = previous;
                throw error;
            }
        }
    }
    class Logger {
        static debug(message) { return engine.logger.debug(message); }
        static info(message) { return engine.logger.info(message); }
        static warn(message) { return engine.logger.warn(message); }
        static error(message) { return engine.logger.error(message); }
    }
    class Player {
        static configure(definition) { return NorthStar.player.configure(definition); }
        static get config() { return NorthStar.player.config; }
        /** Replace only the visual character; Pawn, controller and camera persist. */
        static switchCharacter(prefab) { return NorthStar.player.switchCharacter(prefab); }
        static get enabled() { return NorthStar.player.enabled; }
        static get index() { return engine.player.controller.controlledIndex(); }
        static get entityId() { return engine.player.controller.controlledEntity(); }
        static get hasPawn() { return Player.index >= 0; }
        /** Persistent inventory of the currently possessed Pawn. */
        static get inventory() {
            if(!Player.hasPawn || !Player.entityId)
                throw new Error("Player.inventory requires a possessed Pawn");
            return PlayerInventory.forOwner("player."+Player.entityId,{
                playerDriven:true,
                holder:()=>Scene.handleByName?.(
                    Player.config?.character?.entityName??"SkeletalMesh")??null
            });
        }
        static requirePawn() {
            const pawn = Scene.findPawn();
            if (!pawn)
                throw new Error("No possessed Pawn. Add a Pawn component and enable Auto Possess Local.");
            return pawn;
        }
        static possess(id) { return engine.player.controller.possess(String(id)); }
        static unpossess() { return engine.player.controller.unpossess(); }
        static sprint(active) { return engine.player.motion.sprint(Boolean(active)); }
        static setIndex(index) { return NorthStar.player.setIndex(index); }
        static get paused() { return NorthStar.player.paused; }
        static setPaused(value) { return NorthStar.player.setPaused(value); }
        static move(x, z) { return engine.player.motion.move(x, z); }
        static motion() { return engine.player.motion.motion(); }
        /** Provider-independent post-physics state, or null before first tick. */
        static motionState() { return engine.player.motion.motionState(); }
        static #actionEvent(action) {
            if (typeof action !== "string" ||
                !/^[a-zA-Z][a-zA-Z0-9_.]{0,63}$/.test(action))
                throw new TypeError("Invalid Player action name");
            return "player." + action;
        }
        /** Subscribe to player.jump / player.fall / player.land / move events. */
        static on(action, handler) {
            return Events.on(Player.#actionEvent(action), handler);
        }
        static once(action, handler) {
            return Events.once(Player.#actionEvent(action), handler);
        }
        static ground() { return engine.player.motion.ground(); }
        static jump() { return engine.player.motion.jump(); }
        static eye() { return engine.player.motion.eye(); }
        static setEyeHeight(height) { return engine.player.motion.setEyeHeight(height); }
    }

    // Base lifecycle for independent root-script classes. A root class
    // registers once and keeps its mutable state in private instance fields.
    // Single provider-neutral playback contract. No gameplay event routing,
    // no hardcoded asset names and no independent sound implementation.
    class AudioVoice {
        #id;
        #active=true;
        constructor(id) {
            if(!Number.isSafeInteger(id) || id<=0)
                throw new RangeError("Native audio voice requires positive ID");
            this.#id=id;
            Object.freeze(this);
        }
        get id() { return this.#id; }
        get active() { return this.#active; }
        stop() {
            if(!this.#active)return false;
            if(typeof engine.audio?.voices?.stopVoice!=="function")
                throw new Error("Native voice stop capability unavailable");
            engine.audio.voices.stopVoice(this.#id);
            this.#active=false;
            return true;
        }
        setGain(gain) {
            if(!this.#active)throw new Error("Audio voice already stopped");
            Contracts.number(gain,"Voice gain",0,2);
            if(typeof engine.audio?.voices?.setVoiceGain!=="function")
                throw new Error("Native voice gain capability unavailable");
            engine.audio.voices.setVoiceGain(this.#id,gain);
            return this;
        }
        setPosition(position) {
            if(!this.#active)throw new Error("Audio voice already stopped");
            Contracts.vector(position,"Voice position");
            if(typeof engine.audio?.spatial?.setVoicePosition!=="function")
                throw new Error("Native voice spatial capability unavailable");
            engine.audio.spatial.setVoicePosition(this.#id,
                position.x,position.y,position.z);
            return this;
        }
        dispose() { return this.stop(); }
    }

    class Audio {
        static supportsVoices() {
            return Capabilities.has("audio.voices");
        }
        static setListener(position,forward={x:0,y:0,z:1},up={x:0,y:1,z:0}) {
            Contracts.vector(position,"Audio listener position");
            Contracts.vector(forward,"Audio listener forward");
            Contracts.vector(up,"Audio listener up");
            if(typeof engine.audio?.spatial?.setListener!=="function")
                throw new Error("Native spatial listener capability unavailable");
            return engine.audio.spatial.setListener(
                position.x,position.y,position.z,
                forward.x,forward.y,forward.z,
                up.x,up.y,up.z);
        }
        static playVoice(request, options={}) {
            if(!Audio.supportsVoices())
                throw new Error("Native ABI-2 audio voice provider unavailable");
            const descriptor=typeof request==="string"?
                {asset:request,...Contracts.options(options,"Audio options")} :
                Contracts.options(request,"Audio request");
            if(typeof descriptor.asset!=="string" ||
               !descriptor.asset.endsWith(".nac"))
                throw new TypeError("Managed voices require a NAC audio asset");
            const id=Audio.play(descriptor);
            return new AudioVoice(id);
        }

        static play(request, options = {}) {
            const data = typeof request === "string" ?
                {asset:request,...Contracts.options(options,"Audio options")} :
                Contracts.options(request,"Audio request");
            for(const key of Object.keys(data)) {
                if(!["asset","clip","variation","gain","position","spatialProfile"].includes(key))
                    throw new RangeError("Unsupported Audio.play option: "+key);
            }
            const {asset,clip=null,variation=0,gain=1,position=null,
                   spatialProfile="default"}=data;
            if(!["default","long_range"].includes(spatialProfile) ||
               (spatialProfile!=="default" && position===null))
                throw new RangeError("Long-range audio requires a spatial source");
            Contracts.vfs(asset,"","audio/");
            if(asset.length>256)
                throw new RangeError("Audio virtual path exceeds provider limit");
            Contracts.number(gain,"Audio gain",0,2);
            if(!Number.isSafeInteger(variation) || variation<0 || variation>1000000)
                throw new RangeError("Audio variation must be 0..1000000");
            if(asset.endsWith(".nac")) {
                if(typeof clip!=="string" || !/^[a-zA-Z0-9_]{1,48}$/.test(clip))
                    throw new TypeError("NAC playback requires valid clip identifier");
                if (position !== null) {
                    Contracts.vector(position,"Audio position");
                    // The host implements spatial NAC through the optional
                    // 7-argument voice ABI. Never invent WAV spatialization.
                    if(spatialProfile==="long_range")
                        return engine.audio.playback.playNac(asset,clip,variation,gain,
                            position.x,position.y,position.z,"long_range");
                    return engine.audio.playback.playNac(asset,clip,variation,gain,
                        position.x,position.y,position.z);
                }
                return engine.audio.playback.playNac(asset,clip,variation,gain);
            }
            if(asset.endsWith(".wav")) {
                if(clip!==null || variation!==0 || gain!==1 || position!==null)
                    throw new RangeError(
                        "Current WAV provider supports no clip, variation or per-voice gain");
                return engine.audio.playback.play(asset);
            }
            throw new TypeError("Audio supports WAV and NAC assets");
        }
        /** Compatibility aliases, delegated to the same single contract. */
        static playWav(path) { return Audio.play(path); }
        static playNac(path,clip,variation=0,gain=1) {
            return Audio.play({asset:path,clip,variation,gain});
        }
        static playNacAt(path,clip,position,variation=0,gain=1) {
            return Audio.play({asset:path,clip,position,variation,gain});
        }
    }
    class EngineCapabilityError extends Error {
        constructor(capability) {
            super("Native engine capability unavailable: "+capability);
            this.name="EngineCapabilityError";
            this.code="CAPABILITY_UNAVAILABLE";
            this.capability=capability;
        }
    }

    class Capabilities {
        static #routes=Object.freeze({
            "ecs.entities":Object.freeze(["engine.ecs.entities","entities"]),
            "ecs.get":Object.freeze(["engine.ecs.entities","get"]),
            "ecs.getPosition":Object.freeze(["engine.ecs.entities","getPosition"]),
            "ecs.getScript":Object.freeze(["engine.ecs.entities","getScript"]),
            "ecs.has":Object.freeze(["engine.ecs.entities","has"]),
            "ecs.query":Object.freeze(["engine.ecs.entities","query"]),
            "ecs.queryMany":Object.freeze(["engine.ecs.entities","queryMany"]),
            "ecs.setPosition":Object.freeze(["engine.ecs.entities","setPosition"]),
            "physics.contacts":Object.freeze(["engine.physics.contacts","pollContacts"]),
            "physics.raycast":Object.freeze(["engine.physics.queries","raycast"]),
            "physics.sweepSphere":Object.freeze(["engine.physics.queries","sweepSphere"]),
            "physics.sweepSphereChannel":Object.freeze(["engine.physics.queries","sweepSphereChannel"]),
            "audio.voices":Object.freeze(["engine.audio.voices","supportsVoices"]),
            "audio.stopVoice":Object.freeze(["engine.audio.voices","stopVoice"]),
            "audio.pauseVoice":Object.freeze(["engine.audio.voices","pauseVoice"]),
            "particles.emit":Object.freeze(["engine.particles","emit"]),
            "particles.muzzle":Object.freeze(["engine.weaponfx.effects","emitShot"]),
            "particles.impact":Object.freeze(["engine.weaponfx.effects","emitImpact"]),
            "particles.tracer":Object.freeze(["engine.weaponfx.effects","emitTracer"]),
            "assets.open":Object.freeze(["engine.assets.files","open"])
        });
        static #hasMethod(namespace,method) {
            // Real V8 namespace proxies synthesize functions for unknown
            // methods. Ask their owning host; typeof cannot prove support.
            if(typeof engine.call==="function")
                return engine.call("engine.scripting","hasMethod",namespace,method)===true;
            // Plain-object hosts without the native bridge retain structural
            // discovery. The engine itself always uses the host query above.
            let target=engine;
            for(const part of namespace.split(".").slice(1))target=target?.[part];
            return typeof target?.[method]==="function";
        }
        static has(name) {
            if(typeof name!=="string" ||
                !Object.hasOwn(Capabilities.#routes,name))return false;
            const [namespace,method]=Capabilities.#routes[name];
            try {
                if(!Capabilities.#hasMethod(namespace,method))return false;
                // This method reports the selected audio provider's voice
                // ABI support, not merely whether the bridge is registered.
                return name!=="audio.voices" ||
                    engine.audio.voices.supportsVoices()===true;
            }
            catch(_) {return false;}
        }
        static require(name) {
            if(!Capabilities.has(name))
                throw new EngineCapabilityError(name);
            return true;
        }
        static list() {
            return Object.freeze(Object.fromEntries(
                Object.keys(Capabilities.#routes).map(name=>
                    [name,Capabilities.has(name)])));
        }
    }
    // Simulation-clock observations. Does not pretend to control native
    // physics/render time scale; all clock values come from engine update dt.
    class Time {
        static #delta = 0;
        static #elapsed = 0;
        static #frame = 0;
        static #disposeUpdate = null;
        static #disposeStop = null;
        static #clients = 0;
        static #attaching = false;
        static #generation = {};

        static #retain() {
            const generation = Time.#generation;
            Time.#clients++;
            let active = true;
            return () => {
                if (!active) return false;
                active = false;
                // A stop can be followed by a new attachment before all old
                // scripts finish teardown. Old releases cannot own that clock.
                if (generation !== Time.#generation) return false;
                Time.release();
                return true;
            };
        }

        static attach() {
            if (!Events.available())
                throw new Error("Game update event provider unavailable");
            if (Time.#attaching)
                throw new Error("Simulation clock is already attaching");
            if (Time.#disposeUpdate) return Time.#retain();
            // Register both native subscriptions before publishing ownership.
            // A failure to register "stop" must not leak "update" or clients.
            Time.#attaching = true;
            let update = null, stop = null, stopped = false;
            try {
                update = Events.on("update", dt => {
                    if (typeof dt !== "number" || !Number.isFinite(dt) || dt < 0)
                        return;
                    Time.#delta = dt;
                    Time.#elapsed += dt;
                    Time.#frame++;
                });
                stop = Events.on("stop", () => {
                    stopped = true;
                    // Native event dispatch is fail-fast. Report automatic
                    // teardown failures without skipping other scripts' stop.
                    try { Time.detach(); }
                    catch (error) {
                        try { Logger.warn("[engine.time] stop cleanup: " + String(error)); }
                        catch (_) {}
                    }
                });
                if (stopped)
                    throw new Error("Game stopped while attaching simulation clock");
                Time.#disposeUpdate = update;
                Time.#disposeStop = stop;
                return Time.#retain();
            } catch (error) {
                Time.#delta = 0;
                // Cleanup errors must not hide the registration failure.
                try { update?.(); } catch (_) {}
                try { stop?.(); } catch (_) {}
                throw error;
            } finally {
                Time.#attaching = false;
            }
        }
        static release() {
            if (Time.#clients>0)Time.#clients--;
            if (Time.#clients===0)Time.detach();
        }
        static detach() {
            Time.#generation={};
            Time.#clients=0;
            const update=Time.#disposeUpdate, stop=Time.#disposeStop;
            Time.#disposeUpdate=Time.#disposeStop=null;
            Time.#delta=0;
            let failed=false, failure;
            for (const dispose of [update,stop]) {
                try { dispose?.(); }
                catch (error) {
                    if (!failed) { failed=true; failure=error; }
                }
            }
            if (failed) throw failure;
        }
        static get delta() { return Time.#delta; }
        static get elapsed() { return Time.#elapsed; }
        static get frame() { return Time.#frame; }
    }

    class ScheduledTask {
        #cancel;
        constructor(cancel) {
            this.#cancel = cancel;
            Object.freeze(this);
        }
        cancel() { return this.#cancel(); }
    }

    // Script-owned deterministic timers. No JS setTimeout, OS wall clock,
    // or unrelated global update subscriptions per scheduled callback.
    class Scheduler {
        #tasks = new Set();
        #disposed = false;
        #updating = false;
        #error;
        constructor(onError = error => Logger.warn(
            "[engine.scheduler] " + String(error))) {
            if (typeof onError !== "function")
                throw new TypeError("Scheduler error handler must be callable");
            this.#error=onError;
        }
        #add(seconds, callback, repeating) {
            if (this.#disposed) throw new Error("Scheduler was disposed");
            Contracts.number(seconds,"Timer duration",repeating?1e-6:0,86400);
            if (typeof callback !== "function")
                throw new TypeError("Scheduled callback must be a function");
            if (this.#tasks.size >= 1024)
                throw new RangeError("Scheduler task limit exceeded");
            const record={remaining:seconds,period:seconds,callback,repeating};
            this.#tasks.add(record);
            let active=true;
            return new ScheduledTask(()=>{
                if (!active) return false;
                active=false;
                return this.#tasks.delete(record);
            });
        }
        after(seconds, callback) { return this.#add(seconds,callback,false); }
        every(seconds, callback) { return this.#add(seconds,callback,true); }
        update(dt) {
            if (this.#disposed) return;
            Contracts.number(dt,"Scheduler dt",0);
            if (this.#updating) return;
            // Bound catch-up work to avoid a stall after a hitch. Each task
            // can fire at most 8 times in one engine frame, even after dt>1s.
            this.#updating=true;
            try {
                for (const task of [...this.#tasks]) {
                    if (!this.#tasks.has(task)) continue;
                    task.remaining -= dt;
                    for (let fired=0; task.remaining<=0 && fired<8; ++fired) {
                        if (!task.repeating) this.#tasks.delete(task);
                        else task.remaining += task.period;
                        try { task.callback(); }
                        catch (error) {
                            this.#tasks.delete(task);
                            this.#error(error);
                        }
                        if (!this.#tasks.has(task)) break;
                    }
                    if (task.repeating && task.remaining<=0)
                        task.remaining=task.period;
                }
            } finally {
                this.#updating=false;
            }
        }
        get pending() { return this.#tasks.size; }
        dispose() {
            if (this.#disposed) return false;
            this.#disposed=true;
            this.#tasks.clear();
            return true;
        }
    }
    // FLECS backed by the native engine.ecs bridge. Stable scene IDs are
    // passed to the provider; never substitute recyclable scene indices.
    class ECS {
        static #names=Object.freeze({
            Name:"northstar.name",Position:"northstar.position",
            Visual:"northstar.visual",PhysicsBody:"northstar.body",
            Controller:"northstar.controller",Motion:"northstar.motion",
            Script:"northstar.script"
        });
        static available(operation="get") {
            return typeof operation==="string" && Capabilities.has("ecs."+operation);
        }
        static #id(entity) {
            if(typeof entity==="string" && /^[0-9]{1,20}$/.test(entity))
                return entity;
            // A numeric scene index is NOT a stable ECS identity.
            if(typeof entity==="number")
                throw new TypeError("ECS requires stable ID string, not scene index");
            if(!entity || typeof entity!=="object" ||
               typeof entity.id!=="string")
                throw new TypeError("ECS needs stable Entity ID or Entity handle");
            if(entity.alive===false)
                throw new Error("ECS entity handle is stale");
            return entity.id;
        }
        static #component(name) {
            Contracts.identifier(name,"ECS component");
            return ECS.#names[name]??name;
        }
        static #require(method) {
            Capabilities.require("ecs."+method);
            return engine.ecs.entities[method].bind(engine.ecs.entities);
        }
        static has(entity,name) {
            return Boolean(ECS.#require("has")(
                ECS.#id(entity),ECS.#component(name)));
        }
        static get(entity,name) {
            return ECS.#require("get")(ECS.#id(entity),ECS.#component(name));
        }
        static set(entity,name,value) {
            // The current provider supports mutable Position only.
            const key=ECS.#component(name);
            if(key!=="northstar.position")
                throw new Error("Native ECS component setter unavailable: "+key);
            Contracts.vector(value,"ECS Position");
            return ECS.#require("setPosition")(ECS.#id(entity),
                value.x,value.y,value.z);
        }
        static remove(_entity,name) {
            throw new Error("Native ECS remove capability unavailable: "+
                ECS.#component(name));
        }
        static query(components) {
            const keys=typeof components==="string"?[components]:components;
            if(!Array.isArray(keys) || !keys.length || keys.length>32)
                throw new TypeError("ECS query needs 1..32 component names");
            // Native bridge currently handles one component per call.
            // Set intersection preserves stable IDs and avoids scene rescans.
            const names=keys.map(ECS.#component);
            if(Capabilities.has("ecs.queryMany")) {
                const ids=engine.ecs.entities.queryMany(...names);
                if(!Array.isArray(ids))
                    throw new TypeError("Native ECS multi-query returned invalid IDs");
                return Object.freeze(ids.map(String));
            }
            const method=ECS.#require("query");
            let ids=null;
            for(const name of names) {
                const batch=method(name);
                if(!Array.isArray(batch))
                    throw new TypeError("Native ECS query must return stable IDs");
                const current=new Set(batch.map(String));
                ids=ids===null?current:new Set([...ids].filter(id=>current.has(id)));
                if(!ids.size) break;
            }
            return Object.freeze([...ids]);
        }
    }
    // Single public AI navigation adapter. Native Jolt/NavMesh owns all
    // pathfinding, route caches, pawn motors and movement state.
    class Navigation {
        static #entityId(entity) {
            const id = typeof entity === "string" ? entity : entity?.id;
            if (entity && typeof entity === "object" && entity.alive === false)
                throw new Error("Navigation requires a living Pawn");
            if (typeof id !== "string" || !/^[1-9][0-9]{0,19}$/.test(id))
                throw new TypeError("Navigation requires a stable positive Pawn ID");
            // Keep 64-bit scene IDs as strings: Number would lose precision.
            if (id.length === 20 && id > "18446744073709551615")
                throw new RangeError("Navigation Pawn ID exceeds the unsigned 64-bit range");
            return id;
        }
        static available() {
            return typeof engine.ai?.navigation?.moveTo === "function";
        }
        static moveTo(entity, destination) {
            const id = Navigation.#entityId(entity);
            Contracts.vector(destination, "Navigation destination");
            if (!Navigation.available())
                throw new EngineCapabilityError("ai.navigation.moveTo");
            return Boolean(engine.ai.navigation.moveTo(
                id, destination.x, destination.y, destination.z));
        }
        // Followers keep their array-order slots while the roster is unchanged.
        // An empty roster disbands the group. moveTo/stop detach a single follower.
        static setGroup(leader, followers, {formation="column", spacing=1.6}={}) {
            const id=Navigation.#entityId(leader);
            if(!Array.isArray(followers) || followers.length>8)
                throw new RangeError("A group supports up to eight followers");
            if(!["column","pairs","wedge"].includes(formation))
                throw new RangeError("Unknown NPC formation");
            Contracts.number(spacing,"Formation spacing",1,8);
            const ids=Array.from(followers, actor=>Navigation.#entityId(actor));
            if(ids.includes(id) || new Set(ids).size!==ids.length)
                throw new RangeError("Group leader and followers must be distinct");
            const service=engine.ai?.navigation;
            if(typeof service?.setGroup!=="function")
                throw new EngineCapabilityError("ai.navigation.setGroup");
            return Boolean(service.setGroup(id,formation,spacing,...ids));
        }
        // Queries return native snapshots; membership and routes stay engine-owned.
        static getGroup(entity) {
            const id=Navigation.#entityId(entity);
            const service=engine.ai?.navigation;
            if(typeof service?.getGroup!=="function")
                throw new EngineCapabilityError("ai.navigation.getGroup");
            return service.getGroup(id);
        }
        static removeFromGroup(entity) {
            const id=Navigation.#entityId(entity);
            const service=engine.ai?.navigation;
            if(typeof service?.removeFromGroup!=="function")
                throw new EngineCapabilityError("ai.navigation.removeFromGroup");
            return Boolean(service.removeFromGroup(id));
        }
        static disbandGroup(entity) {
            const id=Navigation.#entityId(entity);
            const service=engine.ai?.navigation;
            if(typeof service?.disbandGroup!=="function")
                throw new EngineCapabilityError("ai.navigation.disbandGroup");
            return Boolean(service.disbandGroup(id));
        }
        static status(entity) {
            const id=Navigation.#entityId(entity);
            const service=engine.ai?.navigation;
            if(typeof service?.status!=="function")
                throw new EngineCapabilityError("ai.navigation.status");
            return service.status(id);
        }
        static stop(entity) {
            const id = Navigation.#entityId(entity);
            const stop = engine.ai?.navigation?.stop;
            if (typeof stop !== "function")
                throw new EngineCapabilityError("ai.navigation.stop");
            return Boolean(stop.call(engine.ai.navigation, id));
        }
        static isMoving(entity) {
            const id = Navigation.#entityId(entity);
            const query = engine.ai?.navigation?.isMoving;
            if (typeof query !== "function")
                throw new EngineCapabilityError("ai.navigation.isMoving");
            return Boolean(query.call(engine.ai.navigation, id));
        }
    }
    class ScriptContext {
        #entity;
        #owner;
        #disposers=new Map();
        #disposed=false;
        #scheduler;

        constructor({entity=null,owner=null}={}) {
            this.#entity=entity;
            this.#owner=owner;
            this.#scheduler=new Scheduler();
            Object.freeze(this);
        }
        get entity() { return this.#entity; }
        get owner() { return this.#owner; }
        get active() { return !this.#disposed; }
        get scheduler() { return this.#scheduler; }
        #requireActive() {
            if (this.#disposed) throw new Error("Script context is disposed");
        }
        #cleanup(cleanup) {
            try { cleanup(); }
            catch(error) {
                // A failed diagnostic provider must not interrupt teardown.
                try { Logger.warn("[engine.script] cleanup: "+String(error)); }
                catch(_) {}
            }
        }
        own(resource) {
            this.#requireActive();
            // Owning the same token twice must not destroy it twice.
            if (this.#disposers.has(resource)) return resource;
            const cleanup = typeof resource==="function" ? resource :
                resource && typeof resource.dispose==="function" ?
                    () => resource.dispose() :
                resource && typeof resource.cancel==="function" ?
                    () => resource.cancel() :
                resource && typeof resource.uninstall==="function" ?
                    () => resource.uninstall() :
                resource && typeof resource.destroy==="function" ?
                    () => resource.destroy() : null;
            if (!cleanup) throw new TypeError(
                "Owned resource needs dispose(), cancel(), uninstall() or destroy()");
            this.#disposers.set(resource,cleanup);
            return resource;
        }
        listen(event, callback) {
            this.#requireActive();
            const unsubscribe=Events.on(event,callback);
            // A buffered native event can dispose this context before the
            // subscription token is returned. Release it immediately.
            if (this.#disposed) {
                unsubscribe();
                return unsubscribe;
            }
            return this.own(unsubscribe);
        }
        after(seconds, callback) {
            this.#requireActive();
            return this.#scheduler.after(seconds,callback);
        }
        every(seconds, callback) {
            this.#requireActive();
            return this.#scheduler.every(seconds,callback);
        }
        tick(dt) {
            if (!this.#disposed) this.#scheduler.update(dt);
        }
        dispose() {
            if (this.#disposed) return false;
            this.#disposed=true;
            const disposers=[...this.#disposers.values()].reverse();
            this.#disposers.clear();
            this.#cleanup(()=>this.#scheduler.dispose());
            for(const cleanup of disposers) this.#cleanup(cleanup);
            return true;
        }
    }
    // One execution lifetime shared by player, entity, and project scripts.
    // Owned resources are released on stop/uninstall/failure. Callbacks from
    // an old installation never run against a replacement script context.
    class Script {
        #scope=null;
        #context=null;
        #releaseTime=null;
        #options;
        #uninstalling=false;

        constructor(options={}) {
            this.#options=Contracts.options(options,"Script options");
        }
        get installed() { return this.#scope!==null; }
        get context() { return this.#context; }
        get entity() { return this.#context?.entity??null; }
        listen(name,handler) {
            if(!this.#context)throw new Error("Install script before subscribing");
            if(typeof handler!=="function")throw new TypeError("Event handler must be callable");
            const script=this, context=this.#context;
            return context.listen(name,function(...args) {
                return script.#invoke("event "+name,context,()=>handler.apply(this,args));
            });
        }
        own(resource) {
            if(!this.#context)throw new Error("Install script before owning resources");
            return this.#context.own(resource);
        }
        after(seconds,callback) {
            if(!this.#context)throw new Error("Install script before scheduling");
            return this.#context.after(seconds,callback);
        }
        every(seconds,callback) {
            if(!this.#context)throw new Error("Install script before scheduling");
            return this.#context.every(seconds,callback);
        }

        #owns(context) {
            return this.#context===context && !this.#uninstalling;
        }
        #current(context) { return this.#owns(context) && context.active; }
        #report(phase,error) {
            try {
                Logger.warn("[engine.script] "+this.constructor.name+
                    "."+phase+": "+String(error?.stack??error));
            } catch(_) {}
        }
        #uninstallContext(context) {
            if(!this.#owns(context))return;
            try { this.uninstall(); }
            catch(error) { this.#report("cleanup",error); }
        }
        #invoke(phase,context,callback) {
            if(!this.#owns(context))return;
            if(!context.active) { this.#uninstallContext(context); return; }
            try {
                callback();
                if(!context.active)this.#uninstallContext(context);
            }
            catch(error) {
                this.#report(phase,error);
                // A callback may have uninstalled and reinstalled this instance.
                // Its error belongs to the old lifetime, not the new one.
                this.#uninstallContext(context);
            }
        }

        install() {
            if(this.installed)throw new Error("Root script already installed");
            const releaseTime=Time.attach();
            let scope, context;
            try {
                scope=Events.scope();
                context=new ScriptContext(this.#options);
            } catch(error) {
                for(const cleanup of [
                    ()=>scope?.dispose(),()=>context?.dispose(),releaseTime
                ]) {
                    try { cleanup(); }
                    catch(cleanupError) { this.#report("rollback",cleanupError); }
                }
                throw error;
            }
            this.#scope=scope;
            this.#context=context;
            this.#releaseTime=releaseTime;
            try {
                scope.on("start",()=>this.#invoke("start",context,()=>this.start()));
                if(!this.#current(context)) { this.#uninstallContext(context); return this; }
                scope.on("update",dt=>this.#invoke("update",context,()=>{
                    context.tick(dt);
                    if(this.#current(context))this.update(dt);
                }));
                if(!this.#current(context)) { this.#uninstallContext(context); return this; }
                scope.on("stop",()=>{
                    this.#invoke("stop",context,()=>this.stop());
                    this.#invoke("uninstall",context,()=>this.uninstall());
                });
            } catch(error) {
                if(this.#context===context) {
                    try { this.uninstall(); }
                    catch(cleanupError) { this.#report("rollback",cleanupError); }
                }
                throw error;
            }
            return this;
        }

        uninstall() {
            if(!this.#scope || this.#uninstalling)return false;
            this.#uninstalling=true;
            const scope=this.#scope, context=this.#context, releaseTime=this.#releaseTime;
            let failed=false, firstError;
            const cleanup=action=>{
                try { action(); }
                catch(error) {
                    if(!failed) { failed=true; firstError=error; }
                }
            };
            try {
                cleanup(()=>scope.dispose());
                // onDestroy runs while context is still readable and can own
                // final resources that are released in the same teardown.
                try { this.onDestroy(); }
                catch(error) { this.#report("onDestroy",error); }
                cleanup(()=>context?.dispose());
                cleanup(releaseTime);
            } finally {
                this.#scope=null;
                this.#context=null;
                this.#releaseTime=null;
                this.#uninstalling=false;
            }
            // Preserve explicit cleanup failures, after every stage has run.
            if(failed)throw firstError;
            return true;
        }
        start() {}
        update(_dt) {}
        stop() {}
        onDestroy() {}
    }

    class PlayerScript extends Script {
        get enabled() { return Player.enabled; }
        get active() { return Player.enabled && Player.index>=0; }
        get playing() { return this.active && !Player.paused; }
        get options() { return Player.enabled ? Player.config : null; }
    }

    // Entity is a stable, non-owning handle supplied by scene or Factory.
    // Native automatic attachment to Scene ECS components is a separate
    // host capability; no fake getComponent() is installed here.
    class EntityScript extends Script {
        constructor({entity,owner=null}={}) {
            if(!entity || typeof entity.id!=="string" ||
               !Number.isSafeInteger(entity.index) ||
               typeof entity.alive!=="boolean")
                throw new TypeError("EntityScript requires a live Entity handle");
            if(!entity.alive)throw new Error("Cannot attach to a dead Entity");
            super({entity,owner:owner??entity});
        }
        get entity() {
            const entity=super.entity;
            if(!entity)throw new Error("EntityScript is not installed");
            if(!entity.alive)throw new Error("Bound Entity was destroyed");
            return entity;
        }
        start() { this.onStart(); }
        update(dt) {
            if(!this.entity.alive)return;
            this.onUpdate(dt);
        }
        stop() { this.onStop(); }
        onStart() {}
        onUpdate(_dt) {}
        onStop() {}
    }

    class ComponentScript extends EntityScript {
        #component;
        constructor({component, ...options}={}) {
            if(typeof component!=="string" || !component)
                throw new TypeError("ComponentScript needs a component name");
            super(options);
            this.#component=component;
        }
        get componentName() { return this.#component; }
        get component() {
            return ECS.get(this.entity,this.#component);
        }
    }
    // Motion policy for a single actor. +Z is forward and positive yaw turns toward +X.
    class Endorphin {
        #tuning;
        #position = null;
        #heading;
        #travelHeading;
        #gait = "idle";
        #speed = 0;
        #physicalSpeed = 0;
        #braking = false;
        #airborne = false;
        #state = "idle";
        #fallDistance = 0;
        #impactSpeed = 0;
        #reaction = null;
        #reactionTime = 0;

        constructor(locomotion = {}, tuning = {}, initialHeading = 0) {
            this.#heading = initialHeading;
            this.#travelHeading = initialHeading;
            this.#tuning = {
                movementThreshold: locomotion.movementThreshold ?? tuning.walkSpeed ?? 0.20,
                walkToRun: locomotion.walkToRun ?? tuning.walkToRun ?? 2.215,
                runToSprint: locomotion.runToSprint ?? tuning.runToSprint ?? 3.695,
                hysteresis: locomotion.hysteresis ?? tuning.gaitHysteresis ?? 0.18,
                smoothing: locomotion.smoothingSeconds ?? 0.09,
                turnResponse: tuning.headingSeconds ?? 0.10,
                teleportSpeed: tuning.teleportSpeed ?? 35,
                airborneSpeed: tuning.airborneSpeed ?? 0.75,
                walk: locomotion.walkSpeed ?? 1.48,
                run: locomotion.runSpeed ?? 2.95,
                sprint: locomotion.sprintSpeed ?? 4.44,
                minRate: locomotion.minPlaybackRate ?? 0.65,
                maxRate: locomotion.maxPlaybackRate ?? 1.5
            };
        }

        get heading() { return this.#heading; }

        land({impactSpeed = 0, fallDistance = 0} = {}) {
            // Ignore a transient loss of support at a seam or stair edge.
            if (impactSpeed < 1 && fallDistance < 0.12) return;
            if (impactSpeed >= 7 || fallDistance >= 3) {
                this.#react("landingHard", 0.55);
            } else if (impactSpeed >= 3.5 || fallDistance >= 1) {
                this.#react("landingMedium", 0.40);
            } else {
                this.#react("landingSoft", 0.30);
            }
        }

        react(event) {
            if(!event || typeof event!=="object")return;
            // Animation-only reflex signals. Jolt remains authoritative for
            // contact, impulses, falling and ragdoll activation.
            switch(event.action) {
                case "land":
                    this.land(event);
                    break;
                case "obstacle":
                    if(!this.#reaction)this.#react("obstacleBrace",.32);
                    break;
                case "stumble":
                case "trip":
                    this.#react("obstacleBrace",.55);
                    break;
                case "recover":
                    this.#reaction=null;
                    this.#reactionTime=0;
                    break;
            }
        }

        #react(state, seconds) {
            this.#reaction = state;
            this.#reactionTime = seconds;
        }

        sample(position, dt, {motion = null, probeGround} = {}) {
            const old = this.#position;
            if (!old || dt > 0) this.#position = {...position};
            const tuning = this.#tuning;
            const wasGait=this.#gait;
            let playbackRate = 1;
            let state = this.#state;
            if (old && dt > 0) {
                const measuredX = (position.x - old.x) / dt;
                const vy = (position.y - old.y) / dt;
                const measuredZ = (position.z - old.z) / dt;
                // The native provider supplies world velocity for gameplay,
                // and moving-support-relative velocity for gait/Foot IK.
                // Airborne motion stays in world space.
                const locomotionVelocity=motion?.grounded===false ?
                    motion?.velocity : (motion?.relativeVelocity??motion?.velocity);
                const vx = locomotionVelocity?.x ?? measuredX;
                const vz = locomotionVelocity?.z ?? measuredZ;
                const speed = Math.hypot(vx, vz);
                const displacementSpeed = Math.hypot(measuredX, vy, measuredZ);
                const discontinuity = !(displacementSpeed <= tuning.teleportSpeed) ||
                    !(speed <= tuning.teleportSpeed);
                if (discontinuity) {
                    this.#speed = 0;
                    this.#travelHeading = this.#heading;
                    this.#physicalSpeed = 0;
                    this.#braking = false;
                    this.#gait = "idle";
                    this.#airborne = false;
                    this.#fallDistance = this.#impactSpeed = 0;
                    this.#react(null, 0);
                    state = "idle";
                } else {
                    const moving = speed >= tuning.movementThreshold *
                        (this.#gait === "idle" ? 1.2 : 0.8);
                    const alpha = tuning.smoothing > 0 && this.#gait !== "idle"
                        ? 1 - Math.exp(-dt / tuning.smoothing) : 1;
                    this.#speed += (speed - this.#speed) * alpha;
                    if (moving) {
                        const wanted = Math.atan2(vx, vz);
                        // Use the measured tangent for selecting authored
                        // directional/turn clips. Presentation heading can
                        // still be smoothed without causing two 45-degree
                        // steps for one real 90-degree change.
                        this.#travelHeading = wanted;
                        const delta = Endorphin.#wrap(wanted - this.#heading);
                        // Large direction changes start from the new leading side.
                        // Only the last 45 degrees are blended, so the body never leads backwards.
                        const settle = tuning.turnResponse > 0 && this.#gait !== "idle"
                            ? delta * Math.exp(-dt / tuning.turnResponse) : 0;
                        this.#heading = Endorphin.#wrap(wanted -
                            Math.max(-Math.PI / 4, Math.min(Math.PI / 4, settle)));
                    }
                    // Use the actual Jolt travel speed for gait transitions.
                    // A smoothed sprint value must not keep playing sprint
                    // steps while the body is almost stationary.
                    this.#gait = this.#classifyGait(moving, speed);
                    const vertical = this.#airborne || Math.abs(vy) > tuning.airborneSpeed;
                    const grounded = motion?.grounded ??
                        (!vertical || (probeGround ? probeGround() : vy === 0));
                    if (!grounded) {
                        this.#react(null, 0);
                        this.#fallDistance += Math.max(0, old.y - position.y);
                        this.#impactSpeed = Math.max(this.#impactSpeed, -vy);
                    } else if (motion?.landed && this.#airborne) {
                        this.land(motion);
                    } else if (this.#airborne && !motion) {
                        this.land({impactSpeed: this.#impactSpeed, fallDistance: this.#fallDistance});
                    }
                    // Detect the physical deceleration phase from Jolt's
                    // sampled velocity, not from input or a visual timer.
                    this.#braking = grounded && speed > .30 &&
                        this.#physicalSpeed > speed + .04 &&
                        (this.#physicalSpeed - speed) / dt > 2.2;
                    this.#physicalSpeed = speed;
                    if (grounded) this.#fallDistance = this.#impactSpeed = 0;
                    this.#airborne = !grounded;
                    state = grounded ?
                        (this.#reaction ??
                         (motion?.crouched && this.#gait==="idle"
                            ? "crouchIdle":this.#gait)) :
                        (motion ? motion.state === "jumping" : vy > 0.20)
                            ? "jumping" : "falling";
                    this.#reactionTime = Math.max(0, this.#reactionTime - dt);
                    if (!this.#reactionTime) this.#reaction = null;
                }
            }
            if (this.#gait !== "idle") {
                // Gait cadence must follow actual displacement. The fixed
                // 0.65x floor previously made feet run while Jolt slowed.
                playbackRate = Math.max(.32, Math.min(tuning.maxRate,
                    this.#physicalSpeed / Math.max(tuning[this.#gait], 0.1)));
            }
            this.#state = state;
            // Separating the motion phase from the selected animation lets
            // gameplay distinguish starting, braking, recovery and airborne
            // states without mutating the physics transform.
            const phase=this.#airborne?(state==="jumping"?"takeoff":"airborne"):
                this.#reaction?"reacting":
                this.#gait==="idle"?(wasGait==="idle"?"idle":"stopping"):
                this.#braking?"braking":
                wasGait==="idle"?"starting":"moving";
            return {state,gait:this.#gait,phase,heading:this.#heading,
                travelHeading:this.#travelHeading,
                direction:{x:Math.sin(this.#heading),z:Math.cos(this.#heading)},
                speed:this.#physicalSpeed,airborne:this.#airborne,playbackRate};
        }

        #classifyGait(moving, speed) {
            if (!moving) return "idle";
            const {hysteresis, walkToRun, runToSprint} = this.#tuning;
            if (speed >= runToSprint + (this.#gait === "sprint" ? -hysteresis : hysteresis))
                return "sprint";
            if (speed >= walkToRun + (this.#gait === "run" || this.#gait === "sprint"
                ? -hysteresis : hysteresis)) return "run";
            return "walk";
        }

        static #wrap(angle) { return Math.atan2(Math.sin(angle), Math.cos(angle)); }

        static canProbe() {
            return typeof Capabilities !== "undefined" &&
                Capabilities.has("physics.sweepSphere");
        }

        static probeSupport(position, index) {
            const {x, y, z} = position;
            const hit = Physics.sweepSphere({x, y: y + 0.15, z},
                {x, y: y - 0.25, z}, 0.10, index);
            return hit?.normal?.y >= 0.55 || (y >= -0.10 && y <= 0.13);
        }

        static #labels = {
                idle: ["idle", "idle"], walk: ["walking", "walk"],
                run: ["running", "run"], sprint: ["sprinting", "sprint"],
                jumping: ["jumping", "jump"], falling: ["falling", "fall"],
                landingSoft: ["landingSoft", "land_soft"],
                landingMedium: ["landingMedium", "land_medium"],
                landingHard: ["landingHard", "land_hard"],
                obstacleBrace: ["obstacleBrace", "obstacle_brace"],
                crouchIdle: ["crouchIdle", "crouch_idle"]
        };

        static animationLabel(state, states) {
            const [key, fallback] = Endorphin.#labels[state];
            return states?.[key] ?? fallback;
        }
    }

    // A small independent, hysteretic 8-way locomotion pose selector.
    // Animation direction is expressed in the character's local frame;
    // the actual world trajectory is always owned by Jolt.
    // Source YCD forward, 45-degree, 90-degree and backward loops are
    // chosen without oscillating between clips near angular boundaries.
    class LocomotionDirectionSelector {
        #sector = 0;
        #side = 0;

        reset() {
            this.#sector = 0;
            this.#side = 0;
        }

        get sector() { return this.#sector; }

        select(gait, travelHeading, bodyHeading, states, animations) {
            if (gait === "idle" || !Number.isFinite(travelHeading) ||
                !Number.isFinite(bodyHeading)) {
                this.reset();
                return null;
            }
            const angle = Math.atan2(
                Math.sin(travelHeading - bodyHeading),
                Math.cos(travelHeading - bodyHeading));
            const magnitude = Math.abs(angle);
            // Sector boundaries: 0 / 45 / 90 / 180 degrees.
            // The 7-degree dead-band avoids swapping the entire YCD pose
            // every frame while a moving character adjusts its heading.
            const edges = [Math.PI / 8, 3 * Math.PI / 8, 3 * Math.PI / 4];
            const hysteresis = .12;
            let sector = this.#sector;
            while (sector < 3 && magnitude > edges[sector] + hysteresis) sector++;
            while (sector > 0 && magnitude < edges[sector - 1] - hysteresis) sector--;
            if (!sector) {
                this.#sector = this.#side = 0;
                return null; // the authored forward loop is used
            }
            const side = angle < 0 ? -1 : 1;
            // A sign switch through a near-forward heading must not
            // instantly replace left-foot with right-foot strafe.
            if (sector < 3 && this.#side && side !== this.#side &&
                magnitude < edges[0] + hysteresis) {
                this.#sector = this.#side = 0;
                return null;
            }
            this.#sector = sector;
            this.#side = sector === 3 ? 0 : side;
            const gaitRole = gait === "sprint" ? "run" : gait;
            const suffix = sector === 3 ? "_backward" :
                sector === 2 ? (side < 0 ? "_strafe_left" : "_strafe_right") :
                (side < 0 ? "_diagonal_left" : "_diagonal_right");
            const role = gaitRole + suffix;
            const clip = animations.get(states?.[role] ?? role);
            // Unavailable diagonal/backward assets never stall locomotion:
            // native gait fallback continues using the same Jolt velocity.
            if (clip) return clip;
            this.reset();
            return null;
        }
    }
// Reusable skeletal Player presentation, one authored mesh and one
// animation timeline across first- and third-person views.
class PlayerCharacterVisual extends Script {
    static #headYawLimit=.95;
    // One prefab, one entity identity and one animation timeline for all views.
    // First-person arm isolation is only a render presentation of this actor.
    #instance=null;
    #currentPrefab="";
    #ownsInstance=false;
    #inheritsPawnPose=false;
    #previousYaw=null;
    #lookYaw=0;
    #lookPitch=0;
    #lookTurn=null;
    #turnClips=[];
    #idleGroundedSeconds=0;
    #lastLook=null;
    #motion=null;
    #pawnId=null;
    #animations=new Map();
    #locomotionDirection=new LocomotionDirectionSelector();
    #activeBodyClip="";
    #activePlaybackRate=1;
    #graphEnabled=false;
    #graphReference="";
    #mode="";
    #stance="";
    #weaponReloadActive=false;
    #eventScope=null;

    get holder() {
        return this.#instance?.alive ? this.#instance : null;
    }

    #clearLook() {
        if(this.#lastLook && this.#instance?.alive)
            Scene.setLookDirection(this.#instance.root.index,null);
        this.#lastLook=null;
        this.#lookYaw=this.#lookPitch=0;
    }

    static #wrap(angle) {
        return Math.atan2(Math.sin(angle),Math.cos(angle));
    }

    static #viewYaw(angles) {
        return angles.yaw+(Math.cos(angles.pitch??0)<0?Math.PI:0);
    }

    #animatedLookHeading(previous,aimYaw,dt,triggerAngle,gait="idle") {
        let turn=this.#lookTurn;
        if(!turn) {
            // Physics/animation are not yet initialized in start() (dt=0).
            // Never schedule a turn before the first stable gameplay ticks.
            if(!(dt>0))return previous;
            const offset=PlayerCharacterVisual.#wrap(aimYaw-previous);
            if(Math.abs(offset)<=triggerAngle)return previous;
            const degrees=offset*180/Math.PI;
            let clip=null;
            let error=Infinity;
            for(const candidate of this.#turnClips) {
                const angle=candidate.turn.degrees;
                const movingClip=candidate.name.startsWith("turn_move_");
                // The transition clips include the next plant into walking
                // or running; stationary turns must never choose them.
                if(gait==="idle" && movingClip)continue;
                const preferred=gait==="sprint"?"run":gait;
                // Angle fidelity is more important than selecting a fast
                // but incorrect pivot. The previous +75 degree penalty for
                // an idle turn made a 45-degree request play a 90-degree
                // moving clip, visibly over-rotating the actor.
                const priority=gait==="idle"?(movingClip?1000:0):
                    candidate.name.endsWith("_"+preferred) && movingClip?0:
                    movingClip?6:8;
                const difference=Math.abs(degrees-angle)+priority;
                if(Math.sign(degrees)===Math.sign(angle) && difference<error) {
                    clip=candidate;
                    error=difference;
                }
            }
            // A rig without an authored turn-in-place animation must not
            // silently spin its feet on the floor. It can still look around.
            if(!clip)return previous;
            // A moving pivot must finish its authored footwork at gameplay
            // timescale. A 1.6s source clip at 1x would keep the body facing
            // the wrong way long after Jolt has completed its reversal.
            // Use the same playback rate for the clip and authored yaw curve.
            const moving=clip.name.startsWith("turn_move_");
            const rate=gait==="idle"?1:moving?
                Math.min(2.25,Math.max(1,clip.turn.finish/.80)):
                // At 30-60 degrees use the authored 45-degree foot pivot,
                // time-warped to the current moving-player cadence.
                Math.min(3.0,Math.max(1,clip.turn.finish/.95));
            this.#lookTurn={clip,from:previous,seconds:0,playing:false,rate};
            return previous;
        }
        // A turn animation request must reach the native scene before
        // motion is allowed to change the root; missing clips cannot
        // silently create an unanimated pivot.
        if(!turn.playing)return previous;

        const {degrees,begin,end,finish}=turn.clip.turn;
        turn.seconds+=Math.max(0,dt)*(turn.rate??1);
        // Rotate the actor only during the clip's authored stepping window:
        // feet reposition first, then the new heading settles before recovery.
        const phase=Math.max(0,Math.min(1,(turn.seconds-begin)/(end-begin)));
        const progress=phase*phase*(3-2*phase);
        const heading=PlayerCharacterVisual.#wrap(turn.from+degrees*Math.PI/180*progress);
        if(turn.seconds>=finish)this.#lookTurn=null;
        return heading;
    }

    #bodyHeading(sample,angles,armed,aiming,headLook,dt,reloading=false) {
        // A walking/running NPC or player must always face the measured
        // Jolt/NavMesh travel vector. Camera orbit, ADS and authored pivot
        // clips must not keep the root facing the previous direction.
        // Stationary turn-in-place animations remain available below.
        if(sample.gait!=="idle" && sample.speed>.05 &&
           Number.isFinite(sample.travelHeading)) {
            this.#lookTurn=null;
            this.#idleGroundedSeconds=0;
            // Endorphin already smooths this yaw and limits the offset
            // from physical travel to 45 degrees: no backpedal even on
            // abrupt 180-degree reversals.
            return sample.heading;
        }
        const previous=this.#previousYaw??sample.heading;
        const aimYaw=PlayerCharacterVisual.#viewYaw(angles);
        if(sample.phase==="braking") {
            // The physical body is still travelling along the old vector.
            // Keep the old heading and locomotion feet until Jolt has
            // reached the plant; never start a 180-degree pivot mid-skid.
            this.#lookTurn=null;
            return previous;
        }
        if(reloading) {
            // Reload body animation supersedes foot-turn clips. Never pivot
            // the scene root while the hands/feet play a different clip.
            this.#lookTurn=null;
            return previous;
        }
        const standing=sample.gait==="idle" && sample.state==="idle" && !sample.airborne;
        this.#idleGroundedSeconds=standing
            ? Math.min(.5,this.#idleGroundedSeconds+Math.max(0,Math.min(dt,.05)))
            : 0;
        if(standing) {
            // Never rotate a stationary character as an unanimated mesh.
            // Armed turns use the same footwork while the weapon/torso follow
            // the stance. A little hysteresis avoids repeated 45-degree steps
            // at the edge of the aiming envelope.
            const limit=armed?(aiming?.42:.70):PlayerCharacterVisual.#headYawLimit;
            const canTurn=(armed || headLook) &&
                (Math.abs(Math.cos(angles.pitch??0))>=.25 || Boolean(this.#lookTurn));
            if(canTurn && this.#turnClips.length &&
               (this.#lookTurn || this.#idleGroundedSeconds>=.24))
                return this.#animatedLookHeading(previous,aimYaw,dt,
                    limit+(armed?.12:0));
            this.#lookTurn=null;
            return previous;
        }

        // Ordinary locomotion follows actual displacement. While aiming,
        // however, the upper body stays aligned with the camera's target:
        // the lower body uses authored 45/90/backward gait clips to strafe.
        // Never force the entire torso to face a sideways movement key.
        // The same authored foot-turn clips own all large yaw changes.
        const locomoting=sample.gait!=="idle" && sample.state===sample.gait &&
            !sample.airborne;
        const facing=aiming?aimYaw:(sample.travelHeading??sample.heading);
        if((this.#lookTurn && !sample.airborne && sample.state===sample.gait) ||
           (locomoting && this.#turnClips.length))
            return this.#animatedLookHeading(previous,facing,dt,.48,
                sample.gait);
        this.#lookTurn=null;
        // The original female locomotion catalog may contain no authored
        // pivot/turn metadata. Previously this returned the OLD heading
        // forever: the Jolt Pawn moved forward/sideways while the visible
        // character and its pistol faced the old direction. The physics
        // heading is already smoothed and capped by Endorphin, so use it
        // whenever translational locomotion is active. ADS remains camera
        // facing; non-ADS follows the actual measured movement vector.
        if(locomoting)
            return aiming?aimYaw:sample.heading;
        return previous;
    }

    #directionalClip(gait,travelHeading,heading,states) {
        return this.#locomotionDirection.select(
            gait,travelHeading,heading,states,this.#animations);
    }

    #updateLook(angles,heading,dt) {
        if(typeof Scene.setLookDirection!=="function")return;
        const pitch=angles.pitch??0;
        const relativeYaw=PlayerCharacterVisual.#wrap(
            PlayerCharacterVisual.#viewYaw(angles)-heading);
        const clamp=(value,limit)=>Math.max(-limit,Math.min(limit,value));
        // Ease toward neutral at the back of a full camera orbit, where
        // the shortest direction would otherwise flip abruptly.
        const orbit=Math.min(1,Math.max(0,(Math.PI-Math.abs(relativeYaw))/(Math.PI/3)));
        const behind=orbit*orbit*(3-2*orbit);
        const horizontal=Math.min(1,Math.abs(Math.cos(pitch))/.25);
        // The first frame (including start()'s dt=0 pose) must not snap
        // the neck toward the camera. Apply the same time-based response on
        // every update and cap angular travel for abrupt aim changes.
        const seconds=Math.max(0,Math.min(dt,.05));
        const alpha=1-Math.exp(-seconds/.16);
        const approach=(current,target,maxRadiansPerSecond)=>{
            const maxStep=maxRadiansPerSecond*seconds;
            return current+Math.max(-maxStep,
                Math.min(maxStep,(target-current)*alpha));
        };
        this.#lookYaw=approach(this.#lookYaw,
            clamp(relativeYaw,PlayerCharacterVisual.#headYawLimit)*behind*horizontal,2.4);
        this.#lookPitch=approach(this.#lookPitch,
            clamp(Math.asin(Math.sin(pitch)),.56),1.8);
        const yaw=heading+this.#lookYaw;
        const xz=Math.cos(this.#lookPitch);
        const direction={x:Math.sin(yaw)*xz,y:Math.sin(this.#lookPitch),z:Math.cos(yaw)*xz};
        const before=this.#lastLook;
        if(!before || Math.hypot(direction.x-before.x,direction.y-before.y,direction.z-before.z)>.001) {
            if(Scene.setLookDirection(this.#instance.root.index,direction))
                this.#lastLook=direction;
        }
    }

    #update(dt=0) {
        const definition=Player.config?.character;
        if(!Player.enabled || Player.index<0 || !definition?.prefab) {
            this.#clearLook();
            this.#lookTurn=null;
            return;
        }
        const pawn=Scene.findPawn();
        if(!pawn) {
            this.#clearLook();
            this.#lookTurn=null;
            return;
        }
        const angles=Camera.angles();
        if(this.#instance?.alive && this.#currentPrefab!==definition.prefab) {
            if(!this.#ownsInstance)
                throw new Error("Cannot switch an authored skeletal visual");
            this.#clearLook();
            Scene.setVisualMode(this.#instance.root.index,"world");
            this.#instance.destroy();
            this.#instance=null;
            this.#ownsInstance=false;
            this.#currentPrefab="";
            Logger.info("[engine.character] visual switched to "+definition.prefab);
        }
        if(!this.#instance || !this.#instance.alive) {
            const visualName=definition.entityName??"SkeletalMesh";
            const authoredRecord=Scene.findByName(visualName);
            // Authored visual owns its identity; do not silently spawn a
            // duplicate when a shipped JS API bundle is out of date.
            if(authoredRecord && typeof Scene.handleByName!=="function")
                throw new Error("Missing Scene.handleByName for "+visualName);
            const authored=authoredRecord?Scene.handleByName(visualName):null;
            if(authoredRecord && !authored?.alive)
                throw new Error("Authored visual handle is unavailable: "+visualName);
            if(authored?.alive) {
                const root=authored;
                this.#instance={root,get alive(){return root.alive;}};
                this.#ownsInstance=false;
                this.#currentPrefab=definition.prefab;
                // Native Jolt already follows the Pawn for authored child
                // SkeletalMesh entities; do not write the same position again.
                this.#inheritsPawnPose=String(authoredRecord.parent)===
                    String(pawn.id);
            } else {
                // Backward compatibility with scenes without authored visuals.
                this.#instance=Factory.prefab(definition.prefab,{
                    position:pawn.position,
                    physics:"visual"
                });
                this.#ownsInstance=true;
                this.#currentPrefab=definition.prefab;
                this.#inheritsPawnPose=false;
            }
            const previousHeading=this.#previousYaw??this.#motion?.heading;
            this.#previousYaw=null;
            this.#lookTurn=null;
            this.#idleGroundedSeconds=0;
            this.#activeBodyClip="";
            this.#activePlaybackRate=1;
            this.#graphEnabled=false;
            this.#graphReference="";
            const samePawn=this.#pawnId===pawn.id;
            this.#motion=new Endorphin(definition.locomotion,definition.tuning,
                (samePawn ? previousHeading : undefined) ??
                definition.initialHeading ?? 0);
            this.#locomotionDirection.reset();
            this.#animations=new Map(definition.resources?.animations?.map(clip=>[clip.name,clip]));
            this.#turnClips=[...this.#animations.values()].filter(({turn})=>
                turn && [turn.degrees,turn.begin,turn.end,turn.finish].every(Number.isFinite) &&
                Math.abs(turn.degrees)>=15 && Math.abs(turn.degrees)<=180 &&
                turn.begin>=0 && turn.end>turn.begin && turn.finish>turn.end && turn.finish<=5);
            this.#pawnId=pawn.id;
            this.#mode="";
            this.#weaponReloadActive=false;
        }
        const mode=Camera.mode();
        // ADS is authored by the game's equipped-weapon profile, not
        // a special camera/character branch inside the renderer.
        // A Factory.weapon player controller is equipped independently of
        // the persistent WeaponInventory. Query both authoritative sources.
        const weaponController=WeaponController.activePlayer;
        const armed=Boolean(Player.inventory.weapons.equipped ||
            weaponController);
        // The live weapon controller owns the reload clock and cancellation.
        // Sample it every frame so manual and empty-magazine reloads behave
        // identically, regardless of which root script updated first.
        const reloading=armed && Boolean(weaponController?.reloading);
        const firstPerson=mode==="first_person";
        const aiming=firstPerson && armed && !reloading && Input.mouseDown(1);
        const motion=firstPerson && armed?WeaponEffects.viewMotion?.():null;
        const recoilBack=motion?.backMeters??0;
        const recoilArm=motion?.armImpulse??0;
        const viewState=mode+":"+Number(armed)+":"+Number(aiming)+":"+Number(reloading);
        // Quantize recoil before constructing a scene-graph payload.
        const presentationKey=viewState+":"+recoilBack.toFixed(4)+":"+recoilArm.toFixed(3);
        if(presentationKey!==this.#mode) {
            const weapon=aiming?Player.config.weapon:null;
            const presentation={
                ...definition.firstPersonViewmodel,
                ...(weapon?.enabled?weapon.grip?.aimDownSights:undefined),
                recoilBack,
                recoilArm,
                weaponReload:reloading
            };
            if(aiming)presentation.ads=true;
            // ADS changes the IK presentation but keeps the real skinned
            // body, camera, bone socket and weapon in one coordinate frame.
            Scene.setVisualMode(this.#instance.root.index,
                firstPerson ? "first_person_body" : "world",presentation);
            if(!this.#mode.startsWith(viewState+":"))
                Logger.info("[engine.viewmodel] mode="+mode+
                    " equipped="+Number(armed)+" ads="+Number(aiming));
            this.#mode=presentationKey;
        }
        // Keep the authored scene transform at the Pawn. FPS uses the full
        // original skinned body and pistol, with separate camera clearance.
        // Never teleport this visual or delete its head to fix self-occlusion.
        if(this.#pawnId!==pawn.id) {
            this.#clearLook();
            this.#pawnId=pawn.id;
            this.#previousYaw=null;
            this.#locomotionDirection.reset();
            this.#motion=new Endorphin(definition.locomotion,definition.tuning,
                definition.initialHeading ?? 0);
        }
        // A Jolt ragdoll owns the pose and momentum. Do not keep rotating
        // the visual or submitting gait/ADS IK clips while it is active.
        const ragdoll=Physics.ragdollState(pawn.id);
        if(ragdoll.active ||ragdoll.requested) {
            this.#clearLook();
            this.#lookTurn=null;
            return;
        }
        const physicsMotion=Player.motionState();
        const matchingPawn=!physicsMotion?.pawn || String(physicsMotion.pawn)===String(pawn.id);
        const sample=this.#motion.sample(pawn.position,dt,{
            motion:matchingPawn?physicsMotion:null
        });
        if(!this.#inheritsPawnPose)
            this.#instance.root.setPosition(pawn.position);
        const headLook=definition.headLook!==false;
        const heading=this.#bodyHeading(sample,angles,armed,aiming,headLook,dt,reloading);
        if(this.#previousYaw===null ||
           Math.abs(PlayerCharacterVisual.#wrap(heading-this.#previousYaw))>1e-5) {
            // Source-specific visual forward is normalized in the character
            // profile, while Endorphin and the Pawn always use world +Z.
            // A -Z authored mesh needs a 180 degree basis offset.
            // Horizontal yaw retains its sign: visual = 180 + heading.
            // Using 180 - heading mirrors left and right movement.
            // Generic +Z skeletons retain yawSign=1, yawOffset=0.
            const basis=definition.presentation??{};
            const yawSign=basis.yawSign??1;
            const offset=basis.yawOffsetDegrees??0;
            if((yawSign!==1 && yawSign!==-1) || !Number.isFinite(offset))
                throw new Error("Invalid character presentation yaw basis");
            this.#instance.root.setRotation({
                x:0,y:offset+yawSign*heading*180/Math.PI,z:0});
            this.#previousYaw=heading;
        }
        if(!headLook)this.#clearLook();
        else {
            // The head always follows the camera, including while walking,
            // running, strafing or looking up/down. The Jolt locomotion
            // heading still owns the body; camera gaze owns neck/head IK.
            // Never replace camera pitch/yaw with the travel vector.
            this.#updateLook(angles,heading,dt);
        }
        // Explicit project-owned weapon stance; attachment-driven IK uses
        // different FPS/TPS presentation targets without duplicating Abby.
        const stance=armed ?
            (firstPerson ? "armed_first_person_pistol" :
                "armed_third_person_pistol") : "unarmed";
        if(stance!==this.#stance) {
            this.#stance=stance;
            Logger.info("[Character] stance="+stance);
        }
        const {gait,state}=sample;
        const label=Endorphin.animationLabel(state,definition.states);
        const gaitLabel=Endorphin.animationLabel(gait,definition.states);
        const reloadState=definition.states?.weaponReload;
        const reloadClip=reloading?this.#animations.get(reloadState):null;
        if(reloadClip && !this.#weaponReloadActive)
            Logger.info("[engine.character] body weapon reload: "+reloadState);
        this.#weaponReloadActive=Boolean(reloadClip);
        const stateClip=this.#animations.get(label);
        const directional=state===gait
            ? this.#directionalClip(gait,sample.travelHeading??sample.heading,
                heading,definition.states) : null;
        const selected=reloadClip ?? this.#lookTurn?.clip ?? directional ?? stateClip ??
            this.#animations.get(gaitLabel) ??
            this.#animations.get(Endorphin.animationLabel("idle",definition.states));
        const clip=selected?selected.source+"@"+selected.clip:"";
        let playbackRate=this.#lookTurn?.clip===selected?(this.#lookTurn.rate??1):
            (reloadClip || (stateClip && state!==gait))?1:
            sample.playbackRate;
        if(!reloadClip && !this.#lookTurn && directional===selected && gait==="sprint") {
            const tuning=definition.locomotion??{};
            playbackRate=Math.max(.32,
                Math.min(tuning.maxPlaybackRate??1.5,sample.speed/Math.max(tuning.runSpeed??2.95,.1)));
        }
        // An authored turn transition must retain one immutable playback
        // clock even if an intermediate movement-state update momentarily
        // changes its ownership. Variable sprint rates otherwise repeatedly
        // restart the same 90/180 degree clip mid-footstep.
        const authoredTurn=this.#turnClips.find(candidate=>
            candidate.source===selected?.source && candidate.clip===selected?.clip);
        if(authoredTurn?.name.startsWith("turn_move_"))
            playbackRate=Math.min(2.25,Math.max(1,authoredTurn.turn.finish/.80));
        // An authored character may opt into true native 2D BlendSpace.
        // JavaScript supplies the velocity axes; C++ blends keyed YCD poses
        // and performs swing-foot stride correction. Turns, reloads and
        // airborne states retain their authored action clips.
        const graph=definition.resources?.locomotionGraph;
        const graphAllowed=Boolean(dt>0 && graph && !reloadClip && !this.#lookTurn &&
            !sample.airborne && state===gait);
        const visualId=this.#instance.root.index;
        if(graphAllowed) {
            if(!this.#graphEnabled || this.#graphReference!==graph) {
                Scene.setAnimationGraph(visualId,graph);
                this.#graphEnabled=true;
                this.#graphReference=graph;
            }
            const angle=PlayerCharacterVisual.#wrap(
                (sample.travelHeading??sample.heading)-heading);
            Scene.setAnimationGraphParameter(visualId,"localX",
                sample.speed*Math.sin(angle));
            Scene.setAnimationGraphParameter(visualId,"localZ",
                sample.speed*Math.cos(angle));
            this.#activeBodyClip="";
            return;
        }
        if(this.#graphEnabled) {
            Scene.setAnimationGraph(visualId,"");
            this.#graphEnabled=false;
            this.#graphReference="";
        }
        // Updating speed on the same clip retains its gait phase.
        if(clip && (clip!==this.#activeBodyClip ||
                    Math.abs(playbackRate-this.#activePlaybackRate)>0.03)) {
            try {
                // Native currently returns null for successful setAnimation,
                // but an explicit false is a rejected provider request.
                const accepted=Scene.playAnimation(
                    this.#instance.root.index,clip,playbackRate);
                if(accepted===false)
                    throw new Error("Native animation request rejected");
                if(this.#lookTurn?.clip===selected)
                    this.#lookTurn.playing=true;
                this.#activeBodyClip=clip;
                this.#activePlaybackRate=playbackRate;
            } catch(error) {
                if(this.#lookTurn?.clip!==selected)throw error;
                this.#lookTurn=null;
                Logger.warn("[engine.character] turn-in-place unavailable: "+String(error));
            }
        }
    }

    start() {
        this.#eventScope?.dispose();
        this.#eventScope=Events.scope();
        this.#eventScope.on("character.action",event=>{
            if(String(event.pawn)===String(this.#pawnId))
                this.#motion?.react(event);
        });
        this.#update();
    }
    update(dt) {
        if(!Player.paused && Number.isFinite(dt) && dt>=0 && dt<=0.5)
            this.#update(dt);
    }
    stop() {
        this.#eventScope?.dispose();
        this.#eventScope=null;
        this.#weaponReloadActive=false;
        this.#clearLook();
        if(this.#instance) {
            if(this.#instance.alive)
                Scene.setVisualMode(this.#instance.root.index,"world");
            if(this.#ownsInstance)this.#instance.destroy();
        }
        if(this.#graphEnabled && this.#instance?.alive)
            Scene.setAnimationGraph(this.#instance.root.index,"");
        this.#graphEnabled=false;
        this.#graphReference="";
        this.#instance=null;
        this.#currentPrefab="";
        this.#ownsInstance=false;
        this.#inheritsPawnPose=false;
        this.#previousYaw=null;
        this.#mode="";
        this.#motion=null;
        this.#pawnId=null;
        this.#animations.clear();
        this.#turnClips=[];
        this.#lookTurn=null;
        this.#idleGroundedSeconds=0;
        this.#activeBodyClip="";
        this.#activePlaybackRate=1;
        this.#stance="";
    }
    onDestroy() {
        // Also handles a failed start before the native "stop" event.
        this.stop();
    }
}
    // Engine-owned hit damage for explicitly registered actors. Do not key
    // damage to recyclable scene indices: always validate their stable IDs.
    class WeaponDamage {
        static #actors=new Map();
        static #maxActors=2048;
        static #point(p) {return p && [p.x,p.y,p.z].every(Number.isFinite);}
        static #valid(id,index) {
            const record=Scene.get(index);
            return record && String(record.id)===id?record:null;
        }
        static register({id,index,health=100,maxHealth=health,
                         armor=0,maxArmor=armor,absorption=.6,
                         team=null,invulnerable=false,
                         onDamage=null,onDeath=null}={}) {
            if(typeof id!=="string" || !/^[0-9]{1,20}$/.test(id) ||
               !Number.isSafeInteger(index) || index<0 ||
               ![health,maxHealth,armor,maxArmor,absorption].every(Number.isFinite) ||
               health<0 || maxHealth<=0 || health>maxHealth ||
               armor<0 || maxArmor<0 || armor>maxArmor ||
               absorption<0 || absorption>1 ||
               (team!==null && (typeof team!=="string" || team.length>64)) ||
               typeof invulnerable!=="boolean" ||
               (onDamage!==null && typeof onDamage!=="function") ||
               (onDeath!==null && typeof onDeath!=="function"))
                throw new TypeError("Invalid WeaponDamage actor descriptor");
            if(!WeaponDamage.#valid(id,index))
                throw new Error("WeaponDamage requires a live stable scene ID");
            if(WeaponDamage.#actors.has(id))
                throw new Error("Damage actor already registered: "+id);
            if(WeaponDamage.#actors.size>=WeaponDamage.#maxActors)
                throw new RangeError("WeaponDamage registry is full");
            const record={id,index,health,maxHealth,armor,maxArmor,
                absorption,team,invulnerable,onDamage,onDeath,
                recent:new Set(),dead:health===0};
            WeaponDamage.#actors.set(id,record);
            return WeaponDamage.state(id);
        }
        static unregister(id) {return WeaponDamage.#actors.delete(id);}
        static clear() {WeaponDamage.#actors.clear();}
        static state(id) {
            const r=WeaponDamage.#actors.get(id);
            if(!r || !WeaponDamage.#valid(id,r.index))return null;
            return Object.freeze({id:r.id,index:r.index,health:r.health,
                maxHealth:r.maxHealth,armor:r.armor,maxArmor:r.maxArmor,
                absorption:r.absorption,team:r.team,dead:r.dead,
                invulnerable:r.invulnerable});
        }
        static targets() {
            const result=[];
            for(const id of WeaponDamage.#actors.keys()) {
                const state=WeaponDamage.state(id);
                if(state)result.push(state);
            }
            return Object.freeze(result);
        }
        static apply({targetIndex,damage,sourceId=null,bypassArmor=0,
                      friendlyFire=false,shotId=null}={}) {
            if(!Number.isSafeInteger(targetIndex) || targetIndex<0 ||
               !Number.isFinite(damage) || damage<0 || damage>1000000 ||
               !Number.isFinite(bypassArmor) || bypassArmor<0 ||
               bypassArmor>1 || typeof friendlyFire!=="boolean" ||
               (sourceId!==null && typeof sourceId!=="string") ||
               (shotId!==null && (typeof shotId!=="string" ||
                                   shotId.length>128)))
                throw new TypeError("Invalid WeaponDamage hit");
            const actor=Scene.get(targetIndex);
            const r=actor?WeaponDamage.#actors.get(String(actor.id)):null;
            if(!r || r.index!==targetIndex ||
               !WeaponDamage.#valid(r.id,targetIndex))return null;
            if(shotId!==null && r.recent.has(shotId))
                return Object.freeze({applied:false,reason:"duplicate",
                    target:WeaponDamage.state(r.id)});
            if(shotId!==null) {
                if(r.recent.size>=128)r.recent.delete(r.recent.values().next().value);
                r.recent.add(shotId);
            }
            const source=sourceId?WeaponDamage.#actors.get(sourceId):null;
            if(r.dead || r.invulnerable ||
               (!friendlyFire && source &&
                (source.id===r.id ||
                 (source.team!==null && source.team===r.team))))
                return Object.freeze({applied:false,reason:r.dead?"dead":
                    r.invulnerable?"invulnerable":"friendly",
                    target:WeaponDamage.state(r.id)});
            const beforeHealth=r.health,beforeArmor=r.armor;
            const protectedDamage=damage*(1-bypassArmor);
            const armorLoss=Math.min(r.armor,protectedDamage*r.absorption);
            const healthLoss=Math.min(r.health,
                Math.max(0,damage-armorLoss));
            r.armor=Math.max(0,r.armor-armorLoss);
            r.health=Math.max(0,r.health-healthLoss);
            const fatal=!r.dead && r.health===0;
            if(fatal)r.dead=true;
            const result=Object.freeze({
                applied:true,damage,healthDamage:healthLoss,
                armorDamage:armorLoss,beforeHealth,beforeArmor,
                killed:fatal,target:WeaponDamage.state(r.id)});
            if(r.onDamage) {
                try{r.onDamage(result);}
                catch(e){Logger.warn("[engine.weapon] Damage callback: "+String(e));}
            }
            if(fatal && r.onDeath) {
                try{r.onDeath(result);}
                catch(e){Logger.warn("[engine.weapon] Death callback: "+String(e));}
            }
            return result;
        }
        static restore({id,health,armor}={}) {
            const r=WeaponDamage.#actors.get(id);
            if(!r || !WeaponDamage.#valid(id,r.index))
                throw new Error("Cannot restore stale damage actor");
            if(![health,armor].every(Number.isFinite) ||
               health<0 || health>r.maxHealth ||
               armor<0 || armor>r.maxArmor)
                throw new RangeError("Invalid damage save values");
            r.health=health;r.armor=armor;r.dead=health===0;
            r.recent.clear();
            return WeaponDamage.state(id);
        }
    }
    // Real collision/LOS-aware radial damage, not a VFX-only explosion.
    // The caller must provide a genuine native projectile/contact trigger.
    class WeaponExplosions {
        static detonate({position,radius,damage,minimumDamage=0,
                         sourceId=null,shotId=null,bypassArmor=0,
                         impulse=0,occlusion=true,emitVfx=true}={}) {
            const point=p=>p && [p.x,p.y,p.z].every(Number.isFinite);
            if(!point(position) || !Number.isFinite(radius) ||
               radius<=0 || radius>100 ||
               !Number.isFinite(damage) || damage<0 || damage>1000000 ||
               !Number.isFinite(minimumDamage) ||
               minimumDamage<0 || minimumDamage>damage ||
               !Number.isFinite(bypassArmor) ||
               bypassArmor<0 || bypassArmor>1 ||
               !Number.isFinite(impulse) || impulse<0 || impulse>100000 ||
               typeof occlusion!=="boolean" || typeof emitVfx!=="boolean" ||
               (sourceId!==null && typeof sourceId!=="string") ||
               (shotId!==null && typeof shotId!=="string"))
                throw new TypeError("Invalid weapon explosion parameters");
            if(occlusion && typeof Collision?.raycast!=="function")
                throw new Error("Explosion needs native line-of-sight query");
            const found=[];
            // Only actors opting in to health/armor participate in damage.
            // Prevent unlimited scene scans, sort by stable ID for replay.
            for(const actor of WeaponDamage.targets()) {
                if(actor.dead)continue;
                const scene=Scene.get(actor.index);
                if(!scene || !point(scene.position))continue;
                const dx=scene.position.x-position.x;
                const dy=scene.position.y-position.y;
                const dz=scene.position.z-position.z;
                const dist=Math.hypot(dx,dy,dz);
                if(dist>radius)continue;
                if(occlusion && dist>.005) {
                    const obstruction=Collision.raycast(position,scene.position);
                    if(obstruction && obstruction.index!==actor.index)continue;
                }
                found.push({actor,dist,vector:{x:dx,y:dy,z:dz}});
            }
            found.sort((a,b)=>a.actor.id.localeCompare(b.actor.id));
            const outcomes=[];
            for(const {actor,dist,vector} of found) {
                const fraction=Math.min(1,dist/radius);
                const amount=damage+(minimumDamage-damage)*fraction;
                const result=WeaponDamage.apply({
                    targetIndex:actor.index,damage:amount,sourceId,
                    bypassArmor,shotId:shotId===null?null:shotId+":"+actor.id
                });
                if(!result?.applied)continue;
                if(impulse>0 && dist>.005) {
                    try {
                        const mass=Scene.get(actor.index)?.mass;
                        if(Number(mass)>0)Physics.applyImpulse(actor.index,{
                            x:vector.x/dist*impulse*(1-fraction),
                            y:vector.y/dist*impulse*(1-fraction),
                            z:vector.z/dist*impulse*(1-fraction)
                        });
                    }catch(e){Logger.warn("[engine.weapon] Blast impulse: "+String(e));}
                }
                outcomes.push(Object.freeze({
                    id:actor.id,distance:dist,damage:amount,
                    healthDamage:result.healthDamage,
                    armorDamage:result.armorDamage,killed:result.killed
                }));
            }
            if(emitVfx) {
                try {VFX.explosions.emit({
                    position,radius:Math.min(radius,30),
                    intensity:Math.min(5,Math.max(.05,damage/100))
                });}
                catch(e){Logger.warn("[engine.weapon] Explosion VFX: "+String(e));}
            }
            return Object.freeze({position:Object.freeze({...position}),
                radius,hits:Object.freeze(outcomes)});
        }
    }
    // GPU-optional weapon accessory bridge. Never fake a camera-space laser
    // or claim native lighting if the selected renderer has no provider.
    class WeaponAccessories {
        static #provider=null;
        static #active=new Map();
        static #point(p) {return !!p && [p.x,p.y,p.z].every(Number.isFinite);}
        static supports(kind) {
            if(!["laser","flashlight","optic","thermal"].includes(kind))
                throw new RangeError("Invalid accessory kind");
            return typeof WeaponAccessories.#provider?.[kind]==="function";
        }
        static provide(adapter) {
            if(WeaponAccessories.#provider)
                throw new Error("Accessory provider already installed");
            if(!adapter || typeof adapter.clear!=="function")
                throw new TypeError("Accessory provider requires clear(key)");
            for(const kind of ["laser","flashlight","optic","thermal"])
                if(adapter[kind]!==undefined && typeof adapter[kind]!=="function")
                    throw new TypeError("Invalid accessory provider method: "+kind);
            WeaponAccessories.#provider=adapter;
            return Object.freeze({dispose() {
                if(WeaponAccessories.#provider!==adapter)return false;
                for(const key of WeaponAccessories.#active.keys())
                    try{adapter.clear(key);}catch(e) {
                        Logger.warn("[engine.weapon] Accessory cleanup: "+String(e));
                    }
                WeaponAccessories.#active.clear();
                WeaponAccessories.#provider=null;
                return true;
            }});
        }
        static traceLaser({weaponIndex,originLocal={x:0,y:0,z:0},
                           directionLocal={x:0,y:0,z:1},
                           range=100,ignoreIndex=-1}={}) {
            if(!Number.isSafeInteger(weaponIndex)||weaponIndex<0 ||
               !WeaponAccessories.#point(originLocal) ||
               !WeaponAccessories.#point(directionLocal) ||
               !Number.isSafeInteger(ignoreIndex)||ignoreIndex< -1 ||
               !Number.isFinite(range)||range<=0||range>2000)
                throw new TypeError("Invalid laser trace");
            const length=Math.hypot(directionLocal.x,directionLocal.y,
                directionLocal.z);
            if(length<1e-6)throw new RangeError("Zero laser direction");
            const from=Scene.attachmentPoint(weaponIndex,originLocal);
            const ahead=Scene.attachmentPoint(weaponIndex,{
                x:originLocal.x+directionLocal.x/length*.1,
                y:originLocal.y+directionLocal.y/length*.1,
                z:originLocal.z+directionLocal.z/length*.1});
            if(!WeaponAccessories.#point(from) ||
               !WeaponAccessories.#point(ahead))return null;
            const lengthWorld=Math.hypot(ahead.x-from.x,
                ahead.y-from.y,ahead.z-from.z);
            if(lengthWorld<1e-6)return null;
            const forward={x:(ahead.x-from.x)/lengthWorld,
                y:(ahead.y-from.y)/lengthWorld,
                z:(ahead.z-from.z)/lengthWorld};
            const end={x:from.x+forward.x*range,
                y:from.y+forward.y*range,z:from.z+forward.z*range};
            const hit=Collision.raycast(from,end,ignoreIndex);
            const fraction=hit && Number.isFinite(hit.fraction)?
                Math.max(0,Math.min(1,hit.fraction)):1;
            const position={x:from.x+(end.x-from.x)*fraction,
                y:from.y+(end.y-from.y)*fraction,
                z:from.z+(end.z-from.z)*fraction};
            return Object.freeze({origin:Object.freeze({...from}),
                direction:Object.freeze(forward),
                position:Object.freeze(position),
                hitIndex:hit?.index??-1,
                normal:WeaponAccessories.#point(hit?.normal)?
                    Object.freeze({...hit.normal}):null,
                distance:fraction*range,hasHit:hit!=null});
        }
        static update({ownerId,weaponIndex,components=[],ignoreIndex=-1}={}) {
            if(typeof ownerId!=="string"||!ownerId ||
               !Number.isSafeInteger(weaponIndex)||weaponIndex<0 ||
               !Array.isArray(components)||components.length>32)
                throw new TypeError("Invalid accessory request");
            const provider=WeaponAccessories.#provider;
            if(!provider)return Object.freeze({supported:false,updated:0});
            const seen=new Set();let updated=0;
            for(const entry of components) {
                if(!entry.active)continue;
                const effect=Weapon.component(entry.id)?.effect;
                const kind=effect?.kind;
                if(!["laser","flashlight","optic","thermal"].includes(kind) ||
                   typeof provider[kind]!=="function")continue;
                const key=ownerId+":"+weaponIndex+":"+entry.slot;
                let pose=null;
                try {
                    if(kind==="laser") {
                        pose=WeaponAccessories.traceLaser({
                            weaponIndex,
                            originLocal:effect.originLocal,
                            directionLocal:effect.directionLocal,
                            range:effect.range??100,ignoreIndex});
                    }else if(kind==="flashlight") {
                        const origin=effect.originLocal??{x:0,y:0,z:0};
                        const from=Scene.attachmentPoint(weaponIndex,origin);
                        const to=Scene.attachmentPoint(weaponIndex,{
                            x:origin.x,y:origin.y,z:origin.z+.1});
                        if(WeaponAccessories.#point(from) &&
                           WeaponAccessories.#point(to)) {
                            const n=Math.hypot(to.x-from.x,to.y-from.y,to.z-from.z);
                            if(n>.00001)pose={origin:from,direction:{
                                x:(to.x-from.x)/n,y:(to.y-from.y)/n,
                                z:(to.z-from.z)/n}};
                        }
                    }else pose={};
                    if(pose===null)continue;
                    provider[kind]({key,ownerId,weaponIndex,
                        slot:entry.slot,config:effect,pose});
                    seen.add(key);
                    WeaponAccessories.#active.set(key,ownerId);
                    ++updated;
                } catch(e) {
                    Logger.warn("[engine.weapon] Accessory provider "+kind+
                        ": "+String(e));
                }
            }
            for(const [key,owner] of WeaponAccessories.#active)
                if(owner===ownerId && !seen.has(key)) {
                    try{provider.clear(key);}
                    catch(e){Logger.warn("[engine.weapon] Clear accessory: "+String(e));}
                    WeaponAccessories.#active.delete(key);
                }
            return Object.freeze({supported:true,updated});
        }
        static release(ownerId) {
            const provider=WeaponAccessories.#provider;
            for(const [key,owner] of WeaponAccessories.#active) {
                if(owner!==ownerId)continue;
                if(provider)try{provider.clear(key);}
                catch(e){Logger.warn("[engine.weapon] Clear accessory: "+String(e));}
                WeaponAccessories.#active.delete(key);
            }
        }
    }
    // Real Jolt contact-driven explosive projectile lifecycle. One native
    // dispatcher, bounded active records, stable-ID anti-reuse and cleanup.
    class WeaponProjectileContacts {
        static #active=new Map();
        static #unsubscribe=null;
        static #stop=null;
        static #expire(record) {
            WeaponProjectileContacts.#active.delete(record.index);
            // Never delete a new actor that reuses the expired entity index.
            if(String(Scene.get(record.index)?.id)!==record.id)return;
            try {
                if(record.provider.despawn(record.index)===false)
                    Logger.warn("[engine.weapon] Projectile despawn rejected");
            } catch(e) {
                Logger.warn("[engine.weapon] Projectile despawn: "+String(e));
            }
        }
        static #contacts(events,dt) {
            for(const [index,record] of WeaponProjectileContacts.#active) {
                record.age+=Number.isFinite(dt)&&dt>0?dt:0;
                const scene=Scene.get(index);
                if(!scene || String(scene.id)!==record.id ||
                   record.age>=record.archetype.lifetime)
                    WeaponProjectileContacts.#expire(record);
            }
            for(const event of events) {
                if(event.phase!==0 || event.response!==2)continue;
                for(const index of new Set([event.first,event.second])) {
                    const record=WeaponProjectileContacts.#active.get(index);
                    if(!record)continue;
                    const actor=Scene.get(index);
                    WeaponProjectileContacts.#active.delete(index);
                    if(actor && String(actor.id)===record.id &&
                       actor.position &&
                       [actor.position.x,actor.position.y,actor.position.z]
                           .every(Number.isFinite)) {
                        try {
                            WeaponExplosions.detonate({
                                position:actor.position,
                                radius:record.archetype.blastRadius,
                                damage:record.archetype.damage,
                                minimumDamage:record.archetype.minimumDamage,
                                impulse:record.archetype.blastImpulse,
                                sourceId:record.sourceId,
                                shotId:"projectile:"+record.id
                            });
                        }catch(e) {
                            Logger.warn("[engine.weapon] Projectile blast: "+String(e));
                        }
                    }
                    WeaponProjectileContacts.#expire(record);
                }
            }
            if(WeaponProjectileContacts.#active.size===0)
                WeaponProjectileContacts.#disconnect();
        }
        static #disconnect() {
            const fn=WeaponProjectileContacts.#unsubscribe;
            const stop=WeaponProjectileContacts.#stop;
            WeaponProjectileContacts.#unsubscribe=null;
            WeaponProjectileContacts.#stop=null;
            if(fn)fn();
            if(stop)stop();
        }
        static track({index,archetype,provider,ownerIndex}={}) {
            if(!Number.isSafeInteger(index)||index<0 ||
               !archetype || archetype.kind!=="explosive" ||
               !Number.isFinite(archetype.blastRadius) ||
               archetype.blastRadius<=0 ||
               typeof provider?.despawn!=="function")
                throw new Error("Explosive projectiles require native despawn and blast contract");
            const actor=Scene.get(index);
            if(!actor || typeof actor.id!=="string" ||
               WeaponProjectileContacts.#active.has(index))
                throw new Error("Explosive projectile must have a unique scene identity");
            if(WeaponProjectileContacts.#active.size>=256)
                throw new RangeError("Explosive projectile budget reached");
            if(!WeaponProjectileContacts.#unsubscribe) {
                WeaponProjectileContacts.#unsubscribe=Physics.onContacts(
                    (events,dt)=>WeaponProjectileContacts.#contacts(events,dt));
                if(typeof Events!=="undefined")
                    WeaponProjectileContacts.#stop=Events.on("stop",()=>
                        WeaponProjectileContacts.clear());
            }
            const source=ownerIndex>=0?Scene.get(ownerIndex):null;
            WeaponProjectileContacts.#active.set(index,{
                index,id:actor.id,archetype,sourceId:source?.id??null,
                provider,age:0});
            return true;
        }
        static clear(provider=null) {
            for(const record of [...WeaponProjectileContacts.#active.values()])
                if(provider===null || record.provider===provider)
                    WeaponProjectileContacts.#expire(record);
            if(WeaponProjectileContacts.#active.size===0)
                WeaponProjectileContacts.#disconnect();
        }
        static get activeCount() {return WeaponProjectileContacts.#active.size;}
    }
    // Native-physics projectile adapter. No simulated JS projectile fallback.
    class WeaponProjectiles {
        static #types=new Map();
        static #provider=null;
        static register(id,{kind="ballistic",speed=100,gravity=9.81,
                            lifetime=10,radius=.025,damage=0,
                            blastRadius=0,blastImpulse=0,minimumDamage=0}={}) {
            if(typeof id!=="string" ||
               !/^[A-Za-z][A-Za-z0-9_.-]{0,95}$/.test(id) ||
               WeaponProjectiles.#types.has(id))
                throw new TypeError("Invalid projectile id");
            if(!["ballistic","explosive","thrown"].includes(kind) ||
               ![speed,gravity,lifetime,radius,damage].every(Number.isFinite) ||
               speed<=0 || gravity<0 || lifetime<=0 || radius<=0 || damage<0 ||
                ![blastRadius,blastImpulse,minimumDamage].every(Number.isFinite) ||
                blastRadius<0 || blastRadius>100 || blastImpulse<0 ||
                blastImpulse>100000 || minimumDamage<0 || minimumDamage>damage ||
                (blastRadius>0 && kind!=="explosive"))
                throw new RangeError("Invalid projectile data");
            const data=Object.freeze({id,kind,speed,gravity,lifetime,radius,
                damage,blastRadius,blastImpulse,minimumDamage});
            WeaponProjectiles.#types.set(id,data);
            return data;
        }
        static get(id) {return WeaponProjectiles.#types.get(id)??null;}
        static list() {return Object.freeze([...WeaponProjectiles.#types.keys()]);}
        static unregister(id) {return WeaponProjectiles.#types.delete(id);}
        static provide(adapter) {
            if(WeaponProjectiles.#provider)
                throw new Error("Projectile provider already installed");
            if(!adapter || typeof adapter.spawn!=="function")
                throw new TypeError("Native projectile provider needs spawn");
            WeaponProjectiles.#provider=adapter;
            return Object.freeze({dispose() {
                if(WeaponProjectiles.#provider!==adapter)return false;
                WeaponProjectileContacts.clear(adapter);
                WeaponProjectiles.#provider=null;
                return true;
            }});
        }
        static available(id) {
            const type=WeaponProjectiles.get(id);
            const provider=WeaponProjectiles.#provider;
            return Boolean(type && provider &&
                (typeof provider.supports!=="function" ||
                 provider.supports(type.kind,type.id)));
        }
        static launch({type,weaponIndex,muzzleLocal,
                       barrelAxisLocal={x:0,y:0,z:1},
                       ejectionLocal=null,ownerIndex=-1,
                       aimDirection=null}={}) {
            if(!WeaponProjectiles.available(type))
                throw new Error("Native projectile provider unavailable: "+type);
            const point=p=>p && [p.x,p.y,p.z].every(Number.isFinite);
            const unit=v=>{
                if(!point(v))throw new TypeError("Invalid projectile direction");
                const n=Math.hypot(v.x,v.y,v.z);
                if(n<1e-6)throw new RangeError("Zero projectile direction");
                return {x:v.x/n,y:v.y/n,z:v.z/n};
            };
            if(!Number.isSafeInteger(weaponIndex)||weaponIndex<0 ||
               !Number.isSafeInteger(ownerIndex)||ownerIndex< -1 ||
               !point(muzzleLocal))
                throw new TypeError("Invalid projectile weapon socket");
            const axis=unit(barrelAxisLocal);
            const muzzle=Scene.attachmentPoint(weaponIndex,muzzleLocal);
            const ahead=Scene.attachmentPoint(weaponIndex,{
                x:muzzleLocal.x+axis.x*.1,
                y:muzzleLocal.y+axis.y*.1,
                z:muzzleLocal.z+axis.z*.1
            });
            if(!point(muzzle)||!point(ahead))
                throw new Error("Native muzzle frame unavailable");
            const barrel=unit({x:ahead.x-muzzle.x,
                y:ahead.y-muzzle.y,z:ahead.z-muzzle.z});
            const direction=aimDirection?unit(aimDirection):barrel;
            const eject=ejectionLocal?
                Scene.attachmentPoint(weaponIndex,ejectionLocal):null;
            if(ejectionLocal && !point(eject))
                throw new Error("Native casing socket unavailable");
            const x=eject?Scene.attachmentPoint(weaponIndex,{
                x:ejectionLocal.x+.1,y:ejectionLocal.y,z:ejectionLocal.z}):null;
            const y=eject?Scene.attachmentPoint(weaponIndex,{
                x:ejectionLocal.x,y:ejectionLocal.y+.1,z:ejectionLocal.z}):null;
            if(eject&&(!point(x)||!point(y)))
                throw new Error("Native ejection basis unavailable");
            const casing=eject?{origin:eject,
                right:unit({x:x.x-eject.x,y:x.y-eject.y,z:x.z-eject.z}),
                up:unit({x:y.x-eject.x,y:y.y-eject.y,z:y.z-eject.z})}:null;
            const request=Object.freeze({
                archetype:WeaponProjectiles.get(type),weaponIndex,ownerIndex,
                origin:Object.freeze({...muzzle}),direction:Object.freeze({...direction})
            });
            if(request.archetype.blastRadius>0 &&
               (typeof Physics?.onContacts!=="function" ||
                typeof WeaponProjectiles.#provider.despawn!=="function"))
                throw new Error("Native explosive projectile needs collision and despawn provider");
            const projectile=WeaponProjectiles.#provider.spawn(request);
            const index=projectile?.entityIndex;
            // A provider must prove that it created an actual physical
            // scene actor, not merely return an arbitrary success flag.
            const actor=Number.isSafeInteger(index) && index>=0?
                Scene.get(index):null;
            if(!actor || !Number.isFinite(actor.mass) || actor.mass<=0)
                throw new Error("Projectile provider did not create a physics actor");
            if(request.archetype.blastRadius>0) {
                try {
                    WeaponProjectileContacts.track({index,provider:WeaponProjectiles.#provider,
                        archetype:request.archetype,ownerIndex});
                }catch(error) {
                    try{WeaponProjectiles.#provider.despawn(index);}
                    catch(cleanup) {
                        Logger.warn("[engine.weapon] Failed projectile cleanup: "+
                            String(cleanup));
                    }
                    throw error;
                }
            }
            return Object.freeze({muzzle,barrelDirection:barrel,
                direction,hit:null,blocked:false,casing,projectile});
        }
    }
    // Internal profile validation shared by initial equip and live updates.
    // This class owns no entities, effects or controller state.
    class WeaponProfileValidation {
        static #positiveStats = Object.freeze([
            "magazineSize","roundsPerSecond","reloadSeconds","range","sweepRadius"
        ]);
        static #combatStats = Object.freeze([
            "damage","minimumDamage","accuracyDegrees","aimAccuracyDegrees",
            "damageFalloffStart","damageFalloffEnd"
        ]);
        static #updatedCombatStats = Object.freeze([
            ...WeaponProfileValidation.#combatStats,"burstCooldownSeconds"
        ]);

        static #validatePositiveStats(cfg, message) {
            for(const key of WeaponProfileValidation.#positiveStats) {
                if(!Number.isFinite(cfg[key]) || cfg[key]<=0)
                    throw new RangeError(message+key);
            }
        }

        static #validateOptionalStats(cfg, keys, message) {
            for(const key of keys) {
                if(cfg[key]!==undefined &&
                   (!Number.isFinite(cfg[key]) || cfg[key]<0))
                    throw new RangeError(message+key);
            }
        }

        static #invalidCombatStats(cfg, updating) {
            return (cfg.damage??0)>1000000 ||
                (cfg.minimumDamage??0)>(cfg.damage??0) ||
                (cfg.accuracyDegrees??0)>20 ||
                (cfg.aimAccuracyDegrees??0)>(cfg.accuracyDegrees??0) ||
                (updating && (cfg.burstCooldownSeconds??0)>30) ||
                (cfg.damageFalloffStart!==undefined &&
                 cfg.damageFalloffStart>=cfg.range) ||
                (cfg.damageFalloffEnd!==undefined &&
                 (cfg.damageFalloffEnd>cfg.range ||
                  cfg.damageFalloffEnd<=(cfg.damageFalloffStart??0))) ||
                (updating && cfg.fireMode==="burst" &&
                 (!Number.isSafeInteger(cfg.burstSize??3) ||
                  (cfg.burstSize??3)<2 || (cfg.burstSize??3)>32));
        }

        static validateStart(cfg, requiresGrip = false) {
            WeaponProfileValidation.#validatePositiveStats(
                cfg,"Invalid weapon profile: ");
            if(!Number.isSafeInteger(cfg.magazineSize) ||
               !Number.isSafeInteger(cfg.reserveAmmo) || cfg.reserveAmmo<0 ||
               !["semi","auto","burst"].includes(cfg.fireMode??"semi") ||
               (cfg.fireMode==="burst" &&
                (!Number.isSafeInteger(cfg.burstSize??3) ||
                 (cfg.burstSize??3)<2 || (cfg.burstSize??3)>32)) ||
               (cfg.initialAmmo!==undefined &&
                (!Number.isSafeInteger(cfg.initialAmmo) ||
                 cfg.initialAmmo<0 || cfg.initialAmmo>cfg.magazineSize)))
                throw new RangeError("Weapon magazine, reserve or fireMode invalid");
            if(typeof cfg.prefab!=="string" || !cfg.prefab ||
               (requiresGrip && !cfg.grip?.bone) ||
               !cfg.muzzleLocal)
                throw new TypeError("Weapon profile requires prefab, muzzleLocal and "+
                    "grip for attached weapons");
            WeaponProfileValidation.#validateOptionalStats(
                cfg,WeaponProfileValidation.#combatStats,
                "Invalid weapon profile: ");
            if(WeaponProfileValidation.#invalidCombatStats(cfg,false))
                throw new RangeError("Invalid weapon combat statistics");
            if(!["timer","notify"].includes(cfg.reloadCommit??"timer"))
                throw new RangeError("Invalid reload commit mode");
            if(cfg.burstCooldownSeconds!==undefined &&
               (!Number.isFinite(cfg.burstCooldownSeconds) ||
                cfg.burstCooldownSeconds<0 ||
                cfg.burstCooldownSeconds>30))
                throw new RangeError("Invalid weapon burst cooldown");
        }

        static validateUpdate(cfg) {
            WeaponProfileValidation.#validatePositiveStats(
                cfg,"Invalid updated weapon stat: ");
            if(!Number.isSafeInteger(cfg.magazineSize) ||
               cfg.magazineSize>10000 ||
               !Number.isSafeInteger(cfg.initialAmmo) ||
               cfg.initialAmmo<0 || cfg.initialAmmo>cfg.magazineSize ||
               !Number.isSafeInteger(cfg.reserveAmmo) || cfg.reserveAmmo<0 ||
               !["semi","auto","burst"].includes(cfg.fireMode??"semi"))
                throw new RangeError("Invalid reconfigured weapon ammunition");
            WeaponProfileValidation.#validateOptionalStats(
                cfg,WeaponProfileValidation.#updatedCombatStats,
                "Invalid reconfigured weapon stat: ");
            if(WeaponProfileValidation.#invalidCombatStats(cfg,true))
                throw new RangeError("Invalid reconfigured combat statistics");
            if(!["timer","notify"].includes(cfg.reloadCommit??"timer"))
                throw new RangeError("Invalid reconfigured reload mode");
            if((cfg.fireGainScale??1)<0 ||
               !Number.isFinite(cfg.fireGainScale??1) ||
               (cfg.fireGainScale??1)>2)
                throw new RangeError("Invalid reconfigured fire gain");
        }
    }
    // duplicate firing cadence, YCD playback, recoil, VFX or brass spawning.
    class WeaponController extends Script {
        static #activePlayer=null;
        static get activePlayer() {
            const controller=WeaponController.#activePlayer;
            return controller?.equipped?controller:null;
        }
        #profileProvider;
        #holderProvider;
        #controlsProvider;
        #aimProvider;
        #playerDriven;
        #onHit;
        #weapon=null;
        #profile=null;
        #ammo=0;
        #reserve=0;
        #cooldown=0;
        #reloadRemaining=0;
        #reloadNotifyWaiting=false;
        #reloadNotifyAge=0;
        #animationNotifyRelease=null;
        #clipRemaining=0;
        #activeClip="";
        #attachedParent=-1;
        #attachmentMode="";
        #lastReload=false;
        #lastTrigger=false;
        #burstRemaining=0;
        #burstLockRemaining=0;
        #serial=0;
        #burstIndex=-1;
        #sinceShot=100;
        #missingSocketWarnings=0;
        #status="UNEQUIPPED";
        #hudView=null;
        #hudSignature="";

        constructor({profile=null,holder=null,controls=null,aim=null,onHit=null,
                     playerDriven=null}={}) {
            super();
            for(const [label,callback] of Object.entries({
                profile,holder,controls,aim,onHit
            })) {
                if(callback!==null && typeof callback!=="function")
                    throw new TypeError("WeaponController "+label+" must be a function");
            }
            this.#profileProvider=profile??(()=>Player.config?.weapon);
            this.#holderProvider=holder;
            this.#controlsProvider=controls;
            this.#aimProvider=aim;
            if(playerDriven!==null && typeof playerDriven!=="boolean")
                throw new TypeError("WeaponController playerDriven must be boolean");
            this.#playerDriven=playerDriven??(profile===null && controls===null);
            this.#onHit=onHit;
        }

        get equipped() { return Boolean(this.#weapon?.alive); }
        get ammo() { return this.#ammo; }
        get reserveAmmo() { return this.#reserve; }
        get reloading() {
            return this.#reloadRemaining>0 || this.#reloadNotifyWaiting;
        }
        get status() { return this.#status; }
        get weaponIndex() { return this.equipped?this.#weapon.root.index:-1; }

        #cue(name,variation=0,gain=1) {
            if(!this.#profile?.audio)return 0;
            const clip=name==="fire_body"?
                (this.#profile.fireCue??name):name;
            const volume=name==="fire_body"?
                gain*(this.#profile.fireGainScale??1):gain;
            try {return Audio.play({asset:this.#profile.audio,clip,variation,
                gain:volume});}
            catch(error) {
                Logger.warn("[engine.weapon] NAC "+name+": "+String(error));
                return 0;
            }
        }

        #animate(state,seconds=0) {
            const clips=this.#profile?.animations;
            if(!this.equipped || !clips?.dictionary || !clips[state])return false;
            const ref=clips.dictionary+"@"+clips[state];
            // Do not reset a one-frame idle clip on every update. A new
            // trigger still restarts p-fire so automatic fire stays animated.
            if(state==="idle" && this.#activeClip===ref)return true;
            try {
                Scene.playAnimation(this.weaponIndex,ref);
                this.#activeClip=ref;
                this.#clipRemaining=seconds;
                return true;
            } catch(error) {
                Logger.warn("[engine.weapon] YCD "+state+": "+String(error));
                return false;
            }
        }

        #hud() {
            const cfg=this.#profile;
            if(!cfg?.hudAsset)return;
            const signature=this.#ammo+":"+this.#reserve+":"+
                this.#status+":"+(this.reloading?"reload":"ready");
            if(signature===this.#hudSignature)return;
            this.#hudSignature=signature;
            try {
                if(!this.#hudView)
                    this.#hudView=UI.loadAsset(cfg.hudAsset,{
                        layer:cfg.hudLayer??"weapon"});
                this.#hudView.batch(()=>{
                    this.#hudView.setText("header",
                        String(cfg.displayName??"WEAPON").toUpperCase());
                    this.#hudView.setText("ammo",
                        String(this.#ammo).padStart(2,"0")+" / "+
                        String(this.#reserve).padStart(2,"0"));
                    this.#hudView.setText("state",
                        (this.reloading?"RELOADING":this.#status)+
                        (cfg.controlHint??(this.#playerDriven?
                          "   LMB FIRE  /  RMB AIM  /  R RELOAD":"")));
                });
                this.#hudView.mount();
            } catch(error) {
                Logger.warn("[engine.weapon] HUD: "+String(error));
            }
        }

        #follow() {
            if(!this.equipped || !this.#holderProvider)return;
            const holder=this.#holderProvider();
            const parent=holder?.alive?
                (holder.root?.index??holder.index??-1):-1;
            if(!Number.isSafeInteger(parent) || parent<0) {
                if(this.#attachedParent>=0) {
                    Scene.detachFromBone(this.weaponIndex);
                    this.#attachedParent=-1;
                    this.#attachmentMode="";
                }
                return;
            }
            // NPC attachments follow skeletal sockets, never the player's camera.
            const firstPerson=this.#playerDriven &&
                Camera.mode()==="first_person";
            // During reload, the pistol follows the actual animated wrist.
            // Source-keyed two-hand grips are in the same local space as
            // WeaponRight. In hip-fire the pistol must stay on that actual
            // socket; camera_forward would rotate it away from the fingers.
            // ADS remains camera aligned and uses two-wrist IK.
            const originalHip=firstPerson && !this.reloading &&
                this.#profile?.grip?.originalSourcePose===true &&
                !Input.mouseDown(1);
            const mode=firstPerson?(this.reloading?"fps_reload":
                originalHip?"fps_source":"fps"):"tps";
            if(parent===this.#attachedParent &&
               mode===this.#attachmentMode)return;
            if(this.#attachedParent>=0)
                Scene.detachFromBone(this.weaponIndex);
            const grip=this.#profile.grip;
            const authored=this.#profile.attachment;
            // Camera-forward establishes a new +Z view basis; the original
            // woman_base WeaponRight socket requires RY180 only in socket mode.
            const cameraAligned=mode==="fps";
            const bone=authored?.socket??grip.bone;
            const offset=authored?.positionOffset??grip.offset??{};
            const localRotation=cameraAligned?
                (authored?.adsRotationOffsetDegrees??
                 grip.firstPersonRotation??grip.rotation??{}):
                (authored?.rotationOffsetDegrees??grip.rotation??{});
            const presentation=this.#profile.presentation;
            const rotation={
                x:(localRotation.x??0)+(presentation?.pitchOffsetDegrees??0),
                y:(localRotation.y??0)+(presentation?.yawOffsetDegrees??0),
                z:(localRotation.z??0)+(presentation?.rollOffsetDegrees??0)
            };
            if(Object.values(rotation).some(v=>!Number.isFinite(v)||
               Math.abs(v)>360))
                throw new RangeError("Invalid weapon presentation rotation");
            if(authored?.socket && authored.socket!==grip.bone)
                throw new TypeError("Weapon grip and attachment socket mismatch");
            Scene.attachToBone(this.weaponIndex,parent,bone,offset,
                rotation,cameraAligned?"camera_forward":"socket");
            this.#attachedParent=parent;
            this.#attachmentMode=mode;
        }

        #recoil() {
            const r=this.#profile?.recoil??{};
            // Camera kick should not throw the iron sights off the target
            // as violently as an unaimed shot. All coefficients remain
            // weapon-authored; neither NPCs nor the renderer hardcode them.
            const ads=this.#playerDriven &&
                Camera.mode()==="first_person" && Input.mouseDown(1)?
                (r.aimDownSights??{}):{};
            // Deterministic multi-stage pattern, not per-shot random jitter.
            const pattern=r.shotPattern;
            const stage=Array.isArray(pattern)&&pattern.length?
                pattern[this.#burstIndex%pattern.length]:null;
            const pitchScale=stage?.pitchScale??1;
            const yawScale=stage?.yawScale??0;
            if(![pitchScale,yawScale].every(Number.isFinite) ||
               pitchScale<0 || pitchScale>3 || Math.abs(yawScale)>3)
                throw new RangeError("Invalid authored recoil pattern");
            const yawBase=ads.yawRadians??r.yawRadians??0;
            return {
                amplitude:ads.amplitude??r.amplitude??0.010,
                duration:ads.duration??r.duration??0.10,
                pitchRadians:(ads.pitchRadians??r.pitchRadians??0.045)*pitchScale,
                yawRadians:yawBase + yawScale*(r.patternYawRadians??0),
                recoverySeconds:ads.recoverySeconds??r.recoverySeconds??0.25,
                weaponBackMeters:ads.weaponBackMeters??r.weaponBackMeters??0,
                armImpulse:ads.armImpulse??r.armImpulse??0,
                snapSeconds:ads.snapSeconds??r.snapSeconds??.045,
                accentSeconds:ads.accentSeconds??r.accentSeconds??.035,
                settleSeconds:ads.settleSeconds??r.settleSeconds??.14,
                aftershock:ads.aftershock??r.aftershock??.18
            };
        }

        // The weapon asset's local +Z/+Y basis is authoritative for both
        // muzzle flash and ballistics. Never infer it from the camera pose.
        #muzzleDescriptor() {
            const cfg=this.#profile;
            const socket=cfg?.sockets?.muzzle;
            const label=socket?.forwardAxis??cfg?.presentation?.forwardAxis;
            const axes={
                "+X":{x:1,y:0,z:0},"-X":{x:-1,y:0,z:0},
                "+Y":{x:0,y:1,z:0},"-Y":{x:0,y:-1,z:0},
                "+Z":{x:0,y:0,z:1},"-Z":{x:0,y:0,z:-1}
            };
            if(label!==undefined && !Object.hasOwn(axes,label))
                throw new TypeError("Invalid weapon muzzle forwardAxis");
            return {
                muzzleLocal:socket?.position??cfg.muzzleLocal,
                barrelAxisLocal:label?axes[label]:
                    (cfg.barrelAxisLocal??{x:0,y:0,z:1})
            };
        }

        #fire() {
            const {muzzleLocal,barrelAxisLocal}=this.#muzzleDescriptor();
            if(this.#ammo<=0) {
                this.#status="EMPTY";
                this.#cooldown=0.24;
                this.#cue("empty");
                this.#animate("empty",0.167);
                this.#hud();
                return false;
            }
            // Every conventional firearm inherits a shared casing ejection
            // port when no precision chamber socket is authored.
            const ejectionLocal=typeof WeaponEffects.resolveEjectionLocal==="function"?
                WeaponEffects.resolveEjectionLocal(this.#profile):
                (this.#profile.emitCasing===false?null:
                    this.#profile.ejectionLocal??null);
            // Non-hitscan ammunition requires a real native physics provider.
            // Provider absence/failure cannot consume a round or make a fake hit.
            let physicalProjectile=null;
            if(this.#profile.projectileType &&
               this.#profile.projectileType!=="hitscan") {
                const holder=this.#holderProvider?.();
                const ownerIndex=this.#playerDriven && Player.index>=0?
                    Player.index:(holder?.alive?
                        (holder.root?.index??holder.index??-1):-1);
                const declaredAim=this.#aimProvider?.()?.direction??null;
                let aimDirection=declaredAim;
                if(!aimDirection && this.#playerDriven &&
                   Camera.mode()==="first_person") {
                    const {yaw,pitch}=Camera.angles();
                    aimDirection={x:Math.sin(yaw)*Math.cos(pitch),
                        y:Math.sin(pitch),z:Math.cos(yaw)*Math.cos(pitch)};
                }
                try {
                    physicalProjectile=WeaponProjectiles.launch({
                        type:this.#profile.projectileType,
                        weaponIndex:this.weaponIndex,
                        muzzleLocal,
                        barrelAxisLocal,
                        ejectionLocal,
                        ownerIndex,aimDirection
                    });
                }catch(error) {
                    Logger.warn("[engine.weapon] Projectile: "+String(error));
                    return false;
                }
            }
            let shot=physicalProjectile;
            const holder=this.#holderProvider?.();
            const ownerIndex=this.#playerDriven && Player.index>=0?
                Player.index:(holder?.alive?
                    (holder.root?.index??holder.index??-1):-1);
            if(!physicalProjectile) {
                const aim=this.#aimProvider?.()??{};
                try {
                    shot=WeaponBallistics.solve({
                        weaponIndex:this.weaponIndex,
                        muzzleLocal,
                        ejectionLocal,
                        barrelAxisLocal,
                        range:this.#profile.range,
                        radius:this.#profile.sweepRadius,
                        adsRadius:this.#profile.aimSweepRadius??0.006,
                        spreadDegrees:this.#playerDriven &&
                            Camera.mode()==="first_person" && Input.mouseDown(1)?
                            (this.#profile.aimAccuracyDegrees??0):
                            (this.#profile.accuracyDegrees??0),
                        shotSerial:this.#serial+1,
                        eye:aim.eye??null,
                        aimDirection:aim.direction??null,
                        mode:aim.mode??(this.#playerDriven?"auto":"barrel"),
                        ignoreIndex:ownerIndex
                    });
                } catch(error) {
                    Logger.warn("[engine.weapon] Ballistics: "+String(error));
                }
                if(!shot) {
                    ++this.#missingSocketWarnings;
                    if(this.#missingSocketWarnings<=3 ||
                       this.#missingSocketWarnings%60===0)
                        Logger.warn("[engine.weapon] Shot deferred: no valid "+
                            "muzzle socket or physics solution");
                    return false;
                }
                this.#missingSocketWarnings=0;
            }
            // At this point a provider-authoritative shot exists.
            --this.#ammo;
            ++this.#serial;
            this.#burstIndex=this.#sinceShot>.36?0:this.#burstIndex+1;
            this.#sinceShot=0;
            this.#cooldown=1/this.#profile.roundsPerSecond;
            this.#status="FIRED";
            this.#animate("fire",this.#profile.fireAnimationSeconds??0.17);
            this.#cue("fire_body",0,this.#profile.fireGain??1);
            // Only the locally owned camera receives kick by default.
            // World NPC weapons still emit VFX, damage and physical casings.
            const cameraRecoil=this.#profile.cameraRecoil??this.#playerDriven;
            if(shot) {
                try {
                    const visual=WeaponEffects.fire({
                        shot,
                        casingType:this.#profile.casingType??"pistol",
                        casingPrefab:this.#profile.casingPrefab??null,
                        shellImpulse:this.#profile.shellImpulse??1,
                        casingAudio:this.#profile.casingAudio??
                            this.#profile.audio??null,
                        casingMaterial:this.#profile.casingMaterial??
                            {friction:.30,restitution:.42},
                        emitCasing:this.#profile.emitCasing??true,
                        emitMuzzleFlash:this.#profile.emitMuzzleFlash??true,
                        recoil:cameraRecoil?this.#recoil():null
                    });
                    if(visual.casingFailed)
                        Logger.warn("[engine.weapon] Fired without casing: "+
                            "physics body/port/prefab unavailable");
                } catch(error) {
                    Logger.warn("[engine.weapon] Effects: "+String(error));
                    if(cameraRecoil)WeaponEffects.kick(this.#recoil());
                }
            }
            if(shot?.hit && !shot.blocked && shot.hit.index!==ownerIndex) {
                const target=shot.hit.index>=0?Scene.get(shot.hit.index):null;
                if(target && Number(target.mass)>0 &&
                   Number.isFinite(this.#profile.impactImpulse)) {
                    const direction=shot.direction;
                    Physics.applyImpulse(shot.hit.index,{
                        x:direction.x*this.#profile.impactImpulse,
                        y:direction.y*this.#profile.impactImpulse,
                        z:direction.z*this.#profile.impactImpulse
                    });
                }
                this.#status="HIT";
                // Damage modifiers/falloff produce authoritative hit
                // metadata; the game still owns armor and health policy.
                let impact=null;
                try {
                    if(shot.shotRay &&
                       typeof WeaponBallistics.impact==="function") {
                        impact=WeaponBallistics.impact({
                            shot,damage:this.#profile.damage??0,
                            minimumDamage:this.#profile.minimumDamage??0,
                            damageFalloffStart:this.#profile.damageFalloffStart??null,
                            damageFalloffEnd:this.#profile.damageFalloffEnd??null
                        });
                    }
                } catch(error) {
                        Logger.warn("[engine.weapon] Invalid impact sample: "+
                        String(error));
                }
                let damageResult=null;
                // Optional hit receivers are keyed by verified stable scene
                // IDs. Unregistered world props keep ordinary impact physics.
                if(impact && typeof WeaponDamage!=="undefined") {
                    try {
                        const source=ownerIndex>=0?Scene.get(ownerIndex):null;
                        damageResult=WeaponDamage.apply({
                            targetIndex:shot.hit.index,damage:impact.damage,
                            sourceId:source?.id?String(source.id):null,
                            shotId:(source?.id??"world")+":"+
                                this.weaponIndex+":"+this.#serial
                        });
                    }catch(error) {
                        Logger.warn("[engine.weapon] Damage receiver: "+String(error));
                    }
                }
                this.#onHit?.({hit:shot.hit,shot,target,weapon:this,
                    impact,damage:impact?.damage??0,
                    damageResult,distance:impact?.distance??null});
            }
            this.#hud();
            return true;
        }

        /** Explicit fire for AI, cinematic sequences and scripted turrets. */
        fire() {
            if(!this.equipped || this.reloading || this.#cooldown>0)return false;
            return this.#fire()!==false;
        }

        reload() {
            if(!this.equipped || this.reloading ||
               this.#ammo>=this.#profile.magazineSize ||
               this.#reserve<=0)return false;
            this.#reloadRemaining=this.#profile.reloadSeconds;
            this.#reloadNotifyWaiting=this.#profile.reloadCommit==="notify";
            this.#reloadNotifyAge=0;
            this.#burstRemaining=0; // A reload cancels the active burst.
            this.#status="RELOADING";
            this.#cue("reload");
            this.#animate("reload",this.#reloadRemaining);
            this.#hud();
            return true;
        }

        /**
         * Commit a magazine only at an actual animation event, never at
         * an estimated progress percentage. The playback may finish later.
         */
        notifyAnimation(name) {
            if(name!=="magazine_inserted" || !this.equipped ||
               !this.#reloadNotifyWaiting)return false;
            this.#reloadNotifyWaiting=false;
            const loaded=Math.min(
                this.#profile.magazineSize-this.#ammo,this.#reserve);
            this.#ammo+=loaded;this.#reserve-=loaded;
            if(this.#reloadRemaining===0) {
                this.#status="READY";
                this.#animate("idle");
            }
            this.#hud();
            return true;
        }

        /** Cancel an interrupted animation without refilling the magazine. */
        cancelReload() {
            if(!this.equipped || !this.reloading)return false;
            this.#reloadRemaining=0;
            this.#reloadNotifyWaiting=false;
            this.#reloadNotifyAge=0;
            this.#clipRemaining=0;
            this.#activeClip="";
            this.#status="READY";
            this.#animate("idle");
            this.#hud();
            return true;
        }

        /**
         * Atomic in-place stat update for attached weapons. Reuses the live
         * prefab and socket; never duplicates weapon geometry or resets its
         * shot/cooldown timeline. Prefab/socket changes require unequip.
         */
        reconfigure(cfg) {
            if(!this.equipped || !this.#profile)
                throw new Error("Cannot reconfigure an unequipped weapon");
            if(!cfg?.enabled || cfg.prefab!==this.#profile.prefab ||
               cfg.grip?.bone!==this.#profile.grip?.bone)
                throw new Error("Reconfigure cannot replace the equipped prefab/socket");
            WeaponProfileValidation.validateUpdate(cfg);
            // No model respawn, no reset of recoil, shot serial or camera.
            this.#profile=cfg;
            this.#ammo=cfg.initialAmmo;
            this.#reserve=cfg.reserveAmmo;
            this.#hudSignature="";
            this.#hud();
            return true;
        }

        start() {
            const cfg=this.#profileProvider();
            if(!cfg?.enabled)return;
            // Legacy player-owned controllers still require possession.
            // Explicit profiles/holders may belong to an NPC or a free object.
            if(this.#playerDriven && !this.#holderProvider &&
               (Player.index<0 || !Player.entityId))
                throw new Error("Player weapon requires a possessed Pawn");
            WeaponProfileValidation.validateStart(cfg,Boolean(this.#holderProvider));
            // Mockable/replaceable effects providers may omit this optional
            // SDK helper; the built-in provider always supplies it.
            if(typeof WeaponEffects.resolveEjectionLocal==="function")
                WeaponEffects.resolveEjectionLocal(cfg);
            this.#profile=cfg;
            this.#ammo=cfg.initialAmmo??cfg.magazineSize;
            this.#reserve=cfg.reserveAmmo;
            this.#cooldown=this.#reloadRemaining=this.#clipRemaining=0;
            this.#reloadNotifyWaiting=false;
            this.#reloadNotifyAge=0;
            this.#activeClip=this.#hudSignature="";
            this.#serial=0;
            this.#burstIndex=-1;
            this.#burstRemaining=0;
            this.#burstLockRemaining=0;
            this.#sinceShot=100;
            this.#missingSocketWarnings=0;
            this.#lastReload=this.#lastTrigger=false;
            this.#attachedParent=-1;
            this.#attachmentMode="";
            const holder=this.#holderProvider?.();
            const holderIndex=holder?.alive?
                (holder.root?.index??holder.index??-1):-1;
            const position=cfg.position??holder?.root?.snapshot?.position??
                holder?.snapshot?.position??
                (holderIndex>=0?Scene.get(holderIndex)?.position:null)??
                (this.#playerDriven && Player.index>=0?Player.eye():null);
            if(!position)throw new Error(
                "World weapon requires profile.position or a living holder");
            Contracts.vector(position,"Weapon spawn position");
            // Equipped visual is socket-driven: physical world prefab keeps real mass.
            this.#weapon=Factory.prefab(cfg.prefab,{
                position,physics:"visual"});
            if(cfg.reloadCommit==="notify" && typeof Events!=="undefined") {
                // Native Animation Graph can publish this typed event at the
                // real YCD marker. No timer pretends to be that marker.
                this.#animationNotifyRelease=Events.on("animation.notify",data=>{
                    if(data?.entityIndex===this.weaponIndex &&
                       data?.name==="magazine_inserted")
                        this.notifyAnimation(data.name);
                });
            }
            this.#follow();
            this.#animate("idle");
            this.#cue("equip");
            if(this.#playerDriven)WeaponController.#activePlayer=this;
            this.#status="READY";
            this.#hud();
            Logger.info("[engine.weapon] Equipped "+
                String(cfg.displayName??cfg.prefab));
        }

        update(dt) {
            if(!this.equipped || Player.paused ||
               !Number.isFinite(dt) || dt<0 || dt>0.5)return;
            this.#follow();
            this.#sinceShot=Math.min(100,this.#sinceShot+dt);
            WeaponEffects.advanceMotion?.(dt);
            // Contact dispatch is owned by Physics, once per engine tick.
            if(this.#clipRemaining>0 && !this.reloading) {
                this.#clipRemaining=Math.max(0,this.#clipRemaining-dt);
                if(this.#clipRemaining===0)this.#animate("idle");
            }
            this.#cooldown=Math.max(0,this.#cooldown-dt);
            this.#burstLockRemaining=Math.max(0,
                this.#burstLockRemaining-dt);
            const wasReloading=this.reloading;
            this.#reloadRemaining=Math.max(0,this.#reloadRemaining-dt);
            if(this.#reloadNotifyWaiting) {
                this.#reloadNotifyAge+=dt;
                    if(this.#reloadNotifyAge>
                   this.#profile.reloadSeconds+2) {
                    Logger.warn("[engine.weapon] Reload notify timeout: "+
                        "magazine_inserted was not received");
                    this.cancelReload();
                }
            }
            if(wasReloading && !this.reloading) {
                if(this.#profile.reloadCommit!=="notify") {
                    const loaded=Math.min(
                        this.#profile.magazineSize-this.#ammo,this.#reserve);
                    this.#ammo+=loaded;
                    this.#reserve-=loaded;
                }
                this.#status="READY";
                this.#animate("idle");
                this.#hud();
            }
            const controls=this.#controlsProvider?
                Contracts.options(this.#controlsProvider(),"Weapon controls"):
                (this.#playerDriven?
                 {reload:Input.isDown(NorthStar.modules.engine.Keys.R),
                  trigger:Input.mouseDown(0)}:
                 {reload:false,trigger:false});
            if(typeof controls.reload!=="boolean" ||
               typeof controls.trigger!=="boolean")
                throw new TypeError("Weapon controls require boolean trigger/reload");
            const reloadDown=controls.reload;
            if(reloadDown && !this.#lastReload)this.reload();
            this.#lastReload=reloadDown;
            const trigger=controls.trigger;
            if(trigger && !this.#lastTrigger && !this.#ammo &&
               this.#reserve>0)this.reload();
            const mode=this.#profile.fireMode??"semi";
            if(mode==="burst" && trigger && !this.#lastTrigger &&
               this.#burstRemaining===0 && this.#burstLockRemaining<=0)
                this.#burstRemaining=this.#profile.burstSize??3;
            if(mode==="burst") {
                if(this.#burstRemaining && !this.reloading &&
                   this.#cooldown<=0 && this.#ammo>0) {
                    if(this.fire()) {
                        --this.#burstRemaining;
                        if(this.#burstRemaining===0)
                            this.#burstLockRemaining=
                                this.#profile.burstCooldownSeconds??0;
                    }
                }
                if(!this.#ammo)this.#burstRemaining=0;
            }else if(trigger && !this.reloading && this.#cooldown<=0 &&
                     (mode==="auto" || !this.#lastTrigger))this.fire();
            this.#lastTrigger=trigger;
        }

        stop() {
            if(this.#animationNotifyRelease) {
                this.#animationNotifyRelease();
                this.#animationNotifyRelease=null;
            }
            this.#reloadNotifyWaiting=false;
            this.#reloadNotifyAge=0;
            this.#reloadRemaining=0;
            if(this.#weapon) {
                if(this.#attachedParent>=0 && this.#weapon.alive)
                    Scene.detachFromBone(this.#weapon.root.index);
                if(this.#weapon.alive)this.#weapon.destroy();
                this.#weapon=null;
            }
            this.#hudView?.dispose();
            this.#hudView=null;
            this.#hudSignature="";
            this.#attachedParent=-1;
            this.#attachmentMode="";
            this.#profile=null;
            this.#burstIndex=-1;
            this.#burstRemaining=0;
            this.#burstLockRemaining=0;
            this.#sinceShot=100;
            this.#missingSocketWarnings=0;
            WeaponEffects.resetMotion?.();
            if(WeaponController.#activePlayer===this)
                WeaponController.#activePlayer=null;
            this.#status="UNEQUIPPED";
        }
    }
    // NorthStarCpp weapon data registry. Definitions are authored data,
    // never a second firearm simulation or physical projectile provider.
    class Weapon {
        static #definitions=new Map();
        static #components=new Map();
        static #ammoTypes=new Map();

        static #id(id,label="weapon id") {
            if(typeof id!=="string" ||
               !/^[a-zA-Z][a-zA-Z0-9_.-]{0,95}$/.test(id))
                throw new TypeError(label+" must be a stable identifier");
            return id;
        }
        static #copy(value,depth=0) {
            if(depth>12)throw new RangeError("Weapon descriptor exceeds nesting limit");
            if(Array.isArray(value))
                return Object.freeze(value.map(v=>Weapon.#copy(v,depth+1)));
            if(value && typeof value==="object") {
                if(Object.getPrototypeOf(value)!==null &&
                   Object.getPrototypeOf(value)!==Object.prototype &&
                   Object.getPrototypeOf(Object.getPrototypeOf(value))!==null)
                    throw new TypeError("Weapon descriptors must contain plain objects");
                const result={};
                for(const [name,item] of Object.entries(value)) {
                    if(["__proto__","prototype","constructor"].includes(name))
                        throw new TypeError("Unsafe weapon descriptor key");
                    if(typeof item==="function" || typeof item==="symbol" ||
                       typeof item==="undefined")
                        throw new TypeError("Weapon descriptors must contain data only");
                    result[name]=Weapon.#copy(item,depth+1);
                }
                return Object.freeze(result);
            }
            if(typeof value==="number" && !Number.isFinite(value))
                throw new RangeError("Weapon descriptor values must be finite");
            if(typeof value==="bigint")
                throw new TypeError("Weapon descriptors cannot contain bigint");
            return value;
        }
        static register(id,profile) {
            Weapon.#id(id);
            if(Weapon.#definitions.has(id))
                throw new Error("Weapon already registered: "+id);
            if(!profile || typeof profile!=="object" || Array.isArray(profile))
                throw new TypeError("Weapon definition must be an object");
            for(const key of ["magazineSize","roundsPerSecond","reloadSeconds",
                               "range","sweepRadius"]) {
                const value=profile[key];
                if(!Number.isFinite(value)||value<=0)
                    throw new RangeError("Weapon definition "+id+" invalid "+key);
            }
            if(!Number.isSafeInteger(profile.magazineSize) ||
               profile.magazineSize>10000)
                throw new RangeError("Weapon magazine size is invalid");
            // Optional authored combat statistics. Legacy profiles without
            // damage/spread data keep their original ballistic behavior.
            for(const key of ["damage","minimumDamage","accuracyDegrees",
                               "aimAccuracyDegrees","damageFalloffStart",
                               "damageFalloffEnd"]) {
                if(profile[key]!==undefined &&
                   (!Number.isFinite(profile[key]) || profile[key]<0))
                    throw new RangeError("Weapon definition "+id+" invalid "+key);
            }
            if(profile.damage!==undefined && profile.damage>1000000)
                throw new RangeError("Weapon damage exceeds safety limit");
            if(profile.minimumDamage!==undefined &&
               (profile.damage===undefined ||
                profile.minimumDamage>profile.damage))
                throw new RangeError("Invalid weapon minimumDamage");
            if(profile.damageFalloffEnd!==undefined &&
               (profile.damageFalloffEnd>profile.range ||
                profile.damageFalloffEnd<=
                    (profile.damageFalloffStart??0)))
                throw new RangeError("Invalid weapon falloff interval");
            if(profile.damageFalloffStart!==undefined &&
               profile.damageFalloffStart>=profile.range)
                throw new RangeError("Invalid weapon damageFalloffStart");
            if((profile.accuracyDegrees??0)>20 ||
               (profile.aimAccuracyDegrees??0)>20 ||
               (profile.aimAccuracyDegrees??0)>
                   (profile.accuracyDegrees??0))
                throw new RangeError("Invalid weapon accuracy cone");
            if(!["semi","auto","burst"].includes(profile.fireMode??"semi"))
                throw new RangeError("Unknown weapon fireMode");
            if((profile.fireMode==="burst") &&
               (!Number.isSafeInteger(profile.burstSize??3) ||
                (profile.burstSize??3)<2 || (profile.burstSize??3)>32))
                throw new RangeError("Burst size must be between 2 and 32");
            if(profile.burstCooldownSeconds!==undefined &&
               (!Number.isFinite(profile.burstCooldownSeconds) ||
                profile.burstCooldownSeconds<0 ||
                profile.burstCooldownSeconds>30))
                throw new RangeError("Invalid weapon burst cooldown");
            if(profile.burstCooldownSeconds!==undefined &&
               (!Number.isFinite(profile.burstCooldownSeconds) ||
                profile.burstCooldownSeconds<0 ||
                profile.burstCooldownSeconds>30))
                throw new RangeError("Invalid weapon burst cooldown");
            if(!["timer","notify"].includes(profile.reloadCommit??"timer"))
                throw new RangeError("Invalid weapon reloadCommit mode");
            if(profile.ammoType!==undefined)
                Weapon.#id(profile.ammoType,"ammo type");
            if(profile.projectileType!==undefined &&
               profile.projectileType!=="hitscan")
                Weapon.#id(profile.projectileType,"projectile type");
            if(typeof profile.prefab!=="string" || !profile.prefab.endsWith(".nprefab"))
                throw new TypeError("Weapon prefab must be a .nprefab asset");
            const descriptor=Weapon.#copy({...profile,id,enabled:true});
            Weapon.#definitions.set(id,descriptor);
            return descriptor;
        }
        static get(id) {
            Weapon.#id(id);
            return Weapon.#definitions.get(id)??null;
        }
        static catalog() {
            return Object.freeze([...Weapon.#definitions.keys()]);
        }
        static unregister(id) {return Weapon.#definitions.delete(Weapon.#id(id));}
        static registerComponent(id,descriptor) {
            Weapon.#id(id,"weapon component id");
            if(Weapon.#components.has(id))
                throw new Error("Weapon component already registered: "+id);
            if(!descriptor || typeof descriptor!=="object" ||
               typeof descriptor.slot!=="string" ||
               !/^[a-zA-Z][a-zA-Z0-9_.-]{0,63}$/.test(descriptor.slot))
                throw new TypeError("Weapon component requires an attachment slot");
            if(descriptor.allowedWeapons!==undefined &&
               (!Array.isArray(descriptor.allowedWeapons) ||
                descriptor.allowedWeapons.some(x=>typeof x!=="string")))
                throw new TypeError("allowedWeapons must be a string array");
            for(const key of ["visualPrefab","worldPrefab"]) {
                if(descriptor[key]!==undefined &&
                   (typeof descriptor[key]!=="string" ||
                    !/^prefabs\/[A-Za-z0-9_./-]+\.nprefab$/.test(descriptor[key]) ||
                    descriptor[key].includes("..")))
                    throw new TypeError("Invalid component "+key);
            }
            if(descriptor.visualPrefab &&
               (typeof descriptor.socket!=="string" ||
                !/^[A-Za-z0-9_]{1,96}$/.test(descriptor.socket)))
                throw new TypeError("Visual attachment requires a socket");
            if(descriptor.fireCue!==undefined &&
               (typeof descriptor.fireCue!=="string" ||
                !/^[A-Za-z][A-Za-z0-9_-]{0,95}$/.test(descriptor.fireCue)))
                throw new TypeError("Invalid suppressor NAC fire cue");
            if(descriptor.fireGainScale!==undefined &&
               (!Number.isFinite(descriptor.fireGainScale) ||
                descriptor.fireGainScale<0 || descriptor.fireGainScale>2))
                throw new RangeError("Invalid suppressor fire gain scale");
            if(descriptor.emitMuzzleFlash!==undefined &&
               typeof descriptor.emitMuzzleFlash!=="boolean")
                throw new TypeError("Invalid suppressor muzzle flash toggle");
            if(descriptor.effect!==undefined) {
                const e=descriptor.effect;
                if(!e || typeof e!=="object" ||
                   !["laser","flashlight","optic","thermal"].includes(e.kind) ||
                   (e.range!==undefined &&
                    (!Number.isFinite(e.range)||e.range<=0||e.range>2000)))
                    throw new TypeError("Invalid weapon accessory effect");
                for(const key of ["originLocal","directionLocal"]) {
                    const v=e[key];
                    if(v!==undefined &&
                       (!v || ![v.x,v.y,v.z].every(Number.isFinite)))
                        throw new TypeError("Invalid accessory "+key);
                }
            }
            const modifiers=descriptor.modifiers??{};
            for(const [key,value] of Object.entries(modifiers)) {
                if(!["magazineSize","roundsPerSecond","reloadSeconds",
                    "range","sweepRadius","aimSweepRadius","damage",
                    "minimumDamage","damageFalloffStart",
                    "damageFalloffEnd","accuracyDegrees",
                    "aimAccuracyDegrees","burstCooldownSeconds"].includes(key) ||
                   !Number.isFinite(value))
                    throw new TypeError("Invalid weapon component modifier: "+key);
            }
            const copy=Weapon.#copy({...descriptor,id});
            Weapon.#components.set(id,copy);
            return copy;
        }
        static component(id) {
            Weapon.#id(id,"weapon component id");
            return Weapon.#components.get(id)??null;
        }
        static unregisterComponent(id) {
            return Weapon.#components.delete(Weapon.#id(id));
        }
        static components() {
            return Object.freeze([...Weapon.#components.keys()]);
        }
        static registerAmmoType(id,{capacity=1000,kind="standard"}={}) {
            Weapon.#id(id,"ammo type");
            if(Weapon.#ammoTypes.has(id))
                throw new Error("Ammo type already registered: "+id);
            if(!Number.isSafeInteger(capacity)||capacity<1 || capacity>1000000 ||
               !["standard","armor_piercing","tracer","explosive","incendiary"].includes(kind))
                throw new RangeError("Invalid ammo type descriptor");
            const descriptor=Object.freeze({id,capacity,kind});
            Weapon.#ammoTypes.set(id,descriptor);
            return descriptor;
        }
        static ammoType(id) {return Weapon.#ammoTypes.get(Weapon.#id(id))??null;}
        static ammoTypes() {return Object.freeze([...Weapon.#ammoTypes.keys()]);}
        static unregisterAmmoType(id) {
            return Weapon.#ammoTypes.delete(Weapon.#id(id));
        }
        static createInventory(options={}) {
            return new WeaponInventory(options);
        }
        static connectReplication(options={}) {
            return new WeaponReplication(options);
        }
    }
    // Internal shared weapon stat contract, kept separate from actor inventory.
    // Descriptors are immutable; this helper only validates the composed stats.
    class WeaponStatRules {
        static validate(stats) {
            // Evaluate components as one atomic profile. Reject an invalid
            // combination instead of allowing NaN, negative damage, broken
            // accuracy cones or an impossible falloff curve into a shot.
            if(!Number.isSafeInteger(stats.magazineSize) ||
               stats.magazineSize<1 || stats.magazineSize>10000 ||
               !Number.isFinite(stats.roundsPerSecond) ||
               stats.roundsPerSecond<=0 ||
               !Number.isFinite(stats.reloadSeconds) ||
               stats.reloadSeconds<=0 ||
               !Number.isFinite(stats.range) || stats.range<=0 ||
               !Number.isFinite(stats.sweepRadius) || stats.sweepRadius<=0 ||
               (stats.aimSweepRadius!==undefined &&
                (!Number.isFinite(stats.aimSweepRadius) ||
                 stats.aimSweepRadius<0)) ||
               (stats.damage!==undefined &&
                (!Number.isFinite(stats.damage) ||
                 stats.damage<0 || stats.damage>1000000)) ||
               (stats.minimumDamage!==undefined &&
                (!Number.isFinite(stats.minimumDamage) ||
                 stats.minimumDamage<0 ||
                 stats.minimumDamage>(stats.damage??0))) ||
               (stats.damageFalloffStart!==undefined &&
                (!Number.isFinite(stats.damageFalloffStart) ||
                 stats.damageFalloffStart<0 ||
                 stats.damageFalloffStart>=stats.range)) ||
               (stats.damageFalloffEnd!==undefined &&
                (!Number.isFinite(stats.damageFalloffEnd) ||
                 stats.damageFalloffEnd<=
                     (stats.damageFalloffStart??0) ||
                 stats.damageFalloffEnd>stats.range)) ||
               (stats.burstCooldownSeconds!==undefined &&
                (!Number.isFinite(stats.burstCooldownSeconds) ||
                 stats.burstCooldownSeconds<0 ||
                 stats.burstCooldownSeconds>30)) ||
               (stats.accuracyDegrees!==undefined &&
                (!Number.isFinite(stats.accuracyDegrees) ||
                 stats.accuracyDegrees<0 || stats.accuracyDegrees>20)) ||
               (stats.aimAccuracyDegrees!==undefined &&
                (!Number.isFinite(stats.aimAccuracyDegrees) ||
                 stats.aimAccuracyDegrees<0 ||
                 stats.aimAccuracyDegrees>(stats.accuracyDegrees??0))))
                throw new RangeError("Weapon components produce invalid runtime stats");
            return stats;
        }
    }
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
    // Bounded stacks for general items. Equipment remains with WeaponInventory.
    class PickupInventory {
        #stacks = new Map();
        #slots;
        #stackLimit;

        constructor({slots = 16, stackLimit = 99} = {}) {
            this.#slots = PickupInventory.#integer(slots, "Inventory slots", 1024);
            this.#stackLimit = PickupInventory.#integer(stackLimit, "Stack limit", 1000000);
        }

        static #integer(value, label, max = 1000000) {
            if (!Number.isSafeInteger(value) || value < 1 || value > max)
                throw new RangeError(label + " must be an integer within 1.." + max);
            return value;
        }

        count(item) {
            return this.#stacks.get(Contracts.identifier(item, "Item ID")) ?? 0;
        }

        add(item, count = 1) {
            const previous = this.count(item);
            PickupInventory.#integer(count, "Item quantity");
            if ((!previous && this.#stacks.size >= this.#slots) ||
                count > this.#stackLimit - previous)
                return false;
            this.#stacks.set(item, previous + count);
            return true;
        }

        take(item, count = 1) {
            const previous = this.count(item);
            PickupInventory.#integer(count, "Item quantity");
            if (count > previous) return false;
            if (count === previous) this.#stacks.delete(item);
            else this.#stacks.set(item, previous - count);
            return true;
        }

        list() {
            return Object.freeze([...this.#stacks].map(([item, count]) =>
                Object.freeze({item, count})));
        }
    }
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
    class PickupSystem extends Script {
        static #cellSize = 16;
        static #visualLimit = 64;
        static #visualStartsPerTick = 8;
        static #nextHintId = 0;
        #types = new Map();
        #placements = new Map();
        #cells = new Map();
        #visible = new Set();
        #clock = 0;
        #collector;
        #inventory;
        #grant;
        #action;
        #spawnRange;
        #hasInteractiveTypes = false;
        #focus = null;
        #hint = null;
        #hintName = null;
        #focusRange = 0;
        #promptKey = "E";
        #hintLayer = "pickup_" + (++PickupSystem.#nextHintId);
        #promptUnavailable = false;
        #focusWarned = false;

        constructor({inventory = new PickupInventory(), grant = null,
                     collector = () => Player.hasPawn ? Scene.get(Player.index) : null,
                     interactKey = NorthStar.modules.engine.Keys.E,
                     promptKey = "E", spawnRange = 24} = {}) {
            super();
            if (!(inventory instanceof PickupInventory) ||
                typeof collector !== "function" ||
                (grant !== null && typeof grant !== "function"))
                throw new TypeError("Invalid pickup inventory, collector or reward handler");
            if (typeof promptKey !== "string" || !promptKey.trim() ||
                promptKey.length > 16)
                throw new TypeError("Invalid pickup prompt key");
            this.#promptKey = promptKey;
            this.#inventory = inventory;
            this.#collector = collector;
            this.#grant = grant;
            this.#spawnRange = Contracts.number(spawnRange, "Pickup streaming radius", 8, 128);
            this.#action = interactKey === null ? null :
                Input.createAction(interactKey, NorthStar.modules.engine.GamepadButtons.Interact);
        }

        get inventory() { return this.#inventory; }
        dispose() { return this.uninstall(); }

        define(type, options) {
            Contracts.identifier(type, "Pickup type");
            if (this.#types.has(type))
                throw new Error("Pickup type already exists: " + type);
            if (this.#types.size >= 256)
                throw new RangeError("Pickup type limit exceeded");

            const {reward, name = type, mode = "touch", radius = 1.4,
                lineOfSight = true, respawnSeconds = 0, prefab = null,
                asset = "", size = .3, mass = 0.5, color = 0x3bb87b,
                rotation = null, hint = "Pick up"} =
                    Contracts.options(options, "Pickup definition");
            if (typeof name !== "string" || !name || name.length > 80 ||
                (mode !== "touch" && mode !== "interact") ||
                typeof lineOfSight !== "boolean" ||
                !Number.isInteger(color) || color < 0 || color > 0xffffff ||
                typeof asset !== "string" || (prefab !== null && asset !== "") ||
                typeof hint !== "string" || hint.length > 60 || !hint.trim())
                throw new TypeError("Invalid pickup definition");
            if (prefab !== null) Contracts.vfs(prefab, ".nprefab", "prefabs/");
            if (asset !== "") {
                const [path, entry, extra] = asset.split("@");
                Contracts.vfs(path, null);
                if (extra !== undefined || (entry !== undefined &&
                    !/^[A-Za-z0-9_. -]{1,80}$/.test(entry)))
                    throw new TypeError("Invalid pickup asset entry");
            }
            Contracts.number(radius, "Pickup collection radius", .1, 8);
            Contracts.number(respawnSeconds, "Pickup respawn time", 0, 86400);
            Contracts.number(size, "Pickup size", .01, 10);
            Contracts.number(mass, "Pickup physical mass", .001, 1000000);
            if(rotation!==null)Contracts.vector(rotation,"Pickup rotation");

            const {kind = "item", id, count = 1} = Contracts.options(reward, "Pickup reward");
            Contracts.identifier(kind, "Reward kind");
            Contracts.identifier(id, "Reward ID");
            if (!Number.isSafeInteger(count) || count < 1 || count > 1000000)
                throw new RangeError("Invalid pickup reward quantity");
            if (kind !== "item" && !this.#grant)
                throw new Error("Pickup reward kind requires a grant handler: " + kind);

            this.#types.set(type, Object.freeze({name, mode, radius, lineOfSight,
                respawnSeconds, prefab, asset, size, mass, color, hint,
                rotation:rotation?Object.freeze({...rotation}):null,
                reward: Object.freeze({kind, id, count})}));
            if (mode === "interact") {
                this.#hasInteractiveTypes = true;
                this.#focusRange = Math.max(this.#focusRange, radius);
            }
            return this;
        }

        place(id, type, position) {
            Contracts.identifier(id, "Pickup placement ID");
            Contracts.vector(position, "Pickup position");
            const definition = this.#types.get(type);
            if (!definition) throw new RangeError("Unknown pickup type: " + type);
            if (this.#placements.has(id)) throw new Error("Duplicate pickup placement: " + id);
            if (this.#placements.size >= 8192) throw new RangeError("Pickup placement limit exceeded");
            const point = Object.freeze({x:position.x, y:position.y, z:position.z});
            const key = PickupSystem.#cellKey(point.x, point.z);
            const entry = {id, type, definition, point, key, visual:null, claiming:false,
                phase:"available", readyAt:0, retryAt:0};
            this.#placements.set(id, entry);
            if (!this.#cells.has(key)) this.#cells.set(key, new Set());
            this.#cells.get(key).add(entry);
            return this.state(id);
        }

        state(id) {
            const entry = this.#placements.get(id);
            if (!entry) return null;
            const phase = this.#phase(entry);
            return Object.freeze({id, type:entry.type, position:entry.point, phase,
                respawnIn:phase === "cooldown" ? entry.readyAt - this.#clock : 0,
                entityId:entry.visual?.id ?? null});
        }

        #phase(entry) {
            return entry.phase === "cooldown" && entry.readyAt <= this.#clock
                ? "available" : entry.phase;
        }

        remove(id) {
            const entry = this.#placements.get(id);
            if (!entry || entry.claiming || !this.#despawn(entry)) return false;
            this.#placements.delete(id);
            this.#removeFromIndex(entry);
            return true;
        }

        #removeFromIndex(entry) {
            const bucket = this.#cells.get(entry.key);
            if (!bucket) return;
            bucket.delete(entry);
            if (!bucket.size) this.#cells.delete(entry.key);
        }

        #syncWorldPosition(entry) {
            const p = entry.visual?.root.position;
            if (!p || ![p.x,p.y,p.z].every(Number.isFinite)) return;
            if (Math.hypot(p.x-entry.point.x,p.y-entry.point.y,
                           p.z-entry.point.z) < 0.025) return;
            const key = PickupSystem.#cellKey(p.x,p.z);
            if (key !== entry.key) {
                this.#removeFromIndex(entry);
                entry.key = key;
                if (!this.#cells.has(key)) this.#cells.set(key,new Set());
                this.#cells.get(key).add(entry);
            }
            entry.point = Object.freeze({x:p.x,y:p.y,z:p.z});
        }

        static #cellKey(x, z) {
            return Math.floor(x / PickupSystem.#cellSize) + ":" +
                Math.floor(z / PickupSystem.#cellSize);
        }

        #near(position) {
            const size = PickupSystem.#cellSize;
            // Keep live bodies just outside the entry radius until the player
            // moves away. New placements still use the authored spawn range.
            const releaseRange = this.#spawnRange * 1.125;
            const candidates = [];
            for (let x = Math.floor((position.x-releaseRange)/size); x <= Math.floor((position.x+releaseRange)/size); ++x)
                for (let z = Math.floor((position.z-releaseRange)/size); z <= Math.floor((position.z+releaseRange)/size); ++z)
                    for (const entry of this.#cells.get(x + ":" + z) ?? []) {
                        if (this.#phase(entry) !== "available") continue;
                        const dx = position.x-entry.point.x, dy = position.y-entry.point.y;
                        const dz = position.z-entry.point.z;
                        const distanceSquared = dx*dx + dy*dy + dz*dz;
                        const range = entry.visual ? releaseRange : this.#spawnRange;
                        if (distanceSquared <= range*range)
                            candidates.push({entry, distance:Math.sqrt(distanceSquared)});
                    }
            candidates.sort((a, b) => a.distance - b.distance ||
                (a.entry.id < b.entry.id ? -1 : a.entry.id > b.entry.id ? 1 : 0));
            return candidates.slice(0, PickupSystem.#visualLimit);
        }

        static #warn(message, error) {
            try { Logger.warn("[engine.pickup] " + message + ": " + String(error)); }
            catch (_) { /* Diagnostics must never abort collection or cleanup. */ }
        }

        #spawn(entry) {
            const {id, point, definition} = entry;
            let object = null;
            try {
                object = definition.prefab
                    ? Factory.prefab(definition.prefab, {
                        position:point, physics:"authored",
                        mass:definition.mass,collision:true})
                    : Scene.spawn({name:definition.name + " [" + id + "]", position:point,
                        mass:definition.mass, size:definition.size, color:definition.color,
                        asset:definition.asset, collision:true});
                const root = object.root ?? object;
                if (!root.alive) throw new Error("Pickup world object was not instantiated");
                const spawnedMass = root.snapshot?.mass;
                if (Number.isFinite(spawnedMass) && spawnedMass <= 0)
                    throw new Error("Pickup prefab must have a positive physical mass: " + id);
                if(definition.rotation) {
                    // Unsupported orientation must never despawn a physical pickup.
                    try {
                        if(typeof root.setRotation!=="function")
                            throw new Error("Body rotation capability is unavailable");
                        root.setRotation(definition.rotation);
                    } catch (error) {
                        PickupSystem.#warn("Body orientation unavailable for " + id,error);
                    }
                }
                entry.visual = {id:root.id, root, object,
                    indices:new Set((object.entities ?? [root]).map(entity=>entity.index))};
                this.#visible.add(entry);
                if (entry.phase === "cooldown") {
                    entry.phase = "available";
                    this.#emit("pickup.respawned", this.state(entry.id));
                }
            } catch (error) {
                try { object?.destroy(); } catch (cleanup) {
                    PickupSystem.#warn("Cleaning up " + id, cleanup);
                }
                entry.retryAt = this.#clock + 2;
                PickupSystem.#warn("Spawning " + id, error);
            }
        }

        #despawn(entry) {
            if (entry.visual) {
                try {
                    entry.visual.object.destroy();
                } catch (error) {
                    if (!entry.visual.cleanupWarned) {
                        entry.visual.cleanupWarned = true;
                        PickupSystem.#warn("Removing " + entry.id, error);
                    }
                    return false;
                }
                entry.visual = null;
                this.#visible.delete(entry);
            }
            return true;
        }

        #emit(name, payload) {
            try { Events.emit(name, payload); }
            catch (error) { PickupSystem.#warn(name, error); }
        }

        #actor() {
            const actor = this.#collector();
            const position = actor?.position;
            if (actor?.alive === false || typeof actor?.id !== "string" ||
                !Number.isSafeInteger(actor.index) || actor.index < 0 ||
                !position || ![position.x,position.y,position.z].every(Number.isFinite))
                return null;
            return {id:actor.id, index:actor.index, position};
        }

        // Aimed world pickups remain physical Jolt bodies. The first physics
        // hit determines focus and blocks interaction through geometry.
        #focusedTarget(actor) {
            if (!actor || !this.#hasInteractiveTypes ||
                typeof Player.eye !== "function") return null;
            let eye, angles;
            try {
                eye = Player.eye();
                angles = Camera.angles();
            } catch (_) { return null; }
            if (!eye || ![eye.x,eye.y,eye.z,angles?.yaw,angles?.pitch]
                .every(Number.isFinite)) return null;
            const {yaw,pitch} = angles, reach = this.#focusRange + 1;
            const direction = {
                x:Math.sin(yaw)*Math.cos(pitch),
                y:Math.sin(pitch),
                z:Math.cos(yaw)*Math.cos(pitch)
            };
            const end = {x:eye.x+direction.x*reach,
                y:eye.y+direction.y*reach,z:eye.z+direction.z*reach};
            let hit;
            try {
                hit = Physics.sweepSphere(eye,end,0.07,actor.index);
            } catch (error) {
                if (!this.#focusWarned) {
                    this.#focusWarned = true;
                    PickupSystem.#warn("Pickup focus physics query",error);
                }
                return null;
            }
            if (!hit || !Number.isSafeInteger(hit.index)) return null;
            for (const entry of this.#visible) {
                if (entry.phase !== "available" ||
                    entry.definition.mode !== "interact" || !entry.visual?.root.alive ||
                    !entry.visual.indices.has(hit.index)) continue;
                const point = entry.visual.root.position ?? entry.point;
                const distance = Math.hypot(actor.position.x-point.x,
                    actor.position.y-point.y,actor.position.z-point.z);
                if (distance <= entry.definition.radius)
                    return {entry,distance};
            }
            return null;
        }

        get focusedId() { return this.#focus?.id ?? null; }

        #setFocus(entry) {
            if (this.#focus === entry) return;
            this.#focus = entry;
            if (!entry) {
                this.#hint?.unmount();
                this.#hintName = null;
                return;
            }
            if (this.#promptUnavailable) return;
            try {
                if (!this.#hint) {
                    this.#hint = UI.createRoot(this.#hintLayer);
                    const viewport = UI.viewportSize() ?? {};
                    const w = Number.isFinite(viewport.width) ? viewport.width : 1920;
                    const h = Number.isFinite(viewport.height) ? viewport.height : 1080;
                    this.#hint.panel("panel", {
                        x:Math.max(0,Math.round(w/2-250)),
                        y:Math.max(0,Math.round(h/2+90)),
                        width:500,height:54,padding:12,
                        background:"#101824dd"
                    }).text("label","",{
                        color:"#f4e4c5ff",height:32,font_scale:2
                    },"panel");
                }
                this.#hintName = this.#promptKey + "  " +
                    entry.definition.hint + ": " + entry.definition.name;
                this.#hint.setText("label",this.#hintName);
                this.#hint.mount();
            } catch (error) {
                this.#promptUnavailable = true;
                PickupSystem.#warn("Pickup UI unavailable",error);
            }
        }

        #tryCollect(entry, actor, distance) {
            const {definition} = entry;
            if (this.#placements.get(entry.id) !== entry || entry.claiming ||
                entry.phase !== "available" || !entry.visual || distance > definition.radius)
                return false;
            entry.claiming = true;
            try {
                if (!entry.visual.root.alive) return false;
                if (definition.lineOfSight && definition.mode === "touch") {
                    const from = {...actor.position, y:actor.position.y + .4};
                    const p = entry.visual.root.position ?? entry.point;
                    const to = {...p, y:p.y + .1};
                    const hit = Math.hypot(from.x-to.x,from.y-to.y,from.z-to.z) > .001
                        ? Physics.raycast(from, to, actor.index) : null;
                    if (hit && !entry.visual.indices.has(hit.index))
                        return false;
                }
                const reward = definition.reward;
                const payload = Object.freeze({id:entry.id, type:entry.type,
                    collectorId:actor.id, reward});
                const granted = reward.kind === "item"
                    ? this.#inventory.add(reward.id, reward.count)
                    : this.#grant(reward, payload);
                if (granted !== true) return false;

                entry.phase = definition.respawnSeconds > 0 ? "cooldown" : "collected";
                entry.readyAt = this.#clock + definition.respawnSeconds;
                if (entry.phase === "collected") this.#removeFromIndex(entry);
                this.#despawn(entry);
                if (this.#focus === entry) this.#setFocus(null);
                this.#emit("pickup.collected", payload);
                return true;
            } catch (error) {
                PickupSystem.#warn("Collecting " + entry.id, error);
                return false;
            } finally {
                entry.claiming = false;
            }
        }

        interact() {
            if (!this.installed || Player.paused) return false;
            const actor = this.#actor();
            const target = this.#focusedTarget(actor);
            this.#setFocus(target?.entry ?? null);
            return !!target && this.#tryCollect(target.entry,actor,target.distance);
        }

        update(dt) {
            const pressed = this.#hasInteractiveTypes &&
                this.#action?.pressed(Input.firstGamepad());
            if (Player.paused) {
                this.#setFocus(null);
                return;
            }
            this.#clock += dt;
            for (const entry of this.#visible) this.#syncWorldPosition(entry);
            const actor = this.#actor();
            const candidates = actor ? this.#near(actor.position) : [];
            const wanted = new Set(candidates.map(({entry}) => entry));
            for (const entry of this.#visible)
                if (!wanted.has(entry) || entry.phase !== "available" ||
                    !entry.visual.root.alive)
                    this.#despawn(entry);

            let remaining = PickupSystem.#visualStartsPerTick;
            for (const {entry, distance} of candidates) {
                if (!this.installed) break;
                if (this.#placements.get(entry.id) !== entry) continue;
                if (!entry.visual && remaining > 0 && entry.retryAt <= this.#clock &&
                    this.#visible.size < PickupSystem.#visualLimit) {
                    --remaining;
                    this.#spawn(entry);
                }
                if (entry.definition.mode === "touch")
                    this.#tryCollect(entry, actor, distance);
            }
            const target = this.#focusedTarget(actor);
            this.#setFocus(target?.entry ?? null);
            if (pressed && target)
                this.#tryCollect(target.entry,actor,target.distance);
        }

        onDestroy() {
            this.#action?.reset();
            this.#setFocus(null);
            this.#hint?.dispose();
            this.#hint = null;
            for (const entry of this.#visible) this.#despawn(entry);
        }
    }
    // Versioned weapon state replication over a user-supplied transport.
    // This is a transport-neutral contract, not a simulated network stack.
    class WeaponReplication {
        #inventory;
        #transport;
        #role;
        #channel;
        #subscriptions=[];
        #pending=null;
        #lastReceived=-1;
        #lastSent=-1;
        #disposed=false;

        constructor({inventory,transport,role="authority",
                     channel="weapon.state"}={}) {
            if(!(inventory instanceof WeaponInventory) ||
               !transport || typeof transport.publish!=="function" ||
               typeof transport.subscribe!=="function" ||
               !["authority","replica"].includes(role) ||
               typeof channel!=="string" ||
               !/^[a-zA-Z][a-zA-Z0-9_.:-]{0,95}$/.test(channel))
                throw new TypeError("Invalid weapon replication contract");
            this.#inventory=inventory;
            this.#transport=transport;
            this.#role=role;
            this.#channel=channel;
            if(role==="replica") {
                const release=transport.subscribe(channel,packet=>this.receive(packet));
                if(typeof release!=="function")
                    throw new TypeError("Transport subscribe must return disposer");
                this.#subscriptions.push(release);
            }else {
                const events=["added","removed","equipped","unequipped","ammo",
                    "ammoPool","fired","reload","reloaded","component","dropped"];
                for(const name of events)
                    this.#subscriptions.push(inventory.on(name,()=>this.publish()));
            }
        }
        get role() {return this.#role;}
        get pendingRevision() {return this.#pending?.revision??null;}
        get lastReceivedRevision() {return this.#lastReceived;}
        get disposed() {return this.#disposed;}
        publish() {
            if(this.#disposed || this.#role!=="authority")
                throw new Error("Only the authority may publish weapon state");
            const packet=this.#inventory.saveState();
            if(packet.revision<=this.#lastSent)return false;
            const data=JSON.stringify(packet);
            if(data.length>262144)
                throw new RangeError("Weapon packet exceeds size limit");
            this.#transport.publish(this.#channel,data);
            this.#lastSent=packet.revision;
            return true;
        }
        receive(payload) {
            if(this.#disposed || this.#role!=="replica")
                throw new Error("Only replicas can accept weapon packets");
            if(typeof payload!=="string" || payload.length>262144)
                throw new TypeError("Invalid weapon network packet");
            const packet=JSON.parse(payload);
            if(!packet || packet.schemaVersion!==2 ||
               packet.ownerId!==this.#inventory.ownerId ||
               !Number.isSafeInteger(packet.revision) ||
               packet.revision<0 ||
               packet.revision<=this.#lastReceived ||
               !Array.isArray(packet.items) ||
               !Array.isArray(packet.ammoPools))
                return false;
            this.#pending=packet;
            this.#lastReceived=packet.revision;
            // Application is explicit: live replica animation/physics must be
            // paused or reinitialized by the network/ECS owner at a safe tick.
            return true;
        }
        apply() {
            if(this.#disposed || this.#role!=="replica")
                throw new Error("Only replicas may apply weapon state");
            if(!this.#pending)return false;
            // WeaponInventory.loadState validates the ENTIRE packet before
            // mutating and rejects changes to an equipped actor.
            const selected=this.#inventory.loadState(this.#pending);
            this.#pending=null;
            return selected??true;
        }
        dispose() {
            if(this.#disposed)return false;
            this.#disposed=true;
            for(const release of this.#subscriptions.splice(0).reverse())
                release();
            this.#pending=null;
            return true;
        }
    }
    // Shared vehicle controls; project rig configuration remains in .nvehicle.
    class VehicleHandle {
        #index;
        constructor(index) {
            this.#index = Contracts.index(index, "Vehicle index");
        }
        get index() { return this.#index; }
        get state() { return Vehicle.state(this.#index); }
        get motion() { return Vehicle.motion(this.#index); }
        get powertrain() { return Vehicle.powertrainState(this.#index); }
        drive(controls) { return Vehicle.drive(this.#index, controls); }
        navigate(destination) { return Vehicle.navigate(this.#index, destination); }
        selectGear(gear) { return Vehicle.selectGear(this.#index, gear); }
        stop() { return Vehicle.drive(this.#index, {brake: 1}); }
        detach() { return Vehicle.detach(this.#index); }
    }
    class Vehicle {
        static #index(value) { return Contracts.index(value, "Vehicle index"); }
        static #number(value, name, min, max) {
            return Contracts.number(value,name,min,max);
        }
        static available() { return typeof engine.vehicle.drive?.controls === "function"; }
        /** Non-owning handle; never spawns a duplicate vehicle. */
        static handle(index) { return new VehicleHandle(Vehicle.#index(index)); }
        static attach(index, wheelbase, maxSpeed) {
            Vehicle.#index(index);
            Vehicle.#number(wheelbase, "wheelbase", 0.1, 100);
            Vehicle.#number(maxSpeed, "maxSpeed", 0.1, 1000);
            return engine.vehicle.core.attach(index, wheelbase, maxSpeed);
        }
        static configureRig(index, path) {
            Vehicle.#index(index);
            return engine.vehicle.drive.configureRig(index,
                Contracts.vfs(path, ".nvehicle"));
        }
        static controls(index, throttle, steer, brake) {
            Vehicle.#index(index);
            Vehicle.#number(throttle, "throttle", -1, 1);
            Vehicle.#number(steer, "steer", -1, 1);
            Vehicle.#number(brake, "brake", 0, 1);
            return engine.vehicle.drive.controls(index, throttle, steer, brake);
        }
        static drive(index, options = {}) {
            const {throttle = 0, steer = 0, brake = 0} =
                Contracts.options(options,"Vehicle controls");
            return Vehicle.controls(index, throttle, steer, brake);
        }
        static loadRoadGraph(path) {
            return engine.vehicle.navigation.loadRoadGraph(
                Contracts.vfs(path, ".nroads"));
        }
        static configureSignal(id, options = {}) {
            const {green = 18, yellow = 3, red = 16, offset = 0} =
                Contracts.options(options, "Traffic signal timing");
            Contracts.index(id,"Traffic signal ID");
            Vehicle.#number(green,"signal.green",1,300);
            Vehicle.#number(yellow,"signal.yellow",1,30);
            Vehicle.#number(red,"signal.red",1,300);
            Vehicle.#number(offset,"signal.offset",-100000,100000);
            return engine.vehicle.navigation.configureSignal(
                id, green, yellow, red, offset);
        }
        static setSignal(id, color) {
            Contracts.index(id,"Traffic signal ID");
            if(!["red","yellow","green","auto"].includes(color))
                throw new RangeError("Signal color: red/yellow/green/auto");
            return engine.vehicle.navigation.setSignal(id,color);
        }
        static signalState(id) {
            return engine.vehicle.navigation.signalState(
                Contracts.index(id,"Traffic signal ID"));
        }
        /** Resolve an instanced shared traffic-light prefab to its unique
         *  junction id. Works for the prefab root or one of its children.
         *  Place prefab, then Vehicle.setSignal(Vehicle.signalIdForEntity(root.index),"green").
         */
        static signalIdForEntity(index) {
            return engine.vehicle.navigation.signalIdForEntity(
                Vehicle.#index(index));
        }
        static routeTo(index, options = {}) {
            Vehicle.#index(index);
            const {x, z, speed, radius = 2} =
                Contracts.options(options,"Vehicle road destination");
            Vehicle.#number(x, "route.x", -1e6, 1e6);
            Vehicle.#number(z, "route.z", -1e6, 1e6);
            Vehicle.#number(speed, "route.speed", 0.1, 90);
            Vehicle.#number(radius, "route.radius", .5, 100);
            return engine.vehicle.navigation.routeTo(index,x,z,speed,radius);
        }
        static waypoint(index, x, z, speed, radius = 2) {
            Vehicle.#index(index);
            Vehicle.#number(x, "waypoint.x", -1e6, 1e6);
            Vehicle.#number(z, "waypoint.z", -1e6, 1e6);
            Vehicle.#number(speed, "waypoint.speed", 0, 1000);
            Vehicle.#number(radius, "waypoint.radius", 0.1, 1000);
            return engine.vehicle.navigation.waypoint(index, x, z, speed, radius);
        }
        static navigate(index, options = {}) {
            const {x, z, speed, radius = 2} =
                Contracts.options(options,"Vehicle destination");
            return Vehicle.waypoint(index, x, z, speed, radius);
        }
        static state(index) { return engine.vehicle.core.state(Vehicle.#index(index)); }
        static motion(index) { return engine.vehicle.core.motion(Vehicle.#index(index)); }
        static powertrainState(index) { return engine.vehicle.drive.powertrainState(Vehicle.#index(index)); }
        static selectGear(index, gear) {
            Vehicle.#index(index);
            if (!Number.isSafeInteger(gear) || gear < -1 || gear > 8)
                throw new RangeError("Gear must be -1, 0 or 1..8");
            return engine.vehicle.drive.selectGear(index, gear);
        }
        static wheelState(index, wheel) { return engine.vehicle.wheels.wheelState(Vehicle.#index(index), wheel); }
        static wheelPose(index, wheel) { return engine.vehicle.wheels.wheelPose(Vehicle.#index(index), wheel); }
        static wheelCount(index) { return engine.vehicle.wheels.wheelCount(Vehicle.#index(index)); }
        static seatCount(index) { return engine.vehicle.seats.seatCount(Vehicle.#index(index)); }
        static seatMotion(index, seat) { return engine.vehicle.seats.seatMotion(Vehicle.#index(index), seat); }
        static seatState(index, seat) { return engine.vehicle.seats.seatState(Vehicle.#index(index), seat); }
        static occupy(index, seat, entity) { return engine.vehicle.seats.occupy(Vehicle.#index(index), seat, entity); }
        /** The authored driver role (1) is the only seat that can accept local driving input. */
        static driverSeat(index) {
            for (let seat=0,n=Vehicle.seatCount(index);seat<n;seat++)
                if (Vehicle.seatState(index,seat).role===1)return seat;
            throw new Error("Vehicle has no driver seat");
        }
        static enterDriver(index, pawnId=Player.entityId) {
            if(!pawnId)throw new Error("A possessed Pawn is required to drive");
            const seat=Vehicle.driverSeat(index);
            if(String(Vehicle.seatState(index,seat).occupant)!=="0")
                throw new Error("Driver seat is occupied");
            Vehicle.drive(index,{throttle:0,steer:0,brake:1});
            Vehicle.occupy(index,seat,pawnId);
            return seat;
        }
        /** Collision-safe Jolt exit: try the left door, then the right. */
        static exitDriver(index,pawnId=Player.entityId) {
            const seat=Vehicle.driverSeat(index);
            if(String(Vehicle.seatState(index,seat).occupant)!==String(pawnId))
                throw new Error("Pawn is not driving this vehicle");
            Vehicle.drive(index,{throttle:0,steer:0,brake:1});
            const state=Vehicle.state(index);
            if(Math.abs(state.speed)>0.8)
                throw new Error("Stop the vehicle before exiting");
            const heading=state.heading;
            let blocked;
            for(const side of [-1,1]) {
                const exit={
                    x:state.x+side*Math.cos(heading)*2.7,
                    y:state.y+0.45,
                    z:state.z-side*Math.sin(heading)*2.7
                };
                try{return Vehicle.exitSeat(index,seat,pawnId,exit);}
                catch(error){blocked=error;}
            }
            throw blocked??new Error("No safe vehicle exit");
        }
        static release(index, seat, entity) { return engine.vehicle.seats.release(Vehicle.#index(index), seat, entity); }
        static damageState(index) {
            return engine.vehicle.damage.state(Vehicle.#index(index));
        }
        static applyImpact(index, energyJoules) {
            Vehicle.#index(index);
            Vehicle.#number(energyJoules, "impact energy J", 0, 1e11);
            return engine.vehicle.damage.applyImpact(index, energyJoules);
        }
        static repair(index) {
            return engine.vehicle.damage.repair(Vehicle.#index(index));
        }
        // Exit is explicit: body only re-enters Jolt after a collision-free
        // world-space egress test; no in-cabin physics pop.
        static exitSeat(index, seat, entity, {x, y, z}) {
            Vehicle.#index(index);
            Vehicle.#number(x, "exit.x", -1e7, 1e7);
            Vehicle.#number(y, "exit.y", -1e7, 1e7);
            Vehicle.#number(z, "exit.z", -1e7, 1e7);
            return engine.vehicle.seats.exitSeat(index, seat, entity, x, y, z);
        }
        static setDoor(index, door, open) { return engine.vehicle.doors.setDoor(Vehicle.#index(index), door, open); }
        static doorCount(index) { return engine.vehicle.doors.doorCount(Vehicle.#index(index)); }
        static doorState(index, door) { return engine.vehicle.doors.doorState(Vehicle.#index(index), door); }
        static detach(index) { return engine.vehicle.core.detach(Vehicle.#index(index)); }
        static provider() { return engine.vehicle.provider.provider(); }
        static count() { return engine.vehicle.core.count(); }
    }
    // One factory for engine-owned services. Projects author descriptors,
    // not new scene, vehicle, weapon, physics or camera implementations.
    // Registration is an object with an explicit lifetime, not an anonymous
    // bookkeeping function exposed as an improvised service.
    class FactoryRegistration {
        #release;
        constructor(release) {
            this.#release = release;
            Object.freeze(this);
        }
        dispose() { return this.#release(); }
    }

    class Factory {
        static #custom = new Map();
        // Canonical built-in recipes: one registry powers discovery and dispatch.
        // Native systems still own object lifetime and provider implementation.
        static #builtins = Object.freeze({
            entity: descriptor => Factory.entity(descriptor),
            prefab: descriptor => {
                if (typeof descriptor === "string") return Factory.prefab(descriptor);
                Contracts.options(descriptor, "Prefab request");
                return Factory.prefab(descriptor.path, descriptor.options ?? {});
            },
            existing: descriptor => {
                if (typeof descriptor === "string") return Factory.existing(descriptor);
                Contracts.options(descriptor, "Existing entity request");
                return Factory.existing(descriptor.name, descriptor.required ?? true);
            },
            vehicle: descriptor => Factory.vehicle(descriptor),
            weapon: descriptor => Factory.weapon(descriptor ?? {}),
            camera: descriptor => Factory.camera(descriptor ?? {}),
            character: descriptor => Factory.character(descriptor ?? {}),
            script: descriptor => {
                Contracts.options(descriptor, "Script request");
                return Factory.script(descriptor.Type, descriptor.options ?? {});
            },
            entityScript: descriptor => {
                Contracts.options(descriptor, "EntityScript request");
                return Factory.entityScript(
                    descriptor.Type, descriptor.entity, descriptor.options ?? {});
            }
        });

        static entity(descriptor) {
            return Scene.spawn(Contracts.options(descriptor, "Entity descriptor"));
        }
        static prefab(path, options = {}) {
            return NorthStar.sceneTypes.Prefab.instantiate(
                Contracts.vfs(path, ".nprefab", "prefabs/"),
                Contracts.options(options, "Prefab options"));
        }
        /** Non-owning handle to an existing authored actor. No duplicates. */
        static existing(name, required = true) {
            if (typeof name !== "string" || !name.trim())
                throw new TypeError("Existing entity requires a nonempty name");
            if (typeof required !== "boolean")
                throw new TypeError("required must be boolean");
            const handle = Scene.handleByName(name);
            if (!handle && required) throw new Error("Required entity not found: " + name);
            return handle;
        }
        static vehicle(index) {
            return Vehicle.handle(Contracts.index(index, "Vehicle index"));
        }
        static weapon(options = {}) {
            return new WeaponController(Contracts.options(options, "Weapon options"));
        }
        static camera(options = {}) {
            return Camera.createViewController(Contracts.options(options, "Camera options"));
        }
        static character(options = {}) {
            return Character.createController(Contracts.options(options, "Character options"));
        }

        static script(Type, options = {}) {
            if(typeof Type!=="function" || !(Type.prototype instanceof Script))
                throw new TypeError("Factory.script requires a Script subclass");
            return new Type(Contracts.options(options,"Script options")).install();
        }
        static entityScript(Type, entity, options = {}) {
            if(typeof Type!=="function" ||
                !(Type.prototype instanceof EntityScript))
                throw new TypeError("Factory.entityScript requires EntityScript subclass");
            if(!entity || entity.alive!==true)
                throw new Error("Factory.entityScript requires a living entity handle");
            return new Type({...Contracts.options(options,"EntityScript options"),entity})
                .install();
        }

        /** Extensible project-scoped factories, isolated from core names. */
        static register(kind, make) {
            if (typeof kind !== "string" ||
                !/^project\.[a-zA-Z][a-zA-Z0-9_.-]{0,63}$/.test(kind) ||
                typeof make !== "function")
                throw new TypeError("Custom factory requires project.* name and callback");
            if (Factory.#custom.has(kind))
                throw new Error("Factory recipe already registered: " + kind);
            // Each registration has its own identity, even when a project
            // registers the same callback again after disposing the old recipe.
            const registration = {make};
            Factory.#custom.set(kind, registration);
            return new FactoryRegistration(() => {
                if (Factory.#custom.get(kind) !== registration) return false;
                return Factory.#custom.delete(kind);
            });
        }
        static kinds() {
            return Object.freeze([...Object.keys(Factory.#builtins),
                ...Factory.#custom.keys()]);
        }
        /** Generic entrypoint useful for declarative tools and project scripts. */
        static create(kind, descriptor) {
            if (typeof kind !== "string")
                throw new TypeError("Factory kind must be a string");
            if (Object.hasOwn(Factory.#builtins, kind))
                return Factory.#builtins[kind](descriptor);
            const custom = typeof kind === "string" ? Factory.#custom.get(kind)?.make : undefined;
            if (!custom)
                throw new RangeError("Unknown factory recipe: " + String(kind));
            return custom(descriptor, API);
        }
    }

    // Single discoverable entrypoint, not an alternate host or duplicated
    // simulation. Stable service references delegate to the native providers.
    // A concrete, immutable OOP instance is the only public service root.
    // Its getters return the canonical classes; no second implementations
    // or ad-hoc plain-object "API service" can drift from the actual engine.
    class EngineAPI {
        static #constructed = false;
        constructor() {
            if (EngineAPI.#constructed)
                throw new Error("Use the EngineAPI singleton exported as API");
            EngineAPI.#constructed = true;
            Object.freeze(this);
        }
        get Factory() { return Factory; }
        /** Canonical scene facade; entity is retained as a compatibility alias. */
        get scene() { return Scene; }
        get entity() { return Scene; }
        get prefab() { return NorthStar.sceneTypes.Prefab; }
        get vehicle() { return Vehicle; }
        get weapon() { return WeaponController; }
        get Weapon() { return Weapon; }
        get weaponSystem() { return Weapon; }
        get weaponProjectiles() { return WeaponProjectiles; }
        get weaponDamage() { return WeaponDamage; }
        get weaponExplosions() { return WeaponExplosions; }
        get weaponAccessories() { return WeaponAccessories; }
        get weaponReplication() { return WeaponReplication; }
        get ballistics() { return WeaponBallistics; }
        get weaponEffects() { return WeaponEffects; }
        get pickup() { return PickupSystem; }
        get camera() { return Camera; }
        get physics() { return Physics; }
        get collision() { return Collision; }
        get particles() { return Particles; }
        get VFX() { return VFX; }
        get character() { return Character; }
        get player() { return Player; }
        get PlayerInventory() { return PlayerInventory; }
        get events() { return Events; }
        get input() { return Input; }
        get audio() { return Audio; }
        get audioVoice() { return AudioVoice; }
        get ui() { return UI; }
        get session() { return Session; }
        get logger() { return Logger; }
        get ecs() { return ECS; }
        get navigation() { return Navigation; }
        get time() { return Time; }
        get scheduler() { return Scheduler; }
        get assets() { return Assets; }
        get scripts() { return Script; }
        get capabilities() { return Capabilities; }
        get CapabilityError() { return EngineCapabilityError; }
        get storage() { return Storage; }
        get render() { return Render; }
        get sky() { return Sky; }
    }
    const API = new EngineAPI();
    // Named immutable root alias: import { Engine } from "@northstar/engine".
    // Engine.Weapon and API.Weapon refer to the same registry and inventories.
    const Engine = API;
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
            return Capabilities.has("assets.open");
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
    // Project-agnostic persistence. Gameplay decides what each key means.
    class Storage {
        static #key(key) {
            if (typeof key!=="string" ||
                !/^[a-zA-Z0-9_./-]{1,96}$/.test(key) ||
                key.includes(".."))
                throw new TypeError("Invalid project storage key");
            return key;
        }
        static read(key) {
            if (typeof engine.storage.saves?.read!=="function")
                throw new EngineCapabilityError("save.read");
            return engine.storage.saves.read(Storage.#key(key));
        }
        static write(key,value) {
            if (typeof value!=="string" || value.length>262144)
                throw new TypeError("Storage.write needs bounded serialized data");
            if (typeof engine.storage.saves?.write!=="function")
                throw new EngineCapabilityError("save.write");
            return engine.storage.saves.write(Storage.#key(key),value);
        }
    }
    // Native rendering capability facade, not a second renderer.
    class RenderProvider {
        static name() {
            return engine.render.provider.name();
        }
        static providerVersion() {
            return engine.render.provider.version();
        }
        static version() {
            if (typeof engine.render.provider?.engineVersion!=="function")
                throw new EngineCapabilityError("render.provider.engineVersion");
            return engine.render.provider.engineVersion();
        }
        static setDetailLevel(level) {
            if (!["balanced","high","ultra","cinematic"].includes(level))
                throw new RangeError("Unknown rendering quality preset");
            if (typeof engine.render.provider?.setDetailLevel!=="function")
                throw new EngineCapabilityError("render.provider.setDetailLevel");
            return engine.render.provider.setDetailLevel(level);
        }
        static detailLevel() {
            if (typeof engine.render.provider?.detailLevel!=="function")
                throw new EngineCapabilityError("render.provider.detailLevel");
            return engine.render.provider.detailLevel();
        }
    }
    // Engine Render is the root gateway for built-in and project shader assets.
    // Source authority is native engine.render; no separate JS compiler or
    // renderer-specific duplicate shader registry is created.
    class RenderShaders {
        static #native(method) {
            const nested={shaderCatalog:"catalog",shaderSource:"source",
                          shaderQueueCompiled:"queueCompiled",shaderPoll:"poll"};
            const fn=engine.render?.shaders?.[nested[method]];
            if(typeof fn!=="function")
                throw new EngineCapabilityError("engine.render.shaders."+nested[method]);
            return fn;
        }
        static #path(value,label="Shader path") {
            if(typeof value!=="string" ||
               value.length<12 || value.length>256 ||
               !value.startsWith("shaders/") ||
               !/^[a-zA-Z0-9_./-]+$/.test(value) ||
               value.includes("..") || value.includes("//") ||
               !/\.(glsl|hlsl|vert|frag|comp|geom|tesc|tese)$/.test(value))
                throw new TypeError(label+" must be a safe shaders/* source path");
            return value;
        }
        static #binary(value) {
            if(typeof value!=="string" || value.length>256 ||
               !value.startsWith("shaders/") ||
               !/^[a-zA-Z0-9_./-]+$/.test(value) ||
               value.includes("..") || value.includes("//") ||
               !/\.(spv|dxil)$/.test(value))
                throw new TypeError("Compiled shader must be shaders/*.spv or shaders/*.dxil");
            return value;
        }
        static catalog() {
            const catalog=RenderShaders.#native("shaderCatalog")();
            if(!catalog || !Array.isArray(catalog.builtin))
                throw new Error("engine.render returned malformed shader catalog");
            const builtin=Object.freeze(catalog.builtin.map(record=>
                Object.freeze({...record})));
            return Object.freeze({...catalog,builtin});
        }
        static source(path) {
            return RenderShaders.#native("shaderSource")(RenderShaders.#path(path));
        }
        static load(path) {
            const name=RenderShaders.#path(path);
            const source=RenderShaders.source(name);
            const language=name.endsWith(".hlsl")?"hlsl":"glsl";
            return Object.freeze({path:name,language,source});
        }
        static queueCompiled(sourcePath,binaryPath) {
            const source=RenderShaders.#path(sourcePath);
            const binary=RenderShaders.#binary(binaryPath);
            if((source.endsWith(".hlsl") && !binary.endsWith(".dxil")) ||
               (!source.endsWith(".hlsl") && !binary.endsWith(".spv")))
                throw new TypeError("Compiled shader format does not match source language");
            // Native hot reload queues an existing compiled binary for the
            // matching active material. It does not compile source code.
            return RenderShaders.#native("shaderQueueCompiled")(source,binary);
        }
        static poll() {
            const status=RenderShaders.#native("shaderPoll")();
            if(!status || typeof status.pending!=="boolean" ||
               !Array.isArray(status.completed))
                throw new Error("engine.render returned malformed shader status");
            return Object.freeze({
                pending:status.pending,
                completed:Object.freeze([...status.completed])
            });
        }
        static get supportsHotReload() {
            return RenderShaders.catalog().hotReload;
        }
    }

    // Canonical render API: grouped, provider-neutral services only.
    class Render {
        static get shaders(){return RenderShaders;}
        static get shadows(){return RenderShadows;}
        // A rendering facade for the one world-owned engine.render.sky state.
        static get sky(){return Sky;}
        static get provider(){return RenderProvider;}
        static version(){return RenderProvider.version();}
        static setDetailLevel(level){return RenderProvider.setDetailLevel(level);}
        static detailLevel(){return RenderProvider.detailLevel();}
    }
    // Nested render/shadow facade. The native provider owns all GPU resources;
    // this immutable SDK layer never invents a second shadow implementation.
    class RenderShadows {
        static #native(name) {
            const fn=engine.render?.shadows?.[name];
            if(typeof fn!=="function")
                throw new EngineCapabilityError("engine.render.shadows."+name);
            return fn;
        }
        static state() {
            const value=RenderShadows.#native("state")();
            if(!value || typeof value!=="object" ||
               typeof value.requested!=="boolean" ||
               typeof value.verifiedOnGpu!=="boolean")
                throw new Error("Malformed native shadow configuration");
            return Object.freeze({...value});
        }
        static capabilities() {
            const value=RenderShadows.#native("capabilities")();
            if(!value || typeof value!=="object" ||
               typeof value.csm!=="boolean" ||
               typeof value.pcf!=="boolean" ||
               typeof value.pcss!=="boolean")
                throw new Error("Malformed native shadow capabilities");
            return Object.freeze({...value});
        }
    }
    // Render Sky facade. The world owns sky state; the renderer consumes its snapshot.
    // State and simulation live in the native engine.render.sky provider; all GPU
    // backends consume one snapshot. Never create a duplicate JS clock.
    class Sky {
        static #native(method) {
            const fn=engine.render.sky?.[method];
            if(typeof fn!=="function")
                throw new EngineCapabilityError("engine.render.sky."+method);
            return fn;
        }
        static configure(settings={}) {
            if(!settings || typeof settings!=="object" || Array.isArray(settings))
                throw new TypeError("Sky.configure requires a settings object");
            const booleans=new Set(["enabled","paused","sun","moon","stars","clouds"]);
            const ranges={
                timeOfDay:[0,24],
                dayLengthSeconds:[30,86400],
                latitudeDegrees:[-90,90],
                dayOfYear:[1,365],
                moonPhase:[0,1],
                cloudCoverage:[0,1],
                cloudSpeed:[0,1],
                windHeadingDegrees:[-360,360],
                windGustiness:[0,1],
                haze:[0,1],
                fogDensity:[0,.25],
                sunIntensity:[0,8],
                moonIntensity:[0,4],
                starDensity:[0,1]
            };
            for(const [name,value] of Object.entries(settings)) {
                if(booleans.has(name)) {
                    if(typeof value!=="boolean")
                        throw new TypeError("Sky."+name+" must be boolean");
                    continue;
                }
                if(name==="mode") {
                    if(!["procedural","drawable","hybrid","disabled"].includes(value))
                        throw new RangeError("Invalid Sky mode");
                    continue;
                }
                if(name==="drawable" || name==="preset") {
                    if(typeof value!=="string" || value.length>512)
                        throw new TypeError("Sky."+name+" must be a string");
                    continue;
                }
                const range=ranges[name];
                if(!range)throw new RangeError("Unknown Sky property: "+name);
                if(typeof value!=="number" || !Number.isFinite(value) ||
                   value<range[0] || value>range[1] ||
                   (name==="timeOfDay" && value===24) ||
                   (name==="dayOfYear" && !Number.isInteger(value)))
                    throw new RangeError("Sky."+name+" out of range");
            }
            Sky.#native("configure")(JSON.stringify(settings));
            return Sky.state();
        }
        static state() {
            const source=Sky.#native("state")();
            if(!source || typeof source!=="object" ||
               !source.sunDirection || !source.moonDirection)
                throw new Error("engine.render.sky returned invalid state");
            return Object.freeze({
                ...source,
                sunDirection:Object.freeze({...source.sunDirection}),
                moonDirection:Object.freeze({...source.moonDirection})
            });
        }
        static enable(enabled=true) {
            if(typeof enabled!=="boolean")
                throw new TypeError("Sky.enable expects boolean");
            return Sky.configure({enabled});
        }
        static pause(paused=true) {
            if(typeof paused!=="boolean")
                throw new TypeError("Sky.pause expects boolean");
            return Sky.configure({paused});
        }
        static configureWindSources(sources) {
            if(!Array.isArray(sources) || sources.length>512)
                throw new RangeError("Wind sources must be an array of at most 512 entries");
            const kinds=new Set(["gust_front","radial_blast","vortex","downwash","thermal"]);
            const ranges={
                x:[-1e7,1e7],y:[-1e7,1e7],z:[-1e7,1e7],
                radiusM:[.01,100000],speedMps:[0,200],
                directionX:[-1e3,1e3],directionZ:[-1e3,1e3],
                delaySeconds:[0,86400],durationSeconds:[0,86400]
            };
            for(const source of sources) {
                if(!source || typeof source!=="object" || Array.isArray(source) ||
                   !kinds.has(source.kind))
                    throw new TypeError("Wind source needs a valid kind");
                for(const name of ["x","y","z","radiusM","speedMps"])
                    if(!Object.hasOwn(source,name))
                        throw new RangeError("Wind source missing "+name);
                for(const [key,value] of Object.entries(source)) {
                    if(key==="kind")continue;
                    const range=ranges[key];
                    if(!range || typeof value!=="number" || !Number.isFinite(value) ||
                       value<range[0] || value>range[1])
                        throw new RangeError("Invalid wind source field "+key);
                }
            }
            Sky.#native("configureWindSources")(JSON.stringify(sources));
            return Sky.state();
        }
        static clearWindSources() {
            Sky.#native("clearWindSources")();
            return Sky.state();
        }
        static configureAtmosphere(features) {
            if(!Array.isArray(features)||features.length>256)
                throw new RangeError("Sky atmosphere requires at most 256 features");
            Sky.#native("configureAtmosphere")(JSON.stringify(features));
            return Sky.state();
        }
        static clearAtmosphere() {return Sky.configureAtmosphere([]);}
        static atmosphereAt(position) {
            if(!position||![position.x,position.y,position.z].every(Number.isFinite))
                throw new RangeError("Atmosphere sample requires world XYZ metres");
            return Object.freeze(Sky.#native("atmosphereAt")(position.x,position.y,position.z));
        }
        static windAt(position) {
            if(!position || typeof position!=="object" || Array.isArray(position))
                throw new TypeError("Sky.windAt needs a world position");
            const {x,y,z}=position;
            if(![x,y,z].every(Number.isFinite))
                throw new RangeError("Sky wind position is not finite");
            return Object.freeze(Sky.#native("windAt")(x,y,z));
        }
        static setObserver(position) {
            if(!position || ![position.x,position.y,position.z].every(Number.isFinite))
                throw new RangeError("Sky listener position requires world XYZ metres");
            Sky.#native("setObserver")(position.x,position.y,position.z);
            return true;
        }
        static registerLightningStrike(position) {
            if(!position || ![position.x,position.y,position.z].every(Number.isFinite))
                throw new RangeError("Lightning strike requires world XYZ metres");
            Sky.#native("registerLightningStrike")(position.x,position.y,position.z);
            return Sky.state().lightningStrike;
        }
        static requestAmbient(position) {
            if(!position || typeof position!=="object" || Array.isArray(position))
                throw new TypeError("Sky.requestAmbient needs a world position");
            for(const axis of ["x","y","z"])
                if(typeof position[axis]!=="number" ||
                   !Number.isFinite(position[axis]))
                    throw new RangeError("Sky ambient position is not finite");
            return Sky.#native("requestAmbient")(
                position.x,position.y,position.z);
        }
        static pollAmbient(ticket) {
            if(!Number.isSafeInteger(ticket) || ticket<1)
                throw new RangeError("Sky ambient ticket must be positive integer");
            return Sky.#native("pollAmbient")(ticket);
        }
        static setTimeOfDay(hours,minutes=0) {
            if(!Number.isInteger(hours)||hours<0||hours>23 ||
               !Number.isInteger(minutes)||minutes<0||minutes>59)
                throw new RangeError("Sky time must be 00:00..23:59");
            // Explicitly opting into celestial time also enables the sky.
            return Sky.configure({enabled:true,timeOfDay:hours+minutes/60});
        }
        static setDayLength(seconds) {
            return Sky.configure({enabled:true,dayLengthSeconds:seconds});
        }
        static importWeatherProfiles(vfsPath) {
            if(typeof vfsPath!=="string" || vfsPath.length===0 ||
               vfsPath.length>200 || vfsPath.startsWith("/") ||
               vfsPath.includes(":") || vfsPath.includes("\\") ||
               vfsPath.includes(".."))
                throw new RangeError("Weather catalog must be a project VFS path");
            return Number(Sky.#native("importWeatherProfiles")(vfsPath));
        }
        static setWeatherPreset(preset,fadeSeconds=0) {
            if(!["clear","scattered","overcast","rain","storm","hurricane","snow","fog"].includes(preset) && !/^rpf9\/[a-z0-9_]{1,60}$/.test(preset))
                throw new RangeError("Unknown NorthStar sky weather preset");
            if(typeof fadeSeconds!=="number" || !Number.isFinite(fadeSeconds) ||
               fadeSeconds<0 || fadeSeconds>3600)
                throw new RangeError("Weather fade must be 0..3600 seconds");
            Sky.#native("setWeatherPreset")(preset,fadeSeconds);
            return Sky.state();
        }
        static clearWeatherPreset(fadeSeconds=0) {
            if(typeof fadeSeconds!=="number" || !Number.isFinite(fadeSeconds) ||
               fadeSeconds<0 || fadeSeconds>3600)
                throw new RangeError("Weather fade must be 0..3600 seconds");
            Sky.#native("clearWeatherPreset")(fadeSeconds);
            return Sky.state();
        }
        // Timecycle profiles are authored data. No extra JS clock exists;
        // the native simulation samples this curve at the world's time.
        static #timeCycleValues(values) {
            if(!values || typeof values!=="object" || Array.isArray(values))
                throw new TypeError("Timecycle values must be an object");
            const limits={
                sunIntensity:8, moonIntensity:4, cloudCoverage:1,
                fogDensity:.25, haze:1, starDensity:1
            };
            if(Object.keys(values).length!==6)
                throw new RangeError("Timecycle requires all six atmosphere fields");
            for(const [name,value] of Object.entries(values)) {
                if(!Object.hasOwn(limits,name) || typeof value!=="number" ||
                   !Number.isFinite(value) || value<0 || value>limits[name])
                    throw new RangeError("Invalid timecycle field: "+name);
            }
            return values;
        }
        static configureTimeCycle(keys) {
            if(!Array.isArray(keys) || keys.length<1 || keys.length>64)
                throw new RangeError("Timecycle requires 1..64 keys");
            for(const key of keys) {
                if(!key || typeof key!=="object" || Array.isArray(key) ||
                   Object.keys(key).length!==7 ||
                   typeof key.hour!=="number" || !Number.isFinite(key.hour) ||
                   key.hour<0 || key.hour>=24)
                    throw new RangeError("Invalid timecycle hour or key");
                const {hour,...values}=key;
                Sky.#timeCycleValues(values);
            }
            Sky.#native("configureTimeCycle")(JSON.stringify(keys));
            return Sky.state();
        }
        static clearTimeCycle() {
            Sky.#native("clearTimeCycle")();
            return Sky.state();
        }
        static setTimeCycleModifier(values,fadeSeconds=0) {
            Sky.#timeCycleValues(values);
            if(typeof fadeSeconds!=="number" || !Number.isFinite(fadeSeconds) ||
               fadeSeconds<0 || fadeSeconds>3600)
                throw new RangeError("Timecycle fade must be 0..3600 seconds");
            Sky.#native("setTimeCycleModifier")(JSON.stringify(values),fadeSeconds);
            return Sky.state();
        }
        static clearTimeCycleModifier(fadeSeconds=0) {
            if(typeof fadeSeconds!=="number" || !Number.isFinite(fadeSeconds) ||
               fadeSeconds<0 || fadeSeconds>3600)
                throw new RangeError("Timecycle fade must be 0..3600 seconds");
            Sky.#native("clearTimeCycleModifier")(fadeSeconds);
            return Sky.state();
        }
        // Native parsing owns the versioned schema. This facade bounds UTF-8
        // bytes without relying on browser-only TextEncoder availability.
        static configureCloudProfile(xml) {
            if(typeof xml!=="string")
                throw new TypeError("Sky.configureCloudProfile expects an XML string");
            if(xml.length===0 || xml.length>65536 || xml.trim().length===0)
                throw new RangeError("Cloud profile XML must contain 1..65536 UTF-8 bytes");
            let bytes=0;
            for(const character of xml) {
                const code=character.codePointAt(0);
                bytes+=code<=0x7f?1:code<=0x7ff?2:code<=0xffff?3:4;
                if(bytes>65536)
                    throw new RangeError("Cloud profile XML exceeds 65536 UTF-8 bytes");
            }
            Sky.#native("configureCloudProfile")(xml);
            return Sky.state();
        }
        static exportCloudProfile() {
            const xml=Sky.#native("exportCloudProfile")();
            if(xml!==null && typeof xml!=="string")
                throw new Error("engine.render.sky returned an invalid cloud profile");
            return xml;
        }
        static clearCloudProfile() {
            Sky.#native("clearCloudProfile")();
            return Sky.state();
        }
        static setCloudCoverage(coverage) {
            return Sky.configure({enabled:true,clouds:true,cloudCoverage:coverage});
        }
        static setClouds(settings={}) {
            if(typeof settings==="number")
                settings={coverage:settings};
            if(!settings || typeof settings!=="object"||Array.isArray(settings))
                throw new TypeError("Sky.setClouds expects coverage or object");
            const accepted=new Set(["enabled","coverage","speed"]);
            for(const key of Object.keys(settings))
                if(!accepted.has(key))
                    throw new RangeError("Unknown Sky cloud property: "+key);
            const next={enabled:true};
            if(settings.enabled!==undefined)next.clouds=settings.enabled;
            else next.clouds=true;
            if(settings.coverage!==undefined)
                next.cloudCoverage=settings.coverage;
            if(settings.speed!==undefined)
                next.cloudSpeed=settings.speed;
            return Sky.configure(next);
        }
        static setSun(settings={}) {
            if(typeof settings==="boolean")settings={enabled:settings};
            if(!settings || typeof settings!=="object"||Array.isArray(settings))
                throw new TypeError("Sky.setSun expects boolean or object");
            for(const key of Object.keys(settings))
                if(key!=="enabled"&&key!=="intensity")
                    throw new RangeError("Unknown Sky sun property: "+key);
            const next={enabled:true,sun:settings.enabled??true};
            if(settings.intensity!==undefined)next.sunIntensity=settings.intensity;
            return Sky.configure(next);
        }
        static setMoon(settings={}) {
            if(typeof settings==="boolean")settings={enabled:settings};
            if(!settings||typeof settings!=="object"||Array.isArray(settings))
                throw new TypeError("Sky.setMoon expects boolean or object");
            for(const key of Object.keys(settings))
                if(!["enabled","intensity","phase"].includes(key))
                    throw new RangeError("Unknown Sky moon property: "+key);
            const next={enabled:true,moon:settings.enabled??true};
            if(settings.intensity!==undefined)next.moonIntensity=settings.intensity;
            if(settings.phase!==undefined)next.moonPhase=settings.phase;
            return Sky.configure(next);
        }
        static setStars(settings={}) {
            if(typeof settings==="boolean")settings={enabled:settings};
            if(!settings||typeof settings!=="object"||Array.isArray(settings))
                throw new TypeError("Sky.setStars expects boolean or object");
            for(const key of Object.keys(settings))
                if(key!=="enabled"&&key!=="density")
                    throw new RangeError("Unknown Sky stars property: "+key);
            const next={enabled:true,stars:settings.enabled??true};
            if(settings.density!==undefined)next.starDensity=settings.density;
            return Sky.configure(next);
        }
        // Explicit deterministic stepping is intended for scripted events or
        // tests; ordinary frame time is advanced by the engine.
        static advance(seconds) {
            if(typeof seconds!=="number" || !Number.isFinite(seconds) ||
               seconds<0||seconds>1)
                throw new RangeError("Sky.advance must be 0..1 seconds");
            Sky.#native("advance")(seconds);
            return Sky.state();
        }
        static reset() {
            Sky.#native("reset")();
            return Sky.state();
        }
        static get timeOfDay(){return Sky.state().timeOfDay;}
        static get sunDirection(){return Sky.state().sunDirection;}
        static get moonDirection(){return Sky.state().moonDirection;}
        static get daylight(){return Sky.state().daylight;}
    }

    // Physically timed world-space thunder; no synthesized noise or arbitrary
    // flash-to-thunder offsets. Coordinates are metres, time is seconds.
    class SkyThunderAcoustics {
        static #valid(position) {
            return position && typeof position==="object" &&
                [position.x,position.y,position.z].every(Number.isFinite);
        }
        static speedOfSound(temperatureCelsius=20) {
            if(!Number.isFinite(temperatureCelsius) ||
               temperatureCelsius < -60 || temperatureCelsius > 60)
                throw new RangeError("Air temperature must be -60..60 C");
            // Dry-air thermodynamic estimate; 343.2 m/s at 20 C.
            return 331.3*Math.sqrt((273.15+temperatureCelsius)/273.15);
        }
        static propagation(strike,listener,{temperatureCelsius=20,wind=null}={}) {
            if(!this.#valid(strike) || !this.#valid(listener))
                throw new RangeError("Thunder requires actual strike/listener XYZ");
            const dx=listener.x-strike.x,dy=listener.y-strike.y,
                  dz=listener.z-strike.z;
            const distanceMeters=Math.hypot(dx,dy,dz);
            if(!Number.isFinite(distanceMeters) || distanceMeters>100000)
                throw new RangeError("Thunder distance exceeds physical simulation bounds");
            let speed=this.speedOfSound(temperatureCelsius);
            if(wind!==null) {
                if(!this.#valid(wind))
                    throw new RangeError("Wind velocity must be XYZ metres/sec");
                if(distanceMeters>1e-9)
                    speed+=(wind.x*dx+wind.y*dy+wind.z*dz)/distanceMeters;
            }
            if(speed<200 || speed>500)
                throw new RangeError("Invalid effective propagation speed");
            return Object.freeze({
                distanceMeters,
                speedMetersPerSecond:speed,
                delaySeconds:distanceMeters/speed
            });
        }
    }
    // Engine weather sound: recorded NAC only. SkyEnvironment is authoritative.
    // Deliberately no oscillator, randomized PCM or procedural static fallback.
    class SkyWeatherAudio {
        static #asset="audio/weather/weather.nac";
        static #thunderAsset="audio/weather/thunder_field_cc0.nac";
        static #installed=false;
        static #enabled=true;
        static #unsub=null;
        static #onStop=null;
        static #unavailable=false;
        static #warned=false;
        static #seconds=0;
        static #sampleAt=0;
        static #lastMixAt=0;
        static #sequence=0;
        static #lastFlash=0;
        static #lastThunderAt=-100;
        static #lastStrikeId=0;
        static #seenStrikes=new Set();
        static #lastPropagation=null;
        static #lastListener=null;
        static #pending=[];
        static #wind={
            clips:[{name:"wind_gust",duration:9.102}],
            voice:null,tail:null,started:0,next:0,blend:0,sequence:0,gain:0,
            overlap:1.25
        };
        static #rain={
            clips:[
                {name:"weather_06B8CE61",duration:6.739},
                {name:"weather_11E5A7BB",duration:6.739}
            ],
            voice:null,tail:null,started:0,next:0,blend:0,sequence:0,gain:0,
            overlap:1.15
        };
        static #listener=Object.freeze({wind:0,rain:0,lightning:0});
        static install() {
            if(this.#installed)return true;
            if(!Events.available())return false;
            this.#unsub=Events.on("update",dt=>this.#update(dt));
            this.#onStop=Events.on("stop",()=>this.uninstall());
            this.#installed=true;
            return true;
        }
        static uninstall() {
            if(this.#unsub){this.#unsub();this.#unsub=null;}
            if(this.#onStop){this.#onStop();this.#onStop=null;}
            this.#installed=false;
            this.#stop(this.#wind);
            this.#stop(this.#rain);
            this.#pending.length=0;
            this.#seconds=0;
            this.#sampleAt=0;
            this.#lastMixAt=0;
            this.#lastFlash=0;
            this.#lastThunderAt=-100;
            this.#lastStrikeId=0;
            this.#seenStrikes.clear();
            this.#lastPropagation=null;
            this.#lastListener=null;
            this.#unavailable=false;
            this.#warned=false;
        }
        static enable(value=true) {
            if(typeof value!=="boolean")
                throw new TypeError("SkyWeatherAudio.enable expects boolean");
            this.#enabled=value;
            if(!value){
                this.#stop(this.#wind);
                this.#stop(this.#rain);
                this.#pending.length=0;
            }
            return value;
        }
        static status() {
            let supported=false;
            try {supported=Audio.supportsVoices();}
            catch(_error){}
            return Object.freeze({
                installed:this.#installed,enabled:this.#enabled,
                available:!this.#unavailable&&supported,
                asset:this.#asset,wind:this.#wind.gain,rain:this.#rain.gain,
                pendingThunder:this.#pending.length,
                lastStrikeId:this.#lastStrikeId,
                lastPropagation:this.#lastPropagation,
                windPlaying:!!this.#wind.voice,
                rainPlaying:!!this.#rain.voice,
                activeAmbientVoices:Number(!!this.#wind.voice)+
                    Number(!!this.#wind.tail)+Number(!!this.#rain.voice)+
                    Number(!!this.#rain.tail),
                recordedOnly:true,proceduralNoise:false
            });
        }
        static #clamp(value) {
            return Math.max(0,Math.min(1,value));
        }
        static #stopVoice(voice) {
            if(voice)try{voice.stop();}catch(_error){}
        }
        static #stop(channel) {
            this.#stopVoice(channel.voice);
            this.#stopVoice(channel.tail);
            channel.voice=channel.tail=null;
            channel.started=channel.next=channel.blend=channel.gain=0;
        }
        static #play(clip,gain,asset=this.#asset,position=null) {
            // No locationless weather audio from anonymous ambience.
            if(!position)return null;
            if(this.#unavailable)return null;
            try {
                if(!Audio.supportsVoices())return null;
                return Audio.playVoice({asset,clip,gain,position,
                    spatialProfile:asset===this.#thunderAsset?"long_range":"default"});
            }catch(error) {
                // Do not fill missing licensed recordings with white noise.
                this.#unavailable=true;
                if(!this.#warned){
                    this.#warned=true;
                    try{Logger.warn("SkyWeatherAudio recorded bank unavailable: "+
                        String(error));}catch(_ignored){}
                }
                this.#stop(this.#wind);
                this.#stop(this.#rain);
                this.#pending.length=0;
                return null;
            }
        }
        static #isPoint(p) {
            return p && [p.x,p.y,p.z].every(Number.isFinite);
        }
        static #listenerPosition(state) {
            let p=null;
            try {
                if(typeof Player!=="undefined")p=Player.eye();
            }catch(_error){}
            if(!this.#isPoint(p)) {
                try {
                    if(typeof Camera!=="undefined")
                        p=Camera.activeShot()?.position??null;
                }catch(_error){}
            }
            // Never substitute world origin for an unknown listener.
            if(!this.#isPoint(p))return null;
            this.#lastListener={x:p.x,y:p.y,z:p.z};
            try {if(typeof Sky.setObserver==="function")Sky.setObserver(p);}
            catch(_error){}
            try {
                if(typeof Audio.setListener==="function") {
                    let angles=null;
                    try {
                        angles=Camera.activeShot?.()??Camera.angles?.()??null;
                    }catch(_error){}
                    const yaw=Number.isFinite(angles?.yaw)?angles.yaw:0;
                    const pitch=Number.isFinite(angles?.pitch)?angles.pitch:0;
                    const sy=Math.sin(yaw),cy=Math.cos(yaw);
                    const sp=Math.sin(pitch),cp=Math.cos(pitch);
                    const forward={x:sy*cp,y:sp,z:cy*cp};
                    const up={x:-sy*sp,y:cp,z:-cy*sp};
                    Audio.setListener(p,forward,up);
                }
            }catch(_error){}
            return p;
        }
        static #registerThunder(strike,listener,state) {
            if(!strike || !Number.isSafeInteger(strike.id) || strike.id<1 ||
               !this.#isPoint(strike.position) || !this.#isPoint(listener))
                return;
            let wind=null;
            try {
                const vector=Sky.windAt(listener);
                if([vector.xMps,vector.zMps].every(Number.isFinite))
                    wind={x:vector.xMps,y:Number.isFinite(vector.yMps)?vector.yMps:0,z:vector.zMps};
            }catch(_error){}
            try {
                const temperatureCelsius=Number.isFinite(state.airTemperatureCelsius)?
                    state.airTemperatureCelsius:20;
                const measured=SkyThunderAcoustics.propagation(
                    strike.position,listener,{temperatureCelsius,wind});
                // Sound originates at the strike point; native spatial audio
                // applies direction/distance. No duplicate distance attenuation.
                this.#pending.push({
                    at:this.#seconds+(
                        Number.isFinite(state.worldSeconds) &&
                        Number.isFinite(strike.timeSeconds) ?
                        Math.max(0,strike.timeSeconds+
                            measured.delaySeconds-state.worldSeconds) :
                        measured.delaySeconds),
                    asset:this.#thunderAsset,clip:"thunder_clap",
                    position:{...strike.position},
                    gain:.24*(1-this.#clamp(Number(state.interiorInfluence)||0)*.85)
                });
                // Keep distinct flashes even if 2 strikes occur close together.
                // Do not discard earlier thunder because another cell fired.
                this.#lastPropagation={
                    strikeId:strike.id,distanceMeters:measured.distanceMeters,
                    soundSpeedMps:measured.speedMetersPerSecond,
                    delaySeconds:measured.delaySeconds
                };
            } catch(error) {
                try{Logger.warn("SkyWeatherAudio thunder propagation: "+error);}
                catch(_ignored){}
            }
        }
        static #newLoop(channel) {
            const item=channel.clips[channel.sequence%channel.clips.length];
            const voice=this.#play(item.name,0);
            if(!voice)return null;
            channel.sequence++;
            return {voice,duration:item.duration};
        }
        static #ambience(channel,wanted,elapsed) {
            const smoothing=1-Math.exp(-Math.max(0,elapsed)*1.35);
            channel.gain+= (this.#clamp(wanted)-channel.gain)*smoothing;
            if(channel.gain<.003 && wanted<.003) {
                if(channel.voice||channel.tail)this.#stop(channel);
                return;
            }
            const now=this.#seconds;
            if(!channel.voice) {
                const item=this.#newLoop(channel);
                if(!item)return;
                channel.voice=item.voice;
                channel.blend=channel.started=now;
                channel.next=now+Math.max(channel.overlap+.20,
                    item.duration-channel.overlap);
            } else if(now>=channel.next && !channel.tail) {
                // Two recorded voices crossfade over their natural seam.
                // Never abruptly stop and restart a short weather recording.
                const item=this.#newLoop(channel);
                if(item) {
                    channel.tail=channel.voice;
                    channel.voice=item.voice;
                    channel.blend=channel.started=now;
                    channel.next=now+Math.max(channel.overlap+.20,
                        item.duration-channel.overlap);
                }
            }
            const blend=this.#clamp((now-channel.blend)/channel.overlap);
            try {
                channel.voice.setGain(
                    this.#clamp(channel.gain*Math.sin(blend*Math.PI/2)));
                if(channel.tail) {
                    channel.tail.setGain(
                        this.#clamp(channel.gain*Math.cos(blend*Math.PI/2)));
                    if(blend>=1) {
                        this.#stopVoice(channel.tail);
                        channel.tail=null;
                    }
                }
            }catch(_error) {
                this.#stop(channel);
            }
        }
        static #update(dt) {
            if(!this.#installed||!this.#enabled||this.#unavailable)return;
            if(!Number.isFinite(dt)||dt<=0||dt>1)return;
            this.#seconds+=dt;
            if(this.#seconds<this.#sampleAt)return;
            this.#sampleAt=this.#seconds+.06;
            const elapsed=Math.min(.25,Math.max(0,
                this.#seconds-this.#lastMixAt));
            this.#lastMixAt=this.#seconds;
            let s;
            try{s=Sky.state();}
            catch(_error){return;}
            const flash=this.#clamp(Number(s.lightningFlash)||0);
            const rain=this.#clamp(Number(s.rainIntensity)||0);
            const gust=this.#clamp(Number(s.windGustiness)||0);
            const convection=this.#clamp(Number(s.convectiveClouds)||0);
            const indoor=this.#clamp(Number(s.interiorInfluence)||0);
            const exposure=(1-indoor*.88)*(s.isUnderwater?.06:1);
            const storm=(rain>.35&&convection>.2)||gust>.67||flash>.35;
            // Conservative mix: ambience stays far below gameplay dialogue,
            // without the harsh high-frequency shelf of synthetic noise.
            const windLevel=exposure*this.#clamp(
                Math.max(0,gust-.08)*.095+(storm?.038:0));
            const rainLevel=exposure*.16*Math.pow(rain,.8);
            this.#ambience(this.#wind,windLevel,elapsed);
            this.#ambience(this.#rain,rainLevel,elapsed);
            const listener=this.#listenerPosition(s);
            const strikes=Array.isArray(s.lightningStrikes)?s.lightningStrikes:[s.lightningStrike];
            const present=new Set(strikes.filter(Boolean).map(v=>v.id));
            for(const id of this.#seenStrikes)
                if(!present.has(id))this.#seenStrikes.delete(id);
            if(this.#isPoint(listener))for(const strike of strikes) {
                if(!strike||strike.resolved!==true||!Number.isSafeInteger(strike.id)||
                   strike.id<=0||this.#seenStrikes.has(strike.id))continue;
                this.#seenStrikes.add(strike.id);
                this.#lastStrikeId=Math.max(this.#lastStrikeId,strike.id);
                this.#registerThunder(strike,listener,s);
            }
            this.#lastFlash=flash;
            for(let i=this.#pending.length-1;i>=0;--i) {
                const event=this.#pending[i];
                if(event.at>this.#seconds)continue;
                if(event.gain>.004)this.#play(event.clip,this.#clamp(event.gain),
                    event.asset,event.position);
                this.#pending.splice(i,1);
            }
            this.#listener=Object.freeze({
                wind:windLevel,rain:rainLevel,lightning:flash
            });
        }
    }
    // Public module registry is also an object, not a mutable ad-hoc record.
    // Each getter resolves the canonical class from this V8 context.
    class EngineModuleRegistry {
        #inputTypes;
        constructor(inputTypes) {
            this.#inputTypes = inputTypes;
            Object.freeze(this);
        }
        get API() { return API; }
        get EngineAPI() { return EngineAPI; }
        get Factory() { return Factory; }
        get Camera() { return Camera; }
        get Input() { return Input; }
        get Events() { return Events; }
        get Audio() { return Audio; }
        get AudioVoice() { return AudioVoice; }
        get Character() { return Character; }
        get Endorphin() { return Endorphin; }
        get PlayerCharacterVisual() { return PlayerCharacterVisual; }
        get Player() { return Player; }
        get PlayerInventory() { return PlayerInventory; }
        get Vehicle() { return Vehicle; }
        get Script() { return Script; }
        get PlayerScript() { return PlayerScript; }
        get InputAction() { return InputAction; }
        get Scene() { return Scene; }
        get Physics() { return Physics; }
        get Collision() { return Collision; }
        get Particles() { return Particles; }
        get VFX() { return VFX; }
        get WeaponBallistics() { return WeaponBallistics; }
        get WeaponDamage() { return WeaponDamage; }
        get WeaponExplosions() { return WeaponExplosions; }
        get WeaponAccessories() { return WeaponAccessories; }
        get WeaponEffects() { return WeaponEffects; }
        get WeaponController() { return WeaponController; }
        get Weapon() { return Weapon; }
        get WeaponInventory() { return WeaponInventory; }
        get PickupInventory() { return PickupInventory; }
        get PickupSystem() { return PickupSystem; }
        get WeaponProjectiles() { return WeaponProjectiles; }
        get WeaponReplication() { return WeaponReplication; }
        get Engine() { return Engine; }
        get Session() { return Session; }
        get UI() { return UI; }
        get Logger() { return Logger; }
        get AuthoredEntityHandle() { return AuthoredEntityHandle; }
        get EntityScript() { return EntityScript; }
        get ComponentScript() { return ComponentScript; }
        get ScriptContext() { return ScriptContext; }
        get Time() { return Time; }
        get Scheduler() { return Scheduler; }
        get ScheduledTask() { return ScheduledTask; }
        get ECS() { return ECS; }
        get Navigation() { return Navigation; }
        get Assets() { return Assets; }
        get Capabilities() { return Capabilities; }
        get EngineCapabilityError() { return EngineCapabilityError; }
        get Storage() { return Storage; }
        get Render() { return Render; }
        get RenderProvider() { return RenderProvider; }
        get Sky() { return Sky; }
        get SkyWeatherAudio() { return SkyWeatherAudio; }
        get RenderSky() { return Sky; }
        get RenderShaders() { return RenderShaders; }
        get RenderShadows() { return RenderShadows; }
        get Keys() { return this.#inputTypes.Keys; }
        get GamepadButtons() { return this.#inputTypes.GamepadButtons; }
        get Entity() { return globalThis.NorthStar.sceneTypes.Entity; }
        get Prefab() { return globalThis.NorthStar.sceneTypes.Prefab; }
    }

    class SDKModuleCatalog {
        #engine;
        constructor(engine) {
            this.#engine = engine;
            Object.freeze(this);
        }
        get engine() { return this.#engine; }
    }

    class NorthStarSDK {
        constructor() {
            const inputTypes = new InputTypes();
            const engineModules = new EngineModuleRegistry(inputTypes);
            Object.defineProperties(this, {
                apiVersion: {value: 1, enumerable: true},
                camera: {value: new CameraService(), enumerable: true},
                character: {value: new CharacterService(), enumerable: true},
                player: {value: new PlayerService(), enumerable: true},
                inputTypes: {value: inputTypes, enumerable: false},
                sceneTypes: {value: new SceneTypes(), enumerable: false},
                modules: {value: new SDKModuleCatalog(engineModules), enumerable: true}
            });
            Object.freeze(this);
        }
    }

    Object.defineProperty(globalThis, "NorthStar", {
        value: new NorthStarSDK(),
        writable: false, configurable: false, enumerable: false
    });
    // Default engine-level weather sound follows SkyEnvironment in every game.
    // Missing private/local audio is handled gracefully by SkyWeatherAudio.
    SkyWeatherAudio.install();
})();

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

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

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
